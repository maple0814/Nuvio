#include "app.hpp"
#include "profile_store.hpp"
#include "resource_ids.h"
#include "settings_theme.hpp"
#include "version.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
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
constexpr UINT updateIntervalMs = 24 * 60 * 60 * 1000;
constexpr float dockClockWidth = 128.0f;
constexpr UINT applicationChanged = WM_APP + 1;
constexpr UINT trayIconMessage = WM_APP + 6;
constexpr UINT statusBarAppBarMessage = WM_APP + 55;
constexpr UINT testDockStateMessage = WM_APP + 49;
constexpr UINT trayIconId = 1;
constexpr GUID trayIconGuid{0xe958f320, 0xc465, 0x49c1, {0x8a, 0x2a, 0xf2, 0xa2, 0x85, 0xfb, 0xa7, 0xb8}};
constexpr UINT settingsMenuCommand = 12;
constexpr UINT endTaskMenuCommand = 13;
constexpr UINT taskbarStateMask = ABS_AUTOHIDE | ABS_ALWAYSONTOP;
constexpr wchar_t windowClass[] = L"WinDock.VisualPrototype";
constexpr wchar_t statusBarWindowClass[] = L"WinDock.StatusBar";
constexpr wchar_t startupRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t startupRunValue[] = L"Nuvio";

bool ClearTaskbarRecoveryRecord(const std::filesystem::path& configPath) {
    WritePrivateProfileStringW(L"Dock", L"TaskbarOverride", L"0", configPath.c_str());
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, configPath.c_str());
    return GetPrivateProfileIntW(L"Dock", L"TaskbarOverride", 1, configPath.c_str()) == 0;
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
    dockHotkey_.Reset();
    quickSearch_.reset();
    installedAppScanThread_.request_stop();
    ConfigureMonitorInput(false);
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
    showTrayIcon_ = GetPrivateProfileIntW(L"Dock", L"ShowTrayIcon", 1, configPath_.c_str()) != 0;
    followMouseMonitor_ = GetPrivateProfileIntW(L"Dock", L"FollowMouseMonitor", 1, configPath_.c_str()) != 0;
    quickSearchEnabled_ = GetPrivateProfileIntW(L"Dock", L"QuickSearchEnabled", 0, configPath_.c_str()) != 0;
    clipboardEnabled_ = GetPrivateProfileIntW(L"Dock", L"SearchClipboardEnabled", 0, configPath_.c_str()) != 0;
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
    wchar_t searchDirectory[32768]{};
    GetPrivateProfileStringW(L"Dock", L"SearchAppDirectory", L"", searchDirectory, 32768, configPath_.c_str());
    searchAppDirectory_ = searchDirectory;
    GetPrivateProfileStringW(L"Dock", L"ClipboardHistoryDirectory", L"", searchDirectory, 32768, configPath_.c_str());
    clipboardDirectory_ = searchDirectory;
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
    if (enabled) {
        if (originalTaskbarState_) return;
        if (!FindWindowW(L"Shell_TrayWnd", nullptr)) {
            throw std::runtime_error("The Windows taskbar is unavailable");
        }
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        const UINT original = static_cast<UINT>(SHAppBarMessage(ABM_GETSTATE, &data));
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
        {L"ShowTrayIcon", showTrayIcon_ ? L"1" : L"0"},
        {L"QuickSearchEnabled", quickSearchEnabled_ ? L"1" : L"0"},
        {L"SearchClipboardEnabled", clipboardEnabled_ ? L"1" : L"0"},
        {L"ClipboardHistoryDirectory", clipboardDirectory_.wstring()},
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
    if (statusBarWindow_ || options_.smokeTest) return;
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

    statusBarWindow_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
        statusBarWindowClass, L"Nuvio status bar", WS_POPUP, 0, 0, 1, 1,
        nullptr, nullptr, wc.hInstance, this);
    if (!statusBarWindow_) throw std::runtime_error("Status bar window creation failed");

    if (!RegisterStatusBarAppBar()) {
        DestroyStatusBar();
        throw std::runtime_error("Status bar could not register with the Windows shell");
    }
    if (!SetTimer(statusBarWindow_, statusBarTimer, 1000, nullptr)) {
        DestroyStatusBar();
        throw std::runtime_error("Status bar timer creation failed");
    }
    ConfigureStatusBar(SelectedMonitor());
    if (fullscreen_) ShowWindow(statusBarWindow_, SW_HIDE);
}

void App::DestroyStatusBar() noexcept {
    if (!statusBarWindow_) return;
    KillTimer(statusBarWindow_, statusBarTimer);
    if (statusBarAppBarRegistered_) {
        SHAppBarMessage(ABM_REMOVE, &statusBarAppBar_);
        statusBarAppBarRegistered_ = false;
    }
    const HWND window = statusBarWindow_;
    if (IsWindow(window)) DestroyWindow(window);
    if (statusBarWindow_ == window) statusBarWindow_ = nullptr;
}

bool App::RegisterStatusBarAppBar() {
    if (!statusBarWindow_) return false;
    if (statusBarAppBarRegistered_) return true;
    statusBarAppBar_ = {};
    statusBarAppBar_.cbSize = sizeof(statusBarAppBar_);
    statusBarAppBar_.hWnd = statusBarWindow_;
    statusBarAppBar_.uCallbackMessage = statusBarAppBarMessage;
    statusBarAppBarRegistered_ = SHAppBarMessage(ABM_NEW, &statusBarAppBar_) != FALSE;
    return statusBarAppBarRegistered_;
}

void App::ConfigureStatusBar(HMONITOR monitor) {
    if (!statusBarWindow_ || !showStatusBar_) return;
    if (!RegisterStatusBarAppBar()) {
        ShowWindow(statusBarWindow_, SW_HIDE);
        return;
    }
    if (!monitor) monitor = SelectedMonitor();

    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Status bar monitor information unavailable");

    const int provisionalHeight = MulDiv(34, static_cast<int>(GetDpiForWindow(statusBarWindow_)), 96);
    SetWindowPos(statusBarWindow_, HWND_TOPMOST, info.rcMonitor.left, info.rcMonitor.top,
        info.rcMonitor.right - info.rcMonitor.left, provisionalHeight,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    const int height = MulDiv(34, static_cast<int>(GetDpiForWindow(statusBarWindow_)), 96);

    statusBarAppBar_.cbSize = sizeof(statusBarAppBar_);
    statusBarAppBar_.hWnd = statusBarWindow_;
    statusBarAppBar_.uEdge = ABE_TOP;
    statusBarAppBar_.rc = {info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right, info.rcMonitor.top + height};
    SHAppBarMessage(ABM_QUERYPOS, &statusBarAppBar_);
    statusBarAppBar_.rc.bottom = statusBarAppBar_.rc.top + height;
    if (!SHAppBarMessage(ABM_SETPOS, &statusBarAppBar_)) {
        throw std::runtime_error("Windows could not position the status bar");
    }
    statusBarRect_ = statusBarAppBar_.rc;
    SetWindowPos(statusBarWindow_, HWND_TOPMOST, statusBarRect_.left, statusBarRect_.top,
        statusBarRect_.right - statusBarRect_.left, statusBarRect_.bottom - statusBarRect_.top,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | (fullscreen_ ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
    RECT client{};
    GetClientRect(statusBarWindow_, &client);
    const int hitWidth = MulDiv(58, static_cast<int>(GetDpiForWindow(statusBarWindow_)), 96);
    statusBarTrayBounds_ = {std::max(0L, client.right - hitWidth), 0, client.right, client.bottom};
    InvalidateRect(statusBarWindow_, nullptr, FALSE);
}

void App::PaintStatusBar(HDC dc, const RECT& client) {
    const UINT dpi = GetDpiForWindow(statusBarWindow_);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const float width = static_cast<float>(client.right) / scale;
    const float height = static_cast<float>(client.bottom) / scale;
    const float buttonLeft = width - 48;
    const D2D1_RECT_F button = D2D1::RectF(buttonLeft, 3, width - 8, height - 3);
    {
        glass::Canvas canvas(dc, client, dpi);
        canvas.Clear(settingsTheme::clear);
        canvas.Fill(D2D1::RectF(0, 0, width, height),
            glass::Color(settingsTheme::panelSidebar, glass::SurfaceAlpha(statusBarWindow_, 0.74f)));
        canvas.Line(0, height - 0.5f, width, height - 0.5f, glass::Color(settingsTheme::panelBorder, 0.65f));
        if (statusBarTrayHovered_) canvas.Round(button, 8, glass::Color(settingsTheme::panelHover, 0.8f));

        SYSTEMTIME time{};
        GetLocalTime(&time);
        wchar_t timeText[9]{};
        swprintf_s(timeText, L"%02d:%02d:%02d", time.wHour, time.wMinute, time.wSecond);
        canvas.Text(timeText, D2D1::RectF(width - 146, 0, buttonLeft - 12, height),
            glass::Color(settingsTheme::text), glass::Font::Section, DWRITE_TEXT_ALIGNMENT_TRAILING);

        const int hitWidth = MulDiv(58, static_cast<int>(dpi), 96);
        statusBarTrayBounds_ = {std::max(0L, client.right - hitWidth), 0, client.right, client.bottom};
    }

    if (trayIcon_) {
        const int iconSize = MulDiv(18, static_cast<int>(dpi), 96);
        const int x = client.right - MulDiv(28, static_cast<int>(dpi), 96) - iconSize / 2;
        const int y = (client.bottom - iconSize) / 2;
        DrawIconEx(dc, x, y, trayIcon_, iconSize, iconSize, 0, nullptr, DI_NORMAL);
    }
}

void App::SetStatusBar(bool enabled) {
    const bool previous = showStatusBar_;
    if (enabled == previous) return;
    if (enabled && !EnsureTrayIcon()) throw std::runtime_error("Status bar icon could not be loaded");

    showStatusBar_ = enabled;
    if (enabled) {
        try {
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
    if (!options_.smokeTest && hideWindowsTaskbar_) SetTaskbarAutoHide(true);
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
        quickSearch_ = std::make_unique<QuickSearch>(window_, [this](const LaunchEntry& entry, bool newInstance, DWORD& error) {
            return OpenSearchApplication(entry, newInstance, error);
        });
        ApplyQuickSearch();
        ApplyClipboard();
        ApplyHotkey(HotkeyTarget::Dock);
    }
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    renderer_.Initialize(window_);
    renderer_.SetAppearance(appearance_);
    if (!options_.smokeTest || options_.trackApplications) {
        windowEvents_.Start(window_, applicationChanged);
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
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    if (!UpdateTrayIcon()) OutputDebugStringW(L"Nuvio could not add its notification icon.\n");
    if (!ConfigureMonitorInput(followMouseMonitor_)) {
        followMouseMonitor_ = false;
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
    if (!monitor) monitor = SelectedMonitor();
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Monitor information unavailable");
    // Move first so GetDpiForWindow reflects the destination monitor. WM_DPICHANGED is handled after this move.
    if (configuring_) return;
    struct Guard { bool& value; ~Guard() { value = false; } } guard{configuring_};
    configuring_ = true;
    const HMONITOR current = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
    if (current != monitor) SetWindowPos(window_, nullptr, info.rcWork.left + 16, info.rcWork.top + 16,
        0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    ConfigureStatusBar(monitor);
    if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Monitor information unavailable");
    scale_ = options_.testScale.value_or(static_cast<float>(GetDpiForWindow(window_)) / 96.0f);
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
    const auto started = Clock::now();
    layout_ = ComputeLayout(icons_.size(), metrics_, frameWidth_, frameHeight_,
        animatedPointerX_, hover_, hidden_);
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
        dragSourcePinned_ && dragRemove_, insertionX, clockTime, clockDateWeekday);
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
    EnsureAnimation();
    if (autoHide_ && !menuOpen_ && !edgeReveal_) SetTimer(window_, hideTimer, 700, nullptr);
}

void App::RevealDock() {
    UpdateFullscreen();
    if (fullscreen_) return;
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

void App::RefreshApplications() {
    if (options_.smokeTest && !options_.trackApplications) return;
    auto windows = EnumerateAppWindows();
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
    if (quickSearch_) quickSearch_->UpdateSources(pins_);
    UpdatePinnedSettings();
    if (icons == icons_ && separators == separatorsBefore_) return;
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
    std::vector<glass::MenuItem> menu;
    const auto count = std::min(item.windows.size(), std::size_t{500});
    const HWND foreground = GetForegroundWindow();
    for (std::size_t i = 0; i < count; ++i) {
        menu.push_back({static_cast<UINT>(i + 1), item.windows[i].title, glass::Symbol::Open,
            false, item.windows[i].handle == foreground});
    }
    POINT point{};
    GetCursorPos(&point);
    menuOpen_ = true;
    KillTimer(window_, hideTimer);
    SetForegroundWindow(window_);
    const auto command = static_cast<std::size_t>(glass::TrackMenu(window_, point, std::move(menu)));
    PostMessageW(window_, WM_NULL, 0, 0);
    if (command && command <= count) ActivateAppWindow(item.windows[command - 1]);
    menuOpen_ = false;
    MouseLeave();
}

void App::OpenItem(std::size_t index, bool newInstance) {
    if (index >= items_.size()) return;
    const auto entry = items_[index].entry;
    if (IsShowDesktopEntry(entry)) {
        DWORD error = ERROR_SUCCESS;
        if (!ShowDesktop(error)) {
            const auto text = std::wstring(Texts(language_).cannotOpen) + L"\n" + entry.label +
                L"\n\nWindows error: " + std::to_wstring(error);
            MessageBoxW(window_, text.c_str(), L"Nuvio", MB_OK | MB_ICONWARNING);
        }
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
        menu.push_back({7, strings.menuQuit, Symbol::Quit, false, false, false, true});
    }
    menuOpen_ = true;
    KillTimer(window_, hideTimer);
    label_.reset();
    Render();
    SetForegroundWindow(window_);
    const UINT command = glass::TrackMenu(window_, point, std::move(menu),
        fromTray ? glass::MenuStyle::SolidTray : glass::MenuStyle::SolidDock);
    if (!options_.profileDirectory.empty()) SetPropW(window_, L"WinDock.TestMenuCommand", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(command) + 1));
    PostMessageW(window_, WM_NULL, 0, 0);
    if (command == 1) {
        const bool previous = autoHide_;
        autoHide_ = !previous;
        hiddenTarget_ = 0;
        try {
            SaveSettings();
        } catch (const std::exception& error) {
            autoHide_ = previous;
            const std::wstring message(error.what(), error.what() + std::char_traits<char>::length(error.what()));
            MessageBoxW(window_, message.c_str(), Texts(language_).savePinsErrorTitle, MB_OK | MB_ICONWARNING);
        }
        UpdateSettingsControls();
        EnsureAnimation();
    }
    else if (command == settingsMenuCommand) OpenSettings();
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
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        app->statusBarWindow_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (message == WM_NCDESTROY) {
        if (app && app->statusBarWindow_ == window) app->statusBarWindow_ = nullptr;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    }
    if (!app) return DefWindowProcW(window, message, wparam, lparam);
    try {
        return app->HandleStatusBarMessage(message, wparam, lparam);
    } catch (const std::exception& error) {
        app->failure_ = error.what();
        PostQuitMessage(1);
        return 0;
    }
}

LRESULT App::HandleStatusBarMessage(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE:
        glass::ApplyBackdrop(statusBarWindow_, true);
        return 0;
    case statusBarAppBarMessage:
        if (wparam == ABN_POSCHANGED && !configuring_) {
            transition_ = 1;
            ConfigureWindow(SelectedMonitor());
            Render();
        } else if (wparam == ABN_FULLSCREENAPP) {
            ShowWindow(statusBarWindow_, lparam ? SW_HIDE : SW_SHOWNOACTIVATE);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(statusBarWindow_, &paint);
        RECT client{};
        GetClientRect(statusBarWindow_, &client);
        try { PaintStatusBar(dc, client); }
        catch (...) { EndPaint(statusBarWindow_, &paint); throw; }
        EndPaint(statusBarWindow_, &paint);
        return 0;
    }
    case WM_SIZE: {
        RECT client{};
        GetClientRect(statusBarWindow_, &client);
        const int hitWidth = MulDiv(58, static_cast<int>(GetDpiForWindow(statusBarWindow_)), 96);
        statusBarTrayBounds_ = {std::max(0L, client.right - hitWidth), 0, client.right, client.bottom};
        return 0;
    }
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(statusBarWindow_, &point);
        return PtInRect(&statusBarTrayBounds_, point) ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEMOVE:
        if (!statusBarTrayHovered_) {
            statusBarTrayHovered_ = true;
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, statusBarWindow_, 0};
            TrackMouseEvent(&tracking);
            InvalidateRect(statusBarWindow_, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSELEAVE:
        statusBarTrayHovered_ = false;
        InvalidateRect(statusBarWindow_, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
        OpenSettings();
        return 0;
    case WM_CONTEXTMENU: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        if (point.x == -1 && point.y == -1) GetCursorPos(&point);
        ContextMenu(point, true);
        return 0;
    }
    case WM_TIMER:
        if (wparam == statusBarTimer) {
            InvalidateRect(statusBarWindow_, nullptr, FALSE);
            return 0;
        }
        break;
    case WM_DPICHANGED:
        InvalidateRect(statusBarWindow_, nullptr, FALSE);
        return 0;
    case WM_TIMECHANGE:
        InvalidateRect(statusBarWindow_, nullptr, FALSE);
        return 0;
    case WM_THEMECHANGED:
    case WM_DWMCOMPOSITIONCHANGED:
        glass::ApplyBackdrop(statusBarWindow_, true);
        InvalidateRect(statusBarWindow_, nullptr, FALSE);
        return 0;
    case WM_DESTROY:
        KillTimer(statusBarWindow_, statusBarTimer);
        if (statusBarAppBarRegistered_) {
            SHAppBarMessage(ABM_REMOVE, &statusBarAppBar_);
            statusBarAppBarRegistered_ = false;
        }
        statusBarWindow_ = nullptr;
        return 0;
    }
    return DefWindowProcW(statusBarWindow_, message, wparam, lparam);
}

LRESULT App::HandleMessage(UINT message, WPARAM wparam, LPARAM lparam) {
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
    if (message == taskbarCreated_ && taskbarCreated_) {
        if (!UpdateTrayIcon(true)) OutputDebugStringW(L"Nuvio could not restore its notification icon.\n");
        if (statusBarAppBarRegistered_) {
            SHAppBarMessage(ABM_REMOVE, &statusBarAppBar_);
            statusBarAppBarRegistered_ = false;
        }
        if (statusBarWindow_ && !RegisterStatusBarAppBar()) {
            ShowWindow(statusBarWindow_, SW_HIDE);
            OutputDebugStringW(L"Nuvio could not restore its top status bar appbar.\n");
        }
        if (statusBarWindow_) ConfigureWindow(SelectedMonitor());
        if (originalTaskbarState_) {
            APPBARDATA data{}; data.cbSize = sizeof(data); data.lParam = appliedTaskbarState_;
            SHAppBarMessage(ABM_SETSTATE, &data);
        }
        WatchRecycleBin(); RefreshRecycleBin();
        SetTimer(window_, displayTimer, 250, nullptr);
        return 0;
    }
    switch (message) {
    case testDockStateMessage:
        if (options_.profileDirectory.empty()) break;
        return (renderer_.IconsReady() ? 1 : 0) | (animationTimer_ ? 2 : 0) | (mouseActive_ ? 4 : 0) |
            (edgeReveal_ ? 8 : 0) | (hiddenTarget_ == 1 ? 16 : 0) | (hidden_ == 1 ? 32 : 0);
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
        if (hidden_ >= 0.999f) {
            const float inset = std::min(20.0f, (layout_.shelf.right - layout_.shelf.left) * 0.25f);
            return x >= layout_.shelf.left + inset && x <= layout_.shelf.right - inset && y >= frameHeight_ - 3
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
        } else if (wparam == monitorEdgeTimer) {
            CheckMonitorEdge(true);
        } else if (wparam == monitorPositionTimer) {
            KillTimer(window_, monitorPositionTimer);
            monitorCheckPending_ = false;
            CheckMonitorEdge();
        } else if (wparam == updateTimer) StartUpdateCheck();
        else if (wparam == dockClockTimer) {
            if (showDockClock_ && !fullscreen_ && hidden_ < 0.999f) Render();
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
        if (settingsWindow_) {
            SendMessageW(settingsWindow_, WM_CLOSE, 0, 0);
            if (settingsWindow_) return 0;
        }
        DestroyWindow(window_);
        return 0;
    case WM_DESTROY:
        if (!options_.profileDirectory.empty()) {
            RemovePropW(window_, L"WinDock.TestRawMouseCount");
            RemovePropW(window_, L"WinDock.TestMenuCommand");
            RemovePropW(window_, L"WinDock.TestMonitorEdge");
        }
        quickSearch_.reset(); ConfigureMonitorInput(false); DestroyStatusBar(); RemoveTrayIcon(); renderer_.StopLoader(); windowEvents_.Stop(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}
} // namespace dock
