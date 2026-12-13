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

void App::CheckMonitorEdge(bool dwellComplete) {
    if (!followMouseMonitor_ || !monitorInputRegistered_ || options_.smokeTest) return;
    POINT point{};
    MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
    const bool pointerAvailable = GetCursorPos(&point) != FALSE;
    const HMONITOR target = pointerAvailable ? MonitorFromPoint(point, MONITOR_DEFAULTTONULL) : nullptr;
    const auto rectangle = [](RECT value) { return Rect{static_cast<float>(value.left), static_cast<float>(value.top),
        static_cast<float>(value.right), static_cast<float>(value.bottom)}; };
    const bool blocked = menuOpen_ || dragEntry_ || GetCapture() ||
        (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
    const bool atEdge = !blocked && target && GetMonitorInfoW(target, &info) &&
        AtMonitorBottomEdge(rectangle(info.rcMonitor), rectangle(info.rcWork),
            static_cast<float>(point.x), static_cast<float>(point.y));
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
    followedMonitor_ = target;
    const bool moving = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST) != target;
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
