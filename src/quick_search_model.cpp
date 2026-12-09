#include "quick_search_model.hpp"
#include "installed_apps.hpp"

#include <shlobj.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <propkey.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwctype>
#include <sstream>

namespace dock {
namespace {
std::array<std::wstring_view, 2> SearchAliases(std::wstring_view name) {
    if (name == L"visual studio code") return {L"vs code", L"vscode"};
    if (name == L"visual studio code - insiders") return {L"vs code insiders", L"vscode insiders"};
    return {};
}

constexpr std::wstring_view searchWhitespace = L" \t\r\n\f\v\u3000";

bool HasUninstallSwitch(const std::wstring& arguments, bool windowsInstaller) {
    if (arguments.empty()) return false;
    int count = 0;
    auto args = CommandLineToArgvW(arguments.c_str(), &count);
    if (!args) return false;
    const bool found = std::any_of(args, args + count, [windowsInstaller](const wchar_t* arg) {
        if (_wcsicmp(arg, L"--uninstall") == 0 || _wcsicmp(arg, L"/uninstall") == 0 || _wcsicmp(arg, L"-uninstall") == 0) return true;
        return windowsInstaller && (_wcsicmp(arg, L"/x") == 0 || _wcsnicmp(arg, L"/x{", 3) == 0);
    });
    LocalFree(args);
    return found;
}

bool IsSearchableApplication(const LaunchEntry& entry) {
    if (entry.target.empty() || entry.destination || IsRecycleBin(entry) || IsShowDesktopEntry(entry)) return false;
    const auto& path = entry.executable.empty() ? entry.target : entry.executable;
    const auto filename = PathKey(std::filesystem::path(path).filename().wstring());
    if (filename == L"uninstall.exe" || filename == L"uninst.exe" || filename == L"unwise.exe") return false;
    // Inno Setup uses unins000.exe, unins001.exe, etc.
    if (filename.size() == 12 && filename.starts_with(L"unins") && filename.ends_with(L".exe") &&
        filename.find_first_not_of(L"0123456789", 5) == 8) return false;
    if (HasUninstallSwitch(entry.arguments, filename == L"msiexec.exe")) return false;

    auto label = PathKey(entry.label);
    if (!label.starts_with(L"卸载") && !label.starts_with(L"卸載") && !label.starts_with(L"解除安裝") &&
        label != L"uninstall" && !label.starts_with(L"uninstall ") && !label.ends_with(L" uninstall")) return true;
    // A product such as Uninstall Tool can have an action-like name and its own matching executable.
    std::erase(label, L' ');
    return filename == label + L".exe";
}
} // namespace

std::vector<SearchApplication> BuildSearchIndex(std::vector<LaunchEntry> entries) {
    std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return PathKey(a.label) < PathKey(b.label);
    });
    std::vector<SearchApplication> result;
    result.reserve(entries.size());
    for (auto& entry : entries) {
        if (!IsSearchableApplication(entry)) continue;
        const auto& launchPath = entry.executable.empty() ? entry.target : entry.executable;
        std::wstring filename;
        if (!entry.executable.empty() || !entry.shellLaunch) {
            const auto path = std::filesystem::path(launchPath);
            if (PathKey(path.extension().wstring()) == L".exe") filename = PathKey(path.filename().wstring());
        }
        auto name = PathKey(entry.label);
        const auto aliases = SearchAliases(name);
        result.push_back({std::move(entry), std::move(name), std::move(filename), aliases});
    }
    return result;
}

std::vector<std::size_t> MatchApplications(const std::vector<SearchApplication>& index,
    const std::wstring& query, std::size_t limit) {
    auto normalized = PathKey(query);
    std::replace(normalized.begin(), normalized.end(), L'\u3000', L' ');
    std::wistringstream input(std::move(normalized));
    std::vector<std::wstring> words;
    for (std::wstring word; input >> word;) words.push_back(std::move(word));
    if (words.empty() || limit == 0) return {};
    std::wstring full;
    for (const auto& word : words) { if (!full.empty()) full += L' '; full += word; }
    struct Match { std::size_t index; int score; };
    std::vector<Match> matches;
    matches.reserve(index.size());
    for (std::size_t i = 0; i < index.size(); ++i) {
        const auto& entry = index[i];
        int score = 0;
        bool found = true;
        for (const auto& word : words) {
            const auto position = entry.name.find(word);
            if (position == 0) score += 400;
            else if (position != std::wstring::npos) score += 200;
            else if (entry.filename.find(word) != std::wstring::npos) score += 100;
            else { found = false; break; }
        }
        if (found) {
            if (entry.name == full) score += 10000;
            else if (entry.name.starts_with(full)) score += 1000;
        } else {
            score = 0;
            for (const auto alias : entry.aliases) {
                if (alias == full) { score = 2000; break; }
                if (alias.starts_with(full)) score = 600;
            }
            if (score == 0) continue;
        }
        matches.push_back({i, score});
    }
    const auto count = std::min(limit, matches.size());
    std::partial_sort(matches.begin(), matches.begin() + static_cast<std::ptrdiff_t>(count), matches.end(),
        [](const Match& a, const Match& b) { return a.score != b.score ? a.score > b.score : a.index < b.index; });
    std::vector<std::size_t> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) result.push_back(matches[i].index);
    return result;
}

bool ValidClipboardImageSize(UINT width, UINT height) {
    return width && height && width <= clipboardImageLimit / 4 / height;
}

std::vector<LaunchEntry> DiscoverSearchApplications(std::stop_token cancel) {
    auto entries = ScanInstalledApplications(cancel);
    if (cancel.stop_requested()) return {};
    Microsoft::WRL::ComPtr<IShellItem> folder;
    Microsoft::WRL::ComPtr<IEnumShellItems> enumerator;
    if (FAILED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, nullptr,
        IID_PPV_ARGS(folder.GetAddressOf()))) ||
        FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(enumerator.GetAddressOf())))) return entries;
    for (Microsoft::WRL::ComPtr<IShellItem> item; !cancel.stop_requested() && enumerator->Next(1, &item, nullptr) == S_OK; item.Reset()) {
        Microsoft::WRL::ComPtr<IShellItem2> details;
        if (FAILED(item.As(&details))) continue;
        PWSTR name = nullptr, identity = nullptr, desktopTarget = nullptr;
        details->GetDisplayName(SIGDN_NORMALDISPLAY, &name);
        details->GetString(PKEY_AppUserModel_ID, &identity);
        details->GetString(PKEY_Link_TargetParsingPath, &desktopTarget);
        if (name && identity && *identity) {
            LaunchEntry entry;
            entry.label = name;
            entry.appId = identity;
            entry.target = L"shell:AppsFolder\\" + entry.appId;
            entry.iconPath = entry.target;
            entry.shellLaunch = true;
            if (desktopTarget && *desktopTarget) {
                const auto extension = PathKey(std::filesystem::path(desktopTarget).extension().wstring());
                if ((extension == L".exe" || extension == L".lnk") && GetFileAttributesW(desktopTarget) != INVALID_FILE_ATTRIBUTES) {
                    try {
                        auto desktop = ResolveEntry(desktopTarget);
                        desktop.label = name;
                        if (desktop.appId.empty()) desktop.appId = identity;
                        if (extension == L".exe") {
                            PWSTR arguments = nullptr;
                            if (SUCCEEDED(details->GetString(PKEY_Link_Arguments, &arguments)) && arguments)
                                desktop.arguments = arguments;
                            CoTaskMemFree(arguments);
                        }
                        entry = std::move(desktop);
                    } catch (const std::exception&) { /* Preserve a valid Shell entry. */ }
                }
            }
            // Prefer original shortcuts: arguments, working directories and icons survive.
            if (std::none_of(entries.begin(), entries.end(), [&](const auto& other) {
                return SameInstalledApplication(other, entry);
            })) entries.push_back(std::move(entry));
        }
        CoTaskMemFree(name);
        CoTaskMemFree(identity);
        CoTaskMemFree(desktopTarget);
    }
    return entries;
}

bool ValidSearchHotkey(UINT modifiers, UINT key) {
    if (modifiers & ~(MOD_CONTROL | MOD_ALT | MOD_SHIFT | MOD_WIN)) return false;
    if (key == 0 || key > 0xfe || key == VK_F12 || key == VK_ESCAPE || key == VK_TAB ||
        key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN || key == VK_RWIN ||
        key == VK_LCONTROL || key == VK_RCONTROL || key == VK_LSHIFT || key == VK_RSHIFT ||
        key == VK_LMENU || key == VK_RMENU) return false;
    return modifiers != 0 || (key >= VK_F1 && key <= VK_F24);
}

std::wstring SearchHotkeyName(UINT modifiers, UINT key) {
    std::wstring name;
    if (modifiers & MOD_CONTROL) name += L"Ctrl + ";
    if (modifiers & MOD_ALT) name += L"Alt + ";
    if (modifiers & MOD_SHIFT) name += L"Shift + ";
    if (modifiers & MOD_WIN) name += L"Win + ";
    if (key == VK_SPACE) return name + L"Space";
    wchar_t label[128]{};
    const auto scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
    const bool extended = key == VK_LEFT || key == VK_RIGHT || key == VK_UP || key == VK_DOWN ||
        key == VK_HOME || key == VK_END || key == VK_PRIOR || key == VK_NEXT || key == VK_INSERT || key == VK_DELETE;
    if (GetKeyNameTextW(static_cast<LONG>((scan << 16) | (extended ? 1u << 24 : 0)), label, 128)) return name + label;
    return name + std::to_wstring(key);
}

bool GlobalHotkey::Configure(HWND owner, bool enabled, Hotkey shortcut) {
    if (!ValidSearchHotkey(shortcut.modifiers, shortcut.key)) return false;
    if (!enabled) {
        Reset();
        return true;
    }
    if (!Uses(shortcut)) {
        const int candidate = id_ == firstId_ ? firstId_ + 1 : firstId_;
        if (!RegisterHotKey(owner, candidate, shortcut.modifiers | MOD_NOREPEAT, shortcut.key)) return false;
        Reset();
        id_ = candidate;
        owner_ = owner;
    }
    if (shortcut_.doubleTap != shortcut.doubleTap) ClearPress();
    shortcut_ = shortcut;
    return true;
}

void GlobalHotkey::Reset() {
    if (owner_) UnregisterHotKey(owner_, id_);
    owner_ = nullptr;
    ClearPress();
}

bool GlobalHotkey::ShouldTrigger(DWORD messageTime) {
    if (!shortcut_.doubleTap) return true;
    // Use the event timestamp so a busy message loop cannot turn slow presses into a pair.
    if (firstPress_ && messageTime - *firstPress_ <= GetDoubleClickTime()) {
        ClearPress();
        return true;
    }
    firstPress_ = messageTime;
    return false;
}
} // namespace dock
