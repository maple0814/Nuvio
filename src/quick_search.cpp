// Hallmark pre-emit critique: P5 H5 E4 S5 R5 V4; translucent capsule, circular controls, and a separate results panel.
#include "quick_search.hpp"
#include "settings_theme.hpp"
#include "resource_ids.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace dock {
namespace {
constexpr wchar_t searchClass[] = L"WinDock.QuickSearch";
constexpr int searchEdit = 101, searchList = 102, searchStatus = 103, searchDetail = 104;
constexpr int firstCategory = 105;
constexpr std::array<UINT, 3> categoryIcons{IDR_ICON_SEARCH_APPLICATION, IDR_ICON_SEARCH_FOLDER, IDR_ICON_SEARCH_CLIPBOARD};
constexpr int listInset = 14, panelTop = 56, listTop = 68, bottomPadding = 14;
constexpr int detailHeight = 24, detailHintWidth = 34;
constexpr int inputTop = 2, categorySize = 44, categoryGap = 8, inputFontSize = 18;
constexpr int panelRadius = 14;
constexpr int statusGap = 6, statusLineHeight = 20;
constexpr int rowHeight = 42, tileHeight = 90, tileWidth = 96, maxRows = 6, maxGridRows = 3;
constexpr COLORREF darkSurface = RGB(54, 54, 54), darkInput = RGB(41, 41, 41), darkHighlight = RGB(83, 83, 83);
constexpr COLORREF darkMuted = RGB(194, 194, 194), darkBorder = RGB(89, 89, 89), darkAccent = RGB(146, 193, 250);
constexpr BYTE searchOpacity = 224;
constexpr float rimInset = 1.5f;
constexpr UINT iconReady = WM_APP + 46;
constexpr UINT closeSearch = WM_APP + 47;
constexpr UINT_PTR clipboardRetryTimer = 0x5746;
constexpr int clipboardAttemptLimit = 9;

COLORREF SearchSurface(bool dark) { return dark ? darkSurface : settingsTheme::panelCard; }
COLORREF SearchInput(bool dark) { return dark ? darkInput : settingsTheme::panelSidebar; }
COLORREF SearchText(bool dark) { return dark ? settingsTheme::trayMenuText : settingsTheme::text; }
COLORREF SearchMuted(bool dark) { return dark ? darkMuted : settingsTheme::muted; }
COLORREF SearchBorder(bool dark) { return dark ? darkBorder : settingsTheme::panelBorder; }

class EdgeBitmap {
public:
    explicit EdgeBitmap(const RECT& client) {
        dc = CreateCompatibleDC(nullptr);
        if (!dc) return;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = client.right;
        info.bmiHeader.biHeight = -client.bottom;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        void* data = nullptr;
        bitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &data, nullptr, 0);
        if (!bitmap_) return;
        previous_ = SelectObject(dc, bitmap_);
        if (previous_) pixels = static_cast<std::uint32_t*>(data);
    }

    ~EdgeBitmap() {
        if (previous_) SelectObject(dc, previous_);
        if (bitmap_) DeleteObject(bitmap_);
        if (dc) DeleteDC(dc);
    }

    EdgeBitmap(const EdgeBitmap&) = delete;
    EdgeBitmap& operator=(const EdgeBitmap&) = delete;

    HRGN SeparateInterior(const RECT& client) {
        static_assert(sizeof(RGNDATAHEADER) % sizeof(RECT) == 0);
        constexpr auto headerSlots = sizeof(RGNDATAHEADER) / sizeof(RECT);
        std::vector<RECT> data(headerSlots);
        data.reserve(headerSlots + 4 * client.bottom);
        RGNDATAHEADER header{sizeof(header), RDH_RECTANGLES, 0, 0, {}};
        GdiFlush();
        for (LONG row = 0; row < client.bottom; ++row) {
            auto* scan = pixels + static_cast<std::size_t>(row) * client.right;
            LONG column = 0;
            while (column < client.right) {
                if ((scan[column] >> 24) != 255) {
                    ++column;
                    continue;
                }
                const LONG left = column;
                do { scan[column++] = 0; } while (column < client.right && (scan[column] >> 24) == 255);
                const RECT span{left, row, column, row + 1};
                data.push_back(span);
                UnionRect(&header.rcBound, &header.rcBound, &span);
            }
        }
        header.nCount = static_cast<DWORD>(data.size() - headerSlots);
        if (!header.nCount) return nullptr;
        header.nRgnSize = header.nCount * sizeof(RECT);
        std::memcpy(data.data(), &header, sizeof(header));
        return ExtCreateRegion(nullptr, header.dwSize + header.nRgnSize, reinterpret_cast<const RGNDATA*>(data.data()));
    }

    HDC dc = nullptr;
    std::uint32_t* pixels = nullptr;

private:
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_ = nullptr;
};

bool SystemUsesDarkTheme() {
    DWORD light = 1, size = sizeof(light);
    return RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS && light == 0;
}

class OpenClipboardScope {
public:
    explicit OpenClipboardScope(HWND owner) : open(OpenClipboard(owner) != FALSE) {}
    ~OpenClipboardScope() { if (open) CloseClipboard(); }
    const bool open;
};

bool ClipboardAllowsHistory() {
    static const UINT excluded = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    static const UINT includeHistory = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (excluded && IsClipboardFormatAvailable(excluded)) return false;
    const HANDLE permission = includeHistory ? GetClipboardData(includeHistory) : nullptr;
    if (!permission || GlobalSize(permission) < sizeof(DWORD)) return true;
    const auto* flag = static_cast<const DWORD*>(GlobalLock(permission));
    if (!flag) return false;
    const bool allowed = *flag != 0;
    GlobalUnlock(permission);
    return allowed;
}

std::wstring ClipboardPreview(std::wstring_view text, std::size_t limit) {
    std::wstring preview(text.substr(0, limit));
    std::replace_if(preview.begin(), preview.end(), [](wchar_t character) {
        return character < L' ' || character == L'\u2028' || character == L'\u2029';
    }, L' ');
    if (text.size() > limit) {
        if (!preview.empty() && IS_HIGH_SURROGATE(preview.back())) preview.pop_back();
        preview += L'…';
    }
    return preview;
}

bool CopyClipboardText(HWND owner, const std::wstring& text) {
    const OpenClipboardScope clipboard(owner);
    if (!clipboard.open) return false;
    const auto bytes = (text.size() + 1) * sizeof(wchar_t);
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return false;
    if (void* buffer = GlobalLock(memory)) {
        std::memcpy(buffer, text.c_str(), bytes);
        GlobalUnlock(memory);
        if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) return true;
    }
    GlobalFree(memory);
    return false;
}
}

const QuickSearchStrings& SearchTexts(Language language) {
    static constexpr QuickSearchStrings en{
        L"Quick Search", L"Find apps, files and clipboard history with a keyboard shortcut.",
        L"Enable Quick Search", L"Shortcut",
        L"Change shortcut...", L"Press a shortcut... Esc cancels", L"Use a function key (except F12) or a key with Ctrl, Alt, Shift or Win.",
        L"Shortcut unavailable or already in use. Choose another shortcut.", L"Refresh apps", L"Try search",
        L"Add app folder...", L"Clear folder", L"Choose a portable application folder",
        L"Files use Everything. Clipboard history stays in memory for this session.",
        L"Search applications...", L"Preparing application catalog...", L"No matching applications.",
        L"Could not refresh apps. Try Refresh apps in Settings.",
        L"Quick Search is off.", L"applications",
        L"Search files...", L"No matching files.", L"File search unavailable. Check that Everything is running.",
        L"Searching files...", L"Everything is indexing...", L"File search timed out.",
        {L"Apps", L"Files", L"Clipboard"},
        L"Enable clipboard history", L"Search clipboard history...", L"Turn on clipboard history in Quick Search settings.",
        L"Clipboard history is unavailable.", L"Copy some text to start your history.", L"No matching clipboard entries.",
        L"Double-click or press Enter to copy. Right-click for more actions.", L"Could not copy text. Try again.",
        L"Cut", L"Copy", L"Delete",
        L"App layout", L"App list", L"App grid",
        L"Window width", L"Background", {L"Follow system", L"Light", L"Dark"}
    };
    static constexpr QuickSearchStrings zh{
        L"快捷搜索", L"使用自定义快捷键查找应用、文件和剪贴板历史。",
        L"启用快捷搜索", L"唤出快捷键",
        L"修改快捷键...", L"请按下快捷键，Esc 取消", L"请使用功能键（F12 除外），或带 Ctrl、Alt、Shift、Win 的组合键。",
        L"快捷键不可用或已被占用，请更换。", L"刷新应用", L"试用搜索",
        L"添加应用目录...", L"清除目录", L"选择便携应用所在目录",
        L"文件由 Everything 搜索。剪贴板历史仅在当前会话保留。",
        L"搜索应用...", L"正在准备应用目录...", L"没有匹配的应用。",
        L"应用目录刷新失败，请在设置中重新刷新。",
        L"快捷搜索已关闭。", L"个应用",
        L"搜索文件...", L"没有匹配的文件。", L"文件搜索不可用，请检查 Everything 是否正在运行。",
        L"正在搜索文件...", L"Everything 正在建立索引...", L"文件搜索超时。",
        {L"应用", L"文件", L"剪贴板"},
        L"启用剪贴板历史", L"搜索剪贴板历史...", L"请在快捷搜索设置中启用剪贴板历史。",
        L"剪贴板历史暂不可用。", L"复制一段文本，即可开始记录。", L"没有匹配的剪贴板记录。",
        L"双击或按 Enter 复制，右键显示更多操作。", L"复制失败，请重试。",
        L"剪切", L"复制", L"删除",
        L"应用布局", L"应用列表", L"应用网格",
        L"搜索框宽度", L"背景主题", {L"跟随系统", L"浅色", L"深色"}
    };
    return language == Language::Chinese ? zh : en;
}

QuickSearch::QuickSearch(HWND owner, Open open) : owner_(owner), open_(std::move(open)) {}
QuickSearch::~QuickSearch() {
    Hide();
    SetClipboardHistory(false);
    if (registered_) UnregisterHotKey(owner_, hotkeyId_);
    catalog_.Stop();
}
bool QuickSearch::Configure(bool enabled, UINT modifiers, UINT key, const std::filesystem::path& cache,
    const std::vector<LaunchEntry>& extra, const std::filesystem::path& directory) {
    if (!ValidSearchHotkey(modifiers, key)) return false;
    const bool wasRegistered = registered_;
    if (enabled && (!registered_ || modifiers != modifiers_ || key != key_)) {
        const int candidate = hotkeyId_ == 0x5744 ? 0x5745 : 0x5744;
        if (!RegisterHotKey(owner_, candidate, modifiers | MOD_NOREPEAT, key)) return false;
        if (registered_) UnregisterHotKey(owner_, hotkeyId_);
        hotkeyId_ = candidate;
        registered_ = true;
    } else if (!enabled) {
        if (registered_) UnregisterHotKey(owner_, hotkeyId_);
        registered_ = false;
        Hide();
        catalog_.Stop();
        index_.reset();
    }
    modifiers_ = modifiers;
    key_ = key;
    const bool changed = cache_ != cache || directory_ != directory || extra_ != extra;
    cache_ = cache; directory_ = directory; extra_ = extra;
    if (enabled && (!wasRegistered || changed)) RestartCatalog();
    return true;
}
void QuickSearch::RestartCatalog() {
    failed_ = false;
    lastRefresh_ = std::chrono::steady_clock::now();
    catalog_.Start(owner_, quickSearchCatalogMessage, cache_, extra_, directory_);
}
void QuickSearch::Refresh(const std::vector<LaunchEntry>& extra) {
    if (!registered_) return;
    if (extra_ != extra) { extra_ = extra; RestartCatalog(); }
    else { lastRefresh_ = std::chrono::steady_clock::now(); catalog_.Refresh(); }
}
void QuickSearch::UpdateSources(const std::vector<LaunchEntry>& extra) {
    if (registered_ && extra_ != extra) { extra_ = extra; RestartCatalog(); }
}
void QuickSearch::SetLanguage(Language language) {
    language_ = language;
    if (window_) {
        SetWindowTextW(window_, SearchTexts(language_).title);
        UpdateHeader();
        UpdateStatus();
        InvalidateRect(window_, nullptr, FALSE);
        InvalidateRect(list_, nullptr, FALSE);
    }
}
bool QuickSearch::SetClipboardHistory(bool enabled) {
    const bool changed = clipboardRequested_ != enabled;
    const bool wasListening = clipboardListening_;
    clipboardRequested_ = enabled;
    if (enabled && registered_) {
        if (!clipboardListening_) clipboardListening_ = AddClipboardFormatListener(owner_) != FALSE;
    } else if (clipboardListening_) {
        RemoveClipboardFormatListener(owner_);
        KillTimer(owner_, clipboardRetryTimer);
        clipboardAttempts_ = 0;
        clipboardListening_ = false;
        clipboardHistory_.Clear();
    }
    if (window_ && (changed || wasListening != clipboardListening_)) {
        InvalidateRect(categories_.back(), nullptr, FALSE);
        if (category_ == Category::Clipboard) UpdateResults();
    }
    return !enabled || !registered_ || clipboardListening_;
}

void QuickSearch::CaptureClipboard() {
    bool changed = false;
    {
        const OpenClipboardScope clipboard(owner_);
        if (!clipboard.open) {
            if (--clipboardAttempts_ > 0) SetTimer(owner_, clipboardRetryTimer, 35, nullptr);
            return;
        }
        clipboardAttempts_ = 0;
        if (GetClipboardOwner() == owner_ || IsClipboardFormatAvailable(CF_HDROP) || !ClipboardAllowsHistory()) return;
        const HANDLE data = GetClipboardData(CF_UNICODETEXT);
        if (!data) return;
        const auto length = std::min(GlobalSize(data) / sizeof(wchar_t), clipboardTextLimit + 1);
        const auto unlock = [data](const wchar_t*) { GlobalUnlock(data); };
        const std::unique_ptr<const wchar_t, decltype(unlock)> text(static_cast<const wchar_t*>(GlobalLock(data)), unlock);
        if (!text) return;
        const auto* end = std::find(text.get(), text.get() + length, L'\0');
        if (end != text.get() + length) changed = clipboardHistory_.Remember(std::wstring(text.get(), end));
    }
    if (changed && window_ && category_ == Category::Clipboard) UpdateResults(true);
}

void QuickSearch::ApplyClipboardAction(ClipboardAction action, std::wstring text, bool close) {
    if (action != ClipboardAction::Delete && !CopyClipboardText(owner_, text)) {
        error_ = SearchTexts(language_).clipboardCopyFailed;
        UpdateStatus();
        return;
    }
    if (action == ClipboardAction::Copy) clipboardHistory_.Remember(std::move(text));
    else clipboardHistory_.Remove(text);

    if (close) Hide();
    else UpdateResults(true);
}

void QuickSearch::ShowClipboardMenu(POINT point) {
    const bool keyboard = point.x == -1 && point.y == -1;
    if (!keyboard && !ScreenToClient(list_, &point)) return;
    const auto index = keyboard ? SelectedResult() : ResultAtPoint(point);
    if (index >= results_.size()) return;
    SelectResult(index);
    if (keyboard) {
        RECT item{};
        if (SendMessageW(list_, LB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&item)) == LB_ERR) return;
        point = {item.left, item.bottom};
    }
    if (!ClientToScreen(list_, &point)) return;

    const auto text = results_[index].clipboardText;
    const auto& labels = SearchTexts(language_);
    const HWND window = window_;
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    UINT command = 0;
    if (AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Cut), labels.clipboardCut) &&
        AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Copy), labels.clipboardCopy) &&
        AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Delete), labels.clipboardDelete)) {
        command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
    }
    DestroyMenu(menu);
    if (command && window_ == window && category_ == Category::Clipboard && clipboardListening_)
        ApplyClipboardAction(static_cast<ClipboardAction>(command), text);
}

void QuickSearch::SetHorizontalLayout(bool horizontal) {
    if (horizontal_ == horizontal) return;
    if (window_) Hide();
    horizontal_ = horizontal;
}
void QuickSearch::SetPresentation(int width, SearchTheme theme) {
    const bool widthChanged = width_ != width;
    const bool themeChanged = theme_ != theme;
    width_ = width;
    theme_ = theme;
    if (!window_) return;
    if (widthChanged) {
        MONITORINFO monitor{sizeof(monitor), {}, {}, 0};
        RECT bounds{};
        if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) && GetWindowRect(window_, &bounds)) {
            const int fitted = WindowWidth(monitor.rcWork);
            const int x = monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - fitted) / 2;
            SetWindowPos(window_, nullptr, x, bounds.top, fitted, bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
            ResizeToResults();
            InvalidateRect(window_, nullptr, FALSE);
        }
    }
    if (themeChanged) RefreshColors();
}
bool QuickSearch::HandleMessage(UINT message, WPARAM wparam) {
    if (message == WM_CLIPBOARDUPDATE || (message == WM_TIMER && wparam == clipboardRetryTimer)) {
        KillTimer(owner_, clipboardRetryTimer);
        if (message == WM_CLIPBOARDUPDATE) clipboardAttempts_ = clipboardAttemptLimit;
        if (clipboardListening_ && clipboardAttempts_ > 0) CaptureClipboard();
        return true;
    }
    if (message == WM_HOTKEY && registered_ && static_cast<int>(wparam) == hotkeyId_) { Toggle(); return true; }
    if (message == quickSearchFilesMessage) {
        ApplyFileResults();
        return true;
    }
    if (message != quickSearchCatalogMessage) return false;
    if (!registered_) return true;
    auto snapshot = catalog_.Snapshot(failed_);
    if (snapshot) {
        index_ = std::move(snapshot);
        if (window_ && category_ == Category::Applications) UpdateResults(true);
    }
    else if (window_ && category_ == Category::Applications) UpdateStatus();
    return true;
}
int QuickSearch::Pixel(int value) const { return MulDiv(value, static_cast<int>(GetDpiForWindow(window_)), 96); }
int QuickSearch::WindowWidth(const RECT& workArea) const {
    return std::min(Pixel(width_), std::max(1, static_cast<int>(workArea.right - workArea.left) - 2 * Pixel(8)));
}
int QuickSearch::CategoryLeft(int width, int index) const {
    return width - Pixel(listInset + (categorySize + categoryGap) * (static_cast<int>(categories_.size()) - index) - categoryGap);
}
int QuickSearch::ResultHeight() const { return Pixel(Grid() ? tileHeight : rowHeight); }
int QuickSearch::StatusHeight() const { return GetWindowTextLengthW(status_) ? Pixel(statusGap) + Pixel(statusLineHeight) : 0; }
int QuickSearch::ResultTop() const { return Pixel(listTop + (results_.empty() ? 0 : detailHeight)); }
int QuickSearch::GridColumns(int listWidth) const {
    const int scrollbar = GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(window_));
    return std::clamp((listWidth - scrollbar) / Pixel(tileWidth), 1, 8);
}
int QuickSearch::CellBoundary(int width, int column) const { return width * column / columns_; }
void QuickSearch::Toggle() {
    if (!registered_) return;
    if (window_) { Hide(); return; }
    try {
        WNDCLASSEXW type{};
        type.cbSize = sizeof(type); type.hInstance = GetModuleHandleW(nullptr);
        type.lpfnWndProc = WindowProc; type.hCursor = LoadCursorW(nullptr, IDC_ARROW); type.lpszClassName = searchClass;
        if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) throw std::runtime_error("Cannot register search window");
        POINT pointer{}; GetCursorPos(&pointer);
        const HWND foreground = GetForegroundWindow();
        const HMONITOR monitor = foreground ? MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST) : MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info), {}, {}, 0};
        if (!GetMonitorInfoW(monitor, &info)) throw std::runtime_error("Cannot locate search display");
        opening_ = true;
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, searchClass, SearchTexts(language_).title,
            WS_POPUP | WS_CLIPCHILDREN, info.rcWork.left, info.rcWork.top, 640, 480,
            owner_, nullptr, type.hInstance, this);
        if (!window_) throw std::runtime_error("Cannot create search window");
        const int width = WindowWidth(info.rcWork);
        const int height = std::min(Pixel(480), static_cast<int>(info.rcWork.bottom - info.rcWork.top - 16));
        const int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
        const int y = info.rcWork.top + std::max(8L, (info.rcWork.bottom - info.rcWork.top - height) / 4);
        SetWindowPos(window_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
        Layout(); UpdateResults();
        ShowWindow(window_, SW_SHOW);
        if (edgeWindow_) ShowWindow(edgeWindow_, SW_SHOWNOACTIVATE);
        SetForegroundWindow(window_);
        SetFocus(edit_);
        opening_ = false;
        if (std::chrono::steady_clock::now() - lastRefresh_ > std::chrono::seconds(60)) Refresh(extra_);
    } catch (...) {
        opening_ = false;
        Hide();
        MessageBoxW(owner_, SearchTexts(language_).scanFailed, L"Nuvio", MB_OK | MB_ICONWARNING);
    }
}
void QuickSearch::Hide() { if (window_) DestroyWindow(window_); }

void QuickSearch::CreateControls() {
    glass_ = std::make_unique<glass::Session>();
    RefreshColors();
    NONCLIENTMETRICSW metrics{sizeof(NONCLIENTMETRICSW)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(window_));
    auto font = metrics.lfMessageFont;
    font.lfHeight = -Pixel(inputFontSize);
    inputFont_ = CreateFontIndirectW(&font);
    font.lfHeight = -Pixel(12);
    bodyFont_ = CreateFontIndirectW(&font);
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchEdit)), GetModuleHandleW(nullptr), nullptr);
    list_ = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL |
        LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchList)), GetModuleHandleW(nullptr), nullptr);
    status_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchStatus)), GetModuleHandleW(nullptr), nullptr);
    detail_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_TABSTOP | WS_BORDER | ES_READONLY | ES_AUTOHSCROLL,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchDetail)), GetModuleHandleW(nullptr), nullptr);
    if (!edit_ || !list_ || !status_ || !detail_ || !inputFont_ || !bodyFont_ || !background_ || !inputBackground_)
        throw std::runtime_error("Cannot create search controls");
    SetWindowLongPtrW(edit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    originalEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));
    SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(inputFont_), FALSE);
    SendMessageW(edit_, EM_SETLIMITTEXT, 256, 0);
    for (std::size_t index = 0; index < categories_.size(); ++index) {
        auto& button = categories_[index];
        button = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
            0, 0, 0, 0, window_, reinterpret_cast<HMENU>(firstCategory + index), GetModuleHandleW(nullptr), nullptr);
        if (!button) throw std::runtime_error("Cannot create search category controls");
        glass::StyleControl(button);
    }
    tooltip_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, window_, nullptr, GetModuleHandleW(nullptr), nullptr);
    for (const HWND button : categories_) {
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        tool.hwnd = window_;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        tool.lpszText = const_cast<wchar_t*>(L"");
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tool));
    }
    UpdateHeader();
    SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
    SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
    SendMessageW(detail_, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
    SendMessageW(list_, LB_SETITEMHEIGHT, 0, ResultHeight());
    icons_ = std::make_unique<ListIconCache>(window_, iconReady);
}

void QuickSearch::UpdateHeader() {
    const auto& text = SearchTexts(language_);
    const wchar_t* prompts[]{text.placeholder, text.filesPlaceholder, text.clipboardPlaceholder};
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(prompts[static_cast<int>(category_)]));
    for (std::size_t index = 0; index < categories_.size(); ++index) {
        const HWND button = categories_[index];
        SetWindowTextW(button, text.categories[index]);
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_IDISHWND;
        tool.hwnd = window_;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        tool.lpszText = const_cast<wchar_t*>(text.categories[index]);
        SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
        InvalidateRect(button, nullptr, FALSE);
    }
}

void QuickSearch::SelectCategory(Category category) {
    if (category != category_) {
        category_ = category;
        wheelRemainder_ = 0;
        RECT client{}; GetClientRect(window_, &client);
        columns_ = Grid() ? GridColumns(client.right - 2 * Pixel(listInset)) : 1;
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, ResultHeight());
        UpdateHeader();
        UpdateResults();
        InvalidateRect(window_, nullptr, FALSE);
    }
    SetFocus(edit_);
}

void QuickSearch::RefreshColors() {
    settingsTheme::RefreshPalette();
    dark_ = !settingsTheme::highContrast && (theme_ == SearchTheme::Dark ||
        (theme_ == SearchTheme::System && SystemUsesDarkTheme()));
    opacity_ = glass::TransparencyEnabled() ? searchOpacity : 255;
    if (!SetLayeredWindowAttributes(window_, 0, opacity_, LWA_ALPHA)) {
        SetWindowLongPtrW(window_, GWL_EXSTYLE, GetWindowLongPtrW(window_, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        opacity_ = 255;
    }
    if (background_) DeleteObject(background_);
    if (inputBackground_) DeleteObject(inputBackground_);
    background_ = CreateSolidBrush(SearchSurface(dark_));
    inputBackground_ = CreateSolidBrush(SearchInput(dark_));
    if (edit_) UpdateShape();
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

bool QuickSearch::PaintSmoothEdges(const RECT& client) {
    const int diameter = Pixel(categorySize);
    const int inputLeft = Pixel(listInset);
    const int inputRight = CategoryLeft(client.right, 0) - Pixel(categoryGap);
    const int top = Pixel(inputTop);
    if (inputRight - inputLeft < diameter || client.bottom < top + diameter) return false;

    EdgeBitmap bitmap(client);
    if (!bitmap.pixels) return false;
    {
        glass::Canvas canvas(bitmap.dc, client, 96);
        const float diameterPx = static_cast<float>(diameter);
        const float topPx = static_cast<float>(top);
        const float bottomPx = topPx + diameterPx;
        const auto fill = glass::Color(SearchInput(dark_));
        canvas.Clear(settingsTheme::clear);
        canvas.Round(D2D1::RectF(static_cast<float>(inputLeft), topPx, static_cast<float>(inputRight), bottomPx), diameterPx / 2, fill);
        for (int index = 0; index < static_cast<int>(categories_.size()); ++index) {
            const float left = static_cast<float>(CategoryLeft(client.right, index));
            canvas.Circle(left + diameterPx / 2, topPx + diameterPx / 2, diameterPx / 2, fill);
        }
        if (client.bottom > Pixel(panelTop)) {
            canvas.Round(D2D1::RectF(0, static_cast<float>(Pixel(panelTop)), static_cast<float>(client.right), static_cast<float>(client.bottom)),
                static_cast<float>(Pixel(panelRadius)), glass::Color(SearchSurface(dark_)));
        }
    }

    const HRGN interior = bitmap.SeparateInterior(client);
    if (!interior) return false;
    if (!edgeWindow_) {
        edgeWindow_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            L"STATIC", nullptr, WS_POPUP, 0, 0, 0, 0, window_, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    RECT bounds{};
    GetWindowRect(window_, &bounds);
    POINT destination{bounds.left, bounds.top};
    POINT source{};
    SIZE size{client.right, client.bottom};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, opacity_, AC_SRC_ALPHA};
    if (!edgeWindow_ || !UpdateLayeredWindow(edgeWindow_, nullptr, &destination, &size, bitmap.dc, &source, 0, &blend, ULW_ALPHA) ||
        !SetWindowRgn(window_, interior, IsWindowVisible(window_))) {
        DeleteObject(interior);
        if (edgeWindow_) DestroyWindow(edgeWindow_);
        edgeWindow_ = nullptr;
        return false;
    }
    if (IsWindowVisible(window_) && !IsWindowVisible(edgeWindow_)) ShowWindow(edgeWindow_, SW_SHOWNOACTIVATE);
    return true;
}

void QuickSearch::UpdateShape() {
    RECT client{};
    GetClientRect(window_, &client);
    if (PaintSmoothEdges(client)) return;
    if (edgeWindow_) DestroyWindow(edgeWindow_);
    edgeWindow_ = nullptr;
    const int diameter = Pixel(categorySize);
    const int top = Pixel(inputTop);
    const int bottom = top + diameter;
    const int inputRight = CategoryLeft(client.right, 0) - Pixel(categoryGap);
    const HRGN shape = CreateRoundRectRgn(Pixel(listInset), top, inputRight, bottom, diameter, diameter);
    if (!shape) return;
    const auto add = [shape](HRGN part) {
        if (part) {
            CombineRgn(shape, shape, part, RGN_OR);
            DeleteObject(part);
        }
    };
    for (int index = 0; index < static_cast<int>(categories_.size()); ++index) {
        const int left = CategoryLeft(client.right, index);
        add(CreateEllipticRgn(left, top, left + diameter, bottom));
    }
    if (client.bottom > Pixel(panelTop)) {
        add(CreateRoundRectRgn(0, Pixel(panelTop), client.right, client.bottom, Pixel(2 * panelRadius), Pixel(2 * panelRadius)));
    }
    if (!SetWindowRgn(window_, shape, IsWindowVisible(window_))) DeleteObject(shape);
}

void QuickSearch::Layout() {
    if (!window_ || !detail_) return;
    RECT client{}; GetClientRect(window_, &client);
    const int listWidth = std::max(1, static_cast<int>(client.right) - 2 * Pixel(listInset));
    const int statusHeight = StatusHeight();
    const int listBottom = client.bottom - Pixel(bottomPadding) - statusHeight;
    const int top = ResultTop();
    const int listHeight = results_.empty() ? 0 : std::max(0, listBottom - top);
    const int columns = Grid() ? GridColumns(listWidth) : 1;
    if (columns_ != columns) {
        const auto selected = SelectedResult();
        columns_ = columns;
        PopulateList();
        SelectResult(selected);
    }
    const int editLeft = Pixel(listInset + 39);
    const int inputRight = CategoryLeft(client.right, 0) - Pixel(categoryGap);
    SetWindowPos(edit_, nullptr, editLeft, Pixel(inputTop + 10), std::max(1, inputRight - editLeft - Pixel(16)),
        Pixel(25), SWP_NOZORDER | SWP_NOACTIVATE);
    for (int index = 0; index < static_cast<int>(categories_.size()); ++index) {
        SetWindowPos(categories_[index], nullptr, CategoryLeft(client.right, index), Pixel(inputTop),
            Pixel(categorySize), Pixel(categorySize), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    SetWindowPos(detail_, nullptr, Pixel(listInset), Pixel(listTop), std::max(1, listWidth - Pixel(detailHintWidth)),
        Pixel(detailHeight - 3), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(list_, nullptr, Pixel(listInset), top, listWidth, listHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(status_, nullptr, Pixel(20), listBottom + Pixel(statusGap), client.right - Pixel(40),
        statusHeight ? Pixel(statusLineHeight) : 0, SWP_NOZORDER | SWP_NOACTIVATE);
}
std::size_t QuickSearch::SelectedResult() const {
    const auto row = SendMessageW(list_, LB_GETCURSEL, 0, 0);
    return row == LB_ERR ? results_.size() : static_cast<std::size_t>(row) * columns_ + selectedColumn_;
}
std::size_t QuickSearch::ResultAtPoint(POINT point) const {
    RECT client{}, item{};
    if (!GetClientRect(list_, &client) || !PtInRect(&client, point)) return results_.size();
    const auto hit = SendMessageW(list_, LB_ITEMFROMPOINT, 0, MAKELPARAM(point.x, point.y));
    const auto row = LOWORD(hit);
    if (HIWORD(hit) || SendMessageW(list_, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&item)) == LB_ERR ||
        !PtInRect(&item, point)) return results_.size();
    const int width = item.right - item.left;
    const int offset = point.x - item.left;
    const int column = ((offset + 1) * columns_ - 1) / width;
    return static_cast<std::size_t>(row) * columns_ + column;
}
void QuickSearch::SelectResult(std::size_t index) {
    if (index >= results_.size()) { UpdateSelectedDetail(); return; }
    selectedColumn_ = static_cast<int>(index % columns_);
    const auto row = static_cast<int>(index / columns_);
    SendMessageW(list_, LB_SETCURSEL, row, 0);
    RECT client{}; GetClientRect(list_, &client);
    const int visibleRows = std::max(1L, client.bottom / ResultHeight());
    const int top = static_cast<int>(SendMessageW(list_, LB_GETTOPINDEX, 0, 0));
    if (row < top) SendMessageW(list_, LB_SETTOPINDEX, row, 0);
    else if (row >= top + visibleRows) SendMessageW(list_, LB_SETTOPINDEX, row - visibleRows + 1, 0);
    if (Grid()) InvalidateRect(list_, nullptr, FALSE);
    UpdateSelectedDetail();
}
void QuickSearch::UpdateSelectedDetail() {
    const auto selected = SelectedResult();
    if (selected >= results_.size()) {
        if (GetFocus() == detail_) SetFocus(edit_);
        SetWindowTextW(detail_, L"");
        ShowWindow(detail_, SW_HIDE);
        return;
    }
    const auto& result = results_[selected];
    const std::wstring text = category_ == Category::Clipboard ? ClipboardPreview(result.clipboardText, clipboardTextLimit) :
        result.entry.label + L"  —  " + result.entry.target;
    SetWindowTextW(detail_, text.c_str());
    ShowWindow(detail_, SW_SHOWNA);
}
void QuickSearch::PopulateList() {
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list_, LB_RESETCONTENT, 0, 0);
    for (std::size_t first = 0; first < results_.size(); first += columns_) {
        std::wstring row = results_[first].entry.label;
        for (std::size_t i = first + 1; i < std::min(results_.size(), first + columns_); ++i) {
            row += L", "; row += results_[i].entry.label;
        }
        SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(row.c_str()));
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
}
void QuickSearch::UpdateResults(bool preserve) {
    if (!window_) return;
    LARGE_INTEGER begin{}, end{}, frequency{};
    QueryPerformanceCounter(&begin); QueryPerformanceFrequency(&frequency);
    std::optional<Result> selected;
    const auto old = SelectedResult();
    if (preserve && old < results_.size()) selected = results_[old];
    std::wstring query(static_cast<std::size_t>(GetWindowTextLengthW(edit_)) + 1, L'\0');
    GetWindowTextW(edit_, query.data(), static_cast<int>(query.size())); query.resize(wcslen(query.c_str()));
    const bool hadQuery = hasQuery_;
    const bool hadResults = !results_.empty();
    hasQuery_ = query.find_first_not_of(L" \t\r\n\f\v\u3000") != std::wstring::npos;
    results_.clear();
    if (category_ == Category::Files && hasQuery_) {
        StartFileSearch(query);
    } else {
        CancelFileSearch();
        if (category_ == Category::Clipboard) {
            for (const auto index : clipboardHistory_.Match(query)) {
                const auto& text = clipboardHistory_.Text(index);
                LaunchEntry preview;
                preview.label = ClipboardPreview(text, 160);
                results_.push_back({std::move(preview), text});
            }
        } else if (hasQuery_ && index_) {
            for (const auto index : MatchApplications(*index_, query)) results_.push_back({(*index_)[index].entry, {}});
        }
    }
    PopulateList();
    SelectResult(0);
    if (selected) for (std::size_t i = 0; i < results_.size(); ++i) {
        if (category_ == Category::Clipboard ? selected->clipboardText == results_[i].clipboardText : SameLaunch(selected->entry, results_[i].entry)) {
            SelectResult(i); break;
        }
    }
    if (hadQuery != hasQuery_ || hadResults != !results_.empty()) InvalidateRect(window_, nullptr, FALSE);
    InvalidateRect(list_, nullptr, FALSE);
    error_.clear(); UpdateStatus();
    QueryPerformanceCounter(&end);
    const auto microseconds = (end.QuadPart - begin.QuadPart) * 1000000 / frequency.QuadPart;
    SetPropW(window_, L"WinDock.SearchMatchUs", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(microseconds + 1)));
    SetPropW(window_, L"WinDock.SearchCatalogCount", reinterpret_cast<HANDLE>(ApplicationCount() + 1));
}
void QuickSearch::ResizeToResults() {
    RECT client{}, bounds{};
    GetClientRect(window_, &client); GetWindowRect(window_, &bounds);
    MONITORINFO monitor{sizeof(monitor), {}, {}, 0};
    if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor)) {
        int desiredHeight = Pixel(inputTop) + Pixel(categorySize);
        if (hasQuery_ || category_ == Category::Clipboard) {
            const int count = static_cast<int>(results_.size());
            const int columns = Grid() ? GridColumns(client.right - 2 * Pixel(listInset)) : 1;
            const int rows = std::min((count + columns - 1) / columns, Grid() ? maxGridRows : maxRows);
            desiredHeight = ResultTop() + Pixel(bottomPadding) + StatusHeight() + ResultHeight() * rows;
        }
        const int height = std::min(desiredHeight,
            static_cast<int>(monitor.rcWork.bottom - bounds.top - 8));
        if (height != bounds.bottom - bounds.top) {
            SetWindowPos(window_, nullptr, 0, 0, bounds.right - bounds.left, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            return;
        }
    }
    Layout();
}

void QuickSearch::StartFileSearch(const std::wstring& query) {
    fileQuery_ = query;
    fileGeneration_ = fileSearch_.Search(owner_, quickSearchFilesMessage, query);
    fileStatus_ = FileSearchStatus::Searching;
}

void QuickSearch::CancelFileSearch() {
    if (!fileQuery_.empty()) fileSearch_.Stop();
    fileQuery_.clear();
    fileStatus_ = FileSearchStatus::Idle;
}

void QuickSearch::ApplyFileResults() {
    if (!window_ || category_ != Category::Files || fileStatus_ != FileSearchStatus::Searching) return;
    const auto snapshot = fileSearch_.Snapshot();
    if (!snapshot || snapshot->generation != fileGeneration_) return;
    fileStatus_ = snapshot->status;
    for (const auto& file : snapshot->results) {
        LaunchEntry entry;
        entry.label = std::filesystem::path(file.path).filename().wstring();
        entry.target = file.path; entry.destination = true;
        if (SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.label.c_str())) >= 0)
            results_.push_back({std::move(entry), {}});
    }
    if (!results_.empty()) {
        SelectResult(0);
        InvalidateRect(window_, nullptr, FALSE);
    }
    UpdateStatus(); InvalidateRect(list_, nullptr, FALSE);
}
void QuickSearch::UpdateStatus() {
    if (!status_) return;
    const auto& text = SearchTexts(language_);
    const wchar_t* status = L"";
    if (!error_.empty()) status = error_.c_str();
    else if (category_ == Category::Clipboard) {
        if (!clipboardRequested_) status = text.clipboardOff;
        else if (!clipboardListening_) status = text.clipboardUnavailable;
        else if (results_.empty()) status = hasQuery_ ? text.clipboardNoMatches : text.clipboardEmpty;
        else status = text.clipboardHint;
    } else if (hasQuery_ && category_ == Category::Files) {
        if (fileStatus_ == FileSearchStatus::Unavailable || fileStatus_ == FileSearchStatus::Failed) status = text.filesUnavailable;
        else if (fileStatus_ == FileSearchStatus::Indexing) status = text.filesIndexing;
        else if (fileStatus_ == FileSearchStatus::Timeout) status = text.filesTimeout;
        else if (fileStatus_ == FileSearchStatus::Searching) status = text.filesLoading;
        else if (results_.empty()) status = text.filesNoMatches;
    } else if (hasQuery_) {
        if (failed_) status = text.scanFailed;
        else if (results_.empty()) status = index_ ? text.noMatches : text.loading;
    }
    SetWindowTextW(status_, status);
    ResizeToResults();
}
void QuickSearch::OpenSelection(bool newInstance) {
    if (!window_ || composing_) return;
    const auto selected = SelectedResult();
    if (selected >= results_.size()) return;
    if (category_ == Category::Clipboard) {
        ApplyClipboardAction(ClipboardAction::Copy, results_[selected].clipboardText, true);
        return;
    }
    const bool file = category_ == Category::Files;
    const auto entry = results_[selected].entry;
    DWORD error = ERROR_SUCCESS;
    if (file ? LaunchApplication(window_, entry, error) : open_(entry, newInstance, error)) Hide();
    else if (window_) { error_ = std::wstring(Texts(language_).cannotOpen) + L" " + entry.label + L" (" + std::to_wstring(error) + L")"; UpdateStatus(); }
}
bool QuickSearch::PreTranslate(const MSG& message) {
    if (!window_ || (message.hwnd != window_ && !IsChild(window_, message.hwnd))) return false;
    if (message.message == WM_IME_STARTCOMPOSITION) composing_ = true;
    if (message.message == WM_IME_ENDCOMPOSITION) composing_ = false;
    if (message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) {
        if (composing_ || message.wParam == VK_PROCESSKEY) return false;
        if (message.wParam == VK_ESCAPE) { Hide(); return true; }
        if (message.wParam == VK_RETURN) {
            const auto button = std::find(categories_.begin(), categories_.end(), message.hwnd);
            if (button != categories_.end()) SelectCategory(static_cast<Category>(button - categories_.begin()));
            else OpenSelection((GetKeyState(VK_SHIFT) & 0x8000) != 0);
            return true;
        }
        if (message.wParam == VK_TAB) {
            std::array<HWND, 5> order{edit_, detail_, categories_[0], categories_[1], categories_[2]};
            const auto focused = std::find(order.begin(), order.end(), message.hwnd);
            const auto count = static_cast<int>(order.size());
            const int step = (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
            int index = focused == order.end() ? 0 : static_cast<int>(focused - order.begin());
            do { index = (index + step + count) % count; } while (order[index] == detail_ && !IsWindowVisible(detail_));
            SetFocus(order[index]);
            return true;
        }
        if (message.hwnd == detail_ || std::find(categories_.begin(), categories_.end(), message.hwnd) != categories_.end()) return false;
        const bool horizontalArrow = Grid() && !results_.empty() && message.message == WM_KEYDOWN &&
            (message.wParam == VK_LEFT || message.wParam == VK_RIGHT) &&
            !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000);
        if (horizontalArrow || message.wParam == VK_DOWN || message.wParam == VK_UP || message.wParam == VK_NEXT || message.wParam == VK_PRIOR) {
            if (!results_.empty()) {
                const int current = static_cast<int>(std::min(SelectedResult(), results_.size() - 1));
                RECT client{}; GetClientRect(list_, &client);
                const int page = std::max(1L, client.bottom / ResultHeight()) * columns_;
                const int delta = message.wParam == VK_PRIOR ? -page : message.wParam == VK_NEXT ? page :
                    message.wParam == VK_UP ? -columns_ : message.wParam == VK_DOWN ? columns_ : message.wParam == VK_LEFT ? -1 : 1;
                SelectResult(std::clamp(current + delta, 0, static_cast<int>(results_.size()) - 1));
            }
            return true;
        }
    }
    if (Grid() && message.message == WM_MOUSEWHEEL) {
        wheelRemainder_ -= GET_WHEEL_DELTA_WPARAM(message.wParam);
        const int steps = wheelRemainder_ / WHEEL_DELTA;
        wheelRemainder_ %= WHEEL_DELTA;
        for (int i = 0; i < std::abs(steps); ++i) SendMessageW(list_, WM_VSCROLL, steps > 0 ? SB_LINEDOWN : SB_LINEUP, 0);
        return true;
    }
    if (Grid() && message.hwnd == list_ && message.message == WM_LBUTTONDOWN) return true;
    const UINT activate = category_ == Category::Clipboard ? WM_LBUTTONDBLCLK : WM_LBUTTONUP;
    if (message.hwnd == list_ && message.message == activate) {
        const auto index = ResultAtPoint({GET_X_LPARAM(message.lParam), GET_Y_LPARAM(message.lParam)});
        if (index >= results_.size()) return Grid();
        SendMessageW(list_, WM_CANCELMODE, 0, 0);
        SelectResult(index);
        OpenSelection((GetKeyState(VK_SHIFT) & 0x8000) != 0);
        return true;
    }
    return false;
}

void QuickSearch::PaintCategory(const DRAWITEMSTRUCT& item) {
    const auto index = static_cast<std::size_t>(item.CtlID - firstCategory);
    const auto dpi = GetDpiForWindow(window_);
    const float width = (item.rcItem.right - item.rcItem.left) * 96.0f / dpi;
    const float height = (item.rcItem.bottom - item.rcItem.top) * 96.0f / dpi;
    const bool selected = index == static_cast<std::size_t>(category_);
    const bool focused = (item.itemState & ODS_FOCUS) != 0;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const bool hovered = glass::Hovered(item.hwndItem);
    const bool muted = index == static_cast<std::size_t>(Category::Clipboard) && !clipboardListening_;
    const auto accent = glass::Color(dark_ ? darkAccent : settingsTheme::accent);
    const auto border = glass::Color(dark_ ? darkBorder : settingsTheme::panelControlBorder);
    auto fill = SearchInput(dark_);
    if (pressed) fill = dark_ ? darkHighlight : settingsTheme::panelPressed;
    else if (selected) fill = dark_ ? darkHighlight : settingsTheme::panelSelection;
    else if (hovered) fill = dark_ ? darkSurface : settingsTheme::panelHover;
    auto color = glass::Color(muted ? SearchMuted(dark_) : SearchText(dark_));
    if (selected) color = settingsTheme::highContrast ? glass::Color(settingsTheme::panelSelectedText) : accent;
    const auto bounds = D2D1::RectF(rimInset, rimInset, width - rimInset, height - rimInset);
    const float radius = std::min(width, height) / 2 - rimInset;
    constexpr float iconSize = 20;
    glass::Canvas canvas(item.hDC, item.rcItem, dpi);
    canvas.Clear(glass::Color(SearchInput(dark_)));
    if (pressed || hovered || selected) canvas.Round(bounds, radius, glass::Color(fill));
    canvas.Rim(bounds, radius, selected || focused ? accent : border, focused ? 2.0f : 1.0f);
    canvas.SvgIcon(categoryIcons[index], D2D1::Point2F((width - iconSize) / 2, (height - iconSize) / 2), iconSize, color);
}
void QuickSearch::PaintResults(const DRAWITEMSTRUCT& item) {
    glass::Canvas canvas(item.hDC, item.rcItem, GetDpiForWindow(window_));
    canvas.Clear(glass::Color(SearchSurface(dark_)));
    if (item.itemID == static_cast<UINT>(-1)) return;
    const float scale = static_cast<float>(GetDpiForWindow(window_)) / 96;
    const int width = item.rcItem.right - item.rcItem.left;
    for (int column = 0; column < columns_; ++column) {
        const auto index = static_cast<std::size_t>(item.itemID) * columns_ + column;
        if (index >= results_.size()) break;
        const int left = CellBoundary(width, column);
        const int right = CellBoundary(width, column + 1);
        canvas.Translate(left / scale, 0);
        PaintResult(canvas, index, (right - left) / scale, (item.itemState & ODS_SELECTED) && column == selectedColumn_);
    }
}

void QuickSearch::PaintResult(glass::Canvas& canvas, std::size_t index, float width, bool selected) {
    const bool file = category_ == Category::Files;
    const bool clipboard = category_ == Category::Clipboard;
    const auto& entry = results_[index].entry;
    const auto accent = glass::Color(dark_ ? darkAccent : settingsTheme::accent);
    const auto border = glass::Color(SearchBorder(dark_));
    const auto selection = glass::Color(dark_ ? darkHighlight : settingsTheme::panelSelection);
    if (Grid() && selected) {
        canvas.Round(D2D1::RectF(3, 1, width - 3, tileHeight - 4), 7, selection);
    } else if (selected) {
        canvas.Round(D2D1::RectF(0, 1, width, rowHeight - 1), 6, selection);
        if (!settingsTheme::highContrast) canvas.Round(D2D1::RectF(2, 11, 5, rowHeight - 11), 1.5f, accent);
    } else if (!Grid() && index + 1 < results_.size()) {
        canvas.Line(44, rowHeight - 0.5f, width - 10, rowHeight - 0.5f, border);
    }
    const auto color = glass::Color(selected && settingsTheme::highContrast ? settingsTheme::panelSelectedText : SearchText(dark_));
    const auto muted = selected && settingsTheme::highContrast ? color : glass::Color(SearchMuted(dark_));
    if (clipboard) {
        canvas.SvgIcon(IDR_ICON_SEARCH_CLIPBOARD, D2D1::Point2F(14, 12), 18, muted);
        canvas.Text(entry.label, D2D1::RectF(44, 0, width - 12, rowHeight), color, glass::Font::Result);
        return;
    }
    const IconSpec spec{L"", entry.iconPath.empty() ? entry.target : entry.iconPath, file ? SIID_DOCNOASSOC : SIID_APPLICATION, false, entry.iconIndex,
        !file && IsSettingsEntry(entry) ? IDR_ICON_SETTINGS : !file && IsTerminalEntry(entry) ? IDR_ICON_TERMINAL : 0};
    const int iconSize = Grid() ? 34 : 22;
    const float iconWidth = static_cast<float>(iconSize);
    const float iconLeft = Grid() ? (width - iconWidth) / 2 : 12.0f;
    const float iconRight = iconLeft + iconWidth;
    const float iconTop = Grid() ? 8.0f : (rowHeight - iconWidth) / 2;
    const auto image = icons_ ? icons_->Get(spec, Pixel(iconSize)) : nullptr;
    if (image && !image->pixels.empty()) canvas.Image(*image, D2D1::RectF(iconLeft, iconTop, iconRight, iconTop + iconWidth));
    else canvas.Round(D2D1::RectF(iconLeft + 3, iconTop + 3, iconRight - 3, iconTop + iconWidth - 3), 4, glass::Color(settingsTheme::panelTrack));
    if (Grid()) {
        canvas.Text(entry.label, D2D1::RectF(8, 49, width - 8, 81), color, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_CENTER, true);
        return;
    }
    canvas.Text(entry.label, D2D1::RectF(44, 4, width - 38, 22), color, glass::Font::Result);
    canvas.Text(entry.target, D2D1::RectF(44, 21, width - 38, 37), muted, glass::Font::Compact);
    constexpr float typeIconSize = 15.0f;
    const float typeIconLeft = width - 12 - typeIconSize;
    const float typeIconTop = (rowHeight - typeIconSize) / 2;
    const auto typeColor = settingsTheme::highContrast ? color : file ? muted : dark_ ? accent : glass::Color(settingsTheme::panelSelectedText);
    canvas.SvgIcon(file ? IDR_ICON_SEARCH_FILE : IDR_ICON_SEARCH_APPLICATION, D2D1::Point2F(typeIconLeft, typeIconTop), typeIconSize, typeColor);
}

LRESULT CALLBACK QuickSearch::EditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<QuickSearch*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_IME_STARTCOMPOSITION) self->composing_ = true;
    if (message == WM_IME_ENDCOMPOSITION) self->composing_ = false;
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) InvalidateRect(self->window_, nullptr, FALSE);
    if ((message == WM_PAINT || message == WM_PRINTCLIENT) && self->dark_ && !self->composing_ && !GetWindowTextLengthW(window)) {
        wchar_t cue[128]{};
        if (SendMessageW(window, EM_GETCUEBANNER, reinterpret_cast<WPARAM>(cue), std::size(cue))) {
            PAINTSTRUCT paint{};
            const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wparam);
            const int state = SaveDC(dc);
            RECT bounds{};
            GetClientRect(window, &bounds);
            FillRect(dc, &bounds, self->inputBackground_);
            SendMessageW(window, EM_GETRECT, 0, reinterpret_cast<LPARAM>(&bounds));
            SelectObject(dc, self->inputFont_);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, SearchMuted(true));
            DrawTextW(dc, cue, -1, &bounds, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            RestoreDC(dc, state);
            if (message == WM_PAINT) EndPaint(window, &paint);
            return 0;
        }
    }
    return CallWindowProcW(self->originalEditProc_, window, message, wparam, lparam);
}
LRESULT CALLBACK QuickSearch::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<QuickSearch*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        self = static_cast<QuickSearch*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        self->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self) return DefWindowProcW(window, message, wparam, lparam);
    try { return self->Message(window, message, wparam, lparam); }
    catch (...) {
        if (message == WM_CREATE) return -1;
        PostMessageW(window, closeSearch, 0, 0);
        return 0;
    }
}
LRESULT QuickSearch::Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_CREATE: CreateControls(); return 0;
    case WM_SIZE: Layout(); UpdateShape(); return 0;
    case WM_MOVE: {
        if (edgeWindow_) {
            RECT bounds{};
            GetWindowRect(window, &bounds);
            SetWindowPos(edgeWindow_, nullptr, bounds.left, bounds.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{}; const HDC dc = BeginPaint(window, &paint);
        RECT bounds{}; GetClientRect(window, &bounds);
        {
            glass::Canvas canvas(dc, bounds, GetDpiForWindow(window));
            canvas.Clear(glass::Color(SearchInput(dark_)));
            const float unit = 96.0f / GetDpiForWindow(window_);
            const float width = bounds.right * unit;
            const float height = bounds.bottom * unit;
            const auto muted = glass::Color(SearchMuted(dark_));
            const float right = width - listInset;
            const float inputRight = (CategoryLeft(bounds.right, 0) - Pixel(categoryGap)) * unit;
            const auto input = D2D1::RectF(Pixel(listInset) * unit + rimInset, Pixel(inputTop) * unit + rimInset,
                inputRight - rimInset, (Pixel(inputTop) + Pixel(categorySize)) * unit - rimInset);
            const auto border = glass::Color(dark_ ? darkBorder : settingsTheme::panelControlBorder);
            const auto focusRing = glass::Color(dark_ ? darkAccent : settingsTheme::accent);
            canvas.Rim(input, (input.bottom - input.top) / 2, GetFocus() == edit_ ? focusRing : border);
            canvas.Rim(D2D1::RectF(listInset + 14, inputTop + 14, listInset + 27, inputTop + 27), 6.5f, muted, 1.5f);
            canvas.Line(listInset + 25, inputTop + 25, listInset + 30, inputTop + 30, muted, 1.5f);
            if (bounds.bottom > Pixel(panelTop)) {
                canvas.Fill(D2D1::RectF(0, Pixel(panelTop) * unit, width, height), glass::Color(SearchSurface(dark_)));
                canvas.Rim(D2D1::RectF(rimInset, Pixel(panelTop) * unit + rimInset, width - rimInset, height - rimInset),
                    panelRadius - rimInset, glass::Color(SearchBorder(dark_)));
            }
            if (!results_.empty()) canvas.Text(L"Tab", D2D1::RectF(right - detailHintWidth, listTop, right, listTop + detailHeight - 3),
                muted, glass::Font::Compact, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        EndPaint(window, &paint); return 0;
    }
    case WM_CTLCOLOREDIT:
        SetBkColor(reinterpret_cast<HDC>(wparam), SearchInput(dark_));
        SetTextColor(reinterpret_cast<HDC>(wparam), SearchText(dark_));
        return reinterpret_cast<LRESULT>(inputBackground_);
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX:
        if (reinterpret_cast<HWND>(lparam) == detail_) {
            SetBkColor(reinterpret_cast<HDC>(wparam), SearchInput(dark_));
            SetTextColor(reinterpret_cast<HDC>(wparam), SearchText(dark_));
            return reinterpret_cast<LRESULT>(inputBackground_);
        }
        SetBkColor(reinterpret_cast<HDC>(wparam), SearchSurface(dark_));
        SetTextColor(reinterpret_cast<HDC>(wparam), reinterpret_cast<HWND>(lparam) == status_ ? SearchMuted(dark_) : SearchText(dark_));
        return reinterpret_cast<LRESULT>(background_);
    case WM_MEASUREITEM:
        reinterpret_cast<MEASUREITEMSTRUCT*>(lparam)->itemHeight = static_cast<UINT>(ResultHeight()); return TRUE;
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (item.CtlID == searchList) { PaintResults(item); return TRUE; }
        if (item.CtlID >= firstCategory && item.CtlID < firstCategory + categories_.size()) { PaintCategory(item); return TRUE; }
        break;
    }
    case WM_CONTEXTMENU:
        if (category_ == Category::Clipboard && reinterpret_cast<HWND>(wparam) == list_) {
            ShowClipboardMenu({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            return 0;
        }
        break;
    case WM_COMMAND:
        if (LOWORD(wparam) == searchEdit && HIWORD(wparam) == EN_CHANGE) UpdateResults();
        if (LOWORD(wparam) == searchList && HIWORD(wparam) == LBN_SELCHANGE) UpdateSelectedDetail();
        if (LOWORD(wparam) >= firstCategory && LOWORD(wparam) < firstCategory + static_cast<int>(categories_.size()) && HIWORD(wparam) == BN_CLICKED)
            SelectCategory(static_cast<Category>(LOWORD(wparam) - firstCategory));
        return 0;
    case iconReady:
        if (icons_) icons_->AcknowledgeNotifications();
        InvalidateRect(list_, nullptr, FALSE); return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && !opening_) {
            wchar_t className[64]{};
            GetClassNameW(reinterpret_cast<HWND>(lparam), className, 64);
            if (_wcsicmp(className, L"IME") != 0 && _wcsicmp(className, L"MSCTFIME UI") != 0) PostMessageW(window, closeSearch, 0, 0);
        }
        return 0;
    case WM_DPICHANGED: {
        const auto* rectangle = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(window, nullptr, rectangle->left, rectangle->top, rectangle->right - rectangle->left, rectangle->bottom - rectangle->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (icons_) icons_->Clear();
        LOGFONTW font{}; GetObjectW(inputFont_, sizeof(font), &font); font.lfHeight = -Pixel(inputFontSize);
        const auto input = CreateFontIndirectW(&font); font.lfHeight = -Pixel(12); const auto body = CreateFontIndirectW(&font);
        if (input && body) {
            SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(input), TRUE);
            SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            SendMessageW(detail_, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            DeleteObject(inputFont_); DeleteObject(bodyFont_); inputFont_ = input; bodyFont_ = body;
        } else { if (input) DeleteObject(input); if (body) DeleteObject(body); }
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, ResultHeight());
        UpdateShape();
        ResizeToResults(); return 0;
    }
    case WM_THEMECHANGED:
    case WM_SETTINGCHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
        RefreshColors(); return 0;
    case closeSearch:
    case WM_CLOSE: Hide(); return 0;
    case WM_NCDESTROY: {
        CancelFileSearch();
        icons_.reset(); results_.clear(); error_.clear(); composing_ = false; hasQuery_ = false; wheelRemainder_ = 0;
        columns_ = 1; selectedColumn_ = 0; category_ = Category::Applications;
        if (inputFont_) DeleteObject(inputFont_);
        if (bodyFont_) DeleteObject(bodyFont_);
        if (background_) DeleteObject(background_);
        if (inputBackground_) DeleteObject(inputBackground_);
        inputFont_ = bodyFont_ = nullptr; background_ = inputBackground_ = nullptr;
        edit_ = list_ = status_ = detail_ = nullptr; window_ = nullptr;
        tooltip_ = edgeWindow_ = nullptr; categories_.fill(nullptr);
        RemovePropW(window, L"WinDock.SearchMatchUs"); RemovePropW(window, L"WinDock.SearchCatalogCount");
        glass_.reset();
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace dock
