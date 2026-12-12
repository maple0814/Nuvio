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

std::vector<SystemTrayIcon> ReadIcons(IWICImagingFactory* factory) {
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
        const auto path = ExecutablePath(RegistryString(key.value, L"ExecutablePath"));
        if (path.empty()) continue;
        SystemTrayIcon icon;
        icon.key = name;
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
        for (const auto& window : windows) {
            if (_wcsicmp(processes[window.process].c_str(), path.c_str()) != 0) continue;
            icon.identifier.hWnd = window.window;
            RECT rectangle{};
            if (SUCCEEDED(Shell_NotifyIconGetRect(&icon.identifier, &rectangle))) {
                const auto duplicate = std::any_of(result.begin(), result.end(), [&](const auto& other) {
                    if (icon.identifier.guidItem != GUID_NULL) return other.identifier.guidItem == icon.identifier.guidItem;
                    return other.identifier.hWnd == icon.identifier.hWnd && other.identifier.uID == icon.identifier.uID;
                });
                if (duplicate) break;
                // A GUID identifies the icon independently of any enumerated
                // window, which may be a temporary menu belonging to the app.
                if (icon.identifier.guidItem != GUID_NULL) icon.identifier.hWnd = nullptr;
                icon.image = ReadImage(key.value, factory);
                if (icon.image) result.push_back(std::move(icon));
                break;
            }
        }
    }
    return result;
}

ComPtr<IUIAutomationElement> FindTrayElement(IUIAutomation* automation, const RECT& bounds, const wchar_t* id) {
    ComPtr<IUIAutomationCondition> condition;
    VARIANT value{};
    value.vt = VT_BSTR;
    value.bstrVal = SysAllocString(id);
    const HRESULT created = automation->CreatePropertyCondition(UIA_AutomationIdPropertyId, value, &condition);
    VariantClear(&value);
    if (FAILED(created)) return {};
    const HWND host = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!host || !IsWindowVisible(host)) return {};
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationElementArray> elements;
    if (FAILED(automation->ElementFromHandle(host, &root)) ||
        FAILED(root->FindAll(TreeScope_Descendants, condition.Get(), &elements))) return {};
    int count = 0;
    elements->get_Length(&count);
    for (int index = 0; index < count; ++index) {
        ComPtr<IUIAutomationElement> element;
        RECT rectangle{};
        if (SUCCEEDED(elements->GetElement(index, &element)) && SUCCEEDED(element->get_CurrentBoundingRectangle(&rectangle)) &&
            PtInRect(&rectangle, POINT{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2})) return element;
    }
    return {};
}

void InvokeIcon(IUIAutomation* automation, const SystemTrayIcon& icon, bool contextMenu, RECT sourceBounds,
    std::unique_ptr<TrayMenuAnchor>& menuAnchor, std::stop_token stop) {
    auto identifier = icon.identifier;
    RECT bounds{};
    if (FAILED(Shell_NotifyIconGetRect(&identifier, &bounds))) return;
    auto element = FindTrayElement(automation, bounds, L"NotifyItemIcon");
    // Explorer removes notification elements from its accessibility tree when
    // the taskbar auto-hides. Activate the host to restore its live elements.
    const HWND taskbar = FindWindowW(L"Shell_TrayWnd", nullptr);
    if (!element && taskbar && SetForegroundWindow(taskbar)) {
        for (int attempt = 0; attempt < 20 && !stop.stop_requested(); ++attempt) {
            Sleep(50);
            if (FAILED(Shell_NotifyIconGetRect(&identifier, &bounds))) return;
            element = FindTrayElement(automation, bounds, L"NotifyItemIcon");
            if (element) break;
        }
    }
    if (!element || stop.stop_requested()) return;
    if (contextMenu) {
        ComPtr<IUIAutomationElement3> context;
        if (SUCCEEDED(element.As(&context))) {
            menuAnchor.reset();
            if (!IsRectEmpty(&sourceBounds)) menuAnchor = std::make_unique<TrayMenuAnchor>(icon.executablePath, sourceBounds);
            context->ShowContextMenu();
            if (menuAnchor && menuAnchor->NeedsRetry(stop)) context->ShowContextMenu();
        }
    } else {
        ComPtr<IUIAutomationInvokePattern> invoke;
        if (SUCCEEDED(element->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&invoke)))) invoke->Invoke();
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
    if (!icon.visibleInTaskbar) return;
    std::lock_guard lock(mutex_);
    if (actions_.size() < 8) actions_.push_back({icon, contextMenu, sourceBounds});
    wake_.notify_all();
}
void SystemTray::Run(std::stop_token stop) {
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
                if (!actions.empty() && !automation) {
                    CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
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
                    auto icons = ReadIcons(factory.Get());
                    {
                        std::lock_guard lock(mutex_);
                        // Reuse decoded pixels and UI-thread-owned D2D bitmaps.
                        for (auto& icon : icons) {
                            const auto old = std::find_if(icons_.begin(), icons_.end(), [&](const auto& entry) { return entry.key == icon.key; });
                            if (old != icons_.end() && old->image->width == icon.image->width && old->image->height == icon.image->height &&
                                old->image->pixels == icon.image->pixels) icon.image = old->image;
                        }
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
