#pragma once

#include "renderer.hpp"
#include <shellapi.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace dock {
inline constexpr UINT systemTrayChangedMessage = WM_APP + 58;

struct SystemTrayIcon {
    std::wstring key, name, tooltip, executablePath;
    std::wstring initialName;
    FILETIME registryWriteTime{};
    bool active = false;
    bool visibleInTaskbar = false;
    bool toolbar = false;
    NOTIFYICONIDENTIFIER identifier{sizeof(NOTIFYICONIDENTIFIER)};
    std::shared_ptr<const IconImage> image;
};

// Explorer owns the notification area and handles activation through UI Automation.
class SystemTray {
public:
    explicit SystemTray(HWND receiver);
    ~SystemTray();
    std::vector<SystemTrayIcon> Icons();
    void Refresh();
    void Activate(const SystemTrayIcon& icon, bool contextMenu, RECT sourceBounds = {});
private:
    void Run(std::stop_token stop);
    struct Action { SystemTrayIcon icon; bool contextMenu; RECT sourceBounds; };
    HWND receiver_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::vector<SystemTrayIcon> icons_;
    std::deque<Action> actions_;
    bool refresh_ = true;
    std::jthread worker_;
};
} // namespace dock
