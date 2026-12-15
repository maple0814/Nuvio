#include "applications.hpp"

#include <dwmapi.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shldisp.h>
#include <propkey.h>
#include <propvarutil.h>
#include <wrl/client.h>
#include <algorithm>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace dock {
namespace {
template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
constexpr wchar_t recycleBinTarget[] = L"::{645FF040-5081-101B-9F08-00AA002F954E}";
constexpr wchar_t showDesktopTarget[] = L"windock:show-desktop";
constexpr wchar_t settingsAppId[] =
    L"windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel";
constexpr wchar_t settingsTarget[] =
    L"shell:AppsFolder\\windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel";

LaunchEntry RecycleBinEntry() {
    auto entry = ResolveEntry(recycleBinTarget);
    entry.label = L"Recycle Bin";
    return entry;
}

LaunchEntry SettingsEntry() {
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    LaunchEntry entry;
    entry.label = L"Settings";
    entry.target = settingsTarget;
    entry.executable = entry.iconPath = std::wstring(windows) + L"\\ImmersiveControlPanel\\SystemSettings.exe";
    entry.appId = settingsAppId;
    entry.shellLaunch = true;
    return entry;
}

std::wstring DownloadsPath() {
    static const std::wstring path = [] {
        PWSTR value = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &value))) return std::wstring{};
        std::wstring result(value);
        CoTaskMemFree(value);
        return result;
    }();
    return path;
}

bool IsLegacyDownloadsEntry(const LaunchEntry& entry) {
    const auto downloads = DownloadsPath();
    return !downloads.empty() && entry.destination && PathKey(entry.target) == PathKey(downloads);
}

LaunchEntry ShowDesktopEntry() {
    LaunchEntry entry;
    entry.label = L"Show Desktop";
    entry.target = showDesktopTarget;
    entry.systemAction = SystemAction::ShowDesktop;
    return entry;
}

bool IsSettingsLaunchEntry(const LaunchEntry& entry) {
    if (entry.appId == settingsAppId || PathKey(entry.target) == PathKey(settingsTarget)) return true;
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const auto executable = std::wstring(windows) + L"\\ImmersiveControlPanel\\SystemSettings.exe";
    return !entry.executable.empty() && PathKey(entry.executable) == PathKey(executable);
}

std::wstring ReadString(const std::filesystem::path& path, const std::wstring& section,
    const wchar_t* name) {
    std::wstring value(32768, L'\0');
    const DWORD count = GetPrivateProfileStringW(section.c_str(), name, L"", value.data(),
        static_cast<DWORD>(value.size()), path.c_str());
    if (count >= value.size() - 1) throw std::runtime_error("Pinned entry is too long");
    value.resize(count);
    return value;
}

std::wstring PropertyAppId(IPropertyStore* store) {
    PROPVARIANT value{};
    std::wstring result;
    if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal) result = value.pwszVal;
    PropVariantClear(&value);
    return result;
}

struct ProcessIdentity {
    std::wstring executable;
    std::wstring appId;
};

ProcessIdentity ExecutablePath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    struct ProcessHandle {
        HANDLE value;
        ~ProcessHandle() { CloseHandle(value); }
    } owner{process};
    ProcessIdentity identity;
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (QueryFullProcessImageNameW(process, 0, path.data(), &length)) {
        path.resize(length);
        identity.executable = std::move(path);
    }
    UINT32 size = 0;
    if (GetApplicationUserModelId(process, &size, nullptr) == ERROR_INSUFFICIENT_BUFFER && size < 32768) {
        std::wstring id(size, L'\0');
        if (GetApplicationUserModelId(process, &size, id.data()) == ERROR_SUCCESS) {
            id.resize(wcslen(id.c_str()));
            identity.appId = std::move(id);
        }
    }
    return identity;
}

struct WindowEnumeration {
    std::vector<AppWindow> windows;
    std::unordered_map<DWORD, ProcessIdentity> processes;
};

BOOL CALLBACK CollectWindow(HWND window, LPARAM parameter) {
    if (!IsWindowVisible(window) || window == GetShellWindow()) return TRUE;
    const auto ex = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return TRUE;
    if (GetWindow(window, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return TRUE;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (!pid || pid == GetCurrentProcessId()) return TRUE;
    wchar_t title[1024]{};
    if (!GetWindowTextW(window, title, static_cast<int>(std::size(title)))) return TRUE;
    wchar_t type[128]{};
    GetClassNameW(window, type, static_cast<int>(std::size(type)));
    if (wcscmp(type, L"Shell_TrayWnd") == 0 || wcscmp(type, L"Shell_SecondaryTrayWnd") == 0 ||
        wcscmp(type, L"Progman") == 0 || wcscmp(type, L"WorkerW") == 0) return TRUE;
    try {
        auto& enumeration = *reinterpret_cast<WindowEnumeration*>(parameter);
        auto [process, inserted] = enumeration.processes.try_emplace(pid);
        if (inserted) process->second = ExecutablePath(pid);
        AppWindow item;
        item.handle = window;
        item.processId = pid;
        item.title = title;
        item.executable = process->second.executable;
        item.appId = process->second.appId;
        item.packaged = !item.appId.empty();
        ComPtr<IPropertyStore> store;
        if (SUCCEEDED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(store.GetAddressOf())))) {
            const auto explicitId = PropertyAppId(store.Get());
            if (!explicitId.empty()) item.appId = explicitId;
        }
        if (!item.executable.empty() || !item.appId.empty()) {
            enumeration.windows.push_back(std::move(item));
        }
    } catch (...) {
        // Never unwind through the Win32 enumeration callback.
        return FALSE;
    }
    return TRUE;
}

bool Matches(const LaunchEntry& pin, const AppWindow& window) {
    if (pin.destination || IsShowDesktopEntry(pin)) return false;
    if (!pin.appId.empty()) return pin.appId == window.appId;
    return !pin.executable.empty() && PathKey(pin.executable) == PathKey(window.executable);
}

bool SameGroup(const AppWindow& a, const AppWindow& b) {
    if (!a.appId.empty() || !b.appId.empty()) return !a.appId.empty() && a.appId == b.appId;
    return PathKey(a.executable) == PathKey(b.executable);
}
} // namespace

std::wstring PathKey(const std::wstring& path) {
    std::wstring key = path;
    std::replace(key.begin(), key.end(), L'/', L'\\');
    if (!key.empty()) {
        std::wstring lower(key.size(), L'\0');
        if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, key.data(),
            static_cast<int>(key.size()), lower.data(), static_cast<int>(lower.size()), nullptr, nullptr, 0)) {
            key = std::move(lower);
        }
    }
    return key;
}

LaunchEntry ResolveEntry(const std::wstring& path) {
    if (path.empty()) throw std::runtime_error("Empty launch target");
    LaunchEntry entry;
    entry.target = path;
    entry.label = std::filesystem::path(path).stem().wstring();
    entry.iconPath = path;
    const auto extension = PathKey(std::filesystem::path(path).extension().wstring());
    if (extension == L".lnk") {
        entry.shellLaunch = true;
        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> file;
        if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(link.GetAddressOf()))) || FAILED(link.As(&file)) ||
            FAILED(file->Load(path.c_str(), STGM_READ))) throw std::runtime_error("Cannot read shortcut");
        wchar_t buffer[32768]{};
        WIN32_FIND_DATAW data{};
        if (SUCCEEDED(link->GetPath(buffer, static_cast<int>(std::size(buffer)), &data, SLGP_RAWPATH))) {
            wchar_t expanded[32768]{};
            const DWORD written = ExpandEnvironmentStringsW(buffer, expanded, static_cast<DWORD>(std::size(expanded)));
            entry.executable = written && written <= std::size(expanded) ? expanded : buffer;
        }
        if (SUCCEEDED(link->GetArguments(buffer, static_cast<int>(std::size(buffer))))) entry.arguments = buffer;
        if (SUCCEEDED(link->GetWorkingDirectory(buffer, static_cast<int>(std::size(buffer))))) entry.workingDirectory = buffer;
        if (PathKey(std::filesystem::path(entry.executable).extension().wstring()) == L".exe") {
            entry.iconPath = entry.executable;
        }
        int iconIndex = 0;
        if (SUCCEEDED(link->GetIconLocation(buffer, static_cast<int>(std::size(buffer)), &iconIndex)) && buffer[0]) {
            wchar_t expanded[32768]{};
            const DWORD written = ExpandEnvironmentStringsW(buffer, expanded, static_cast<DWORD>(std::size(expanded)));
            entry.iconPath = written && written <= std::size(expanded) ? expanded : buffer;
            entry.iconIndex = iconIndex;
        }
        ComPtr<IPropertyStore> store;
        if (SUCCEEDED(link.As(&store))) entry.appId = PropertyAppId(store.Get());
        link->GetShowCmd(&entry.showCommand);
        ComPtr<IShellLinkDataList> dataList;
        DWORD flags = 0;
        if (SUCCEEDED(link.As(&dataList)) && SUCCEEDED(dataList->GetFlags(&flags))) {
            entry.shellLaunch = (flags & (SLDF_RUNAS_USER | SLDF_HAS_DARWINID | SLDF_RUN_WITH_SHIMLAYER)) != 0;
        }
        const auto resolvedExtension = PathKey(std::filesystem::path(entry.executable).extension().wstring());
        entry.destination = entry.appId.empty() && resolvedExtension != L".exe";
    } else {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        entry.destination = (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) ||
            (extension != L".exe" && path.rfind(L"shell:AppsFolder\\", 0) != 0);
        if (!entry.destination) entry.executable = path;
    }
    if (entry.label.empty()) entry.label = path;
    return entry;
}

std::vector<LaunchEntry> DefaultPins() {
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    std::vector<LaunchEntry> result;
    const auto add = [&](const std::wstring& path, const wchar_t* label) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        auto entry = ResolveEntry(path);
        entry.label = label;
        result.push_back(std::move(entry));
    };
    add(std::wstring(windows) + L"\\explorer.exe", L"File Explorer");
    result.push_back(SettingsEntry());
    const auto registered = [&](const wchar_t* name, const wchar_t* label) {
        const auto key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + name;
        for (const auto hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
            wchar_t path[32768]{};
            DWORD bytes = sizeof(path);
            if (RegGetValueW(hive, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
                nullptr, path, &bytes) == ERROR_SUCCESS && path[0]) {
                add(path, label);
                break;
            }
        }
    };
    registered(L"msedge.exe", L"Microsoft Edge");
    registered(L"Code.exe", L"Visual Studio Code");
    registered(L"devenv.exe", L"Visual Studio");
    add(std::wstring(windows) + L"\\System32\\cmd.exe", L"Command Prompt");
    add(std::wstring(windows) + L"\\System32\\notepad.exe", L"Notepad");
    result.push_back(RecycleBinEntry());
    return result;
}

bool IsRecycleBin(const LaunchEntry& entry) {
    return PathKey(entry.target) == PathKey(recycleBinTarget);
}

bool IsSettingsEntry(const LaunchEntry& entry) {
    return IsSettingsLaunchEntry(entry);
}

bool IsTerminalEntry(const LaunchEntry& entry) {
    const auto executable = entry.executable.empty() ? entry.target : entry.executable;
    if (executable.empty()) return false;
    wchar_t windows[MAX_PATH]{};
    const UINT length = GetWindowsDirectoryW(windows, static_cast<UINT>(std::size(windows)));
    if (!length || length >= std::size(windows)) return false;
    const auto system32 = std::wstring(windows) + L"\\System32\\cmd.exe";
    const auto syswow64 = std::wstring(windows) + L"\\SysWOW64\\cmd.exe";
    return PathKey(executable) == PathKey(system32) || PathKey(executable) == PathKey(syswow64);
}

bool IsShowDesktopEntry(const LaunchEntry& entry) {
    return entry.systemAction == SystemAction::ShowDesktop || PathKey(entry.target) == PathKey(showDesktopTarget);
}

bool IsProtectedPin(const LaunchEntry& entry) {
    return IsRecycleBin(entry) || IsSettingsEntry(entry) || IsShowDesktopEntry(entry);
}

bool InsertUserPin(std::vector<LaunchEntry>& pins, const LaunchEntry& entry, std::size_t destination) {
    if (entry.target.empty() || IsProtectedPin(entry) || pins.size() >= maximumPinnedItems || destination > pins.size()) return false;
    if (std::any_of(pins.begin(), pins.end(), [&](const LaunchEntry& pin) { return SameLaunch(pin, entry); })) return false;
    const auto firstUser = std::find_if(pins.begin(), pins.end(), [](const LaunchEntry& pin) {
        return !IsProtectedPin(pin) || IsRecycleBin(pin);
    });
    const auto recycle = std::find_if(pins.begin(), pins.end(), IsRecycleBin);
    if (destination < static_cast<std::size_t>(firstUser - pins.begin()) ||
        destination > static_cast<std::size_t>(recycle - pins.begin())) return false;
    pins.insert(pins.begin() + destination, entry);
    return true;
}

bool MoveUserPin(std::vector<LaunchEntry>& pins, const LaunchEntry& entry, std::size_t destination) {
    const auto found = std::find_if(pins.begin(), pins.end(), [&](const LaunchEntry& pin) { return SameLaunch(pin, entry); });
    if (found == pins.end() || IsProtectedPin(*found) || destination >= pins.size() || IsProtectedPin(pins[destination])) return false;
    const auto source = static_cast<std::size_t>(found - pins.begin());
    if (source == destination) return false;
    if (source < destination) std::rotate(pins.begin() + source, pins.begin() + source + 1, pins.begin() + destination + 1);
    else std::rotate(pins.begin() + destination, pins.begin() + source, pins.begin() + source + 1);
    return true;
}

bool EnsureSystemPins(std::vector<LaunchEntry>& pins, bool addSettings, bool addShowDesktop) {
    const auto original = pins;
    std::vector<LaunchEntry> ordered;
    ordered.reserve(pins.size() + 2);
    std::optional<LaunchEntry> recycle;
    std::optional<LaunchEntry> settings;
    std::optional<LaunchEntry> showDesktop;
    for (const auto& pin : pins) {
        if (IsRecycleBin(pin)) {
            if (!recycle) recycle = pin;
        } else if (IsSettingsLaunchEntry(pin)) {
            if (!settings) settings = pin;
        } else if (IsShowDesktopEntry(pin)) {
            if (!showDesktop) showDesktop = pin;
        } else {
            ordered.push_back(pin);
        }
    }
    const auto ordinaryCount = ordered.size();
    if (addSettings) ordered.push_back(settings ? *settings : SettingsEntry());
    if (addShowDesktop) ordered.push_back(showDesktop.value_or(ShowDesktopEntry()));
    // Keep system shortcuts at the far left without changing the order of user pins.
    std::rotate(ordered.begin(), ordered.begin() + ordinaryCount, ordered.end());
    if (recycle) ordered.push_back(*recycle);
    else ordered.push_back(RecycleBinEntry());
    if (ordered.size() > maximumPinnedItems) throw std::runtime_error("Maximum 34 pinned items");
    const bool changed = ordered != original;
    pins = std::move(ordered);
    return changed;
}

std::vector<LaunchEntry> LoadPins(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return DefaultPins();
    if (GetPrivateProfileIntW(L"Pins", L"Version", 0, path.c_str()) != 1) {
        throw std::runtime_error("Unsupported pins.ini version; keep a backup before editing it");
    }
    const UINT count = GetPrivateProfileIntW(L"Pins", L"Count", 0, path.c_str());
    if (count > maximumPinnedItems) throw std::runtime_error("Too many pinned entries");
    const bool migrateFolderShortcut = GetPrivateProfileIntW(L"Pins", L"FolderShortcutMigrated", 0, path.c_str()) != 1;
    std::vector<LaunchEntry> entries;
    for (UINT i = 0; i < count; ++i) {
        const auto section = L"Item" + std::to_wstring(i);
        LaunchEntry entry;
        entry.label = ReadString(path, section, L"Label");
        entry.target = ReadString(path, section, L"Target");
        entry.arguments = ReadString(path, section, L"Arguments");
        entry.workingDirectory = ReadString(path, section, L"WorkingDirectory");
        entry.executable = ReadString(path, section, L"Executable");
        entry.iconPath = ReadString(path, section, L"Icon");
        entry.appId = ReadString(path, section, L"AppId");
        entry.iconIndex = static_cast<int>(GetPrivateProfileIntW(section.c_str(), L"IconIndex", 0, path.c_str()));
        entry.shellLaunch = GetPrivateProfileIntW(section.c_str(), L"ShellLaunch", 0, path.c_str()) != 0;
        entry.showCommand = static_cast<int>(GetPrivateProfileIntW(section.c_str(), L"ShowCommand", SW_SHOWNORMAL, path.c_str()));
        entry.destination = GetPrivateProfileIntW(section.c_str(), L"Destination", 0, path.c_str()) != 0;
        const auto action = ReadString(path, section, L"Action");
        entry.systemAction = action == L"ShowDesktop" ? SystemAction::ShowDesktop : SystemAction::None;
        if (entry.target.empty()) throw std::runtime_error("Missing pinned target");
        // Remove the old built-in once; custom folders become ordinary, editable pins.
        if ((migrateFolderShortcut || action == L"FolderShortcut") && IsLegacyDownloadsEntry(entry)) continue;
        entries.push_back(std::move(entry));
    }
    return entries;
}

void SavePins(const std::filesystem::path& path, const std::vector<LaunchEntry>& pins) {
    if (pins.size() > maximumPinnedItems) throw std::runtime_error("Maximum 34 pinned items");
    std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += L".tmp";
    struct Cleanup { std::filesystem::path path; ~Cleanup() { DeleteFileW(path.c_str()); } } cleanup{temp};
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        const unsigned char bom[] = {0xff, 0xfe};
        out.write(reinterpret_cast<const char*>(bom), sizeof(bom));
        if (!out) throw std::runtime_error("Cannot create pinned settings");
    }
    const auto writeSection = [&](const std::wstring& section,
        const std::vector<std::pair<std::wstring, std::wstring>>& values) {
        std::wstring block;
        for (const auto& [name, value] : values) {
            if (value.size() > 30000 || value.find_first_of(L"\r\n") != std::wstring::npos) {
                throw std::runtime_error("Pinned setting is too long or contains a newline");
            }
            // Quotes preserve leading/trailing spaces and embedded argument quotes in Win32 INI files.
            block += name + L"=\"" + value + L"\"";
            block.push_back(L'\0');
        }
        block.push_back(L'\0');
        if (!WritePrivateProfileSectionW(section.c_str(), block.c_str(), temp.c_str())) {
            throw std::runtime_error("Cannot write pinned settings");
        }
    };
    writeSection(L"Pins", {{L"Version", L"1"}, {L"Count", std::to_wstring(pins.size())},
        {L"FolderShortcutMigrated", L"1"}});
    for (std::size_t i = 0; i < pins.size(); ++i) {
        const auto section = L"Item" + std::to_wstring(i);
        const auto& entry = pins[i];
        std::vector<std::pair<std::wstring, std::wstring>> values{
            {L"Label", entry.label}, {L"Target", entry.target}, {L"Arguments", entry.arguments},
            {L"WorkingDirectory", entry.workingDirectory}, {L"Executable", entry.executable},
            {L"Icon", entry.iconPath}, {L"AppId", entry.appId},
            {L"IconIndex", std::to_wstring(entry.iconIndex)},
            {L"ShellLaunch", entry.shellLaunch ? L"1" : L"0"},
            {L"ShowCommand", std::to_wstring(entry.showCommand)},
            {L"Destination", entry.destination ? L"1" : L"0"}};
        if (entry.systemAction == SystemAction::ShowDesktop) {
            values.emplace_back(L"Action", L"ShowDesktop");
        }
        writeSection(section, values);
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, temp.c_str());
    if (MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return;
    DWORD error = GetLastError();
    if (error == ERROR_NOT_SAME_DEVICE) {
        // Some redirected/encrypted profile environments reject even same-directory renames.
        // This fallback is not atomic; retain a last-good backup before allowing a copy.
        auto backup = path;
        backup += L".bak";
        const bool existed = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (existed && !CopyFileW(path.c_str(), backup.c_str(), FALSE)) {
            throw std::runtime_error("Cannot back up pinned settings; original left unchanged");
        }
        if (MoveFileExW(temp.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH | MOVEFILE_COPY_ALLOWED)) return;
        error = GetLastError();
        if (existed && !CopyFileW(backup.c_str(), path.c_str(), FALSE)) {
            throw std::runtime_error("Cannot restore pinned settings; last-good copy is pins.ini.bak");
        }
    }
    throw std::runtime_error("Cannot replace pinned settings (Windows error " + std::to_string(error) + ")");
}

bool SameLaunch(const LaunchEntry& a, const LaunchEntry& b) {
    return a.systemAction == b.systemAction && PathKey(a.target) == PathKey(b.target) && a.arguments == b.arguments;
}

std::vector<AppWindow> EnumerateAppWindows() {
    WindowEnumeration enumeration;
    if (!EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&enumeration))) {
        throw std::runtime_error("Cannot enumerate application windows");
    }
    return std::move(enumeration.windows);
}

std::vector<DockItem> MergeApplications(const std::vector<LaunchEntry>& pins,
    const std::vector<AppWindow>& windows, std::size_t limit) {
    std::vector<DockItem> result;
    const bool hasRecycleBin = std::any_of(pins.begin(), pins.end(), IsRecycleBin);
    for (const auto& pin : pins) if (!IsRecycleBin(pin)) result.push_back({pin, true, {}});
    for (const auto& window : windows) {
        // An explicit shortcut identity wins over a generic executable pin.
        auto match = std::find_if(result.begin(), result.end(), [&](const DockItem& item) {
            return !item.entry.appId.empty() && Matches(item.entry, window);
        });
        if (match == result.end()) match = std::find_if(result.begin(), result.end(), [&](const DockItem& item) {
            return item.pinned ? Matches(item.entry, window) : SameGroup(item.windows.front(), window);
        });
        if (match != result.end()) match->windows.push_back(window);
        else if (result.size() + static_cast<std::size_t>(hasRecycleBin) < limit) {
            LaunchEntry entry;
            entry.executable = entry.iconPath = window.executable;
            entry.appId = window.appId;
            entry.target = window.packaged ? L"shell:AppsFolder\\" + entry.appId : entry.executable;
            entry.label = std::filesystem::path(window.executable).stem().wstring();
            if (entry.label.empty()) entry.label = window.title;
            result.push_back({std::move(entry), false, {window}});
        }
    }
    const auto recycle = std::find_if(pins.begin(), pins.end(), IsRecycleBin);
    if (recycle != pins.end()) result.push_back({*recycle, true, {}});
    return result;
}

bool ActivateAppWindow(const AppWindow& window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window.handle, &pid);
    if (!IsWindow(window.handle) || pid != window.processId) return false;
    if (IsIconic(window.handle)) ShowWindowAsync(window.handle, SW_RESTORE);
    if (SetForegroundWindow(window.handle)) return true;
    FLASHWINFO flash{sizeof(flash), window.handle, FLASHW_TRAY, 2, 0};
    FlashWindowEx(&flash);
    return false;
}

bool RequestCloseAppWindows(const DockItem& item) {
    bool requested = false;
    for (const auto& window : item.windows) {
        if (!window.handle || !IsWindow(window.handle)) continue;
        DWORD processId = 0;
        GetWindowThreadProcessId(window.handle, &processId);
        if (processId == window.processId && PostMessageW(window.handle, WM_CLOSE, 0, 0)) {
            requested = true;
        }
    }
    return requested;
}

bool LaunchApplication(HWND owner, const LaunchEntry& entry, DWORD& error) {
    if (IsShowDesktopEntry(entry)) return ShowDesktop(error);
    const bool shortcut = PathKey(std::filesystem::path(entry.target).extension().wstring()) == L".lnk";
    LaunchEntry effective = entry;
    if (shortcut) {
        try { effective = ResolveEntry(entry.target); }
        catch (const std::exception&) { error = ERROR_FILE_NOT_FOUND; return false; }
    }
    const auto& executable = shortcut ? effective.executable : effective.target;
    if (!effective.shellLaunch && !effective.destination &&
        PathKey(std::filesystem::path(executable).extension().wstring()) == L".exe" &&
        GetFileAttributesW(executable.c_str()) != INVALID_FILE_ATTRIBUTES) {
        // Launch simple executable entries without loading the Shell execution stack into the Dock.
        std::wstring command = L"\"" + executable + L"\"";
        if (!effective.arguments.empty()) command += L" " + effective.arguments;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = static_cast<WORD>(effective.showCommand);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
            effective.workingDirectory.empty() ? nullptr : effective.workingDirectory.c_str(), &startup, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            error = ERROR_SUCCESS;
            return true;
        }
        error = GetLastError();
        if (error != ERROR_ELEVATION_REQUIRED) return false;
    }
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.hwnd = owner;
    info.lpVerb = L"open";
    info.lpFile = entry.target.c_str();
    info.lpParameters = shortcut || entry.arguments.empty() ? nullptr : entry.arguments.c_str();
    info.lpDirectory = entry.workingDirectory.empty() ? nullptr : entry.workingDirectory.c_str();
    info.nShow = SW_SHOWNORMAL;
    const bool result = ShellExecuteExW(&info) != FALSE;
    error = result ? ERROR_SUCCESS : GetLastError();
    return result;
}

bool ShowDesktop(DWORD& error) {
    ComPtr<IShellDispatch> shell;
    HRESULT result = CoCreateInstance(CLSID_Shell, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(shell.GetAddressOf()));
    // MinimizeAll keeps repeated clicks from restoring windows, unlike ToggleDesktop.
    if (SUCCEEDED(result)) result = shell->MinimizeAll();
    error = SUCCEEDED(result) ? ERROR_SUCCESS : static_cast<DWORD>(result);
    return SUCCEEDED(result);
}

thread_local HWND WindowEvents::receiver_ = nullptr;
thread_local UINT WindowEvents::message_ = 0;
thread_local UINT WindowEvents::attentionMessage_ = 0;
thread_local UINT WindowEvents::shellMessage_ = 0;
thread_local bool WindowEvents::posted_ = false;
thread_local bool WindowEvents::refreshNeeded_ = false;
WindowEvents::~WindowEvents() { Stop(); }
void WindowEvents::Start(HWND receiver, UINT message, UINT attentionMessage) {
    Stop();
    hooks_.reserve(7);
    receiver_ = receiver;
    message_ = message;
    attentionMessage_ = attentionMessage;
    const UINT shell = RegisterWindowMessageW(L"SHELLHOOK");
    if (shell && RegisterShellHookWindow(receiver)) shellMessage_ = shell;
    else OutputDebugStringW(L"Nuvio could not register for Shell window flash notifications.\n");
    for (const auto range : {std::pair{EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE},
        std::pair{EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
        std::pair{EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
        std::pair{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        std::pair{EVENT_SYSTEM_ALERT, EVENT_SYSTEM_ALERT},
        std::pair{EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE},
        std::pair{EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE}}) {
        const DWORD flags = WINEVENT_OUTOFCONTEXT | (range.first == EVENT_SYSTEM_FOREGROUND ? 0 : WINEVENT_SKIPOWNPROCESS);
        const auto hook = SetWinEventHook(range.first, range.second, nullptr, OnEvent, 0, 0,
            flags);
        if (!hook) { Stop(); throw std::runtime_error("Window event hook creation failed"); }
        hooks_.push_back(hook);
    }
}
void WindowEvents::Stop() {
    if (shellMessage_) DeregisterShellHookWindow(receiver_);
    shellMessage_ = 0;
    for (const auto hook : hooks_) UnhookWinEvent(hook);
    hooks_.clear();
    receiver_ = nullptr;
    attentionMessage_ = 0;
    posted_ = false;
    refreshNeeded_ = false;
}
bool WindowEvents::DispatchShell(UINT message, WPARAM event, LPARAM window) {
    if (!shellMessage_ || message != shellMessage_) return false;
    if (event == HSHELL_FLASH && window) PostMessageW(receiver_, attentionMessage_, HSHELL_FLASH, window);
    return true;
}
bool WindowEvents::Acknowledge() {
    posted_ = false;
    return std::exchange(refreshNeeded_, false);
}
void CALLBACK WindowEvents::OnEvent(HWINEVENTHOOK, DWORD event, HWND window,
    LONG object, LONG child, DWORD, DWORD) {
    if (!window || !receiver_) return;
    if (event == EVENT_SYSTEM_ALERT) {
        PostMessageW(receiver_, attentionMessage_, 0, reinterpret_cast<LPARAM>(window));
        return;
    }
    if (event >= EVENT_OBJECT_DESTROY && (object != OBJID_WINDOW || child != CHILDID_SELF)) return;
    if (event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_HIDE) {
        wchar_t type[64]{};
        GetClassNameW(window, type, static_cast<int>(std::size(type)));
        if (wcscmp(type, L"Shell_TrayWnd") == 0 || wcscmp(type, L"Shell_SecondaryTrayWnd") == 0) {
            PostMessageW(receiver_, taskbarPositionChangedMessage, 0, reinterpret_cast<LPARAM>(window));
            return;
        }
    }
    if ((event == EVENT_OBJECT_LOCATIONCHANGE || event == EVENT_OBJECT_NAMECHANGE) && window != GetForegroundWindow()) return;
    // Child-control layout changes cannot alter the Dock's app list or fullscreen state.
    if (event >= EVENT_OBJECT_DESTROY) {
        const HWND root = GetAncestor(window, GA_ROOT);
        if (root && root != window) return;
        if (event != EVENT_OBJECT_DESTROY) {
            const auto ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
            if (ex & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) return;
            if (GetWindow(window, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return;
        }
    }
    refreshNeeded_ |= event != EVENT_OBJECT_LOCATIONCHANGE && event != EVENT_OBJECT_NAMECHANGE;
    if (!posted_) posted_ = PostMessageW(receiver_, message_, 0, 0) != FALSE;
}
} // namespace dock
