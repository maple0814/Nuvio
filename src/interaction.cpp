#include "app.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dock {
namespace {
constexpr UINT_PTR monitorEdgeTimer = 7;
constexpr UINT_PTR monitorPositionTimer = 8;
constexpr UINT monitorEdgeDwell = 120;

bool ExpandedAtBottom(HWND bar, LONG bottom) {
    RECT bounds{};
    return bar && IsWindowVisible(bar) && GetWindowRect(bar, &bounds) &&
        bounds.top < bottom - std::max(3, MulDiv(3, static_cast<int>(GetDpiForWindow(bar)), 96));
}

bool AboveTaskbar(HWND window, HWND bar) {
    for (HWND above = GetWindow(bar, GW_HWNDPREV); above; above = GetWindow(above, GW_HWNDPREV)) {
        if (above == window) return true;
    }
    return false;
}

LRESULT CALLBACK RemoteTriggerProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (message == WM_MOUSEMOVE || message == WM_MOUSELEAVE) {
        if (message == WM_MOUSEMOVE) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            TrackMouseEvent(&tracking);
        }
        PostMessageW(GetWindow(window, GW_OWNER), dockEdgePointerMessage, 0, 0);
        return 0;
    }
    if (message == WM_NCHITTEST) {
        const HWND bar = reinterpret_cast<HWND>(GetWindowLongPtrW(window, GWLP_USERDATA));
        RECT bounds{};
        if (!GetWindowRect(window, &bounds) || ExpandedAtBottom(bar, bounds.bottom)) return HTTRANSPARENT;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
}

HMONITOR App::SelectedMonitor() const {
    MONITORINFO active{sizeof(MONITORINFO), {}, {}, 0};
    if (followMouseMonitor_ && followedMonitor_ && GetMonitorInfoW(followedMonitor_, &active)) return followedMonitor_;
    struct Selection { const std::wstring* device; HMONITOR monitor = nullptr; } selection{&monitorDevice_};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM parameter) -> BOOL {
        auto& value = *reinterpret_cast<Selection*>(parameter);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info) && *value.device == info.szDevice) { value.monitor = monitor; return FALSE; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&selection));
    return selection.monitor ? selection.monitor : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

bool App::FullscreenOnMonitor(HMONITOR target) const {
    if (options_.smokeTest || !window_) return false;
    const HWND foreground = GetForegroundWindow();
    DWORD process = 0;
    GetWindowThreadProcessId(foreground, &process);
    if (avoidFullscreen_ && foreground && process != GetCurrentProcessId() && IsWindowVisible(foreground) &&
        foreground != GetShellWindow() && MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST) == target) {
        wchar_t type[128]{};
        GetClassNameW(foreground, type, 128);
        const auto style = GetWindowLongPtrW(foreground, GWL_STYLE);
        if (wcscmp(type, L"Progman") && wcscmp(type, L"WorkerW") && wcscmp(type, L"Shell_TrayWnd") &&
            !(IsZoomed(foreground) && (style & WS_CAPTION))) {
            MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
            RECT bounds{};
            if (GetMonitorInfoW(target, &monitor) && GetWindowRect(foreground, &bounds)) {
                return bounds.left <= monitor.rcMonitor.left && bounds.top <= monitor.rcMonitor.top &&
                    bounds.right >= monitor.rcMonitor.right && bounds.bottom >= monitor.rcMonitor.bottom;
            }
        }
    }
    return false;
}

void App::UpdateFullscreen() {
    if (options_.smokeTest || !window_) return;
    UpdateTaskbarInteraction();
    for (auto& bar : statusBars_) {
        const bool hidden = FullscreenOnMonitor(bar->monitor);
        if (bar->fullscreen != hidden) {
            bar->fullscreen = hidden;
            ShowWindow(bar->window, hidden ? SW_HIDE : SW_SHOWNOACTIVATE);
        }
    }
    const bool fullscreen = FullscreenOnMonitor(SelectedMonitor());
    if (fullscreen_ == fullscreen) return;
    fullscreen_ = fullscreen;
    ShowWindow(window_, fullscreen ? SW_HIDE : SW_SHOWNOACTIVATE);
    if (fullscreen) {
        UpdateAttentionTimer();
        EndDrag(true);
        MouseLeave();
        SetPropW(window_, L"WinDock.FullscreenHidden", reinterpret_cast<HANDLE>(1));
    } else {
        RemovePropW(window_, L"WinDock.FullscreenHidden");
        Render();
    }
}

bool App::ConfigureMonitorInput(bool enabled) {
    enabled = enabled && !options_.smokeTest;
    if (enabled == monitorInputRegistered_) return true;
    const RAWINPUTDEVICE mouse{0x01, 0x02, static_cast<DWORD>(enabled ? RIDEV_INPUTSINK : RIDEV_REMOVE),
        enabled ? window_ : nullptr};
    if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse))) return false;
    monitorInputRegistered_ = enabled;
    if (!enabled) { ClearMonitorEdge(); KillTimer(window_, monitorPositionTimer); monitorCheckPending_ = false; }
    return true;
}

void App::ClearMonitorEdge() {
    if (window_) KillTimer(window_, monitorEdgeTimer);
    edgeCandidate_ = nullptr;
    edgeReveal_ = false;
}

HWND App::BottomAutoHideTaskbar(const MONITORINFO& monitor) {
    APPBARDATA query{};
    query.cbSize = sizeof(query);
    query.uEdge = ABE_BOTTOM;
    query.rc = monitor.rcMonitor;
    const HWND bar = reinterpret_cast<HWND>(SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &query));
    wchar_t className[64]{};
    if (!bar || !GetClassNameW(bar, className, 64)) return nullptr;
    if (wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0) return bar;
    return nullptr;
}

bool App::TaskbarExpanded() const {
    return ExpandedAtBottom(bottomTaskbar_, taskbarMonitorBounds_.bottom);
}

bool App::DockOnlyEdge() const {
    return hideWindowsTaskbar_ && taskbarDockOnly_;
}

void App::ConfigureRemoteTriggers(HMONITOR current) {
    const bool dockOnly = DockOnlyEdge();
    std::vector<HMONITOR> candidates;
    if (!options_.smokeTest && (dockOnly || (autoHide_ && followMouseMonitor_))) {
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
            reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(monitor);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&candidates));
    }
    std::vector<RemoteTrigger> next;
    next.reserve(candidates.size());
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Nuvio.DockEdgeTrigger";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_3DSHADOW);
    wc.lpfnWndProc = RemoteTriggerProc;
    const bool registered = candidates.empty() || RegisterClassW(&wc) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    if (!registered) OutputDebugStringW(L"Nuvio could not register its Dock edge trigger.\n");
    for (const auto monitor : candidates) {
        MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
        if (!GetMonitorInfoW(monitor, &info)) continue;
        const HWND bar = monitor == current ? bottomTaskbar_ : BottomAutoHideTaskbar(info);
        if (!bar) continue;
        const auto existing = std::find_if(remoteTriggers_.begin(), remoteTriggers_.end(), [monitor](const auto& trigger) {
            return trigger.monitor == monitor;
        });
        HWND strip = nullptr;
        if (existing != remoteTriggers_.end() && IsWindow(existing->window)) {
            strip = existing->window;
            existing->window = nullptr;
        } else if (registered) {
            strip = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TOPMOST,
                wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, window_, nullptr, wc.hInstance, nullptr);
        }
        if (!strip) continue;
        // Keep the same hit surface through a monitor handoff. Replacing it while
        // the cursor is stationary at the bottom can briefly expose Explorer.
        if (!SetLayeredWindowAttributes(strip, 0, monitor == current || dockOnly ? 1 : 130, LWA_ALPHA)) {
            DestroyWindow(strip);
            continue;
        }
        SetWindowLongPtrW(strip, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(bar));
        const int dpi = static_cast<int>(GetDpiForWindow(bar));
        int width = info.rcMonitor.right - info.rcMonitor.left;
        int x = info.rcMonitor.left;
        if (!dockOnly) {
            const float shelfWidth = BaseWidth(icons_.size(), metrics_);
            const float triggerWidth = shelfWidth - 2 * std::min(20.0f, shelfWidth * 0.25f);
            width = std::max(1, std::min(width / 2, static_cast<int>(std::ceil(triggerWidth * dpi / 96.0f))));
            x = (info.rcWork.left + info.rcWork.right - width) / 2;
        }
        const int height = std::max(2, MulDiv(2, dpi, 96));
        const UINT visibility = FullscreenOnMonitor(monitor) || ExpandedAtBottom(bar, info.rcMonitor.bottom)
            ? SWP_HIDEWINDOW : SWP_SHOWWINDOW;
        if (!SetWindowPos(strip, HWND_TOPMOST, x, info.rcMonitor.bottom - height, width, height,
            SWP_NOACTIVATE | SWP_NOOWNERZORDER | visibility)) {
            DestroyWindow(strip);
            continue;
        }
        next.push_back({monitor, strip, bar});
    }
    DestroyRemoteTriggers();
    remoteTriggers_ = std::move(next);
}

void App::DestroyRemoteTriggers() noexcept {
    for (const auto& trigger : remoteTriggers_) {
        if (IsWindow(trigger.window)) DestroyWindow(trigger.window);
    }
    remoteTriggers_.clear();
}

void App::UpdateTaskbarInteraction(HWND changedTaskbar) {
    if (shuttingDown_ || configuring_ || options_.smokeTest || !window_) return;
    for (const auto& trigger : remoteTriggers_) {
        RECT bounds{};
        if (!GetWindowRect(trigger.window, &bounds)) continue;
        const bool visible = !FullscreenOnMonitor(trigger.monitor) && !ExpandedAtBottom(trigger.taskbar, bounds.bottom);
        if (visible != (IsWindowVisible(trigger.window) != FALSE) ||
            (visible && (trigger.taskbar == changedTaskbar || !AboveTaskbar(trigger.window, trigger.taskbar)))) {
            SetWindowPos(trigger.window, HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        }
    }
    if (TaskbarExpanded()) {
        if (autoHide_ && !menuOpen_ && !dragEntry_ && (hidden_ < 0.999f || edgeReveal_ || mouseActive_)) {
            ClearMonitorEdge();
            MouseLeave();
        }
    } else {
        UpdateHiddenTrigger();
    }
}

void App::UpdateHiddenTrigger() {
    if (!bottomTaskbar_ || !autoHide_ || hidden_ < 0.999f || fullscreen_ || TaskbarExpanded()) {
        return;
    }
    if (AboveTaskbar(window_, bottomTaskbar_)) return;
    // Keep only the visible two-DIP line above the collapsed taskbar. Alpha-zero
    // pixels of our layered window already pass pointer input through to Explorer.
    SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

void App::CheckMonitorEdge(bool dwellComplete) {
    if ((!followMouseMonitor_ && !DockOnlyEdge()) || options_.smokeTest) return;
    POINT point{};
    MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
    const bool pointerAvailable = GetCursorPos(&point) != FALSE;
    const HMONITOR target = pointerAvailable ? MonitorFromPoint(point, MONITOR_DEFAULTTONULL) : nullptr;
    const auto rectangle = [](RECT value) { return Rect{static_cast<float>(value.left), static_cast<float>(value.top),
        static_cast<float>(value.right), static_cast<float>(value.bottom)}; };
    const bool blocked = menuOpen_ || dragEntry_ || GetCapture() ||
        (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    bool atEdge = !blocked && target && GetMonitorInfoW(target, &info) &&
        AtMonitorBottomEdge(rectangle(info.rcMonitor), rectangle(info.rcWork),
            static_cast<float>(point.x), static_cast<float>(point.y));
    // A fixed Dock can be summoned from another display, but still yields to
    // the taskbar and fullscreen apps on its own display.
    if (!followMouseMonitor_ && (fullscreen_ || TaskbarExpanded())) atEdge = false;
    if (atEdge && (autoHide_ || DockOnlyEdge())) {
        const auto trigger = std::find_if(remoteTriggers_.begin(), remoteTriggers_.end(), [target](const auto& value) {
            return value.monitor == target;
        });
        if (trigger != remoteTriggers_.end()) {
            const HWND hit = WindowFromPoint(point);
            RECT bounds{};
            atEdge = GetWindowRect(trigger->window, &bounds) && point.x >= bounds.left && point.x < bounds.right &&
                (hit == trigger->window || hit == window_) && !ExpandedAtBottom(trigger->taskbar, info.rcMonitor.bottom);
        } else if (BottomAutoHideTaskbar(info)) {
            // A missing trigger must not fall back to the full edge shared with Explorer.
            atEdge = false;
        }
    }
    const bool fullscreen = atEdge && FullscreenOnMonitor(target);
    if (!options_.profileDirectory.empty()) {
        const UINT_PTR state = blocked ? 1 : !atEdge ? 2 : fullscreen ? 3 : dwellComplete ? 5 : 4;
        SetPropW(window_, L"WinDock.TestMonitorEdge", reinterpret_cast<HANDLE>(state));
    }
    if (!atEdge || fullscreen) {
        const bool held = edgeReveal_;
        ClearMonitorEdge();
        if (held && !mouseActive_ && !menuOpen_ && !dragEntry_) MouseLeave();
        return;
    }
    if (edgeCandidate_ != target) {
        ClearMonitorEdge();
        edgeCandidate_ = target;
        if (!SetTimer(window_, monitorEdgeTimer, monitorEdgeDwell, nullptr)) {
            edgeCandidate_ = nullptr;
            throw std::runtime_error("Monitor edge timer failed");
        }
        return;
    }
    if (edgeReveal_) { KillTimer(window_, 2); return; }
    if (!dwellComplete) return;
    KillTimer(window_, monitorEdgeTimer);
    edgeReveal_ = true;
    if (followMouseMonitor_) followedMonitor_ = target;
    const bool moving = followMouseMonitor_ && MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST) != target;
    if (moving) {
        KillTimer(window_, 3);
        tracking_ = mouseActive_ = false;
        hover_ = hoverTarget_ = 0;
        hovered_.reset(); label_.reset(); renderer_.ReleaseText();
        transition_ = 1;
        hidden_ = 1;
        ConfigureWindow(target);
        pointerX_ = animatedPointerX_ = std::clamp(static_cast<float>(point.x - origin_.x) / scale_, 0.0f, frameWidth_);
        pointerY_ = static_cast<float>(point.y - origin_.y) / scale_;
    }
    KillTimer(window_, 2);
    hiddenTarget_ = 0;
    UpdateFullscreen();
    Render();
    EnsureAnimation();
}

void App::RefreshRecycleBin() {
    SHQUERYRBINFO info{sizeof(SHQUERYRBINFO), 0, 0};
    if (SUCCEEDED(SHQueryRecycleBinW(nullptr, &info))) recycleFull_ = info.i64NumItems > 0;
}

void App::WatchRecycleBin() {
    if (recycleRegistration_) SHChangeNotifyDeregister(recycleRegistration_);
    PIDLIST_ABSOLUTE bin = nullptr;
    if (FAILED(SHGetKnownFolderIDList(FOLDERID_RecycleBinFolder, 0, nullptr, &bin))) return;
    const SHChangeNotifyEntry entry{bin, TRUE};
    recycleRegistration_ = SHChangeNotifyRegister(window_, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
        SHCNE_ALLEVENTS, WM_APP + 5, 1, &entry);
    CoTaskMemFree(bin);
}

void App::BeginDrag(float x, float y) {
    suppressClick_ = false;
    const auto hit = HitTest(layout_, x, y);
    if (!hit || *hit >= items_.size() || IsProtectedPin(items_[*hit].entry) ||
        (!items_[*hit].pinned && items_[*hit].windows.empty())) return;
    dragEntry_ = items_[*hit].entry;
    dragSourcePinned_ = items_[*hit].pinned;
    dragPinDestination_.reset();
    dragOriginalPins_ = pins_;
    dragStartX_ = x; dragStartY_ = y;
    dragging_ = dragRemove_ = false;
    SetCapture(window_);
}

void App::UpdateDrag(float x, float y) {
    if (!dragEntry_) return;
    if (!dragging_) {
        if (std::abs(x - dragStartX_) * scale_ < static_cast<float>(GetSystemMetrics(SM_CXDRAG)) &&
            std::abs(y - dragStartY_) * scale_ < static_cast<float>(GetSystemMetrics(SM_CYDRAG))) return;
        dragging_ = true;
        label_.reset();
        KillTimer(window_, 3);
    }
    const auto rest = ComputeLayout(icons_.size(), metrics_, frameWidth_, frameHeight_, animatedPointerX_, hover_, 0);
    dragRemove_ = y < rest.shelf.top - metrics_.iconSize * 0.75f ||
        y > rest.shelf.bottom + metrics_.iconSize * 0.75f ||
        x < rest.shelf.left - metrics_.iconSize || x > rest.shelf.right + metrics_.iconSize;
    if (!dragSourcePinned_) {
        dragPinDestination_.reset();
        const auto running = std::find_if(items_.begin(), items_.end(), [](const DockItem& item) { return !item.pinned; });
        const auto runningIndex = static_cast<std::size_t>(running - items_.begin());
        if (!dragRemove_ && runningIndex < rest.slots.size() && pins_.size() < maximumPinnedItems) {
            const float boundary = runningIndex == 0 ? rest.slots[0].bounds.left + metrics_.iconSize * 0.5f :
                rest.separatorX[0] >= 0 ? rest.separatorX[0] : rest.slots[runningIndex].bounds.left;
            if (x <= boundary) {
                auto destination = std::find_if(pins_.begin(), pins_.end(), IsRecycleBin);
                for (auto pin = pins_.begin(); pin != pins_.end(); ++pin) {
                    if (IsProtectedPin(*pin)) continue;
                    const auto item = std::find_if(items_.begin(), items_.end(), [&](const DockItem& candidate) {
                        return SameLaunch(candidate.entry, *pin);
                    });
                    const auto index = static_cast<std::size_t>(item - items_.begin());
                    if (index < rest.slots.size() && x < (rest.slots[index].bounds.left + rest.slots[index].bounds.right) * 0.5f) {
                        destination = pin;
                        break;
                    }
                }
                dragPinDestination_ = static_cast<std::size_t>(destination - pins_.begin());
            }
        }
        SetCursor(LoadCursorW(nullptr, dragPinDestination_ ? IDC_CROSS : IDC_NO));
        return;
    }
    SetCursor(LoadCursorW(nullptr, dragRemove_ ? IDC_NO : IDC_SIZEALL));
    if (dragRemove_) return;
    float distance = metrics_.iconSize * 0.7f;
    std::optional<std::size_t> target;
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (!items_[i].pinned || IsProtectedPin(items_[i].entry)) continue;
        const float delta = std::abs((rest.slots[i].bounds.left + rest.slots[i].bounds.right) * 0.5f - x);
        if (delta < distance) { distance = delta; target = i; }
    }
    if (!target) return;
    const auto found = std::find_if(pins_.begin(), pins_.end(), [&](const LaunchEntry& entry) {
        return SameLaunch(entry, items_[*target].entry);
    });
    if (found != pins_.end() && MoveUserPin(pins_, *dragEntry_, static_cast<std::size_t>(found - pins_.begin()))) RefreshApplications();
}

void App::EndDrag(bool cancel) {
    if (!dragEntry_) return;
    suppressClick_ = cancel && dragging_;
    const auto entry = *dragEntry_;
    const bool remove = dragSourcePinned_ && dragging_ && dragRemove_ && !cancel;
    const auto insert = !dragSourcePinned_ && dragging_ && !cancel ? dragPinDestination_ : std::nullopt;
    dragEntry_.reset();
    dragging_ = dragRemove_ = false;
    dragPinDestination_.reset();
    if (GetCapture() == window_) ReleaseCapture();
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (cancel) pins_ = dragOriginalPins_;
    else if (insert) {
        InsertUserPin(pins_, entry, *insert);
    } else if (remove) {
        std::erase_if(pins_, [&](const LaunchEntry& pin) { return SameLaunch(pin, entry); });
    }
    try {
        if (!cancel && pins_ != dragOriginalPins_) SavePins(configPath_.parent_path() / L"pins.ini", pins_);
    } catch (const std::exception& error) {
        pins_ = dragOriginalPins_;
        const std::string text = error.what();
        const std::wstring wide(text.begin(), text.end());
        MessageBoxW(window_, wide.c_str(), Texts(language_).savePinsErrorTitle, MB_OK | MB_ICONWARNING);
    }
    dragOriginalPins_.clear();
    UpdatePinnedSettings();
    RefreshApplications();
    MouseLeave();
}
} // namespace dock
