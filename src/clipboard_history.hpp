#pragma once

#include "clipboard_image.hpp"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

namespace dock {
inline constexpr UINT clipboardLogMessage = WM_APP + 53;
inline constexpr UINT clipboardRestoreMessage = WM_APP + 54;
inline constexpr std::size_t clipboardPageSize = 50;

enum class ClipboardKind { All, Text, Image };
struct ClipboardFilter {
    std::wstring query;
    ClipboardKind kind = ClipboardKind::All;
    std::uint64_t from = 0, until = 0;
    std::size_t page = 0;
};
struct ClipboardRecord {
    std::string id;
    std::uint64_t time = 0;
    std::wstring text;
    UINT width = 0, height = 0;
    bool IsImage() const { return width != 0; }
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
    ClipboardPage Search(const ClipboardFilter& filter);
    static std::optional<ClipboardImage> ReadImage(const std::filesystem::path& directory, const ClipboardRecord& record);
private:
    void FindMatches(const ClipboardFilter& filter);
    std::shared_ptr<const ClipboardImage> LoadThumbnail(const std::string& id);
    std::optional<ClipboardFilter> cachedFilter_;
    std::vector<std::pair<std::size_t, std::size_t>> matches_;
    std::deque<std::pair<std::string, std::shared_ptr<const ClipboardImage>>> thumbnails_;
    std::filesystem::path directory_;
    HANDLE lock_ = INVALID_HANDLE_VALUE;
    std::vector<std::shared_ptr<const ClipboardRecord>> records_;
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
    void Remove(std::string id);
    std::uint64_t Search(std::optional<ClipboardFilter> filter);
    Snapshot Read() const;
private:
    struct Change {
        std::uint64_t time = 0;
        std::wstring text;
        ClipboardImageSource source;
        std::string remove;
    };
    void Run();
    void Publish(State state, std::uint64_t revision, ClipboardPage page = {});

    HWND notify_;
    const std::filesystem::path directory_;
    ClipboardLog log_;
    std::shared_ptr<const ClipboardRecord> restoreRecord_;
    std::uint64_t restoreToken_ = 0;
    std::optional<RestoreResult> restored_;
    mutable std::mutex mutex_;
    std::condition_variable work_;
    std::deque<Change> changes_;
    std::optional<ClipboardFilter> filter_;
    Snapshot snapshot_;
    std::uint64_t revision_ = 0;
    std::size_t pendingBytes_ = 0;
    bool closing_ = false, searchPending_ = false;
    std::thread thread_;
};
} // namespace dock
