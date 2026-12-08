#pragma once

#include "app_catalog.hpp"
#include "clipboard_history.hpp"
#include "everything_provider.hpp"
#include "glass_ui.hpp"
#include "localization.hpp"
#include "quick_search_model.hpp"
#include "renderer.hpp"
#include <functional>
#include <chrono>
#include <cstdint>
#include <thread>

namespace dock {
inline constexpr UINT quickSearchCatalogMessage = WM_APP + 45;
inline constexpr UINT quickSearchFilesMessage = WM_APP + 48;
inline constexpr int minSearchWidth = 420, defaultSearchWidth = 600, maxSearchWidth = 900;
enum class SearchTheme { System, Light, Dark };
struct QuickSearchStrings {
    const wchar_t *title, *description, *enable, *hotkey, *changeHotkey, *recording,
        *invalidHotkey, *conflict, *refresh, *trySearch, *folder, *clearFolder, *folderTitle,
        *layoutHint, *placeholder, *loading, *noMatches, *scanFailed, *disabled, *apps,
        *filesPlaceholder, *filesNoMatches, *filesUnavailable, *filesLoading, *filesIndexing, *filesTimeout,
        *allPlaceholder, *allNoMatches, *clearFilter;
    const wchar_t* categories[3];
    const wchar_t *clipboardEnable, *clipboardPlaceholder, *clipboardOff, *clipboardUnavailable,
        *clipboardEmpty, *clipboardNoMatches, *clipboardHint, *clipboardCopyFailed,
        *clipboardCut, *clipboardCopy, *clipboardDelete, *clipboardTitle, *clipboardTry,
        *clipboardSettingsHint, *clipboardImageLabel;
    const wchar_t *resultLayout, *vertical, *horizontal;
    const wchar_t *windowWidth, *backgroundTheme;
    const wchar_t* themes[3];
};
const QuickSearchStrings& SearchTexts(Language language);
struct ClipboardStrings {
    const wchar_t *directory, *chooseDirectory, *selectDirectory, *noDirectory, *directoryError, *loading, *writeFailed;
    const wchar_t* kinds[3];
    const wchar_t* periods[4];
    const wchar_t *reset, *previous, *next, *from, *through, *invalidDates, *viewText;
};
const ClipboardStrings& ClipboardTexts(Language language);

class QuickSearch {
public:
    using Open = std::function<bool(const LaunchEntry&, bool, DWORD&)>;
    QuickSearch(HWND owner, Open open);
    ~QuickSearch();
    bool Configure(bool enabled, UINT modifiers, UINT key, const std::filesystem::path& cache,
        const std::vector<LaunchEntry>& extra, const std::filesystem::path& directory);
    void SetLanguage(Language language);
    void SetClipboardHistory(bool enabled, const std::filesystem::path& directory = {});
    bool ConfigureClipboardHotkey(UINT modifiers, UINT key);
    bool ClipboardListening() const { return clipboardListening_; }
    bool ClipboardHotkeyAvailable() const { return clipboardRegistered_; }
    const wchar_t* ClipboardProblem() const;
    void SetHorizontalLayout(bool horizontal);
    void SetPresentation(int width, SearchTheme theme);
    bool HandleMessage(UINT message, WPARAM wparam);
    bool PreTranslate(const MSG& message);
    void Toggle();
    void ToggleClipboard();
    void Hide();
    void Refresh(const std::vector<LaunchEntry>& extra);
    void UpdateSources(const std::vector<LaunchEntry>& extra);
    bool Available() const { return registered_; }
    std::size_t ApplicationCount() const { return index_ ? index_->size() : 0; }
private:
    enum class ClipboardAction { Cut = 1, Copy, Delete, View };
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK EditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void CreateControls();
    void UpdateHeader();
    void CaptureClipboard();
    void ApplyClipboardAction(ClipboardAction action, std::shared_ptr<const ClipboardRecord> entry, bool close = false);
    void ShowClipboardMenu(POINT point);
    void CreateClipboardControls();
    void UpdateClipboardLabels();
    void ThemeClipboardControls() const;
    void ThemeClipboardCalendar(HWND calendar) const;
    void LayoutClipboardControls(int width, int bottom);
    void RequestClipboardPage(bool reset);
    void ApplyClipboardPage();
    void SetClipboardPreview(const wchar_t* text);
    int ClipboardPeriod() const;
    int ResultsTop() const;
    int ClipboardFooterHeight() const;
    void RefreshColors();
    void Layout();
    void UpdateShape();
    bool PaintSmoothEdges(const RECT& client);
    void UpdateResults(bool preserve = false);
    void PopulateList();
    std::size_t SelectedResult() const;
    std::size_t ResultAtPoint(POINT point) const;
    void SelectResult(std::size_t index);
    void StartFileSearch(const std::wstring& query);
    void ApplyFileResults();
    void CancelFileSearch();
    void ResizeToResults();
    void OpenSelection(bool newInstance);
    void PaintResults(const DRAWITEMSTRUCT& item);
    void PaintCategory(const DRAWITEMSTRUCT& item);
    void PaintClipboardControl(const glass::ControlPaint& item);
    void PaintClipboardOption(const DRAWITEMSTRUCT& item);
    void PaintResult(glass::Canvas& canvas, std::size_t index, float width, bool selected);
    void UpdateStatus();
    void RestartCatalog();
    int Pixel(int value) const;
    int WindowWidth(const RECT& workArea) const;
    int CategoryLeft(int width, int index) const;
    int InputRight(int width) const;
    int ResultHeight() const;
    int StatusHeight() const;
    int GridColumns(int listWidth) const;
    int CellBoundary(int width, int column) const;

    enum class Category { Applications, Files, Clipboard, All };
    void TogglePanel(bool clipboardOnly);
    void SelectCategory(Category category);
    bool IncludesApplications() const { return category_ == Category::All || category_ == Category::Applications; }
    bool IncludesFiles() const { return category_ == Category::All || category_ == Category::Files; }
    bool Grid() const { return horizontal_ && category_ == Category::Applications; }

    HWND owner_ = nullptr, window_ = nullptr, edit_ = nullptr, list_ = nullptr, status_ = nullptr;
    HWND tooltip_ = nullptr, edgeWindow_ = nullptr;
    std::array<HWND, 3> categories_{};
    HFONT inputFont_ = nullptr, bodyFont_ = nullptr;
    HBRUSH background_ = nullptr, inputBackground_ = nullptr;
    WNDPROC originalEditProc_ = nullptr;
    std::unique_ptr<glass::Session> glass_;
    std::unique_ptr<ListIconCache> icons_;
    Open open_;
    AppCatalog catalog_;
    std::shared_ptr<const std::vector<SearchApplication>> index_;
    struct Result {
        LaunchEntry entry;
        std::shared_ptr<const ClipboardRecord> clipboard;
        std::optional<IconImage> thumbnail;
        bool file = false;
    };
    std::vector<Result> results_;
    std::unique_ptr<ClipboardLogWorker> clipboardHistory_;
    std::filesystem::path clipboardDirectory_;
    ClipboardLogWorker::State clipboardState_ = ClipboardLogWorker::State::Loading;
    HWND clipboardType_ = nullptr, clipboardPeriod_ = nullptr, clipboardReset_ = nullptr;
    HWND clipboardFrom_ = nullptr, clipboardUntil_ = nullptr, clipboardFromLabel_ = nullptr, clipboardUntilLabel_ = nullptr;
    HWND clipboardPrevious_ = nullptr, clipboardNext_ = nullptr, clipboardPageLabel_ = nullptr, clipboardPreview_ = nullptr;
    std::uint64_t clipboardRevision_ = 0;
    std::size_t clipboardPage_ = 0, clipboardCount_ = 0;
    DWORD clipboardSequence_ = 0;
    bool clipboardPending_ = false, clipboardInvalidDates_ = false, clipboardQueueFull_ = false, clipboardPreviewVisible_ = false;
    bool clipboardRequested_ = false, clipboardListening_ = false, clipboardOnly_ = false;
    UINT clipboardModifiers_ = MOD_CONTROL | MOD_ALT, clipboardKey_ = 'V';
    int clipboardHotkeyId_ = 0x5747;
    bool clipboardRegistered_ = false;
    int clipboardAttempts_ = 0;
    Category category_ = Category::Applications;
    EverythingProvider fileSearch_;
    std::uint64_t fileGeneration_ = 0;
    FileSearchStatus fileStatus_ = FileSearchStatus::Idle;
    std::wstring fileQuery_;
    bool horizontal_ = false, hasQuery_ = false;
    SearchTheme theme_ = SearchTheme::System;
    int width_ = defaultSearchWidth;
    BYTE opacity_ = 255;
    bool dark_ = false;
    int columns_ = 1, selectedColumn_ = 0;
    int wheelRemainder_ = 0;
    std::vector<LaunchEntry> extra_;
    std::filesystem::path cache_, directory_;
    std::chrono::steady_clock::time_point lastRefresh_{};
    Language language_ = Language::English;
    UINT modifiers_ = MOD_CONTROL | MOD_ALT, key_ = VK_SPACE;
    int hotkeyId_ = 0x5744;
    bool registered_ = false, failed_ = false, composing_ = false, opening_ = false;
    std::wstring error_;
};
} // namespace dock
