#pragma once

#include "clipboard_image.hpp"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

struct sqlite3;

namespace dock {
inline constexpr UINT clipboardLogMessage = WM_APP + 53;
inline constexpr UINT clipboardRestoreMessage = WM_APP + 54;
inline constexpr UINT clipboardPreviewMessage = WM_APP + 59;
inline constexpr std::size_t clipboardPageSize = 50;

enum class ClipboardKind { All, Text, Image, Link };
struct ClipboardFilter {
    std::wstring query;
    ClipboardKind kind = ClipboardKind::All;
    std::uint64_t from = 0, until = 0;
    std::size_t page = 0;
    bool pinnedOnly = false;
};
struct ClipboardRecord {
    std::string id;
    std::uint64_t time = 0;
    std::wstring text;
    UINT width = 0, height = 0;
    bool pinned = false;
    bool IsImage() const { return width != 0; }
    bool IsLink() const;
};
struct ClipboardRow {
    std::shared_ptr<const ClipboardRecord> record;
    std::wstring preview;
    std::shared_ptr<const ClipboardImage> thumbnail;
};
struct ClipboardPage {
    std::size_t count = 0, page = 0;
    std::vector<ClipboardRow> rows;
};
struct ClipboardRetention {
    unsigned days = 0;
    std::uint64_t bytes = 0;
    bool operator==(const ClipboardRetention&) const = default;
};

std::uint64_t ClipboardNow();
std::uint64_t ClipboardDayStart(SYSTEMTIME localDate, int dayOffset = 0);
SYSTEMTIME ClipboardLocalTime(std::uint64_t timestamp);
bool PrepareClipboardDirectory(const std::filesystem::path& directory);

class ClipboardLog {
public:
    explicit ClipboardLog(std::filesystem::path directory);
    ~ClipboardLog();
    ClipboardLog(const ClipboardLog&) = delete;
    ClipboardLog& operator=(const ClipboardLog&) = delete;
    bool Open();
    bool Append(std::uint64_t time, std::wstring text, const ClipboardImage& image);
    bool Remove(std::string_view id);
    bool SetPinned(std::string_view id, bool pinned);
    bool Maintain(const ClipboardRetention& retention, std::uint64_t now);
    bool HasPendingDeletes() const { return pendingDeletes_; }
    ClipboardPage Search(const ClipboardFilter& filter, std::string_view focus = {}, std::stop_token cancel = {});
    static std::optional<ClipboardImage> ReadImage(const std::filesystem::path& directory, const ClipboardRecord& record);
private:
    bool FindMatches(const ClipboardFilter& filter, const std::stop_token& cancel);
    std::shared_ptr<const ClipboardImage> LoadThumbnail(const std::string& id);
    std::optional<ClipboardFilter> cachedFilter_;
    std::vector<std::pair<std::int64_t, std::size_t>> matchingIds_;
    std::deque<std::pair<std::string, std::shared_ptr<const ClipboardImage>>> thumbnails_;
    std::filesystem::path directory_;
    HANDLE lock_ = INVALID_HANDLE_VALUE;
    sqlite3* database_ = nullptr;
    bool pendingDeletes_ = false;
    bool ImportLegacy();
    bool RetryDeletes();
};

class ClipboardLogWorker {
public:
    enum class State { Loading, Ready, Unavailable, WriteFailed };
    struct Snapshot {
        State state = State::Loading;
        std::uint64_t revision = 0;
        ClipboardPage page;
    };
    ClipboardLogWorker(HWND notify, std::filesystem::path directory);
    ~ClipboardLogWorker();
    bool Record(std::wstring text, ClipboardImageSource source);
    struct RestoreResult { std::uint64_t token; ClipboardDib dib; };
    void Restore(std::shared_ptr<const ClipboardRecord> record, std::uint64_t token);
    std::optional<RestoreResult> TakeRestore();
    struct PreviewResult { std::string id; std::optional<ClipboardImage> image; };
    void Preview(std::shared_ptr<const ClipboardRecord> record);
    std::optional<PreviewResult> TakePreview();
    void Remove(std::string id);
    void SetPinned(std::string id, bool pinned);
    void SetRetention(ClipboardRetention retention);
    std::uint64_t Search(std::optional<ClipboardFilter> filter);
    Snapshot Read() const;
private:
    struct Change {
        enum class Kind { Capture, Remove, SetPinned } kind = Kind::Capture;
        std::uint64_t time = 0;
        std::wstring text;
        ClipboardImageSource source;
        std::string id;
        bool pinned = false;
    };
    void Run();
    void Publish(State state, std::uint64_t revision, ClipboardPage page = {});

    HWND notify_;
    const std::filesystem::path directory_;
    ClipboardLog log_;
    std::shared_ptr<const ClipboardRecord> restoreRecord_;
    std::uint64_t restoreToken_ = 0;
    std::optional<RestoreResult> restored_;
    std::shared_ptr<const ClipboardRecord> previewRecord_;
    std::optional<PreviewResult> preview_;
    mutable std::mutex mutex_;
    std::condition_variable work_;
    std::deque<Change> changes_;
    std::optional<ClipboardFilter> filter_;
    std::stop_source searchCancel_;
    std::string focusId_;
    Snapshot snapshot_;
    std::uint64_t revision_ = 0;
    std::size_t pendingBytes_ = 0;
    bool closing_ = false, searchPending_ = false;
    ClipboardRetention retention_;
    bool maintenancePending_ = false;
    std::thread thread_;
};
} // namespace dock
