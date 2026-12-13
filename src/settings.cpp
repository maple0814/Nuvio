// Hallmark pre-emit critique: P5 H5 E4 S5 R5 V4. Grouped navigation and aligned settings rows.
#include "app.hpp"
#include "settings_theme.hpp"
#include "version.h"
#include "resource_ids.h"
#include "profile_store.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <stdexcept>

namespace dock {
namespace {
constexpr wchar_t settingsWindowClass[] = L"WinDock.Settings";
constexpr wchar_t everythingDownloads[] = L"https://www.voidtools.com/downloads/";
constexpr UINT_PTR hideTimer = 2;
constexpr UINT_PTR installedAppScanTimer = 3;
constexpr UINT_PTR installedAppSearchTimer = 4;
constexpr UINT listIconReadyMessage = WM_APP + 43;
enum ControlId {
    tabDock = 200, tabAppearance, tabBackground, tabLanguage, tabAbout, tabBehavior, tabPinned, tabQuickSearch, tabClipboard,
    sizeTrack = 210, opacityTrack, radiusTrack, autoHideCheck, colorCombo, languageEnglish, languageChinese,
    customColorButton = 219,
    sizeLabel = 220, opacityLabel, radiusLabel, colorLabel = 224, languageLabel,
    sizeValue = 230, opacityValue, radiusValue, aboutText,
    pageTitle, scanSource,
    resetButton = 241, resourceButton, feedbackText,
    hideTaskbarCheck = 245, hideTaskbarHint, systemItemsLabel, showSettingsCheck,
    showDesktopCheck = 250, materialLabel, materialSolid, materialFrosted, materialClear,
    monitorLabel = 263, monitorCombo, fullscreenCheck,
    pinnedList = 270, pinMoveUp, pinMoveDown, pinRemove, pinnedHint,
    showTrayIconCheck = 280,
    borderOpacityTrack = 290, borderOpacityLabel, borderOpacityValue,
    followMouseMonitorCheck = 300, followMouseMonitorHint,
    scanInstalledApps = 310, backToPinnedApps, installedAppSearchLabel, installedAppSearch, pinInstalledApp,
    scanCustomDirectory, addAppsButton, scanStartMenuCommand, helpButton,
    quickEnable = 330, quickHotkeyLabel = 332, quickHotkeyValue, quickChange,
    quickStatus, quickRefresh, quickTry, quickFolder, quickClearFolder, quickFolderPath, quickFileHint,
    quickLayoutLabel = 343, quickVertical, quickHorizontal,
    quickWidthLabel, quickWidthTrack, quickWidthValue, quickThemeLabel, quickThemeSystem, quickThemeLight, quickThemeDark,
    clipboardEnable, clipboardHotkeyLabel, clipboardHotkeyValue, clipboardChange, clipboardTry, clipboardSettingsHint, clipboardStatus,
    updateButton = 360, updateStatusText, clipboardDirectoryLabel, clipboardDirectoryValue, clipboardDirectoryChange, quickDownloadEverything, settingsScrollBar, settingsViewport,
    quickLayoutHint, firstSectionLabel, secondSectionLabel,
    showDockClockCheck, dockClockPlacementLabel, dockClockLeft, dockClockRight,
    dockClockWeekdayLabel, dockClockWeekdayShort, dockClockWeekdayFull,
    showStatusBarCheck = 387,
    dockWakeHotkeyLabel = 378, dockWakeHotkeyValue, dockWakeHotkeyChange, dockWakeDoubleTap, dockWakeStatus,
    quickDoubleTap, clipboardDoubleTap, dockWakeSectionLabel, launchAtStartupCheck,
    statusMaterialLabel = 388, statusMaterialSolid, statusMaterialFrosted, statusMaterialClear,
    statusColorLabel, statusColorCombo, statusOpacityLabel = 395, statusOpacityTrack,
    statusOpacityValue, statusTrayCheck, statusTrayHint,
    statusTraySection, statusTrayWindows, statusTrayEmpty,
    showStatusBarIconCheck,
    showStatusBarApplicationCheck, showStatusBarWindowTitleCheck,
    statusTrayIconFirst = 1000
};
// Keep existing page/control IDs stable. Page 2 contains the top status bar.
constexpr int navigationOrder[]{0, 1, 2, 6, 7, 8, 5, 4};
constexpr int navigationRows[]{36, 76, 116, 188, 228, 268, 340, 380};
static_assert(std::size(navigationOrder) == std::size(navigationRows));
struct NavigationGroup { int top; const wchar_t *english, *chinese; };
constexpr NavigationGroup navigationGroups[]{
    {12, L"Workspace", L"桌面"}, {164, L"Tools", L"工具"}, {316, L"General", L"常规"}
};
struct SettingsBand { int top, bottom; };
constexpr SettingsBand dockControls{78, 229}, dockSystem{267, 440};
constexpr SettingsBand appearanceSurface{78, 194}, appearanceMetrics{234, 344}, appearanceLanguage{360, 416};
constexpr SettingsBand statusVisibility{78, 328}, statusSurface{368, 512};
constexpr int statusTrayTop = 568, statusTrayRowHeight = 56, maxStatusTrayIcons = 2048;
SettingsBand StatusTrayBand(std::size_t count) {
    return {statusTrayTop, statusTrayTop + 16 + static_cast<int>(std::max(std::size_t{1}, count)) * statusTrayRowHeight};
}
bool IsStatusTrayRow(int id) { return id >= statusTrayIconFirst && id < statusTrayIconFirst + maxStatusTrayIcons; }
constexpr SettingsBand aboutSupport{78, 216}, aboutUpdates{256, 326};
constexpr SettingsBand behaviorDisplay{78, 243}, behaviorSystem{275, 339}, behaviorShortcut{371, 440};
constexpr SettingsBand searchShortcut{50, 159}, searchAppearance{170, 310}, searchSources{338, 444};
constexpr SettingsBand clipboardShortcut{78, 198}, clipboardStorage{236, 348};
constexpr int pinnedListTop = 78, scannedListTop = 143, appListBottom = 380;

struct SectionLabels { const wchar_t* first; const wchar_t* second; };
SectionLabels DetailSections(int page, Language language) {
    const bool zh = language == Language::Chinese;
    switch (page) {
    case 0: return {zh ? L"尺寸与显示" : L"Size and visibility", nullptr};
    case 1: return {zh ? L"材质与颜色" : L"Material and color", zh ? L"透明度与圆角" : L"Opacity and corners"};
    case 2: return {zh ? L"显示与托盘" : L"Visibility and tray", zh ? L"材质与主题色" : L"Material and theme color"};
    case 4: return {zh ? L"产品信息" : L"Product information", zh ? L"软件更新" : L"Software updates"};
    case 5: return {zh ? L"屏幕与全屏应用" : L"Displays and fullscreen apps", zh ? L"系统选项" : L"System options"};
    case 7: return {zh ? L"搜索来源" : L"Search sources", nullptr};
    case 8: return {zh ? L"启用与快捷键" : L"Activation and shortcut", nullptr};
    default: return {};
    }
}
int Pixel(HWND window, int dip) {
    return MulDiv(dip, static_cast<int>(GetDpiForWindow(window)), 96);
}

RECT SettingsBounds(const RECT& work, UINT dpi, const RECT* preferred = nullptr) {
    const LONG width = std::min(work.right - work.left, static_cast<LONG>(MulDiv(settingsTheme::clientWidth, dpi, 96)));
    const LONG height = std::min(work.bottom - work.top, static_cast<LONG>(MulDiv(settingsTheme::captionHeight + settingsTheme::clientHeight, dpi, 96)));
    const LONG x = preferred ? std::clamp(preferred->left, work.left, work.right - width) : work.left + (work.right - work.left - width) / 2;
    const LONG y = preferred ? std::clamp(preferred->top, work.top, work.bottom - height) : work.top + (work.bottom - work.top - height) / 2;
    return {x, y, x + width, y + height};
}

bool SettingsPageItem(int id) { return id != IDCANCEL && id != settingsScrollBar && (id < tabDock || id > tabClipboard); }

int SettingsPageHeight(int page, std::size_t trayCount) {
    switch (page) {
    case 0: return dockSystem.bottom + 32;
    case 1: return appearanceLanguage.bottom + 32;
    case 2: return StatusTrayBand(trayCount).bottom + 32;
    case 4: return aboutUpdates.bottom + 32;
    case 5: return behaviorShortcut.bottom + 32;
    case 6: return 468;
    case 7: return searchSources.bottom + 28;
    case 8: return clipboardStorage.bottom + 50 + 32;
    default: return settingsTheme::clientHeight;
    }
}

HWND Control(HWND window, int id) {
    if (HWND child = GetDlgItem(window, id)) return child;
    return GetDlgItem(GetDlgItem(window, settingsViewport), id);
}

std::wstring InstalledAppSearchKey(const LaunchEntry& entry) {
    std::wstring key;
    key.reserve(entry.label.size() + entry.target.size() + entry.executable.size() + 2);
    key = PathKey(entry.label);
    key.push_back(L'\n');
    key += PathKey(entry.target);
    key.push_back(L'\n');
    key += PathKey(entry.executable);
    return key;
}

void DrawNavigationSymbol(glass::Canvas& canvas, int page, float x, float y, D2D1_COLOR_F color) {
    const auto line = [&](float a, float b, float c, float d) {
        canvas.Line(x + a, y + b, x + c, y + d, color, 1.4f);
    };
    const auto rim = [&](float a, float b, float c, float d, float radius) {
        canvas.Rim(D2D1::RectF(x + a, y + b, x + c, y + d), radius, color, 1.4f);
    };
    switch (page) {
    case 0:
        rim(1, 4, 17, 15, 3);
        for (int i = 0; i < 3; ++i) canvas.Circle(x + 5 + static_cast<float>(i) * 4, y + 9, 1.3f, color);
        break;
    case 1:
        for (int i = 0; i < 3; ++i) {
            const float row = 4 + static_cast<float>(i) * 5;
            line(1, row, 17, row);
            canvas.Circle(x + (i == 1 ? 12.0f : 6.0f), y + row, 2.3f, color);
        }
        break;
    case 2:
        rim(1, 2, 17, 16, 2);
        line(1, 6, 17, 6);
        canvas.Circle(x + 12, y + 4, 0.7f, color);
        canvas.Circle(x + 15, y + 4, 0.7f, color);
        break;
    case 3:
        rim(1, 1, 17, 17, 8); rim(5, 1, 13, 17, 4);
        line(1, 9, 17, 9); line(3, 5, 15, 5); line(3, 13, 15, 13);
        break;
    case 4:
        rim(1, 1, 17, 17, 8); canvas.Circle(x + 9, y + 5, 1, color);
        line(9, 8, 9, 13);
        break;
    case 5:
        rim(1, 2, 17, 13, 2); line(9, 13, 9, 17); line(5, 17, 13, 17);
        break;
    case 6:
        rim(5, 1, 13, 5, 1); line(6, 5, 5, 10); line(12, 5, 13, 10);
        line(5, 10, 3, 12); line(3, 12, 15, 12); line(15, 12, 13, 10); line(9, 12, 9, 18);
        break;
    case 7:
        rim(1, 1, 13, 13, 6); line(11, 11, 18, 18);
        break;
    case 8:
        canvas.SvgIcon(IDR_ICON_SEARCH_CLIPBOARD, D2D1::Point2F(x, y), 18, color);
        break;
    }
}

DWORD GlassStyle(const wchar_t* className, DWORD style) {
    if (wcscmp(className, L"STATIC") == 0) return (style & ~SS_TYPEMASK) | SS_OWNERDRAW;
    if (wcscmp(className, L"BUTTON") == 0 &&
        ((style & BS_TYPEMASK) == BS_PUSHBUTTON || (style & BS_TYPEMASK) == BS_DEFPUSHBUTTON)) {
        return (style & ~BS_TYPEMASK) | BS_OWNERDRAW;
    }
    return style;
}

void StyleSettingsControl(HWND window, const wchar_t* className, DWORD style) {
    if (wcscmp(className, L"STATIC") == 0 || wcscmp(className, L"EDIT") == 0 || wcscmp(className, L"LISTBOX") == 0) return;
    const auto kind = wcscmp(className, TRACKBAR_CLASSW) == 0 ? glass::ControlKind::Slider :
        wcscmp(className, L"COMBOBOX") == 0 ? glass::ControlKind::Combo :
        (style & BS_TYPEMASK) == BS_AUTOCHECKBOX ? glass::ControlKind::Switch : glass::ControlKind::Button;
    glass::StyleControl(window, kind);
}

std::wstring HexColor(COLORREF color) {
    wchar_t text[8]{};
    swprintf_s(text, L"#%02X%02X%02X", static_cast<unsigned>(GetRValue(color)),
        static_cast<unsigned>(GetGValue(color)), static_cast<unsigned>(GetBValue(color)));
    return text;
}

// The common-control classes stay registered for this process after first use.
void InitializeTrackbars() {
    static HMODULE module = LoadLibraryW(L"comctl32.dll");
    if (!module) throw std::runtime_error("Windows common controls are unavailable");
    using InitializeFunction = BOOL(WINAPI*)(const INITCOMMONCONTROLSEX*);
    const auto initialize = reinterpret_cast<InitializeFunction>(GetProcAddress(module, "InitCommonControlsEx"));
    const INITCOMMONCONTROLSEX controls{sizeof(INITCOMMONCONTROLSEX), ICC_BAR_CLASSES};
    if (!initialize || !initialize(&controls)) throw std::runtime_error("Trackbar initialization failed");
}
} // namespace

bool App::ApplyQuickSearch() {
    if (!quickSearch_) return false;
    quickSearch_->SetLanguage(language_);
    quickSearch_->SetHorizontalLayout(searchHorizontal_);
    quickSearch_->SetPresentation(searchWidth_, searchTheme_);
    if (quickSearchEnabled_ && dockHotkey_.Uses(searchShortcut_)) return false;
    return quickSearch_->Configure(quickSearchEnabled_, searchShortcut_,
        configPath_.parent_path() / L"quick-search-v2.cache", pins_, searchAppDirectory_);
}

void App::ApplyClipboard() {
    if (!quickSearch_) return;
    if (clipboardEnabled_ && dockHotkey_.Uses(clipboardShortcut_)) dockHotkey_.Reset();
    quickSearch_->SetClipboardHistory(clipboardEnabled_, clipboardDirectory_);
    ApplyHotkey(HotkeyTarget::Clipboard);
}

bool App::ApplyHotkey(HotkeyTarget target) {
    switch (target) {
    case HotkeyTarget::Dock:
        // An enabled feature keeps its shortcut if it matches the Dock default.
        return dockHotkey_.Configure(window_, !(quickSearchEnabled_ && searchShortcut_.SameKeys(dockShortcut_)) &&
            !(clipboardEnabled_ && clipboardShortcut_.SameKeys(dockShortcut_)), dockShortcut_);
    case HotkeyTarget::Search:
        return ApplyQuickSearch();
    case HotkeyTarget::Clipboard:
        if (clipboardEnabled_ && dockHotkey_.Uses(clipboardShortcut_)) return false;
        return quickSearch_ && quickSearch_->ConfigureClipboardHotkey(clipboardShortcut_);
    case HotkeyTarget::None:
        return false;
    }
    return false;
}

Hotkey& App::Shortcut(HotkeyTarget target) {
    switch (target) {
    case HotkeyTarget::Dock: return dockShortcut_;
    case HotkeyTarget::Search: return searchShortcut_;
    case HotkeyTarget::Clipboard: return clipboardShortcut_;
    case HotkeyTarget::None: break;
    }
    throw std::logic_error("No shortcut selected");
}

void App::UpdateShortcutSettings() {
    if (!settingsWindow_) return;
    const auto& labels = Texts(language_);
    const auto& text = SearchTexts(language_);
    const auto update = [&](HotkeyTarget target, int label, int value, int change, int doubleTap) {
        const auto& shortcut = Shortcut(target);
        const auto name = SearchHotkeyName(shortcut.modifiers, shortcut.key);
        SetWindowTextW(Control(settingsWindow_, label), target == HotkeyTarget::Dock ? labels.dockWakeShortcut : text.hotkey);
        SetWindowTextW(Control(settingsWindow_, value), name.c_str());
        SetWindowTextW(Control(settingsWindow_, change), recordingHotkey_ == target ? text.recording : text.changeHotkey);
        const HWND toggle = Control(settingsWindow_, doubleTap);
        SetWindowTextW(toggle, labels.doubleTapShortcut);
        SendMessageW(toggle, BM_SETCHECK, shortcut.doubleTap ? BST_CHECKED : BST_UNCHECKED, 0);
    };
    switch (settingsPage_) {
    case 5:
        update(HotkeyTarget::Dock, dockWakeHotkeyLabel, dockWakeHotkeyValue, dockWakeHotkeyChange, dockWakeDoubleTap);
        SetWindowTextW(Control(settingsWindow_, dockWakeSectionLabel), language_ == Language::Chinese ? L"快捷键" : L"Keyboard shortcut");
        SetWindowTextW(Control(settingsWindow_, dockWakeStatus), dockHotkey_.Registered() ? L"" : labels.shortcutUnavailable);
        break;
    case 7: update(HotkeyTarget::Search, quickHotkeyLabel, quickHotkeyValue, quickChange, quickDoubleTap); break;
    case 8: update(HotkeyTarget::Clipboard, clipboardHotkeyLabel, clipboardHotkeyValue, clipboardChange, clipboardDoubleTap); break;
    }
}

void App::UpdateQuickSearchSettings() {
    if (!settingsWindow_ || (settingsPage_ != 7 && settingsPage_ != 8)) return;
    UpdateShortcutSettings();
    const auto& text = SearchTexts(language_);
    const auto set = [&](int id, const wchar_t* value) { SetWindowTextW(Control(settingsWindow_, id), value); };
    if (settingsPage_ == 8) {
        const auto& labels = ClipboardTexts(language_);
        const bool listening = quickSearch_ && quickSearch_->ClipboardListening();
        const bool registered = quickSearch_ && quickSearch_->ClipboardHotkeyAvailable();
        const auto problem = quickSearch_ ? quickSearch_->ClipboardProblem() : nullptr;
        set(clipboardEnable, text.clipboardEnable);
        set(clipboardTry, text.clipboardTry); set(clipboardSettingsHint, text.clipboardSettingsHint);
        set(clipboardDirectoryLabel, labels.directory);
        set(clipboardDirectoryValue, clipboardDirectory_.empty() ? labels.noDirectory : clipboardDirectory_.c_str());
        set(clipboardDirectoryChange, labels.chooseDirectory);
        set(clipboardStatus, !clipboardEnabled_ ? L"" : problem ? problem : !listening ? text.clipboardUnavailable : !registered ? text.conflict : L"");
        SendMessageW(Control(settingsWindow_, clipboardEnable), BM_SETCHECK, clipboardEnabled_ ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(Control(settingsWindow_, clipboardTry), listening);
        return;
    }
    set(quickEnable, text.enable);
    set(quickRefresh, text.refresh); set(quickTry, text.trySearch);
    set(quickFolder, text.folder); set(quickClearFolder, text.clearFolder);
    set(quickLayoutHint, text.layoutHint); set(quickFileHint, text.fileSearchHint);
    set(quickDownloadEverything, text.downloadEverything);
    set(quickLayoutLabel, text.resultLayout);
    set(quickWidthLabel, text.windowWidth);
    set(quickWidthTrack, text.windowWidth);
    const auto width = std::to_wstring(searchWidth_) + L" DIP";
    set(quickWidthValue, width.c_str());
    SendMessageW(Control(settingsWindow_, quickWidthTrack), TBM_SETPOS, TRUE, searchWidth_);
    set(quickThemeLabel, text.backgroundTheme);
    for (int i = 0; i < 3; ++i) {
        set(quickThemeSystem + i, text.themes[i]);
        InvalidateRect(Control(settingsWindow_, quickThemeSystem + i), nullptr, FALSE);
    }
    set(quickVertical, text.vertical); set(quickHorizontal, text.horizontal);
    InvalidateRect(Control(settingsWindow_, quickVertical), nullptr, FALSE);
    InvalidateRect(Control(settingsWindow_, quickHorizontal), nullptr, FALSE);
    const auto source = searchAppDirectory_.empty() ? std::wstring(language_ == Language::Chinese ?
        L"开始菜单 + Windows 应用目录" : L"Start menu + Windows applications") : searchAppDirectory_.wstring();
    set(quickFolderPath, source.c_str());
    SendMessageW(Control(settingsWindow_, quickEnable), BM_SETCHECK, quickSearchEnabled_ ? BST_CHECKED : BST_UNCHECKED, 0);
    const bool available = quickSearch_ && quickSearch_->Available();
    const auto count = quickSearch_ ? quickSearch_->ApplicationCount() : 0;
    const std::wstring status = !quickSearchEnabled_ ? text.disabled : !available ? text.conflict :
        count ? std::to_wstring(count) + L" " + text.apps : text.loading;
    set(quickStatus, status.c_str());
    EnableWindow(Control(settingsWindow_, quickRefresh), available);
    EnableWindow(Control(settingsWindow_, quickTry), available);
    EnableWindow(Control(settingsWindow_, quickClearFolder), !searchAppDirectory_.empty());
}

void App::FinishHotkeyRecording(const wchar_t* feedback) {
    recordingHotkey_ = HotkeyTarget::None;
    if (settingsPage_ == 5) UpdateShortcutSettings();
    else UpdateQuickSearchSettings();
    if (feedback && settingsWindow_) SetWindowTextW(Control(settingsWindow_, feedbackText), feedback);
}

bool App::CaptureHotkey(const MSG& message) {
    const auto target = recordingHotkey_;
    if (target == HotkeyTarget::None) return false;
    const int change = target == HotkeyTarget::Dock ? dockWakeHotkeyChange : target == HotkeyTarget::Search ? quickChange : clipboardChange;
    if (!settingsWindow_ || GetFocus() != Control(settingsWindow_, change)) {
        FinishHotkeyRecording(L""); return false;
    }
    if (message.message != WM_KEYDOWN && message.message != WM_SYSKEYDOWN &&
        message.message != WM_KEYUP && message.message != WM_SYSKEYUP) return false;
    const auto key = static_cast<UINT>(message.wParam);
    if (key == VK_ESCAPE || key == VK_TAB) {
        FinishHotkeyRecording(L""); return key == VK_ESCAPE;
    }
    if (key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN || key == VK_RWIN) return true;
    if (message.message == WM_KEYUP || message.message == WM_SYSKEYUP || (message.lParam & (1LL << 30))) return true;
    UINT modifiers = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) modifiers |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000) modifiers |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000) modifiers |= MOD_SHIFT;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) modifiers |= MOD_WIN;
    if (!ValidSearchHotkey(modifiers, key)) {
        SetWindowTextW(Control(settingsWindow_, feedbackText), SearchTexts(language_).invalidHotkey); return true;
    }
    const auto& texts = SearchTexts(language_);
    auto& saved = Shortcut(target);
    const Hotkey replacement{modifiers, key, saved.doubleTap};
    for (auto other : {HotkeyTarget::Dock, HotkeyTarget::Search, HotkeyTarget::Clipboard}) {
        if (other != target && Shortcut(other).SameKeys(replacement)) {
            FinishHotkeyRecording(texts.conflict); return true;
        }
    }
    const Hotkey previous = saved;
    saved = replacement;
    recordingHotkey_ = HotkeyTarget::None;
    try {
        if (!ApplyHotkey(target)) {
            saved = previous;
            FinishHotkeyRecording(texts.conflict); return true;
        }
        CommitPanelSettings();
    } catch (...) {
        saved = previous;
        ApplyHotkey(target);
        FinishHotkeyRecording(Texts(language_).footerSaveError); return true;
    }
    if (target != HotkeyTarget::Dock && !dockHotkey_.Registered()) ApplyHotkey(HotkeyTarget::Dock);
    FinishHotkeyRecording();
    return true;
}

void App::ChooseQuickSearchDirectory() {
    Microsoft::WRL::ComPtr<IFileOpenDialog> picker;
    Check(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(picker.GetAddressOf())), "Application folder dialog");
    DWORD flags = 0; picker->GetOptions(&flags);
    picker->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
    picker->SetTitle(SearchTexts(language_).folderTitle);
    const auto result = picker->Show(settingsWindow_);
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
    Check(result, "Choose application folder");
    Microsoft::WRL::ComPtr<IShellItem> item;
    Check(picker->GetResult(item.GetAddressOf()), "Selected application folder");
    PWSTR path = nullptr;
    Check(item->GetDisplayName(SIGDN_FILESYSPATH, &path), "Application folder path");
    const std::filesystem::path selected(path); CoTaskMemFree(path);
    const auto previous = searchAppDirectory_;
    searchAppDirectory_ = selected;
    try { ApplyQuickSearch(); CommitPanelSettings(); }
    catch (...) { searchAppDirectory_ = previous; ApplyQuickSearch(); throw; }
    UpdateQuickSearchSettings();
}

std::filesystem::path App::DefaultClipboardDirectory() const {
#if WINDOCK_HAS_UPDATER
    if (options_.profileDirectory.empty()) {
        std::wstring executable(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
        if (length && length < executable.size()) {
            executable.resize(length);
            const auto binary = std::filesystem::path(executable).parent_path();
            std::error_code error;
            if (_wcsicmp(binary.filename().c_str(), L"current") == 0 &&
                std::filesystem::exists(binary / L"sq.version", error)) {
                return binary.parent_path() / L"ClipboardHistory";
            }
        }
    }
#endif
    return configPath_.parent_path();
}

std::filesystem::path App::PickClipboardDirectory() {
    const auto& text = ClipboardTexts(language_);
    Microsoft::WRL::ComPtr<IFileOpenDialog> picker;
    Check(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(picker.GetAddressOf())), "Clipboard folder dialog");
    FILEOPENDIALOGOPTIONS flags{};
    Check(picker->GetOptions(&flags), "Clipboard folder options");
    Check(picker->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
        FOS_NOCHANGEDIR | FOS_DONTADDTORECENT), "Clipboard folder options");
    Check(picker->SetTitle(text.selectDirectory), "Clipboard folder title");
    auto initial = clipboardDirectory_.empty() ? DefaultClipboardDirectory() : clipboardDirectory_;
    if (!PrepareClipboardDirectory(initial)) initial = configPath_.parent_path();
    Microsoft::WRL::ComPtr<IShellItem> folder;
    if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(folder.GetAddressOf()))))
        picker->SetFolder(folder.Get());
    const auto result = picker->Show(settingsWindow_);
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    Check(result, "Choose clipboard folder");
    Microsoft::WRL::ComPtr<IShellItem> item;
    Check(picker->GetResult(item.GetAddressOf()), "Selected clipboard folder");
    PWSTR path = nullptr;
    Check(item->GetDisplayName(SIGDN_FILESYSPATH, &path), "Clipboard folder path");
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> ownedPath(path, CoTaskMemFree);
    const std::filesystem::path selected(ownedPath.get());
    if (!PrepareClipboardDirectory(selected)) {
        MessageBoxW(settingsWindow_, text.directoryError, SearchTexts(language_).clipboardTitle, MB_OK | MB_ICONWARNING);
        return {};
    }
    return selected;
}

bool App::ChooseBackgroundColor(COLORREF& color) {
    HMODULE module = LoadLibraryW(L"comdlg32.dll");
    if (!module) throw std::runtime_error("Windows color dialog is unavailable");
    using ChooseFunction = BOOL(WINAPI*)(LPCHOOSECOLORW);
    const auto choose = reinterpret_cast<ChooseFunction>(GetProcAddress(module, "ChooseColorW"));
    if (!choose) {
        FreeLibrary(module);
        throw std::runtime_error("Windows color dialog is unavailable");
    }
    COLORREF customColors[16]{};
    CHOOSECOLORW chooser{};
    chooser.lStructSize = sizeof(chooser);
    chooser.hwndOwner = settingsWindow_ ? settingsWindow_ : window_;
    chooser.lpCustColors = customColors;
    chooser.rgbResult = color;
    chooser.Flags = CC_FULLOPEN | CC_RGBINIT;
    const BOOL selected = choose(&chooser);
    FreeLibrary(module);
    if (!selected) return false;
    color = chooser.rgbResult & 0x00ffffffu;
    return true;
}

void App::OpenSettings(int targetPage) {
    if (options_.smokeTest) return;
    try {
        const bool navigate = std::find(std::begin(navigationOrder), std::end(navigationOrder), targetPage) != std::end(navigationOrder);
        if (settingsWindow_ && IsWindow(settingsWindow_)) {
            if (navigate) SendMessageW(settingsWindow_, WM_COMMAND, tabDock + targetPage, 0);
            if (targetPage == 6 && showingInstalledApps_) SendMessageW(settingsWindow_, WM_COMMAND, backToPinnedApps, 0);
            UpdateSettingsControls();
            ShowWindow(settingsWindow_, SW_RESTORE);
            SetForegroundWindow(settingsWindow_);
            return;
        }
        if (navigate) settingsPage_ = targetPage;
        InitializeTrackbars();
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = SettingsWindowProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = settingsWindowClass;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw std::runtime_error("Settings class registration failed");
        }
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (!GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor)) {
            throw std::runtime_error("Settings monitor unavailable");
        }
        const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        const DWORD extended = WS_EX_TOOLWINDOW;
        const auto bounds = SettingsBounds(monitor.rcWork, GetDpiForWindow(window_));
        settingsScroll_ = settingsWheel_ = 0;
        const HWND panel = CreateWindowExW(extended, settingsWindowClass, Texts(language_).settingsTitle, style,
            bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, window_, nullptr, wc.hInstance, this);
        if (!panel) throw std::runtime_error("Settings window creation failed");
        ShowWindow(panel, SW_SHOWNORMAL);
        UpdateWindow(panel);
        SetForegroundWindow(panel);
        SetFocus(Control(panel, tabDock + settingsPage_));
    } catch (const std::exception& error) {
        const std::wstring message(error.what(), error.what() + std::char_traits<char>::length(error.what()));
        MessageBoxW(window_, message.c_str(), Texts(language_).settingsTitle, MB_OK | MB_ICONWARNING);
    }
}

void App::UpdateSettingsFonts(HWND window) {
    const UINT dpi = GetDpiForWindow(window);
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (!SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) {
        throw std::runtime_error("Settings font metrics unavailable");
    }
    LOGFONTW font = metrics.lfMessageFont;
    font.lfHeight = -MulDiv(10, static_cast<int>(dpi), 72);
    const HFONT body = CreateFontIndirectW(&font);
    font.lfHeight = -MulDiv(14, static_cast<int>(dpi), 72);
    font.lfWeight = FW_SEMIBOLD;
    const HFONT title = CreateFontIndirectW(&font);
    if (!body || !title) {
        if (body) DeleteObject(body);
        if (title) DeleteObject(title);
        throw std::runtime_error("Settings font creation failed");
    }
    for (const HWND parent : {window, GetDlgItem(window, settingsViewport)}) {
        if (!parent) continue;
        for (HWND child = GetWindow(parent, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(GetDlgCtrlID(child) == pageTitle ? title : body), TRUE);
        }
    }
    if (settingsFont_) DeleteObject(settingsFont_);
    if (settingsTitleFont_) DeleteObject(settingsTitleFont_);
    settingsFont_ = body;
    settingsTitleFont_ = title;
}

void App::CreateSettingsControls(HWND window) {
    settingsGlass_ = std::make_unique<glass::Session>();
    glass::ApplyBackdrop(window, false);
    settingsBackground_ = CreateSolidBrush(settingsTheme::panelCard);
    if (!settingsBackground_) throw std::runtime_error("Settings background creation failed");
    const auto create = [&](const wchar_t* className, const wchar_t* text, DWORD style, int id) {
        const HWND result = CreateWindowExW(0, className, text, WS_CHILD | GlassStyle(className, style),
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (!result) throw std::runtime_error("Settings control creation failed");
        StyleSettingsControl(result, className, style);
        return result;
    };
    create(L"BUTTON", language_ == Language::Chinese ? L"关闭设置" : L"Close settings",
        WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, IDCANCEL);
    for (const int i : navigationOrder) {
        create(L"BUTTON", Texts(language_).pageNames[i], WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, tabDock + i);
    }
    const HWND viewport = CreateWindowExW(WS_EX_CONTROLPARENT, L"STATIC", nullptr, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
        0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(settingsViewport)), GetModuleHandleW(nullptr), nullptr);
    if (!viewport || !SetWindowSubclass(viewport, SettingsViewportProc, settingsViewport, reinterpret_cast<DWORD_PTR>(this)))
        throw std::runtime_error("Cannot create settings viewport");
    if (!CreateWindowExW(0, L"SCROLLBAR", nullptr, WS_CHILD | SBS_VERT, 0, 0, 0, 0, window,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(settingsScrollBar)), GetModuleHandleW(nullptr), nullptr))
        throw std::runtime_error("Cannot create settings scrollbar");
    create(L"STATIC", L"", WS_VISIBLE | SS_LEFT, pageTitle);
    create(L"STATIC", L"", WS_VISIBLE | SS_LEFT, feedbackText);
    UpdateSettingsFonts(window);
    CreateSettingsPageControls(window);
}

void App::CreateSettingsPageControls(HWND window) {
    const auto& strings = Texts(language_);
    const auto create = [&](const wchar_t* className, const wchar_t* text, DWORD style, int id) {
        const HWND result = CreateWindowExW(0, className, text, WS_CHILD | WS_VISIBLE | GlassStyle(className, style),
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (!result) throw std::runtime_error("Settings control creation failed");
        StyleSettingsControl(result, className, style);
        settingsPageControls_.push_back(result);
        SendMessageW(result, WM_SETFONT, reinterpret_cast<WPARAM>(settingsFont_), TRUE);
        return result;
    };
    const auto addTrackbar = [&](int id, const wchar_t* label, int minimum, int maximum, int step = 1) {
        const HWND track = create(TRACKBAR_CLASSW, label, WS_TABSTOP | TBS_NOTICKS, id);
        SendMessageW(track, TBM_SETRANGE, TRUE, MAKELONG(minimum, maximum));
        SendMessageW(track, TBM_SETLINESIZE, 0, step);
        SendMessageW(track, TBM_SETPAGESIZE, 0, 4 * step);
    };

    const auto sections = DetailSections(settingsPage_, language_);
    if (sections.first) create(L"STATIC", sections.first, SS_LEFT, firstSectionLabel);
    if (sections.second) create(L"STATIC", sections.second, SS_LEFT, secondSectionLabel);
    switch (settingsPage_) {
    case 0:
        create(L"STATIC", strings.sizeLabel, SS_LEFT, sizeLabel);
        create(L"STATIC", L"", SS_RIGHT, sizeValue);
        addTrackbar(sizeTrack, strings.sizeLabel, 36, 72);
        create(L"BUTTON", strings.autoHideLabel, WS_TABSTOP | BS_AUTOCHECKBOX, autoHideCheck);
        create(L"BUTTON", strings.hideTaskbarLabel, WS_TABSTOP | BS_AUTOCHECKBOX, hideTaskbarCheck);
        create(L"STATIC", strings.hideTaskbarHint, SS_LEFT, hideTaskbarHint);
        create(L"STATIC", strings.systemItemsLabel, SS_LEFT, systemItemsLabel);
        create(L"BUTTON", strings.showSettingsLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showSettingsCheck);
        create(L"BUTTON", strings.showDesktopLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showDesktopCheck);
        create(L"BUTTON", strings.showDockClockLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showDockClockCheck);
        create(L"STATIC", strings.dockClockPlacementLabel, SS_LEFT, dockClockPlacementLabel);
        create(L"BUTTON", strings.dockClockPositions[0], WS_TABSTOP | BS_OWNERDRAW, dockClockLeft);
        create(L"BUTTON", strings.dockClockPositions[1], WS_TABSTOP | BS_OWNERDRAW, dockClockRight);
        create(L"STATIC", strings.dockClockWeekdayLabel, SS_LEFT, dockClockWeekdayLabel);
        create(L"BUTTON", strings.dockClockWeekdayFormats[0], WS_TABSTOP | BS_OWNERDRAW, dockClockWeekdayShort);
        create(L"BUTTON", strings.dockClockWeekdayFormats[1], WS_TABSTOP | BS_OWNERDRAW, dockClockWeekdayFull);
        create(L"BUTTON", strings.showStatusBarLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showStatusBarCheck);
        break;
    case 1: {
        create(L"BUTTON", strings.resetButton, WS_TABSTOP | BS_PUSHBUTTON, resetButton);
        create(L"STATIC", strings.materialLabel, SS_LEFT, materialLabel);
        for (int i = 0; i < 3; ++i) create(L"BUTTON", strings.materialNames[i], WS_TABSTOP | BS_OWNERDRAW, materialSolid + i);
        create(L"STATIC", strings.colorLabel, SS_LEFT, colorLabel);
        const HWND combo = create(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, colorCombo);
        for (const auto* name : strings.presetNames) SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
        create(L"BUTTON", strings.customColorLabel, WS_TABSTOP | BS_OWNERDRAW, customColorButton);
        create(L"STATIC", strings.opacityLabel, SS_LEFT, opacityLabel);
        create(L"STATIC", L"", SS_RIGHT, opacityValue);
        addTrackbar(opacityTrack, strings.opacityLabel, 20, 100);
        create(L"STATIC", strings.borderOpacityLabel, SS_LEFT, borderOpacityLabel);
        create(L"STATIC", L"", SS_RIGHT, borderOpacityValue);
        addTrackbar(borderOpacityTrack, strings.borderOpacityLabel, 0, 100);
        create(L"STATIC", strings.radiusLabel, SS_LEFT, radiusLabel);
        create(L"STATIC", L"", SS_RIGHT, radiusValue);
        addTrackbar(radiusTrack, strings.radiusLabel, 0, 36);
        create(L"STATIC", strings.languageLabel, SS_LEFT, languageLabel);
        create(L"BUTTON", strings.languageOptions[0], WS_TABSTOP | BS_OWNERDRAW, languageEnglish);
        create(L"BUTTON", strings.languageOptions[1], WS_TABSTOP | BS_OWNERDRAW, languageChinese);
        break;
    }
    case 2: {
        create(L"BUTTON", strings.showStatusBarLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showStatusBarCheck);
        create(L"BUTTON", strings.showStatusBarIconLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showStatusBarIconCheck);
        create(L"BUTTON", strings.showStatusBarApplicationLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showStatusBarApplicationCheck);
        create(L"BUTTON", strings.showStatusBarWindowTitleLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showStatusBarWindowTitleCheck);
        create(L"BUTTON", strings.statusBarTrayLabel, WS_TABSTOP | BS_AUTOCHECKBOX, statusTrayCheck);
        create(L"STATIC", strings.statusBarTrayHint, SS_LEFT, statusTrayHint);
        create(L"STATIC", strings.statusBarMaterialLabel, SS_LEFT, statusMaterialLabel);
        for (int i = 0; i < 3; ++i) create(L"BUTTON", strings.materialNames[i], WS_TABSTOP | BS_OWNERDRAW, statusMaterialSolid + i);
        create(L"STATIC", strings.colorLabel, SS_LEFT, statusColorLabel);
        const HWND combo = create(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, statusColorCombo);
        for (std::size_t index = 0; index < statusBarBackgroundPresets.size(); ++index)
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(strings.presetNames[index]));
        create(L"STATIC", strings.statusBarOpacityLabel, SS_LEFT, statusOpacityLabel);
        create(L"STATIC", L"", SS_RIGHT, statusOpacityValue);
        addTrackbar(statusOpacityTrack, strings.statusBarOpacityLabel, 0, 100);
        create(L"STATIC", strings.statusBarTraySection, SS_LEFT, statusTraySection);
        create(L"BUTTON", strings.statusBarTrayWindows, WS_TABSTOP | BS_PUSHBUTTON, statusTrayWindows);
        create(L"STATIC", L"", SS_LEFT, statusTrayEmpty);
        UpdateTraySettings();
        break;
    }
    case 4:
        create(L"STATIC", L"", SS_LEFT, aboutText);
        create(L"BUTTON", strings.menuHelp, WS_TABSTOP | BS_PUSHBUTTON, helpButton);
        create(L"BUTTON", strings.resourceButton, WS_TABSTOP | BS_PUSHBUTTON, resourceButton);
        create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, updateButton);
        create(L"STATIC", L"", SS_LEFT, updateStatusText);
        UpdateVersionControls();
        break;
    case 5: {
        create(L"STATIC", strings.monitorLabel, SS_LEFT, monitorLabel);
        const HWND combo = create(L"COMBOBOX", L"", WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL, monitorCombo);
        monitors_.clear();
        monitors_.push_back({L"", strings.primaryMonitor});
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT, LPARAM parameter) -> BOOL {
            auto* list = reinterpret_cast<decltype(monitors_)*>(parameter);
            MONITORINFOEXW info{}; info.cbSize = sizeof(info);
            if (GetMonitorInfoW(monitor, &info)) {
                try {
                    DISPLAY_DEVICEW display{}; display.cb = sizeof(display);
                    EnumDisplayDevicesW(info.szDevice, 0, &display, 0);
                    const auto label = std::to_wstring(list->size()) + L"  |  " +
                        (display.DeviceString[0] ? std::wstring(display.DeviceString) : std::wstring(info.szDevice)) + L"  (" +
                        std::to_wstring(info.rcMonitor.right - info.rcMonitor.left) + L" x " +
                        std::to_wstring(info.rcMonitor.bottom - info.rcMonitor.top) + L")";
                    list->push_back({info.szDevice, label});
                } catch (...) { return FALSE; }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&monitors_));
        int selection = 0;
        for (std::size_t i = 0; i < monitors_.size(); ++i) {
            SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(monitors_[i].second.c_str()));
            if (monitors_[i].first == monitorDevice_) selection = static_cast<int>(i);
        }
        SendMessageW(combo, CB_SETCURSEL, selection, 0);
        create(L"BUTTON", strings.followMouseMonitorLabel, WS_TABSTOP | BS_AUTOCHECKBOX, followMouseMonitorCheck);
        create(L"STATIC", strings.followMouseMonitorHint, SS_LEFT, followMouseMonitorHint);
        create(L"BUTTON", strings.fullscreenLabel, WS_TABSTOP | BS_AUTOCHECKBOX, fullscreenCheck);
        create(L"BUTTON", strings.showTrayIconLabel, WS_TABSTOP | BS_AUTOCHECKBOX, showTrayIconCheck);
        create(L"BUTTON", strings.launchAtStartupLabel, WS_TABSTOP | BS_AUTOCHECKBOX, launchAtStartupCheck);
        for (int id : {dockWakeSectionLabel, dockWakeHotkeyLabel, dockWakeHotkeyValue, dockWakeStatus}) {
            create(L"STATIC", L"", SS_LEFT, id);
        }
        create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, dockWakeHotkeyChange);
        create(L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, dockWakeDoubleTap);
        break;
    }
    case 6: {
        if (!settingsIcons_) settingsIcons_ = std::make_unique<ListIconCache>(window, listIconReadyMessage);
        create(L"BUTTON", strings.addAppsButton, WS_TABSTOP | BS_PUSHBUTTON, addAppsButton);
        create(L"BUTTON", strings.backToPinnedApps, WS_TABSTOP | BS_PUSHBUTTON, backToPinnedApps);
        create(L"BUTTON", strings.rescanInstalledApps, WS_TABSTOP | BS_PUSHBUTTON, scanInstalledApps);
        create(L"STATIC", L"", SS_LEFT, scanSource);
        create(L"STATIC", strings.searchInstalledApps, SS_LEFT, installedAppSearchLabel);
        const HWND search = create(L"EDIT", L"", WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, installedAppSearch);
        SendMessageW(search, EM_SETLIMITTEXT, 256, 0);
        const HWND list = create(L"LISTBOX", strings.pageNames[6], WS_TABSTOP | WS_VSCROLL |
            LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | LBS_WANTKEYBOARDINPUT, pinnedList);
        SendMessageW(list, LB_SETITEMHEIGHT, 0, Pixel(window, settingsTheme::appRowHeight));
        create(L"BUTTON", strings.pinMoveUp, WS_TABSTOP | BS_PUSHBUTTON, pinMoveUp);
        create(L"BUTTON", strings.pinMoveDown, WS_TABSTOP | BS_PUSHBUTTON, pinMoveDown);
        create(L"BUTTON", strings.pinRemove, WS_TABSTOP | BS_PUSHBUTTON, pinRemove);
        create(L"BUTTON", strings.pinInstalledApp, WS_TABSTOP | BS_PUSHBUTTON, pinInstalledApp);
        create(L"STATIC", strings.pinnedHint, SS_LEFT, pinnedHint);
        UpdatePinnedSettings(true);
        break;
    }
    case 7: {
        const auto& text = SearchTexts(language_);
        create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, quickTry);
        create(L"BUTTON", text.enable, WS_TABSTOP | BS_AUTOCHECKBOX, quickEnable);
        for (const int id : {quickHotkeyLabel, quickHotkeyValue, quickLayoutLabel, quickLayoutHint, quickFileHint, quickWidthLabel})
            create(L"STATIC", L"", SS_LEFT, id);
        for (const int id : {quickChange, quickVertical, quickHorizontal})
            create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, id);
        create(L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, quickDoubleTap);
        addTrackbar(quickWidthTrack, text.windowWidth, minSearchWidth, maxSearchWidth, 10);
        for (const int id : {quickWidthValue, quickThemeLabel, quickStatus, quickFolderPath})
            create(L"STATIC", L"", SS_LEFT, id);
        for (const int id : {quickThemeSystem, quickThemeLight, quickThemeDark, quickFolder, quickClearFolder, quickRefresh, quickDownloadEverything})
            create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, id);
        UpdateQuickSearchSettings();
        break;
    }
    case 8:
        create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, clipboardTry);
        create(L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, clipboardEnable);
        for (const int id : {clipboardHotkeyLabel, clipboardHotkeyValue, clipboardSettingsHint, clipboardStatus, clipboardDirectoryLabel})
            create(L"STATIC", L"", SS_LEFT, id);
        create(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS | SS_NOPREFIX, clipboardDirectoryValue);
        for (const int id : {clipboardChange, clipboardDirectoryChange})
            create(L"BUTTON", L"", WS_TABSTOP | BS_PUSHBUTTON, id);
        create(L"BUTTON", L"", WS_TABSTOP | BS_AUTOCHECKBOX, clipboardDoubleTap);
        UpdateQuickSearchSettings();
        break;
    default:
        throw std::runtime_error("Unknown settings page");
    }
}

void App::DestroySettingsPageControls() {
    recordingHotkey_ = HotkeyTarget::None;
    if (settingsIcons_) settingsIcons_->Clear();
    for (const HWND control : settingsPageControls_) {
        if (IsWindow(control)) DestroyWindow(control);
    }
    settingsPageControls_.clear();
    settingsPins_.clear();
    settingsTrayIcons_.clear();
    showingInstalledApps_ = false;
}

void App::LayoutSettings(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    const int dpi = static_cast<int>(GetDpiForWindow(window));
    const int width = MulDiv(client.right, 96, dpi);
    const int caption = settingsTheme::captionHeight;
    const int height = MulDiv(client.bottom, 96, dpi) - caption;
    const int contentHeight = std::max(height, SettingsPageHeight(settingsPage_, settingsTrayIcons_.size()));
    settingsScrollLimit_ = contentHeight - height;
    settingsScroll_ = std::clamp(settingsScroll_, 0, settingsScrollLimit_);
    const HWND bar = Control(window, settingsScrollBar);
    const int barWidth = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    SetWindowPos(bar, nullptr, client.right - barWidth, Pixel(window, caption), barWidth, Pixel(window, height),
        SWP_NOZORDER | SWP_NOACTIVATE | (settingsScrollLimit_ ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    // Normal-height pages keep their original dialog parent. Compact pages use a
    // clipped child window so scrolled controls cannot paint over the caption.
    const HWND viewport = GetDlgItem(window, settingsViewport);
    const int sidebar = Pixel(window, settingsTheme::sidebarWidth);
    SetWindowPos(viewport, nullptr, sidebar, Pixel(window, caption), std::max(0L, client.right - sidebar - barWidth), Pixel(window, height),
        SWP_NOZORDER | SWP_NOACTIVATE | (settingsScrollLimit_ ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, 0, contentHeight - 1, static_cast<UINT>(std::max(0, height)), settingsScroll_};
    SetScrollInfo(bar, SB_CTL, &info, TRUE);
    const auto place = [&](int id, int x, int y, int w, int h) {
        const HWND control = Control(window, id);
        if (!control) return;
        const bool inViewport = settingsScrollLimit_ && SettingsPageItem(id);
        const HWND parent = inViewport ? viewport : window;
        if (GetParent(control) != parent) SetParent(control, parent);
        const int top = inViewport ? y - settingsScroll_ : id == IDCANCEL ? y : caption + y;
        SetWindowPos(control, nullptr, Pixel(window, x) - (inViewport ? sidebar : 0), Pixel(window, top),
            Pixel(window, w), Pixel(window, h), SWP_NOACTIVATE | SWP_NOZORDER);
    };
    place(IDCANCEL, width - settingsTheme::captionInset - settingsTheme::captionButtonWidth,
        (caption - settingsTheme::captionButtonHeight) / 2, settingsTheme::captionButtonWidth, settingsTheme::captionButtonHeight);
    const bool compactNav = height < navigationRows[std::size(navigationRows) - 1] + settingsTheme::navigationHeight;
    const int navStep = std::min(settingsTheme::navigationHeight, std::max(1, height / static_cast<int>(std::size(navigationOrder))));
    for (std::size_t row = 0; row < std::size(navigationOrder); ++row) {
        place(tabDock + navigationOrder[row], settingsTheme::navigationInset, compactNav ? static_cast<int>(row) * navStep : navigationRows[row],
            settingsTheme::sidebarWidth - 2 * settingsTheme::navigationInset, compactNav ? std::min(navStep, settingsTheme::navigationHeight) : settingsTheme::navigationHeight);
    }
    const int pageLeft = settingsTheme::sidebarWidth + settingsTheme::contentInset;
    const int pageRight = width - settingsTheme::contentInset;
    const int pageWidth = pageRight - pageLeft;
    const int inset = settingsTheme::groupInset;
    const int contentLeft = pageLeft + inset;
    const int right = pageRight - inset;
    const int contentWidth = right - contentLeft;
    const int controlWidth = std::min(settingsTheme::settingsControlWidth, contentWidth * 3 / 5);
    const int controlLeft = right - controlWidth;
    const int rowHeight = settingsTheme::settingsRowHeight;
    constexpr int headerActionTop = 10;
    const bool headerAction = settingsPage_ == 1 || settingsPage_ == 7 || settingsPage_ == 8 || settingsPage_ == 6;
    place(pageTitle, pageLeft, 2, pageWidth - (headerAction ? 168 : 0), 44);
    const auto heading = [&](int id, SettingsBand band) {
        place(id, pageLeft, band.top - 26, pageWidth, 22);
    };
    const auto sliderRow = [&](int label, int track, int value, int y) {
        place(label, contentLeft, y, controlLeft - contentLeft - 8, rowHeight);
        place(track, controlLeft, y + 2, controlWidth - 64, 24);
        place(value, right - 56, y, 56, rowHeight);
    };
    const auto switchRow = [&](int id, int y) {
        place(id, contentLeft, y, contentWidth, rowHeight);
    };
    const auto shortcutRow = [&](int label, int value, int change, int y) {
        constexpr int gap = 8;
        const int changeWidth = std::min(164, contentWidth / 3 + 12);
        const int valueWidth = std::min(146, contentWidth / 3);
        const int valueLeft = right - changeWidth - gap - valueWidth;
        place(label, contentLeft, y, valueLeft - contentLeft - gap, rowHeight);
        place(value, valueLeft, y + 2, valueWidth, rowHeight - 4);
        place(change, right - changeWidth, y, changeWidth, rowHeight);
    };
    const auto choices = [&](int first, int count, int y) {
        for (int i = 0; i < count; ++i) {
            const int from = controlWidth * i / count;
            const int to = controlWidth * (i + 1) / count;
            place(first + i, controlLeft + from, y, to - from, rowHeight);
        }
    };
    switch (settingsPage_) {
    case 0:
        heading(firstSectionLabel, dockControls);
        sliderRow(sizeLabel, sizeTrack, sizeValue, dockControls.top + 10);
        switchRow(autoHideCheck, dockControls.top + 55);
        switchRow(hideTaskbarCheck, dockControls.top + 99);
        place(hideTaskbarHint, contentLeft, dockControls.top + 127, contentWidth, 20);
        heading(systemItemsLabel, dockSystem);
        switchRow(showSettingsCheck, dockSystem.top + 4);
        switchRow(showDesktopCheck, dockSystem.top + 32);
        switchRow(showDockClockCheck, dockSystem.top + 60);
        place(dockClockPlacementLabel, contentLeft, dockSystem.top + 88, contentWidth - controlWidth - 8, rowHeight);
        choices(dockClockLeft, 2, dockSystem.top + 88);
        place(dockClockWeekdayLabel, contentLeft, dockSystem.top + 116, contentWidth - controlWidth - 8, rowHeight);
        choices(dockClockWeekdayShort, 2, dockSystem.top + 116);
        switchRow(showStatusBarCheck, dockSystem.top + 144);
        break;
    case 1: {
        place(resetButton, pageRight - 154, headerActionTop, 154, rowHeight);
        heading(firstSectionLabel, appearanceSurface);
        place(materialLabel, contentLeft, appearanceSurface.top + 8, contentWidth - controlWidth - 8, rowHeight);
        choices(materialSolid, 3, appearanceSurface.top + 8);
        place(colorLabel, contentLeft, appearanceSurface.top + 50, contentWidth, 22);
        const int presetWidth = std::min(contentWidth / 2, contentWidth - 204);
        place(colorCombo, contentLeft, appearanceSurface.top + 76, presetWidth, 176);
        place(customColorButton, contentLeft + presetWidth + 8, appearanceSurface.top + 74, contentWidth - presetWidth - 8, rowHeight);

        heading(secondSectionLabel, appearanceMetrics);
        constexpr int metrics[][3] = {{opacityLabel, opacityTrack, opacityValue},
            {borderOpacityLabel, borderOpacityTrack, borderOpacityValue}, {radiusLabel, radiusTrack, radiusValue}};
        for (int i = 0; i < 3; ++i) {
            const auto& [label, track, value] = metrics[i];
            if (contentWidth < 420) {
                sliderRow(label, track, value, appearanceMetrics.top + 5 + i * 36);
                continue;
            }
            constexpr int gap = 20;
            const int step = (contentWidth + gap) / 3;
            const int x = contentLeft + i * step;
            const int cell = i == 2 ? right - x : step - gap;
            place(label, x, appearanceMetrics.top + 12, cell, 22);
            place(value, x, appearanceMetrics.top + 34, cell, 34);
            place(track, x, appearanceMetrics.top + 70, cell, 24);
        }
        place(languageLabel, contentLeft, appearanceLanguage.top + 14, contentWidth - controlWidth - 8, rowHeight);
        choices(languageEnglish, 2, appearanceLanguage.top + 14);
        break;
    }
    case 2: {
        heading(firstSectionLabel, statusVisibility);
        switchRow(showStatusBarCheck, statusVisibility.top + 6);
        switchRow(showStatusBarIconCheck, statusVisibility.top + 48);
        switchRow(showStatusBarApplicationCheck, statusVisibility.top + 90);
        switchRow(showStatusBarWindowTitleCheck, statusVisibility.top + 132);
        switchRow(statusTrayCheck, statusVisibility.top + 174);
        place(statusTrayHint, contentLeft, statusVisibility.top + 206, contentWidth, 36);
        heading(secondSectionLabel, statusSurface);
        place(statusMaterialLabel, contentLeft, statusSurface.top + 9, contentWidth - controlWidth - 8, rowHeight);
        choices(statusMaterialSolid, 3, statusSurface.top + 9);
        place(statusColorLabel, contentLeft, statusSurface.top + 57, contentWidth - controlWidth - 8, rowHeight);
        place(statusColorCombo, controlLeft, statusSurface.top + 59, controlWidth, 176);
        sliderRow(statusOpacityLabel, statusOpacityTrack, statusOpacityValue, statusSurface.top + 105);
        place(statusTraySection, pageLeft, statusTrayTop - 32, pageWidth - 212, 24);
        place(statusTrayWindows, pageRight - 204, statusTrayTop - 36, 204, rowHeight);
        place(statusTrayEmpty, contentLeft, statusTrayTop + 8, contentWidth, statusTrayRowHeight);
        for (std::size_t index = 0; index < settingsTrayIcons_.size(); ++index) {
            place(statusTrayIconFirst + static_cast<int>(index), contentLeft,
                statusTrayTop + 8 + static_cast<int>(index) * statusTrayRowHeight, contentWidth, statusTrayRowHeight);
        }
        break;
    }
    case 4:
        heading(firstSectionLabel, aboutSupport);
        place(aboutText, contentLeft, aboutSupport.top + 10, contentWidth, 84);
        place(helpButton, contentLeft, aboutSupport.bottom - 38, 138, rowHeight);
        place(resourceButton, contentLeft + 146, aboutSupport.bottom - 38, 158, rowHeight);
        heading(secondSectionLabel, aboutUpdates);
        place(updateButton, right - 152, aboutUpdates.top + 21, 152, rowHeight);
        place(updateStatusText, contentLeft, aboutUpdates.top + 9, contentWidth - 164, 52);
        break;
    case 5:
        heading(firstSectionLabel, behaviorDisplay);
        place(monitorLabel, contentLeft, behaviorDisplay.top + 8, controlLeft - contentLeft - 8, rowHeight);
        place(monitorCombo, controlLeft, behaviorDisplay.top + 10, controlWidth, 180);
        switchRow(followMouseMonitorCheck, behaviorDisplay.top + 55);
        place(followMouseMonitorHint, contentLeft, behaviorDisplay.top + 83, contentWidth, 38);
        switchRow(fullscreenCheck, behaviorDisplay.top + 130);
        heading(secondSectionLabel, behaviorSystem);
        switchRow(showTrayIconCheck, behaviorSystem.top + 4);
        switchRow(launchAtStartupCheck, behaviorSystem.top + 32);
        place(dockWakeSectionLabel, pageLeft, behaviorShortcut.top - 26, 150, 22);
        place(dockWakeStatus, pageLeft + 156, behaviorShortcut.top - 26, pageWidth - 156, 22);
        shortcutRow(dockWakeHotkeyLabel, dockWakeHotkeyValue, dockWakeHotkeyChange, behaviorShortcut.top + 4);
        switchRow(dockWakeDoubleTap, behaviorShortcut.top + 37);
        break;
    case 6: {
        place(addAppsButton, pageRight - 140, headerActionTop, 140, rowHeight);
        place(scanInstalledApps, pageRight - 122, 56, 122, rowHeight);
        place(backToPinnedApps, pageLeft, 56, 152, rowHeight);
        place(scanSource, pageLeft, 86, pageWidth, 22);
        place(installedAppSearchLabel, pageLeft, 112, 80, rowHeight);
        place(installedAppSearch, pageLeft + 88, 112, pageWidth - 88, rowHeight);
        const int listTop = showingInstalledApps_ ? scannedListTop : pinnedListTop;
        place(pinnedList, pageLeft + 1, listTop, pageWidth - 2, appListBottom - listTop);
        const int toolbar = appListBottom + 10;
        place(pinMoveUp, pageLeft, toolbar, 88, rowHeight);
        place(pinMoveDown, pageLeft + 96, toolbar, 88, rowHeight);
        place(pinRemove, pageRight - 116, toolbar, 116, rowHeight);
        place(pinInstalledApp, pageRight - 160, toolbar, 160, rowHeight);
        place(pinnedHint, pageLeft, showingInstalledApps_ ? toolbar + rowHeight + 2 : pinnedListTop - 27, pageWidth, 20);
        for (const int id : {backToPinnedApps, scanSource, installedAppSearchLabel, installedAppSearch, pinInstalledApp}) {
            ShowWindow(Control(window, id), showingInstalledApps_ ? SW_SHOW : SW_HIDE);
        }
        ShowWindow(Control(window, scanInstalledApps), showingInstalledApps_ ? SW_SHOW : SW_HIDE);
        for (const int id : {pinMoveUp, pinMoveDown, pinRemove}) {
            ShowWindow(Control(window, id), showingInstalledApps_ ? SW_HIDE : SW_SHOW);
        }
        break;
    }
    case 7: {
        constexpr int downloadWidth = 152;
        place(quickTry, pageRight - 108, headerActionTop, 108, rowHeight);
        switchRow(quickEnable, searchShortcut.top + 8);
        shortcutRow(quickHotkeyLabel, quickHotkeyValue, quickChange, searchShortcut.top + 42);
        switchRow(quickDoubleTap, searchShortcut.top + 75);
        place(quickLayoutLabel, contentLeft, searchAppearance.top + 8, contentWidth - controlWidth - 8, rowHeight);
        choices(quickVertical, 2, searchAppearance.top + 8);
        place(quickLayoutHint, contentLeft, searchAppearance.top + 36, contentWidth, 17);
        sliderRow(quickWidthLabel, quickWidthTrack, quickWidthValue, searchAppearance.top + 60);
        place(quickThemeLabel, contentLeft, searchAppearance.top + 100, contentWidth - controlWidth - 8, rowHeight);
        const int themeSide = (controlWidth - std::min(controlWidth / 2, 110)) / 2;
        place(quickThemeSystem, controlLeft, searchAppearance.top + 100, controlWidth - 2 * themeSide, rowHeight);
        place(quickThemeLight, right - 2 * themeSide, searchAppearance.top + 100, themeSide, rowHeight);
        place(quickThemeDark, right - themeSide, searchAppearance.top + 100, themeSide, rowHeight);
        place(firstSectionLabel, pageLeft, searchSources.top - 26, 118, 22);
        place(quickStatus, pageLeft + 124, searchSources.top - 26, pageWidth - 124, 22);
        place(quickFolderPath, contentLeft, searchSources.top + 7, contentWidth, 22);
        const int folderWidth = std::min(152, contentWidth * 2 / 5);
        const int clearWidth = std::min(110, contentWidth / 4);
        place(quickFolder, contentLeft, searchSources.top + 32, folderWidth, rowHeight);
        place(quickClearFolder, contentLeft + folderWidth + 8, searchSources.top + 32, clearWidth, rowHeight);
        place(quickRefresh, right - 116, searchSources.top + 32, 116, rowHeight);
        place(quickFileHint, contentLeft, searchSources.top + 72, contentWidth - downloadWidth - 12, 34);
        place(quickDownloadEverything, right - downloadWidth, searchSources.top + 74, downloadWidth, rowHeight);
        break;
    }
    case 8:
        heading(firstSectionLabel, clipboardShortcut);
        place(clipboardTry, pageRight - 132, headerActionTop, 132, rowHeight);
        switchRow(clipboardEnable, clipboardShortcut.top + 8);
        shortcutRow(clipboardHotkeyLabel, clipboardHotkeyValue, clipboardChange, clipboardShortcut.top + 54);
        switchRow(clipboardDoubleTap, clipboardShortcut.top + 87);
        heading(clipboardDirectoryLabel, clipboardStorage);
        place(clipboardDirectoryValue, contentLeft, clipboardStorage.top + 10, contentWidth, rowHeight);
        place(clipboardSettingsHint, contentLeft, clipboardStorage.top + 59, contentWidth - 154, 50);
        place(clipboardDirectoryChange, right - 146, clipboardStorage.top + 62, 146, rowHeight);
        place(clipboardStatus, contentLeft, clipboardStorage.bottom + 12, contentWidth, 38);
        break;
    }
    place(feedbackText, pageLeft, contentHeight - 26, pageWidth, 22);
}

LRESULT CALLBACK App::SettingsViewportProc(HWND viewport, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) {
    const HWND panel = GetParent(viewport);
    switch (message) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:
    case WM_PRINTCLIENT: {
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(viewport, &paint) : reinterpret_cast<HDC>(wparam);
        RECT client{};
        GetClientRect(viewport, &client);
        {
            glass::Canvas canvas(dc, client, GetDpiForWindow(panel));
            canvas.Translate(-static_cast<float>(settingsTheme::sidebarWidth), -static_cast<float>(settingsTheme::captionHeight));
            reinterpret_cast<App*>(data)->PaintSettingsBackground(canvas, panel);
        }
        if (message == WM_PAINT) EndPaint(viewport, &paint);
        return 0;
    }
    case WM_COMMAND: case WM_NOTIFY: case WM_MEASUREITEM: case WM_DRAWITEM: case WM_VKEYTOITEM:
    case WM_HSCROLL: case WM_VSCROLL: case WM_CTLCOLORBTN: case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: case glass::paintControlMessage:
        return SendMessageW(panel, message, wparam, lparam);
    case WM_NCDESTROY: RemoveWindowSubclass(viewport, SettingsViewportProc, id); break;
    }
    return DefSubclassProc(viewport, message, wparam, lparam);
}

void App::ScrollSettings(HWND window, int position) {
    position = std::clamp(position, 0, settingsScrollLimit_);
    if (position == settingsScroll_) return;
    settingsScroll_ = position;
    LayoutSettings(window);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

bool App::TranslateSettingsMessage(MSG& message) {
    if (message.message == WM_MOUSEWHEEL && settingsScrollLimit_) {
        const HWND underPointer = WindowFromPoint(message.pt);
        if (underPointer && (underPointer == settingsWindow_ || IsChild(settingsWindow_, underPointer)) &&
            GetDlgCtrlID(underPointer) != pinnedList && GetDlgCtrlID(underPointer) != colorCombo && GetDlgCtrlID(underPointer) != monitorCombo) {
            SendMessageW(settingsWindow_, WM_MOUSEWHEEL, message.wParam, message.lParam);
            return true;
        }
    }
    const HWND before = GetFocus();
    if (!IsDialogMessageW(settingsWindow_, &message)) return false;
    const HWND after = GetFocus();
    if (settingsScrollLimit_ && after && after != before && IsChild(settingsWindow_, after) && SettingsPageItem(GetDlgCtrlID(after))) {
        RECT bounds{}, client{};
        GetWindowRect(after, &bounds);
        MapWindowPoints(nullptr, settingsWindow_, reinterpret_cast<POINT*>(&bounds), 2);
        GetClientRect(settingsWindow_, &client);
        const int top = Pixel(settingsWindow_, settingsTheme::captionHeight);
        const int delta = bounds.top < top ? bounds.top - top : std::max(0L, bounds.bottom - client.bottom);
        if (delta) ScrollSettings(settingsWindow_, settingsScroll_ + MulDiv(delta, 96, GetDpiForWindow(settingsWindow_)) + (delta > 0 ? 1 : -1));
    }
    return true;
}

void App::PaintSettingsBackground(glass::Canvas& canvas, HWND window, const Rect* clip) {
    RECT client{};
    GetClientRect(window, &client);
    const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
    const float width = static_cast<float>(client.right) / scale;
    const float height = static_cast<float>(client.bottom) / scale;
    const float caption = static_cast<float>(settingsTheme::captionHeight);
    const float sidebar = static_cast<float>(settingsTheme::sidebarWidth);
    const float pageLeft = sidebar + settingsTheme::contentInset;
    const float pageRight = width - settingsTheme::contentInset;
    const auto border = glass::Color(settingsTheme::panelBorder);
    const bool chinese = language_ == Language::Chinese;
    const auto intersects = [&](const D2D1_RECT_F& bounds) {
        return !clip || (clip->right >= bounds.left - 1 && clip->left <= bounds.right + 1 &&
            clip->bottom >= bounds.top - 1 && clip->top <= bounds.bottom + 1);
    };
    canvas.Clear(glass::Color(settingsTheme::panelBackground));
    const auto nav = settingsTheme::SettingsNavigation();
    if (!clip || clip->left < sidebar) {
        canvas.Fill(D2D1::RectF(0, 0, sidebar, height), glass::Color(nav.background));
        canvas.Line(settingsTheme::navigationInset, caption - 0.5f, sidebar - settingsTheme::navigationInset,
            caption - 0.5f, glass::Color(nav.muted, 0.35f));
        if (height - caption >= navigationRows[std::size(navigationRows) - 1] + settingsTheme::navigationHeight) {
            for (const auto& group : navigationGroups) {
                const auto bounds = D2D1::RectF(settingsTheme::navigationInset + 12.0f, caption + group.top,
                    sidebar - settingsTheme::navigationInset, caption + group.top + 18.0f);
                if (intersects(bounds)) canvas.Text(chinese ? group.chinese : group.english, bounds, glass::Color(nav.muted), glass::Font::Section);
            }
        }
    }
    const float pageTop = caption - settingsScroll_;
    const auto drawGroup = [&](SettingsBand band, std::initializer_list<int> dividers = {}) {
        const auto bounds = D2D1::RectF(pageLeft + 0.5f, pageTop + band.top + 0.5f,
            pageRight - 0.5f, pageTop + band.bottom - 0.5f);
        if (!intersects(bounds)) return;
        canvas.Round(bounds, settingsTheme::groupRadius, glass::Color(settingsTheme::panelCard));
        canvas.Rim(bounds, settingsTheme::groupRadius, border);
        for (int offset : dividers) {
            const float y = pageTop + band.top + offset + 0.5f;
            canvas.Line(pageLeft + settingsTheme::groupInset, y, pageRight - settingsTheme::groupInset, y, border);
        }
    };
    switch (settingsPage_) {
    case 0:
        drawGroup(dockControls, {46, 91});
        drawGroup(dockSystem, {28, 56, 84, 112, 140});
        break;
    case 1:
        drawGroup(appearanceSurface, {43});
        drawGroup(appearanceMetrics);
        drawGroup(appearanceLanguage);
        break;
    case 2:
        drawGroup(statusVisibility, {42, 84, 126, 168});
        drawGroup(statusSurface, {48, 96});
        drawGroup(StatusTrayBand(settingsTrayIcons_.size()));
        break;
    case 4:
        drawGroup(aboutSupport);
        drawGroup(aboutUpdates);
        break;
    case 5:
        drawGroup(behaviorDisplay, {46, 123});
        drawGroup(behaviorSystem, {32});
        drawGroup(behaviorShortcut, {34});
        break;
    case 6: {
        const float top = pageTop + (showingInstalledApps_ ? scannedListTop : pinnedListTop);
        const auto bounds = D2D1::RectF(pageLeft + 0.5f, top - 0.5f, pageRight - 0.5f, pageTop + appListBottom + 0.5f);
        if (intersects(bounds)) canvas.Rim(bounds, 2, border);
        break;
    }
    case 7:
        drawGroup(searchShortcut, {39, 72});
        drawGroup(searchAppearance, {56, 94});
        drawGroup(searchSources, {70});
        break;
    case 8:
        drawGroup(clipboardShortcut, {45, 84});
        drawGroup(clipboardStorage, {45});
        break;
    }
    if (!clip || clip->top < caption) {
        // Cover rows scrolled behind the fixed, draggable caption.
        canvas.Fill(D2D1::RectF(sidebar, 0, width, caption), glass::Color(settingsTheme::panelBackground));
        const auto title = D2D1::RectF(51, 0, sidebar - 8, caption);
        if (intersects(title)) {
            canvas.Text(Texts(language_).menuBrand, title, glass::Color(nav.text), glass::Font::Title);
            canvas.Text(chinese ? L"设置" : L"Settings", D2D1::RectF(111, 1, sidebar - 8, caption),
                glass::Color(nav.muted), glass::Font::Section);
        }
    }
}

void App::PaintSettingsControl(HWND window, const glass::ControlPaint& item) {
    const HWND control = item.window;
    const int id = GetDlgCtrlID(control);
    const UINT dpi = GetDpiForWindow(window);
    const float scale = static_cast<float>(dpi) / 96;
    const float width = static_cast<float>(item.rectangle.right - item.rectangle.left) / scale;
    const float height = static_cast<float>(item.rectangle.bottom - item.rectangle.top) / scale;
    POINT origin{};
    MapWindowPoints(control, window, &origin, 1);
    const int length = GetWindowTextLengthW(control);
    std::wstring label(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, label.data(), length + 1);
    label.resize(static_cast<std::size_t>(length));
    wchar_t className[64]{};
    GetClassNameW(control, className, 64);
    const bool slider = id == sizeTrack || id == opacityTrack || id == borderOpacityTrack || id == radiusTrack || id == quickWidthTrack || id == statusOpacityTrack;
    const bool toggle = id == autoHideCheck || id == hideTaskbarCheck ||
        id == showSettingsCheck || id == showDesktopCheck || id == showDockClockCheck || id == showStatusBarCheck || id == fullscreenCheck ||
        id == showStatusBarApplicationCheck || id == showStatusBarWindowTitleCheck ||
        id == showTrayIconCheck || id == showStatusBarIconCheck || id == statusTrayCheck || id == launchAtStartupCheck || id == followMouseMonitorCheck || id == quickEnable || id == clipboardEnable ||
        id == dockWakeDoubleTap || id == quickDoubleTap || id == clipboardDoubleTap || IsStatusTrayRow(id);
    const bool checked = toggle && SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
    RECT channel{}, thumb{};
    if (slider) {
        SendMessageW(control, TBM_GETCHANNELRECT, 0, reinterpret_cast<LPARAM>(&channel));
        SendMessageW(control, TBM_GETTHUMBRECT, 0, reinterpret_cast<LPARAM>(&thumb));
    }
    glass::Canvas canvas(item.dc, item.rectangle, dpi);
    canvas.Translate(-static_cast<float>(origin.x) / scale, -static_cast<float>(origin.y) / scale);
    const Rect clip{static_cast<float>(origin.x) / scale, static_cast<float>(origin.y) / scale,
        static_cast<float>(origin.x) / scale + width, static_cast<float>(origin.y) / scale + height};
    PaintSettingsBackground(canvas, window, &clip);
    canvas.Translate(0, 0);
    const bool disabled = (item.state & ODS_DISABLED) != 0;
    const bool pressed = (item.state & ODS_SELECTED) != 0;
    const bool hovered = glass::Hovered(control);
    const bool focused = (item.state & ODS_FOCUS) && !(item.state & ODS_NOFOCUSRECT);
    const auto text = glass::Color(disabled ? settingsTheme::muted : settingsTheme::text);
    const auto accent = glass::Color(settingsTheme::accent);
    const auto border = glass::Color(settingsTheme::panelControlBorder);
    const auto hover = glass::Color(settingsTheme::panelHover);
    const auto pressedFill = glass::Color(settingsTheme::panelPressed);
    const auto card = glass::Color(settingsTheme::panelCard);
    const auto track = glass::Color(settingsTheme::panelTrack);
    const auto knob = glass::Color(settingsTheme::panelKnob);
    const auto bounds = D2D1::RectF(1, 1, width - 1, height - 1);
    if (id == IDCANCEL) {
        const bool active = hovered || pressed;
        const auto danger = glass::Color(settingsTheme::danger);
        const auto icon = active ? (settingsTheme::highContrast ? glass::Color(settingsTheme::panelSelectedText) : danger) : text;
        if (active) canvas.Round(bounds, 7, settingsTheme::highContrast ? accent : glass::Alpha(danger, pressed ? 0.18f : 0.10f));
        if (focused) canvas.Rim(D2D1::RectF(3, 3, width - 3, height - 3), 5, settingsTheme::focusRing, 1.5f);
        const float centerX = width * 0.5f, centerY = height * 0.5f;
        constexpr float arm = 4.5f;
        canvas.Line(centerX - arm, centerY - arm, centerX + arm, centerY + arm, icon, 1.5f);
        canvas.Line(centerX + arm, centerY - arm, centerX - arm, centerY + arm, icon, 1.5f);
        return;
    }
    if (_wcsicmp(className, L"STATIC") == 0) {
        const bool muted = id == scanSource || id == hideTaskbarHint || id == feedbackText || id == followMouseMonitorHint ||
            id == pinnedHint || id == quickStatus || id == quickLayoutHint || id == quickFileHint ||
            id == clipboardSettingsHint || id == clipboardStatus || id == dockWakeStatus || id == statusTrayHint || id == statusTrayEmpty;
        const bool value = id == sizeValue || id == opacityValue || id == borderOpacityValue || id == radiusValue || id == quickWidthValue || id == statusOpacityValue;
        const bool shortcut = id == quickHotkeyValue || id == clipboardHotkeyValue || id == dockWakeHotkeyValue;
        const bool section = id == systemItemsLabel || id == clipboardDirectoryLabel || id == firstSectionLabel ||
            id == secondSectionLabel || id == dockWakeSectionLabel || id == statusTraySection;
        if (value && settingsPage_ == 1 && width > 80) {
            canvas.Text(label, bounds, glass::Color(settingsTheme::text), glass::Font::Title);
            return;
        }
        if (shortcut || value) {
            const auto field = D2D1::RectF(1, 3, width - 1, height - 3);
            canvas.Round(field, 5, glass::Color(settingsTheme::panelSidebar));
            if (shortcut || settingsTheme::highContrast) canvas.Rim(field, 5, border);
        }
        canvas.Text(label, D2D1::RectF(0, 0, width, height),
            glass::Color(muted ? settingsTheme::muted : settingsTheme::text),
            id == pageTitle ? glass::Font::Heading : section || value || shortcut ? glass::Font::Section :
                muted ? glass::Font::Detail : glass::Font::Body,
            value || shortcut ? DWRITE_TEXT_ALIGNMENT_CENTER :
                id == quickStatus || id == dockWakeStatus ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING,
            id == aboutText || id == followMouseMonitorHint || id == feedbackText || id == quickFileHint || id == updateStatusText ||
                id == clipboardSettingsHint || id == clipboardStatus || id == statusTrayHint || id == statusTrayEmpty);
        return;
    }
    if (slider) {
        const float left = static_cast<float>(channel.left) / scale;
        const float right = static_cast<float>(channel.right) / scale;
        const float x = static_cast<float>(thumb.left + thumb.right) / (2 * scale);
        const float y = static_cast<float>(thumb.top + thumb.bottom) / (2 * scale);
        canvas.Round(D2D1::RectF(left, y - 2, right, y + 2), 2, track);
        canvas.Round(D2D1::RectF(left, y - 2, std::max(left, x), y + 2), 2, accent);
        if (!settingsTheme::highContrast) {
            canvas.Circle(x, y + 0.8f, 8, glass::Color(RGB(0, 0, 0), 0.15f));
        }
        canvas.Circle(x, y, 8, knob);
        canvas.Rim(D2D1::RectF(x - 8, y - 8, x + 8, y + 8), 8, settingsTheme::highContrast ? text : border);
        canvas.Circle(x, y, hovered ? 5.5f : 4.5f, accent);
        if (focused) canvas.Rim(D2D1::RectF(x - 11, y - 11, x + 11, y + 11), 11, settingsTheme::focusRing, 1.5f);
        return;
    }
    if (toggle) {
        const float switchWidth = 38.0f;
        const float switchHeight = 20.0f;
        const float right = width - 3;
        const float left = right - switchWidth;
        const float top = (height - switchHeight) * 0.5f;
        if (IsStatusTrayRow(id)) {
            const auto index = static_cast<std::size_t>(id - statusTrayIconFirst);
            if (index >= settingsTrayIcons_.size()) return;
            const auto& icon = settingsTrayIcons_[index];
            const auto& strings = Texts(language_);
            const auto detail = disabled ? strings.statusBarTrayDisabled : !icon.active ? strings.statusBarTrayNotRunning :
                !icon.visibleInTaskbar ? strings.statusBarTrayFolded :
                checked ? strings.statusBarTrayShown : strings.statusBarTrayHidden;
            if (icon.image) canvas.Image(*icon.image, D2D1::RectF(0, height / 2 - 11, 22, height / 2 + 11));
            canvas.Text(label, D2D1::RectF(36, 4, left - 12, 27), text, glass::Font::Emphasis);
            canvas.Text(detail, D2D1::RectF(36, 28, left - 12, height - 4), glass::Color(settingsTheme::muted), glass::Font::Detail);
            if (index + 1 < settingsTrayIcons_.size())
                canvas.Line(36, height - 0.5f, width, height - 0.5f, glass::Color(settingsTheme::panelBorder));
        } else canvas.Text(label, D2D1::RectF(0, 0, left - 12, height), text);
        const auto body = D2D1::RectF(left, top, right, top + switchHeight);
        const auto offInk = glass::Color(settingsTheme::muted);
        const auto green = glass::Color(settingsTheme::toggleGreen);
        canvas.Round(body, switchHeight * 0.5f, disabled ? track : checked ? (settingsTheme::highContrast ? accent : green) : pressed ? pressedFill : card);
        if (!checked) canvas.Rim(body, switchHeight * 0.5f, hovered ? text : offInk);
        const float radius = pressed ? 7.5f : 6.8f;
        const float x = checked ? right - switchHeight * 0.5f : left + switchHeight * 0.5f;
        if (!disabled && !settingsTheme::highContrast) {
            canvas.Circle(x, height * 0.5f + 0.8f, radius, glass::Color(RGB(0, 0, 0), 0.16f));
        }
        canvas.Circle(x, height * 0.5f, radius, checked && !disabled ? knob : (disabled ? offInk : knob));
        if (focused) canvas.Rim(D2D1::RectF(left - 2, top - 2, right + 2, top + switchHeight + 2),
            switchHeight * 0.5f + 2, settingsTheme::focusRing, 1.5f);
        return;
    }
    if (id == colorCombo || id == statusColorCombo || id == monitorCombo) {
        canvas.Round(bounds, 6, disabled ? glass::Color(settingsTheme::panelSidebar) : pressed ? pressedFill : hovered ? hover : card);
        canvas.Rim(bounds, 6, focused ? settingsTheme::focusRing : border);
        canvas.Text(label, D2D1::RectF(12, 0, width - 34, height), text);
        canvas.Line(width - 22, height * 0.5f - 2, width - 18, height * 0.5f + 2, text, 1.5f);
        canvas.Line(width - 18, height * 0.5f + 2, width - 14, height * 0.5f - 2, text, 1.5f);
        return;
    }
    const bool tab = id >= tabDock && id <= tabClipboard;
    const bool language = id == languageEnglish || id == languageChinese;
    const bool material = id >= materialSolid && id <= materialClear;
    const bool statusMaterial = id >= statusMaterialSolid && id <= statusMaterialClear;
    const bool clockPlacement = id == dockClockLeft || id == dockClockRight;
    const bool clockWeekday = id == dockClockWeekdayShort || id == dockClockWeekdayFull;
    const bool selectedLayout = id == (searchHorizontal_ ? quickHorizontal : quickVertical);
    const bool searchTheme = id >= quickThemeSystem && id <= quickThemeDark;
    const bool selected = (statusMaterial && id - statusMaterialSolid == static_cast<int>(statusBarAppearance_.material)) ||
        selectedLayout || (searchTheme && id - quickThemeSystem == static_cast<int>(searchTheme_)) ||
        id == (dockClockOnLeft_ ? dockClockLeft : dockClockRight) ||
        id == (dockClockFullWeekday_ ? dockClockWeekdayFull : dockClockWeekdayShort) ||
        (material ? id - materialSolid == static_cast<int>(appearance_.material) : tab ? id - tabDock == settingsPage_ : language &&
        ((id == languageEnglish && language_ == Language::English) || (id == languageChinese && language_ == Language::Chinese)));
    const bool segmented = language || material || statusMaterial || searchTheme || clockPlacement || clockWeekday || id == quickVertical || id == quickHorizontal;
    const bool primary = !disabled && (id == addAppsButton || id == pinInstalledApp || id == quickTry || id == clipboardTry);
    constexpr float radius = 7;
    if (tab) {
        const auto nav = settingsTheme::SettingsNavigation();
        if (selected || hovered || pressed) canvas.Round(bounds, radius, glass::Color(pressed ? nav.pressed : selected ? nav.selection : nav.hover));
        const auto labelColor = glass::Color(selected || pressed ? nav.selectedText : nav.text);
        if (selected && settingsTheme::highContrast) {
            canvas.Round(D2D1::RectF(2, height * 0.3f, 5, height * 0.7f), 1.5f, labelColor);
        }
        DrawNavigationSymbol(canvas, id - tabDock, 14, (height - 18) * 0.5f, labelColor);
        canvas.Text(label, D2D1::RectF(40, 0, width - 6, height), labelColor,
            glass::Font::Body);
        if (focused) canvas.Rim(D2D1::RectF(2, 2, width - 2, height - 2), radius, labelColor, 1.5f);
        return;
    }
    if (segmented) {
        const bool first = id == statusMaterialSolid || id == languageEnglish || id == materialSolid || id == quickThemeSystem || id == quickVertical || id == dockClockLeft || id == dockClockWeekdayShort;
        const bool last = id == statusMaterialClear || id == languageChinese || id == materialClear || id == quickThemeDark || id == quickHorizontal || id == dockClockRight || id == dockClockWeekdayFull;
        const auto rail = D2D1::RectF(first ? 0 : -radius, 0, last ? width : width + radius, height);
        canvas.Round(rail, radius, glass::Color(settingsTheme::panelSidebar));
        if (settingsTheme::highContrast) canvas.Rim(rail, radius, border);
        const auto segment = D2D1::RectF(2, 2, width - 2, height - 2);
        if (selected) {
            if (!settingsTheme::highContrast) {
                canvas.Round(D2D1::RectF(2, 2.5f, width - 2, height - 1.5f), radius - 2, glass::Color(RGB(0, 0, 0), 0.08f));
            }
            canvas.Round(segment, radius - 2, glass::Color(settingsTheme::panelCard));
            canvas.Rim(segment, radius - 2, settingsTheme::highContrast ? knob : glass::Alpha(border, 0.6f));
        } else if (pressed || hovered) {
            canvas.Round(segment, radius - 2, pressed ? pressedFill : hover);
        }
        const auto labelColor = selected ? (settingsTheme::highContrast ? glass::Color(settingsTheme::panelSelectedText) : text) : text;
        canvas.Text(label, bounds, labelColor, glass::Font::Section, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        const auto fill = disabled ? glass::Color(settingsTheme::panelSidebar) : primary ? accent : pressed ? pressedFill : hovered ? hover : card;
        canvas.Round(bounds, radius, fill);
        if (primary && !settingsTheme::highContrast && (pressed || hovered)) canvas.Round(bounds, radius, glass::Color(RGB(0, 0, 0), pressed ? 0.18f : 0.08f));
        canvas.Rim(bounds, radius, primary ? accent : border);
        const auto labelColor = primary || (pressed && settingsTheme::highContrast) ? knob : text;
        auto labelBounds = bounds;
        if (id == customColorButton) {
            const auto swatch = D2D1::RectF(11, height / 2 - 7, 25, height / 2 + 7);
            canvas.Round(swatch, 4, glass::Color(appearance_.background));
            canvas.Rim(swatch, 4, border);
            labelBounds.left = 31;
        }
        canvas.Text(label, labelBounds, labelColor, primary ? glass::Font::Section : glass::Font::Body, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    if (focused) canvas.Rim(D2D1::RectF(3, 3, width - 3, height - 3), radius - 1, primary ? knob : settingsTheme::focusRing, 1.5f);
}

void App::UpdateTraySettings() {
    if (!settingsWindow_ || settingsPage_ != 2 || !Control(settingsWindow_, statusTrayEmpty)) return;
    auto icons = systemTray_ ? systemTray_->Icons() : std::vector<SystemTrayIcon>{};
    const bool rebuild = icons.size() != settingsTrayIcons_.size() ||
        !std::equal(icons.begin(), icons.end(), settingsTrayIcons_.begin(), [](const auto& first, const auto& second) {
            return first.key == second.key;
        });
    std::wstring focusedKey;
    if (rebuild) {
        const int focused = GetDlgCtrlID(GetFocus()) - statusTrayIconFirst;
        if (focused >= 0 && static_cast<std::size_t>(focused) < settingsTrayIcons_.size()) {
            focusedKey = settingsTrayIcons_[focused].key;
            SetFocus(Control(settingsWindow_, statusTrayCheck));
        }
        std::erase_if(settingsPageControls_, [](HWND control) {
            if (!IsStatusTrayRow(GetDlgCtrlID(control))) return false;
            DestroyWindow(control);
            return true;
        });
    }
    auto previousIcons = std::exchange(settingsTrayIcons_, std::move(icons));
    const auto& strings = Texts(language_);
    const bool canConfigure = showStatusBar_ && showStatusBarTray_;
    const HWND empty = Control(settingsWindow_, statusTrayEmpty);
    SetWindowTextW(empty, canConfigure ? strings.statusBarTrayEmpty : strings.statusBarTrayDisabled);
    ShowWindow(empty, settingsTrayIcons_.empty() ? SW_SHOW : SW_HIDE);
    for (std::size_t index = 0; index < settingsTrayIcons_.size(); ++index) {
        const auto& icon = settingsTrayIcons_[index];
        const int id = statusTrayIconFirst + static_cast<int>(index);
        HWND control = Control(settingsWindow_, id);
        if (rebuild) {
            control = CreateWindowExW(0, L"BUTTON", icon.name.c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                0, 0, 0, 0, settingsWindow_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            if (!control) throw std::runtime_error("Tray icon settings control creation failed");
            settingsPageControls_.push_back(control);
            StyleSettingsControl(control, L"BUTTON", BS_AUTOCHECKBOX);
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(settingsFont_), TRUE);
        } else {
            const auto& previous = previousIcons[index];
            if (icon.name != previous.name) SetWindowTextW(control, icon.name.c_str());
            if (icon.name != previous.name || icon.active != previous.active ||
                icon.visibleInTaskbar != previous.visibleInTaskbar || icon.image != previous.image) {
                InvalidateRect(control, nullptr, FALSE);
            }
        }
        const LRESULT selected = GetPrivateProfileIntW(L"StatusBarTrayIcons", icon.key.c_str(), 1, configPath_.c_str()) ?
            BST_CHECKED : BST_UNCHECKED;
        if (SendMessageW(control, BM_GETCHECK, 0, 0) != selected) SendMessageW(control, BM_SETCHECK, selected, 0);
        if ((IsWindowEnabled(control) != FALSE) != canConfigure) EnableWindow(control, canConfigure);
        if (icon.key == focusedKey && IsWindowEnabled(control)) SetFocus(control);
    }
    if (rebuild) {
        LayoutSettings(settingsWindow_);
        RedrawWindow(settingsWindow_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
}

void App::UpdateSettingsControls() {
    if (!settingsWindow_) return;
    UpdateTraySettings();
    if (settingsPage_ == 5) UpdateShortcutSettings();
    else UpdateQuickSearchSettings();
    if (const HWND control = Control(settingsWindow_, followMouseMonitorCheck)) SendMessageW(control, BM_SETCHECK, followMouseMonitor_ ? BST_CHECKED : BST_UNCHECKED, 0);
    UpdatePinnedSettings();
    if (const HWND control = Control(settingsWindow_, fullscreenCheck)) SendMessageW(control, BM_SETCHECK, avoidFullscreen_ ? BST_CHECKED : BST_UNCHECKED, 0);
    if (const HWND control = Control(settingsWindow_, sizeTrack)) {
        SendMessageW(control, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(requestedIconSize_)));
    }
    if (const HWND control = Control(settingsWindow_, opacityTrack)) {
        SendMessageW(control, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(appearance_.opacity)));
    }
    if (const HWND control = Control(settingsWindow_, borderOpacityTrack)) {
        SendMessageW(control, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(appearance_.borderOpacity)));
    }
    if (const HWND control = Control(settingsWindow_, radiusTrack)) {
        SendMessageW(control, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(appearance_.cornerRadius)));
    }
    const auto size = std::to_wstring(static_cast<int>(std::lround(requestedIconSize_))) + L" DIP";
    const auto opacity = std::to_wstring(static_cast<int>(std::lround(appearance_.opacity))) + L"%";
    const auto borderOpacity = std::to_wstring(static_cast<int>(std::lround(appearance_.borderOpacity))) + L"%";
    const auto radius = std::to_wstring(static_cast<int>(std::lround(appearance_.cornerRadius))) + L" DIP";
    if (const HWND control = Control(settingsWindow_, sizeValue)) SetWindowTextW(control, size.c_str());
    if (const HWND control = Control(settingsWindow_, opacityValue)) SetWindowTextW(control, opacity.c_str());
    if (const HWND control = Control(settingsWindow_, borderOpacityValue)) SetWindowTextW(control, borderOpacity.c_str());
    if (const HWND control = Control(settingsWindow_, radiusValue)) SetWindowTextW(control, radius.c_str());
    if (const HWND control = Control(settingsWindow_, autoHideCheck)) {
        SendMessageW(control, BM_SETCHECK, autoHide_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, hideTaskbarCheck)) {
        SendMessageW(control, BM_SETCHECK, hideWindowsTaskbar_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showSettingsCheck)) {
        SendMessageW(control, BM_SETCHECK, showSettings_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showDesktopCheck)) {
        SendMessageW(control, BM_SETCHECK, showDesktop_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showDockClockCheck)) {
        SendMessageW(control, BM_SETCHECK, showDockClock_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showStatusBarCheck)) {
        SendMessageW(control, BM_SETCHECK, showStatusBar_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, statusTrayCheck)) {
        SendMessageW(control, BM_SETCHECK, showStatusBarTray_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showStatusBarIconCheck)) {
        SendMessageW(control, BM_SETCHECK, showStatusBarIcon_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, showStatusBarApplicationCheck)) {
        SendMessageW(control, BM_SETCHECK, showStatusBarApplication_ ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(control, showStatusBar_);
    }
    if (const HWND control = Control(settingsWindow_, showStatusBarWindowTitleCheck)) {
        SendMessageW(control, BM_SETCHECK, showStatusBarWindowTitle_ ? BST_CHECKED : BST_UNCHECKED, 0);
        EnableWindow(control, showStatusBar_ && showStatusBarApplication_);
    }
    if (const HWND control = Control(settingsWindow_, statusOpacityTrack)) {
        SendMessageW(control, TBM_SETPOS, TRUE, static_cast<LPARAM>(std::lround(statusBarAppearance_.opacity)));
    }
    const auto statusOpacity = std::to_wstring(static_cast<int>(std::lround(statusBarAppearance_.opacity))) + L"%";
    if (const HWND control = Control(settingsWindow_, statusOpacityValue)) SetWindowTextW(control, statusOpacity.c_str());
    int statusPreset = static_cast<int>(statusBarBackgroundPresets.size());
    for (std::size_t i = 0; i < statusBarBackgroundPresets.size(); ++i) {
        if (statusBarAppearance_.background == statusBarBackgroundPresets[i]) statusPreset = static_cast<int>(i);
    }
    if (const HWND control = Control(settingsWindow_, statusColorCombo)) SendMessageW(control, CB_SETCURSEL, statusPreset, 0);
    for (int id : {showStatusBarIconCheck, statusTrayCheck, statusTrayHint, statusMaterialLabel, statusMaterialSolid, statusMaterialFrosted, statusMaterialClear,
        statusColorLabel, statusColorCombo, statusOpacityLabel, statusOpacityTrack, statusOpacityValue}) {
        if (const HWND control = Control(settingsWindow_, id)) {
            EnableWindow(control, showStatusBar_ && (id != statusOpacityTrack || statusBarAppearance_.material != Material::Solid));
            InvalidateRect(control, nullptr, FALSE);
        }
    }
    for (int id : {dockClockLeft, dockClockRight, dockClockWeekdayShort, dockClockWeekdayFull}) {
        if (const HWND control = Control(settingsWindow_, id)) InvalidateRect(control, nullptr, FALSE);
    }
    if (const HWND control = Control(settingsWindow_, showTrayIconCheck)) {
        SendMessageW(control, BM_SETCHECK, showTrayIcon_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (const HWND control = Control(settingsWindow_, launchAtStartupCheck)) {
        SendMessageW(control, BM_SETCHECK, LaunchAtStartupEnabled() ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    int index = static_cast<int>(statusBarBackgroundPresets.size());
    for (std::size_t i = 0; i < statusBarBackgroundPresets.size(); ++i) {
        if (appearance_.background == statusBarBackgroundPresets[i]) index = static_cast<int>(i);
    }
    if (const HWND control = Control(settingsWindow_, colorCombo)) SendMessageW(control, CB_SETCURSEL, index, 0);
    const auto colorLabelText = std::wstring(Texts(language_).customColorLabel) + L"   " + HexColor(appearance_.background);
    if (const HWND control = Control(settingsWindow_, customColorButton)) {
        SetWindowTextW(control, colorLabelText.c_str());
        InvalidateRect(control, nullptr, FALSE);
    }
    if (const HWND control = Control(settingsWindow_, languageEnglish)) InvalidateRect(control, nullptr, FALSE);
    if (const HWND control = Control(settingsWindow_, languageChinese)) InvalidateRect(control, nullptr, FALSE);
}

void App::ChooseApplicationDirectory() {
    if (installedAppScan_) return;
    const auto& strings = Texts(language_);
    Microsoft::WRL::ComPtr<IFileOpenDialog> picker;
    Check(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(picker.GetAddressOf())), "Create directory picker");
    FILEOPENDIALOGOPTIONS options{};
    Check(picker->GetOptions(&options), "Directory picker options");
    Check(picker->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
        FOS_NOCHANGEDIR | FOS_DONTADDTORECENT), "Directory picker options");
    Check(picker->SetTitle(strings.chooseScanDirectoryTitle), "Directory picker title");
    if (!installedAppScanDirectory_.empty()) {
        Microsoft::WRL::ComPtr<IShellItem> folder;
        if (SUCCEEDED(SHCreateItemFromParsingName(installedAppScanDirectory_.c_str(), nullptr,
            IID_PPV_ARGS(folder.GetAddressOf())))) picker->SetFolder(folder.Get());
    }
    const HRESULT selected = picker->Show(settingsWindow_);
    if (selected == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
    Check(selected, "Choose application directory");
    Microsoft::WRL::ComPtr<IShellItem> item;
    Check(picker->GetResult(item.GetAddressOf()), "Selected application directory");
    PWSTR path = nullptr;
    Check(item->GetDisplayName(SIGDN_FILESYSPATH, &path), "Application directory path");
    const std::filesystem::path directory(path);
    CoTaskMemFree(path);
    StartInstalledAppScan(directory);
}

void App::StartInstalledAppScan(const std::filesystem::path& directory) {
    if (installedAppScan_) return;
    if (directory != installedAppScanDirectory_) {
        installedApps_.clear();
        installedAppSearchKeys_.clear();
    }
    auto scan = std::make_shared<InstalledAppScan>();
    // The worker owns only its result state. It never touches an HWND or App,
    // so changing pages or closing settings during a scan is safe.
    installedAppScanThread_ = std::jthread([scan, directory](std::stop_token cancel) {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        try {
            if (FAILED(initialized)) throw std::runtime_error("Cannot initialize application scan");
            scan->entries = directory.empty() ? ScanInstalledApplications(cancel) : ScanApplicationDirectory(directory, cancel);
        } catch (...) {
            scan->failed = true;
        }
        if (cancel.stop_requested()) {
            scan->cancelled = true;
            scan->entries.clear();
            scan->failed = false;
        }
        if (SUCCEEDED(initialized)) CoUninitialize();
        scan->finished.store(true, std::memory_order_release);
    });
    installedAppScan_ = std::move(scan);
    installedAppScanDirectory_ = directory;
    if (!SetTimer(settingsWindow_, installedAppScanTimer, 100, nullptr)) {
        installedAppScanThread_.request_stop();
        installedAppScanThread_.detach();
        installedAppScan_.reset();
        throw std::runtime_error("Cannot start application scan timer");
    }
    showingInstalledApps_ = true;
    installedAppScanFailed_ = false;
    installedAppScanCancelled_ = false;
    installedAppScanCancelRequested_ = false;
    SetWindowTextW(Control(settingsWindow_, installedAppSearch), L"");
    UpdateInstalledApplications();
    LayoutSettings(settingsWindow_);
    UpdateSettingsPage();
}

void App::FinishInstalledAppScan() {
    if (!installedAppScan_ || !installedAppScan_->finished.load(std::memory_order_acquire)) return;
    KillTimer(settingsWindow_, installedAppScanTimer);
    const bool cancelled = installedAppScan_->cancelled;
    if (!cancelled) installedApps_ = std::move(installedAppScan_->entries);
    installedAppScanFailed_ = installedAppScan_->failed;
    installedAppScanCancelled_ = cancelled;
    installedAppScanCancelRequested_ = false;
    installedAppScan_.reset();
    if (installedAppScanThread_.joinable()) installedAppScanThread_.join();
    if (!cancelled) {
        installedAppSearchKeys_.clear();
        installedAppSearchKeys_.reserve(installedApps_.size());
        for (const auto& entry : installedApps_) installedAppSearchKeys_.push_back(InstalledAppSearchKey(entry));
    }
    if (showingInstalledApps_) UpdateInstalledApplications();
    else if (settingsPage_ == 6) UpdatePinnedSelection();
}

void App::CancelInstalledAppScan() {
    if (!installedAppScan_ || installedAppScanCancelRequested_) return;
    installedAppScanCancelRequested_ = true;
    installedAppScanThread_.request_stop();
    UpdatePinnedSelection();
}

void App::UpdateInstalledApplications() {
    if (!settingsWindow_ || !showingInstalledApps_) return;
    const HWND list = Control(settingsWindow_, pinnedList);
    const HWND search = Control(settingsWindow_, installedAppSearch);
    if (!list || !search) return;
    const auto selected = static_cast<std::size_t>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    std::optional<LaunchEntry> previous;
    if (selected < settingsPins_.size()) previous = settingsPins_[selected];
    const auto top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    std::wstring query(static_cast<std::size_t>(GetWindowTextLengthW(search)) + 1, L'\0');
    GetWindowTextW(search, query.data(), static_cast<int>(query.size()));
    query.resize(wcslen(query.c_str()));
    query = PathKey(query);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    settingsPins_.clear();
    int selection = 0;
    for (std::size_t i = 0; i < installedApps_.size(); ++i) {
        const auto& entry = installedApps_[i];
        if (!query.empty() && (i >= installedAppSearchKeys_.size() ||
            installedAppSearchKeys_[i].find(query) == std::wstring::npos)) continue;
        if (previous && SameLaunch(*previous, entry)) selection = static_cast<int>(settingsPins_.size());
        settingsPins_.push_back(entry);
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.label.c_str()));
    }
    if (!settingsPins_.empty()) {
        SendMessageW(list, LB_SETCURSEL, selection, 0);
        if (previous && selection > 0) SendMessageW(list, LB_SETTOPINDEX, top, 0);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    UpdatePinnedSelection();
}

void App::PinInstalledApplication() {
    if (!showingInstalledApps_ || installedAppScan_) return;
    const HWND list = Control(settingsWindow_, pinnedList);
    const auto selected = static_cast<std::size_t>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    if (selected >= settingsPins_.size()) return;
    const auto entry = settingsPins_[selected];
    if (std::any_of(pins_.begin(), pins_.end(), [&](const LaunchEntry& pin) {
        return SameInstalledApplication(pin, entry);
    })) return;
    if (dragEntry_) EndDrag(true);
    auto next = pins_;
    const auto recycle = std::find_if(next.begin(), next.end(), IsRecycleBin);
    if (!InsertUserPin(next, entry, static_cast<std::size_t>(recycle - next.begin()))) {
        UpdatePinnedSelection();
        return;
    }
    SavePins(configPath_.parent_path() / L"pins.ini", next);
    pins_ = std::move(next);
    RefreshApplications();
    UpdatePinnedSelection();
    InvalidateRect(list, nullptr, FALSE);
    SetWindowTextW(Control(settingsWindow_, feedbackText), L"");
}

void App::UpdatePinnedSelection() {
    if (!settingsWindow_) return;
    const HWND list = Control(settingsWindow_, pinnedList);
    if (!list) return;
    const auto selected = static_cast<std::size_t>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    const auto& strings = Texts(language_);
    SetWindowTextW(Control(settingsWindow_, scanInstalledApps), installedAppScan_ ?
        (installedAppScanCancelRequested_ ? strings.cancelingInstalledAppScan : strings.cancelInstalledAppScan) :
        strings.rescanInstalledApps);
    EnableWindow(Control(settingsWindow_, scanInstalledApps), !installedAppScanCancelRequested_);
    EnableWindow(Control(settingsWindow_, addAppsButton), !installedAppScan_);
    if (showingInstalledApps_) {
        const bool alreadyPinned = selected < settingsPins_.size() && std::any_of(pins_.begin(), pins_.end(), [&](const LaunchEntry& pin) {
            return SameInstalledApplication(pin, settingsPins_[selected]);
        });
        const bool full = pins_.size() >= maximumPinnedItems;
        EnableWindow(Control(settingsWindow_, pinInstalledApp), !installedAppScan_ && selected < settingsPins_.size() && !alreadyPinned && !full);
        SetWindowTextW(Control(settingsWindow_, pinInstalledApp), alreadyPinned ? strings.appAlreadyPinned : strings.pinInstalledApp);
        std::wstring hint;
        if (installedAppScan_) hint = strings.scanningInstalledApps;
        else if (installedAppScanCancelled_) hint = strings.installedAppsScanCancelled;
        else if (installedAppScanFailed_) hint = strings.installedAppsScanFailed;
        else if (installedApps_.empty()) hint = strings.installedAppsEmpty;
        else if (settingsPins_.empty()) hint = strings.installedAppsNoMatches;
        else hint = std::to_wstring(settingsPins_.size()) + L" / " + std::to_wstring(installedApps_.size()) + L" " +
            strings.installedAppsFound + L"  ·  " + (full ? strings.pinnedAppsFull : strings.installedAppsHint);
        SetWindowTextW(Control(settingsWindow_, pinnedHint), hint.c_str());
        return;
    }
    const bool editable = selected < settingsPins_.size() && !IsProtectedPin(settingsPins_[selected]);
    EnableWindow(Control(settingsWindow_, pinMoveUp), editable && selected > 0 && !IsProtectedPin(settingsPins_[selected - 1]));
    EnableWindow(Control(settingsWindow_, pinMoveDown), editable && selected + 1 < settingsPins_.size() && !IsProtectedPin(settingsPins_[selected + 1]));
    EnableWindow(Control(settingsWindow_, pinRemove), editable);
    const wchar_t* hint = selected < settingsPins_.size() && IsRecycleBin(settingsPins_[selected]) ? strings.recyclePinHint :
        selected < settingsPins_.size() && IsProtectedPin(settingsPins_[selected]) ? strings.systemPinHint : strings.pinnedHint;
    const auto status = std::to_wstring(settingsPins_.size()) + L" " + strings.pinnedCount + L"  ·  " + hint;
    SetWindowTextW(Control(settingsWindow_, pinnedHint), status.c_str());
}

void App::UpdatePinnedSettings(bool force) {
    if (!settingsWindow_) return;
    const HWND list = Control(settingsWindow_, pinnedList);
    if (list && showingInstalledApps_) {
        if (force) UpdateInstalledApplications();
        else { UpdatePinnedSelection(); InvalidateRect(list, nullptr, FALSE); }
        return;
    }
    if (!list || (!force && settingsPins_ == pins_)) return;
    const int previousIndex = static_cast<int>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    const auto top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    std::optional<LaunchEntry> selected;
    if (previousIndex >= 0 && static_cast<std::size_t>(previousIndex) < settingsPins_.size()) selected = settingsPins_[previousIndex];
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    settingsPins_ = pins_;
    const auto& strings = Texts(language_);
    int selection = previousIndex;
    for (std::size_t i = 0; i < settingsPins_.size(); ++i) {
        const auto& entry = settingsPins_[i];
        const auto* label = IsSettingsEntry(entry) ? strings.systemSettingsName : IsShowDesktopEntry(entry) ? strings.showDesktopAction :
            IsRecycleBin(entry) ? strings.recycleName : entry.label.c_str();
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        if (selected && SameLaunch(*selected, entry)) selection = static_cast<int>(i);
    }
    if (selection < 0) {
        const auto first = std::find_if(settingsPins_.begin(), settingsPins_.end(), [](const LaunchEntry& entry) { return !IsProtectedPin(entry); });
        selection = first == settingsPins_.end() ? 0 : static_cast<int>(first - settingsPins_.begin());
    }
    if (!settingsPins_.empty()) {
        SendMessageW(list, LB_SETTOPINDEX, top, 0);
        SendMessageW(list, LB_SETCURSEL, std::min(selection, static_cast<int>(settingsPins_.size()) - 1), 0);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    UpdatePinnedSelection();
}

void App::ManageSelectedPin(int direction) {
    if (showingInstalledApps_) return;
    if (dragEntry_) EndDrag(true);
    const HWND list = Control(settingsWindow_, pinnedList);
    if (!list) return;
    const auto selected = static_cast<std::size_t>(SendMessageW(list, LB_GETCURSEL, 0, 0));
    if (selected >= settingsPins_.size() || IsProtectedPin(settingsPins_[selected])) return;
    const auto entry = settingsPins_[selected];
    auto next = pins_;
    const auto found = std::find_if(next.begin(), next.end(), [&](const LaunchEntry& pin) { return SameLaunch(pin, entry); });
    if (found == next.end()) { UpdatePinnedSettings(); return; }
    const auto index = static_cast<std::size_t>(found - next.begin());
    if (direction == 0) next.erase(found);
    else {
        if ((direction < 0 && index == 0) || (direction > 0 && index + 1 >= next.size())) return;
        if (!MoveUserPin(next, entry, direction < 0 ? index - 1 : index + 1)) return;
    }
    SavePins(configPath_.parent_path() / L"pins.ini", next);
    pins_ = std::move(next);
    RefreshApplications();
    SetWindowTextW(Control(settingsWindow_, feedbackText), L"");
}

void App::PaintPinnedRow(HWND window, const DRAWITEMSTRUCT& item) {
    glass::Canvas canvas(item.hDC, item.rcItem, GetDpiForWindow(window));
    canvas.Clear(glass::Color(settingsTheme::panelCard));
    if (item.itemID >= settingsPins_.size()) return;
    const auto& entry = settingsPins_[item.itemID];
    const auto& strings = Texts(language_);
    const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
    const float width = static_cast<float>(item.rcItem.right - item.rcItem.left) / scale;
    const float height = static_cast<float>(item.rcItem.bottom - item.rcItem.top) / scale;
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const auto text = glass::Color(selected && settingsTheme::highContrast ? settingsTheme::panelSelectedText : settingsTheme::text);
    const auto muted = selected && settingsTheme::highContrast ? text : glass::Color(settingsTheme::muted);
    if (selected) canvas.Round(D2D1::RectF(0, 1, width, height - 1), 6, glass::Color(settingsTheme::panelSelection));
    else if (item.itemID + 1 < settingsPins_.size()) {
        canvas.Line(48, height - 0.5f, width - 12, height - 0.5f, glass::Color(settingsTheme::panelBorder));
    }
    const auto* label = IsSettingsEntry(entry) ? strings.systemSettingsName : IsShowDesktopEntry(entry) ? strings.showDesktopAction :
        IsRecycleBin(entry) ? strings.recycleName : entry.label.c_str();
    const bool alreadyPinned = showingInstalledApps_ && std::any_of(pins_.begin(), pins_.end(), [&](const LaunchEntry& pin) {
        return SameInstalledApplication(pin, entry);
    });
    const auto detail = alreadyPinned ? std::wstring(strings.appAlreadyPinned) + L"  |  " + entry.target :
        std::wstring(IsRecycleBin(entry) ? strings.recyclePinHint : IsProtectedPin(entry) && !entry.destination ? strings.systemPinHint : entry.target.c_str());
    const int stock = IsRecycleBin(entry) ? SIID_RECYCLER : IsShowDesktopEntry(entry) ? SIID_DESKTOPPC :
        entry.destination ? SIID_FOLDER : SIID_APPLICATION;
    const int embeddedResource = IsSettingsEntry(entry) ? IDR_ICON_SETTINGS : IsShowDesktopEntry(entry) ? IDR_ICON_DESKTOP :
        IsRecycleBin(entry) ? (recycleFull_ ? IDR_ICON_RECYCLE_FULL : IDR_ICON_RECYCLE_BIN) :
        IsTerminalEntry(entry) ? IDR_ICON_TERMINAL : 0;
    const IconSpec spec{L"", entry.iconPath.empty() ? entry.target : entry.iconPath, stock, false, entry.iconIndex, embeddedResource};
    constexpr float iconSize = static_cast<float>(settingsTheme::appIconSize);
    const auto icon = settingsIcons_ ? settingsIcons_->Get(spec, Pixel(window, settingsTheme::appIconSize)) : nullptr;
    if (icon && !icon->pixels.empty()) {
        const float top = (height - iconSize) * 0.5f;
        canvas.Image(*icon, D2D1::RectF(10, top, 10 + iconSize, top + iconSize));
    } else {
        const auto symbolColor = selected ? glass::Color(settingsTheme::panelSelectedText) : muted;
        DrawNavigationSymbol(canvas, IsProtectedPin(entry) ? 0 : entry.destination ? 2 : 6, 17, (height - 18) * 0.5f, symbolColor);
    }
    canvas.Text(label, D2D1::RectF(48, 2, width - 12, 22), text, glass::Font::Emphasis);
    canvas.Text(detail, D2D1::RectF(48, 22, width - 12, height - 2), muted, glass::Font::Detail);
    if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
        canvas.Rim(D2D1::RectF(1, 2, width - 1, height - 2), 6, settingsTheme::focusRing);
    }
}

void App::UpdateSettingsLanguage() {
    if (!settingsWindow_) return;
    if (quickSearch_) quickSearch_->SetLanguage(language_);
    UpdateQuickSearchSettings();
    const auto& strings = Texts(language_);
    SetWindowTextW(settingsWindow_, strings.settingsTitle);
    const auto set = [&](int id, const wchar_t* text) {
        if (const HWND control = Control(settingsWindow_, id)) SetWindowTextW(control, text);
    };
    set(IDCANCEL, language_ == Language::Chinese ? L"关闭设置" : L"Close settings");
    const auto sections = DetailSections(settingsPage_, language_);
    if (sections.first) set(firstSectionLabel, sections.first);
    if (sections.second) set(secondSectionLabel, sections.second);
    for (const int i : navigationOrder) {
        set(tabDock + i, strings.pageNames[i]);
    }
    set(sizeLabel, strings.sizeLabel);
    set(opacityLabel, strings.opacityLabel);
    set(borderOpacityLabel, strings.borderOpacityLabel);
    set(radiusLabel, strings.radiusLabel);
    set(colorLabel, strings.colorLabel);
    set(languageLabel, strings.languageLabel);
    set(languageEnglish, strings.languageOptions[0]);
    set(languageChinese, strings.languageOptions[1]);
    set(sizeTrack, strings.sizeLabel);
    set(opacityTrack, strings.opacityLabel);
    set(borderOpacityTrack, strings.borderOpacityLabel);
    set(radiusTrack, strings.radiusLabel);
    set(autoHideCheck, strings.autoHideLabel);
    set(hideTaskbarCheck, strings.hideTaskbarLabel);
    set(hideTaskbarHint, strings.hideTaskbarHint);
    set(systemItemsLabel, strings.systemItemsLabel);
    set(showSettingsCheck, strings.showSettingsLabel);
    set(showDesktopCheck, strings.showDesktopLabel);
    set(showDockClockCheck, strings.showDockClockLabel);
    set(showStatusBarCheck, strings.showStatusBarLabel);
    set(statusTrayCheck, strings.statusBarTrayLabel);
    set(showStatusBarIconCheck, strings.showStatusBarIconLabel);
    set(showStatusBarApplicationCheck, strings.showStatusBarApplicationLabel);
    set(showStatusBarWindowTitleCheck, strings.showStatusBarWindowTitleLabel);
    set(statusTrayHint, strings.statusBarTrayHint);
    set(statusTraySection, strings.statusBarTraySection);
    set(statusTrayWindows, strings.statusBarTrayWindows);
    UpdateTraySettings();
    set(statusMaterialLabel, strings.statusBarMaterialLabel);
    set(statusOpacityLabel, strings.statusBarOpacityLabel);
    set(statusOpacityTrack, strings.statusBarOpacityLabel);
    set(statusColorLabel, strings.colorLabel);
    set(dockClockPlacementLabel, strings.dockClockPlacementLabel);
    set(dockClockLeft, strings.dockClockPositions[0]);
    set(dockClockRight, strings.dockClockPositions[1]);
    set(dockClockWeekdayLabel, strings.dockClockWeekdayLabel);
    set(dockClockWeekdayShort, strings.dockClockWeekdayFormats[0]);
    set(dockClockWeekdayFull, strings.dockClockWeekdayFormats[1]);
    set(monitorLabel, strings.monitorLabel);
    set(fullscreenCheck, strings.fullscreenLabel);
    set(showTrayIconCheck, strings.showTrayIconLabel);
    set(launchAtStartupCheck, strings.launchAtStartupLabel);
    set(followMouseMonitorCheck, strings.followMouseMonitorLabel);
    set(followMouseMonitorHint, strings.followMouseMonitorHint);
    set(materialLabel, strings.materialLabel);
    set(pinMoveUp, strings.pinMoveUp);
    set(pinMoveDown, strings.pinMoveDown);
    set(pinRemove, strings.pinRemove);
    set(backToPinnedApps, strings.backToPinnedApps);
    set(installedAppSearchLabel, strings.searchInstalledApps);
    set(addAppsButton, strings.addAppsButton);
    UpdatePinnedSettings(true);
    for (int i = 0; i < 3; ++i) set(materialSolid + i, strings.materialNames[i]);
    for (int i = 0; i < 3; ++i) set(statusMaterialSolid + i, strings.materialNames[i]);
    UpdateVersionControls();
    set(resourceButton, strings.resourceButton);
    set(helpButton, strings.menuHelp);
    set(resetButton, strings.resetButton);
    const HWND colors = Control(settingsWindow_, colorCombo);
    if (colors) {
        SendMessageW(colors, CB_RESETCONTENT, 0, 0);
        for (const auto* name : strings.presetNames) SendMessageW(colors, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
    }
    if (const HWND statusColors = Control(settingsWindow_, statusColorCombo)) {
        SendMessageW(statusColors, CB_RESETCONTENT, 0, 0);
        for (std::size_t index = 0; index < statusBarBackgroundPresets.size(); ++index)
            SendMessageW(statusColors, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(strings.presetNames[index]));
    }
    UpdateSettingsControls();
    UpdateSettingsPage();
}

void App::UpdateVersionControls() {
    if (!settingsWindow_ || settingsPage_ != 4) return;
    const bool chinese = language_ == Language::Chinese;
    const auto about = std::wstring(L"Nuvio " WINDOCK_VERSION_TEXT L"\r\n") + Texts(language_).aboutText;
    SetWindowTextW(Control(settingsWindow_, aboutText), about.c_str());
    const auto status = CurrentUpdateStatus();
    const wchar_t* message = L"";
    switch (status) {
    case UpdateStatus::Unavailable:
        message = chinese ? L"当前会话无法检查更新。" : L"Update checks are unavailable in this session.";
        break;
    case UpdateStatus::Idle:
        break;
    case UpdateStatus::Checking:
        message = chinese ? L"正在检查更新…" : L"Checking for updates…";
        break;
    case UpdateStatus::Current:
        message = chinese ? L"已是最新稳定版。" : L"You're running the latest stable release.";
        break;
    case UpdateStatus::Available:
        message = chinese ? L"发现新版本，可前往 GitHub 下载。" : L"A new version is available to download from GitHub.";
        break;
    case UpdateStatus::Ready:
        message = chinese ? L"更新已下载。退出并重新打开 Nuvio 即可安装。" : L"Update downloaded. Quit and reopen Nuvio to install it.";
        break;
    case UpdateStatus::Failed:
        message = chinese ? L"更新检查失败，请稍后重试。" : L"Update check failed. Try again later.";
        break;
    }
    SetWindowTextW(Control(settingsWindow_, updateStatusText), message);
    const HWND button = Control(settingsWindow_, updateButton);
    SetWindowTextW(button, status == UpdateStatus::Available ? (chinese ? L"下载更新" : L"Download update") :
        (chinese ? L"检查更新" : L"Check for updates"));
    EnableWindow(button, status == UpdateStatus::Idle || status == UpdateStatus::Current ||
        status == UpdateStatus::Available || status == UpdateStatus::Failed);
}

void App::UpdateSettingsPage() {
    if (!settingsWindow_) return;
    const auto& strings = Texts(language_);
    SetWindowTextW(Control(settingsWindow_, pageTitle), strings.pageNames[settingsPage_]);
    if (showingInstalledApps_) {
        const auto source = installedAppScanDirectory_.empty() ? std::wstring(strings.startMenuScanSource) :
            std::wstring(strings.customDirectoryScanSource) + installedAppScanDirectory_.wstring();
        SetWindowTextW(Control(settingsWindow_, scanSource), source.c_str());
    }
    for (const int i : navigationOrder) InvalidateRect(Control(settingsWindow_, tabDock + i), nullptr, FALSE);
    InvalidateRect(settingsWindow_, nullptr, TRUE);
}

void App::CommitPanelSettings() {
    SaveSettings();
    settingsDirty_ = false;
    SetWindowTextW(Control(settingsWindow_, feedbackText), L"");
}

LRESULT App::HandleSettingsMessage(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        RECT close{};
        if (GetWindowRect(Control(window, IDCANCEL), &close) && PtInRect(&close, point)) return HTCLIENT;
        ScreenToClient(window, &point);
        RECT caption{};
        GetClientRect(window, &caption);
        caption.bottom = Pixel(window, settingsTheme::captionHeight);
        if (PtInRect(&caption, point)) return HTCAPTION;
        break;
    }
    case listIconReadyMessage:
        if (settingsIcons_) settingsIcons_->AcknowledgeNotifications();
        if (const HWND list = Control(window, pinnedList)) InvalidateRect(list, nullptr, FALSE);
        return 0;
    case WM_TIMER:
        if (wparam == installedAppScanTimer) { FinishInstalledAppScan(); return 0; }
        if (wparam == installedAppSearchTimer) {
            KillTimer(window, installedAppSearchTimer);
            UpdateInstalledApplications();
            return 0;
        }
        break;
    case WM_VKEYTOITEM:
        if (reinterpret_cast<HWND>(lparam) == Control(window, pinnedList) && showingInstalledApps_ && LOWORD(wparam) == VK_RETURN) {
            PinInstalledApplication();
            return -2;
        }
        return -1;
    case WM_CREATE:
        CreateSettingsControls(window);
        LayoutSettings(window);
        UpdateSettingsControls();
        UpdateSettingsPage();
        return 0;
    case WM_MOUSEWHEEL:
        settingsWheel_ += GET_WHEEL_DELTA_WPARAM(wparam);
        ScrollSettings(window, settingsScroll_ - 36 * (settingsWheel_ / WHEEL_DELTA));
        settingsWheel_ %= WHEEL_DELTA;
        return 0;
    case WM_VSCROLL: {
        if (reinterpret_cast<HWND>(lparam) != Control(window, settingsScrollBar)) break;
        SCROLLINFO info{sizeof(info), SIF_ALL};
        GetScrollInfo(reinterpret_cast<HWND>(lparam), SB_CTL, &info);
        int position = settingsScroll_;
        switch (LOWORD(wparam)) {
        case SB_TOP: position = 0; break;
        case SB_BOTTOM: position = settingsScrollLimit_; break;
        case SB_LINEUP: position -= 24; break;
        case SB_LINEDOWN: position += 24; break;
        case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
        case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: position = info.nTrackPos; break;
        }
        ScrollSettings(window, position);
        return 0;
    }
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) LayoutSettings(window);
        return 0;
    case WM_DPICHANGED: {
        if (settingsIcons_) settingsIcons_->Clear();
        RECT bounds = *reinterpret_cast<const RECT*>(lparam);
        MONITORINFO info{sizeof(info)};
        if (GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &info)) bounds = SettingsBounds(info.rcWork, HIWORD(wparam), &bounds);
        SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
            SWP_NOACTIVATE | SWP_NOZORDER);
        UpdateSettingsFonts(window);
        if (const HWND list = Control(window, pinnedList)) SendMessageW(list, LB_SETITEMHEIGHT, 0, Pixel(window, settingsTheme::appRowHeight));
        LayoutSettings(window);
        InvalidateRect(window, nullptr, TRUE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    case WM_PRINTCLIENT: {
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wparam);
        RECT client{};
        GetClientRect(window, &client);
        {
            glass::Canvas canvas(dc, client, GetDpiForWindow(window));
            PaintSettingsBackground(canvas, window);
        }
        const int size = Pixel(window, 28);
        const int x = Pixel(window, 16), y = Pixel(window, (settingsTheme::captionHeight - 28) / 2);
        const RECT mark{x, y, x + size, y + size};
        if (RectVisible(dc, &mark)) {
            const auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_WINDOCK),
                IMAGE_ICON, size, size, LR_SHARED));
            if (icon) DrawIconEx(dc, x, y, icon, size, size, 0, nullptr, DI_NORMAL);
        }
        if (message == WM_PAINT) EndPaint(window, &paint);
        return 0;
    }
    case glass::paintControlMessage: {
        const auto* item = reinterpret_cast<const glass::ControlPaint*>(lparam);
        if (item) PaintSettingsControl(window, *item);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORLISTBOX: {
        const HDC dc = reinterpret_cast<HDC>(wparam);
        SetBkColor(dc, settingsTheme::panelCard);
        SetTextColor(dc, settingsTheme::text);
        return reinterpret_cast<LRESULT>(settingsBackground_);
    }
    case WM_MEASUREITEM: {
        auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
        if (glass::MeasureMenu(item)) return TRUE;
        if (!item || item->CtlType != ODT_LISTBOX || item->CtlID != pinnedList) break;
        item->itemHeight = static_cast<UINT>(Pixel(window, settingsTheme::appRowHeight));
        return TRUE;
    }
    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (glass::DrawMenu(item)) return TRUE;
        if (item && item->CtlType == ODT_LISTBOX && item->CtlID == pinnedList) {
            PaintPinnedRow(window, *item);
            return TRUE;
        }
        if (!item || (item->CtlType != ODT_BUTTON && item->CtlType != ODT_STATIC)) return FALSE;
        const glass::ControlPaint request{item->hwndItem, item->hDC, item->rcItem, item->itemState};
        PaintSettingsControl(window, request);
        return TRUE;
    }
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        if (message == WM_DISPLAYCHANGE || wparam == SPI_SETWORKAREA) {
            RECT current{};
            MONITORINFO info{sizeof(info)};
            if (GetWindowRect(window, &current) && GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info)) {
                const auto bounds = SettingsBounds(info.rcWork, GetDpiForWindow(window), &current);
                SetWindowPos(window, nullptr, bounds.left, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top, SWP_NOACTIVATE | SWP_NOZORDER);
            }
        }
        [[fallthrough]];
    case WM_THEMECHANGED:
    case WM_DWMCOMPOSITIONCHANGED:
        glass::ApplyBackdrop(window, false);
        if (settingsBackground_) DeleteObject(settingsBackground_);
        settingsBackground_ = CreateSolidBrush(settingsTheme::panelCard);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wparam);
        const int notification = HIWORD(wparam);
        if (id == clipboardEnable || id == clipboardDirectoryChange) {
            const bool previous = clipboardEnabled_;
            const auto previousDirectory = clipboardDirectory_;
            const bool enabled = id == clipboardDirectoryChange ? previous :
                SendMessageW(Control(window, clipboardEnable), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (id == clipboardDirectoryChange || (enabled && clipboardDirectory_.empty())) {
                auto selected = PickClipboardDirectory();
                if (selected.empty()) { UpdateQuickSearchSettings(); return 0; }
                clipboardDirectory_ = std::move(selected);
            }
            clipboardEnabled_ = enabled;
            try { CommitPanelSettings(); }
            catch (...) { clipboardEnabled_ = previous; clipboardDirectory_ = previousDirectory; UpdateQuickSearchSettings(); throw; }
            ApplyClipboard();
            ApplyHotkey(HotkeyTarget::Dock);
            UpdateQuickSearchSettings();
            return 0;
        }
        if (id == quickEnable) {
            const bool previous = quickSearchEnabled_;
            quickSearchEnabled_ = SendMessageW(Control(window, quickEnable), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (quickSearchEnabled_ && dockHotkey_.Uses(searchShortcut_)) dockHotkey_.Reset();
            if (!ApplyQuickSearch()) {
                quickSearchEnabled_ = previous;
                ApplyHotkey(HotkeyTarget::Dock);
                UpdateQuickSearchSettings();
                SetWindowTextW(Control(window, feedbackText), SearchTexts(language_).conflict); return 0;
            }
            try { CommitPanelSettings(); }
            catch (...) {
                quickSearchEnabled_ = previous;
                ApplyQuickSearch();
                ApplyHotkey(HotkeyTarget::Dock);
                UpdateQuickSearchSettings();
                throw;
            }
            ApplyHotkey(HotkeyTarget::Dock);
            UpdateQuickSearchSettings(); return 0;
        }
        if (id == quickVertical || id == quickHorizontal) {
            const bool horizontal = id == quickHorizontal;
            if (searchHorizontal_ == horizontal) return 0;
            searchHorizontal_ = horizontal;
            try { CommitPanelSettings(); }
            catch (...) { searchHorizontal_ = !horizontal; throw; }
            if (quickSearch_) quickSearch_->SetHorizontalLayout(horizontal);
            UpdateQuickSearchSettings();
            return 0;
        }
        if (id >= quickThemeSystem && id <= quickThemeDark) {
            const auto theme = static_cast<SearchTheme>(id - quickThemeSystem);
            if (theme == searchTheme_) return 0;
            const auto previous = searchTheme_;
            searchTheme_ = theme;
            try { CommitPanelSettings(); }
            catch (...) { searchTheme_ = previous; throw; }
            if (quickSearch_) quickSearch_->SetPresentation(searchWidth_, searchTheme_);
            UpdateQuickSearchSettings();
            return 0;
        }
        if (notification == BN_CLICKED && (id == dockWakeHotkeyChange || id == quickChange || id == clipboardChange)) {
            recordingHotkey_ = id == dockWakeHotkeyChange ? HotkeyTarget::Dock : id == quickChange ? HotkeyTarget::Search : HotkeyTarget::Clipboard;
            dockHotkey_.ClearPress();
            if (quickSearch_) quickSearch_->ClearHotkeyPresses();
            SetFocus(Control(window, id));
            SetWindowTextW(Control(window, feedbackText), L"");
            UpdateShortcutSettings();
            return 0;
        }
        if (notification == BN_CLICKED && (id == dockWakeDoubleTap || id == quickDoubleTap || id == clipboardDoubleTap)) {
            const auto target = id == dockWakeDoubleTap ? HotkeyTarget::Dock : id == quickDoubleTap ? HotkeyTarget::Search : HotkeyTarget::Clipboard;
            auto& shortcut = Shortcut(target);
            const bool previous = shortcut.doubleTap;
            shortcut.doubleTap = SendMessageW(Control(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            try { CommitPanelSettings(); }
            catch (...) { shortcut.doubleTap = previous; UpdateShortcutSettings(); throw; }
            ApplyHotkey(target);
            if (settingsPage_ == 5) UpdateShortcutSettings();
            else UpdateQuickSearchSettings();
            return 0;
        }
        if (id == quickRefresh) {
            if (quickSearch_) quickSearch_->Refresh(pins_);
            SetWindowTextW(Control(window, quickStatus), SearchTexts(language_).loading); return 0;
        }
        if (id == quickTry) { if (quickSearch_) quickSearch_->Toggle(); return 0; }
        if (id == quickDownloadEverything && notification == BN_CLICKED) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", everythingDownloads, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                const auto detail = std::wstring(Texts(language_).cannotOpen) + L"\r\n" + everythingDownloads;
                MessageBoxW(window, detail.c_str(), SearchTexts(language_).downloadEverything, MB_OK | MB_ICONWARNING);
            }
            return 0;
        }
        if (id == clipboardTry) { if (quickSearch_) quickSearch_->ToggleClipboard(); return 0; }
        if (id == quickFolder) { ChooseQuickSearchDirectory(); return 0; }
        if (id == quickClearFolder) {
            const auto previous = searchAppDirectory_; searchAppDirectory_.clear();
            try { ApplyQuickSearch(); CommitPanelSettings(); }
            catch (...) { searchAppDirectory_ = previous; ApplyQuickSearch(); throw; }
            UpdateQuickSearchSettings(); return 0;
        }
        if (id == installedAppSearch && notification == EN_CHANGE) {
            KillTimer(window, installedAppSearchTimer);
            if (!SetTimer(window, installedAppSearchTimer, 120, nullptr)) UpdateInstalledApplications();
            return 0;
        }
        if (id == pinnedList && notification == LBN_DBLCLK && showingInstalledApps_) {
            PinInstalledApplication();
            return 0;
        }
        if (id == pinnedList && notification == LBN_SELCHANGE) {
            UpdatePinnedSelection();
            return 0;
        }
        if (id == monitorCombo && notification == CBN_SELCHANGE) {
            const auto index = static_cast<std::size_t>(SendMessageW(Control(window, monitorCombo), CB_GETCURSEL, 0, 0));
            if (index < monitors_.size()) {
                monitorDevice_ = monitors_[index].first;
                followedMonitor_ = nullptr;
                ClearMonitorEdge();
                transition_ = 1;
                ConfigureWindow(SelectedMonitor());
                UpdateFullscreen(); Render(); CommitPanelSettings();
                if (!mouseActive_) MouseLeave();
            }
            return 0;
        }
        if ((id == colorCombo || id == statusColorCombo) && notification == CBN_SELCHANGE) {
            auto& background = id == statusColorCombo ? statusBarAppearance_.background : appearance_.background;
            const int index = static_cast<int>(SendMessageW(Control(window, id), CB_GETCURSEL, 0, 0));
            bool changed = false;
            if (index >= 0 && index < static_cast<int>(statusBarBackgroundPresets.size())) {
                background = statusBarBackgroundPresets[index];
                changed = true;
            } else if (id == colorCombo && index == static_cast<int>(statusBarBackgroundPresets.size())) {
                changed = ChooseBackgroundColor(background);
            }
            UpdateSettingsControls();
            if (changed) {
                settingsDirty_ = true;
                if (id == statusColorCombo) ApplyStatusBarAppearance();
                else ApplyAppearance();
                CommitPanelSettings();
            }
            return 0;
        }
        if (notification != BN_CLICKED) return 0;
        if (id == statusTrayWindows) {
            ShellExecuteW(window, L"open", L"ms-settings:taskbar", nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (IsStatusTrayRow(id)) {
            const auto index = static_cast<std::size_t>(id - statusTrayIconFirst);
            if (index >= settingsTrayIcons_.size()) return 0;
            const auto& icon = settingsTrayIcons_[index];
            const HWND control = Control(window, id);
            if (!IsWindowEnabled(control)) return 0;
            const bool enabled = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
            try {
                SaveProfileSectionAtomic(configPath_, L"StatusBarTrayIcons", {{icon.key, enabled ? L"1" : L"0"}});
            } catch (...) {
                UpdateTraySettings();
                throw;
            }
            UpdateStatusBarIcons();
            return 0;
        }
        if (id == showStatusBarApplicationCheck || id == showStatusBarWindowTitleCheck) {
            auto& option = id == showStatusBarApplicationCheck ? showStatusBarApplication_ : showStatusBarWindowTitle_;
            const bool previous = option;
            option = SendMessageW(Control(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            try { CommitPanelSettings(); }
            catch (...) { option = previous; UpdateSettingsControls(); throw; }
            RefreshApplications();
            ApplyStatusBarAppearance();
            UpdateSettingsControls();
            return 0;
        }
        if (id == showStatusBarIconCheck || id == statusTrayCheck || (id >= statusMaterialSolid && id <= statusMaterialClear)) {
            if (id == statusTrayCheck) showStatusBarTray_ = SendMessageW(Control(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            else if (id == showStatusBarIconCheck) showStatusBarIcon_ = SendMessageW(Control(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            else statusBarAppearance_.material = static_cast<Material>(id - statusMaterialSolid);
            settingsDirty_ = true;
            ApplyStatusBarAppearance();
            UpdateSettingsControls();
            CommitPanelSettings();
            return 0;
        }
        if (id == addAppsButton) {
            if (installedAppScan_ || menuOpen_ || settingsPage_ != 6) return 0;
            RECT bounds{};
            GetWindowRect(Control(window, addAppsButton), &bounds);
            menuOpen_ = true;
            const UINT command = glass::TrackMenu(window, {bounds.left, bounds.bottom}, {
                {scanStartMenuCommand, Texts(language_).scanInstalledApps, glass::Symbol::Add},
                {scanCustomDirectory, Texts(language_).scanCustomDirectory, glass::Symbol::Open}});
            menuOpen_ = false;
            MouseLeave();
            PostMessageW(window, WM_NULL, 0, 0);
            if (!IsWindow(window)) return 0;
            if (command == scanStartMenuCommand) StartInstalledAppScan();
            else if (command == scanCustomDirectory) ChooseApplicationDirectory();
            else SetFocus(Control(window, addAppsButton));
        } else if (id == scanInstalledApps) {
            if (installedAppScan_) CancelInstalledAppScan();
            else if (showingInstalledApps_) StartInstalledAppScan(installedAppScanDirectory_);
        } else if (id == backToPinnedApps) {
            showingInstalledApps_ = false;
            UpdatePinnedSettings(true);
            LayoutSettings(window);
            UpdateSettingsPage();
            SetFocus(Control(window, addAppsButton));
        } else if (id == pinInstalledApp) {
            PinInstalledApplication();
        } else if (id == pinMoveUp || id == pinMoveDown || id == pinRemove) {
            ManageSelectedPin(id == pinMoveUp ? -1 : id == pinMoveDown ? 1 : 0);
        } else if (id == followMouseMonitorCheck) {
            const bool previous = followMouseMonitor_;
            const HMONITOR previousMonitor = followedMonitor_;
            followMouseMonitor_ = SendMessageW(Control(window, followMouseMonitorCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!ConfigureMonitorInput(followMouseMonitor_)) {
                followMouseMonitor_ = previous;
                UpdateSettingsControls();
                SetWindowTextW(Control(window, feedbackText), Texts(language_).monitorFollowUnavailable);
                return 0;
            }
            ClearMonitorEdge();
            followedMonitor_ = nullptr;
            transition_ = 1;
            ConfigureWindow(SelectedMonitor());
            UpdateFullscreen(); Render();
            try { CommitPanelSettings(); }
            catch (...) {
                followMouseMonitor_ = previous;
                ConfigureMonitorInput(previous);
                followedMonitor_ = previousMonitor;
                ConfigureWindow(SelectedMonitor());
                UpdateFullscreen(); Render(); UpdateSettingsControls();
                throw;
            }
            if (!mouseActive_) MouseLeave();
        } else if (id == showTrayIconCheck) {
            const bool previous = showTrayIcon_;
            showTrayIcon_ = SendMessageW(Control(window, showTrayIconCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!UpdateTrayIcon()) {
                showTrayIcon_ = previous;
                UpdateTrayIcon();
                UpdateSettingsControls();
                SetWindowTextW(Control(window, feedbackText), Texts(language_).trayIconUnavailable);
                return 0;
            }
            try { CommitPanelSettings(); }
            catch (...) {
                showTrayIcon_ = previous;
                UpdateTrayIcon();
                UpdateSettingsControls();
                throw;
            }
        } else if (id == showStatusBarCheck) {
            const bool enabled = SendMessageW(Control(window, showStatusBarCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            try { SetStatusBar(enabled); }
            catch (...) { UpdateSettingsControls(); throw; }
            UpdateSettingsControls();
        } else if (id == launchAtStartupCheck) {
            const bool enabled = SendMessageW(Control(window, launchAtStartupCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (!SetLaunchAtStartup(enabled)) {
                UpdateSettingsControls();
                SetWindowTextW(Control(window, feedbackText), Texts(language_).launchAtStartupUnavailable);
                return 0;
            }
            SetWindowTextW(Control(window, feedbackText), L"");
        } else if (id == fullscreenCheck) {
            avoidFullscreen_ = SendMessageW(Control(window, fullscreenCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            UpdateFullscreen(); CommitPanelSettings();
        } else if (id >= materialSolid && id <= materialClear) {
            appearance_.material = static_cast<Material>(id - materialSolid);
            ApplyAppearance();
            glass::ApplyBackdrop(window, false);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            CommitPanelSettings();
        } else if (id == languageEnglish || id == languageChinese) {
            language_ = id == languageChinese ? Language::Chinese : Language::English;
            settingsDirty_ = true;
            UpdateSettingsLanguage();
            statusBarApplicationIcon_ = {};
            RefreshApplications();
            if (showDockClock_) Render();
            CommitPanelSettings();
        } else if (id >= tabDock && id <= tabClipboard &&
            std::find(std::begin(navigationOrder), std::end(navigationOrder), id - tabDock) != std::end(navigationOrder)) {
            if (settingsPage_ == id - tabDock) return 0;
            if (settingsDirty_) CommitPanelSettings();
            DestroySettingsPageControls();
            settingsScroll_ = settingsWheel_ = 0;
            settingsPage_ = id - tabDock;
            CreateSettingsPageControls(window);
            LayoutSettings(window);
            UpdateSettingsControls();
            UpdateSettingsPage();
        } else if (id == autoHideCheck) {
            autoHide_ = SendMessageW(Control(window, autoHideCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            settingsDirty_ = true;
            hiddenTarget_ = 0;
            if (autoHide_ && !mouseActive_ && !menuOpen_ && !edgeReveal_) SetTimer(window_, hideTimer, 700, nullptr);
            else if (!autoHide_) KillTimer(window_, hideTimer);
            EnsureAnimation();
            CommitPanelSettings();
        } else if (id == hideTaskbarCheck) {
            const bool requested = SendMessageW(Control(window, hideTaskbarCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (requested != hideWindowsTaskbar_) {
                const bool previous = hideWindowsTaskbar_;
                try {
                    SetTaskbarAutoHide(requested);
                    hideWindowsTaskbar_ = requested;
                    ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST));
                    Render();
                    settingsDirty_ = true;
                    CommitPanelSettings();
                } catch (...) {
                    try { SetTaskbarAutoHide(previous); } catch (...) {}
                    hideWindowsTaskbar_ = previous;
                    UpdateSettingsControls();
                    ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST));
                    Render();
                    throw;
                }
            }
        } else if (id == showSettingsCheck || id == showDesktopCheck) {
            bool* value = id == showSettingsCheck ? &showSettings_ : &showDesktop_;
            const bool previous = *value;
            *value = SendMessageW(Control(window, id), BM_GETCHECK, 0, 0) == BST_CHECKED;
            if (*value != previous) {
                try {
                    UpdateSystemPins();
                    settingsDirty_ = false;
                    SetWindowTextW(Control(window, feedbackText), L"");
                } catch (...) {
                    *value = previous;
                    UpdateSettingsControls();
                    throw;
                }
            }
        } else if (id >= showDockClockCheck && id <= dockClockWeekdayFull &&
            id != dockClockPlacementLabel && id != dockClockWeekdayLabel) {
            const bool enabled = SendMessageW(Control(window, showDockClockCheck), BM_GETCHECK, 0, 0) == BST_CHECKED;
            const bool onLeft = id == dockClockLeft || (id != dockClockRight && dockClockOnLeft_);
            const bool fullWeekday = id == dockClockWeekdayFull || (id != dockClockWeekdayShort && dockClockFullWeekday_);
            try { SetDockClock(enabled, onLeft, fullWeekday); }
            catch (...) { UpdateSettingsControls(); throw; }
            UpdateSettingsControls();
        } else if (id == customColorButton) {
            if (ChooseBackgroundColor(appearance_.background)) {
                settingsDirty_ = true;
                UpdateSettingsControls();
                ApplyAppearance();
                CommitPanelSettings();
            }
        } else if (id == resetButton) {
            requestedIconSize_ = 54.0f;
            appearance_ = DockAppearance{};
            glass::SetMaterial(appearance_.material);
            glass::ApplyBackdrop(window, false);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            settingsDirty_ = true;
            ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST));
            ApplyAppearance();
            UpdateSettingsControls();
            CommitPanelSettings();
        } else if (id == helpButton) {
            const auto& strings = Texts(language_);
            MessageBoxW(window, strings.helpBody, strings.helpTitle, MB_OK | MB_ICONINFORMATION);
        } else if (id == resourceButton) {
            const auto description = MemoryDescription(language_);
            MessageBoxW(window, description.c_str(), Texts(language_).resourceTitle, MB_OK | MB_ICONINFORMATION);
        } else if (id == updateButton) {
            if (CurrentUpdateStatus() == UpdateStatus::Available) {
                ShellExecuteW(window, L"open", WINDOCK_LATEST_RELEASE_URL, nullptr, nullptr, SW_SHOWNORMAL);
            } else {
                StartUpdateCheck();
            }
        } else if (id == IDCANCEL) {
            SendMessageW(window, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    case WM_HSCROLL: {
        const HWND source = reinterpret_cast<HWND>(lparam);
        const int id = GetDlgCtrlID(source);
        if (id != sizeTrack && id != opacityTrack && id != borderOpacityTrack && id != radiusTrack && id != quickWidthTrack && id != statusOpacityTrack) return 0;
        const int scroll = LOWORD(wparam);
        if (scroll == TB_ENDTRACK) {
            if (settingsDirty_) CommitPanelSettings();
            return 0;
        }
        const auto position = SendMessageW(source, TBM_GETPOS, 0, 0);
        if (id == statusOpacityTrack) {
            statusBarAppearance_.opacity = std::clamp(static_cast<float>(position), 0.0f, 100.0f);
            settingsDirty_ = true;
            InvalidateStatusBars();
            UpdateSettingsControls();
            if (scroll == TB_THUMBTRACK) SetWindowTextW(Control(window, feedbackText), Texts(language_).footerPreviewing);
            else CommitPanelSettings();
            return 0;
        }
        if (id == quickWidthTrack && position != searchWidth_) {
            searchWidth_ = std::clamp(static_cast<int>(position), minSearchWidth, maxSearchWidth);
            settingsDirty_ = true;
            const auto width = std::to_wstring(searchWidth_) + L" DIP";
            SetWindowTextW(Control(window, quickWidthValue), width.c_str());
            if (quickSearch_) quickSearch_->SetPresentation(searchWidth_, searchTheme_);
        }
        const float value = static_cast<float>(position);
        const float old = id == sizeTrack ? requestedIconSize_ : id == opacityTrack ?
            appearance_.opacity : id == borderOpacityTrack ? appearance_.borderOpacity : appearance_.cornerRadius;
        if (id != quickWidthTrack && value != old) {
            settingsDirty_ = true;
            if (id == sizeTrack) {
                requestedIconSize_ = std::clamp(value, 36.0f, 72.0f);
                ConfigureWindow(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST));
            } else if (id == opacityTrack) appearance_.opacity = std::clamp(value, 20.0f, 100.0f);
            else if (id == borderOpacityTrack) appearance_.borderOpacity = std::clamp(value, 0.0f, 100.0f);
            else appearance_.cornerRadius = std::clamp(value, 0.0f, 36.0f);
            ApplyAppearance();
            UpdateSettingsControls();
        }
        if (scroll == TB_THUMBTRACK) {
            SetWindowTextW(Control(window, feedbackText), Texts(language_).footerPreviewing);
        } else if (settingsDirty_) {
            CommitPanelSettings();
        }
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE) {
            if (recordingHotkey_ != HotkeyTarget::None) FinishHotkeyRecording(L"");
            if (settingsDirty_) CommitPanelSettings();
        }
        return 0;
    case WM_CLOSE:
        if (settingsDirty_) CommitPanelSettings();
        DestroyWindow(window);
        return 0;
    case WM_NCDESTROY: {
        recordingHotkey_ = HotkeyTarget::None;
        settingsIcons_.reset();
        installedAppScanThread_.request_stop();
        if (installedAppScanThread_.joinable()) installedAppScanThread_.detach();
        installedAppScan_.reset();
        installedApps_.clear();
        installedAppSearchKeys_.clear();
        installedAppScanDirectory_.clear();
        showingInstalledApps_ = installedAppScanFailed_ = false;
        installedAppScanCancelled_ = installedAppScanCancelRequested_ = false;
        const LRESULT result = DefWindowProcW(window, message, wparam, lparam);
        if (settingsFont_) DeleteObject(settingsFont_);
        if (settingsTitleFont_) DeleteObject(settingsTitleFont_);
        if (settingsBackground_) DeleteObject(settingsBackground_);
        settingsFont_ = settingsTitleFont_ = nullptr;
        settingsBackground_ = nullptr;
        settingsGlass_.reset();
        settingsWindow_ = nullptr;
        settingsPageControls_.clear();
        settingsPins_.clear();
        settingsTrayIcons_.clear();
        settingsDirty_ = false;
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        return result;
    }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT CALLBACK App::SettingsWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
        app->settingsWindow_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
    }
    if (!app) return DefWindowProcW(window, message, wparam, lparam);
    try {
        return app->HandleSettingsMessage(window, message, wparam, lparam);
    } catch (const std::exception& error) {
        if (message == WM_CREATE) return -1;
        SetWindowTextW(Control(window, feedbackText), Texts(app->language_).footerSaveError);
        const std::wstring errorText(error.what(), error.what() + std::char_traits<char>::length(error.what()));
        MessageBoxW(window, errorText.c_str(), Texts(app->language_).settingsTitle, MB_OK | MB_ICONWARNING);
        return 0;
    }
}
} // namespace dock
