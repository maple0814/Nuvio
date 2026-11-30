#pragma once

#include "app_catalog.hpp"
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
        *filesPlaceholder, *filesNoMatches, *filesUnavailable, *filesLoading, *filesIndexing, *filesTimeout;
    const wchar_t* categories[3];
    const wchar_t *clipboardEnable, *clipboardPlaceholder, *clipboardOff, *clipboardUnavailable,
        *clipboardEmpty, *clipboardNoMatches, *clipboardHint, *clipboardCopyFailed,
        *clipboardCut, *clipboardCopy, *clipboardDelete;
    const wchar_t *resultLayout, *vertical, *horizontal;
    const wchar_t *windowWidth, *backgroundTheme;
    const wchar_t* themes[3];
};
const QuickSearchStrings& SearchTexts(Language language);

class QuickSearch {
public:
    using Open = std::function<bool(const LaunchEntry&, bool, DWORD&)>;
    QuickSearch(HWND owner, Open open);
    ~QuickSearch();
    bool Configure(bool enabled, UINT modifiers, UINT key, const std::filesystem::path& cache,
        const std::vector<LaunchEntry>& extra, const std::filesystem::path& directory);
    void SetLanguage(Language language);
    bool SetClipboardHistory(bool enabled);
    void SetHorizontalLayout(bool horizontal);
    void SetPresentation(int width, SearchTheme theme);
    bool HandleMessage(UINT message, WPARAM wparam);
    bool PreTranslate(const MSG& message);
    void Toggle();
    void Hide();
    void Refresh(const std::vector<LaunchEntry>& extra);
    void UpdateSources(const std::vector<LaunchEntry>& extra);
    bool Available() const { return registered_; }
    std::size_t ApplicationCount() const { return index_ ? index_->size() : 0; }
private:
    enum class ClipboardAction { Cut = 1, Copy, Delete };
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK EditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Message(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    void CreateControls();
    void UpdateHeader();
    void CaptureClipboard();
    void ApplyClipboardAction(ClipboardAction action, std::wstring text, bool close = false);
    void ShowClipboardMenu(POINT point);
    void RefreshColors();
    void Layout();
    void UpdateShape();
    bool PaintSmoothEdges(const RECT& client);
    void UpdateResults(bool preserve = false);
    void PopulateList();
    std::size_t SelectedResult() const;
    std::size_t ResultAtPoint(POINT point) const;
    void SelectResult(std::size_t index);
    void UpdateSelectedDetail();
    void StartFileSearch(const std::wstring& query);
    void ApplyFileResults();
    void CancelFileSearch();
    void ResizeToResults();
    void OpenSelection(bool newInstance);
    void PaintResults(const DRAWITEMSTRUCT& item);
    void PaintCategory(const DRAWITEMSTRUCT& item);
    void PaintResult(glass::Canvas& canvas, std::size_t index, float width, bool selected);
    void UpdateStatus();
    void RestartCatalog();
    int Pixel(int value) const;
    int WindowWidth(const RECT& workArea) const;
    int CategoryLeft(int width, int index) const;
    int ResultHeight() const;
    int StatusHeight() const;
    int ResultTop() const;
    int GridColumns(int listWidth) const;
    int CellBoundary(int width, int column) const;

    enum class Category { Applications, Files, Clipboard };
    void SelectCategory(Category category);
    bool Grid() const { return horizontal_ && category_ == Category::Applications; }

    HWND owner_ = nullptr, window_ = nullptr, edit_ = nullptr, list_ = nullptr, status_ = nullptr, detail_ = nullptr;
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
    struct Result { LaunchEntry entry; std::wstring clipboardText; };
    std::vector<Result> results_;
    ClipboardHistory clipboardHistory_;
    bool clipboardRequested_ = false, clipboardListening_ = false;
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
