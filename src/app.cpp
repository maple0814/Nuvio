#include "app.hpp"
#include "profile_store.hpp"
#include "resource_ids.h"
#include "settings_theme.hpp"
#include "version.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <powrprof.h>
#include <winver.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

namespace dock {
namespace {
constexpr UINT_PTR hideTimer = 2;
constexpr UINT_PTR labelTimer = 3;
constexpr UINT_PTR testTimer = 4;
constexpr UINT_PTR displayTimer = 5;
constexpr UINT_PTR applicationTimer = 6;
constexpr UINT_PTR monitorEdgeTimer = 7;
constexpr UINT_PTR monitorPositionTimer = 8;
constexpr UINT_PTR updateTimer = 9;
constexpr UINT_PTR dockClockTimer = 10;
constexpr UINT_PTR statusBarTimer = 11;
constexpr UINT_PTR attentionTimer = 12;
constexpr UINT_PTR taskbarHideTimer = 13;
constexpr UINT_PTR statusBarChangeTimer = 14;
constexpr UINT updateIntervalMs = 24 * 60 * 60 * 1000;
constexpr float dockClockWidth = 128.0f;
constexpr UINT applicationChanged = WM_APP + 1;
constexpr UINT trayIconMessage = WM_APP + 6;
constexpr UINT statusBarAppBarMessage = WM_APP + 55;
constexpr UINT statusBarApplicationIconReady = WM_APP + 56;
constexpr UINT statusBarMetadataReady = WM_APP + 57;
static_assert(systemTrayChangedMessage != quickSearchFilesMessage);
constexpr UINT testDockStateMessage = WM_APP + 49;
constexpr UINT_PTR statusBarApplicationTool = 0x10000;
constexpr UINT_PTR statusBarPowerTool = 0x10001, statusBarDesktopTool = 0x10002;
constexpr int statusBarLeftMargin = 6, statusBarPowerWidth = 28, statusBarActionWidth = 32, statusBarActionGap = 4;
constexpr int statusBarApplicationLabelInset = 32;
constexpr UINT trayIconId = 1;
constexpr GUID trayIconGuid{0xe958f320, 0xc465, 0x49c1, {0x8a, 0x2a, 0xf2, 0xa2, 0x85, 0xfb, 0xa7, 0xb8}};
constexpr UINT settingsMenuCommand = 12;
constexpr UINT endTaskMenuCommand = 13;
constexpr UINT taskbarStateMask = ABS_AUTOHIDE | ABS_ALWAYSONTOP;
constexpr wchar_t windowClass[] = L"WinDock.VisualPrototype";
constexpr wchar_t statusBarWindowClass[] = L"WinDock.StatusBar";
constexpr wchar_t startupRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t startupRunValue[] = L"Nuvio";

enum class PowerAction : UINT { Lock = 1, Sleep, SignOut, Restart, ShutDown };

bool RunPowerAction(PowerAction action) {
    constexpr DWORD reason = SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED;
    if (action == PowerAction::Lock) return LockWorkStation() != FALSE;
    if (action == PowerAction::SignOut) return ExitWindowsEx(EWX_LOGOFF, reason) != FALSE;

    TOKEN_PRIVILEGES request{}, previous{};
    request.PrivilegeCount = 1;
    request.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (!LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &request.Privileges[0].Luid)) return false;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    DWORD bytes = sizeof(previous);
    bool success = false;
    if (AdjustTokenPrivileges(token, FALSE, &request, sizeof(previous), &previous, &bytes) && GetLastError() == ERROR_SUCCESS) {
        if (action == PowerAction::Sleep) success = SetSuspendState(FALSE, FALSE, FALSE) != FALSE;
        else success = ExitWindowsEx(action == PowerAction::Restart ? EWX_REBOOT : EWX_POWEROFF, reason) != FALSE;
        AdjustTokenPrivileges(token, FALSE, &previous, 0, nullptr, nullptr);
    }
    CloseHandle(token);
    return success;
}

COLORREF StatusBarForeground(D2D1_COLOR_F tint, float opacity, const std::vector<COLORREF>& backdrops) {
    const auto channel = [](float srgb) {
        return srgb <= 0.04045f ? srgb / 12.92f : std::pow((srgb + 0.055f) / 1.055f, 2.4f);
    };
    const auto luminance = [&](float red, float green, float blue) {
        return 0.2126f * channel(red) + 0.7152f * channel(green) + 0.0722f * channel(blue);
    };
    const auto contrast = [](float background, bool white) {
        return white ? 1.05f / (background + 0.05f) : (background + 0.05f) / 0.05f;
    };
    float blackContrast = std::numeric_limits<float>::max();
    float whiteContrast = std::numeric_limits<float>::max();
    const auto consider = [&](float red, float green, float blue) {
        const auto brightness = luminance(std::lerp(red, tint.r, opacity),
            std::lerp(green, tint.g, opacity), std::lerp(blue, tint.b, opacity));
        blackContrast = std::min(blackContrast, contrast(brightness, false));
        whiteContrast = std::min(whiteContrast, contrast(brightness, true));
    };
    if (backdrops.empty()) consider(tint.r, tint.g, tint.b);
    else for (const auto backdrop : backdrops) {
        const auto color = glass::Color(backdrop);
        consider(color.r, color.g, color.b);
    }
    return whiteContrast > blackContrast ? RGB(255, 255, 255) : RGB(0, 0, 0);
}

std::wstring WindowTitle(HWND window) {
    wchar_t title[1024]{};
    return {title, static_cast<std::size_t>(GetWindowTextW(window, title, static_cast<int>(std::size(title))))};
}

IconSpec ReadApplicationMetadata(const LaunchEntry& entry) {
    IconSpec icon{L"", entry.iconPath, SIID_APPLICATION, false, entry.iconIndex};
    if (!entry.appId.empty()) {
        const std::wstring path = L"shell:AppsFolder\\" + entry.appId;
        Microsoft::WRL::ComPtr<IShellItem> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
            PWSTR name = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name))) {
                const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(name, CoTaskMemFree);
                if (name && *name) icon.label = name;
            }
            icon.path = path;
            return icon;
        }
    }
    if (entry.executable.empty()) return icon;
    const DWORD size = GetFileVersionInfoSizeW(entry.executable.c_str(), nullptr);
    if (!size) return icon;
    std::vector<BYTE> version(size);
    if (!GetFileVersionInfoW(entry.executable.c_str(), 0, size, version.data())) return icon;
    struct Translation { WORD language, codePage; };
    void* translations = nullptr;
    UINT bytes = 0;
    if (VerQueryValueW(version.data(), L"\\VarFileInfo\\Translation", &translations, &bytes)) {
        const auto* values = static_cast<const Translation*>(translations);
        for (UINT index = 0; index < bytes / sizeof(Translation); ++index) {
            wchar_t property[64]{};
            swprintf_s(property, L"\\StringFileInfo\\%04x%04x\\FileDescription",
                values[index].language, values[index].codePage);
            void* description = nullptr;
            UINT length = 0;
            if (VerQueryValueW(version.data(), property, &description, &length) && length > 1) {
                icon.label.assign(static_cast<const wchar_t*>(description), length - 1);
                break;
            }
        }
    }
    return icon;
}

bool ClearTaskbarRecoveryRecord(const std::filesystem::path& configPath) {
    WritePrivateProfileStringW(L"Dock", L"TaskbarOverride", L"0", configPath.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, configPath.c_str());
    return GetPrivateProfileIntW(L"Dock", L"TaskbarOverride", 1, configPath.c_str()) == 0;
}

bool PointerOverTaskbar(HWND primary) {
    POINT cursor{};
    if (!GetCursorPos(&cursor)) return false;
    const auto containsCursor = [cursor](HWND bar) {
        RECT bounds{};
        return IsWindowVisible(bar) && GetWindowRect(bar, &bounds) && PtInRect(&bounds, cursor);
    };
    if (containsCursor(primary)) return true;
    HWND secondary = nullptr;
    while ((secondary = FindWindowExW(nullptr, secondary, L"Shell_SecondaryTrayWnd", nullptr))) {
        if (containsCursor(secondary)) return true;
    }
    return false;
}

void FormatDockClock(Language language, bool fullWeekday, wchar_t (&timeText)[9], wchar_t (&dateWeekdayText)[40]) {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    swprintf_s(timeText, L"%02d:%02d:%02d", time.wHour, time.wMinute, time.wSecond);
    static constexpr const wchar_t* englishDays[]{L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"};
    static constexpr const wchar_t* englishFullDays[]{L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"};
    static constexpr const wchar_t* chineseDays[]{L"周日", L"周一", L"周二", L"周三", L"周四", L"周五", L"周六"};
    static constexpr const wchar_t* chineseFullDays[]{L"星期日", L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六"};
    const auto& days = language == Language::Chinese ? (fullWeekday ? chineseFullDays : chineseDays)
        : (fullWeekday ? englishFullDays : englishDays);
    swprintf_s(dateWeekdayText, L"%02d/%02d  %ls", time.wMonth, time.wDay, days[time.wDayOfWeek]);
}

std::wstring Environment(const wchar_t* variable) {
    const DWORD size = GetEnvironmentVariableW(variable, nullptr, 0);
    if (!size) return {};
    std::wstring result(size, L'\0');
    const DWORD written = GetEnvironmentVariableW(variable, result.data(), size);
    if (!written || written >= size) return {};
    result.resize(written);
    return result;
}

std::wstring RegisteredApplication(const wchar_t* executable) {
    const std::wstring key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + executable;
    for (const auto hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        DWORD bytes = 0;
        if (RegGetValueW(hive, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
            nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes < sizeof(wchar_t)) continue;
        std::wstring path(bytes / sizeof(wchar_t), L'\0');
        if (RegGetValueW(hive, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ,
            nullptr, path.data(), &bytes) == ERROR_SUCCESS) {
            path.resize(wcslen(path.c_str()));
            return path;
        }
    }
    return {};
}

std::vector<IconSpec> PreviewIcons(std::size_t count) {
    const auto windows = Environment(L"SystemRoot");
    const auto programs = Environment(L"ProgramFiles");
    const auto programs32 = Environment(L"ProgramFiles(x86)");
    const auto local = Environment(L"LOCALAPPDATA");
    auto code = RegisteredApplication(L"Code.exe");
    if (code.empty()) code = local + L"\\Programs\\Microsoft VS Code\\Code.exe";
    const std::vector<IconSpec> source{
        {L"File Explorer", windows + L"\\explorer.exe", SIID_FOLDER, true},
        {L"Microsoft Edge", programs32 + L"\\Microsoft\\Edge\\Application\\msedge.exe", SIID_WORLD, false},
        {L"Visual Studio Code", code, SIID_APPLICATION, true},
        {L"Command Prompt", windows + L"\\System32\\cmd.exe", SIID_APPLICATION, false},
        {L"Visual Studio", programs + L"\\Microsoft Visual Studio\\18\\Community\\Common7\\IDE\\devenv.exe", SIID_APPLICATION, false},
        {L"Settings", windows + L"\\ImmersiveControlPanel\\SystemSettings.exe", SIID_APPLICATION, false, 0, IDR_ICON_SETTINGS},
        {L"Notepad", windows + L"\\System32\\notepad.exe", SIID_DOCNOASSOC, true},
        {L"Recycle Bin", L"::{645FF040-5081-101B-9F08-00AA002F954E}", SIID_RECYCLER, false, 0, IDR_ICON_RECYCLE_BIN},
        {L"Task Manager", windows + L"\\System32\\Taskmgr.exe", SIID_APPLICATION, false},
        {L"Show Desktop", L"windock:show-desktop", SIID_DESKTOPPC, false, 0, IDR_ICON_DESKTOP},
        {L"Remote Desktop", windows + L"\\System32\\mstsc.exe", SIID_APPLICATION, false},
        {L"Character Map", windows + L"\\System32\\charmap.exe", SIID_APPLICATION, false},
        {L"Registry Editor", windows + L"\\regedit.exe", SIID_APPLICATION, false},
        {L"System Information", windows + L"\\System32\\msinfo32.exe", SIID_APPLICATION, false},
        {L"Resource Monitor", windows + L"\\System32\\resmon.exe", SIID_APPLICATION, false},
        {L"PowerShell", windows + L"\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", SIID_APPLICATION, false},
        {L"Magnifier", windows + L"\\System32\\Magnify.exe", SIID_APPLICATION, false},
        {L"On-Screen Keyboard", windows + L"\\System32\\osk.exe", SIID_APPLICATION, false},
        {L"Windows Media Player", programs + L"\\Windows Media Player\\wmplayer.exe", SIID_APPLICATION, false}
    };
    std::vector<IconSpec> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) result.push_back(source[i % source.size()]);
    return result;
}

} // namespace

// Keep just the latest foreground request while Shell or a network path is busy.
class App::ApplicationMetadata {
    static bool SameSource(const LaunchEntry& first, const LaunchEntry& second) {
        return first.appId == second.appId && first.executable == second.executable &&
            first.iconPath == second.iconPath && first.iconIndex == second.iconIndex;
    }
    struct State {
        std::mutex mutex;
        std::condition_variable_any wake;
        std::optional<LaunchEntry> pending;
        std::list<std::pair<LaunchEntry, IconSpec>> recent;
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();
    std::jthread worker_;
public:
    explicit ApplicationMetadata(HWND receiver) : worker_([state = state_, receiver](std::stop_token stop) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(initialized)) return;
        while (!stop.stop_requested()) {
            std::unique_lock lock(state->mutex);
            if (!state->wake.wait(lock, stop, [&] { return state->pending.has_value(); })) break;
            auto entry = std::move(*state->pending);
            state->pending.reset();
            lock.unlock();
            try {
                auto metadata = ReadApplicationMetadata(entry);
                lock.lock();
                if (stop.stop_requested()) break;
                if (state->pending && SameSource(*state->pending, entry)) state->pending.reset();
                state->recent.emplace_front(std::move(entry), std::move(metadata));
                if (state->recent.size() > 128) state->recent.pop_back();
                if (!state->pending) PostMessageW(receiver, statusBarMetadataReady, 0, 0);
            } catch (...) {
                OutputDebugStringW(L"Nuvio could not read foreground application metadata.\n");
            }
        }
        CoUninitialize();
    }) {}
    ~ApplicationMetadata() {
        std::lock_guard lock(state_->mutex);
        worker_.request_stop();
        worker_.detach();
    }
    IconSpec Get(const LaunchEntry& entry, Language language) {
        if (entry.label.empty()) return {Texts(language).statusBarDesktopLabel, {}, SIID_DESKTOPPC, false, 0, IDR_ICON_DESKTOP};
        if (_wcsicmp(std::filesystem::path(entry.executable).filename().c_str(), L"explorer.exe") == 0)
            return {Texts(language).statusBarExplorerLabel, {}, SIID_FOLDER, false, 0, IDR_ICON_FOLDER};
        std::lock_guard lock(state_->mutex);
        auto& recent = state_->recent;
        const auto cached = std::find_if(recent.begin(), recent.end(), [&](const auto& item) { return SameSource(item.first, entry); });
        if (cached != recent.end()) {
            state_->pending.reset();
            recent.splice(recent.begin(), recent, cached);
            auto icon = cached->second;
            if (icon.label.empty()) icon.label = entry.label;
            return icon;
        }
        state_->pending = entry;
        state_->wake.notify_one();
        return {entry.label, entry.iconPath, SIID_APPLICATION, false, entry.iconIndex};
    }
};

void ParseOptions(Options& options) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) throw std::runtime_error("Command line parsing failed");
    struct Arguments { wchar_t** value; ~Arguments() { LocalFree(value); } } owner{argv};
    for (int i = 1; i < argc; ++i) {
        if (std::wstring_view(argv[i]) == L"--smoke-test") options.smokeTest = true;
    }
    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i];
        const auto value = [&]() -> std::wstring {
            if (++i >= argc) throw std::runtime_error("Missing command line value");
            return argv[i];
        };
        if (argument == L"--smoke-test") options.smokeTest = true;
        else if (argument == L"--track-applications") options.trackApplications = true;
        else if (argument == L"--items") {
            const auto text = value();
            std::size_t end = 0;
            options.itemCount = std::stoul(text, &end);
            if (end != text.size()) throw std::runtime_error("Invalid item count");
        } else if (argument == L"--duration") {
            const auto text = value();
            std::size_t end = 0;
            options.duration = std::stof(text, &end);
            if (end != text.size()) throw std::runtime_error("Invalid test duration");
        } else if (argument == L"--test-scale") {
            const auto text = value();
            std::size_t end = 0;
            options.testScale = std::stof(text, &end);
            if (end != text.size()) throw std::runtime_error("Invalid test scale");
        } else if (argument == L"--profile-directory") {
            options.profileDirectory = value();
            if (!options.profileDirectory.is_absolute()) throw std::runtime_error("Profile directory must be absolute");
        } else if (argument == L"--report") options.report = value();
        else throw std::runtime_error("Unknown command line option");
    }
    if (options.itemCount < 1 || options.itemCount > 32) throw std::runtime_error("Item count must be 1..32");
    if (!std::isfinite(options.duration) || options.duration < 10 || options.duration > 28800) {
        throw std::runtime_error("Test duration must be 10..28800 seconds");
    }
    if (options.testScale && (!std::isfinite(*options.testScale) || *options.testScale < 0.5f || *options.testScale > 3)) {
        throw std::runtime_error("Test scale must be 0.5..3");
    }
    if (!options.smokeTest && (options.testScale || !options.report.empty() || options.trackApplications)) {
        throw std::runtime_error("Test scale, tracking benchmark and report require --smoke-test");
    }
}

App::App(Options options) : options_(std::move(options)) {}

App::~App() {
    shuttingDown_ = true;
    dockHotkey_.Reset();
    taskManagerHotkey_.Reset();
    taskManager_.reset();
    quickSearch_.reset();
    installedAppScanThread_.request_stop();
    ConfigureMonitorInput(false);
    DestroyRemoteTriggers();
    DestroyStatusBar();
    RemoveTrayIcon();
    if (trayIcon_) DestroyIcon(trayIcon_);
    trayIcon_ = nullptr;
    RestoreTaskbarState();
    windowEvents_.Stop();
    if (recycleRegistration_) SHChangeNotifyDeregister(recycleRegistration_);
    if (animationClock_) CloseHandle(animationClock_);
    if (settingsWindow_ && IsWindow(settingsWindow_)) DestroyWindow(settingsWindow_);
    if (window_ && IsWindow(window_)) DestroyWindow(window_);
}

void App::LoadSettings() {
    if (options_.smokeTest) {
        if (options_.trackApplications) {
            for (const auto& spec : PreviewIcons(options_.itemCount)) {
                auto entry = ResolveEntry(spec.path);
                entry.label = spec.label;
                pins_.push_back(std::move(entry));
            }
        }
        return;
    }
    auto profile = options_.profileDirectory;
    if (profile.empty()) {
#if WINDOCK_PORTABLE
        std::wstring executable(32768, L'\0');
        const DWORD capacity = static_cast<DWORD>(executable.size());
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(), capacity);
        if (length == 0 || length >= capacity) throw std::runtime_error("Cannot find the portable executable directory");
        executable.resize(length);
        profile = std::filesystem::path(executable).parent_path() / L"WinDockData";
#else
        PWSTR local = nullptr;
        Check(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local), "Local app data");
        profile = std::filesystem::path(local) / L"WinDock";
        CoTaskMemFree(local);
#endif
    }
    configPath_ = profile / L"prototype.ini";
    RecoverTaskbarOverride();
    const int language = GetPrivateProfileIntW(L"Dock", L"Language", 0, configPath_.c_str());
    language_ = language == static_cast<int>(Language::Chinese) ? Language::Chinese : Language::English;
    autoHide_ = GetPrivateProfileIntW(L"Dock", L"AutoHide", 0, configPath_.c_str()) != 0;
    hideWindowsTaskbar_ = GetPrivateProfileIntW(L"Dock", L"HideWindowsTaskbar", 0, configPath_.c_str()) != 0;
    taskbarDockOnly_ = GetPrivateProfileIntW(L"Dock", L"TaskbarDockOnly", 0, configPath_.c_str()) == 1;
    showTrayIcon_ = GetPrivateProfileIntW(L"Dock", L"ShowTrayIcon", 1, configPath_.c_str()) != 0;
    followMouseMonitor_ = GetPrivateProfileIntW(L"Dock", L"FollowMouseMonitor", 1, configPath_.c_str()) != 0;
    quickSearchEnabled_ = GetPrivateProfileIntW(L"Dock", L"QuickSearchEnabled", 0, configPath_.c_str()) != 0;
    clipboardEnabled_ = GetPrivateProfileIntW(L"Dock", L"SearchClipboardEnabled", 0, configPath_.c_str()) != 0;
    const int clipboardPosition = GetPrivateProfileIntW(L"Dock", L"ClipboardPosition",
        static_cast<int>(ClipboardPosition::BottomRight), configPath_.c_str());
    clipboardPosition_ = clipboardPosition >= static_cast<int>(ClipboardPosition::TopLeft) &&
        clipboardPosition <= static_cast<int>(ClipboardPosition::Center) ?
        static_cast<ClipboardPosition>(clipboardPosition) : ClipboardPosition::BottomRight;
    searchHorizontal_ = GetPrivateProfileIntW(L"Dock", L"SearchHorizontal", 0, configPath_.c_str()) != 0;
    searchWidth_ = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Dock", L"SearchWidth", defaultSearchWidth, configPath_.c_str())),
        minSearchWidth, maxSearchWidth);
    const UINT searchTheme = GetPrivateProfileIntW(L"Dock", L"SearchTheme", 0, configPath_.c_str());
    searchTheme_ = searchTheme <= static_cast<UINT>(SearchTheme::Dark) ? static_cast<SearchTheme>(searchTheme) : SearchTheme::System;
    const auto loadShortcut = [&](Hotkey& shortcut, const wchar_t* modifiersKey, const wchar_t* virtualKey, const wchar_t* doubleTapKey) {
        const UINT modifiers = GetPrivateProfileIntW(L"Dock", modifiersKey, static_cast<INT>(shortcut.modifiers), configPath_.c_str());
        const UINT key = GetPrivateProfileIntW(L"Dock", virtualKey, static_cast<INT>(shortcut.key), configPath_.c_str());
        if (ValidSearchHotkey(modifiers, key)) {
            shortcut.modifiers = modifiers;
            shortcut.key = key;
        }
        shortcut.doubleTap = GetPrivateProfileIntW(L"Dock", doubleTapKey, 0, configPath_.c_str()) != 0;
    };
    loadShortcut(searchShortcut_, L"SearchHotkeyModifiers", L"SearchHotkeyKey", L"SearchHotkeyDoubleTap");
    loadShortcut(clipboardShortcut_, L"ClipboardHotkeyModifiers", L"ClipboardHotkeyKey", L"ClipboardHotkeyDoubleTap");
    loadShortcut(dockShortcut_, L"DockHotkeyModifiers", L"DockHotkeyKey", L"DockHotkeyDoubleTap");
    loadShortcut(taskManagerShortcut_, L"TaskManagerHotkeyModifiers", L"TaskManagerHotkeyKey", L"TaskManagerHotkeyDoubleTap");
    taskManagerEnabled_ = GetPrivateProfileIntW(L"Dock", L"TaskManagerEnabled", 1, configPath_.c_str()) != 0;
    wchar_t searchDirectory[32768]{};
    GetPrivateProfileStringW(L"Dock", L"SearchAppDirectory", L"", searchDirectory, 32768, configPath_.c_str());
    searchAppDirectory_ = searchDirectory;
    GetPrivateProfileStringW(L"Dock", L"ClipboardHistoryDirectory", L"", searchDirectory, 32768, configPath_.c_str());
    clipboardDirectory_ = searchDirectory;
    clipboardRetention_.days = GetPrivateProfileIntW(L"Dock", L"ClipboardRetentionDays", 0, configPath_.c_str());
    clipboardRetention_.bytes = GetPrivateProfileIntW(L"Dock", L"ClipboardRetentionMiB", 0, configPath_.c_str()) * 1048576ULL;
    if (!clipboardDirectory_.is_absolute()) clipboardDirectory_.clear();
    if (clipboardDirectory_.empty()) clipboardEnabled_ = false;
    const UINT size = GetPrivateProfileIntW(L"Dock", L"IconSize", 54, configPath_.c_str());
    requestedIconSize_ = static_cast<float>(std::clamp(size, 36u, 72u));
    const UINT opacity = GetPrivateProfileIntW(L"Dock", L"Opacity", 80, configPath_.c_str());
    appearance_.opacity = static_cast<float>(std::clamp(opacity, 20u, 100u));
    const int borderOpacity = static_cast<int>(GetPrivateProfileIntW(L"Dock", L"BorderOpacity", 76, configPath_.c_str()));
    appearance_.borderOpacity = static_cast<float>(std::clamp(borderOpacity, 0, 100));
    const UINT radius = GetPrivateProfileIntW(L"Dock", L"CornerRadius", 19, configPath_.c_str());
    appearance_.cornerRadius = static_cast<float>(std::clamp(radius, 0u, 36u));
    const UINT color = GetPrivateProfileIntW(L"Dock", L"BackgroundColor",
        static_cast<int>(appearance_.background), configPath_.c_str());
    appearance_.background = static_cast<COLORREF>(color & 0x00ffffffu);
    appearance_.material = static_cast<Material>(std::clamp(GetPrivateProfileIntW(L"Dock", L"Material", 1, configPath_.c_str()), 0u, 2u));
    glass::SetMaterial(appearance_.material);
    avoidFullscreen_ = GetPrivateProfileIntW(L"Dock", L"AvoidFullscreen", 1, configPath_.c_str()) != 0;
    wchar_t monitor[128]{};
    GetPrivateProfileStringW(L"Dock", L"Monitor", L"", monitor, 128, configPath_.c_str());
    monitorDevice_ = monitor;
    const auto pinsPath = configPath_.parent_path() / L"pins.ini";
    pins_ = LoadPins(pinsPath);
    const int savedSettings = GetPrivateProfileIntW(L"Dock", L"ShowSettingsItem", -1, configPath_.c_str());
    showSettings_ = savedSettings < 0 ? true : savedSettings != 0;
    showDesktop_ = GetPrivateProfileIntW(L"Dock", L"ShowDesktopItem", 0, configPath_.c_str()) != 0;
    showDockClock_ = GetPrivateProfileIntW(L"Dock", L"ShowDockClock", 0, configPath_.c_str()) != 0;
    dockClockOnLeft_ = GetPrivateProfileIntW(L"Dock", L"DockClockOnLeft", 0, configPath_.c_str()) != 0;
    dockClockFullWeekday_ = GetPrivateProfileIntW(L"Dock", L"DockClockFullWeekday", 0, configPath_.c_str()) != 0;
    showStatusBar_ = GetPrivateProfileIntW(L"Dock", L"ShowStatusBar", 1, configPath_.c_str()) != 0;
    showStatusBarTray_ = GetPrivateProfileIntW(L"Dock", L"StatusBarTrayIcons", 1, configPath_.c_str()) != 0;
    showStatusBarIcon_ = GetPrivateProfileIntW(L"Dock", L"ShowStatusBarIcon", 1, configPath_.c_str()) != 0;
    showStatusBarApplication_ = GetPrivateProfileIntW(L"Dock", L"ShowStatusBarApplication", 1, configPath_.c_str()) != 0;
    showStatusBarWindowTitle_ = GetPrivateProfileIntW(L"Dock", L"ShowStatusBarWindowTitle", 0, configPath_.c_str()) != 0;
    statusBarAppearance_.material = static_cast<Material>(std::clamp(
        GetPrivateProfileIntW(L"Dock", L"StatusBarMaterial", 1, configPath_.c_str()), 0u, 2u));
    statusBarAppearance_.opacity = static_cast<float>(std::clamp(
        GetPrivateProfileIntW(L"Dock", L"StatusBarOpacity", 74, configPath_.c_str()), 0u, 100u));
    statusBarAppearance_.background = NearestStatusBarBackground(GetPrivateProfileIntW(L"Dock", L"StatusBarBackgroundColor",
        RGB(246, 247, 249), configPath_.c_str()) & 0x00ffffffu);
    const bool pinsChanged = EnsureSystemPins(pins_, showSettings_, showDesktop_);
    if (!std::filesystem::exists(pinsPath) || pinsChanged ||
        GetPrivateProfileIntW(L"Pins", L"FolderShortcutMigrated", 0, pinsPath.c_str()) != 1) SavePins(pinsPath, pins_);
    if (!WritePrivateProfileStringW(L"Dock", L"FolderPath", nullptr, configPath_.c_str()) ||
        !WritePrivateProfileStringW(L"Dock", L"ShowDownloadsItem", nullptr, configPath_.c_str())) {
        throw std::runtime_error("Cannot migrate Dock settings");
    }
}

void App::RecoverTaskbarOverride() {
    if (GetPrivateProfileIntW(L"Dock", L"TaskbarOverride", 0, configPath_.c_str()) == 0) return;
    const UINT original = GetPrivateProfileIntW(L"Dock", L"TaskbarOriginalState", 0, configPath_.c_str());
    const UINT applied = GetPrivateProfileIntW(L"Dock", L"TaskbarAppliedState", 0, configPath_.c_str());
    if (!FindWindowW(L"Shell_TrayWnd", nullptr)) return;
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    const UINT current = static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &data));
    const UINT currentFlags = current & taskbarStateMask;
    if (currentFlags == (applied & taskbarStateMask) || currentFlags == (original & taskbarStateMask)) {
        data.lParam = static_cast<LPARAM>(original);
        if (!SHAppBarMessage(ABM_SETSTATE, &data)) {
            throw std::runtime_error("Could not recover the previous Windows taskbar state");
        }
    }
    if (!ClearTaskbarRecoveryRecord(configPath_)) {
        throw std::runtime_error("Could not clear the taskbar recovery record");
    }
}

void App::SetTaskbarAutoHide(bool enabled) {
    KillTimer(window_, taskbarHideTimer);
    if (enabled) {
        if (originalTaskbarState_) return;
        const HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (!primary) throw std::runtime_error("The Windows taskbar is unavailable");
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        const UINT original = static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &data));
        // Explorer can stay expanded indefinitely when auto-hide starts under
        // the pointer. Wait for it to leave before changing the shell state.
        if (!(original & ABS_AUTOHIDE) && PointerOverTaskbar(primary)) {
            if (!SetTimer(window_, taskbarHideTimer, 120, nullptr)) throw std::runtime_error("Taskbar timer failed");
            return;
        }
        const UINT applied = original | ABS_AUTOHIDE;
        std::filesystem::create_directories(configPath_.parent_path());
        const auto originalText = std::to_wstring(original);
        const auto appliedText = std::to_wstring(applied);
        if (!WritePrivateProfileStringW(L"Dock", L"TaskbarOriginalState", originalText.c_str(), configPath_.c_str()) ||
            !WritePrivateProfileStringW(L"Dock", L"TaskbarAppliedState", appliedText.c_str(), configPath_.c_str()) ||
            !WritePrivateProfileStringW(L"Dock", L"TaskbarOverride", L"1", configPath_.c_str())) {
            throw std::runtime_error("Could not save the taskbar recovery record");
        }
        WritePrivateProfileStringW(nullptr, nullptr, nullptr, configPath_.c_str());
        originalTaskbarState_ = original;
        appliedTaskbarState_ = applied;
        data.lParam = static_cast<LPARAM>(applied);
        if (!SHAppBarMessage(ABM_SETSTATE, &data)) {
            RestoreTaskbarState();
            throw std::runtime_error("Windows did not enable taskbar auto-hide");
        }
        return;
    }
    RestoreTaskbarState();
    if (originalTaskbarState_) throw std::runtime_error("Could not restore the previous Windows taskbar state");
}

void App::RestoreTaskbarState() noexcept {
    if (!originalTaskbarState_) return;
    bool restored = false;
    if (FindWindowW(L"Shell_TrayWnd", nullptr)) {
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        const UINT current = static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &data));
        const UINT currentFlags = current & taskbarStateMask;
        const UINT originalFlags = *originalTaskbarState_ & taskbarStateMask;
        if (currentFlags != (appliedTaskbarState_ & taskbarStateMask) && currentFlags != originalFlags) {
            // A later change made in Windows Settings takes precedence over our snapshot.
            restored = true;
        } else {
            data.lParam = static_cast<LPARAM>(*originalTaskbarState_);
            restored = SHAppBarMessage(ABM_SETSTATE, &data) != FALSE;
        }
    }
    if (restored && !configPath_.empty()) {
        if (ClearTaskbarRecoveryRecord(configPath_)) {
            originalTaskbarState_.reset();
            appliedTaskbarState_ = 0;
        }
    } else if (!restored) {
        OutputDebugStringW(L"Nuvio could not restore the Windows taskbar state; recovery data was retained.\n");
    }
}

void App::SaveSettings() {
    if (options_.smokeTest) return;
    const auto size = std::to_wstring(static_cast<int>(requestedIconSize_));
    const auto opacity = std::to_wstring(static_cast<int>(appearance_.opacity));
    const auto borderOpacity = std::to_wstring(static_cast<int>(appearance_.borderOpacity));
    const auto radius = std::to_wstring(static_cast<int>(appearance_.cornerRadius));
    const auto color = std::to_wstring(static_cast<unsigned int>(appearance_.background));
    const auto material = std::to_wstring(static_cast<int>(appearance_.material));
    const auto language = std::to_wstring(static_cast<int>(language_));
    SaveProfileSectionAtomic(configPath_, L"Dock", {
        {L"Monitor", monitorDevice_}, {L"AvoidFullscreen", avoidFullscreen_ ? L"1" : L"0"},
        {L"Material", material}, {L"AutoHide", autoHide_ ? L"1" : L"0"},
        {L"HideWindowsTaskbar", hideWindowsTaskbar_ ? L"1" : L"0"},
        {L"TaskbarDockOnly", taskbarDockOnly_ ? L"1" : L"0"},
        {L"ShowTrayIcon", showTrayIcon_ ? L"1" : L"0"},
        {L"QuickSearchEnabled", quickSearchEnabled_ ? L"1" : L"0"},
        {L"TaskManagerEnabled", taskManagerEnabled_ ? L"1" : L"0"},
        {L"TaskManagerHotkeyModifiers", std::to_wstring(taskManagerShortcut_.modifiers)},
        {L"TaskManagerHotkeyKey", std::to_wstring(taskManagerShortcut_.key)},
        {L"TaskManagerHotkeyDoubleTap", taskManagerShortcut_.doubleTap ? L"1" : L"0"},
        {L"SearchClipboardEnabled", clipboardEnabled_ ? L"1" : L"0"},
        {L"ClipboardPosition", std::to_wstring(static_cast<int>(clipboardPosition_))},
        {L"ClipboardHistoryDirectory", clipboardDirectory_.wstring()},
        {L"ClipboardRetentionDays", std::to_wstring(clipboardRetention_.days)},
        {L"ClipboardRetentionMiB", std::to_wstring(clipboardRetention_.bytes / 1048576)},
        {L"DockHotkeyModifiers", std::to_wstring(dockShortcut_.modifiers)},
        {L"DockHotkeyKey", std::to_wstring(dockShortcut_.key)},
        {L"DockHotkeyDoubleTap", dockShortcut_.doubleTap ? L"1" : L"0"},
        {L"ClipboardHotkeyModifiers", std::to_wstring(clipboardShortcut_.modifiers)},
        {L"ClipboardHotkeyKey", std::to_wstring(clipboardShortcut_.key)},
        {L"ClipboardHotkeyDoubleTap", clipboardShortcut_.doubleTap ? L"1" : L"0"},
        {L"SearchHorizontal", searchHorizontal_ ? L"1" : L"0"},
        {L"SearchWidth", std::to_wstring(searchWidth_)}, {L"SearchTheme", std::to_wstring(static_cast<int>(searchTheme_))},
        {L"SearchHotkeyModifiers", std::to_wstring(searchShortcut_.modifiers)},
        {L"SearchHotkeyKey", std::to_wstring(searchShortcut_.key)},
        {L"SearchHotkeyDoubleTap", searchShortcut_.doubleTap ? L"1" : L"0"},
        {L"SearchAppDirectory", searchAppDirectory_.wstring()},
        {L"FollowMouseMonitor", followMouseMonitor_ ? L"1" : L"0"},
        {L"ShowDockClock", showDockClock_ ? L"1" : L"0"},
        {L"DockClockOnLeft", dockClockOnLeft_ ? L"1" : L"0"},
        {L"DockClockFullWeekday", dockClockFullWeekday_ ? L"1" : L"0"},
        {L"ShowStatusBar", showStatusBar_ ? L"1" : L"0"},
        {L"StatusBarTrayIcons", showStatusBarTray_ ? L"1" : L"0"},
        {L"ShowStatusBarIcon", showStatusBarIcon_ ? L"1" : L"0"},
        {L"ShowStatusBarApplication", showStatusBarApplication_ ? L"1" : L"0"},
        {L"ShowStatusBarWindowTitle", showStatusBarWindowTitle_ ? L"1" : L"0"},
        {L"StatusBarMaterial", std::to_wstring(static_cast<int>(statusBarAppearance_.material))},
        {L"StatusBarOpacity", std::to_wstring(static_cast<int>(statusBarAppearance_.opacity))},
        {L"StatusBarBackgroundColor", std::to_wstring(statusBarAppearance_.background)},
        {L"IconSize", size}, {L"Opacity", opacity}, {L"BorderOpacity", borderOpacity},
        {L"CornerRadius", radius}, {L"BackgroundColor", color}, {L"Language", language},
        {L"ShowSettingsItem", showSettings_ ? L"1" : L"0"},
        {L"ShowDesktopItem", showDesktop_ ? L"1" : L"0"}});
}

void App::ApplyAppearance() {
    glass::SetMaterial(appearance_.material);
    renderer_.SetAppearance(appearance_);
    Render();
}

void App::SetDockClock(bool enabled, bool onLeft, bool fullWeekday) {
    const bool wasEnabled = showDockClock_;
    const bool wasOnLeft = dockClockOnLeft_;
    const bool wasFullWeekday = dockClockFullWeekday_;
    if (enabled == wasEnabled && onLeft == wasOnLeft && fullWeekday == wasFullWeekday) return;
    const bool needsLayout = enabled != wasEnabled || (enabled && onLeft != wasOnLeft);
    const bool starting = enabled && !wasEnabled;
    if (starting && !SetTimer(window_, dockClockTimer, 1000, nullptr)) {
        throw std::runtime_error("Dock clock timer creation failed");
    }
    const auto refresh = [this, needsLayout] {
        if (needsLayout) {
            transition_ = 1;
            const LONG previousOrigin = origin_.x;
            ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST));
            const float offset = static_cast<float>(previousOrigin - origin_.x) / scale_;
            animatedPointerX_ += offset;
            pointerX_ += offset;
        }
        if (needsLayout || showDockClock_) Render();
    };
    showDockClock_ = enabled;
    dockClockOnLeft_ = onLeft;
    dockClockFullWeekday_ = fullWeekday;
    try {
        refresh();
        CommitPanelSettings();
    } catch (...) {
        showDockClock_ = wasEnabled;
        dockClockOnLeft_ = wasOnLeft;
        dockClockFullWeekday_ = wasFullWeekday;
        if (starting) KillTimer(window_, dockClockTimer);
        refresh();
        throw;
    }
    if (wasEnabled && !enabled) KillTimer(window_, dockClockTimer);
}

bool App::UpdateTrayIcon(bool shellRestarted) {
    if (options_.smokeTest || !showTrayIcon_) { RemoveTrayIcon(); return true; }
    if (shellRestarted) trayIconAdded_ = false;
    if (trayIconAdded_) return true;
    if (!window_) return false;
    if (!EnsureTrayIcon()) return false;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window_;
    data.uID = trayIconId;
    data.guidItem = trayIconGuid;
    data.uFlags = NIF_GUID | NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = trayIconMessage;
    data.hIcon = trayIcon_;
    wcscpy_s(data.szTip, L"Nuvio");
    // MODIFY makes repeated shell-created notifications safe if the icon still exists.
    if (!Shell_NotifyIconW(NIM_ADD, &data) && !Shell_NotifyIconW(NIM_MODIFY, &data)) {
        return false;
    }
    trayIconAdded_ = true;
    data.uVersion = NOTIFYICON_VERSION_4;
    trayIconVersion4_ = Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
    return true;
}

bool App::EnsureTrayIcon() {
    if (trayIcon_) return true;
    trayIcon_ = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_WINDOCK),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    return trayIcon_ != nullptr;
}

bool App::LaunchAtStartupEnabled() {
    DWORD bytes = 0;
    return RegGetValueW(HKEY_CURRENT_USER, startupRunKey, startupRunValue,
        RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, nullptr, &bytes) == ERROR_SUCCESS &&
        bytes > sizeof(wchar_t);
}

bool App::SetLaunchAtStartup(bool enabled) {
    HKEY key = nullptr;
    if (enabled) {
        std::wstring executable(32768, L'\0');
        const DWORD capacity = static_cast<DWORD>(executable.size());
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(), capacity);
        if (length == 0 || length >= capacity) return false;
        executable.resize(length);
        const std::wstring command = L"\"" + executable + L"\"";

        if (RegCreateKeyExW(HKEY_CURRENT_USER, startupRunKey, 0, nullptr, 0, KEY_SET_VALUE,
            nullptr, &key, nullptr) != ERROR_SUCCESS) return false;
        const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
        const LSTATUS status = RegSetValueExW(key, startupRunValue, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(command.c_str()), bytes);
        RegCloseKey(key);
        return status == ERROR_SUCCESS;
    }

    const LSTATUS openStatus = RegOpenKeyExW(HKEY_CURRENT_USER, startupRunKey, 0, KEY_SET_VALUE, &key);
    if (openStatus == ERROR_FILE_NOT_FOUND) return true;
    if (openStatus != ERROR_SUCCESS) return false;
    const LSTATUS deleteStatus = RegDeleteValueW(key, startupRunValue);
    RegCloseKey(key);
    return deleteStatus == ERROR_SUCCESS || deleteStatus == ERROR_FILE_NOT_FOUND;
}

void App::RemoveTrayIcon() noexcept {
    if (trayIconAdded_) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window_;
        data.uID = trayIconId;
        data.guidItem = trayIconGuid;
        data.uFlags = NIF_GUID;
        Shell_NotifyIconW(NIM_DELETE, &data);
    }
    trayIconAdded_ = trayIconVersion4_ = false;
}

void App::CreateStatusBar() {
    ConfigureStatusBars();
}

void App::DestroyStatusBarWindow(StatusBar& bar) noexcept {
    if (bar.tooltip) DestroyWindow(bar.tooltip);
    bar.tooltip = nullptr;
    if (std::exchange(bar.registered, false)) SHAppBarMessage(ABM_REMOVE, &bar.appBar);
    if (bar.window && IsWindow(bar.window)) DestroyWindow(bar.window);
    bar.window = nullptr;
    bar.surface.reset();
    bar.glass.reset();
}

void App::DestroyStatusBar() noexcept {
    const bool wasConfiguring = std::exchange(configuringStatusBars_, true);
    if (window_) KillTimer(window_, statusBarTimer);
    systemTray_.reset();
    statusBarApplicationIcons_.reset();
    applicationMetadata_.reset();
    statusBarApplicationIcon_ = {};
    for (auto& bar : statusBars_) DestroyStatusBarWindow(*bar);
    statusBars_.clear();
    statusBarIcons_.clear();
    configuringStatusBars_ = wasConfiguring;
}

bool App::RegisterStatusBarAppBar(StatusBar& bar) {
    if (!bar.window) return false;
    if (bar.registered) return true;
    bar.appBar = {};
    bar.appBar.cbSize = sizeof(bar.appBar);
    bar.appBar.hWnd = bar.window;
    bar.appBar.uCallbackMessage = statusBarAppBarMessage;
    bar.registered = SHAppBarMessage(ABM_NEW, &bar.appBar) != FALSE;
    return bar.registered;
}

void App::ConfigureStatusBars() {
    if (!showStatusBar_ || options_.smokeTest || configuringStatusBars_ || shuttingDown_) return;
    struct Guard {
        App& app;
        ~Guard() {
            app.configuringStatusBars_ = false;
            if (app.closeRequested_ && !app.initializing_ && !app.configuring_) PostMessageW(app.window_, WM_CLOSE, 0, 0);
        }
    } guard{*this};
    configuringStatusBars_ = true;
    const bool starting = statusBars_.empty();
    if (starting) GetLocalTime(&statusBarTime_);

    std::vector<HMONITOR> monitors;
    if (!EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
        reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(monitor);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&monitors))) throw std::runtime_error("Status bar monitor enumeration failed");

    std::erase_if(statusBars_, [&](auto& bar) {
        if (std::find(monitors.begin(), monitors.end(), bar->monitor) != monitors.end()) return false;
        DestroyStatusBarWindow(*bar);
        return true;
    });
    if (!EnsureTrayIcon()) throw std::runtime_error("Status bar icon could not be loaded");
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StatusBarWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = statusBarWindowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throw std::runtime_error("Status bar window class registration failed");
    }
    for (const auto monitor : monitors) {
        auto found = std::find_if(statusBars_.begin(), statusBars_.end(), [&](const auto& bar) { return bar->monitor == monitor; });
        if (found == statusBars_.end()) {
            auto state = std::make_unique<StatusBar>();
            state->app = this;
            state->monitor = monitor;
            statusBars_.push_back(std::move(state));
            auto& bar = *statusBars_.back();
            bar.window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                statusBarWindowClass, L"Nuvio status bar", WS_POPUP, 0, 0, 1, 1,
                nullptr, nullptr, wc.hInstance, &bar);
            if (!bar.window) throw std::runtime_error("Status bar window creation failed");
            bar.glass = std::make_unique<glass::Session>();
            bar.tooltip = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0, 0, 0, bar.window, nullptr, wc.hInstance, nullptr);
            if (bar.tooltip) SendMessageW(bar.tooltip, TTM_SETMAXTIPWIDTH, 0, 360);
            const auto corners = DWMWCP_DONOTROUND;
            DwmSetWindowAttribute(bar.window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
            ConfigureStatusBar(bar);
        } else {
            ConfigureStatusBar(**found);
        }
    }
    if (starting) {
        if (!SetTimer(window_, statusBarTimer, 1000, nullptr)) throw std::runtime_error("Status bar timer creation failed");
    }
    ApplyStatusBarAppearance();
}

void App::ConfigureStatusBar(StatusBar& bar) {
    if (!bar.window || !showStatusBar_) return;
    if (!RegisterStatusBarAppBar(bar)) {
        ShowWindow(bar.window, SW_HIDE);
        throw std::runtime_error("Status bar could not register with the Windows shell");
    }
    MONITORINFO info{sizeof(info)};
    // A disconnected display is removed on the next display-change notification.
    if (!GetMonitorInfoW(bar.monitor, &info)) {
        SetTimer(window_, displayTimer, 100, nullptr);
        return;
    }

    const int provisionalHeight = MulDiv(34, static_cast<int>(GetDpiForWindow(bar.window)), 96);
    SetWindowPos(bar.window, HWND_TOPMOST, info.rcMonitor.left, info.rcMonitor.top,
        info.rcMonitor.right - info.rcMonitor.left, provisionalHeight,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    const int height = MulDiv(34, static_cast<int>(GetDpiForWindow(bar.window)), 96);

    bar.appBar.uEdge = ABE_TOP;
    bar.appBar.rc = {info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.top + height};
    SHAppBarMessage(ABM_QUERYPOS, &bar.appBar);
    bar.appBar.rc.bottom = bar.appBar.rc.top + height;
    if (!SHAppBarMessage(ABM_SETPOS, &bar.appBar)) {
        if (!GetMonitorInfoW(bar.monitor, &info)) {
            SetTimer(window_, displayTimer, 100, nullptr);
            return;
        }
        throw std::runtime_error("Windows could not position the status bar");
    }
    bar.bounds = bar.appBar.rc;
    bar.fullscreen = FullscreenOnMonitor(bar.monitor);
    SetWindowPos(bar.window, HWND_TOPMOST, bar.bounds.left, bar.bounds.top,
        bar.bounds.right - bar.bounds.left, bar.bounds.bottom - bar.bounds.top,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | (bar.fullscreen ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
}

void App::InvalidateStatusBars() {
    for (const auto& bar : statusBars_) {
        if (bar->window) InvalidateRect(bar->window, nullptr, FALSE);
    }
}

void App::ApplyStatusBarAppearance() {
    if (statusBars_.empty()) return;
    settingsTheme::RefreshPalette();
    if (showStatusBarTray_ && !systemTray_) systemTray_ = std::make_unique<SystemTray>(window_);
    if (!showStatusBarTray_) systemTray_.reset();
    if ((showStatusBarApplication_ || showStatusBarIcon_) && !statusBarApplicationIcons_) {
        statusBarApplicationIcons_ = std::make_unique<ListIconCache>(window_, statusBarApplicationIconReady);
    }
    if (!showStatusBarApplication_ && !showStatusBarIcon_) statusBarApplicationIcons_.reset();
    if (statusBarNuvioIcon_.path.empty()) {
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length && length < path.size()) {
            path.resize(length);
            statusBarNuvioIcon_.path = std::move(path);
        }
    }
    UpdateStatusBarIcons();
    LayoutStatusBars();
    InvalidateStatusBars();
}

bool App::StatusBarIconEnabled(const SystemTrayIcon& icon) const {
    return icon.active && icon.visibleInTaskbar && icon.image &&
        GetPrivateProfileIntW(L"StatusBarTrayIcons", icon.key.c_str(), 1, configPath_.c_str()) != 0;
}

void App::UpdateStatusBarIcons() {
    UpdateTraySettings();
    std::vector<SystemTrayIcon> icons;
    if (systemTray_) {
        for (auto& icon : systemTray_->Icons()) {
            if (!StatusBarIconEnabled(icon)) continue;
            const auto& id = icon.identifier;
            const bool duplicate = std::any_of(icons.begin(), icons.end(), [&](const auto& other) {
                if (icon.toolbar || other.toolbar) return icon.key == other.key;
                const auto& otherId = other.identifier;
                if (id.guidItem != GUID_NULL) return id.guidItem == otherId.guidItem;
                return id.hWnd == otherId.hWnd && id.uID == otherId.uID;
            });
            if (!duplicate) icons.push_back(std::move(icon));
        }
    }
    const bool same = icons.size() == statusBarIcons_.size() && std::equal(icons.begin(), icons.end(), statusBarIcons_.begin(),
        [](const auto& first, const auto& second) {
            return first.key == second.key && first.tooltip == second.tooltip && first.image == second.image &&
                first.executablePath == second.executablePath &&
                first.identifier.hWnd == second.identifier.hWnd && first.identifier.uID == second.identifier.uID &&
                first.identifier.guidItem == second.identifier.guidItem;
        });
    if (same) return;
    // Layout removes tooltip pointers before releasing the previous strings.
    auto previous = std::move(statusBarIcons_);
    statusBarIcons_ = std::move(icons);
    LayoutStatusBars();
    InvalidateStatusBars();
}

void App::LayoutStatusBars() {
    // Match the visible icon list even when one display has less horizontal space.
    auto count = statusBarIcons_.size();
    for (const auto& bar : statusBars_) {
        RECT client{};
        GetClientRect(bar->window, &client);
        const auto pixel = [&](int dip) { return MulDiv(dip, static_cast<int>(GetDpiForWindow(bar->window)), 96); };
        const LONG clockRight = std::max(0L, client.right - pixel(showStatusBarIcon_ ? 60 : 16));
        const LONG trayRight = std::max(0L, clockRight - pixel(86)) - pixel(12);
        const int actionsWidth = statusBarLeftMargin + statusBarPowerWidth + statusBarActionWidth + 2 * statusBarActionGap;
        const LONG available = std::max(0L, trayRight - pixel(actionsWidth + (showStatusBarApplication_ ? 144 : 0)));
        count = std::min(count, static_cast<std::size_t>(available / std::max(1, pixel(30))));
    }
    for (auto& bar : statusBars_) LayoutStatusBar(*bar, count);
}

void App::LayoutStatusBar(StatusBar& bar, std::size_t iconCount) {
    if (!bar.window) return;
    RECT client{};
    GetClientRect(bar.window, &client);
    const auto pixel = [&](int dip) { return MulDiv(dip, static_cast<int>(GetDpiForWindow(bar.window)), 96); };
    bar.trayBounds = showStatusBarIcon_
        ? RECT{std::max(0L, client.right - pixel(48)), 0, client.right - pixel(8), client.bottom} : RECT{};
    const LONG clockRight = std::max(0L, client.right - pixel(showStatusBarIcon_ ? 60 : 16));
    bar.clockBounds = {std::max(0L, clockRight - pixel(86)), 0, clockRight, client.bottom};
    if (bar.tooltip) {
        const auto count = SendMessageW(bar.tooltip, TTM_GETTOOLCOUNT, 0, 0);
        for (LRESULT index = count; index > 0; --index) {
            TOOLINFOW tool{sizeof(tool)};
            SendMessageW(bar.tooltip, TTM_ENUMTOOLSW, static_cast<WPARAM>(index - 1), reinterpret_cast<LPARAM>(&tool));
            SendMessageW(bar.tooltip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        }
    }
    bar.iconBounds.clear();
    const LONG trayRight = bar.clockBounds.left - pixel(12);
    const auto count = iconCount;
    for (std::size_t index = 0; index < count; ++index) {
        const LONG right = trayRight - pixel(30) * static_cast<LONG>(count - index - 1);
        const RECT rectangle{right - pixel(30), 0, right, client.bottom};
        bar.iconBounds.push_back(rectangle);
        if (bar.tooltip) {
            TOOLINFOW tool{sizeof(tool)};
            tool.uFlags = TTF_SUBCLASS;
            tool.hwnd = bar.window;
            tool.uId = index + 1;
            tool.rect = rectangle;
            tool.lpszText = statusBarIcons_[index].tooltip.data();
            SendMessageW(bar.tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
        }
    }
    bar.hovered = -1;
    bar.trayHovered = false;
    LayoutStatusBarApplication(bar);
}

void App::LayoutStatusBarApplication(StatusBar& bar) {
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd = bar.window;
    for (const auto id : {statusBarPowerTool, statusBarApplicationTool, statusBarDesktopTool}) {
        tool.uId = id;
        if (bar.tooltip) SendMessageW(bar.tooltip, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
    const auto addTool = [&](UINT_PTR id, RECT bounds, const wchar_t* text) {
        if (!bar.tooltip || IsRectEmpty(&bounds)) return;
        tool.uId = id;
        tool.uFlags = TTF_SUBCLASS;
        tool.rect = bounds;
        tool.lpszText = const_cast<wchar_t*>(text);
        SendMessageW(bar.tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    };
    bar.applicationBounds = {};
    bar.titleLeft = 0;
    bar.applicationHovered = false;
    bar.powerHovered = false;
    bar.desktopHovered = false;

    constexpr int titleGap = 14;
    const auto pixel = [&](int dip) { return MulDiv(dip, static_cast<int>(GetDpiForWindow(bar.window)), 96); };
    const LONG right = (bar.iconBounds.empty() ? bar.clockBounds.left : bar.iconBounds.front().left) - pixel(8);
    const LONG actionWidth = pixel(statusBarActionWidth), powerWidth = pixel(statusBarPowerWidth), gap = pixel(statusBarActionGap);
    const LONG powerLeft = pixel(statusBarLeftMargin), powerRight = powerLeft + powerWidth;
    const LONG left = powerRight + gap;
    const LONG height = bar.clockBounds.bottom;
    const auto& strings = Texts(language_);
    bar.powerBounds = {powerLeft, 0, std::min(powerRight, right), height};
    addTool(statusBarPowerTool, bar.powerBounds, strings.statusBarPowerTooltip);

    const LONG available = std::min(right - left - gap - actionWidth, static_cast<LONG>(pixel(388)));
    const int trailing = statusBarApplication_.windows.size() > 1 ? 24 : 8;
    LONG desktopLeft = left;
    if (showStatusBarApplication_ && !statusBarApplicationIcon_.label.empty() &&
        available >= pixel(statusBarApplicationLabelInset + trailing + 16)) {
        const int name = std::min(176, static_cast<int>(std::ceil(glass::TextWidth(statusBarApplicationIcon_.label, glass::Font::StatusBar))) + 2);
        const LONG base = pixel(statusBarApplicationLabelInset + name + trailing);
        LONG width = std::min(available, base);
        if (!statusBarWindowTitle_.empty() && available >= base + pixel(titleGap + 48)) {
            const int title = static_cast<int>(std::ceil(glass::TextWidth(statusBarWindowTitle_, glass::Font::Detail))) + 2;
            width = std::min(available, base + pixel(titleGap + title));
            bar.titleLeft = left + pixel(statusBarApplicationLabelInset + name + titleGap);
        }
        bar.applicationBounds = {left, 0, left + width, height};
        desktopLeft = bar.applicationBounds.right + gap;
        if (!statusBarApplication_.windows.empty()) {
            bar.applicationTip = statusBarApplicationIcon_.label;
            if (!statusBarWindowTitle_.empty()) bar.applicationTip += L"\n" + statusBarWindowTitle_;
            addTool(statusBarApplicationTool, bar.applicationBounds, bar.applicationTip.c_str());
        }
    }
    bar.desktopBounds = {desktopLeft, 0, std::min(desktopLeft + actionWidth, right), height};
    addTool(statusBarDesktopTool, bar.desktopBounds, strings.statusBarDesktopTooltip);
}

void App::UpdateStatusBarApplication(const std::vector<AppWindow>& windows) {
    if (options_.smokeTest || !showStatusBar_ || !showStatusBarApplication_ || menuOpen_) return;
    const HWND foreground = GetForegroundWindow();
    DWORD process = 0;
    GetWindowThreadProcessId(foreground, &process);
    if (process == GetCurrentProcessId() && foreground != settingsWindow_) return;

    const HWND owner = GetAncestor(foreground, GA_ROOTOWNER);
    auto active = std::find_if(windows.begin(), windows.end(), [&](const auto& window) { return window.handle == foreground; });
    if (active == windows.end() && owner != foreground) {
        active = std::find_if(windows.begin(), windows.end(), [&](const auto& window) { return window.handle == owner; });
    }
    DockItem application;
    HWND selected = nullptr;
    if (active != windows.end()) {
        selected = active->handle;
        const auto contains = [selected](const DockItem& item) {
            return std::any_of(item.windows.begin(), item.windows.end(), [selected](const auto& window) { return window.handle == selected; });
        };
        const auto item = std::find_if(items_.begin(), items_.end(), contains);
        if (item != items_.end()) application = *item;
        else {
            // The foreground app still belongs in the status bar when the Dock is full.
            auto groups = MergeApplications({}, windows, windows.size());
            const auto group = std::find_if(groups.begin(), groups.end(), contains);
            if (group != groups.end()) application = std::move(*group);
        }
    } else if (foreground && foreground == settingsWindow_) {
        selected = foreground;
        application.entry.label = L"Nuvio";
        application.windows.push_back({foreground, process, WindowTitle(foreground)});
    }
    const bool iconChanged = statusBarApplicationIcon_.label.empty() || application.entry != statusBarApplication_.entry;
    const bool interactionChanged = std::min(application.windows.size(), std::size_t{2}) !=
        std::min(statusBarApplication_.windows.size(), std::size_t{2});
    if (!applicationMetadata_) applicationMetadata_ = std::make_unique<ApplicationMetadata>(window_);
    if (iconChanged) statusBarApplicationIcon_ = applicationMetadata_->Get(application.entry, language_);
    statusBarApplication_ = std::move(application);
    statusBarActiveWindow_ = selected;
    auto title = showStatusBarWindowTitle_ && selected ? WindowTitle(selected) : std::wstring{};
    if (title == statusBarApplicationIcon_.label) title.clear();
    if (!iconChanged && !interactionChanged && title == statusBarWindowTitle_) return;
    statusBarWindowTitle_ = std::move(title);
    for (auto& bar : statusBars_) LayoutStatusBarApplication(*bar);
    InvalidateStatusBars();
}

void App::UpdateStatusBarWindowTitle() {
    if (!showStatusBar_ || !showStatusBarApplication_ || !showStatusBarWindowTitle_ || menuOpen_) return;
    const HWND foreground = GetForegroundWindow();
    const HWND owner = GetAncestor(foreground, GA_ROOTOWNER);
    auto active = std::find_if(statusBarApplication_.windows.begin(), statusBarApplication_.windows.end(),
        [foreground](const auto& window) { return window.handle == foreground; });
    if (active == statusBarApplication_.windows.end() && owner != foreground) {
        active = std::find_if(statusBarApplication_.windows.begin(), statusBarApplication_.windows.end(),
            [owner](const auto& window) { return window.handle == owner; });
    }
    if (active == statusBarApplication_.windows.end()) return;
    statusBarActiveWindow_ = active->handle;
    auto title = WindowTitle(statusBarActiveWindow_);
    if (title == statusBarApplicationIcon_.label) title.clear();
    if (title == statusBarWindowTitle_) return;
    statusBarWindowTitle_ = std::move(title);
    for (auto& bar : statusBars_) LayoutStatusBarApplication(*bar);
    InvalidateStatusBars();
}

void App::PaintStatusBar(StatusBar& bar, HDC dc, const RECT& client) {
    const UINT dpi = GetDpiForWindow(bar.window);
    const float scale = static_cast<float>(dpi) / 96;
    const float width = static_cast<float>(client.right) / scale;
    const float height = static_cast<float>(client.bottom) / scale;
    const float middle = height / 2;
    auto appearance = statusBarAppearance_;
    if (settingsTheme::highContrast) {
        appearance.material = Material::Solid;
        appearance.background = GetSysColor(COLOR_WINDOW);
    }
    const float alpha = appearance.material == Material::Solid ? 1.0f : appearance.opacity / 100.0f *
        (appearance.material == Material::Clear ? 0.7f : 1.0f);
    const auto now = GetTickCount64();
    if (alpha < 0.9f && (!bar.backdropSampleAt || now - bar.backdropSampleAt >= 500)) {
        bar.backdropSampleAt = now;
        // Read the bar's strip once. Each screen GetPixel would stall the shared UI thread.
        const POINT origin{bar.bounds.left, bar.bounds.top};
        glass::LayeredSurface desktop(bar.surface->Size());
        if (desktop.CaptureDesktop(origin)) {
            const auto sampleRegion = [&](const RECT& region) {
                std::vector<COLORREF> colors;
                if (IsRectEmpty(&region)) return colors;
                const LONG rowInset = std::max<LONG>(1, MulDiv(2, dpi, 96));
                const LONG rows[]{rowInset, client.bottom / 2, client.bottom - rowInset - 1};
                for (int column = 0; column < 5; ++column) {
                    const LONG x = region.left + (region.right - region.left) * (2 * column + 1) / 10;
                    for (const LONG y : rows) {
                        const auto color = bar.surface->BackdropColor(desktop, origin, x, y);
                        if (color) colors.push_back(*color);
                    }
                }
                return colors;
            };
            const auto& leftRegion = IsRectEmpty(&bar.applicationBounds) ? bar.powerBounds : bar.applicationBounds;
            bar.leftBackdrops = sampleRegion(leftRegion);
            bar.rightBackdrops = sampleRegion(bar.clockBounds);
        }
    }
    const auto tint = ShelfGradient(appearance)[1].color;
    const auto foreground = [&](const std::vector<COLORREF>& backdrops) {
        return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOWTEXT) : StatusBarForeground(tint, alpha, backdrops);
    };
    const auto leftText = glass::Color(foreground(bar.leftBackdrops));
    const auto rightText = glass::Color(foreground(bar.rightBackdrops));
    glass::Canvas canvas(dc, client, dpi);
    canvas.Clear(settingsTheme::clear);
    canvas.Shelf(D2D1::RectF(0, 0, width, height), appearance);
    canvas.Line(0, height - 0.5f, width, height - 0.5f, glass::Alpha(rightText, alpha * 0.18f));
    const auto paintButton = [&](float left, float right, bool hovered, D2D1_COLOR_F ink) {
        // Layered windows pass through zero-alpha pixels. Keep the full button clickable.
        canvas.Fill(D2D1::RectF(left, 0, right, height), glass::Color(appearance.background, 1.0f / 255));
        if (hovered) canvas.Round(D2D1::RectF(left + 1, 3, right - 1, height - 3), 6, glass::Alpha(ink, 0.10f));
    };
    const auto paintAction = [&](const RECT& bounds, UINT resource, bool hovered) {
        if (IsRectEmpty(&bounds)) return;
        const float left = bounds.left / scale, right = bounds.right / scale;
        paintButton(left, right, hovered, leftText);
        if (right - left >= 18) canvas.SvgIcon(resource, D2D1::Point2F((left + right) / 2 - 8, middle - 8), 16, leftText);
    };
    const int iconPixels = MulDiv(18, dpi, 96);
    const auto iconRect = [&](LONG center) {
        const LONG x = center - iconPixels / 2, y = (client.bottom - iconPixels) / 2;
        return D2D1::RectF(x / scale, y / scale, (x + iconPixels) / scale, (y + iconPixels) / scale);
    };
    const auto paintAppIcon = [&](const IconSpec& spec, LONG center) {
        if (!statusBarApplicationIcons_) return;
        const auto image = statusBarApplicationIcons_->Get(spec, iconPixels);
        if (image) canvas.Image(*image, iconRect(center));
    };
    paintAction(bar.powerBounds, IDR_ICON_STATUS_POWER, bar.powerHovered);
    if (!IsRectEmpty(&bar.applicationBounds)) {
        const float left = bar.applicationBounds.left / scale, right = bar.applicationBounds.right / scale;
        const bool hasMenu = statusBarApplication_.windows.size() > 1;
        if (!statusBarApplication_.windows.empty()) paintButton(left, right, bar.applicationHovered, leftText);
        if (hasMenu) {
            canvas.Line(right - 15, middle - 1, right - 12, middle + 2, leftText);
            canvas.Line(right - 12, middle + 2, right - 9, middle - 1, leftText);
        }
        const bool settingsActive = settingsWindow_ && statusBarActiveWindow_ == settingsWindow_;
        paintAppIcon(settingsActive ? statusBarNuvioIcon_ : statusBarApplicationIcon_, bar.applicationBounds.left + MulDiv(17, dpi, 96));
        const float textRight = right - (hasMenu ? 24 : 8);
        const float titleLeft = bar.titleLeft / scale;
        canvas.Text(statusBarApplicationIcon_.label,
            D2D1::RectF(left + statusBarApplicationLabelInset, 0, bar.titleLeft ? titleLeft - 14 : textRight, height), leftText, glass::Font::StatusBar);
        if (bar.titleLeft) {
            canvas.Circle(titleLeft - 7, middle, 1, glass::Alpha(leftText, 0.65f));
            canvas.Text(statusBarWindowTitle_, D2D1::RectF(titleLeft, 0, textRight, height), leftText, glass::Font::Detail);
        }
    }
    paintAction(bar.desktopBounds, IDR_ICON_STATUS_DESKTOP, bar.desktopHovered);

    if (showStatusBarIcon_) {
        paintButton(bar.trayBounds.left / scale, bar.trayBounds.right / scale, bar.trayHovered, rightText);
        paintAppIcon(statusBarNuvioIcon_, (bar.trayBounds.left + bar.trayBounds.right) / 2);
    }
    for (std::size_t index = 0; index < bar.iconBounds.size(); ++index) {
        const auto& rectangle = bar.iconBounds[index];
        paintButton(rectangle.left / scale, rectangle.right / scale, bar.hovered == static_cast<int>(index), rightText);
        canvas.Image(*statusBarIcons_[index].image, iconRect((rectangle.left + rectangle.right) / 2));
    }
    wchar_t timeText[9]{};
    swprintf_s(timeText, L"%02d:%02d:%02d", statusBarTime_.wHour, statusBarTime_.wMinute, statusBarTime_.wSecond);
    canvas.Text(timeText, D2D1::RectF(bar.clockBounds.left / scale, 0, bar.clockBounds.right / scale, height),
        rightText, glass::Font::Section, DWRITE_TEXT_ALIGNMENT_TRAILING);
}

void App::SetStatusBar(bool enabled) {
    // Shell appbar calls pump messages. Defer switches while their state is in use.
    if (initializing_ || configuring_ || configuringStatusBars_ || changingStatusBar_) {
        pendingStatusBar_ = enabled;
        if (!SetTimer(window_, statusBarChangeTimer, 50, nullptr)) throw std::runtime_error("Status bar change timer failed");
        return;
    }
    pendingStatusBar_.reset();
    struct Guard {
        App& app;
        ~Guard() {
            app.changingStatusBar_ = false;
            if (app.closeRequested_) PostMessageW(app.window_, WM_CLOSE, 0, 0);
        }
    } guard{*this};
    changingStatusBar_ = true;
    const bool previous = showStatusBar_;
    if (enabled == previous) return;
    if (enabled && !EnsureTrayIcon()) throw std::runtime_error("Status bar icon could not be loaded");

    showStatusBar_ = enabled;
    if (enabled) {
        try {
            RefreshApplications();
            CreateStatusBar();
            ConfigureWindow(SelectedMonitor());
            CommitPanelSettings();
        } catch (...) {
            showStatusBar_ = previous;
            DestroyStatusBar();
            try { ConfigureWindow(SelectedMonitor()); } catch (...) {}
            throw;
        }
        return;
    }

    DestroyStatusBar();
    try {
        ConfigureWindow(SelectedMonitor());
        CommitPanelSettings();
    } catch (...) {
        showStatusBar_ = previous;
        try {
            CreateStatusBar();
            ConfigureWindow(SelectedMonitor());
        } catch (...) {
            showStatusBar_ = false;
        }
        throw;
    }
}

int App::Run(HINSTANCE instance) {
    LoadSettings();
    BOOL clientAnimation = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnimation, 0);
    motionEnabled_ = options_.smokeTest || clientAnimation != FALSE;
    animationClock_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
        TIMER_MODIFY_STATE | SYNCHRONIZE);
    if (!animationClock_) {
        const DWORD error = GetLastError();
        if (error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_SUPPORTED) {
            animationClock_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_MODIFY_STATE | SYNCHRONIZE);
        }
    }
    if (!animationClock_) throw std::runtime_error("Animation clock creation failed");
    if (options_.smokeTest && !options_.trackApplications) icons_ = PreviewIcons(options_.itemCount);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = windowClass;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        throw std::runtime_error("Window class registration failed");
    }
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        windowClass, L"Nuvio", WS_POPUP, 0, 0, 1, 1,
        nullptr, nullptr, instance, this);
    if (!window_) throw std::runtime_error("Dock window creation failed");
    if (!options_.smokeTest) {
        if (hideWindowsTaskbar_) SetTaskbarAutoHide(true);
        quickSearch_ = std::make_unique<QuickSearch>(window_, [this](const LaunchEntry& entry, bool newInstance, DWORD& error) {
            return OpenSearchApplication(entry, newInstance, error);
        });
        ApplyQuickSearch();
        ApplyClipboard();
        ApplyHotkey(HotkeyTarget::Dock);
        ApplyHotkey(HotkeyTarget::Tasks);
    }
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    shellTaskbar_ = FindWindowW(L"Shell_TrayWnd", nullptr);
    renderer_.Initialize(window_);
    renderer_.SetAppearance(appearance_);
    if (!options_.smokeTest || options_.trackApplications) {
        windowEvents_.Start(window_, applicationChanged, applicationAttentionMessage);
        RefreshRecycleBin();
        WatchRecycleBin();
        RefreshApplications();
        DragAcceptFiles(window_, TRUE);
    }
    if (!options_.smokeTest && showStatusBar_) CreateStatusBar();
    ConfigureWindow(SelectedMonitor());
    UpdateFullscreen();
    animatedPointerX_ = pointerX_ = frameWidth_ * 0.5f;
    Render();
    if (!fullscreen_) ShowWindow(window_, SW_SHOWNOACTIVATE);
    if (!UpdateTrayIcon()) OutputDebugStringW(L"Nuvio could not add its notification icon.\n");
    if (!ConfigureMonitorInput(followMouseMonitor_ || DockOnlyEdge())) {
        followMouseMonitor_ = false;
        ConfigureRemoteTriggers(SelectedMonitor());
        OutputDebugStringW(L"Nuvio could not register mouse input for display switching.\n");
    }
    if (options_.smokeTest) {
        testStart_ = Clock::now();
        if (!SetTimer(window_, testTimer, 50, nullptr)) throw std::runtime_error("Test timer failed");
    } else if (autoHide_) {
        SetTimer(window_, hideTimer, 900, nullptr);
    }
    if (showDockClock_ && !SetTimer(window_, dockClockTimer, 1000, nullptr)) {
        throw std::runtime_error("Dock clock timer creation failed");
    }
    StartUpdateCheck();
    initializing_ = false;
    if (closeRequested_) PostMessageW(window_, WM_CLOSE, 0, 0);
    bool running = true;
    int exitCode = 0;
    while (running) {
        const DWORD count = animationTimer_ ? 1u : 0u;
        const DWORD signaled = MsgWaitForMultipleObjectsEx(count, &animationClock_, INFINITE,
            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (signaled == WAIT_FAILED) throw std::runtime_error("Event wait failed");
        if (animationTimer_ && signaled == WAIT_OBJECT_0) Animate();
        MSG message{};
        for (int batch = 0; batch < 64 && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE); ++batch) {
            if (message.message == WM_QUIT) {
                exitCode = static_cast<int>(message.wParam);
                running = false;
                break;
            }
            if (CaptureHotkey(message)) continue;
            if (taskManager_ && taskManager_->PreTranslate(message)) continue;
            if (quickSearch_ && quickSearch_->PreTranslate(message)) continue;
            if (settingsWindow_ && IsWindow(settingsWindow_) &&
                (message.hwnd == settingsWindow_ || IsChild(settingsWindow_, message.hwnd)) &&
                TranslateSettingsMessage(message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (!failure_.empty()) throw std::runtime_error(failure_);
    return exitCode;
}

UpdateStatus App::CurrentUpdateStatus() const noexcept {
    if (options_.smokeTest || !options_.profileDirectory.empty()) return UpdateStatus::Unavailable;
    return updateStatus_ ? updateStatus_->load() : UpdateStatus::Idle;
}

void App::StartUpdateCheck() {
    const auto status = CurrentUpdateStatus();
    if (status == UpdateStatus::Checking || status == UpdateStatus::Ready || status == UpdateStatus::Unavailable) return;
    try {
        updateStatus_ = CheckForUpdates(window_);
    } catch (...) {
        OutputDebugStringW(L"Nuvio could not start an update check.\n");
    }
    SetTimer(window_, updateTimer, updateIntervalMs, nullptr);
    UpdateVersionControls();
}

void App::ConfigureWindow(HMONITOR monitor) {
    if (shuttingDown_ || !IsWindow(window_)) return;
    if (!monitor) monitor = SelectedMonitor();
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        SetTimer(window_, displayTimer, 100, nullptr);
        return;
    }
    // Move first so GetDpiForWindow reflects the destination monitor. WM_DPICHANGED is handled after this move.
    if (configuring_) return;
    struct Guard {
        App& app;
        ~Guard() {
            app.configuring_ = false;
            if (app.closeRequested_ && !app.initializing_) PostMessageW(app.window_, WM_CLOSE, 0, 0);
        }
    } guard{*this};
    configuring_ = true;
    const HMONITOR current = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
    if (current != monitor) SetWindowPos(window_, nullptr, info.rcWork.left + 16, info.rcWork.top + 16,
        0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ConfigureStatusBars();
    // Shell appbar calls can dispatch sent messages, including a close request.
    if (shuttingDown_ || !IsWindow(window_)) return;
    if (!GetMonitorInfoW(monitor, &info)) {
        SetTimer(window_, displayTimer, 100, nullptr);
        return;
    }
    const UINT dpi = GetDpiForWindow(window_);
    if (!dpi) return;
    bottomTaskbar_ = options_.smokeTest ? nullptr : BottomAutoHideTaskbar(info);
    taskbarMonitorBounds_ = info.rcMonitor;
    scale_ = options_.testScale.value_or(static_cast<float>(dpi) / 96.0f);
    metrics_ = Metrics{};
    if (!options_.smokeTest || options_.trackApplications) metrics_.separatorsBefore = separatorsBefore_;
    metrics_.iconSize = requestedIconSize_;
    metrics_.clockWidth = showDockClock_ ? dockClockWidth : 0.0f;
    metrics_.clockOnLeft = dockClockOnLeft_;
    const float available = static_cast<float>(info.rcWork.right - info.rcWork.left - 16) / scale_;
    const float original = FrameWidth(icons_.size(), metrics_);
    if (original > available) {
        const float fixedWidth = FrameWidth(0, metrics_) - 2 * metrics_.padding;
        const float fit = std::max(0.1f, (available - fixedWidth) / (original - fixedWidth));
        metrics_.iconSize *= fit;
        metrics_.gap *= fit;
        metrics_.padding *= fit;
        metrics_.separatorWidth *= fit;
    }
    frameWidth_ = FrameWidth(icons_.size(), metrics_);
    frameHeight_ = FrameHeight(metrics_);
    pixelWidth_ = static_cast<int>(std::ceil(frameWidth_ * scale_));
    pixelHeight_ = static_cast<int>(std::ceil(frameHeight_ * scale_));
    origin_.x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - pixelWidth_) / 2;
    origin_.y = info.rcWork.bottom - pixelHeight_;
    renderer_.Resize(pixelWidth_, pixelHeight_, scale_);
    renderer_.LoadIcons(icons_, static_cast<int>(std::ceil(metrics_.iconSize * metrics_.maxScale * scale_)));
    SetWindowPos(window_, HWND_TOPMOST, origin_.x, origin_.y, pixelWidth_, pixelHeight_,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    ConfigureRemoteTriggers(monitor);
}

void App::UpdateSelection() {
    std::optional<std::size_t> next;
    if ((mouseActive_ || options_.smokeTest) && hover_ > 0.05f && hidden_ < 0.01f) {
        next = HitTest(layout_, animatedPointerX_, options_.smokeTest ? layout_.shelf.bottom - 35 : pointerY_);
    }
    if (options_.smokeTest) {
        hovered_ = label_ = next;
    } else if (next != hovered_) {
        hovered_ = next;
        label_.reset();
        KillTimer(window_, labelTimer);
        if (next) SetTimer(window_, labelTimer, 400, nullptr);
    }
}

void App::Render() {
    if (shuttingDown_ || !window_ || configuring_ || pixelWidth_ <= 0 || pixelHeight_ <= 0) return;
    if (!attentionItems_.empty()) {
        // The timer is suspended while hidden. Discard expired pulses before the first visible frame.
        if (!attentionTimerActive_) ExpireAttention();
        UpdateAttentionTimer();
    }
    const auto started = Clock::now();
    layout_ = ComputeLayout(icons_.size(), metrics_, frameWidth_, frameHeight_,
        animatedPointerX_, hover_, hidden_);
    if (autoHide_ && bottomTaskbar_ && !DockOnlyEdge()) {
        layout_.trigger = HiddenTriggerBounds(layout_,
            static_cast<float>(taskbarMonitorBounds_.right - taskbarMonitorBounds_.left) / (2 * scale_));
    }
    if (transition_ < 1 && transitionSlots_.size() == layout_.slots.size()) {
        const auto blend = [this](float a, float b) { return a + (b - a) * transition_; };
        const auto interpolate = [&](const Rect& a, const Rect& b) { return Rect{
            blend(a.left, b.left), blend(a.top, b.top), blend(a.right, b.right), blend(a.bottom, b.bottom)}; };
        const auto targetShelf = layout_.shelf;
        layout_.shelf = interpolate(transitionShelf_, layout_.shelf);
        if (showDockClock_) {
            const float offset = dockClockOnLeft_ ? layout_.shelf.left - targetShelf.left : layout_.shelf.right - targetShelf.right;
            layout_.clock.left += offset;
            layout_.clock.right += offset;
            layout_.clock.top = layout_.shelf.top;
            layout_.clock.bottom = layout_.shelf.bottom;
            layout_.clockSeparatorX += offset;
        }
        for (std::size_t i = 0; i < layout_.slots.size(); ++i) layout_.slots[i].bounds = interpolate(transitionSlots_[i], layout_.slots[i].bounds);
    }
    std::optional<std::size_t> dragged;
    std::optional<float> insertionX;
    if (dragging_ && dragEntry_) {
        if (dragPinDestination_) {
            std::size_t slot = separatorsBefore_[0];
            if (*dragPinDestination_ < pins_.size() && !IsRecycleBin(pins_[*dragPinDestination_])) {
                const auto item = std::find_if(items_.begin(), items_.end(), [&](const DockItem& candidate) {
                    return SameLaunch(candidate.entry, pins_[*dragPinDestination_]);
                });
                slot = static_cast<std::size_t>(item - items_.begin());
            }
            if (slot < layout_.slots.size()) insertionX = slot == 0 ? layout_.slots[slot].bounds.left - metrics_.gap * 0.5f :
                (layout_.slots[slot - 1].bounds.right + layout_.slots[slot].bounds.left) * 0.5f;
        }
        for (std::size_t i = 0; i < items_.size(); ++i) if (SameLaunch(items_[i].entry, *dragEntry_)) { dragged = i; break; }
        if (dragged) {
            const float size = metrics_.iconSize * 1.12f;
            const float x = std::clamp(pointerX_, size, frameWidth_ - size);
            const float y = std::clamp(pointerY_, size, frameHeight_ - size);
            layout_.slots[*dragged].bounds = {x - size / 2, y - size / 2, x + size / 2, y + size / 2};
        }
    }
    UpdateSelection();
    float bounce = 0;
    if (bouncing_) bounce = Bounce(std::chrono::duration<float>(Clock::now() - bounceStart_).count());
    const auto* dragHint = dragSourcePinned_ && dragRemove_ ? Texts(language_).menuRemove : dragPinDestination_ ? Texts(language_).menuKeep : L"";
    wchar_t clockTime[9]{};
    wchar_t clockDateWeekday[40]{};
    if (showDockClock_ && hidden_ < 0.999f) {
        FormatDockClock(language_, dockClockFullWeekday_, clockTime, clockDateWeekday);
    }
    renderer_.Draw(window_, origin_, layout_, label_, bouncing_, bounce, hidden_, dragged, dragHint,
        dragSourcePinned_ && dragRemove_, insertionX, clockTime, clockDateWeekday, attentionItems_,
        !motionEnabled_ || (GetTickCount64() / 500) % 2 == 0);
    UpdateHiddenTrigger();
    SetPropW(window_, L"WinDock.ItemCount", reinterpret_cast<HANDLE>(icons_.size()));
    ++frameCount_;
    const double milliseconds = std::chrono::duration<double, std::milli>(Clock::now() - started).count();
    timing_.renderMilliseconds += milliseconds;
    timing_.maxRenderMilliseconds = std::max(timing_.maxRenderMilliseconds, milliseconds);
}

void App::EnsureAnimation() {
    if (!motionEnabled_) {
        CancelWaitableTimer(animationClock_);
        animationTimer_ = false;
        hover_ = hoverTarget_;
        hidden_ = hiddenTarget_;
        animatedPointerX_ = pointerX_;
        bouncing_.reset();
        transition_ = 1;
        Render();
        return;
    }
    if (animationTimer_) return;
    lastFrame_ = Clock::now();
    LARGE_INTEGER due{};
    due.QuadPart = -166667;
    if (!SetWaitableTimerEx(animationClock_, &due, 0, nullptr, nullptr, nullptr, 0)) {
        throw std::runtime_error("Animation timer failed");
    }
    animationTimer_ = true;
}

void App::Animate() {
    const auto now = Clock::now();
    const double milliseconds = std::chrono::duration<double, std::milli>(now - lastFrame_).count();
    timing_.intervalMilliseconds += milliseconds;
    timing_.maxIntervalMilliseconds = std::max(timing_.maxIntervalMilliseconds, milliseconds);
    ++timing_.animationFrames;
    const float dt = std::clamp(static_cast<float>(milliseconds / 1000), 0.001f, 0.1f);
    lastFrame_ = now;
    hover_ = Approach(hover_, hoverTarget_, dt, 0.065f);
    animatedPointerX_ = Approach(animatedPointerX_, pointerX_, dt, 0.040f);
    hidden_ = Approach(hidden_, hiddenTarget_, dt, 0.090f);
    transition_ = Approach(transition_, 1, dt, 0.055f);
    if (dragging_ && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) { EndDrag(true); return; }
    if (bouncing_ && std::chrono::duration<float>(now - bounceStart_).count() >= 0.8f) bouncing_.reset();
    Render();
    if (hover_ == hoverTarget_ && hidden_ == hiddenTarget_ && animatedPointerX_ == pointerX_ && !bouncing_ && transition_ == 1 && !dragging_) {
        CancelWaitableTimer(animationClock_);
        animationTimer_ = false;
    } else {
        // One-shot scheduling avoids global timer-resolution changes and idle wakeups.
        const double remaining = 1.0 / 60.0 - std::chrono::duration<double>(Clock::now() - now).count();
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(std::max(remaining, 0.001) * 10000000.0);
        if (!SetWaitableTimerEx(animationClock_, &due, 0, nullptr, nullptr, nullptr, 0)) {
            throw std::runtime_error("Animation clock rearm failed");
        }
    }
}

void App::MouseMove(float x, float y) {
    if (options_.smokeTest) return;
    if (autoHide_ && !dragEntry_ && TaskbarExpanded()) return;
    if (dragEntry_) UpdateDrag(x, y);
    if (!tracking_) {
        TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE, window_, 0};
        TrackMouseEvent(&tracking);
        tracking_ = true;
    }
    mouseActive_ = true;
    pointerX_ = x;
    pointerY_ = y;
    hoverTarget_ = 1;
    hiddenTarget_ = 0;
    KillTimer(window_, hideTimer);
    UpdateSelection();
    EnsureAnimation();
}

void App::MouseLeave() {
    if (dragEntry_) return;
    tracking_ = false;
    mouseActive_ = false;
    hoverTarget_ = 0;
    hovered_.reset();
    label_.reset();
    renderer_.ReleaseText();
    KillTimer(window_, labelTimer);
    if (autoHide_ && bottomTaskbar_ && !menuOpen_ && !edgeReveal_) {
        POINT cursor{};
        if (TaskbarExpanded() || (!DockOnlyEdge() && GetCursorPos(&cursor) && cursor.y >= taskbarMonitorBounds_.bottom - 3 &&
            MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL) == MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST))) {
            hiddenTarget_ = hidden_ = 1;
            hover_ = 0;
            KillTimer(window_, hideTimer);
            Render();
            return;
        }
    }
    EnsureAnimation();
    if (autoHide_ && !menuOpen_ && !edgeReveal_) SetTimer(window_, hideTimer, 700, nullptr);
}

void App::RevealDock() {
    UpdateFullscreen();
    if (fullscreen_ || (autoHide_ && TaskbarExpanded())) return;
    hiddenTarget_ = 0;
    if (autoHide_ && !mouseActive_ && !menuOpen_ && !edgeReveal_) {
        SetTimer(window_, hideTimer, 3000, nullptr);
    }
    EnsureAnimation();
}

void App::StartBounce(std::size_t index) {
    bouncing_ = index;
    bounceStart_ = Clock::now();
    EnsureAnimation();
}

bool App::HasAttention(const DockItem& item) const {
    return std::any_of(item.windows.begin(), item.windows.end(), [this](const AppWindow& window) {
        return std::any_of(attentionWindows_.begin(), attentionWindows_.end(), [&](const AttentionWindow& attention) {
            return attention.handle == window.handle && attention.processId == window.processId;
        });
    });
}

void App::UpdateAttentionItems() {
    attentionItems_.clear();
    for (std::size_t index = 0; index < items_.size(); ++index) {
        if (HasAttention(items_[index])) attentionItems_.push_back(index);
    }
    UpdateAttentionTimer();
}

bool App::ExpireAttention() {
    const auto now = GetTickCount64();
    const auto expired = std::erase_if(attentionWindows_, [now](const auto& item) {
        return item.expires && item.expires <= now;
    });
    if (expired) UpdateAttentionItems();
    return expired != 0;
}

void App::UpdateAttentionTimer() {
    if (!window_) return;
    const bool needed = !attentionItems_.empty() && !options_.smokeTest && !fullscreen_ && hidden_ < 0.999f &&
        (motionEnabled_ || std::any_of(attentionWindows_.begin(), attentionWindows_.end(), [](const auto& item) { return item.expires; }));
    if (needed && !attentionTimerActive_) {
        if (!SetTimer(window_, attentionTimer, 500, nullptr)) {
            throw std::runtime_error("Application attention timer failed");
        }
        attentionTimerActive_ = true;
    } else if (!needed && attentionTimerActive_) {
        KillTimer(window_, attentionTimer);
        attentionTimerActive_ = false;
    }
}

void App::RefreshApplications() {
    if (options_.smokeTest && !options_.trackApplications) return;
    auto windows = EnumerateAppWindows();
    const HWND foreground = GetForegroundWindow();
    const HWND foregroundRoot = foreground ? GetAncestor(foreground, GA_ROOTOWNER) : nullptr;
    std::erase_if(attentionWindows_, [&](const AttentionWindow& attention) {
        DWORD processId = 0;
        if (attention.expires && attention.expires <= GetTickCount64()) return true;
        if (!IsWindow(attention.handle)) return true;
        GetWindowThreadProcessId(attention.handle, &processId);
        if (processId != attention.processId) return true;
        return attention.handle == foreground || attention.handle == foregroundRoot;
    });
    struct ExistingIdentity { std::wstring appId, executable; };
    std::vector<ExistingIdentity> existing;
    existing.reserve(items_.size());
    for (const auto& item : items_) {
        existing.push_back({item.entry.appId, item.entry.appId.empty() && !item.entry.executable.empty() ?
            PathKey(item.entry.executable) : std::wstring{}});
    }
    std::vector<std::pair<std::size_t, AppWindow>> ranked;
    ranked.reserve(windows.size());
    for (auto& window : windows) {
        const auto executable = window.appId.empty() ? PathKey(window.executable) : std::wstring{};
        std::size_t order = existing.size();
        for (std::size_t i = 0; i < existing.size(); ++i) {
            if ((!existing[i].appId.empty() && existing[i].appId == window.appId) ||
                (existing[i].appId.empty() && !existing[i].executable.empty() && existing[i].executable == executable)) {
                order = i;
                break;
            }
        }
        ranked.emplace_back(order, std::move(window));
    }
    // Keep running groups in their original order instead of following foreground Z order.
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    windows.clear();
    windows.reserve(ranked.size());
    for (auto& [order, window] : ranked) {
        (void)order;
        windows.push_back(std::move(window));
    }
    auto next = MergeApplications(pins_, windows);
    std::vector<IconSpec> icons;
    std::array<std::size_t, 2> separators{next.size(), next.size()};
    const auto firstRunning = std::find_if(next.begin(), next.end(), [](const DockItem& item) {
        return !item.pinned;
    });
    if (firstRunning != next.end()) separators[0] = static_cast<std::size_t>(firstRunning - next.begin());
    const auto recycle = std::find_if(next.begin(), next.end(), [](const DockItem& item) {
        return IsRecycleBin(item.entry);
    });
    if (recycle != next.end()) separators[1] = static_cast<std::size_t>(recycle - next.begin());
    bool sameOrder = items_.size() == next.size();
    for (std::size_t i = 0; i < next.size(); ++i) {
        const auto& item = next[i];
        const int stock = IsRecycleBin(item.entry) ? SIID_RECYCLER :
            IsShowDesktopEntry(item.entry) ? SIID_DESKTOPPC :
            item.entry.destination ? SIID_FOLDER : SIID_APPLICATION;
        const auto& strings = Texts(language_);
        const std::wstring label = IsShowDesktopEntry(item.entry) ? strings.showDesktopAction :
            IsSettingsEntry(item.entry) ? strings.systemSettingsName : item.entry.label;
        const int embeddedResource = IsSettingsEntry(item.entry) ? IDR_ICON_SETTINGS :
            IsShowDesktopEntry(item.entry) ? IDR_ICON_DESKTOP :
            IsRecycleBin(item.entry) ? (recycleFull_ ? IDR_ICON_RECYCLE_FULL : IDR_ICON_RECYCLE_BIN) :
            IsTerminalEntry(item.entry) ? IDR_ICON_TERMINAL : 0;
        icons.push_back({label, item.entry.iconPath, stock, !item.windows.empty(), item.entry.iconIndex, embeddedResource});
        if (sameOrder && !SameLaunch(item.entry, items_[i].entry)) sameOrder = false;
    }
    const auto oldIcons = icons_;
    const auto oldLayout = layout_;
    const auto oldOrigin = origin_;
    const auto oldScale = scale_;
    items_ = std::move(next);
    const auto previousAttentionItems = attentionItems_;
    UpdateAttentionItems();
    UpdateStatusBarApplication(windows);
    if (quickSearch_) quickSearch_->UpdateSources(pins_);
    UpdatePinnedSettings();
    if (icons == icons_ && separators == separatorsBefore_) {
        if (previousAttentionItems != attentionItems_) Render();
        return;
    }
    icons_ = std::move(icons);
    separatorsBefore_ = separators;
    if (!sameOrder) {
        hovered_.reset(); label_.reset(); bouncing_.reset();
        KillTimer(window_, labelTimer);
    }
    ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY));
    if (!sameOrder && motionEnabled_ && !oldLayout.slots.empty() && oldScale == scale_) {
        const auto target = ComputeLayout(icons_.size(), metrics_, frameWidth_, frameHeight_, animatedPointerX_, hover_, hidden_);
        transitionSlots_.clear();
        for (std::size_t i = 0; i < icons_.size(); ++i) {
            const auto found = std::find_if(oldIcons.begin(), oldIcons.end(), [&](const IconSpec& icon) { return icon.path == icons_[i].path; });
            Rect bounds = target.slots[i].bounds;
            const auto index = static_cast<std::size_t>(found - oldIcons.begin());
            if (found != oldIcons.end() && index < oldLayout.slots.size()) {
                bounds = oldLayout.slots[index].bounds;
                const float offset = static_cast<float>(oldOrigin.x - origin_.x) / scale_;
                bounds.left += offset; bounds.right += offset;
            } else { const float center = (bounds.left + bounds.right) / 2; bounds.left = bounds.right = center; }
            transitionSlots_.push_back(bounds);
        }
        transitionShelf_ = oldLayout.shelf;
        const float offset = static_cast<float>(oldOrigin.x - origin_.x) / scale_;
        transitionShelf_.left += offset; transitionShelf_.right += offset;
        transition_ = 0;
        EnsureAnimation();
    }
    Render();
}

void App::ChooseWindow(const DockItem& item) {
    POINT point{};
    GetCursorPos(&point);
    ChooseWindowAt(item.windows, window_, point);
}

void App::ChooseWindowAt(std::vector<AppWindow> windows, HWND owner, POINT point) {
    if (menuOpen_) return;
    std::erase_if(windows, [](const auto& window) {
        DWORD process = 0;
        GetWindowThreadProcessId(window.handle, &process);
        return !process || process != window.processId || !IsWindowVisible(window.handle);
    });
    if (windows.empty()) return;
    if (windows.size() == 1 && owner != window_) {
        ActivateAppWindow(windows.front());
        return;
    }
    std::vector<glass::MenuItem> menu;
    const auto count = std::min(windows.size(), std::size_t{500});
    const HWND foreground = GetForegroundWindow();
    const HWND selected = std::any_of(windows.begin(), windows.end(), [foreground](const auto& window) { return window.handle == foreground; }) ?
        foreground : GetAncestor(foreground, GA_ROOTOWNER);
    for (std::size_t i = 0; i < count; ++i) {
        auto title = WindowTitle(windows[i].handle);
        if (title.empty()) title = windows[i].title;
        menu.push_back({static_cast<UINT>(i + 1), std::move(title), glass::Symbol::Open,
            false, windows[i].handle == selected});
    }
    menuOpen_ = true;
    struct MenuGuard {
        bool& open;
        ~MenuGuard() { open = false; }
    } guard{menuOpen_};
    KillTimer(window_, hideTimer);
    SetForegroundWindow(owner);
    const auto command = static_cast<std::size_t>(glass::TrackMenu(owner, point, std::move(menu)));
    PostMessageW(owner, WM_NULL, 0, 0);
    if (command && command <= count) ActivateAppWindow(windows[command - 1]);
    else if (owner != window_ && GetForegroundWindow() == owner && IsWindow(foreground)) SetForegroundWindow(foreground);
    menuOpen_ = false;
    MouseLeave();
}

void App::OpenStatusBarPowerMenu(StatusBar& bar, POINT point) {
    if (menuOpen_) return;
    const auto& strings = Texts(language_);
    const auto item = [](PowerAction action, const wchar_t* label, glass::Symbol symbol = glass::Symbol::None, bool destructive = false) {
        return glass::MenuItem{static_cast<UINT>(action), label, symbol, false, false, false, destructive};
    };
    const HWND owner = bar.window, foreground = GetForegroundWindow();
    menuOpen_ = true;
    struct MenuGuard {
        bool& open;
        ~MenuGuard() { open = false; }
    } guard{menuOpen_};
    SetForegroundWindow(owner);
    const UINT command = glass::TrackMenu(owner, point, {
        item(PowerAction::Lock, strings.statusBarPowerLock),
        item(PowerAction::Sleep, strings.statusBarPowerSleep),
        item(PowerAction::SignOut, strings.statusBarPowerSignOut),
        {0, L"", glass::Symbol::None, false, false, true},
        item(PowerAction::Restart, strings.statusBarPowerRestart, glass::Symbol::Replay),
        item(PowerAction::ShutDown, strings.statusBarPowerShutDown, glass::Symbol::Quit, true)
    });
    PostMessageW(owner, WM_NULL, 0, 0);
    const auto action = static_cast<PowerAction>(command);
    const wchar_t* confirmationTitle = nullptr;
    if (action == PowerAction::SignOut) confirmationTitle = strings.statusBarPowerSignOut;
    if (action == PowerAction::Restart) confirmationTitle = strings.statusBarPowerRestart;
    if (action == PowerAction::ShutDown) confirmationTitle = strings.statusBarPowerShutDown;
    if (command && IsWindow(owner) && (!confirmationTitle || MessageBoxW(owner, strings.statusBarPowerConfirm,
        confirmationTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES)) {
        if (!RunPowerAction(action)) MessageBoxW(owner, strings.statusBarPowerError, strings.statusBarPowerTooltip, MB_OK | MB_ICONWARNING);
    }
    if (GetForegroundWindow() == owner && IsWindow(foreground)) SetForegroundWindow(foreground);
    menuOpen_ = false;
    MouseLeave();
}

void App::MinimizeAllWindows(HWND owner) {
    DWORD error = ERROR_SUCCESS;
    if (ShowDesktop(error)) return;
    const auto& strings = Texts(language_);
    const auto text = std::wstring(strings.cannotOpen) + L"\n" + strings.showDesktopAction +
        L"\n\nWindows error: " + std::to_wstring(error);
    MessageBoxW(owner, text.c_str(), L"Nuvio", MB_OK | MB_ICONWARNING);
}

void App::OpenItem(std::size_t index, bool newInstance) {
    if (index >= items_.size()) return;
    const auto entry = items_[index].entry;
    if (IsShowDesktopEntry(entry)) {
        MinimizeAllWindows(window_);
        return;
    }
    RefreshApplications();
    const auto found = std::find_if(items_.begin(), items_.end(), [&](const DockItem& item) {
        return SameLaunch(entry, item.entry);
    });
    if (!newInstance && found != items_.end() && !found->windows.empty()) {
        const DockItem item = *found;
        if (item.windows.size() == 1) ActivateAppWindow(item.windows.front());
        else ChooseWindow(item);
        return;
    }
    DWORD error = ERROR_SUCCESS;
    if (!LaunchApplication(window_, entry, error)) {
        const auto text = std::wstring(Texts(language_).cannotOpen) + L"\n" + entry.target +
            L"\n\nWindows error: " + std::to_wstring(error);
        MessageBoxW(window_, text.c_str(), L"Nuvio", MB_OK | MB_ICONWARNING);
    } else if (found != items_.end()) {
        StartBounce(static_cast<std::size_t>(found - items_.begin()));
    }
}

bool App::OpenSearchApplication(const LaunchEntry& entry, bool newInstance, DWORD& error) {
    if (!newInstance) {
        const auto matches = MergeApplications({entry}, EnumerateAppWindows(), 1);
        if (!matches.empty() && !matches.front().windows.empty()) {
            if (matches.front().windows.size() > 1) { ChooseWindow(matches.front()); return true; }
            if (ActivateAppWindow(matches.front().windows.front())) return true;
            error = ERROR_ACCESS_DENIED; return false;
        }
    }
    return LaunchApplication(window_, entry, error);
}

void App::ChangePin(const LaunchEntry& entry, bool pin) {
    if (!pin && IsProtectedPin(entry)) return;
    auto next = pins_;
    const auto match = std::find_if(next.begin(), next.end(), [&](const LaunchEntry& candidate) {
        return SameLaunch(entry, candidate);
    });
    if (pin && match == next.end()) next.push_back(entry);
    else if (!pin && match != next.end()) next.erase(match);
    try {
        EnsureSystemPins(next, showSettings_, showDesktop_);
        SavePins(configPath_.parent_path() / L"pins.ini", next);
        pins_ = std::move(next);
        RefreshApplications();
    } catch (const std::exception& error) {
        const std::wstring title = Texts(language_).savePinsErrorTitle;
        const std::wstring message(error.what(), error.what() + std::char_traits<char>::length(error.what()));
        MessageBoxW(window_, message.c_str(), title.c_str(), MB_OK | MB_ICONWARNING);
    }
}

void App::AddPaths(const std::vector<std::wstring>& paths) {
    auto next = pins_;
    try {
        for (const auto& path : paths) {
            auto entry = ResolveEntry(path);
            if (std::none_of(next.begin(), next.end(), [&](const LaunchEntry& candidate) {
                return SameLaunch(entry, candidate);
            })) next.push_back(std::move(entry));
        }
        EnsureSystemPins(next, showSettings_, showDesktop_);
        SavePins(configPath_.parent_path() / L"pins.ini", next);
        pins_ = std::move(next);
        RefreshApplications();
    } catch (const std::exception& error) {
        const std::wstring title = Texts(language_).addItemsErrorTitle;
        const std::wstring message(error.what(), error.what() + std::char_traits<char>::length(error.what()));
        MessageBoxW(window_, message.c_str(), title.c_str(), MB_OK | MB_ICONWARNING);
    }
}

void App::UpdateSystemPins() {
    const auto previous = pins_;
    auto next = pins_;
    EnsureSystemPins(next, showSettings_, showDesktop_);
    SavePins(configPath_.parent_path() / L"pins.ini", next);
    try {
        SaveSettings();
    } catch (...) {
        try { SavePins(configPath_.parent_path() / L"pins.ini", previous); } catch (...) {}
        throw;
    }
    pins_ = std::move(next);
    RefreshApplications();
}

void App::AddPinnedItems() {
    OpenSettings(6);
}

void App::OpenTaskManager() {
    if (options_.smokeTest) return;
    try {
        if (!taskManager_) taskManager_ = std::make_unique<TaskManager>(language_);
        taskManager_->SetLanguage(language_);
        taskManager_->Show();
    } catch (const std::exception&) {
        taskManager_.reset();
        MessageBoxW(window_, language_ == Language::Chinese ? L"无法打开任务管理器，请重试。" : L"Could not open Task Manager. Please try again.",
            L"Nuvio", MB_OK | MB_ICONWARNING);
    }
}

void App::ContextMenu(POINT point, bool fromTray) {
    if (options_.smokeTest || menuOpen_) return;
    RefreshApplications();
    const auto hit = fromTray ? std::nullopt : HitTest(layout_, static_cast<float>(point.x - origin_.x) / scale_,
        static_cast<float>(point.y - origin_.y) / scale_);
    const auto selected = hit && *hit < items_.size() ? std::optional<DockItem>(items_[*hit]) : std::nullopt;
    std::vector<glass::MenuItem> menu;
    using Symbol = glass::Symbol;
    const auto separator = [&]() { menu.push_back({0, L"", Symbol::None, false, false, true}); };
    const auto& strings = Texts(language_);
    if (selected) {
        const bool isApplication = !selected->entry.destination && !IsShowDesktopEntry(selected->entry) && !IsSettingsEntry(selected->entry);
        menu.push_back({9, IsShowDesktopEntry(selected->entry) ? strings.showDesktopAction :
            isApplication ? strings.menuOpenSwitch : strings.menuOpen,
            IsShowDesktopEntry(selected->entry) ? Symbol::Desktop : Symbol::Open});
        if (isApplication) menu.push_back({10, strings.menuNewInstance, Symbol::Add});
        if (IsRecycleBin(selected->entry)) menu.push_back({15, strings.emptyRecycleBin, Symbol::Close, !recycleFull_, false, false, true});
        if (!IsProtectedPin(selected->entry)) {
            menu.push_back({11, selected->pinned ? strings.menuRemove : strings.menuKeep, Symbol::Pin});
        }
        if (!selected->windows.empty()) {
            separator();
            menu.push_back({endTaskMenuCommand, strings.menuEndTask, Symbol::Close, false, false, false, true});
        }
        separator();
        menu.push_back({settingsMenuCommand, strings.menuSettings, Symbol::Settings});
    } else {
        menu.push_back({8, strings.menuAddItems, Symbol::Pin});
        separator();
        menu.push_back({1, strings.menuAutoHide, Symbol::AutoHide, false, autoHide_});
        menu.push_back({settingsMenuCommand, strings.menuSettings, Symbol::Settings});
        separator();
        menu.push_back({16, language_ == Language::Chinese ? L"任务管理器" : L"Task Manager", Symbol::Open});
        separator();
        menu.push_back({7, strings.menuQuit, Symbol::Quit, false, false, false, true});
    }
    menuOpen_ = true;
    KillTimer(window_, hideTimer);
    label_.reset();
    if (!options_.profileDirectory.empty()) SetPropW(window_, L"WinDock.TestMenuOpen", reinterpret_cast<HANDLE>(1));
    struct MenuGuard {
        bool& open;
        HWND owner;
        ~MenuGuard() { open = false; RemovePropW(owner, L"WinDock.TestMenuOpen"); }
    } guard{menuOpen_, window_};
    Render();
    SetForegroundWindow(window_);
    const UINT command = glass::TrackMenu(window_, point, std::move(menu),
        fromTray ? glass::MenuStyle::SolidTray : glass::MenuStyle::SolidDock);
    if (!options_.profileDirectory.empty()) SetPropW(window_, L"WinDock.TestMenuCommand", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(command) + 1));
    PostMessageW(window_, WM_NULL, 0, 0);
    if (command == 1) {
        const bool previous = autoHide_;
        autoHide_ = !previous;
        ClearMonitorEdge();
        hiddenTarget_ = 0;
        try {
            SaveSettings();
        } catch (const std::exception& error) {
            autoHide_ = previous;
            const std::wstring message(error.what(), error.what() + std::char_traits<char>::length(error.what()));
            MessageBoxW(window_, message.c_str(), Texts(language_).savePinsErrorTitle, MB_OK | MB_ICONWARNING);
        }
        ConfigureRemoteTriggers(SelectedMonitor());
        UpdateSettingsControls();
        EnsureAnimation();
    }
    else if (command == settingsMenuCommand) OpenSettings();
    else if (command == 16) OpenTaskManager();
    else if (command == 7) { menuOpen_ = false; SendMessageW(window_, WM_CLOSE, 0, 0); return; }
    else if (command == 8) AddPinnedItems();
    else if (command == endTaskMenuCommand && selected) RequestCloseAppWindows(*selected);
    else if ((command == 9 || command == 10) && hit) OpenItem(*hit, command == 10);
    else if (command == 15 && selected) {
        SHEmptyRecycleBinW(window_, nullptr, 0);
        RefreshRecycleBin(); RefreshApplications();
    }
    else if (command == 11 && selected) ChangePin(selected->entry, !selected->pinned);
    menuOpen_ = false;
    UpdateTaskbarInteraction();
    MouseLeave();
    if (fromTray && command == 0 && trayIconAdded_) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = window_;
        data.uID = trayIconId;
        data.guidItem = trayIconGuid;
        data.uFlags = NIF_GUID;
        Shell_NotifyIconW(NIM_SETFOCUS, &data);
    }
}

void App::SmokeTick() {
    const double elapsed = std::chrono::duration<double>(Clock::now() - testStart_).count();
    if (elapsed >= nextSample_) {
        samples_.push_back(SampleMemory(elapsed));
        nextSample_ = elapsed + 1;
    }
    if (!idleStarted_ && elapsed >= 0.5 && renderer_.IconsReady()) {
        idleStarted_ = true;
        idleStart_ = elapsed;
        idleFrameStart_ = frameCount_;
        idleCpuStart_ = ProcessCpuSeconds();
    }
    if (idleStarted_ && !idleChecked_ && elapsed - idleStart_ >= 1.3) {
        idleChecked_ = true;
        idlePassed_ = idleFrameStart_ == frameCount_;
        idleCpuPercent_ = (ProcessCpuSeconds() - idleCpuStart_) / (elapsed - idleStart_) * 100;
    }
    const double progress = idleStarted_ ? elapsed - (idleStart_ - 0.5) : 0;
    if (progress >= options_.duration) { FinishSmokeTest(); return; }
    if (!idleChecked_) return;
    const float phase = static_cast<float>(std::fmod(progress, 10.0));
    float nextHover = 0, nextHidden = 0;
    float nextX = pointerX_;
    if (phase >= 2 && phase < 4.5f) {
        nextHover = 1;
        const float width = BaseWidth(icons_.size(), metrics_) - metrics_.padding * 2;
        nextX = frameWidth_ * 0.5f + std::sin((phase - 2) * 2.5f) * width * 0.40f;
        if (!testBounced_ && phase >= 3) { testBounced_ = true; StartBounce(2 % icons_.size()); }
    } else if (phase >= 4.5f && phase < 6.5f) {
        nextHidden = 1;
    } else if (phase >= 6.5f && phase < 8.3f) {
        nextHover = 1;
        nextX = frameWidth_ * 0.5f;
    }
    sawHidden_ |= hidden_ > 0.999f;
    sawMagnification_ |= hover_ > 0.99f;
    if (nextHover != hoverTarget_ || nextHidden != hiddenTarget_ || nextX != pointerX_) {
        hoverTarget_ = nextHover;
        hiddenTarget_ = nextHidden;
        pointerX_ = nextX;
        EnsureAnimation();
    }
}

void App::FinishSmokeTest() {
    KillTimer(window_, testTimer);
    samples_.push_back(SampleMemory(std::chrono::duration<double>(Clock::now() - testStart_).count()));
    const bool passed = idleChecked_ && idlePassed_ && sawHidden_ && sawMagnification_ && testBounced_;
    if (!options_.report.empty()) {
        WriteReport(options_.report, samples_, icons_.size(), scale_, pixelWidth_, pixelHeight_,
            frameCount_, timing_, idlePassed_, idleCpuPercent_, passed, options_.trackApplications);
    }
    PostQuitMessage(passed ? 0 : 2);
}

LRESULT CALLBACK App::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        app->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (message == WM_NCDESTROY) {
        if (app && app->window_ == window) app->window_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    }
    if (!app) return DefWindowProcW(window, message, wparam, lparam);
    try {
        return app->HandleMessage(message, wparam, lparam);
    } catch (const std::exception& error) {
        app->failure_ = error.what();
        PostQuitMessage(1);
        return 0;
    }
}

LRESULT CALLBACK App::StatusBarWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* bar = reinterpret_cast<StatusBar*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        bar = static_cast<StatusBar*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        bar->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(bar));
    }
    if (message == WM_NCDESTROY) {
        if (bar) bar->window = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    }
    if (!bar) return DefWindowProcW(window, message, wparam, lparam);
    auto* app = bar->app;
    try {
        return app->HandleStatusBarMessage(*bar, message, wparam, lparam);
    } catch (const std::exception& error) {
        app->failure_ = error.what();
        PostQuitMessage(1);
        return 0;
    }
}

LRESULT App::HandleStatusBarMessage(StatusBar& bar, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case statusBarAppBarMessage:
        if (wparam == ABN_POSCHANGED && !configuring_ && !configuringStatusBars_ && !shuttingDown_) {
            transition_ = 1;
            ConfigureWindow(SelectedMonitor());
            Render();
        } else if (wparam == ABN_FULLSCREENAPP && !configuringStatusBars_ && !shuttingDown_) {
            UpdateFullscreen();
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(bar.window, &paint);
        RECT client{};
        GetClientRect(bar.window, &client);
        try {
            if (client.right > 0 && client.bottom > 0) {
                if (!bar.surface || bar.surface->Size().cx != client.right || bar.surface->Size().cy != client.bottom) {
                    bar.surface = std::make_unique<glass::LayeredSurface>(SIZE{client.right, client.bottom});
                }
                PaintStatusBar(bar, bar.surface->Dc(), client);
                bar.surface->Present(bar.window);
            }
        }
        catch (...) { EndPaint(bar.window, &paint); throw; }
        EndPaint(bar.window, &paint);
        return 0;
    }
    case WM_SIZE: {
        if (!configuringStatusBars_) LayoutStatusBars();
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MEASUREITEM:
        if (glass::MeasureMenu(reinterpret_cast<MEASUREITEMSTRUCT*>(lparam))) return TRUE;
        break;
    case WM_DRAWITEM:
        if (glass::DrawMenu(reinterpret_cast<DRAWITEMSTRUCT*>(lparam))) return TRUE;
        break;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(bar.window, &point);
        const bool icon = std::any_of(bar.iconBounds.begin(), bar.iconBounds.end(),
            [&](const RECT& rectangle) { return PtInRect(&rectangle, point); });
        const bool application = !statusBarApplication_.windows.empty() && PtInRect(&bar.applicationBounds, point);
        return application || PtInRect(&bar.powerBounds, point) || PtInRect(&bar.desktopBounds, point) ||
            PtInRect(&bar.trayBounds, point) || icon ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEMOVE: {
        const POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        int hovered = -1;
        for (std::size_t index = 0; index < bar.iconBounds.size(); ++index) {
            if (PtInRect(&bar.iconBounds[index], point)) hovered = static_cast<int>(index);
        }
        const bool own = PtInRect(&bar.trayBounds, point) != FALSE;
        const bool application = !statusBarApplication_.windows.empty() && PtInRect(&bar.applicationBounds, point);
        const bool power = PtInRect(&bar.powerBounds, point) != FALSE;
        const bool desktop = PtInRect(&bar.desktopBounds, point) != FALSE;
        if (bar.applicationHovered != application || bar.trayHovered != own || bar.hovered != hovered ||
            bar.powerHovered != power || bar.desktopHovered != desktop) {
            bar.powerHovered = power;
            bar.desktopHovered = desktop;
            bar.applicationHovered = application;
            bar.trayHovered = own;
            bar.hovered = hovered;
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, bar.window, 0};
            TrackMouseEvent(&tracking);
            InvalidateRect(bar.window, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        bar.powerHovered = false;
        bar.desktopHovered = false;
        bar.applicationHovered = false;
        bar.trayHovered = false;
        bar.hovered = -1;
        InvalidateRect(bar.window, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP: {
        const POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (PtInRect(&bar.powerBounds, point)) {
            POINT anchor{bar.powerBounds.left, bar.powerBounds.bottom};
            ClientToScreen(bar.window, &anchor);
            OpenStatusBarPowerMenu(bar, anchor);
            return 0;
        }
        if (PtInRect(&bar.desktopBounds, point)) {
            MinimizeAllWindows(bar.window);
            return 0;
        }
        if (!statusBarApplication_.windows.empty() && PtInRect(&bar.applicationBounds, point)) {
            POINT anchor{bar.applicationBounds.left, bar.applicationBounds.bottom};
            ClientToScreen(bar.window, &anchor);
            ChooseWindowAt(statusBarApplication_.windows, bar.window, anchor);
            return 0;
        }
        for (std::size_t index = 0; index < bar.iconBounds.size(); ++index) {
            if (systemTray_ && PtInRect(&bar.iconBounds[index], point)) {
                systemTray_->Activate(statusBarIcons_[index], false);
                return 0;
            }
        }
        if (PtInRect(&bar.trayBounds, point)) OpenSettings();
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (point.x == -1 && point.y == -1) GetCursorPos(&point);
        POINT client = point;
        ScreenToClient(bar.window, &client);
        for (std::size_t index = 0; index < bar.iconBounds.size(); ++index) {
            if (systemTray_ && PtInRect(&bar.iconBounds[index], client)) {
                RECT bounds = bar.iconBounds[index];
                MapWindowPoints(bar.window, nullptr, reinterpret_cast<POINT*>(&bounds), 2);
                systemTray_->Activate(statusBarIcons_[index], true, bounds);
                return 0;
            }
        }
        ContextMenu(point, true);
        return 0;
    }
    case WM_DPICHANGED:
        if (!configuringStatusBars_) SetTimer(window_, displayTimer, 100, nullptr);
        return 0;
    case WM_TIMECHANGE:
        GetLocalTime(&statusBarTime_);
        InvalidateStatusBars();
        return 0;
    case WM_THEMECHANGED:
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_SETTINGCHANGE:
        ApplyStatusBarAppearance();
        return 0;
    case WM_DESTROY:
        bar.tooltip = nullptr;
        if (std::exchange(bar.registered, false)) SHAppBarMessage(ABM_REMOVE, &bar.appBar);
        return 0;
    }
    return DefWindowProcW(bar.window, message, wparam, lparam);
}

LRESULT App::HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == taskbarPositionChangedMessage) {
        UpdateTaskbarInteraction(reinterpret_cast<HWND>(lparam));
        return 0;
    }
    if (message == statusBarMetadataReady) {
        if (!applicationMetadata_ || !showStatusBarApplication_) return 0;
        const auto icon = applicationMetadata_->Get(statusBarApplication_.entry, language_);
        if (icon == statusBarApplicationIcon_) return 0;
        statusBarApplicationIcon_ = icon;
        statusBarWindowTitle_ = showStatusBarWindowTitle_ && statusBarActiveWindow_ ? WindowTitle(statusBarActiveWindow_) : std::wstring{};
        if (statusBarWindowTitle_ == icon.label) statusBarWindowTitle_.clear();
        for (auto& bar : statusBars_) LayoutStatusBarApplication(*bar);
        InvalidateStatusBars();
        return 0;
    }
    if (message == statusBarApplicationIconReady) {
        if (statusBarApplicationIcons_) {
            statusBarApplicationIcons_->AcknowledgeNotifications();
            InvalidateStatusBars();
        }
        return 0;
    }
    if (message == systemTrayChangedMessage) {
        if (systemTray_ && !shuttingDown_) UpdateStatusBarIcons();
        return 0;
    }
    if (message == WM_HOTKEY) {
        if (recordingHotkey_ != HotkeyTarget::None) {
            const Hotkey pressed{LOWORD(lparam), HIWORD(lparam)};
            FinishHotkeyRecording(Shortcut(recordingHotkey_).SameKeys(pressed) ? L"" : SearchTexts(language_).conflict);
            return 0;
        }
        if (dockHotkey_.Handles(wparam)) {
            if (dockHotkey_.ShouldTrigger(static_cast<DWORD>(GetMessageTime()))) RevealDock();
            return 0;
        }
        if (taskManagerHotkey_.Handles(wparam)) {
            if (taskManagerHotkey_.ShouldTrigger(static_cast<DWORD>(GetMessageTime()))) OpenTaskManager();
            return 0;
        }
    }
    if (quickSearch_ && quickSearch_->HandleMessage(message, wparam)) {
        if (message == quickSearchCatalogMessage || message == clipboardLogMessage) UpdateQuickSearchSettings();
        return 0;
    }
    if (message == activateSettingsMessage) {
        OpenSettings();
        return 0;
    }
    if (message == updateCheckedMessage) {
        if (CurrentUpdateStatus() == UpdateStatus::Ready) KillTimer(window_, updateTimer);
        UpdateVersionControls();
        return 0;
    }
    if (WindowEvents::DispatchShell(message, wparam, lparam)) return 0;
    if (message == applicationAttentionMessage) {
        HWND target = reinterpret_cast<HWND>(lparam);
        if (!IsWindow(target)) return 0;
        if (const HWND root = GetAncestor(target, GA_ROOTOWNER)) target = root;
        DWORD processId = 0;
        GetWindowThreadProcessId(target, &processId);
        if (!processId || processId == GetCurrentProcessId()) return 0;
        const HWND foreground = GetForegroundWindow();
        if (foreground == target || GetAncestor(foreground, GA_ROOTOWNER) == target) return 0;
        const auto existing = std::find_if(attentionWindows_.begin(), attentionWindows_.end(), [&](const AttentionWindow& item) {
            return item.handle == target && item.processId == processId;
        });
        // Explorer also sends HSHELL_FLASH for the final toggle. Let the pulse expire after the last event.
        const auto expires = wparam == HSHELL_FLASH ? GetTickCount64() + 3000 : 0;
        if (existing != attentionWindows_.end()) {
            if (existing->expires) existing->expires = expires;
            return 0;
        }
        attentionWindows_.push_back({target, processId, expires});
        UpdateAttentionItems();
        if (!fullscreen_ && hidden_ < 0.999f) Render();
        return 0;
    }
    if (message == taskbarCreated_ && taskbarCreated_) {
        if (!UpdateTrayIcon(true)) OutputDebugStringW(L"Nuvio could not restore its notification icon.\n");
        if (systemTray_) systemTray_->Refresh();
        // Duplicate notifications can arrive with the same Explorer window.
        // Removing live appbars makes Explorer move its edge above our trigger.
        const HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (primary != shellTaskbar_) {
            shellTaskbar_ = primary;
            const bool wasConfiguring = std::exchange(configuringStatusBars_, true);
            for (auto& bar : statusBars_) {
                if (std::exchange(bar->registered, false)) SHAppBarMessage(ABM_REMOVE, &bar->appBar);
            }
            configuringStatusBars_ = wasConfiguring;
        }
        if (originalTaskbarState_) {
            APPBARDATA data{};
            data.cbSize = sizeof(data);
            if (!(SHAppBarMessage(ABM_GETSTATE, &data) & ABS_AUTOHIDE)) {
                data.lParam = appliedTaskbarState_;
                SHAppBarMessage(ABM_SETSTATE, &data);
            }
        }
        WatchRecycleBin(); RefreshRecycleBin();
        SetTimer(window_, displayTimer, 250, nullptr);
        return 0;
    }
    switch (message) {
    case testDockStateMessage:
        if (options_.profileDirectory.empty()) break;
        return (renderer_.IconsReady() ? 1 : 0) | (animationTimer_ ? 2 : 0) | (mouseActive_ ? 4 : 0) |
            (edgeReveal_ ? 8 : 0) | (hiddenTarget_ == 1 ? 16 : 0) | (hidden_ == 1 ? 32 : 0) |
            (TaskbarExpanded() ? 64 : 0) | (bottomTaskbar_ ? 128 : 0);
    case dockEdgePointerMessage:
        // Coalesce strip and raw mouse events. The strip also works when raw input is unavailable.
        if (!monitorCheckPending_) monitorCheckPending_ = SetTimer(window_, monitorPositionTimer, 16, nullptr) != 0;
        return 0;
    case WM_INPUT: {
        RAWINPUT input{};
        UINT bytes = sizeof(input);
        const UINT read = GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, &input, &bytes, sizeof(RAWINPUTHEADER));
        if (monitorInputRegistered_ && read != static_cast<UINT>(-1) &&
            read >= sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) && input.header.dwType == RIM_TYPEMOUSE &&
            (input.data.mouse.lLastX || input.data.mouse.lLastY || input.data.mouse.usButtonFlags ||
                (input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))) {
            // Raw input can precede the system cursor update; sample once after that update settles.
            if (!options_.profileDirectory.empty()) SetPropW(window_, L"WinDock.TestRawMouseCount", reinterpret_cast<HANDLE>(++testRawMouseCount_));
            if (!monitorCheckPending_) monitorCheckPending_ = SetTimer(window_, monitorPositionTimer, 16, nullptr) != 0;
        }
        return DefWindowProcW(window_, message, wparam, lparam);
    }
    case trayIconMessage: {
        if (options_.smokeTest || !showTrayIcon_ || !trayIconAdded_) return 0;
        const UINT id = trayIconVersion4_ ? HIWORD(lparam) : static_cast<UINT>(wparam);
        if (id != trayIconId) return 0;
        const UINT event = trayIconVersion4_ ? LOWORD(lparam) : static_cast<UINT>(lparam);
        if (event == NIN_SELECT || event == NIN_KEYSELECT || (!trayIconVersion4_ && event == WM_LBUTTONUP)) {
            OpenSettings();
        } else if (event == WM_CONTEXTMENU || (!trayIconVersion4_ && event == WM_RBUTTONUP)) {
            POINT point{};
            if (trayIconVersion4_) point = {GET_X_LPARAM(wparam), GET_Y_LPARAM(wparam)};
            else GetCursorPos(&point);
            if (point.x == -1 && point.y == -1) {
                NOTIFYICONIDENTIFIER identity{};
                identity.cbSize = sizeof(identity);
                identity.guidItem = trayIconGuid;
                RECT bounds{};
                if (SUCCEEDED(Shell_NotifyIconGetRect(&identity, &bounds))) point = {bounds.left, bounds.top};
                else GetCursorPos(&point);
            }
            ContextMenu(point, true);
        }
        return 0;
    }
    case WM_MEASUREITEM:
        if (glass::MeasureMenu(reinterpret_cast<MEASUREITEMSTRUCT*>(lparam))) return TRUE;
        break;
    case WM_DRAWITEM:
        if (glass::DrawMenu(reinterpret_cast<DRAWITEMSTRUCT*>(lparam))) return TRUE;
        break;
    case WM_COMMAND:
        if (LOWORD(wparam) == settingsMenuCommand) { OpenSettings(); return 0; }
        break;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window_, &paint);
        EndPaint(window_, &paint);
        return 0;
    }
    case WM_NCHITTEST: {
        const float x = static_cast<float>(GET_X_LPARAM(lparam) - origin_.x) / scale_;
        const float y = static_cast<float>(GET_Y_LPARAM(lparam) - origin_.y) / scale_;
        if (autoHide_ && !dragEntry_ && !menuOpen_ && TaskbarExpanded()) return HTTRANSPARENT;
        if (hidden_ >= 0.999f) {
            return x >= layout_.trigger.left && x <= layout_.trigger.right && y >= layout_.trigger.top - 1
                ? HTCLIENT : HTTRANSPARENT;
        }
        return InteractionBounds(layout_).Contains(x, y) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_APP + 2: renderer_.AcceptIcons(); Render(); return 0;
    case WM_APP + 3: Render(); return 0;
    case WM_APP + 5: {
        PIDLIST_ABSOLUTE* entries = nullptr;
        LONG event = 0;
        const HANDLE lock = SHChangeNotification_Lock(reinterpret_cast<HANDLE>(wparam), static_cast<DWORD>(lparam), &entries, &event);
        if (lock) SHChangeNotification_Unlock(lock);
        RefreshRecycleBin(); RefreshApplications();
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (!options_.smokeTest) BeginDrag(static_cast<float>(GET_X_LPARAM(lparam)) / scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / scale_);
        return 0;
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        if (dragEntry_) EndDrag(true);
        return DefWindowProcW(window_, message, wparam, lparam);
    case WM_KEYDOWN:
        if (wparam == VK_ESCAPE && dragEntry_) { EndDrag(true); return 0; }
        break;
    case WM_MOUSEMOVE:
        MouseMove(static_cast<float>(GET_X_LPARAM(lparam)) / scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / scale_);
        return 0;
    case WM_MOUSELEAVE: if (!options_.smokeTest) MouseLeave(); return 0;
    case WM_LBUTTONUP:
        if (!options_.smokeTest) {
            if (suppressClick_) { suppressClick_ = false; return 0; }
            if (dragEntry_) {
                UpdateDrag(static_cast<float>(GET_X_LPARAM(lparam)) / scale_, static_cast<float>(GET_Y_LPARAM(lparam)) / scale_);
                const bool wasDragging = dragging_;
                EndDrag(false);
                if (wasDragging) return 0;
            }
            const auto item = HitTest(layout_, static_cast<float>(GET_X_LPARAM(lparam)) / scale_,
                static_cast<float>(GET_Y_LPARAM(lparam)) / scale_);
            if (item) OpenItem(*item, (GetKeyState(VK_SHIFT) & 0x8000) != 0);
            else if (icons_.empty()) AddPinnedItems();
        }
        return 0;
    case WM_CONTEXTMENU: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (point.x == -1 && point.y == -1) GetCursorPos(&point);
        ContextMenu(point);
        return 0;
    }
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wparam);
        struct Drop { HDROP value; ~Drop() { DragFinish(value); } } owner{drop};
        if (options_.smokeTest) return 0;
        const UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
        std::vector<std::wstring> paths;
        for (UINT i = 0; i < count && i < 33; ++i) {
            const UINT length = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring path(static_cast<std::size_t>(length) + 1, L'\0');
            DragQueryFileW(drop, i, path.data(), length + 1);
            path.resize(length);
            paths.push_back(std::move(path));
        }
        AddPaths(paths);
        return 0;
    }
    case applicationChanged: {
        const bool refreshNeeded = windowEvents_.Acknowledge();
        UpdateFullscreen();
        UpdateStatusBarWindowTitle();
        if (!refreshNeeded) return 0;
        if (!refreshPending_) {
            refreshPending_ = true;
            if (!SetTimer(window_, applicationTimer, 200, nullptr)) throw std::runtime_error("Application timer failed");
        }
        return 0;
    }
    case WM_TIMER:
        if (wparam == hideTimer) {
            KillTimer(window_, hideTimer);
            if (autoHide_ && !mouseActive_ && !menuOpen_ && !edgeReveal_) { hiddenTarget_ = 1; EnsureAnimation(); }
        } else if (wparam == labelTimer) {
            KillTimer(window_, labelTimer);
            label_ = hovered_;
            Render();
        } else if (wparam == applicationTimer) {
            if (!menuOpen_ && !dragEntry_) {
                KillTimer(window_, applicationTimer);
                refreshPending_ = false;
                RefreshApplications();
            }
        } else if (wparam == attentionTimer) {
            const bool expired = ExpireAttention();
            if ((motionEnabled_ || expired) && !fullscreen_ && hidden_ < 0.999f) Render();
        } else if (wparam == monitorEdgeTimer) {
            CheckMonitorEdge(true);
        } else if (wparam == monitorPositionTimer) {
            KillTimer(window_, monitorPositionTimer);
            monitorCheckPending_ = false;
            CheckMonitorEdge();
        } else if (wparam == taskbarHideTimer) {
            if (hideWindowsTaskbar_ && !originalTaskbarState_) {
                SetTaskbarAutoHide(true);
                if (originalTaskbarState_) SetTimer(window_, displayTimer, 100, nullptr);
            }
        } else if (wparam == updateTimer) StartUpdateCheck();
        else if (wparam == dockClockTimer) {
            if (showDockClock_ && !fullscreen_ && hidden_ < 0.999f) Render();
        }
        else if (wparam == statusBarChangeTimer) {
            if (!initializing_ && !configuring_ && !configuringStatusBars_ && !changingStatusBar_) {
                KillTimer(window_, statusBarChangeTimer);
                if (pendingStatusBar_ && !shuttingDown_) {
                    const bool enabled = *pendingStatusBar_;
                    SetStatusBar(enabled);
                    UpdateSettingsControls();
                }
            }
        }
        else if (wparam == statusBarTimer) {
            GetLocalTime(&statusBarTime_);
            InvalidateStatusBars();
        }
        else if (wparam == testTimer) SmokeTick();
        else if (wparam == displayTimer) {
            KillTimer(window_, displayTimer);
            ApplyAppearance();
            ConfigureWindow(SelectedMonitor());
            UpdateFullscreen();
            Render();
        }
        return 0;
    case WM_DPICHANGED: {
        if (configuring_) return 0;
        transition_ = 1;
        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        ConfigureWindow(MonitorFromRect(suggested, MONITOR_DEFAULTTONEAREST));
        Render();
        return 0;
    }
    case WM_POWERBROADCAST:
        if (wparam == PBT_APMRESUMEAUTOMATIC) SetTimer(window_, displayTimer, 250, nullptr);
        return TRUE;
    case WM_TIMECHANGE:
        if (showDockClock_ && !fullscreen_ && hidden_ < 0.999f) Render();
        GetLocalTime(&statusBarTime_);
        InvalidateStatusBars();
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        if (!options_.smokeTest) {
            BOOL clientAnimation = TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnimation, 0);
            motionEnabled_ = clientAnimation != FALSE;
            if (!motionEnabled_) EnsureAnimation();
        }
        SetTimer(window_, displayTimer, 100, nullptr);
        return 0;
    case WM_CLOSE:
        if (initializing_ || configuring_ || configuringStatusBars_ || changingStatusBar_) {
            closeRequested_ = true;
            return 0;
        }
        closeRequested_ = false;
        if (pendingStatusBar_) SetStatusBar(*pendingStatusBar_);
        if (settingsWindow_) {
            SendMessageW(settingsWindow_, WM_CLOSE, 0, 0);
            if (settingsWindow_) return 0;
        }
        shuttingDown_ = true;
        DestroyWindow(window_);
        return 0;
    case WM_DESTROY:
        shuttingDown_ = true;
        taskManagerHotkey_.Reset();
        taskManager_.reset();
        if (!options_.profileDirectory.empty()) {
            RemovePropW(window_, L"WinDock.TestRawMouseCount");
            RemovePropW(window_, L"WinDock.TestMenuCommand");
            RemovePropW(window_, L"WinDock.TestMonitorEdge");
        }
        quickSearch_.reset(); ConfigureMonitorInput(false); DestroyRemoteTriggers(); DestroyStatusBar(); RemoveTrayIcon(); renderer_.StopLoader(); windowEvents_.Stop(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}
} // namespace dock
