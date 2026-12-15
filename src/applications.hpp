#pragma once

#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

namespace dock {
inline constexpr UINT applicationAttentionMessage = WM_APP + 7;
inline constexpr UINT taskbarPositionChangedMessage = WM_APP + 60;

enum class SystemAction {
    None,
    ShowDesktop
};

struct LaunchEntry {
    std::wstring label, target, arguments, workingDirectory;
    std::wstring executable, iconPath, appId;
    bool destination = false;
    int iconIndex = 0;
    bool shellLaunch = false;
    int showCommand = SW_SHOWNORMAL;
    SystemAction systemAction = SystemAction::None;
    bool operator==(const LaunchEntry&) const = default;
};

struct AppWindow {
    HWND handle = nullptr;
    DWORD processId = 0;
    std::wstring title, executable, appId;
    bool packaged = false;
};

struct DockItem {
    LaunchEntry entry;
    bool pinned = false;
    std::vector<AppWindow> windows;
};

std::wstring PathKey(const std::wstring& path);
LaunchEntry ResolveEntry(const std::wstring& path);
std::vector<LaunchEntry> DefaultPins();
bool IsRecycleBin(const LaunchEntry& entry);
bool IsSettingsEntry(const LaunchEntry& entry);
bool IsTerminalEntry(const LaunchEntry& entry);
bool IsShowDesktopEntry(const LaunchEntry& entry);
bool IsProtectedPin(const LaunchEntry& entry);
inline constexpr std::size_t maximumPinnedItems = 34;
bool InsertUserPin(std::vector<LaunchEntry>& pins, const LaunchEntry& entry, std::size_t destination);
bool MoveUserPin(std::vector<LaunchEntry>& pins, const LaunchEntry& entry, std::size_t destination);
bool EnsureSystemPins(std::vector<LaunchEntry>& pins, bool addSettings, bool addShowDesktop);
std::vector<LaunchEntry> LoadPins(const std::filesystem::path& path);
void SavePins(const std::filesystem::path& path, const std::vector<LaunchEntry>& pins);
bool SameLaunch(const LaunchEntry& a, const LaunchEntry& b);
std::vector<AppWindow> EnumerateAppWindows();
std::vector<DockItem> MergeApplications(const std::vector<LaunchEntry>& pins,
    const std::vector<AppWindow>& windows, std::size_t limit = 48);
bool ActivateAppWindow(const AppWindow& window);
bool RequestCloseAppWindows(const DockItem& item);
bool LaunchApplication(HWND owner, const LaunchEntry& entry, DWORD& error);
bool ShowDesktop(DWORD& error);

// Out-of-context hooks post only one pending notification, with no injected DLL.
class WindowEvents {
public:
    WindowEvents() = default;
    ~WindowEvents();
    WindowEvents(const WindowEvents&) = delete;
    WindowEvents& operator=(const WindowEvents&) = delete;
    void Start(HWND receiver, UINT message, UINT attentionMessage = applicationAttentionMessage);
    void Stop();
    static bool DispatchShell(UINT message, WPARAM event, LPARAM window);
    bool Acknowledge();
private:
    static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    std::vector<HWINEVENTHOOK> hooks_;
    static thread_local HWND receiver_;
    static thread_local UINT message_, attentionMessage_, shellMessage_;
    static thread_local bool posted_;
    static thread_local bool refreshNeeded_;
};
} // namespace dock
