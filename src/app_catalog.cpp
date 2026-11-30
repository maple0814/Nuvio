#include "app_catalog.hpp"
#include "installed_apps.hpp"

#include <shlobj.h>
#include <algorithm>
#include <array>
#include <fstream>
#include <cstdint>
#include <iterator>
#include <stdexcept>

namespace dock {
namespace {
constexpr std::uint32_t cacheMagic = 0x57515331;
template<class Stream, class T> bool Read(Stream& stream, T& value) {
    return static_cast<bool>(stream.read(reinterpret_cast<char*>(&value), sizeof(value)));
}
bool ReadString(std::ifstream& stream, std::wstring& text) {
    std::uint32_t length = 0;
    if (!Read(stream, length) || length > 32768) return false;
    text.resize(length);
    return static_cast<bool>(stream.read(reinterpret_cast<char*>(text.data()), static_cast<std::streamsize>(length * sizeof(wchar_t))));
}
std::vector<LaunchEntry> ReadCache(const std::filesystem::path& path) {
    std::error_code error;
    const auto bytes = std::filesystem::file_size(path, error);
    if (error || bytes > 32 * 1024 * 1024) return {};
    std::ifstream stream(path, std::ios::binary);
    std::uint32_t magic = 0, count = 0;
    if (!Read(stream, magic) || magic != cacheMagic || !Read(stream, count) || count > 20000) return {};
    std::vector<LaunchEntry> entries;
    for (std::uint32_t i = 0; i < count; ++i) {
        LaunchEntry entry;
        for (auto* text : {&entry.label, &entry.target, &entry.arguments, &entry.workingDirectory,
            &entry.executable, &entry.iconPath, &entry.appId}) if (!ReadString(stream, *text)) return {};
        std::uint32_t shell = 0;
        if (!Read(stream, entry.iconIndex) || !Read(stream, entry.showCommand) || !Read(stream, shell)) return {};
        entry.shellLaunch = shell != 0;
        entries.push_back(std::move(entry));
    }
    return entries;
}
void SaveCache(const std::filesystem::path& path, const std::vector<LaunchEntry>& entries) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error || entries.size() > 20000) return;
    auto temporary = path;
    temporary += L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    const auto write = [&](const auto& value) { stream.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
    write(cacheMagic);
    write(static_cast<std::uint32_t>(entries.size()));
    for (const auto& entry : entries) {
        for (const auto* text : {&entry.label, &entry.target, &entry.arguments, &entry.workingDirectory,
            &entry.executable, &entry.iconPath, &entry.appId}) {
            write(static_cast<std::uint32_t>(text->size()));
            stream.write(reinterpret_cast<const char*>(text->data()), static_cast<std::streamsize>(text->size() * sizeof(wchar_t)));
        }
        write(entry.iconIndex); write(entry.showCommand); write(static_cast<std::uint32_t>(entry.shellLaunch));
    }
    stream.flush();
    const bool saved = static_cast<bool>(stream);
    stream.close();
    if (!saved || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temporary.c_str());
    }
}
} // namespace

struct AppCatalog::State {
    HWND receiver = nullptr;
    UINT message = 0;
    std::mutex mutex;
    std::shared_ptr<const std::vector<SearchApplication>> snapshot;
    bool failed = false;
    HANDLE refresh = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~State() { if (refresh) CloseHandle(refresh); }
    void Publish(std::vector<LaunchEntry> entries, bool failure) {
        auto index = std::make_shared<const std::vector<SearchApplication>>(BuildSearchIndex(std::move(entries)));
        std::lock_guard lock(mutex);
        if (!receiver) return;
        if (!failure || !snapshot) snapshot = std::move(index);
        failed = failure;
        PostMessageW(receiver, message, 0, 0);
    }
};

AppCatalog::~AppCatalog() { Stop(); }
void AppCatalog::Stop() {
    worker_.request_stop();
    if (state_) {
        std::lock_guard lock(state_->mutex);
        state_->receiver = nullptr;
        if (state_->refresh) SetEvent(state_->refresh);
    }
    // Shell extensions may be slow. The worker owns its state and never references UI objects.
    if (worker_.joinable()) worker_.detach();
    state_.reset();
}
void AppCatalog::Start(HWND receiver, UINT message, const std::filesystem::path& cache,
    std::vector<LaunchEntry> extra, std::filesystem::path directory) {
    Stop();
    auto state = std::make_shared<State>();
    if (!state->refresh) throw std::runtime_error("Cannot create application catalog event");
    state->receiver = receiver;
    state->message = message;
    state_ = state;
    worker_ = std::jthread([state, cache, extra = std::move(extra), directory = std::move(directory)](std::stop_token cancel) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::vector<HANDLE> watches;
        try {
            if (FAILED(initialized)) throw std::runtime_error("Cannot initialize application catalog");
            auto cached = ReadCache(cache);
            if (!cached.empty() && !cancel.stop_requested()) {
                for (const auto& entry : extra) if (std::none_of(cached.begin(), cached.end(), [&](const auto& other) {
                    return SameInstalledApplication(other, entry);
                })) cached.push_back(entry);
                state->Publish(std::move(cached), false);
            }
            for (const auto* id : {&FOLDERID_Programs, &FOLDERID_CommonPrograms}) {
                PWSTR path = nullptr;
                if (SUCCEEDED(SHGetKnownFolderPath(*id, 0, nullptr, &path)) && path) {
                    const auto watch = FindFirstChangeNotificationW(path, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
                    if (watch != INVALID_HANDLE_VALUE) watches.push_back(watch);
                }
                CoTaskMemFree(path);
            }
            if (!directory.empty()) {
                const auto watch = FindFirstChangeNotificationW(directory.c_str(), TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
                if (watch != INVALID_HANDLE_VALUE) watches.push_back(watch);
            }
            std::vector<HANDLE> events{state->refresh};
            events.insert(events.end(), watches.begin(), watches.end());
            while (!cancel.stop_requested()) {
                auto entries = DiscoverSearchApplications(cancel);
                if (cancel.stop_requested()) break;
                // Persist only system discovery. Removed portable folders and pins must
                // not reappear from a cache produced with an earlier configuration.
                SaveCache(cache, entries);
                if (!directory.empty() && !cancel.stop_requested()) {
                    auto custom = ScanApplicationDirectory(directory, cancel);
                    entries.insert(entries.end(), std::make_move_iterator(custom.begin()), std::make_move_iterator(custom.end()));
                }
                for (const auto& entry : extra) {
                    if (!entry.destination && !IsRecycleBin(entry) && !IsShowDesktopEntry(entry) &&
                        std::none_of(entries.begin(), entries.end(), [&](const auto& other) { return SameInstalledApplication(other, entry); })) entries.push_back(entry);
                }
                // Deduplicate optional directory entries as well, keeping launch arguments distinct.
                std::vector<LaunchEntry> unique;
                for (auto& entry : entries) {
                    if (cancel.stop_requested()) break;
                    if (std::none_of(unique.begin(), unique.end(), [&](const auto& other) {
                        return SameInstalledApplication(other, entry);
                    })) unique.push_back(std::move(entry));
                }
                if (cancel.stop_requested()) break;
                state->Publish(std::move(unique), false);
                CoFreeUnusedLibrariesEx(0, 0);
                const DWORD event = WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, INFINITE);
                if (event == WAIT_FAILED || cancel.stop_requested()) break;
                if (event > WAIT_OBJECT_0 && event < WAIT_OBJECT_0 + events.size()) FindNextChangeNotification(events[event - WAIT_OBJECT_0]);
                // Coalesce installer bursts without an idle polling timer.
                WaitForSingleObject(state->refresh, 200);
            }
        } catch (...) {
            if (!cancel.stop_requested()) state->Publish({}, true);
        }
        for (const auto watch : watches) FindCloseChangeNotification(watch);
        if (SUCCEEDED(initialized)) CoUninitialize();
    });
}
void AppCatalog::Refresh() { if (state_ && state_->refresh) SetEvent(state_->refresh); }
std::shared_ptr<const std::vector<SearchApplication>> AppCatalog::Snapshot(bool& failed) {
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    failed = state_->failed;
    return state_->snapshot;
}
} // namespace dock
