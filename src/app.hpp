#pragma once

#include "diagnostics.hpp"
#include "applications.hpp"
#include "localization.hpp"
#include "renderer.hpp"
#include "glass_ui.hpp"
#include "installed_apps.hpp"
#include "quick_search.hpp"
#include "updates.hpp"
#include "system_tray.hpp"
#include "task_manager.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <shellapi.h>
#include <optional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace dock {
inline constexpr UINT activateSettingsMessage = WM_APP + 44;
inline constexpr UINT dockEdgePointerMessage = WM_APP + 62;
inline constexpr std::array<COLORREF, 5> statusBarBackgroundPresets{
    RGB(220, 226, 236), RGB(104, 112, 126), RGB(43, 49, 60), RGB(56, 116, 170), RGB(154, 104, 132)
};

inline constexpr COLORREF NearestStatusBarBackground(COLORREF color) {
    COLORREF nearest = statusBarBackgroundPresets.front();
    unsigned int nearestDistance = static_cast<unsigned int>(-1);
    for (const auto preset : statusBarBackgroundPresets) {
        const int red = static_cast<int>(GetRValue(color)) - GetRValue(preset);
        const int green = static_cast<int>(GetGValue(color)) - GetGValue(preset);
        const int blue = static_cast<int>(GetBValue(color)) - GetBValue(preset);
        const auto distance = static_cast<unsigned int>(3 * red * red + 4 * green * green + 2 * blue * blue);
        if (distance < nearestDistance) {
            nearestDistance = distance;
            nearest = preset;
        }
    }
    return nearest;
}

struct Options {
    bool smokeTest = false;
    bool trackApplications = false;
    std::size_t itemCount = 9;
    float duration = 12.0f;
    std::optional<float> testScale;
    std::filesystem::path report;
    std::filesystem::path profileDirectory;
};

class App {
public:
    explicit App(Options options);
    ~App();
    int Run(HINSTANCE instance);

private:
    using Clock = std::chrono::steady_clock;
    enum class HotkeyTarget { None, Dock, Search, Clipboard, Tasks };
    struct StatusBar {
        App* app = nullptr;
        HMONITOR monitor = nullptr;
        HWND window = nullptr, tooltip = nullptr;
        APPBARDATA appBar{};
        RECT bounds{}, powerBounds{}, desktopBounds{}, trayBounds{}, clockBounds{}, applicationBounds{};
        LONG titleLeft = 0;
        std::unique_ptr<glass::Session> glass;
        std::unique_ptr<glass::LayeredSurface> surface;
        std::vector<RECT> iconBounds;
        std::wstring applicationTip;
        std::vector<COLORREF> leftBackdrops, rightBackdrops;
        ULONGLONG backdropSampleAt = 0;
        int hovered = -1;
        bool registered = false, powerHovered = false, desktopHovered = false;
        bool trayHovered = false, applicationHovered = false, fullscreen = false;
    };
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK StatusBarWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK SettingsWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT HandleMessage(UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT HandleStatusBarMessage(StatusBar& bar, UINT message, WPARAM wparam, LPARAM lparam);
    void LoadSettings();
    void SaveSettings();
    void SetDockClock(bool enabled, bool onLeft, bool fullWeekday);
    void SetStatusBar(bool enabled);
    void CreateStatusBar();
    void DestroyStatusBar() noexcept;
    void DestroyStatusBarWindow(StatusBar& bar) noexcept;
    bool RegisterStatusBarAppBar(StatusBar& bar);
    void ConfigureStatusBars();
    void ConfigureStatusBar(StatusBar& bar);
    void PaintStatusBar(StatusBar& bar, HDC dc, const RECT& client);
    void ApplyStatusBarAppearance();
    void InvalidateStatusBars();
    void UpdateStatusBarIcons();
    bool StatusBarIconEnabled(const SystemTrayIcon& icon) const;
    void LayoutStatusBars();
    void LayoutStatusBar(StatusBar& bar, std::size_t iconCount);
    void LayoutStatusBarApplication(StatusBar& bar);
    void UpdateStatusBarApplication(const std::vector<AppWindow>& windows);
    void UpdateStatusBarWindowTitle();
    void OpenStatusBarPowerMenu(StatusBar& bar, POINT point);
    void MinimizeAllWindows(HWND owner);
    void RecoverTaskbarOverride();
    void SetTaskbarAutoHide(bool enabled);
    void RestoreTaskbarState() noexcept;
    bool UpdateTrayIcon(bool shellRestarted = false);
    static bool LaunchAtStartupEnabled();
    static bool SetLaunchAtStartup(bool enabled);
    bool EnsureTrayIcon();
    void RemoveTrayIcon() noexcept;
    void ConfigureWindow(HMONITOR monitor);
    void Render();
    void EnsureAnimation();
    void Animate();
    void MouseMove(float x, float y);
    void MouseLeave();
    void ContextMenu(POINT point, bool fromTray = false);
    void OpenSettings(int targetPage = -1);
    void OpenTaskManager();
    void SwitchSettingsPage(int page);
    void CreateSettingsControls(HWND window);
    void CreateSettingsPageControls(HWND window);
    void DestroySettingsPageControls();
    void UpdateSettingsFonts(HWND window);
    static LRESULT CALLBACK SettingsViewportProc(HWND viewport, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data);
    void LayoutSettings(HWND window, int previousScroll = -1);
    void ScrollSettings(HWND window, int position);
    bool TranslateSettingsMessage(MSG& message);
    void PaintSettingsBackground(glass::Canvas& canvas, HWND window, const Rect* clip = nullptr);
    void PaintSettingsControl(HWND window, const glass::ControlPaint& item);
    void UpdateSettingsLanguage();
    void UpdateSettingsPage();
    void UpdateSettingsControls();
    void UpdateTraySettings();
    void UpdatePinnedSettings(bool force = false);
    void UpdatePinnedSelection();
    void ManageSelectedPin(int direction);
    void PaintPinnedRow(HWND window, const DRAWITEMSTRUCT& item);
    void StartInstalledAppScan(const std::filesystem::path& directory = {});
    void CancelInstalledAppScan();
    void ChooseApplicationDirectory();
    void FinishInstalledAppScan();
    void UpdateInstalledApplications();
    void PinInstalledApplication();
    void CommitPanelSettings();
    void StartUpdateCheck();
    UpdateStatus CurrentUpdateStatus() const noexcept;
    void UpdateVersionControls();
    bool ApplyQuickSearch();
    void ApplyClipboard();
    bool ApplyHotkey(HotkeyTarget target);
    Hotkey& Shortcut(HotkeyTarget target);
    void RevealDock();
    std::filesystem::path DefaultClipboardDirectory() const;
    std::filesystem::path PickClipboardDirectory();
    bool CaptureHotkey(const MSG& message);
    void FinishHotkeyRecording(const wchar_t* feedback = nullptr);
    void UpdateShortcutSettings();
    void UpdateQuickSearchSettings();
    void ChooseQuickSearchDirectory();
    bool OpenSearchApplication(const LaunchEntry& entry, bool newInstance, DWORD& error);
    bool ChooseBackgroundColor(COLORREF& color);
    LRESULT HandleSettingsMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void SmokeTick();
    void FinishSmokeTest();
    void StartBounce(std::size_t index);
    void UpdateSelection();
    void UpdateAttentionTimer();
    void UpdateAttentionItems();
    bool ExpireAttention();
    bool HasAttention(const DockItem& item) const;
    void RefreshApplications();
    void OpenItem(std::size_t index, bool newInstance = false);
    void AddPinnedItems();
    void AddPaths(const std::vector<std::wstring>& paths);
    void ChangePin(const LaunchEntry& entry, bool pin);
    void UpdateSystemPins();
    void ChooseWindow(const DockItem& item);
    void ChooseWindowAt(std::vector<AppWindow> windows, HWND owner, POINT point);
    void ApplyAppearance();
    void BeginDrag(float x, float y);
    void UpdateDrag(float x, float y);
    void EndDrag(bool cancel);
    void RefreshRecycleBin();
    void WatchRecycleBin();
    void UpdateFullscreen();
    bool FullscreenOnMonitor(HMONITOR monitor) const;
    HMONITOR SelectedMonitor() const;
    bool ConfigureMonitorInput(bool enabled);
    bool DockOnlyEdge() const;
    static HWND BottomAutoHideTaskbar(const MONITORINFO& monitor);
    bool TaskbarExpanded() const;
    void UpdateHiddenTrigger();
    void ConfigureRemoteTriggers(HMONITOR current);
    void DestroyRemoteTriggers() noexcept;
    void UpdateTaskbarInteraction(HWND changedTaskbar = nullptr);
    void ClearMonitorEdge();
    void CheckMonitorEdge(bool dwellComplete = false);
    UINT_PTR testRawMouseCount_ = 0;

    Options options_;
    HWND window_ = nullptr;
    HWND settingsWindow_ = nullptr;
    std::unique_ptr<QuickSearch> quickSearch_;
    std::unique_ptr<TaskManager> taskManager_;
    bool taskManagerEnabled_ = true;
    Hotkey taskManagerShortcut_{MOD_CONTROL | MOD_ALT, 'T'};
    GlobalHotkey taskManagerHotkey_{0x5750};
    std::shared_ptr<std::atomic<UpdateStatus>> updateStatus_;
    bool quickSearchEnabled_ = false, clipboardEnabled_ = false, searchHorizontal_ = false;
    HotkeyTarget recordingHotkey_ = HotkeyTarget::None;
    SearchTheme searchTheme_ = SearchTheme::System;
    ClipboardPosition clipboardPosition_ = ClipboardPosition::BottomRight;
    int searchWidth_ = defaultSearchWidth;
    Hotkey searchShortcut_{MOD_CONTROL | MOD_ALT, VK_SPACE};
    Hotkey clipboardShortcut_{MOD_CONTROL | MOD_ALT, 'V'};
    Hotkey dockShortcut_{MOD_CONTROL | MOD_ALT, 'D'};
    GlobalHotkey dockHotkey_{0x5749};
    std::filesystem::path searchAppDirectory_, clipboardDirectory_;
    ClipboardRetention clipboardRetention_;
    HFONT settingsFont_ = nullptr;
    HFONT settingsTitleFont_ = nullptr;
    HBRUSH settingsBackground_ = nullptr;
    std::unique_ptr<glass::Session> settingsGlass_;
    std::vector<HWND> settingsPageControls_;
    std::vector<LaunchEntry> settingsPins_;
    std::vector<SystemTrayIcon> settingsTrayIcons_;
    std::unique_ptr<ListIconCache> settingsIcons_;
    struct InstalledAppScan {
        std::atomic_bool finished = false;
        std::vector<LaunchEntry> entries;
        bool failed = false, cancelled = false;
    };
    std::shared_ptr<InstalledAppScan> installedAppScan_;
    std::jthread installedAppScanThread_;
    std::vector<LaunchEntry> installedApps_;
    std::vector<std::wstring> installedAppSearchKeys_;
    std::filesystem::path installedAppScanDirectory_;
    bool showingInstalledApps_ = false, installedAppScanFailed_ = false;
    bool installedAppScanCancelled_ = false, installedAppScanCancelRequested_ = false;
    HANDLE animationClock_ = nullptr;
    Renderer renderer_;
    Metrics metrics_;
    Layout layout_;
    std::vector<IconSpec> icons_;
    std::vector<LaunchEntry> pins_;
    std::vector<DockItem> items_;
    struct AttentionWindow { HWND handle; DWORD processId; ULONGLONG expires; };
    std::vector<AttentionWindow> attentionWindows_;
    std::vector<std::size_t> attentionItems_;
    bool attentionTimerActive_ = false;
    WindowEvents windowEvents_;
    bool refreshPending_ = false;
    ULONG recycleRegistration_ = 0;
    bool recycleFull_ = false;
    bool avoidFullscreen_ = true, fullscreen_ = false;
    std::wstring monitorDevice_;
    HMONITOR followedMonitor_ = nullptr, edgeCandidate_ = nullptr;
    bool followMouseMonitor_ = true, monitorInputRegistered_ = false;
    bool monitorCheckPending_ = false, edgeReveal_ = false;
    HWND bottomTaskbar_ = nullptr;
    RECT taskbarMonitorBounds_{};
    struct RemoteTrigger { HMONITOR monitor; HWND window; HWND taskbar; };
    std::vector<RemoteTrigger> remoteTriggers_;
    bool configuring_ = false;
    bool initializing_ = true, closeRequested_ = false;
    bool shuttingDown_ = false;
    UINT taskbarCreated_ = 0;
    HWND shellTaskbar_ = nullptr;
    HICON trayIcon_ = nullptr;
    bool trayIconAdded_ = false, trayIconVersion4_ = false;
    std::vector<std::unique_ptr<StatusBar>> statusBars_;
    bool configuringStatusBars_ = false;
    bool changingStatusBar_ = false;
    std::optional<bool> pendingStatusBar_;
    SYSTEMTIME statusBarTime_{};
    std::unique_ptr<SystemTray> systemTray_;
    std::vector<SystemTrayIcon> statusBarIcons_;
    std::unique_ptr<ListIconCache> statusBarApplicationIcons_;
    class ApplicationMetadata;
    std::unique_ptr<ApplicationMetadata> applicationMetadata_;
    IconSpec statusBarNuvioIcon_{L"Nuvio"};
    DockItem statusBarApplication_;
    IconSpec statusBarApplicationIcon_;
    HWND statusBarActiveWindow_ = nullptr;
    std::wstring statusBarWindowTitle_;
    DockAppearance statusBarAppearance_{};
    bool showStatusBarTray_ = true;
    bool showStatusBarIcon_ = true;
    bool showStatusBarApplication_ = true;
    bool showStatusBarWindowTitle_ = false;
    std::vector<std::pair<std::wstring, std::wstring>> monitors_;
    std::optional<LaunchEntry> dragEntry_;
    std::vector<LaunchEntry> dragOriginalPins_;
    float dragStartX_ = 0, dragStartY_ = 0;
    bool dragging_ = false, dragRemove_ = false;
    bool dragSourcePinned_ = false;
    std::optional<std::size_t> dragPinDestination_;
    bool suppressClick_ = false;
    std::vector<Rect> transitionSlots_;
    Rect transitionShelf_{};
    float transition_ = 1;
    std::array<std::size_t, 2> separatorsBefore_{};
    std::filesystem::path configPath_;
    POINT origin_{};
    int pixelWidth_ = 0, pixelHeight_ = 0;
    float frameWidth_ = 0, frameHeight_ = 0, scale_ = 1;
    float requestedIconSize_ = 54;
    DockAppearance appearance_{};
    Language language_ = Language::English;
    int settingsPage_ = 0, settingsScroll_ = 0, settingsScrollLimit_ = 0, settingsWheel_ = 0;
    bool settingsDirty_ = false;
    bool autoHide_ = false, mouseActive_ = false, tracking_ = false, menuOpen_ = false;
    bool hideWindowsTaskbar_ = false;
    bool taskbarDockOnly_ = false;
    bool showTrayIcon_ = true;
    bool showSettings_ = true;
    bool showDesktop_ = false;
    bool showDockClock_ = false;
    bool showStatusBar_ = true;
    bool dockClockOnLeft_ = false;
    bool dockClockFullWeekday_ = false;
    std::optional<UINT> originalTaskbarState_;
    UINT appliedTaskbarState_ = 0;
    bool animationTimer_ = false;
    bool motionEnabled_ = true;
    float pointerX_ = 0, pointerY_ = 0, animatedPointerX_ = 0;
    float hover_ = 0, hoverTarget_ = 0, hidden_ = 0, hiddenTarget_ = 0;
    std::optional<std::size_t> hovered_, label_, bouncing_;
    Clock::time_point lastFrame_, bounceStart_, testStart_;
    std::uint64_t frameCount_ = 0;
    TimingStats timing_;
    std::vector<MemorySample> samples_;
    double nextSample_ = 0, idleCpuStart_ = 0, idleStart_ = 0, idleCpuPercent_ = 0;
    std::uint64_t idleFrameStart_ = 0;
    bool idleStarted_ = false, idleChecked_ = false, idlePassed_ = false;
    bool sawHidden_ = false, sawMagnification_ = false, testBounced_ = false;
    std::string failure_;
};

void ParseOptions(Options& options);
} // namespace dock
