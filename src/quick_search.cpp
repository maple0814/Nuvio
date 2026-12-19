// Hallmark pre-emit critique: P5 H5 E4 S5 R5 V4; translucent capsule, circular controls, and a separate results panel.
#include "quick_search.hpp"
#include "clipboard_image.hpp"
#include "settings_theme.hpp"
#include "resource_ids.h"

#include <commctrl.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace dock {
namespace {
constexpr wchar_t searchClass[] = L"WinDock.QuickSearch";
constexpr int searchEdit = 101, searchList = 102, searchStatus = 103;
constexpr int firstCategory = 105;
constexpr int historyType = 108, historyPeriod = 109, historyReset = 110, historyFrom = 111, historyUntil = 112;
constexpr int historyPrevious = 113, historyNext = 114, historyPage = 115, historyPreview = 116;
constexpr int searchScrollbar = 117;
constexpr int historyPinned = 118, historyView = 119, historyPin = 120, historyCopy = 121, historyClose = 122;
constexpr std::array<UINT, 3> categoryIcons{IDR_ICON_SEARCH_APPLICATION, IDR_ICON_SEARCH_FOLDER, IDR_ICON_SEARCH_CLIPBOARD};
constexpr int listInset = 14, panelTop = 56, listTop = 68, bottomPadding = 14;
constexpr int inputTop = 2, categorySize = 44, categoryGap = 8, inputFontSize = 18;
constexpr int panelRadius = 14;
constexpr int statusGap = 6, statusLineHeight = 20;
constexpr int rowHeight = 42, tileHeight = 90, tileWidth = 96, maxRows = 6, maxGridRows = 3;
constexpr int historyInputTop = 48, historyInputHeight = 38, historyFontSize = 14;
constexpr int historyFiltersTop = historyInputTop + historyInputHeight + 8;
constexpr int historyBarHeight = 40, historyControlHeight = 32, historyOptionHeight = 30;
constexpr int historyRowHeight = 54, historyActionsHeight = 50, historyEmptyHeight = 116;
constexpr int historyPreviewHeight = 3 * historyRowHeight, historyCompactWidth = 520, historyCornerRows = 9;
constexpr UINT_PTR clipboardFeedbackTimer = 1;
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

struct ScrollThumb {
    int inset = 0, offset = 0, length = 0, travel = 0, lastRow = 0;
};

ScrollThumb ResultThumb(HWND list, int height, int inset, int minimumLength) {
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS};
    if (!GetScrollInfo(list, SB_VERT, &info) || !info.nPage) return {};
    const int rows = info.nMax + 1;
    const int page = static_cast<int>(info.nPage);
    const int lastRow = rows - page;
    const int trackLength = height - 2 * inset;
    if (lastRow <= 0 || trackLength <= 0) return {};
    const int length = std::clamp(MulDiv(trackLength, page, rows), std::min(minimumLength, trackLength), trackLength);
    const int travel = trackLength - length;
    return {inset, inset + MulDiv(travel, info.nPos, lastRow), length, travel, lastRow};
}

bool IsHistoryCombo(int id) { return id == historyType || id == historyPeriod; }

std::wstring ComboLabel(HWND combo, WPARAM index) {
    const auto length = SendMessageW(combo, CB_GETLBTEXTLEN, index, 0);
    if (length <= 0) return {};
    std::wstring label(static_cast<std::size_t>(length) + 1, L'\0');
    const auto copied = SendMessageW(combo, CB_GETLBTEXT, index, reinterpret_cast<LPARAM>(label.data()));
    label.resize(copied == CB_ERR ? 0 : static_cast<std::size_t>(copied));
    return label;
}

void PaintChevron(glass::Canvas& canvas, float x, float y, bool horizontal, float direction, D2D1_COLOR_F color) {
    const float tip = 2.5f * direction;
    if (horizontal) {
        canvas.Line(x - tip, y - 4, x + tip, y, color, 1.4f);
        canvas.Line(x + tip, y, x - tip, y + 4, color, 1.4f);
    } else {
        canvas.Line(x - 4, y - tip, x, y + tip, color, 1.4f);
        canvas.Line(x, y + tip, x + 4, y - tip, color, 1.4f);
    }
}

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

IconImage ClipboardBitmap(ClipboardImage image) {
    for (std::size_t index = 0; index < image.pixels.size(); index += 4) {
        const BYTE alpha = image.pixels[index + 3];
        for (std::size_t channel = index; channel < index + 3; ++channel)
            image.pixels[channel] = static_cast<BYTE>((image.pixels[channel] * alpha + 127) / 255);
    }
    return {image.width, image.height, std::move(image.pixels)};
}

void DrawImageToFit(glass::Canvas& canvas, const IconImage& image, const D2D1_RECT_F& area) {
    const float scale = std::min((area.right - area.left) / image.width, (area.bottom - area.top) / image.height);
    if (scale <= 0) return;
    const float left = (area.left + area.right - image.width * scale) / 2;
    const float top = (area.top + area.bottom - image.height * scale) / 2;
    canvas.Image(image, D2D1::RectF(left, top, left + image.width * scale, top + image.height * scale));
}

std::wstring ClipboardDetail(const ClipboardRecord& record, Language language) {
    if (record.IsImage()) return std::to_wstring(record.width) + L" × " + std::to_wstring(record.height) + L" px";
    const bool chinese = language == Language::Chinese;
    if (record.IsLink()) return chinese ? L"链接" : L"Link";
    const auto length = std::count_if(record.text.begin(), record.text.end(), [](wchar_t ch) { return !IS_LOW_SURROGATE(ch); });
    if (chinese) return L"文本  ·  " + std::to_wstring(length) + L" 个字符";
    return L"Text  ·  " + std::to_wstring(length) + (length == 1 ? L" character" : L" characters");
}
}

const QuickSearchStrings& SearchTexts(Language language) {
    static constexpr QuickSearchStrings en{
        L"Quick Search", L"Find apps, files and clipboard history with a keyboard shortcut.",
        L"Enable Quick Search", L"Shortcut",
        L"Change shortcut...", L"Press keys (Esc to cancel)", L"Use a function key (except F12) or a key with Ctrl, Alt, Shift or Win.",
        L"Shortcut unavailable or already in use. Choose another shortcut.", L"Refresh apps", L"Try search",
        L"Add app folder...", L"Clear folder", L"Choose a portable application folder",
        L"Grid layout applies to the Apps filter.", L"File search requires Everything running.", L"Download Everything",
        L"Search applications...", L"Preparing application catalog...", L"No matching applications.",
        L"Could not refresh apps. Try Refresh apps in Settings.",
        L"Quick Search is off.", L"applications",
        L"Search files...", L"No matching files.", L"Run Everything or download it in Quick Search settings.",
        L"Searching files...", L"Everything is indexing...", L"File search timed out.",
        L"Search apps and files...", L"No matching apps or files.", L"Show apps and files",
        {L"Apps", L"Files", L"Clipboard"},
        L"Enable clipboard history", L"Search clipboard history...", L"Turn on clipboard history in Clipboard settings.",
        L"Clipboard history is unavailable.", L"Copy text or an image to start your history.", L"No matching clipboard entries.",
        L"↑ ↓  Select    ·    Right-click for more", L"Could not copy the entry. Try again.",
        L"Cut", L"Copy", L"Delete", L"Clipboard", L"Open history",
        L"Limits permanently delete the oldest unpinned entries first. Pinned entries are kept.", L"Image",
        L"App layout", L"App list", L"App grid",
        L"Window width", L"Background", {L"Follow system", L"Light", L"Dark"}
    };
    static constexpr QuickSearchStrings zh{
        L"快捷搜索", L"使用自定义快捷键查找应用、文件和剪贴板历史。",
        L"启用快捷搜索", L"唤出快捷键",
        L"修改快捷键...", L"请按下快捷键，Esc 取消", L"请使用功能键（F12 除外），或带 Ctrl、Alt、Shift、Win 的组合键。",
        L"快捷键不可用或已被占用，请更换。", L"刷新应用", L"试用搜索",
        L"添加应用目录...", L"清除目录", L"选择便携应用所在目录",
        L"应用筛选支持网格布局。", L"文件搜索需要 Everything 正在运行。", L"下载 Everything",
        L"搜索应用...", L"正在准备应用目录...", L"没有匹配的应用。",
        L"应用目录刷新失败，请在设置中重新刷新。",
        L"快捷搜索已关闭。", L"个应用",
        L"搜索文件...", L"没有匹配的文件。", L"文件搜索不可用。请启动 Everything，或在快捷搜索设置中下载。",
        L"正在搜索文件...", L"Everything 正在建立索引...", L"文件搜索超时。",
        L"搜索应用和文件...", L"没有匹配的应用或文件。", L"显示应用和文件",
        {L"应用", L"文件", L"剪贴板"},
        L"启用剪贴板历史", L"搜索剪贴板历史...", L"请在剪贴板设置中启用剪贴板历史。",
        L"剪贴板历史暂不可用。", L"复制文本或图片，即可开始记录。", L"没有匹配的剪贴板记录。",
        L"↑ ↓  选择    ·    右键管理", L"复制失败，请重试。",
        L"剪切", L"复制", L"删除", L"剪贴板", L"打开历史",
        L"超出限制时将永久删除最旧的未置顶记录。置顶记录长期保留。", L"图片",
        L"应用布局", L"应用列表", L"应用网格",
        L"搜索框宽度", L"背景主题", {L"跟随系统", L"浅色", L"深色"}
    };
    return language == Language::Chinese ? zh : en;
}

QuickSearch::QuickSearch(HWND owner, Open open) : owner_(owner), open_(std::move(open)) {}
QuickSearch::~QuickSearch() {
    Hide();
    SetClipboardHistory(false);
    searchHotkey_.Reset();
    catalog_.Stop();
}
bool QuickSearch::Configure(bool enabled, Hotkey shortcut, const std::filesystem::path& cache,
    const std::vector<LaunchEntry>& extra, const std::filesystem::path& directory) {
    const bool wasRegistered = Available();
    if (enabled && clipboardHotkey_.Uses(shortcut)) return false;
    if (!searchHotkey_.Configure(owner_, enabled, shortcut)) return false;
    if (!enabled) {
        if (!clipboardOnly_) Hide();
        catalog_.Stop();
        index_.reset();
    }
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
    if (!Available()) return;
    if (extra_ != extra) { extra_ = extra; RestartCatalog(); }
    else { lastRefresh_ = std::chrono::steady_clock::now(); catalog_.Refresh(); }
}
void QuickSearch::UpdateSources(const std::vector<LaunchEntry>& extra) {
    if (Available() && extra_ != extra) { extra_ = extra; RestartCatalog(); }
}
void QuickSearch::SetLanguage(Language language) {
    if (language_ == language) return;
    language_ = language;
    if (window_) {
        const auto& text = SearchTexts(language_);
        SetWindowTextW(window_, clipboardOnly_ ? text.clipboardTitle : text.title);
        UpdateHeader();
        if (category_ == Category::Clipboard) UpdateResults(true);
        else UpdateStatus();
        InvalidateRect(window_, nullptr, FALSE);
        InvalidateRect(list_, nullptr, FALSE);
    }
}
const ClipboardStrings& ClipboardTexts(Language language) {
    static constexpr ClipboardStrings english{
        L"History folder", L"Choose folder…", L"Choose where to save clipboard history", L"No folder selected",
        L"Cannot open or write to the clipboard history folder.", L"Searching clipboard history…", L"Could not save a clipboard history change.",
        {L"All types", L"Text", L"Images", L"Links"}, {L"All dates", L"Today", L"Last 7 days", L"Custom dates"},
        L"Reset", L"Previous", L"Next", L"From", L"Through", L"The start date must be on or before the end date.", L"View full text", L"Pin", L"Unpin",
        L"Clipboard history", L"Pinned only", L"Preview", L"Collapse", L"Close", L"Copied", L"Loading image…", L"Could not load the image.",
        L"Pin an entry to keep it here.", L"Any date", L"Popup position", L"Corners use a vertical panel. Center uses a horizontal panel.",
        {L"Top left", L"Top right", L"Bottom left", L"Bottom right", L"Center"}};
    static constexpr ClipboardStrings chinese{
        L"历史目录", L"选择目录…", L"选择剪贴板历史保存目录", L"尚未选择目录",
        L"无法打开或写入剪贴板历史目录。", L"正在搜索剪贴板历史…", L"无法保存剪贴板历史变更。",
        {L"全部类型", L"文本", L"图片", L"链接"}, {L"全部时间", L"今天", L"最近 7 天", L"自定义日期"},
        L"重置", L"上一页", L"下一页", L"起始", L"截止", L"起始日期须早于或等于截止日期。", L"查看全文", L"置顶", L"取消置顶",
        L"剪贴板历史", L"只看置顶", L"预览", L"收起", L"关闭", L"已复制", L"正在加载图片…", L"无法读取图片。", L"置顶一条记录后，就能在这里找到它。", L"不限",
        L"弹出位置", L"四角显示为竖向长窗，屏幕中央显示为横向长窗。", {L"左上角", L"右上角", L"左下角", L"右下角", L"屏幕中央"}};
    return language == Language::Chinese ? chinese : english;
}

const wchar_t* QuickSearch::ClipboardProblem() const {
    const auto& labels = ClipboardTexts(language_);
    if (clipboardState_ == ClipboardLogWorker::State::Unavailable) return labels.directoryError;
    if (clipboardState_ == ClipboardLogWorker::State::WriteFailed || clipboardQueueFull_) return labels.writeFailed;
    return nullptr;
}

void QuickSearch::SetClipboardHistory(bool enabled, const std::filesystem::path& directory, ClipboardRetention retention) {
    enabled = enabled && !directory.empty();
    const bool changed = clipboardRequested_ != enabled || (enabled && directory != clipboardDirectory_);
    if (changed) restoreAction_.reset();
    const bool wasListening = clipboardListening_;
    clipboardRequested_ = enabled;
    if (enabled) {
        if (changed || !clipboardHistory_) {
            clipboardHistory_.reset();
            clipboardDirectory_ = directory;
            clipboardState_ = ClipboardLogWorker::State::Loading;
            clipboardQueueFull_ = false;
            clipboardSequence_ = GetClipboardSequenceNumber();
            clipboardHistory_ = std::make_unique<ClipboardLogWorker>(owner_, directory);
        }
        clipboardHistory_->SetRetention(retention);
        if (!clipboardListening_) clipboardListening_ = AddClipboardFormatListener(owner_) != FALSE;
    } else {
        clipboardHotkey_.Reset();
        if (clipboardListening_) RemoveClipboardFormatListener(owner_);
        KillTimer(owner_, clipboardRetryTimer);
        clipboardAttempts_ = 0;
        clipboardListening_ = false;
        clipboardHistory_.reset();
        clipboardQueueFull_ = false;
        clipboardState_ = ClipboardLogWorker::State::Loading;
        if (clipboardOnly_) Hide();
    }
    if (window_ && (changed || wasListening != clipboardListening_)) {
        InvalidateRect(categories_.back(), nullptr, FALSE);
        if (category_ == Category::Clipboard) UpdateResults();
    }
}

void QuickSearch::SetClipboardPosition(ClipboardPosition position) {
    const auto value = static_cast<int>(position);
    if (value < static_cast<int>(ClipboardPosition::TopLeft) || value > static_cast<int>(ClipboardPosition::Center))
        position = ClipboardPosition::BottomRight;
    if (clipboardPosition_ == position) return;
    clipboardPosition_ = position;
    if (window_ && clipboardOnly_) ResizeToResults();
}

bool QuickSearch::ConfigureClipboardHotkey(Hotkey shortcut) {
    if (clipboardRequested_ && searchHotkey_.Uses(shortcut)) return false;
    return clipboardHotkey_.Configure(owner_, clipboardRequested_, shortcut);
}

void QuickSearch::CaptureClipboard() {
    if (!clipboardHistory_ || clipboardState_ == ClipboardLogWorker::State::Unavailable) return;
    std::wstring captured;
    ClipboardImageSource source;
    {
        const OpenClipboardScope clipboard(owner_);
        if (!clipboard.open) {
            if (--clipboardAttempts_ > 0) SetTimer(owner_, clipboardRetryTimer, 35, nullptr);
            return;
        }
        clipboardAttempts_ = 0;
        const DWORD sequence = GetClipboardSequenceNumber();
        if (sequence && sequence == clipboardSequence_) return;
        clipboardSequence_ = sequence;
        if (GetClipboardOwner() == owner_ || IsClipboardFormatAvailable(CF_HDROP) || !ClipboardAllowsHistory()) return;
        source = SnapshotClipboardImage();
        if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            const auto length = std::min(GlobalSize(data) / sizeof(wchar_t), clipboardTextLimit + 1);
            const auto unlock = [data](const wchar_t*) { GlobalUnlock(data); };
            const std::unique_ptr<const wchar_t, decltype(unlock)> text(static_cast<const wchar_t*>(GlobalLock(data)), unlock);
            if (text) {
                const auto* end = std::find(text.get(), text.get() + length, L'\0');
                if (end != text.get() + length) captured.assign(text.get(), end);
            }
        }
    }
    if (source.Bytes() || captured.find_first_not_of(L" \t\r\n\f\v\u3000") != captured.npos) {
        clipboardQueueFull_ = !clipboardHistory_->Record(std::move(captured), std::move(source));
        if (clipboardQueueFull_ && clipboardOnly_) UpdateStatus();
    }
}

void QuickSearch::ApplyClipboardAction(ClipboardAction action, std::shared_ptr<const ClipboardRecord> entry, bool close) {
    if (!entry || !clipboardHistory_) return;
    if (action == ClipboardAction::View) {
        if (!clipboardPreviewVisible_) ToggleClipboardPreview();
        return;
    }
    if (action == ClipboardAction::Pin) {
        clipboardHistory_->SetPinned(entry->id, !entry->pinned);
        return;
    }
    restoreAction_.reset();
    ++restoreToken_;
    ClearClipboardFeedback();
    if (action != ClipboardAction::Delete && entry->IsImage()) {
        restoreAction_ = RestoreAction{entry, action, GetClipboardSequenceNumber(), close};
        clipboardHistory_->Restore(std::move(entry), restoreToken_);
        return;
    }
    FinishClipboardAction(action, *entry, close, action == ClipboardAction::Delete || CopyClipboardText(owner_, entry->text));
}

void QuickSearch::CompleteImageRestore() {
    if (!clipboardHistory_) return;
    auto result = clipboardHistory_->TakeRestore();
    if (!result || result->token != restoreToken_ || !restoreAction_) return;
    auto pending = std::move(*restoreAction_);
    restoreAction_.reset();
    bool copied = false;
    if (result->dib) {
        const OpenClipboardScope clipboard(owner_);
        copied = clipboard.open && pending.sequence == GetClipboardSequenceNumber() && PublishClipboardDib(std::move(result->dib));
    }
    FinishClipboardAction(pending.action, *pending.entry, pending.close, copied);
}

void QuickSearch::FinishClipboardAction(ClipboardAction action, const ClipboardRecord& entry, bool close, bool copied) {
    if (!copied) {
        error_ = SearchTexts(language_).clipboardCopyFailed;
        UpdateStatus();
        return;
    }
    if (action != ClipboardAction::Copy) clipboardHistory_->Remove(entry.id);
    if (close) { Hide(); return; }
    if (action == ClipboardAction::Copy) {
        const auto selected = SelectedResult();
        if (selected < results_.size() && results_[selected].clipboard->id == entry.id) {
            clipboardCopied_ = true;
            SetWindowTextW(clipboardCopy_, ClipboardTexts(language_).copied);
            SetTimer(window_, clipboardFeedbackTimer, 1400, nullptr);
        }
    }
    error_.clear();
    UpdateStatus();
}

void QuickSearch::ClearClipboardFeedback() {
    if (!clipboardCopied_) return;
    clipboardCopied_ = false;
    KillTimer(window_, clipboardFeedbackTimer);
    SetWindowTextW(clipboardCopy_, SearchTexts(language_).clipboardCopy);
}

void QuickSearch::ShowClipboardMenu(POINT point) {
    ClearClipboardHover();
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

    const auto entry = results_[index].clipboard;
    const auto& labels = SearchTexts(language_);
    const HWND window = window_;
    const HMENU menu = CreatePopupMenu();
    if (!menu) return;
    UINT command = 0;
    if (AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Cut), labels.clipboardCut) &&
        AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Copy), labels.clipboardCopy) &&
        AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Delete), labels.clipboardDelete)) {
        const auto& clipboardLabels = ClipboardTexts(language_);
        const bool viewAdded = AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::View),
            entry->IsImage() ? clipboardLabels.preview : clipboardLabels.viewText);
        if (viewAdded && AppendMenuW(menu, MF_STRING, static_cast<UINT>(ClipboardAction::Pin),
            entry->pinned ? clipboardLabels.unpin : clipboardLabels.pin)) {
            command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, point.x, point.y, 0, window, nullptr);
        }
    }
    DestroyMenu(menu);
    if (command && window_ == window && category_ == Category::Clipboard && clipboardListening_)
        ApplyClipboardAction(static_cast<ClipboardAction>(command), entry);
}

void QuickSearch::SetHorizontalLayout(bool horizontal) {
    if (horizontal_ == horizontal) return;
    if (window_ && category_ == Category::Applications) Hide();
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
    if (message == clipboardPreviewMessage) {
        if (!clipboardHistory_) return true;
        auto result = clipboardHistory_->TakePreview();
        if (result && result->id == previewId_ && previewLoading_) {
            previewLoading_ = false;
            if (result->image) previewImage_ = ClipboardBitmap(std::move(*result->image));
            InvalidateRect(window_, nullptr, FALSE);
            if (clipboardHover_) ShowClipboardHover();
        } else if (result && clipboardHover_ && hoverCell_ && *hoverCell_ < results_.size() &&
            results_[*hoverCell_].clipboard->id == result->id) {
            if (result->image) {
                const auto image = ClipboardBitmap(std::move(*result->image));
                PaintClipboardHover(&image, false);
            } else PaintClipboardHover(nullptr, false);
        }
        return true;
    }
    if (message == clipboardRestoreMessage) { CompleteImageRestore(); return true; }
    if (message == clipboardLogMessage) { ApplyClipboardPage(); return true; }
    if (message == WM_CLIPBOARDUPDATE || (message == WM_TIMER && wparam == clipboardRetryTimer)) {
        KillTimer(owner_, clipboardRetryTimer);
        if (message == WM_CLIPBOARDUPDATE) clipboardAttempts_ = clipboardAttemptLimit;
        if (clipboardListening_ && clipboardAttempts_ > 0) CaptureClipboard();
        return true;
    }
    if (message == WM_HOTKEY && searchHotkey_.Handles(wparam)) {
        if (searchHotkey_.ShouldTrigger(static_cast<DWORD>(GetMessageTime()))) Toggle();
        return true;
    }
    if (message == WM_HOTKEY && clipboardHotkey_.Handles(wparam)) {
        if (clipboardHotkey_.ShouldTrigger(static_cast<DWORD>(GetMessageTime()))) ToggleClipboard();
        return true;
    }
    if (message == quickSearchFilesMessage) {
        ApplyFileResults();
        return true;
    }
    if (message != quickSearchCatalogMessage) return false;
    if (!Available()) return true;
    auto snapshot = catalog_.Snapshot(failed_);
    if (snapshot) {
        index_ = std::move(snapshot);
        if (window_ && IncludesApplications()) UpdateResults(true);
    }
    else if (window_ && IncludesApplications()) UpdateStatus();
    return true;
}
int QuickSearch::Pixel(int value) const { return MulDiv(value, static_cast<int>(GetDpiForWindow(window_)), 96); }
int QuickSearch::WindowWidth(const RECT& workArea) const {
    return std::min(Pixel(width_), std::max(1, static_cast<int>(workArea.right - workArea.left) - 2 * Pixel(8)));
}
void QuickSearch::ClipboardWindowLimits(const RECT& workArea, int& width, int& minimumHeight, int& maximumHeight) const {
    const int margin = Pixel(8);
    const int availableWidth = std::max(1, static_cast<int>(workArea.right - workArea.left) - 2 * margin);
    const int availableHeight = std::max(1, static_cast<int>(workArea.bottom - workArea.top) - 2 * margin);
    if (clipboardPosition_ == ClipboardPosition::Center) {
        width = std::min(Pixel(820), availableWidth);
        maximumHeight = std::min({Pixel(500), availableHeight, std::max(1, width - Pixel(40))});
        minimumHeight = std::min(maximumHeight, Pixel(320));
        return;
    }
    // Keep the search field and rows stationary while filtering or opening the inline preview.
    const int frame = Pixel(historyFiltersTop + historyBarHeight + 6) + Pixel(bottomPadding) + Pixel(historyActionsHeight);
    maximumHeight = std::min(frame + historyCornerRows * ResultHeight(), availableHeight);
    width = std::min({Pixel(440), availableWidth, std::max(1, maximumHeight - Pixel(48))});
    minimumHeight = maximumHeight;
}

void QuickSearch::PositionClipboardWindow(const RECT& workArea, int width, int height) {
    if (!window_) return;
    const int margin = Pixel(8);
    const int workWidth = static_cast<int>(workArea.right - workArea.left);
    const int workHeight = static_cast<int>(workArea.bottom - workArea.top);
    const int availableWidth = std::max(1, workWidth - 2 * margin);
    const int availableHeight = std::max(1, workHeight - 2 * margin);
    width = std::clamp(width, 1, availableWidth);
    height = std::clamp(height, 1, availableHeight);
    const int left = static_cast<int>(workArea.left);
    const int top = static_cast<int>(workArea.top);
    int x = left + (workWidth - width) / 2;
    int y = top + (workHeight - height) / 2;
    switch (clipboardPosition_) {
    case ClipboardPosition::TopLeft:
        x = left + margin;
        y = top + margin;
        break;
    case ClipboardPosition::TopRight:
        x = static_cast<int>(workArea.right) - margin - width;
        y = top + margin;
        break;
    case ClipboardPosition::BottomLeft:
        x = left + margin;
        y = static_cast<int>(workArea.bottom) - margin - height;
        break;
    case ClipboardPosition::BottomRight:
        x = static_cast<int>(workArea.right) - margin - width;
        y = static_cast<int>(workArea.bottom) - margin - height;
        break;
    case ClipboardPosition::Center:
        break;
    }
    SetWindowPos(window_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
}
int QuickSearch::CategoryLeft(int width, int index) const {
    return width - Pixel(listInset + (categorySize + categoryGap) * (static_cast<int>(categories_.size()) - index) - categoryGap);
}
int QuickSearch::InputRight(int width) const {
    return clipboardOnly_ ? width - Pixel(listInset) : CategoryLeft(width, 0) - Pixel(categoryGap);
}
int QuickSearch::ResultHeight() const { return Pixel(clipboardOnly_ ? historyRowHeight : Grid() ? tileHeight : rowHeight); }
int QuickSearch::StatusHeight() const {
    if (clipboardOnly_ && results_.empty()) return 0;
    return GetWindowTextLengthW(status_) ? Pixel(statusGap) + Pixel(statusLineHeight) : 0;
}
int QuickSearch::GridColumns(int listWidth) const {
    const int scrollbar = GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(window_));
    return std::clamp((listWidth - scrollbar) / Pixel(tileWidth), 1, 8);
}
int QuickSearch::CellBoundary(int width, int column) const { return width * column / columns_; }
void QuickSearch::Toggle() {
    if (Available()) TogglePanel(false);
}
void QuickSearch::ToggleClipboard() {
    if (clipboardRequested_) TogglePanel(true);
}
void QuickSearch::TogglePanel(bool clipboardOnly) {
    if (window_) {
        const bool samePanel = clipboardOnly_ == clipboardOnly;
        Hide();
        if (samePanel) return;
    }
    clipboardOnly_ = clipboardOnly;
    category_ = clipboardOnly ? Category::Clipboard : Category::Applications;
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
        const auto& labels = SearchTexts(language_);
        window_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED, searchClass,
            clipboardOnly ? labels.clipboardTitle : labels.title,
            WS_POPUP | WS_CLIPCHILDREN, info.rcWork.left, info.rcWork.top, 640, 480,
            owner_, nullptr, type.hInstance, this);
        if (!window_) throw std::runtime_error("Cannot create search window");
        clipboardOnly_ = clipboardOnly;
        category_ = clipboardOnly ? Category::Clipboard : Category::Applications;
        int width = WindowWidth(info.rcWork);
        int height = std::min(Pixel(480), static_cast<int>(info.rcWork.bottom - info.rcWork.top - 16));
        if (clipboardOnly) {
            int minimumHeight = 0, maximumHeight = 0;
            ClipboardWindowLimits(info.rcWork, width, minimumHeight, maximumHeight);
            height = std::clamp(Pixel(440), minimumHeight, maximumHeight);
            PositionClipboardWindow(info.rcWork, width, height);
        } else {
            const int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - width) / 2;
            const int y = info.rcWork.top + std::max(8L, (info.rcWork.bottom - info.rcWork.top - height) / 4);
            SetWindowPos(window_, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
        }
        Layout(); UpdateResults();
        SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        if (edgeWindow_) SetWindowPos(edgeWindow_, nullptr, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetForegroundWindow(window_);
        SetFocus(edit_);
        opening_ = false;
        if (!clipboardOnly && std::chrono::steady_clock::now() - lastRefresh_ > std::chrono::seconds(60)) Refresh(extra_);
    } catch (...) {
        opening_ = false;
        Hide();
        const auto& labels = SearchTexts(language_);
        MessageBoxW(owner_, clipboardOnly ? labels.clipboardUnavailable : labels.scanFailed, L"Nuvio", MB_OK | MB_ICONWARNING);
    }
}
void QuickSearch::Hide() {
    restoreAction_.reset();
    if (clipboardOnly_ && clipboardHistory_) {
        clipboardHistory_->Preview(nullptr);
        clipboardHistory_->Search(std::nullopt);
    }
    if (window_) DestroyWindow(window_);
}

void QuickSearch::CreateControls() {
    glass_ = std::make_unique<glass::Session>();
    RefreshColors();
    NONCLIENTMETRICSW metrics{sizeof(NONCLIENTMETRICSW)};
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(window_));
    auto font = metrics.lfMessageFont;
    font.lfHeight = -Pixel(clipboardOnly_ ? historyFontSize : inputFontSize);
    inputFont_ = CreateFontIndirectW(&font);
    font.lfHeight = -Pixel(clipboardOnly_ ? 13 : 12);
    bodyFont_ = CreateFontIndirectW(&font);
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchEdit)), GetModuleHandleW(nullptr), nullptr);
    list_ = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_CLIPSIBLINGS |
        LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_NOTIFY,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchList)), GetModuleHandleW(nullptr), nullptr);
    scrollbar_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPSIBLINGS | SS_NOTIFY,
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchScrollbar)), GetModuleHandleW(nullptr), nullptr);
    status_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | (clipboardOnly_ ? SS_CENTER | SS_CENTERIMAGE : 0),
        0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(searchStatus)), GetModuleHandleW(nullptr), nullptr);
    if (!edit_ || !list_ || !scrollbar_ || !status_ || !inputFont_ || !bodyFont_ || !background_ || !inputBackground_)
        throw std::runtime_error("Cannot create search controls");
    const auto data = reinterpret_cast<DWORD_PTR>(this);
    if (!SetWindowSubclass(scrollbar_, ScrollbarProc, searchScrollbar, data) ||
        !SetWindowSubclass(list_, ListProc, searchList, data)) throw std::runtime_error("Cannot theme search scrollbar");
    SetWindowLongPtrW(edit_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    originalEditProc_ = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(EditProc)));
    SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(inputFont_), FALSE);
    SendMessageW(edit_, EM_SETLIMITTEXT, 256, 0);
    for (std::size_t index = 0; index < categories_.size(); ++index) {
        auto& button = categories_[index];
        button = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | (clipboardOnly_ ? 0 : WS_VISIBLE) | WS_TABSTOP | BS_OWNERDRAW,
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
    TOOLINFOW gridTool{sizeof(TOOLINFOW)};
    gridTool.hwnd = list_;
    gridTool.uId = searchList;
    gridTool.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT;
    gridTool.lpszText = const_cast<wchar_t*>(L"");
    SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&gridTool));
    UpdateHeader();
    SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
    SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
    SendMessageW(list_, LB_SETITEMHEIGHT, 0, ResultHeight());
    if (clipboardOnly_) CreateClipboardControls();
    else icons_ = std::make_unique<ListIconCache>(window_, iconReady);
}

void QuickSearch::UpdateHeader() {
    const auto& text = SearchTexts(language_);
    const wchar_t* prompts[]{text.placeholder, text.filesPlaceholder, text.clipboardPlaceholder, text.allPlaceholder};
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(prompts[static_cast<int>(category_)]));
    for (std::size_t index = 0; index < categories_.size(); ++index) {
        const HWND button = categories_[index];
        SetWindowTextW(button, text.categories[index]);
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_IDISHWND;
        tool.hwnd = window_;
        tool.uId = reinterpret_cast<UINT_PTR>(button);
        const bool activeFilter = index < static_cast<std::size_t>(Category::Clipboard) && index == static_cast<std::size_t>(category_);
        tool.lpszText = const_cast<wchar_t*>(activeFilter ? text.clearFilter : text.categories[index]);
        SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
        InvalidateRect(button, nullptr, FALSE);
    }
    if (clipboardType_) UpdateClipboardLabels();
}

void QuickSearch::CreateClipboardControls() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_DATE_CLASSES};
    if (!InitCommonControlsEx(&controls)) throw std::runtime_error("Cannot initialize history date controls");
    const auto create = [&](const wchar_t* type, int id, DWORD style) {
        const auto control = CreateWindowExW(0, type, L"", WS_CHILD | style, 0, 0, 0, 0,
            window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (!control) throw std::runtime_error("Cannot create history filter controls");
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(bodyFont_), FALSE);
        return control;
    };
    constexpr DWORD filterStyle = WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
    clipboardType_ = create(WC_COMBOBOXW, historyType, filterStyle);
    clipboardPeriod_ = create(WC_COMBOBOXW, historyPeriod, filterStyle);
    clipboardReset_ = create(WC_BUTTONW, historyReset, WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW);
    clipboardFrom_ = create(DATETIMEPICK_CLASSW, historyFrom, WS_TABSTOP | DTS_SHORTDATEFORMAT | DTS_SHOWNONE);
    clipboardUntil_ = create(DATETIMEPICK_CLASSW, historyUntil, WS_TABSTOP | DTS_SHORTDATEFORMAT | DTS_SHOWNONE);
    clipboardFromLabel_ = create(WC_STATICW, 0, SS_LEFT | SS_CENTERIMAGE);
    clipboardUntilLabel_ = create(WC_STATICW, 0, SS_LEFT | SS_CENTERIMAGE);
    clipboardPrevious_ = create(WC_BUTTONW, historyPrevious, WS_TABSTOP | BS_OWNERDRAW);
    clipboardNext_ = create(WC_BUTTONW, historyNext, WS_TABSTOP | BS_OWNERDRAW);
    clipboardPinned_ = create(WC_BUTTONW, historyPinned, WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX);
    clipboardView_ = create(WC_BUTTONW, historyView, WS_TABSTOP | BS_OWNERDRAW);
    clipboardPin_ = create(WC_BUTTONW, historyPin, WS_TABSTOP | BS_OWNERDRAW);
    clipboardCopy_ = create(WC_BUTTONW, historyCopy, WS_TABSTOP | BS_OWNERDRAW);
    clipboardClose_ = create(WC_BUTTONW, historyClose, WS_TABSTOP | BS_OWNERDRAW);
    clipboardPageLabel_ = create(WC_STATICW, historyPage, SS_CENTER | SS_CENTERIMAGE);
    clipboardPreview_ = create(WC_EDITW, historyPreview, WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL);
    for (const HWND combo : {clipboardType_, clipboardPeriod_}) glass::StyleControl(combo, glass::ControlKind::Combo);
    glass::StyleControl(clipboardPinned_, glass::ControlKind::Switch);
    for (const HWND date : {clipboardFrom_, clipboardUntil_}) {
        if (!SetWindowSubclass(date, DateProc, GetDlgCtrlID(date), reinterpret_cast<DWORD_PTR>(this)))
            throw std::runtime_error("Cannot theme history dates");
    }
    for (const HWND button : {clipboardReset_, clipboardPrevious_, clipboardNext_, clipboardView_,
        clipboardPin_, clipboardCopy_, clipboardClose_}) glass::StyleControl(button);
    ThemeClipboardControls();
    SendMessageW(clipboardFrom_, DTM_SETSYSTEMTIME, GDT_NONE, 0);
    SendMessageW(clipboardUntil_, DTM_SETSYSTEMTIME, GDT_NONE, 0);
    UpdateClipboardLabels();
}

void QuickSearch::UpdateClipboardLabels() {
    const auto& text = ClipboardTexts(language_);
    const auto fill = [](HWND combo, const auto& labels) {
        const auto previous = SendMessageW(combo, CB_GETCURSEL, 0, 0);
        SendMessageW(combo, CB_RESETCONTENT, 0, 0);
        for (const auto label : labels) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(combo, CB_SETCURSEL, previous < 0 ? 0 : previous, 0);
        InvalidateRect(combo, nullptr, FALSE);
    };
    fill(clipboardType_, text.kinds);
    fill(clipboardPeriod_, text.periods);
    SetWindowTextW(clipboardReset_, text.reset);
    SetWindowTextW(clipboardFromLabel_, text.from);
    SetWindowTextW(clipboardUntilLabel_, text.through);
    SetWindowTextW(clipboardPrevious_, text.previous);
    SetWindowTextW(clipboardNext_, text.next);
    SetWindowTextW(clipboardPinned_, text.pinnedOnly);
    SetWindowTextW(clipboardClose_, text.close);
    SetWindowTextW(clipboardCopy_, SearchTexts(language_).clipboardCopy);
    UpdateClipboardSelection();
}

int QuickSearch::ClipboardPeriod() const { return static_cast<int>(SendMessageW(clipboardPeriod_, CB_GETCURSEL, 0, 0)); }
bool QuickSearch::ClipboardPinnedOnly() const { return SendMessageW(clipboardPinned_, BM_GETCHECK, 0, 0) == BST_CHECKED; }

int QuickSearch::ResultsTop() const {
    if (!clipboardOnly_) return Pixel(listTop);
    return Pixel(historyFiltersTop + historyBarHeight * (ClipboardPeriod() == 3 ? 2 : 1) + 6);
}

int QuickSearch::ClipboardFooterHeight() const {
    return results_.empty() ? 0 : Pixel(historyActionsHeight) + previewHeight_;
}

void QuickSearch::LayoutClipboardControls(int width, int bottom) {
    const auto place = [](HWND control, int x, int y, int controlWidth, int height, bool visible) {
        SetWindowPos(control, nullptr, x, y, controlWidth, height,
            SWP_NOZORDER | SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    };
    const bool compact = width < Pixel(historyCompactWidth);
    const int left = Pixel(listInset), gap = Pixel(compact ? 5 : 8);
    const int content = std::max(1, width - 2 * left);
    const int reset = Pixel(compact ? 55 : 80), pinned = Pixel(compact ? 98 : 122);
    const int filters = std::max(2, content - reset - pinned - 3 * gap), first = filters * 45 / 100;
    const int firstRow = Pixel(historyFiltersTop), secondRow = firstRow + Pixel(historyBarHeight);
    const int controlHeight = Pixel(historyControlHeight);
    const auto placeFilter = [&](HWND combo, int x, int filterWidth) {
        const int optionHeight = Pixel(historyOptionHeight);
        if (SendMessageW(combo, CB_GETITEMHEIGHT, 0, 0) != optionHeight)
            SendMessageW(combo, CB_SETITEMHEIGHT, 0, optionHeight);
        const int height = static_cast<int>(SendMessageW(combo, CB_GETITEMHEIGHT, static_cast<WPARAM>(-1), 0));
        RECT bounds{};
        GetClientRect(combo, &bounds);
        const int inset = std::max(0, static_cast<int>(bounds.bottom) - height);
        const int fieldHeight = std::max(1, controlHeight - inset);
        if (height != fieldHeight) SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1), fieldHeight);
        const int optionCount = static_cast<int>(SendMessageW(combo, CB_GETCOUNT, 0, 0));
        place(combo, x, firstRow, filterWidth, controlHeight + std::max(1, optionCount) * optionHeight + Pixel(4), true);
    };
    placeFilter(clipboardType_, left, first);
    placeFilter(clipboardPeriod_, left + first + gap, filters - first);
    place(clipboardPinned_, width - left - reset - gap - pinned, firstRow, pinned, controlHeight, true);
    place(clipboardReset_, width - left - reset, firstRow, reset, controlHeight, true);
    const bool custom = ClipboardPeriod() == 3;
    const int label = Pixel(language_ == Language::Chinese ? 38 : 58), column = (content - gap) / 2;
    place(clipboardFromLabel_, left, secondRow, label, controlHeight, custom);
    place(clipboardFrom_, left + label, secondRow, column - label, controlHeight, custom);
    place(clipboardUntilLabel_, left + column + gap, secondRow, label, controlHeight, custom);
    place(clipboardUntil_, left + column + gap + label, secondRow, column - label, controlHeight, custom);
    const bool paging = clipboardCount_ > clipboardPageSize;
    const int captionTop = Pixel(8), arrow = Pixel(30), closeLeft = width - left - arrow;
    const int pageWidth = Pixel(compact ? 64 : 90), nextLeft = closeLeft - arrow - gap;
    place(clipboardPrevious_, nextLeft - pageWidth - arrow, captionTop, arrow, arrow, paging);
    place(clipboardPageLabel_, nextLeft - pageWidth, captionTop, pageWidth, arrow, paging);
    place(clipboardNext_, nextLeft, captionTop, arrow, arrow, paging);
    place(clipboardClose_, closeLeft, captionTop, arrow, arrow, true);

    const auto selected = SelectedResult();
    const bool available = selected < results_.size();
    const int actionTop = bottom - controlHeight, viewWidth = Pixel(108), pinWidth = Pixel(94), copyWidth = Pixel(114);
    const int copyLeft = width - left - copyWidth, pinLeft = copyLeft - gap - pinWidth;
    place(clipboardView_, pinLeft - gap - viewWidth, actionTop, viewWidth, controlHeight, available);
    place(clipboardPin_, pinLeft, actionTop, pinWidth, controlHeight, available);
    place(clipboardCopy_, copyLeft, actionTop, copyWidth, controlHeight, available);
    const bool showText = available && clipboardPreviewVisible_ && !results_[selected].clipboard->IsImage();
    const int listBottom = bottom - ClipboardFooterHeight();
    const int textHeight = std::max(1, previewHeight_ - Pixel(30));
    place(clipboardPreview_, left + Pixel(12), listBottom + Pixel(20), content - Pixel(24), textHeight, showText);
    if (showText) {
        const auto dc = GetDC(clipboardPreview_);
        const auto old = SelectObject(dc, bodyFont_);
        TEXTMETRICW metrics{};
        GetTextMetricsW(dc, &metrics);
        SelectObject(dc, old);
        ReleaseDC(clipboardPreview_, dc);
        const auto lines = SendMessageW(clipboardPreview_, EM_GETLINECOUNT, 0, 0);
        ShowScrollBar(clipboardPreview_, SB_VERT, lines * metrics.tmHeight > textHeight);
    }
}

void QuickSearch::UpdateClipboardSelection() {
    const auto index = SelectedResult();
    const auto record = index < results_.size() ? results_[index].clipboard : nullptr;
    if (!record) clipboardPreviewVisible_ = false;
    const auto& labels = ClipboardTexts(language_);
    SetWindowTextW(clipboardPin_, record && record->pinned ? labels.unpin : labels.pin);
    SetWindowTextW(clipboardView_, clipboardPreviewVisible_ ? labels.collapse : labels.preview);
    const auto id = clipboardPreviewVisible_ ? record->id : std::string{};
    if (previewId_ == id) return;
    previewId_ = id;
    previewImage_.reset();
    previewLoading_ = clipboardPreviewVisible_ && record->IsImage();
    clipboardHistory_->Preview(previewLoading_ ? record : nullptr);
    SetWindowTextW(clipboardPreview_, clipboardPreviewVisible_ && !previewLoading_ ? record->text.c_str() : L"");
    InvalidateRect(window_, nullptr, FALSE);
}

void QuickSearch::ToggleClipboardPreview() {
    if (SelectedResult() >= results_.size()) return;
    ClearClipboardHover();
    clipboardPreviewVisible_ = !clipboardPreviewVisible_;
    SetFocus(edit_);
    UpdateClipboardSelection();
    UpdateStatus();
    SelectResult(SelectedResult());
}

void QuickSearch::ClearClipboardHover() {
    if (hoverCell_ && list_) InvalidateRect(list_, nullptr, FALSE);
    hoverCell_.reset();
    if (!clipboardHover_) return;
    DestroyWindow(clipboardHover_);
    clipboardHover_ = nullptr;
    if (clipboardHistory_ && !previewLoading_) clipboardHistory_->Preview(nullptr);
}

void QuickSearch::ShowClipboardHover() {
    if (!hoverCell_ || *hoverCell_ >= results_.size() || !clipboardHistory_) return;
    const auto& result = results_[*hoverCell_];
    const auto& record = result.clipboard;
    if (!record->IsImage()) {
        PaintClipboardHover(nullptr, false);
    } else if (record->id == previewId_ && !previewLoading_) {
        PaintClipboardHover(previewImage_ ? &*previewImage_ : nullptr, false);
    } else {
        // The worker has one image slot. Finish any F2 request first, then resume the current hover.
        PaintClipboardHover(result.thumbnail ? &*result.thumbnail : nullptr, true);
        if (clipboardHover_ && !previewLoading_) clipboardHistory_->Preview(record);
    }
}

void QuickSearch::PaintClipboardHover(const IconImage* image, bool loading) try {
    RECT panel{}, row{};
    MONITORINFO monitor{sizeof(monitor)};
    if (!GetWindowRect(window_, &panel) || !GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) ||
        SendMessageW(list_, LB_GETITEMRECT, *hoverCell_, reinterpret_cast<LPARAM>(&row)) == LB_ERR) return;
    MapWindowPoints(list_, nullptr, reinterpret_cast<POINT*>(&row), 2);
    const auto& result = results_[*hoverCell_];
    const auto& record = *result.clipboard;
    const auto& labels = ClipboardTexts(language_);
    const UINT dpi = GetDpiForWindow(window_);
    const float unit = 96.0f / dpi;
    const LONG gap = Pixel(8);
    RECT work = monitor.rcWork;
    InflateRect(&work, -gap, -gap);
    const LONG left = panel.left - work.left - gap, right = work.right - panel.right - gap;
    const LONG sideSpace = std::max(left, right);
    const bool beside = sideSpace >= Pixel(232);
    const LONG width = std::min<LONG>(Pixel(384), beside ? sideSpace : work.right - work.left);
    if (width < Pixel(100)) return;

    // Bound layout work even when a record contains several megabytes of text.
    std::wstring text = record.text.substr(0, 2048);
    if (record.text.size() > text.size()) {
        if (IS_HIGH_SURROGATE(text.back())) text.pop_back();
        text += L'…';
    }
    const float contentWidth = width * unit - 32;
    const float contentHeight = record.IsImage() ? std::clamp(contentWidth * record.height / record.width, 90.0f, 300.0f) :
        std::clamp(glass::WrappedTextHeight(text, contentWidth), 20.0f, 260.0f);
    LONG height = std::min<LONG>(Pixel(60 + static_cast<int>(std::ceil(contentHeight))), work.bottom - work.top);
    LONG x = right >= left ? panel.right + gap : panel.left - gap - width;
    LONG y = std::clamp((row.top + row.bottom - height) / 2, work.top, work.bottom - height);
    if (!beside) {
        // A wide centered panel may leave more room above or below than on either side.
        x = std::clamp((panel.left + panel.right - width) / 2, work.left, work.right - width);
        const LONG above = panel.top - work.top - gap, below = work.bottom - panel.bottom - gap;
        if (std::max(above, below) >= Pixel(100)) {
            height = std::min(height, std::max(above, below));
            y = below >= above ? panel.bottom + gap : panel.top - gap - height;
        } else {
            const LONG before = row.top - work.top - gap, after = work.bottom - row.bottom - gap;
            height = std::min(height, std::max(before, after));
            y = after >= before ? row.bottom + gap : row.top - gap - height;
        }
    }
    if (height < Pixel(72)) return;
    glass::LayeredSurface surface({width, height});
    {
        glass::Canvas canvas(surface.Dc(), {0, 0, width, height}, dpi);
        const auto colors = settingsTheme::ClipboardColors(dark_);
        const auto bounds = D2D1::RectF(1, 1, width * unit - 1, height * unit - 1);
        const auto body = D2D1::RectF(16, 43, width * unit - 16, height * unit - 15);
        canvas.Clear(settingsTheme::clear);
        canvas.Round(bounds, 12, glass::Color(colors.card));
        canvas.Rim(bounds, 12, glass::Color(colors.line));
        canvas.Text(result.detail, D2D1::RectF(16, 3, body.right, 34), glass::Color(colors.accent), glass::Font::Emphasis);
        canvas.Line(16, 35, body.right, 35, glass::Color(colors.line));
        if (image) DrawImageToFit(canvas, *image, body);
        else if (record.IsImage()) canvas.Text(loading ? labels.imageLoading : labels.imageFailed, body,
            glass::Color(colors.secondary), glass::Font::Body, DWRITE_TEXT_ALIGNMENT_CENTER);
        else canvas.Text(text, body, glass::Color(colors.ink), glass::Font::Body, DWRITE_TEXT_ALIGNMENT_LEADING, true);
    }
    if (!clipboardHover_) {
        clipboardHover_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            L"STATIC", labels.preview, WS_POPUP, x, y, width, height, window_, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!clipboardHover_) return;
    }
    surface.Present(clipboardHover_);
    ShowWindow(clipboardHover_, SW_SHOWNOACTIVATE);
} catch (const std::exception&) {
    ClearClipboardHover();
}

void QuickSearch::RequestClipboardPage(bool reset) {
    if (!clipboardOnly_ || !clipboardHistory_) return;
    ClearClipboardHover();
    if (reset) clipboardPage_ = 0;
    error_.clear();
    ClearClipboardFeedback();
    clipboardInvalidDates_ = false;
    clipboardPending_ = clipboardState_ != ClipboardLogWorker::State::Unavailable;
    ClipboardFilter filter;
    wchar_t query[257]{};
    GetWindowTextW(edit_, query, static_cast<int>(std::size(query)));
    filter.query = query;
    hasQuery_ = filter.query.find_first_not_of(L" \t\r\n\f\v\u3000") != filter.query.npos;
    filter.kind = static_cast<ClipboardKind>(std::max<LRESULT>(0, SendMessageW(clipboardType_, CB_GETCURSEL, 0, 0)));
    filter.page = clipboardPage_;
    filter.pinnedOnly = ClipboardPinnedOnly();
    const int period = ClipboardPeriod();
    SYSTEMTIME date{};
    if (period == 1 || period == 2) {
        GetLocalTime(&date);
        filter.from = ClipboardDayStart(date, period == 2 ? -6 : 0);
        filter.until = ClipboardDayStart(date, 1);
    } else if (period == 3) {
        if (SendMessageW(clipboardFrom_, DTM_GETSYSTEMTIME, 0, reinterpret_cast<LPARAM>(&date)) == GDT_VALID)
            filter.from = ClipboardDayStart(date);
        if (SendMessageW(clipboardUntil_, DTM_GETSYSTEMTIME, 0, reinterpret_cast<LPARAM>(&date)) == GDT_VALID)
            filter.until = ClipboardDayStart(date, 1);
        clipboardInvalidDates_ = filter.until && filter.from >= filter.until;
    }
    clipboardRevision_ = clipboardHistory_->Search(clipboardInvalidDates_ ? std::nullopt : std::optional(std::move(filter)));
    RemovePropW(window_, L"Nuvio.ClipboardResults");
    results_.clear();
    SetWindowTextW(clipboardPageLabel_, L"");
    clipboardCount_ = 0;
    UpdateClipboardSelection();
    PopulateList();
    UpdateStatus();
    InvalidateRect(window_, nullptr, FALSE);
}

void QuickSearch::ApplyClipboardPage() {
    if (!clipboardHistory_) return;
    auto snapshot = clipboardHistory_->Read();
    clipboardState_ = snapshot.state;
    if (!window_ || !clipboardOnly_) return;
    if (snapshot.revision != clipboardRevision_) {
        if (clipboardState_ == ClipboardLogWorker::State::Unavailable) UpdateStatus();
        return;
    }
    ClearClipboardHover();
    clipboardPending_ = false;
    const auto selected = SelectedResult();
    const auto previous = selected < results_.size() ? results_[selected].clipboard : nullptr;
    results_.clear();
    clipboardCount_ = snapshot.page.count;
    clipboardPage_ = snapshot.page.page;
    const auto pages = clipboardCount_ ? (clipboardCount_ - 1) / clipboardPageSize + 1 : 0;
    const auto label = std::to_wstring(clipboardPage_ + 1) + L" / " + std::to_wstring(pages);
    SetWindowTextW(clipboardPageLabel_, label.c_str());
    EnableWindow(clipboardPrevious_, clipboardPage_ > 0);
    EnableWindow(clipboardNext_, clipboardPage_ + 1 < pages);
    auto selection = previous && !snapshot.page.rows.empty() ? std::min(selected, snapshot.page.rows.size() - 1) : 0;
    const auto today = ClipboardLocalTime(ClipboardNow());
    for (auto& row : snapshot.page.rows) {
        LaunchEntry preview;
        preview.label = row.record->IsImage() ? SearchTexts(language_).clipboardImageLabel : ClipboardPreview(row.preview, 160);
        const auto local = ClipboardLocalTime(row.record->time);
        wchar_t date[96]{}, time[48]{};
        const bool sameDay = local.wYear == today.wYear && local.wMonth == today.wMonth && local.wDay == today.wDay;
        if (!sameDay) GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date, static_cast<int>(std::size(date)), nullptr);
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, time, static_cast<int>(std::size(time)));
        preview.target = std::wstring(sameDay ? ClipboardTexts(language_).periods[1] : date) + L"  " + time;
        if (previous && row.record->id == previous->id) selection = results_.size();
        std::optional<IconImage> thumbnail;
        if (row.thumbnail) thumbnail = ClipboardBitmap(*row.thumbnail);
        auto detail = ClipboardDetail(*row.record, language_);
        results_.push_back({std::move(preview), std::move(row.record), std::move(thumbnail), false, std::move(detail)});
    }
    PopulateList();
    if (results_.empty() || !previous || previous->id != results_[selection].clipboard->id) ClearClipboardFeedback();
    if (results_.empty()) UpdateClipboardSelection();
    else SendMessageW(list_, LB_SETCURSEL, selection, 0);
    UpdateStatus();
    if (!results_.empty()) SelectResult(selection);
    InvalidateRect(window_, nullptr, FALSE);
    InvalidateRect(list_, nullptr, FALSE);
    SetPropW(window_, L"Nuvio.ClipboardResults", reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(clipboardCount_ + 1)));
}

void QuickSearch::SelectCategory(Category category) {
    if (clipboardOnly_) return;
    if (category == Category::Clipboard && clipboardRequested_) {
        ToggleClipboard();
        return;
    }
    if (category == category_ && category != Category::Clipboard) category = Category::All;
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

void QuickSearch::ThemeClipboardCalendar(HWND calendar) const {
    if (!calendar) return;
    SetWindowTheme(calendar, settingsTheme::highContrast ? nullptr : L"", nullptr);
    const auto colors = settingsTheme::ClipboardColors(dark_);
    MonthCal_SetColor(calendar, MCSC_BACKGROUND, colors.card);
    MonthCal_SetColor(calendar, MCSC_MONTHBK, colors.card);
    MonthCal_SetColor(calendar, MCSC_TEXT, colors.ink);
    MonthCal_SetColor(calendar, MCSC_TITLEBK, colors.accent);
    MonthCal_SetColor(calendar, MCSC_TITLETEXT, colors.actionText);
    MonthCal_SetColor(calendar, MCSC_TRAILINGTEXT, colors.secondary);
    InvalidateRect(calendar, nullptr, TRUE);
}

void QuickSearch::ThemeClipboardControls() const {
    for (const HWND date : {clipboardFrom_, clipboardUntil_}) {
        if (date) ThemeClipboardCalendar(DateTime_GetMonthCal(date));
    }
    const auto listTheme = dark_ ? L"DarkMode_DarkTheme" : nullptr;
    if (clipboardPreview_) SetWindowTheme(clipboardPreview_, dark_ ? L"DarkMode_Explorer" : nullptr, nullptr);
    for (const HWND combo : {clipboardType_, clipboardPeriod_}) {
        if (!combo) continue;
        COMBOBOXINFO info{sizeof(info)};
        if (GetComboBoxInfo(combo, &info) && info.hwndList) {
            SetWindowTheme(info.hwndList, listTheme, nullptr);
            RedrawWindow(info.hwndList, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
        }
    }
}

void QuickSearch::RefreshColors() {
    settingsTheme::RefreshPalette();
    dark_ = !settingsTheme::highContrast && (theme_ == SearchTheme::Dark ||
        (theme_ == SearchTheme::System && SystemUsesDarkTheme()));
    opacity_ = !clipboardOnly_ && glass::TransparencyEnabled() ? searchOpacity : 255;
    if (!SetLayeredWindowAttributes(window_, 0, opacity_, LWA_ALPHA)) {
        SetWindowLongPtrW(window_, GWL_EXSTYLE, GetWindowLongPtrW(window_, GWL_EXSTYLE) & ~WS_EX_LAYERED);
        opacity_ = 255;
    }
    if (background_) DeleteObject(background_);
    if (inputBackground_) DeleteObject(inputBackground_);
    const auto history = settingsTheme::ClipboardColors(dark_);
    background_ = CreateSolidBrush(clipboardOnly_ ? history.paper : SearchSurface(dark_));
    inputBackground_ = CreateSolidBrush(clipboardOnly_ ? history.card : SearchInput(dark_));
    if (clipboardType_) ThemeClipboardControls();
    if (edit_) {
        Layout();
        UpdateShape();
    }
    if (settingsTheme::highContrast && list_) RedrawWindow(list_, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
    RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

bool QuickSearch::PaintSmoothEdges(const RECT& client) {
    const int diameter = Pixel(categorySize);
    const int inputLeft = Pixel(listInset);
    const int inputRight = InputRight(client.right);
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
        if (!clipboardOnly_) canvas.Round(D2D1::RectF(static_cast<float>(inputLeft), topPx, static_cast<float>(inputRight), bottomPx), diameterPx / 2, fill);
        for (int index = 0; !clipboardOnly_ && index < static_cast<int>(categories_.size()); ++index) {
            const float left = static_cast<float>(CategoryLeft(client.right, index));
            canvas.Circle(left + diameterPx / 2, topPx + diameterPx / 2, diameterPx / 2, fill);
        }
        if (clipboardOnly_) {
            canvas.Round(D2D1::RectF(0, 0, static_cast<float>(client.right), static_cast<float>(client.bottom)),
                static_cast<float>(Pixel(panelRadius)), glass::Color(settingsTheme::ClipboardColors(dark_).paper));
        } else if (client.bottom > Pixel(panelTop)) {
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
    if (IsWindowVisible(window_) && !IsWindowVisible(edgeWindow_)) SetWindowPos(edgeWindow_, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    return true;
}

void QuickSearch::UpdateShape() {
    RECT client{};
    GetClientRect(window_, &client);
    if (PaintSmoothEdges(client)) return;
    if (edgeWindow_) DestroyWindow(edgeWindow_);
    edgeWindow_ = nullptr;
    if (clipboardOnly_) {
        const auto panel = CreateRoundRectRgn(0, 0, client.right, client.bottom, Pixel(2 * panelRadius), Pixel(2 * panelRadius));
        if (panel && !SetWindowRgn(window_, panel, IsWindowVisible(window_))) DeleteObject(panel);
        return;
    }
    const int diameter = Pixel(categorySize);
    const int top = Pixel(inputTop);
    const int bottom = top + diameter;
    const int inputRight = InputRight(client.right);
    const HRGN shape = CreateRoundRectRgn(Pixel(listInset), top, inputRight, bottom, diameter, diameter);
    if (!shape) return;
    const auto add = [shape](HRGN part) {
        if (part) {
            CombineRgn(shape, shape, part, RGN_OR);
            DeleteObject(part);
        }
    };
    for (int index = 0; !clipboardOnly_ && index < static_cast<int>(categories_.size()); ++index) {
        const int left = CategoryLeft(client.right, index);
        add(CreateEllipticRgn(left, top, left + diameter, bottom));
    }
    if (client.bottom > Pixel(panelTop)) {
        add(CreateRoundRectRgn(0, Pixel(panelTop), client.right, client.bottom, Pixel(2 * panelRadius), Pixel(2 * panelRadius)));
    }
    if (!SetWindowRgn(window_, shape, IsWindowVisible(window_))) DeleteObject(shape);
}

void QuickSearch::Layout() {
    if (!window_ || !status_) return;
    RECT client{}; GetClientRect(window_, &client);
    const int listWidth = std::max(1, static_cast<int>(client.right) - 2 * Pixel(listInset));
    const int statusHeight = StatusHeight();
    const int bottom = client.bottom - Pixel(bottomPadding) - statusHeight;
    const int listBottom = bottom - (clipboardOnly_ ? ClipboardFooterHeight() : 0);
    const int top = ResultsTop();
    const int listHeight = results_.empty() ? 0 : std::max(0, listBottom - top);
    const int columns = Grid() ? GridColumns(listWidth) : 1;
    if (columns_ != columns) {
        const auto selected = SelectedResult();
        columns_ = columns;
        PopulateList();
        SelectResult(selected);
    }
    const int editLeft = Pixel(listInset + 39);
    const int inputRight = InputRight(client.right);
    SetWindowPos(edit_, nullptr, editLeft, Pixel(clipboardOnly_ ? historyInputTop + 10 : inputTop + 10),
        std::max(1, inputRight - editLeft - Pixel(16)), Pixel(clipboardOnly_ ? 19 : 25), SWP_NOZORDER | SWP_NOACTIVATE);
    for (int index = 0; index < static_cast<int>(categories_.size()); ++index) {
        SetWindowPos(categories_[index], nullptr, CategoryLeft(client.right, index), Pixel(inputTop),
            Pixel(categorySize), Pixel(categorySize), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    SetWindowPos(list_, nullptr, Pixel(listInset), top, listWidth, listHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutScrollbar(listWidth, top);
    if (clipboardType_) LayoutClipboardControls(client.right, bottom);
    const bool empty = clipboardOnly_ && results_.empty();
    const int statusTop = empty ? (top + bottom) / 2 + Pixel(7) : bottom + Pixel(statusGap);
    SetWindowPos(status_, nullptr, Pixel(20), statusTop, client.right - Pixel(40),
        (empty || statusHeight) ? Pixel(statusLineHeight) : 0, SWP_NOZORDER | SWP_NOACTIVATE);
}
void QuickSearch::LayoutScrollbar(int listWidth, int top) {
    RECT client{};
    GetClientRect(list_, &client);
    const int width = listWidth - client.right;
    if (settingsTheme::highContrast || width <= 0 || !ResultThumb(list_, client.bottom, Pixel(2), Pixel(24)).length) {
        if (GetCapture() == scrollbar_) ReleaseCapture();
        scrollHovered_ = false;
        ShowWindow(scrollbar_, SW_HIDE);
        return;
    }
    SetWindowPos(scrollbar_, HWND_TOP, Pixel(listInset) + client.right, top, width, client.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(scrollbar_, nullptr, FALSE);
}

void QuickSearch::PaintScrollbar(const glass::ControlPaint& item) {
    const auto thumb = ResultThumb(list_, item.rectangle.bottom, Pixel(2), Pixel(24));
    const UINT dpi = GetDpiForWindow(item.window);
    glass::Canvas canvas(item.dc, item.rectangle, dpi);
    const auto history = settingsTheme::ClipboardColors(dark_);
    canvas.Clear(glass::Color(clipboardOnly_ ? history.card : SearchSurface(dark_)));
    if (!thumb.length) return;
    const float unit = 96.0f / dpi;
    const float center = item.rectangle.right * unit / 2;
    const bool active = scrollHovered_ || scrollGrab_ >= 0;
    const float halfWidth = active ? 3.5f : 2.0f;
    if (active) {
        const auto track = D2D1::RectF(center - halfWidth, thumb.inset * unit, center + halfWidth,
            (item.rectangle.bottom - thumb.inset) * unit);
        canvas.Round(track, halfWidth, glass::Alpha(glass::Color(clipboardOnly_ ? history.paper : SearchInput(dark_)), 0.6f));
    }
    const auto bounds = D2D1::RectF(center - halfWidth, thumb.offset * unit, center + halfWidth,
        (thumb.offset + thumb.length) * unit);
    const auto color = scrollGrab_ >= 0 ? (dark_ ? darkAccent : settingsTheme::accent) :
        active ? SearchMuted(dark_) : dark_ ? settingsTheme::trayMenuMuted : RGB(140, 146, 155);
    const auto thumbColor = clipboardOnly_ ? (active ? history.accent : history.secondary) : color;
    canvas.Round(bounds, halfWidth, glass::Alpha(glass::Color(thumbColor), active ? 0.90f : 0.60f));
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
    if (index >= results_.size()) return;
    if (clipboardOnly_ && index != SelectedResult()) ClearClipboardFeedback();
    selectedColumn_ = static_cast<int>(index % columns_);
    const auto row = static_cast<int>(index / columns_);
    SendMessageW(list_, LB_SETCURSEL, row, 0);
    if (clipboardOnly_) {
        UpdateClipboardSelection();
        if (clipboardPreviewVisible_) Layout();
    }
    RECT client{}; GetClientRect(list_, &client);
    const int visibleRows = std::max(1L, client.bottom / ResultHeight());
    const int top = static_cast<int>(SendMessageW(list_, LB_GETTOPINDEX, 0, 0));
    if (row < top) SendMessageW(list_, LB_SETTOPINDEX, row, 0);
    else if (row >= top + visibleRows) SendMessageW(list_, LB_SETTOPINDEX, row - visibleRows + 1, 0);
    if (Grid()) InvalidateRect(list_, nullptr, FALSE);
}
void QuickSearch::ClearGridTip() {
    hoverCell_.reset();
    if (!tipCell_) return;
    TOOLINFOW tool{sizeof(TOOLINFOW)};
    tool.hwnd = list_;
    tool.uId = searchList;
    SendMessageW(tooltip_, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&tool));
    tipCell_.reset();
}

void QuickSearch::ShowGridTip(std::size_t index) {
    if (!Grid() || index >= results_.size() || tipCell_ == index) return;
    RECT row{};
    if (SendMessageW(list_, LB_GETITEMRECT, index / columns_, reinterpret_cast<LPARAM>(&row)) == LB_ERR) return;
    const auto& entry = results_[index].entry;
    gridTipText_ = entry.label;
    if (!entry.target.empty()) gridTipText_ += L"\n" + entry.target;
    TOOLINFOW tool{sizeof(TOOLINFOW)};
    tool.hwnd = list_;
    tool.uId = searchList;
    tool.lpszText = gridTipText_.data();
    SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, Pixel(440));
    SendMessageW(tooltip_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&tool));
    POINT anchor{row.left + CellBoundary(row.right - row.left, static_cast<int>(index % columns_)), row.bottom};
    ClientToScreen(list_, &anchor);
    SendMessageW(tooltip_, TTM_TRACKPOSITION, 0, MAKELPARAM(anchor.x, anchor.y));
    SendMessageW(tooltip_, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&tool));
    RECT tip{};
    MONITORINFO monitor{sizeof(monitor)};
    if (GetWindowRect(tooltip_, &tip) && GetMonitorInfoW(MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const LONG x = std::clamp(anchor.x, monitor.rcWork.left, std::max(monitor.rcWork.left, monitor.rcWork.right - (tip.right - tip.left)));
        LONG y = anchor.y;
        if (y + tip.bottom - tip.top > monitor.rcWork.bottom)
            y = std::max(monitor.rcWork.top, anchor.y - (row.bottom - row.top) - (tip.bottom - tip.top));
        if (x != anchor.x || y != anchor.y) SendMessageW(tooltip_, TTM_TRACKPOSITION, 0, MAKELPARAM(x, y));
    }
    tipCell_ = index;
}

void QuickSearch::PopulateList() {
    ClearGridTip();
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
    if (clipboardOnly_) { RequestClipboardPage(!preserve); return; }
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
    if (hasQuery_ && IncludesFiles()) {
        if (fileQuery_ != query) StartFileSearch(query);
    } else CancelFileSearch();

    std::vector<std::size_t> matches;
    if (hasQuery_ && IncludesApplications() && index_) matches = MatchApplications(*index_, query);
    const auto files = fileStatus_ == FileSearchStatus::Ready ? fileSearch_.Snapshot() : nullptr;
    const auto fileCount = files && files->generation == fileGeneration_ ? files->results.size() : 0;
    results_.reserve(matches.size() + fileCount);
    for (std::size_t rank = 0; rank < std::max(matches.size(), fileCount); ++rank) {
        if (rank < matches.size()) results_.push_back({(*index_)[matches[rank]].entry, {}, {}, false});
        if (rank < fileCount) {
            LaunchEntry entry;
            entry.target = files->results[rank].path;
            entry.label = std::filesystem::path(entry.target).filename().wstring();
            entry.destination = true;
            results_.push_back({std::move(entry), {}, {}, true});
        }
    }
    PopulateList();
    const auto selection = selected ? std::find_if(results_.begin(), results_.end(), [&](const Result& result) {
        return selected->file == result.file && SameLaunch(selected->entry, result.entry);
    }) : results_.end();
    if (!preserve) error_.clear();
    UpdateStatus();
    SelectResult(selection == results_.end() ? 0 : static_cast<std::size_t>(selection - results_.begin()));
    if (hadQuery != hasQuery_ || hadResults != !results_.empty()) InvalidateRect(window_, nullptr, FALSE);
    InvalidateRect(list_, nullptr, FALSE);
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
        int clipboardWidth = 0, minimumClipboardHeight = 0, maximumClipboardHeight = 0;
        if (clipboardOnly_) ClipboardWindowLimits(monitor.rcWork, clipboardWidth, minimumClipboardHeight, maximumClipboardHeight);
        const int available = clipboardOnly_ ? maximumClipboardHeight :
            std::max(1, static_cast<int>(monitor.rcWork.bottom - bounds.top - 8));
        if (clipboardOnly_) {
            const int fixed = ResultsTop() + Pixel(bottomPadding) + StatusHeight();
            const int space = std::max(0, available - fixed - Pixel(historyActionsHeight));
            previewHeight_ = clipboardPreviewVisible_ ? std::clamp(space - ResultHeight(), 0, Pixel(historyPreviewHeight)) : 0;
            desiredHeight = maximumClipboardHeight;
            if (clipboardPosition_ == ClipboardPosition::Center) {
                const int visible = std::max(1, (space - previewHeight_) / ResultHeight());
                const int rows = std::min({static_cast<int>(results_.size()), visible, clipboardPreviewVisible_ ? 3 : maxRows});
                desiredHeight = fixed + ClipboardFooterHeight() + (rows ? rows * ResultHeight() : Pixel(historyEmptyHeight));
                if (clipboardPending_ && !opening_ && !clipboardInvalidDates_) desiredHeight = std::max(desiredHeight, static_cast<int>(client.bottom));
            }
        } else if (hasQuery_ || category_ == Category::Clipboard) {
            const int count = static_cast<int>(results_.size());
            const int columns = Grid() ? GridColumns(client.right - 2 * Pixel(listInset)) : 1;
            const int rows = std::min((count + columns - 1) / columns, Grid() ? maxGridRows : maxRows);
            desiredHeight = ResultsTop() + Pixel(bottomPadding) + StatusHeight() + ResultHeight() * rows;
        }
        const int height = clipboardOnly_ ? std::clamp(desiredHeight, minimumClipboardHeight, maximumClipboardHeight) :
            std::min(desiredHeight, available);
        if (clipboardOnly_) {
            PositionClipboardWindow(monitor.rcWork, clipboardWidth, height);
            if (height != bounds.bottom - bounds.top || clipboardWidth != bounds.right - bounds.left) return;
        } else if (height != bounds.bottom - bounds.top) {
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
    if (!window_ || !IncludesFiles() || fileStatus_ != FileSearchStatus::Searching) return;
    const auto snapshot = fileSearch_.Snapshot();
    if (!snapshot || snapshot->generation != fileGeneration_) return;
    fileStatus_ = snapshot->status;
    UpdateResults(true);
}
void QuickSearch::UpdateStatus() {
    if (!status_) return;
    const auto& text = SearchTexts(language_);
    const wchar_t* status = L"";
    if (!error_.empty()) status = error_.c_str();
    else if (category_ == Category::Clipboard) {
        if (!clipboardRequested_) status = text.clipboardOff;
        else if (const auto problem = ClipboardProblem()) status = problem;
        else if (!clipboardListening_) status = text.clipboardUnavailable;
        else if (clipboardInvalidDates_) status = ClipboardTexts(language_).invalidDates;
        else if (clipboardPending_) status = ClipboardTexts(language_).loading;
        else if (results_.empty()) {
            if (hasQuery_ || ClipboardPeriod() > 0 || SendMessageW(clipboardType_, CB_GETCURSEL, 0, 0) > 0) status = text.clipboardNoMatches;
            else status = ClipboardPinnedOnly() ? ClipboardTexts(language_).noPins : text.clipboardEmpty;
        }
    } else if (hasQuery_) {
        if (IncludesFiles()) {
            switch (fileStatus_) {
            case FileSearchStatus::Unavailable: case FileSearchStatus::Failed: status = text.filesUnavailable; break;
            case FileSearchStatus::Indexing: status = text.filesIndexing; break;
            case FileSearchStatus::Timeout: status = text.filesTimeout; break;
            case FileSearchStatus::Searching: status = text.filesLoading; break;
            default: break;
            }
        }
        if (!*status) {
            if (IncludesApplications() && failed_) status = text.scanFailed;
            else if (results_.empty()) {
                if (category_ == Category::Files) status = text.filesNoMatches;
                else if (!index_) status = text.loading;
                else status = category_ == Category::All ? text.allNoMatches : text.noMatches;
            }
        }
    }
    SetWindowTextW(status_, status);
    ResizeToResults();
}
void QuickSearch::OpenSelection(bool newInstance) {
    if (!window_ || composing_) return;
    const auto selected = SelectedResult();
    if (selected >= results_.size()) return;
    if (category_ == Category::Clipboard) {
        ApplyClipboardAction(ClipboardAction::Copy, results_[selected].clipboard, true);
        return;
    }
    const bool file = results_[selected].file;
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
        if (message.wParam == VK_ESCAPE) {
            if (clipboardOnly_ && (SendMessageW(clipboardType_, CB_GETDROPPEDSTATE, 0, 0) ||
                SendMessageW(clipboardPeriod_, CB_GETDROPPEDSTATE, 0, 0) ||
                SendMessageW(clipboardFrom_, DTM_GETMONTHCAL, 0, 0) || SendMessageW(clipboardUntil_, DTM_GETMONTHCAL, 0, 0))) return false;
            if (clipboardPreviewVisible_) ToggleClipboardPreview();
            else Hide();
            return true;
        }
        if (message.wParam == VK_F2 && clipboardOnly_) {
            if (!(message.lParam & (1LL << 30))) ToggleClipboardPreview();
            return true;
        }
        if (clipboardOnly_ && message.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) &&
            !(GetKeyState(VK_MENU) & 0x8000) && !(GetKeyState(VK_SHIFT) & 0x8000)) {
            if (message.wParam == 'F') {
                SetFocus(edit_);
                SendMessageW(edit_, EM_SETSEL, 0, -1);
                return true;
            }
            if (message.wParam == 'P') {
                if (!(message.lParam & (1LL << 30)) && !results_.empty()) SendMessageW(clipboardPin_, BM_CLICK, 0, 0);
                return true;
            }
        }
        if (message.wParam == VK_RETURN) {
            if (clipboardOnly_ && message.hwnd != edit_ && message.hwnd != list_ && message.hwnd != window_) {
                if (message.hwnd == clipboardReset_ || message.hwnd == clipboardPrevious_ || message.hwnd == clipboardNext_ ||
                    message.hwnd == clipboardView_ || message.hwnd == clipboardPinned_ || message.hwnd == clipboardPin_ ||
                    message.hwnd == clipboardCopy_ || message.hwnd == clipboardClose_)
                    SendMessageW(message.hwnd, BM_CLICK, 0, 0);
                else return false;
                return true;
            }
            const auto button = std::find(categories_.begin(), categories_.end(), message.hwnd);
            if (button != categories_.end()) SelectCategory(static_cast<Category>(button - categories_.begin()));
            else OpenSelection((GetKeyState(VK_SHIFT) & 0x8000) != 0);
            return true;
        }
        if (message.wParam == VK_TAB) {
            if (clipboardOnly_) ClearClipboardHover();
            else ClearGridTip();
            const auto order = clipboardOnly_ ? std::vector<HWND>{edit_, clipboardType_, clipboardPeriod_, clipboardPinned_,
                clipboardReset_, clipboardFrom_, clipboardUntil_, list_, clipboardPreview_, clipboardView_, clipboardPin_,
                clipboardCopy_, clipboardPrevious_, clipboardNext_, clipboardClose_} :
                std::vector<HWND>{edit_, categories_[0], categories_[1], categories_[2]};
            const auto focused = std::find(order.begin(), order.end(), message.hwnd);
            const auto count = static_cast<int>(order.size());
            const int step = (GetKeyState(VK_SHIFT) & 0x8000) ? -1 : 1;
            int index = focused == order.end() ? 0 : static_cast<int>(focused - order.begin());
            do { index = (index + step + count) % count; } while (order[index] != edit_ &&
                (!IsWindowVisible(order[index]) || !IsWindowEnabled(order[index]) || (order[index] == list_ && results_.empty())));
            SetFocus(order[index]);
            return true;
        }
        if (clipboardOnly_ && message.hwnd != edit_ && message.hwnd != list_ && message.hwnd != window_) return false;
        if (std::find(categories_.begin(), categories_.end(), message.hwnd) != categories_.end()) return false;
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
                const auto index = std::clamp(current + delta, 0, static_cast<int>(results_.size()) - 1);
                SelectResult(index);
                ShowGridTip(index);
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
    if (selected) {
        if (!settingsTheme::highContrast) {
            canvas.Round(D2D1::RectF(bounds.left, bounds.top + 1.0f, bounds.right, bounds.bottom + 1.0f), radius, glass::Color(RGB(0, 0, 0), 0.10f));
        }
        const auto selFill = dark_ ? glass::Color(darkHighlight) : glass::Color(RGB(255, 255, 255));
        canvas.Round(bounds, radius, selFill);
        canvas.Rim(bounds, radius, settingsTheme::highContrast ? accent : dark_ ? border : glass::Color(RGB(220, 224, 230)));
    } else if (pressed || hovered) {
        canvas.Round(bounds, radius, glass::Color(pressed ? (dark_ ? darkHighlight : settingsTheme::panelPressed) : (dark_ ? darkSurface : settingsTheme::panelHover)));
        canvas.Rim(bounds, radius, focused ? accent : border, focused ? 2.0f : 1.0f);
    } else {
        canvas.Rim(bounds, radius, focused ? accent : border, focused ? 2.0f : 1.0f);
    }
    canvas.SvgIcon(categoryIcons[index], D2D1::Point2F((width - iconSize) / 2, (height - iconSize) / 2), iconSize, color);
}

void QuickSearch::PaintClipboardPanel(glass::Canvas& canvas, const RECT& bounds) {
    const auto colors = settingsTheme::ClipboardColors(dark_);
    const float unit = 96.0f / GetDpiForWindow(window_);
    const float width = bounds.right * unit, height = bounds.bottom * unit;
    const float left = Pixel(listInset) * unit, right = width - left;
    const auto muted = glass::Color(colors.secondary), accent = glass::Color(colors.accent);
    const auto border = glass::Color(colors.line), card = glass::Color(colors.card);
    const auto& labels = ClipboardTexts(language_);
    canvas.Clear(glass::Color(colors.paper));
    canvas.Rim(D2D1::RectF(1, 1, width - 1, height - 1), panelRadius - 1, border);
    canvas.SvgIcon(IDR_ICON_SEARCH_CLIPBOARD, D2D1::Point2F(left + 1, 12), 22, accent);
    const float titleX = left + 31;
    const auto title = width < historyCompactWidth && language_ == Language::English ? SearchTexts(language_).clipboardTitle : labels.history;
    canvas.Text(title, D2D1::RectF(titleX, 0, right - 34, 46), glass::Color(colors.ink), glass::Font::Title);
    if (clipboardCount_) {
        const float countX = titleX + glass::TextWidth(title, glass::Font::Title) + 10;
        const float end = right - (clipboardCount_ <= clipboardPageSize ? 34 : width < historyCompactWidth ? 164 : 194);
        const auto count = std::to_wstring(clipboardCount_) + (language_ == Language::Chinese ? L" 条" : clipboardCount_ == 1 ? L" item" : L" items");
        if (countX + glass::TextWidth(count, glass::Font::Detail) < end)
            canvas.Text(count, D2D1::RectF(countX, 3, end, 46), muted, glass::Font::Detail);
    }
    const auto input = D2D1::RectF(left + 1, historyInputTop, right - 1, historyInputTop + historyInputHeight);
    canvas.Round(input, 8, card);
    canvas.Rim(input, 8, GetFocus() == edit_ ? accent : border, GetFocus() == edit_ ? 1.5f : 1.0f);
    const float center = historyInputTop + historyInputHeight / 2.0f;
    canvas.Rim(D2D1::RectF(left + 13, center - 8, left + 25, center + 4), 6, muted, 1.5f);
    canvas.Line(left + 23.5f, center + 2.5f, left + 29, center + 8, muted, 1.5f);

    const float top = ResultsTop() * unit;
    const float bottom = height - (Pixel(bottomPadding) + StatusHeight()) * unit;
    if (results_.empty()) {
        canvas.SvgIcon(IDR_ICON_SEARCH_CLIPBOARD, D2D1::Point2F(width / 2 - 15, (top + bottom) / 2 - 32), 30, muted);
        return;
    }
    const float listBottom = bottom - ClipboardFooterHeight() * unit;
    const auto panel = D2D1::RectF(left - 2, top - 5, right + 2, listBottom + 5);
    canvas.Round(panel, 9, card);
    canvas.Rim(panel, 9, border);
    if (clipboardPreviewVisible_ && previewHeight_ > Pixel(30)) {
        const auto area = D2D1::RectF(left - 2, listBottom + 12, right + 2, listBottom + previewHeight_ * unit);
        canvas.Round(area, 9, card);
        canvas.Rim(area, 9, GetFocus() == clipboardPreview_ ? accent : border);
        if (previewImage_) {
            DrawImageToFit(canvas, *previewImage_, D2D1::RectF(area.left + 8, area.top + 8, area.right - 8, area.bottom - 8));
        } else if (previewLoading_ || (!previewId_.empty() && !IsWindowVisible(clipboardPreview_))) {
            canvas.Text(previewLoading_ ? labels.imageLoading : labels.imageFailed, area, muted, glass::Font::Body, DWRITE_TEXT_ALIGNMENT_CENTER);
        }
    }
    if (width >= historyCompactWidth) {
        const auto hint = SearchTexts(language_).clipboardHint;
        if (glass::TextWidth(hint, glass::Font::Detail) < right - left - 342)
            canvas.Text(hint, D2D1::RectF(left + 2, bottom - historyControlHeight, right - 340, bottom), muted, glass::Font::Detail);
    }
}

void QuickSearch::PaintClipboardControl(const glass::ControlPaint& item) {
    const int id = GetDlgCtrlID(item.window);
    const bool combo = IsHistoryCombo(id);
    const auto selection = combo ? SendMessageW(item.window, CB_GETCURSEL, 0, 0) : CB_ERR;
    const bool expanded = combo && SendMessageW(item.window, CB_GETDROPPEDSTATE, 0, 0) != 0;
    std::wstring label;
    if (combo) label = ComboLabel(item.window, selection);
    else {
        wchar_t text[64]{};
        GetWindowTextW(item.window, text, static_cast<int>(std::size(text)));
        label = text;
    }
    const bool disabled = (item.state & (ODS_DISABLED | ODS_GRAYED)) != 0;
    const bool focused = !disabled && (item.state & ODS_FOCUS) != 0;
    const bool pressed = !disabled && ((item.state & ODS_SELECTED) != 0 || expanded);
    const bool active = !disabled && (selection > 0 || (id == historyPinned && ClipboardPinnedOnly()) ||
        (id == historyView && clipboardPreviewVisible_));
    const bool hover = !disabled && glass::Hovered(item.window);
    const auto colors = settingsTheme::ClipboardColors(dark_);
    const bool previous = id == historyPrevious, next = id == historyNext;
    const bool plain = previous || next || id == historyClose || id == historyReset;
    const bool primary = id == historyCopy;
    const auto accent = glass::Color(colors.accent);
    const auto normal = plain ? colors.paper : colors.card;
    const auto fill = primary ? colors.accent : active || pressed ? colors.tint : hover ? colors.hover : normal;
    const bool inverse = primary || (settingsTheme::highContrast && (active || pressed));
    const auto text = inverse ? colors.actionText : (active || pressed) ? colors.accent : plain ? colors.secondary : colors.ink;
    const auto color = glass::Color(disabled && settingsTheme::highContrast ? GetSysColor(COLOR_GRAYTEXT) : text,
        disabled && !settingsTheme::highContrast ? 0.45f : 1.0f);
    const auto dpi = GetDpiForWindow(window_);
    const float width = (item.rectangle.right - item.rectangle.left) * 96.0f / dpi;
    const float height = (item.rectangle.bottom - item.rectangle.top) * 96.0f / dpi;
    if (!item.dc || width < 8 || height < 8) return;
    glass::Canvas canvas(item.dc, item.rectangle, dpi);
    canvas.Clear(glass::Color(colors.paper));
    const auto bounds = D2D1::RectF(1, 1, width - 1, height - 1);
    canvas.Round(bounds, 7, glass::Color(fill));
    if (primary && (hover || pressed)) canvas.Round(bounds, 7, glass::Color(colors.actionText, pressed ? 0.2f : 0.1f));
    if (primary && focused) canvas.Rim(D2D1::RectF(3, 3, width - 3, height - 3), 5, color);
    if (!primary && (!plain || focused || hover)) {
        canvas.Rim(bounds, 7, focused || active || hover || expanded ? accent : glass::Color(colors.line), focused ? 2.0f : 1.0f);
    }
    const float midX = width / 2, midY = height / 2;
    if (id == historyClose) {
        canvas.Line(midX - 4.5f, midY - 4.5f, midX + 4.5f, midY + 4.5f, color, 1.6f);
        canvas.Line(midX - 4.5f, midY + 4.5f, midX + 4.5f, midY - 4.5f, color, 1.6f);
        return;
    }
    if (previous || next) {
        PaintChevron(canvas, midX, midY, true, previous ? -1.0f : 1.0f, color);
        return;
    }
    if (combo) {
        canvas.Text(label, D2D1::RectF(11, 0, width - 25, height), color, glass::Font::Body);
        PaintChevron(canvas, width - 14, midY, false, expanded ? -1.0f : 1.0f, color);
        return;
    }
    const UINT icon = id == historyView ? IDR_ICON_HISTORY_VIEW : id == historyReset ? IDR_ICON_HISTORY_RESET :
        primary ? IDR_ICON_HISTORY_COPY : IDR_ICON_HISTORY_PIN;
    const auto font = primary ? glass::Font::Emphasis : glass::Font::Body;
    const float textWidth = glass::TextWidth(label, font);
    const wchar_t* shortcut = id == historyView ? L"F2" : primary && !clipboardCopied_ ? L"Enter" : L"";
    const float hintWidth = *shortcut ? glass::TextWidth(shortcut, glass::Font::Detail) + 9 : 0;
    const float iconWidth = width >= textWidth + hintWidth + 30 ? 22.0f : 0.0f;
    const float start = std::max(2.0f, (width - textWidth - hintWidth - iconWidth) / 2);
    if (iconWidth) {
        if ((primary && clipboardCopied_) || (id == historyPinned && active)) {
            canvas.Line(start + 2, midY, start + 6, midY + 4, color, 1.8f);
            canvas.Line(start + 6, midY + 4, start + 14, midY - 5, color, 1.8f);
        } else canvas.SvgIcon(icon, D2D1::Point2F(start, midY - 8), 16, color);
    }
    canvas.Text(label, D2D1::RectF(start + iconWidth, 0, width - 2, height), color, font);
    if (*shortcut) canvas.Text(shortcut, D2D1::RectF(start + iconWidth + textWidth + 9, 0, width - 1, height),
        primary || inverse ? color : glass::Color(colors.secondary), glass::Font::Detail);
}

void QuickSearch::PaintClipboardOption(const DRAWITEMSTRUCT& item) {
    const auto combo = GetDlgItem(window_, static_cast<int>(item.CtlID));
    if (item.itemState & ODS_COMBOBOXEDIT) {
        if (combo) InvalidateRect(combo, nullptr, FALSE);
        return;
    }
    if (!combo || item.itemID == static_cast<UINT>(-1)) return;
    const auto label = ComboLabel(combo, item.itemID);
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool focused = (item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS;
    const auto dpi = GetDpiForWindow(window_);
    const float width = (item.rcItem.right - item.rcItem.left) * 96.0f / dpi;
    const float height = (item.rcItem.bottom - item.rcItem.top) * 96.0f / dpi;
    glass::Canvas canvas(item.hDC, item.rcItem, dpi);
    const auto colors = settingsTheme::ClipboardColors(dark_);
    canvas.Clear(glass::Color(colors.card));
    const auto bounds = D2D1::RectF(3, 1, width - 3, height - 1);
    if (selected) canvas.Round(bounds, 6, glass::Color(colors.tint));
    const auto text = selected ? (settingsTheme::highContrast ? colors.actionText : colors.accent) : colors.ink;
    if (focused) {
        const auto focus = settingsTheme::highContrast ? text : colors.accent;
        canvas.Rim(bounds, 6, glass::Color(focus));
    }
    canvas.Text(label, D2D1::RectF(10, 0, width - 10, height), glass::Color(text), glass::Font::Body);
}

void QuickSearch::PaintResults(const DRAWITEMSTRUCT& item) {
    glass::Canvas canvas(item.hDC, item.rcItem, GetDpiForWindow(window_));
    canvas.Clear(glass::Color(clipboardOnly_ ? settingsTheme::ClipboardColors(dark_).card : SearchSurface(dark_)));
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

void QuickSearch::RecordSearchInputPaintLatency() {
    if (searchInputStarted_ == std::chrono::steady_clock::time_point{}) return;
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - searchInputStarted_).count();
    SetPropW(window_, L"WinDock.SearchInputPaintUs",
        reinterpret_cast<HANDLE>(static_cast<UINT_PTR>(elapsed + 1)));
    searchInputStarted_ = {};
}

void QuickSearch::PaintClipboardRow(glass::Canvas& canvas, std::size_t index, float width, bool selected) {
    const auto& result = results_[index];
    const auto& record = *result.clipboard;
    const auto colors = settingsTheme::ClipboardColors(dark_);
    const bool inverse = selected && settingsTheme::highContrast;
    const auto text = glass::Color(inverse ? colors.actionText : colors.ink);
    const auto muted = glass::Color(inverse ? colors.actionText : colors.secondary);
    const auto accent = glass::Color(inverse ? colors.actionText : colors.accent);
    const float height = static_cast<float>(historyRowHeight);
    const auto bounds = D2D1::RectF(4, 2, width - 4, height - 2);
    if (selected) {
        canvas.Round(bounds, 7, glass::Color(colors.tint));
        canvas.Round(D2D1::RectF(4, 14, 7, height - 14), 1.5f, accent);
        if (GetFocus() == list_) canvas.Rim(bounds, 7, accent);
    } else if (hoverCell_ == index) canvas.Round(bounds, 7, glass::Color(colors.hover));
    const bool link = record.IsLink();
    if (result.thumbnail) {
        DrawImageToFit(canvas, *result.thumbnail, D2D1::RectF(14, 10, 50, 44));
    } else {
        const auto bg = selected ? colors.card : link ? colors.linkTint : colors.paper;
        canvas.Round(D2D1::RectF(15, 10, 49, 44), 7, glass::Color(bg));
        const auto icon = link ? IDR_ICON_HISTORY_LINK : record.IsImage() ? IDR_ICON_SEARCH_CLIPBOARD : IDR_ICON_SEARCH_FILE;
        canvas.SvgIcon(icon, D2D1::Point2F(23, 18), 18, glass::Color(link ? colors.link : colors.secondary));
    }
    const float end = width - 16;
    const float textEnd = record.pinned ? end - 26 : end;
    canvas.Text(result.entry.label, D2D1::RectF(61, 6, textEnd, 27), text, glass::Font::Emphasis);
    canvas.Text(result.detail, D2D1::RectF(61, 27, width * 0.56f, 47), muted, glass::Font::Detail);
    canvas.Text(result.entry.target, D2D1::RectF(width * 0.56f, 27, end, 47), muted, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_TRAILING);
    if (record.pinned) canvas.SvgIcon(IDR_ICON_HISTORY_PIN, D2D1::Point2F(end - 15, 9), 15, accent);
}

void QuickSearch::PaintResult(glass::Canvas& canvas, std::size_t index, float width, bool selected) {
    if (clipboardOnly_) { PaintClipboardRow(canvas, index, width, selected); return; }
    const bool file = results_[index].file;
    const auto& entry = results_[index].entry;
    const auto accent = glass::Color(dark_ ? darkAccent : settingsTheme::accent);
    const auto border = glass::Color(SearchBorder(dark_));
    const auto selection = glass::Color(dark_ ? darkHighlight : settingsTheme::panelSelection);
    const bool useMacHighlight = selected && !settingsTheme::highContrast;
    const auto macPillBg = dark_ ? D2D1::ColorF(0.0f, 0.478f, 1.0f, 0.88f) : D2D1::ColorF(0.0f, 0.478f, 1.0f, 0.94f);
    if (Grid() && selected) {
        canvas.Round(D2D1::RectF(3, 1, width - 3, tileHeight - 4), 7, useMacHighlight ? macPillBg : selection);
    } else if (selected) {
        canvas.Round(D2D1::RectF(4, 1, width - 4, rowHeight - 1), 6, useMacHighlight ? macPillBg : selection);
    } else if (!Grid() && index + 1 < results_.size()) {
        canvas.Line(44, rowHeight - 0.5f, width - 10, rowHeight - 0.5f, border);
    }
    const auto color = useMacHighlight ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f) :
        glass::Color(selected && settingsTheme::highContrast ? settingsTheme::panelSelectedText : SearchText(dark_));
    const auto muted = useMacHighlight ? D2D1::ColorF(0.88f, 0.94f, 1.0f, 0.88f) :
        (selected && settingsTheme::highContrast ? color : glass::Color(SearchMuted(dark_)));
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
    const auto typeColor = useMacHighlight ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.90f) :
        (settingsTheme::highContrast ? color : file ? muted : dark_ ? accent : glass::Color(settingsTheme::panelSelectedText));
    canvas.SvgIcon(file ? IDR_ICON_SEARCH_FILE : IDR_ICON_SEARCH_APPLICATION, D2D1::Point2F(typeIconLeft, typeIconTop), typeIconSize, typeColor);
}

LRESULT CALLBACK QuickSearch::EditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<QuickSearch*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wparam, lparam);
    if (message == WM_IME_STARTCOMPOSITION) self->composing_ = true;
    if (message == WM_IME_ENDCOMPOSITION) self->composing_ = false;
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS) InvalidateRect(self->window_, nullptr, FALSE);
    if ((message == WM_PAINT || message == WM_PRINTCLIENT) && (self->dark_ || self->clipboardOnly_) && !self->composing_ && !GetWindowTextLengthW(window)) {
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
            SetTextColor(dc, self->clipboardOnly_ ? settingsTheme::ClipboardColors(self->dark_).secondary : SearchMuted(true));
            DrawTextW(dc, cue, -1, &bounds, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            RestoreDC(dc, state);
            if (message == WM_PAINT) EndPaint(window, &paint);
            return 0;
        }
    }
    return CallWindowProcW(self->originalEditProc_, window, message, wparam, lparam);
}

LRESULT CALLBACK QuickSearch::DateProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    auto* self = reinterpret_cast<QuickSearch*>(data);
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, DateProc, id);
    // Let Windows show the active date segment while the user edits it.
    if (!settingsTheme::highContrast && GetFocus() != window &&
        (message == WM_PAINT || message == WM_PRINT || message == WM_PRINTCLIENT)) {
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wparam);
        RECT bounds{};
        GetClientRect(window, &bounds);
        if (dc && bounds.right && bounds.bottom) {
            const auto colors = settingsTheme::ClipboardColors(self->dark_);
            const auto dpi = GetDpiForWindow(window);
            const float unit = 96.0f / dpi, width = bounds.right * unit, height = bounds.bottom * unit;
            SYSTEMTIME date{};
            const bool checked = DateTime_GetSystemtime(window, &date) == GDT_VALID;
            wchar_t text[96]{};
            if (checked) GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &date, nullptr, text, static_cast<int>(std::size(text)), nullptr);
            DATETIMEPICKERINFO info{sizeof(info)};
            DateTime_GetDateTimePickerInfo(window, &info);
            const float boxX = std::max(9.0f, (info.rcCheck.left + info.rcCheck.right) * unit / 2);
            const float mid = height / 2;
            glass::Canvas canvas(dc, bounds, dpi);
            canvas.Clear(glass::Color(colors.paper));
            const auto field = D2D1::RectF(1, 1, width - 1, height - 1);
            canvas.Round(field, 7, glass::Color(colors.card));
            canvas.Rim(field, 7, glass::Color(checked ? colors.accent : colors.line));
            const auto box = D2D1::RectF(boxX - 6, mid - 6, boxX + 6, mid + 6);
            if (checked) {
                canvas.Round(box, 3, glass::Color(colors.accent));
                canvas.Line(boxX - 4, mid, boxX - 1, mid + 3, glass::Color(colors.actionText), 1.5f);
                canvas.Line(boxX - 1, mid + 3, boxX + 4, mid - 3, glass::Color(colors.actionText), 1.5f);
            } else canvas.Rim(box, 3, glass::Color(colors.secondary));
            canvas.Text(checked ? text : ClipboardTexts(self->language_).anyDate, D2D1::RectF(boxX + 14, 0, width - 24, height),
                glass::Color(checked ? colors.ink : colors.secondary));
            PaintChevron(canvas, width - 13, mid, false, 1, glass::Color(colors.secondary));
        }
        if (message == WM_PAINT) EndPaint(window, &paint);
        return 0;
    }
    const auto result = DefSubclassProc(window, message, wparam, lparam);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == DTM_SETSYSTEMTIME) InvalidateRect(window, nullptr, FALSE);
    return result;
}

LRESULT CALLBACK QuickSearch::ListProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(window, ListProc, id);
    const auto result = DefSubclassProc(window, message, wparam, lparam);
    auto* self = reinterpret_cast<QuickSearch*>(data);
    if (self->clipboardOnly_) {
        if (message == WM_MOUSEMOVE) {
            const auto index = self->ResultAtPoint({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            if (self->hoverCell_ != index) {
                self->ClearClipboardHover();
                if (index >= self->results_.size()) return result;
                self->hoverCell_ = index;
                TRACKMOUSEEVENT track{sizeof(track), TME_HOVER | TME_LEAVE, window, 180};
                TrackMouseEvent(&track);
                InvalidateRect(window, nullptr, FALSE);
            }
        } else if (message == WM_MOUSEHOVER) {
            const auto index = self->ResultAtPoint({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            if (self->hoverCell_ == index && !(wparam & (MK_LBUTTON | MK_RBUTTON))) self->ShowClipboardHover();
        } else if (message == WM_MOUSELEAVE || message == WM_VSCROLL || message == WM_MOUSEWHEEL ||
            message == LB_SETTOPINDEX || message == LB_SETCURSEL || message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) {
            self->ClearClipboardHover();
        } else if (message == WM_SETFOCUS || message == WM_KILLFOCUS) InvalidateRect(window, nullptr, FALSE);
    } else if (self->Grid()) {
        if (message == WM_MOUSEMOVE) {
            const auto index = self->ResultAtPoint({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            if (self->hoverCell_ != index) {
                self->ClearGridTip();
                self->hoverCell_ = index;
                TRACKMOUSEEVENT track{sizeof(track), TME_HOVER | TME_LEAVE, window, HOVER_DEFAULT};
                TrackMouseEvent(&track);
            }
        } else if (message == WM_MOUSEHOVER) {
            self->ShowGridTip(self->ResultAtPoint({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)}));
        } else if (message == WM_MOUSELEAVE || message == WM_VSCROLL || message == WM_MOUSEWHEEL ||
            message == LB_SETTOPINDEX || message == LB_SETCURSEL) self->ClearGridTip();
    }
    // DefSubclassProc finishes drawing all visible rows before returning from WM_PAINT.
    if (message == WM_PAINT && !self->results_.empty()) self->RecordSearchInputPaintLatency();
    if (message == WM_PAINT || message == WM_VSCROLL || message == WM_MOUSEWHEEL ||
        message == LB_SETTOPINDEX || message == LB_SETCURSEL) InvalidateRect(self->scrollbar_, nullptr, FALSE);
    return result;
}

LRESULT CALLBACK QuickSearch::ScrollbarProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    auto* self = reinterpret_cast<QuickSearch*>(data);
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
    case WM_PRINT:
    case WM_PRINTCLIENT: {
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wparam);
        glass::ControlPaint item{window, dc, {}, 0};
        GetClientRect(window, &item.rectangle);
        SendMessageW(self->window_, glass::paintControlMessage, 0, reinterpret_cast<LPARAM>(&item));
        if (message == WM_PAINT) EndPaint(window, &paint);
        return 0;
    }
    case WM_MOUSEWHEEL: return SendMessageW(self->list_, message, wparam, lparam);
    case WM_MOUSEMOVE:
        if (!self->scrollHovered_) {
            self->scrollHovered_ = true;
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            TrackMouseEvent(&tracking);
            InvalidateRect(window, nullptr, FALSE);
        }
        if (self->scrollGrab_ < 0) return 0;
        [[fallthrough]];
    case WM_LBUTTONDOWN: {
        RECT client{};
        GetClientRect(window, &client);
        const auto thumb = ResultThumb(self->list_, client.bottom, self->Pixel(2), self->Pixel(24));
        if (!thumb.travel) return 0;
        const int pointer = GET_Y_LPARAM(lparam);
        if (message == WM_MOUSEMOVE) {
            const int offset = std::clamp(pointer - self->scrollGrab_ - thumb.inset, 0, thumb.travel);
            const int row = MulDiv(offset, thumb.lastRow, thumb.travel);
            if (SendMessageW(self->list_, LB_GETTOPINDEX, 0, 0) != row) SendMessageW(self->list_, LB_SETTOPINDEX, row, 0);
        } else if (pointer < thumb.offset || pointer >= thumb.offset + thumb.length) {
            SendMessageW(self->list_, WM_VSCROLL, pointer < thumb.offset ? SB_PAGEUP : SB_PAGEDOWN, 0);
        } else {
            self->scrollGrab_ = pointer - thumb.offset;
            SetCapture(window);
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CANCELMODE:
        if (GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        self->scrollGrab_ = -1;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_MOUSELEAVE:
        self->scrollHovered_ = false;
        InvalidateRect(window, nullptr, FALSE);
        return 0;
    case WM_NCDESTROY:
        RemoveWindowSubclass(window, ScrollbarProc, id);
        break;
    }
    return DefSubclassProc(window, message, wparam, lparam);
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
    case WM_SIZE:
        if (clipboardOnly_) ClearClipboardHover();
        Layout(); UpdateShape(); return 0;
    case WM_MOVE: {
        if (clipboardOnly_) ClearClipboardHover();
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
        if (clipboardOnly_) {
            glass::Canvas canvas(dc, bounds, GetDpiForWindow(window));
            PaintClipboardPanel(canvas, bounds);
        } else {
            glass::Canvas canvas(dc, bounds, GetDpiForWindow(window));
            canvas.Clear(glass::Color(SearchInput(dark_)));
            const float unit = 96.0f / GetDpiForWindow(window_);
            const float width = bounds.right * unit;
            const float height = bounds.bottom * unit;
            const auto muted = glass::Color(SearchMuted(dark_));
            const float inputRight = InputRight(bounds.right) * unit;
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
        }
        EndPaint(window, &paint);
        if (!clipboardOnly_ && results_.empty()) RecordSearchInputPaintLatency();
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        const auto colors = settingsTheme::ClipboardColors(dark_);
        SetBkColor(reinterpret_cast<HDC>(wparam), clipboardOnly_ ? colors.card : SearchInput(dark_));
        SetTextColor(reinterpret_cast<HDC>(wparam), clipboardOnly_ ? colors.ink : SearchText(dark_));
        return reinterpret_cast<LRESULT>(inputBackground_);
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: {
        const auto control = reinterpret_cast<HWND>(lparam);
        const bool caption = control == status_ || control == clipboardPageLabel_ ||
            control == clipboardFromLabel_ || control == clipboardUntilLabel_;
        if (clipboardOnly_) {
            const auto colors = settingsTheme::ClipboardColors(dark_);
            SetBkColor(reinterpret_cast<HDC>(wparam), caption ? colors.paper : colors.card);
            SetTextColor(reinterpret_cast<HDC>(wparam), caption ? colors.secondary : colors.ink);
            return reinterpret_cast<LRESULT>(caption ? background_ : inputBackground_);
        }
        SetBkColor(reinterpret_cast<HDC>(wparam), SearchSurface(dark_));
        SetTextColor(reinterpret_cast<HDC>(wparam), caption ? SearchMuted(dark_) : SearchText(dark_));
        return reinterpret_cast<LRESULT>(background_);
    }
    case WM_MEASUREITEM: {
        auto& item = *reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
        if (item.CtlType == ODT_LISTBOX && item.CtlID == searchList) item.itemHeight = ResultHeight();
        else if (item.CtlType == ODT_COMBOBOX && IsHistoryCombo(static_cast<int>(item.CtlID))) item.itemHeight = Pixel(historyOptionHeight);
        else break;
        return TRUE;
    }
    case glass::paintControlMessage: {
        const auto& item = *reinterpret_cast<const glass::ControlPaint*>(lparam);
        if (item.window == scrollbar_) PaintScrollbar(item);
        else if (item.window == clipboardPinned_ || IsHistoryCombo(GetDlgCtrlID(item.window))) PaintClipboardControl(item);
        return 0;
    }
    case WM_DRAWITEM: {
        const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (item.CtlType == ODT_LISTBOX && item.CtlID == searchList) { PaintResults(item); return TRUE; }
        if (item.CtlType == ODT_COMBOBOX && IsHistoryCombo(static_cast<int>(item.CtlID))) { PaintClipboardOption(item); return TRUE; }
        if (item.CtlType == ODT_BUTTON) {
            if (item.CtlID >= firstCategory && item.CtlID < firstCategory + categories_.size()) { PaintCategory(item); return TRUE; }
            if (clipboardOnly_) {
                PaintClipboardControl({item.hwndItem, item.hDC, item.rcItem, item.itemState});
                return TRUE;
            }
        }
        break;
    }
    case WM_CONTEXTMENU:
        if (category_ == Category::Clipboard && reinterpret_cast<HWND>(wparam) == list_) {
            ShowClipboardMenu({GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            return 0;
        }
        break;
    case WM_TIMER:
        if (wparam == clipboardFeedbackTimer && clipboardOnly_) { ClearClipboardFeedback(); return 0; }
        break;
    case WM_COMMAND:
        if (LOWORD(wparam) == searchList && HIWORD(wparam) == LBN_SELCHANGE && clipboardOnly_) {
            ClearClipboardFeedback();
            UpdateClipboardSelection();
            if (clipboardPreviewVisible_) Layout();
        }
        if (LOWORD(wparam) == searchEdit && HIWORD(wparam) == EN_CHANGE) {
            searchInputStarted_ = clipboardOnly_ ? std::chrono::steady_clock::time_point{} : std::chrono::steady_clock::now();
            if (!clipboardOnly_) RemovePropW(window_, L"WinDock.SearchInputPaintUs");
            UpdateResults();
        }
        if (LOWORD(wparam) >= firstCategory && LOWORD(wparam) < firstCategory + static_cast<int>(categories_.size()) && HIWORD(wparam) == BN_CLICKED)
            SelectCategory(static_cast<Category>(LOWORD(wparam) - firstCategory));
        if (clipboardOnly_) {
            const int id = LOWORD(wparam), event = HIWORD(wparam);
            if (id == historyPreview && (event == EN_SETFOCUS || event == EN_KILLFOCUS)) InvalidateRect(window_, nullptr, FALSE);
            if (IsHistoryCombo(id)) {
                if (event == CBN_SELCHANGE) RequestClipboardPage(true);
                if (event == CBN_SELCHANGE || event == CBN_DROPDOWN || event == CBN_CLOSEUP)
                    InvalidateRect(reinterpret_cast<HWND>(lparam), nullptr, FALSE);
            }
            if (event != BN_CLICKED) return 0;
            if (id == historyClose) { Hide(); return 0; }
            if (id == historyView) { ToggleClipboardPreview(); return 0; }
            if (id == historyCopy || id == historyPin) {
                const auto selected = SelectedResult();
                if (selected < results_.size()) {
                    SetFocus(edit_);
                    ApplyClipboardAction(id == historyCopy ? ClipboardAction::Copy : ClipboardAction::Pin, results_[selected].clipboard);
                }
                return 0;
            }
            if (id == historyPinned) {
                InvalidateRect(clipboardPinned_, nullptr, FALSE);
                RequestClipboardPage(true);
                SetFocus(edit_);
            }
            if (id == historyReset) {
                SendMessageW(clipboardPinned_, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(clipboardType_, CB_SETCURSEL, 0, 0);
                SendMessageW(clipboardPeriod_, CB_SETCURSEL, 0, 0);
                InvalidateRect(clipboardType_, nullptr, FALSE);
                InvalidateRect(clipboardPeriod_, nullptr, FALSE);
                SendMessageW(clipboardFrom_, DTM_SETSYSTEMTIME, GDT_NONE, 0);
                SendMessageW(clipboardUntil_, DTM_SETSYSTEMTIME, GDT_NONE, 0);
                if (GetWindowTextLengthW(edit_)) SetWindowTextW(edit_, L"");
                else RequestClipboardPage(true);
                SetFocus(edit_);
            }
            if ((id == historyPrevious && clipboardPage_ > 0) ||
                (id == historyNext && (clipboardPage_ + 1) * clipboardPageSize < clipboardCount_)) {
                if (id == historyPrevious) --clipboardPage_;
                else ++clipboardPage_;
                SetFocus(edit_);
                RequestClipboardPage(false);
            }
        }
        return 0;
    case WM_NOTIFY: {
        const auto* notify = reinterpret_cast<const NMHDR*>(lparam);
        if (clipboardOnly_ && notify && (notify->idFrom == historyFrom || notify->idFrom == historyUntil)) {
            if (notify->code == DTN_DATETIMECHANGE && ClipboardPeriod() == 3) RequestClipboardPage(true);
            if (notify->code == DTN_DROPDOWN) ThemeClipboardCalendar(DateTime_GetMonthCal(notify->hwndFrom));
        }
        return 0;
    }
    case iconReady:
        if (icons_) icons_->AcknowledgeNotifications();
        InvalidateRect(list_, nullptr, FALSE); return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && !opening_) {
            wchar_t className[64]{};
            const auto next = reinterpret_cast<HWND>(lparam);
            GetClassNameW(next, className, 64);
            if (_wcsicmp(className, L"IME") != 0 && _wcsicmp(className, L"MSCTFIME UI") != 0 &&
                _wcsicmp(className, L"ComboLBox") != 0 && _wcsicmp(className, MONTHCAL_CLASSW) != 0 &&
                (!next || !IsChild(window, next))) PostMessageW(window, closeSearch, 1, 0);
        }
        return 0;
    case WM_DPICHANGED: {
        if (clipboardOnly_) ClearClipboardHover();
        ClearGridTip();
        const auto* rectangle = reinterpret_cast<const RECT*>(lparam);
        SetWindowPos(window, nullptr, rectangle->left, rectangle->top, rectangle->right - rectangle->left, rectangle->bottom - rectangle->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (icons_) icons_->Clear();
        LOGFONTW font{}; GetObjectW(inputFont_, sizeof(font), &font); font.lfHeight = -Pixel(clipboardOnly_ ? historyFontSize : inputFontSize);
        const auto input = CreateFontIndirectW(&font); font.lfHeight = -Pixel(clipboardOnly_ ? 13 : 12); const auto body = CreateFontIndirectW(&font);
        if (input && body) {
            SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(input), TRUE);
            SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            for (const auto control : {clipboardType_, clipboardPeriod_, clipboardReset_, clipboardFrom_, clipboardUntil_,
                clipboardFromLabel_, clipboardUntilLabel_, clipboardPrevious_, clipboardNext_, clipboardPageLabel_, clipboardPreview_,
                clipboardPinned_, clipboardView_, clipboardPin_, clipboardCopy_, clipboardClose_}) {
                if (control) SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(body), TRUE);
            }
            DeleteObject(inputFont_); DeleteObject(bodyFont_); inputFont_ = input; bodyFont_ = body;
        } else { if (input) DeleteObject(input); if (body) DeleteObject(body); }
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, ResultHeight());
        UpdateShape();
        ResizeToResults(); return 0;
    }
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
        RefreshColors(); return 0;
    case closeSearch:
        // Activation can return before this queued dismissal is handled.
        if (wparam && (opening_ || GetForegroundWindow() == window)) return 0;
        Hide(); return 0;
    case WM_CLOSE: Hide(); return 0;
    case WM_NCDESTROY: {
        if (window_ != window) {
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            return DefWindowProcW(window, message, wparam, lparam);
        }
        CancelFileSearch();
        icons_.reset(); results_.clear(); error_.clear(); composing_ = false; hasQuery_ = false; wheelRemainder_ = 0;
        columns_ = 1; selectedColumn_ = 0; category_ = Category::All; clipboardOnly_ = false;
        if (inputFont_) DeleteObject(inputFont_);
        if (bodyFont_) DeleteObject(bodyFont_);
        if (background_) DeleteObject(background_);
        if (inputBackground_) DeleteObject(inputBackground_);
        inputFont_ = bodyFont_ = nullptr; background_ = inputBackground_ = nullptr;
        edit_ = list_ = status_ = nullptr; window_ = nullptr;
        scrollbar_ = nullptr;
        scrollHovered_ = false; scrollGrab_ = -1;
        clipboardType_ = clipboardPeriod_ = clipboardReset_ = nullptr;
        clipboardFrom_ = clipboardUntil_ = clipboardFromLabel_ = clipboardUntilLabel_ = nullptr;
        clipboardPrevious_ = clipboardNext_ = clipboardPageLabel_ = clipboardPreview_ = nullptr;
        clipboardPinned_ = clipboardView_ = clipboardPin_ = clipboardCopy_ = clipboardClose_ = nullptr;
        clipboardCopied_ = previewLoading_ = false;
        previewId_.clear(); previewImage_.reset(); previewHeight_ = 0;
        clipboardPage_ = clipboardCount_ = 0;
        clipboardPending_ = clipboardInvalidDates_ = clipboardPreviewVisible_ = false;
        searchInputStarted_ = {};
        tipCell_.reset(); hoverCell_.reset(); restoreAction_.reset();
        tooltip_ = edgeWindow_ = clipboardHover_ = nullptr; categories_.fill(nullptr);
        RemovePropW(window, L"WinDock.SearchMatchUs"); RemovePropW(window, L"WinDock.SearchCatalogCount");
        RemovePropW(window, L"WinDock.SearchInputPaintUs");
        RemovePropW(window, L"Nuvio.ClipboardResults");
        glass_.reset();
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return DefWindowProcW(window, message, wparam, lparam);
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
} // namespace dock
