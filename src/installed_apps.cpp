#include "installed_apps.hpp"

#include <shlobj.h>
#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace dock {
namespace {
bool ExistingExecutable(const std::wstring& path) {
    if (path.empty() || PathKey(std::filesystem::path(path).extension().wstring()) != L".exe") return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring LaunchIdentity(const LaunchEntry& entry) {
    std::wstring key = std::to_wstring(static_cast<int>(entry.systemAction));
    key.push_back(L'\0');
    key += PathKey(entry.target);
    key.push_back(L'\0');
    key += entry.arguments;
    return key;
}

void AddApplication(std::vector<LaunchEntry>& entries, LaunchEntry entry,
    std::unordered_set<std::wstring>& launchKeys,
    std::unordered_map<std::wstring, std::vector<std::size_t>>& secondaryKeys) {
    if (entry.target.empty() || entry.destination || IsProtectedPin(entry)) return;
    const auto launchKey = LaunchIdentity(entry);
    if (launchKeys.contains(launchKey)) return;
    const auto isDuplicate = [&](const std::wstring& key) {
        const auto candidates = secondaryKeys.find(key);
        return candidates != secondaryKeys.end() && std::any_of(candidates->second.begin(), candidates->second.end(),
            [&](std::size_t index) { return SameInstalledApplication(entries[index], entry); });
    };
    if ((!entry.appId.empty() && isDuplicate(L"A" + entry.appId)) ||
        (!entry.executable.empty() && isDuplicate(L"E" + PathKey(entry.executable)))) return;
    const auto index = entries.size();
    entries.push_back(std::move(entry));
    launchKeys.insert(launchKey);
    if (!entries.back().appId.empty()) secondaryKeys[L"A" + entries.back().appId].push_back(index);
    if (!entries.back().executable.empty()) secondaryKeys[L"E" + PathKey(entries.back().executable)].push_back(index);
}

void SortApplications(std::vector<LaunchEntry>& entries) {
    std::vector<std::size_t> order(entries.size());
    std::iota(order.begin(), order.end(), 0);
    std::vector<std::wstring> targets;
    targets.reserve(entries.size());
    for (const auto& entry : entries) targets.push_back(PathKey(entry.target));
    std::stable_sort(order.begin(), order.end(), [&](std::size_t left, std::size_t right) {
        const auto& a = entries[left];
        const auto& b = entries[right];
        const int localeOrder = CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE,
            a.label.c_str(), -1, b.label.c_str(), -1, nullptr, nullptr, 0);
        if (localeOrder == CSTR_LESS_THAN) return true;
        if (localeOrder == CSTR_GREATER_THAN) return false;
        return targets[left] < targets[right];
    });
    std::vector<LaunchEntry> sorted;
    sorted.reserve(entries.size());
    for (const auto index : order) sorted.push_back(std::move(entries[index]));
    entries = std::move(sorted);
}

std::vector<LaunchEntry> ScanDirectories(const std::vector<std::filesystem::path>& directories,
    bool includeExecutables, std::stop_token cancel) {
    std::vector<LaunchEntry> entries;
    std::unordered_set<std::wstring> launchKeys;
    std::unordered_map<std::wstring, std::vector<std::size_t>> secondaryKeys;
    for (const auto& directory : directories) {
        if (cancel.stop_requested()) break;
        std::error_code error;
        std::filesystem::recursive_directory_iterator it(directory,
            std::filesystem::directory_options::skip_permission_denied, error), end;
        while (!cancel.stop_requested() && !error && it != end) {
            const auto path = it->path();
            const DWORD attributes = GetFileAttributesW(path.c_str());
            // Do not follow directory junctions or symlinks into unrelated trees.
            if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                it.disable_recursion_pending();
            } else if (const auto extension = PathKey(path.extension().wstring()); extension == L".lnk" ||
                (includeExecutables && extension == L".exe")) {
                try {
                    auto entry = ResolveEntry(path.wstring());
                    if (ExistingExecutable(entry.executable) || (!entry.appId.empty() && entry.executable.empty())) {
                         AddApplication(entries, std::move(entry), launchKeys, secondaryKeys);
                    }
                } catch (const std::exception&) {
                    // Stale, inaccessible or malformed shortcuts do not abort a scan.
                }
            }
            it.increment(error);
        }
    }
    SortApplications(entries);
    return entries;
}
} // namespace

bool SameInstalledApplication(const LaunchEntry& a, const LaunchEntry& b) {
    if (SameLaunch(a, b)) return true;
    if (a.destination || b.destination || a.arguments != b.arguments || a.systemAction != b.systemAction) return false;
    if (!a.appId.empty() && !b.appId.empty()) return a.appId == b.appId;
    return !a.executable.empty() && !b.executable.empty() && PathKey(a.executable) == PathKey(b.executable) &&
        (a.workingDirectory.empty() || b.workingDirectory.empty() || PathKey(a.workingDirectory) == PathKey(b.workingDirectory));
}

std::vector<LaunchEntry> ScanApplicationShortcuts(
    const std::vector<std::filesystem::path>& directories, std::stop_token cancel) {
    return ScanDirectories(directories, false, cancel);
}

std::vector<LaunchEntry> ScanApplicationDirectory(const std::filesystem::path& directory, std::stop_token cancel) {
    if (directory.empty()) return {};
    return ScanDirectories({directory}, true, cancel);
}

std::vector<LaunchEntry> ScanInstalledApplications(std::stop_token cancel) {
    std::vector<std::filesystem::path> directories;
    for (const auto* id : {&FOLDERID_Programs, &FOLDERID_CommonPrograms}) {
        if (cancel.stop_requested()) return {};
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &path)) && path) directories.emplace_back(path);
        CoTaskMemFree(path);
    }
    return ScanApplicationShortcuts(directories, cancel);
}
} // namespace dock
