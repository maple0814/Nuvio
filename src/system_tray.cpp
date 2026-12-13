#include "system_tray.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <UIAutomation.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <latch>
#include <map>

namespace dock {
namespace {
using Microsoft::WRL::ComPtr;
struct RegistryKey {
    HKEY value = nullptr;
    ~RegistryKey() { if (value) RegCloseKey(value); }
};
struct ProcessWindow { HWND window; DWORD process; };

BOOL CALLBACK CollectWindow(HWND window, LPARAM parameter) {
    auto& windows = *reinterpret_cast<std::vector<ProcessWindow>*>(parameter);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process && process != GetCurrentProcessId()) windows.push_back({window, process});
    return TRUE;
}

std::wstring ProcessPath(DWORD id) {
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (process && QueryFullProcessImageNameW(process, 0, path.data(), &length)) path.resize(length);
    else path.clear();
    if (process) CloseHandle(process);
    return path;
}

bool IsPopupMenuWindow(HWND window) {
    wchar_t name[128]{};
    GetClassNameW(window, name, static_cast<int>(std::size(name)));
    if (wcscmp(name, L"#32768") == 0) return true;
    const auto style = GetWindowLongPtrW(window, GWL_STYLE);
    return (style & WS_POPUP) && (style & WS_CAPTION) != WS_CAPTION &&
        wcscmp(name, L"tooltips_class32") != 0 && wcscmp(name, L"SysShadow") != 0;
}

// Some tray applications use Shell_NotifyIconGetRect rather than the pointer
// position to place their menus. Watch only the invoked application's new
// popups, and move its root menu below the icon on the originating display.
class TrayMenuAnchor {
public:
    TrayMenuAnchor(const std::wstring& path, RECT sourceBounds)
        : sourceBounds_(sourceBounds), path_(path),
        worker_([this](std::stop_token stop) { Run(stop); }) {
        ready_.wait();
    }
    bool NeedsRetry(std::stop_token stop) const {
        if (hidden_.empty()) return false;
        // A few custom menus toggle a cached hidden window off on the next
        // invocation, sometimes briefly showing it first. Retry once only if
        // that old window was destroyed and no popup remains after settling.
        for (int attempt = 0; attempt < 10 && !stop.stop_requested(); ++attempt) {
            Sleep(20);
        }
        return !stop.stop_requested() && previousDestroyed_.load() && !popupShown_.load();
    }
private:
    static void CALLBACK Event(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD) {
        if (active_) active_->Position(event, window, object, child);
    }
    bool MatchesApplication(HWND window) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        auto found = processes_.find(process);
        if (found == processes_.end()) found = processes_.emplace(process, ProcessPath(process)).first;
        // GUID icons can belong to another instance of the same executable.
        return _wcsicmp(found->second.c_str(), path_.c_str()) == 0;
    }
    void Position(DWORD event, HWND window, LONG object, LONG child) {
        const bool destroyed = object == OBJID_WINDOW && child == CHILDID_SELF && event == EVENT_OBJECT_DESTROY;
        const bool previous = destroyed && std::find(hidden_.begin(), hidden_.end(), window) != hidden_.end();
        if (previous) previousDestroyed_ = true;
        if (menu_ && window == menu_ && destroyed) {
            if (!previous) {
                active_ = nullptr;
                PostQuitMessage(0);
                return;
            }
            menu_ = nullptr;
            popupShown_ = false;
            SetTimer(nullptr, timer_, 3000, nullptr);
        }
        if (!window || (event != EVENT_SYSTEM_MENUPOPUPSTART &&
            (object != OBJID_WINDOW || child != CHILDID_SELF ||
                (event != EVENT_OBJECT_SHOW && event != EVENT_OBJECT_LOCATIONCHANGE)))) return;
        if (menu_ && window != menu_) return; // Submenus keep their parent's placement.
        if (!IsWindowVisible(window) || GetAncestor(window, GA_ROOT) != window) return;
        if (!menu_) {
            if (std::find(existing_.begin(), existing_.end(), window) != existing_.end() ||
                !IsPopupMenuWindow(window) || !MatchesApplication(window)) return;
        }
        RECT bounds{};
        MONITORINFO monitor{sizeof(monitor)};
        if (!GetWindowRect(window, &bounds) || IsRectEmpty(&bounds) ||
            !GetMonitorInfoW(MonitorFromRect(&sourceBounds_, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        if (!menu_) {
            menu_ = window;
            popupShown_ = true;
            // Allow a cross-DPI popup to settle, then release the hooks even
            // while the menu stays open. Subsequent commands own their windows.
            SetTimer(nullptr, timer_, 500, nullptr);
        }
        const LONG width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
        const LONG x = std::clamp(sourceBounds_.right - width, monitor.rcWork.left,
            std::max(monitor.rcWork.left, monitor.rcWork.right - width));
        const LONG y = std::clamp(sourceBounds_.bottom, monitor.rcWork.top,
            std::max(monitor.rcWork.top, monitor.rcWork.bottom - height));
        // Cross-process DPI virtualization can round the requested origin by a
        // physical pixel. Avoid repeatedly moving an already aligned popup.
        if (std::abs(bounds.left - x) > 1 || std::abs(bounds.top - y) > 1) {
            SetWindowPos(window, nullptr, x, y, 0, 0,
                SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
        }
    }
    void Run(std::stop_token stop) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        MSG message{};
        PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
        const DWORD thread = GetCurrentThreadId();
        std::stop_callback cancel(stop, [thread] { PostThreadMessageW(thread, WM_QUIT, 0, 0); });
        EnumWindows([](HWND window, LPARAM parameter) -> BOOL {
            auto& anchor = *reinterpret_cast<TrayMenuAnchor*>(parameter);
            if (IsWindowVisible(window)) anchor.existing_.push_back(window);
            else if (GetAncestor(window, GA_ROOT) == window && IsPopupMenuWindow(window) && anchor.MatchesApplication(window)) {
                anchor.hidden_.push_back(window);
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(this));
        active_ = this;
        const auto menu = SetWinEventHook(EVENT_SYSTEM_MENUPOPUPSTART, EVENT_SYSTEM_MENUPOPUPSTART,
            nullptr, Event, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        const auto popup = SetWinEventHook(EVENT_OBJECT_DESTROY, EVENT_OBJECT_LOCATIONCHANGE,
            nullptr, Event, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        timer_ = SetTimer(nullptr, 0, 3000, nullptr);
        ready_.count_down();
        if (!path_.empty() && timer_ && menu && popup) {
            while (!stop.stop_requested() && GetMessageW(&message, nullptr, 0, 0) > 0) {
                if (message.message == WM_TIMER && message.wParam == timer_) break;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        if (timer_) KillTimer(nullptr, timer_);
        if (popup) UnhookWinEvent(popup);
        if (menu) UnhookWinEvent(menu);
        active_ = nullptr;
    }
    inline static thread_local TrayMenuAnchor* active_ = nullptr;
    RECT sourceBounds_{};
    std::wstring path_;
    std::atomic_bool popupShown_ = false;
    std::atomic_bool previousDestroyed_ = false;
    std::vector<HWND> existing_, hidden_;
    std::map<DWORD, std::wstring> processes_;
    HWND menu_ = nullptr;
    UINT_PTR timer_ = 0;
    std::latch ready_{1};
    std::jthread worker_;
};

std::wstring RegistryString(HKEY key, const wchar_t* name) {
    DWORD bytes = 0;
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS || bytes > 65536) return {};
    std::wstring result(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(key, nullptr, name, RRF_RT_REG_SZ, nullptr, result.data(), &bytes) != ERROR_SUCCESS) return {};
    result.resize(wcsnlen_s(result.data(), result.size()));
    return result;
}

std::wstring ExecutablePath(std::wstring path) {
    // Explorer stores known-folder GUIDs in place of absolute path prefixes.
    if (!path.empty() && path.front() == L'{') {
        const auto end = path.find(L'}');
        GUID folder{};
        if (end != std::wstring::npos && SUCCEEDED(CLSIDFromString(path.substr(0, end + 1).c_str(), &folder))) {
            PWSTR expanded = nullptr;
            if (SUCCEEDED(SHGetKnownFolderPath(folder, KF_FLAG_DONT_VERIFY, nullptr, &expanded))) {
                path = std::wstring(expanded) + path.substr(end + 1);
                CoTaskMemFree(expanded);
            }
        }
    }
    return path;
}

std::shared_ptr<const IconImage> ReadImage(HKEY key, IWICImagingFactory* factory) {
    DWORD bytes = 0;
    if (RegGetValueW(key, nullptr, L"IconSnapshot", RRF_RT_REG_BINARY, nullptr, nullptr, &bytes) != ERROR_SUCCESS ||
        bytes == 0 || bytes > 1024 * 1024) return {};
    std::vector<BYTE> data(bytes);
    if (RegGetValueW(key, nullptr, L"IconSnapshot", RRF_RT_REG_BINARY, nullptr, data.data(), &bytes) != ERROR_SUCCESS) return {};
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(data.data(), bytes)) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return {};
    auto image = std::make_shared<IconImage>();
    if (FAILED(converter->GetSize(&image->width, &image->height)) || image->width == 0 || image->height == 0 ||
        image->width > 512 || image->height > 512) return {};
    image->pixels.resize(static_cast<std::size_t>(image->width) * image->height * 4);
    if (FAILED(converter->CopyPixels(nullptr, image->width * 4, static_cast<UINT>(image->pixels.size()), image->pixels.data()))) return {};
    return image;
}

struct TrayButton {
    ComPtr<IUIAutomationElement> element;
    RECT bounds{};
    std::wstring name, key;
};

HWND LegacyToolbar(HWND taskbar) {
    const HWND area = FindWindowExW(taskbar, nullptr, L"TrayNotifyWnd", nullptr);
    if (!area) return nullptr;
    const HWND pager = FindWindowExW(area, nullptr, L"SysPager", nullptr);
    const HWND toolbar = pager ? FindWindowExW(pager, nullptr, L"ToolbarWindow32", nullptr) : nullptr;
    return toolbar ? toolbar : FindWindowExW(area, nullptr, L"ToolbarWindow32", nullptr);
}

std::vector<TrayButton> TrayButtons(IUIAutomation* automation, HWND taskbar, HWND toolbar) {
    if (!automation || !taskbar || !IsWindowVisible(taskbar)) return {};
    ComPtr<IUIAutomationCondition> condition;
    VARIANT value{};
    if (toolbar) {
        value.vt = VT_I4;
        value.lVal = UIA_ButtonControlTypeId;
    } else {
        value.vt = VT_BSTR;
        value.bstrVal = SysAllocString(L"NotifyItemIcon");
    }
    const HRESULT created = automation->CreatePropertyCondition(toolbar ? UIA_ControlTypePropertyId : UIA_AutomationIdPropertyId,
        value, &condition);
    VariantClear(&value);
    if (FAILED(created)) return {};
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationElementArray> elements;
    ComPtr<IUIAutomationCacheRequest> cache;
    if (FAILED(automation->ElementFromHandle(toolbar ? toolbar : taskbar, &root)) ||
        FAILED(automation->CreateCacheRequest(&cache)) || FAILED(cache->AddProperty(UIA_BoundingRectanglePropertyId)) ||
        FAILED(cache->AddProperty(UIA_NamePropertyId)) || FAILED(cache->AddProperty(UIA_AutomationIdPropertyId)) ||
        FAILED(cache->AddProperty(UIA_IsOffscreenPropertyId)) ||
        FAILED(root->FindAllBuildCache(TreeScope_Descendants, condition.Get(), cache.Get(), &elements))) return {};
    int count = 0;
    elements->get_Length(&count);
    std::vector<TrayButton> result;
    for (int index = 0; index < count; ++index) {
        TrayButton button;
        BOOL hidden = FALSE;
        if (FAILED(elements->GetElement(index, &button.element)) ||
            FAILED(button.element->get_CachedBoundingRectangle(&button.bounds)) || IsRectEmpty(&button.bounds) ||
            (SUCCEEDED(button.element->get_CachedIsOffscreen(&hidden)) && hidden)) continue;
        BSTR name = nullptr;
        if (SUCCEEDED(button.element->get_CachedName(&name)) && name) button.name.assign(name, SysStringLen(name));
        SysFreeString(name);
        if (toolbar) {
            if (button.name.empty() || button.name == L"Nuvio") continue;
            BSTR id = nullptr;
            if (SUCCEEDED(button.element->get_CachedAutomationId(&id)) && id) button.key = id;
            SysFreeString(id);
            if (button.key.empty()) button.key = button.name.substr(0, button.name.find_first_of(L"\r\n"));
            std::uint64_t hash = 14695981039346656037ULL;
            for (const auto c : button.key) hash = (hash ^ c) * 1099511628211ULL;
            button.key = L"toolbar-" + std::to_wstring(hash);
        }
        result.push_back(std::move(button));
    }
    return result;
}

const TrayButton* FindButton(const std::vector<TrayButton>& buttons, const SystemTrayIcon& icon) {
    RECT rect{};
    auto id = icon.identifier;
    if (!icon.toolbar && FAILED(Shell_NotifyIconGetRect(&id, &rect))) return nullptr;
    const POINT center{(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
    for (const auto& button : buttons) {
        if (icon.toolbar ? button.key == icon.key : PtInRect(&button.bounds, center) != FALSE) return &button;
    }
    return nullptr;
}

// UI Automation supplies current text and geometry, but no image. Only sample the small
// icon inside an exposed Explorer button. Keep the last image when the taskbar is covered.
std::shared_ptr<const IconImage> ButtonImage(HWND taskbar, const RECT& bounds) {
    const int edge = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(taskbar));
    if (edge < 8 || edge > 128 || edge > bounds.right - bounds.left || edge > bounds.bottom - bounds.top) return {};
    const LONG left = (bounds.left + bounds.right - edge) / 2, top = (bounds.top + bounds.bottom - edge) / 2;
    for (const LONG x : {left, left + edge / 2, left + edge - 1}) {
        for (const LONG y : {top, top + edge / 2, top + edge - 1}) {
            if (GetAncestor(WindowFromPoint({x, y}), GA_ROOT) != taskbar) return {};
        }
    }
    auto image = std::make_shared<IconImage>();
    image->width = image->height = static_cast<UINT>(edge);
    image->pixels.resize(static_cast<std::size_t>(edge) * edge * 4);
    const HDC screen = GetDC(nullptr);
    if (!screen) return {};
    const HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), edge, -edge, 1, 32, BI_RGB};
    void* pixels = nullptr;
    const auto bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    const auto original = dc && bitmap ? SelectObject(dc, bitmap) : nullptr;
    const bool copied = original && BitBlt(dc, 0, 0, edge, edge, screen, left, top, SRCCOPY);
    if (copied) {
        GdiFlush();
        std::memcpy(image->pixels.data(), pixels, image->pixels.size());
    }
    if (original) SelectObject(dc, original);
    if (bitmap) DeleteObject(bitmap);
    if (dc) DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    if (!copied) return {};
    // Knock out the taskbar background using the corner shared by the most pixels.
    auto& data = image->pixels;
    const auto similar = [&](std::size_t a, std::size_t b) {
        return std::abs(data[a] - data[b]) <= 8 && std::abs(data[a + 1] - data[b + 1]) <= 8 &&
            std::abs(data[a + 2] - data[b + 2]) <= 8;
    };
    const auto stride = static_cast<std::size_t>(edge) * 4;
    const std::size_t corners[]{0, stride - 4, data.size() - stride, data.size() - 4};
    std::size_t background = 0;
    int matches = 0;
    for (const auto corner : corners) {
        int count = 0;
        for (const auto other : corners) count += similar(corner, other);
        if (count > matches) { background = corner; matches = count; }
    }
    bool nonempty = false;
    for (std::size_t i = 0; i < data.size(); i += 4) {
        data[i + 3] = matches >= 3 && similar(i, background) ? 0 : 255;
        nonempty |= data[i + 3] != 0;
    }
    if (!nonempty) return {};
    for (std::size_t i = 0; i < data.size(); i += 4) if (!data[i + 3]) data[i] = data[i + 1] = data[i + 2] = 0;
    return image;
}

void UpdateButton(HWND taskbar, const TrayButton& button, SystemTrayIcon& icon, const SystemTrayIcon* previous) {
    if (!button.name.empty()) {
        // Explorer can prepend the original accessible name to the new notification text.
        icon.initialName = previous && previous->active && !previous->initialName.empty() ? previous->initialName : icon.name;
        if (icon.initialName.empty() || !button.name.starts_with(icon.initialName)) icon.initialName = button.name;
        icon.tooltip = button.name;
        const auto offset = icon.initialName.size();
        if (offset < icon.tooltip.size() && iswspace(icon.tooltip[offset])) {
            const auto start = icon.tooltip.find_first_not_of(L" \t\r\n", offset);
            if (start != std::wstring::npos) icon.tooltip.erase(0, start);
        }
        icon.name = icon.tooltip.substr(0, icon.tooltip.find_first_of(L"\r\n"));
    }
    auto image = ButtonImage(taskbar, button.bounds);
    if (previous && previous->active && previous->image && (!image ||
        (image->width == previous->image->width && image->height == previous->image->height &&
            std::equal(image->pixels.begin(), image->pixels.end(), previous->image->pixels.begin(),
                [](BYTE a, BYTE b) { return std::abs(a - b) <= 4; })))) icon.image = previous->image;
    else if (image) icon.image = std::move(image);
}

std::vector<SystemTrayIcon> ReadIcons(IWICImagingFactory* factory, IUIAutomation* automation,
    const std::vector<SystemTrayIcon>& previousIcons) {
    const HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    const HWND toolbar = taskbar ? LegacyToolbar(taskbar) : nullptr;
    const auto buttons = TrayButtons(automation, taskbar, toolbar);
    std::map<std::wstring, const SystemTrayIcon*> previousByKey;
    for (const auto& icon : previousIcons) previousByKey.emplace(icon.key, &icon);
    if (toolbar) {
        if (buttons.empty() && !IsWindowVisible(toolbar)) return previousIcons;
        std::vector<SystemTrayIcon> icons;
        for (const auto& button : buttons) {
            SystemTrayIcon icon;
            icon.toolbar = icon.active = icon.visibleInTaskbar = true;
            icon.key = button.key;
            UpdateButton(taskbar, button, icon, previousByKey[icon.key]);
            icons.push_back(std::move(icon));
        }
        return icons;
    }
    RegistryKey root;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ, &root.value) != ERROR_SUCCESS) return {};
    std::vector<ProcessWindow> windows;
    EnumWindows(CollectWindow, reinterpret_cast<LPARAM>(&windows));
    HWND message = nullptr;
    while ((message = FindWindowExW(HWND_MESSAGE, message, nullptr, nullptr))) {
        CollectWindow(message, reinterpret_cast<LPARAM>(&windows));
    }
    std::map<DWORD, std::wstring> processes;
    for (const auto& entry : windows) {
        if (processes.contains(entry.process)) continue;
        processes.emplace(entry.process, ProcessPath(entry.process));
    }
    std::vector<SystemTrayIcon> result;
    DWORD autoTray = 1, autoTrayBytes = sizeof(autoTray);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer",
        L"EnableAutoTray", RRF_RT_REG_DWORD, nullptr, &autoTray, &autoTrayBytes);
    for (DWORD index = 0; index < 2048; ++index) {
        wchar_t name[256]{};
        DWORD count = static_cast<DWORD>(std::size(name));
        const auto status = RegEnumKeyExW(root.value, index, name, &count, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status != ERROR_SUCCESS) continue;
        RegistryKey key;
        if (RegOpenKeyExW(root.value, name, 0, KEY_READ, &key.value) != ERROR_SUCCESS) continue;
        SystemTrayIcon icon;
        icon.key = name;
        const bool hasRegistryTime = RegQueryInfoKeyW(key.value, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
            nullptr, &icon.registryWriteTime) == ERROR_SUCCESS;
        const auto path = ExecutablePath(RegistryString(key.value, L"ExecutablePath"));
        if (path.empty()) continue;
        icon.executablePath = path;
        icon.tooltip = RegistryString(key.value, L"InitialTooltip");
        if (icon.tooltip.empty()) icon.tooltip = std::filesystem::path(path).stem().wstring();
        const auto labelStart = icon.tooltip.find_first_not_of(L"\r\n\t ");
        icon.name = labelStart == std::wstring::npos ? std::filesystem::path(path).stem().wstring() :
            icon.tooltip.substr(labelStart, icon.tooltip.find_first_of(L"\r\n", labelStart) - labelStart);
        DWORD promoted = 0, promotedBytes = sizeof(promoted);
        RegGetValueW(key.value, nullptr, L"IsPromoted", RRF_RT_REG_DWORD, nullptr, &promoted, &promotedBytes);
        // Missing IsPromoted is Explorer's default overflow placement. Keep
        // this preference even while the overflow popup is open.
        icon.visibleInTaskbar = autoTray == 0 || promoted != 0;
        DWORD bytes = sizeof(icon.identifier.uID);
        RegGetValueW(key.value, nullptr, L"UID", RRF_RT_REG_DWORD, nullptr, &icon.identifier.uID, &bytes);
        const auto guid = RegistryString(key.value, L"IconGuid");
        if (!guid.empty()) CLSIDFromString(guid.c_str(), &icon.identifier.guidItem);
        const auto previous = previousByKey.find(icon.key);
        const bool unchanged = hasRegistryTime && previous != previousByKey.end() &&
            previous->second->registryWriteTime.dwLowDateTime == icon.registryWriteTime.dwLowDateTime &&
            previous->second->registryWriteTime.dwHighDateTime == icon.registryWriteTime.dwHighDateTime;
        icon.image = unchanged && previous->second->image ? previous->second->image : ReadImage(key.value, factory);
        for (const auto& window : windows) {
            if (_wcsicmp(processes[window.process].c_str(), path.c_str()) != 0) continue;
            icon.identifier.hWnd = window.window;
            RECT rectangle{};
            if (FAILED(Shell_NotifyIconGetRect(&icon.identifier, &rectangle))) continue;
            icon.active = true;
            // A GUID identifies the icon independently of any enumerated
            // window, which may be a temporary menu belonging to the app.
            if (icon.identifier.guidItem != GUID_NULL) icon.identifier.hWnd = nullptr;
            break;
        }
        if (icon.active && icon.visibleInTaskbar) {
            if (const auto* button = FindButton(buttons, icon)) {
                UpdateButton(taskbar, *button, icon, previous == previousByKey.end() ? nullptr : previous->second);
            } else if (previous != previousByKey.end() && previous->second->active) {
                icon.tooltip = previous->second->tooltip;
                icon.name = previous->second->name;
                icon.initialName = previous->second->initialName;
            }
        }
        result.push_back(std::move(icon));
    }
    return result;
}

void InvokeIcon(IUIAutomation* automation, const SystemTrayIcon& icon, bool contextMenu, RECT sourceBounds,
    std::unique_ptr<TrayMenuAnchor>& menuAnchor, std::stop_token stop) {
    const HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!taskbar) return;
    const HWND toolbar = icon.toolbar ? LegacyToolbar(taskbar) : nullptr;
    if (icon.toolbar && !toolbar) return;
    const auto locate = [&]() -> ComPtr<IUIAutomationElement> {
        const auto buttons = TrayButtons(automation, taskbar, toolbar);
        const auto* button = FindButton(buttons, icon);
        return button ? button->element : nullptr;
    };
    auto element = locate();
    // Explorer removes notification elements from its accessibility tree when auto-hidden.
    if (!element && SetForegroundWindow(taskbar)) {
        for (int attempt = 0; attempt < 20 && !stop.stop_requested(); ++attempt) {
            Sleep(50);
            element = locate();
            if (element) break;
        }
    }
    if (!element || stop.stop_requested()) return;
    if (contextMenu) {
        ComPtr<IUIAutomationElement3> context;
        if (SUCCEEDED(element.As(&context))) {
            menuAnchor.reset();
            if (!icon.executablePath.empty() && !IsRectEmpty(&sourceBounds))
                menuAnchor = std::make_unique<TrayMenuAnchor>(icon.executablePath, sourceBounds);
            if (FAILED(context->ShowContextMenu()) && toolbar) {
                RECT rect{};
                if (SUCCEEDED(element->get_CurrentBoundingRectangle(&rect))) PostMessageW(toolbar, WM_CONTEXTMENU,
                    reinterpret_cast<WPARAM>(toolbar), MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2));
            }
            if (menuAnchor && menuAnchor->NeedsRetry(stop)) context->ShowContextMenu();
        }
    } else {
        ComPtr<IUIAutomationInvokePattern> invoke;
        if (SUCCEEDED(element->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke))) && invoke) invoke->Invoke();
        else if (toolbar) {
            ComPtr<IUIAutomationLegacyIAccessiblePattern> legacy;
            if (SUCCEEDED(element->GetCurrentPatternAs(UIA_LegacyIAccessiblePatternId, IID_PPV_ARGS(&legacy))) && legacy)
                legacy->DoDefaultAction();
        }
    }
}
} // namespace

SystemTray::SystemTray(HWND receiver) : receiver_(receiver), worker_([this](std::stop_token stop) { Run(stop); }) {}
SystemTray::~SystemTray() {
    worker_.request_stop();
    wake_.notify_all();
}
std::vector<SystemTrayIcon> SystemTray::Icons() {
    std::lock_guard lock(mutex_);
    return icons_;
}
void SystemTray::Refresh() {
    std::lock_guard lock(mutex_);
    refresh_ = true;
    wake_.notify_all();
}
void SystemTray::Activate(const SystemTrayIcon& icon, bool contextMenu, RECT sourceBounds) {
    if (!icon.active || !icon.visibleInTaskbar) return;
    std::lock_guard lock(mutex_);
    if (actions_.size() < 8) actions_.push_back({icon, contextMenu, sourceBounds});
    wake_.notify_all();
}
void SystemTray::Run(std::stop_token stop) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized)) return;
    {
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IUIAutomation> automation;
        std::unique_ptr<TrayMenuAnchor> menuAnchor;
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        auto nextRefresh = std::chrono::steady_clock::now();
        while (!stop.stop_requested() && factory) {
            std::deque<Action> actions;
            bool refresh = false;
            {
                std::unique_lock lock(mutex_);
                wake_.wait_until(lock, stop, nextRefresh, [this] { return refresh_ || !actions_.empty(); });
                if (stop.stop_requested()) break;
                refresh = refresh_ || std::chrono::steady_clock::now() >= nextRefresh;
                refresh_ = false;
                actions.swap(actions_);
            }
            try {
                if (!automation) {
                    CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
                    ComPtr<IUIAutomation2> automationOptions;
                    if (automation && SUCCEEDED(automation.As(&automationOptions))) {
                        automationOptions->put_ConnectionTimeout(800);
                        automationOptions->put_TransactionTimeout(800);
                    }
                }
                for (const auto& action : actions) {
                    if (stop.stop_requested()) break;
                    if (automation) InvokeIcon(automation.Get(), action.icon, action.contextMenu,
                        action.sourceBounds, menuAnchor, stop);
                }
                if (stop.stop_requested()) break;
                if (refresh) {
                    std::vector<SystemTrayIcon> previousIcons;
                    {
                        std::lock_guard lock(mutex_);
                        previousIcons = icons_;
                    }
                    auto icons = ReadIcons(factory.Get(), automation.Get(), previousIcons);
                    {
                        std::lock_guard lock(mutex_);
                        icons_ = std::move(icons);
                    }
                    PostMessageW(receiver_, systemTrayChangedMessage, 0, 0);
                    nextRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(3);
                }
            } catch (...) {
                nextRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(3);
            }
        }
    }
    CoUninitialize();
}
} // namespace dock
