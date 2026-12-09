#include "clipboard_history.hpp"
#include "clipboard_image.hpp"
#include <objbase.h>
#include <algorithm>
#include <charconv>
#include <fstream>
#include <utility>

namespace dock {
namespace {
constexpr wchar_t historyFile[] = L"history.jsonl";
constexpr wchar_t whitespace[] = L" \t\r\n\f\v\u3000";
constexpr std::uint64_t ticksPerSecond = 10'000'000, epoch = 116'444'736'000'000'000;
constexpr std::size_t maxPendingBytes = 128 * 1024 * 1024;

std::uint64_t FileTicks(FILETIME time) {
    return (std::uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime;
}

FILETIME TickFileTime(std::uint64_t ticks) {
    return {static_cast<DWORD>(ticks), static_cast<DWORD>(ticks >> 32)};
}

std::string Utf8(std::wstring_view value) {
    if (value.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
    std::string text(length, '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), text.data(), length, nullptr, nullptr);
    return text;
}

std::wstring Wide(std::string_view value) {
    if (value.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    std::wstring text(length, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), text.data(), length);
    return text;
}

std::string Encode(const ClipboardRecord& record) {
    std::string line = "{\"id\":\"" + record.id + "\",\"time\":" + std::to_string(record.time);
    if (record.IsImage()) {
        return line + ",\"width\":" + std::to_string(record.width) + ",\"height\":" + std::to_string(record.height) + "}\n";
    }
    line += ",\"text\":\"";
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char character : Utf8(record.text)) {
        if (character == '\\' || character == '"') {
            line += '\\';
            line += static_cast<char>(character);
        } else if (character < 32) {
            line += "\\u00";
            line += hex[character / 16];
            line += hex[character % 16];
        } else {
            line += static_cast<char>(character);
        }
    }
    return line + "\"}\n";
}

bool Consume(std::string_view& line, std::string_view prefix) {
    if (!line.starts_with(prefix)) return false;
    line.remove_prefix(prefix.size());
    return true;
}

template<class Number>
bool NumberField(std::string_view& line, Number& value) {
    const auto end = line.data() + line.size();
    const auto parsed = std::from_chars(line.data(), end, value);
    if (parsed.ec != std::errc{}) return false;
    line.remove_prefix(parsed.ptr - line.data());
    return true;
}

std::optional<ClipboardRecord> Decode(std::string_view line) {
    ClipboardRecord record;
    if (!Consume(line, "{\"id\":\"") || line.size() < 36 ||
        line.substr(0, 36).find_first_not_of("0123456789abcdefABCDEF-") != line.npos) return std::nullopt;
    record.id = line.substr(0, 36);
    line.remove_prefix(36);
    if (!Consume(line, "\",\"time\":") || !NumberField(line, record.time) ||
        record.time > 253402300799) return std::nullopt;
    if (Consume(line, ",\"width\":")) {
        if (!NumberField(line, record.width) || !Consume(line, ",\"height\":") ||
            !NumberField(line, record.height) || line != "}" || !ValidClipboardImageSize(record.width, record.height)) return std::nullopt;
        record.text = L"Image 图片 " + std::to_wstring(record.width) + L"×" + std::to_wstring(record.height);
        return record;
    }
    if (!Consume(line, ",\"text\":\"") || !line.ends_with("\"}")) return std::nullopt;
    line.remove_suffix(2);
    std::string text;
    text.reserve(line.size());
    while (!line.empty()) {
        const char character = line.front();
        line.remove_prefix(1);
        if (character != '\\') {
            if (character == '"' || static_cast<unsigned char>(character) < 32) return std::nullopt;
            text += character;
        } else if (Consume(line, "\\")) {
            text += '\\';
        } else if (Consume(line, "\"")) {
            text += '"';
        } else {
            if (!Consume(line, "u00") || line.size() < 2) return std::nullopt;
            unsigned code = 0;
            const auto end = line.data() + 2;
            const auto parsed = std::from_chars(line.data(), end, code, 16);
            if (parsed.ptr != end || parsed.ec != std::errc{} || !code || code >= 32) return std::nullopt;
            text += static_cast<char>(code);
            line.remove_prefix(2);
        }
    }
    if (text.size() > clipboardTextLimit * 4) return std::nullopt;
    record.text = Wide(text);
    if (record.text.empty() || record.text.size() > clipboardTextLimit) return std::nullopt;
    return record;
}

std::string NewId() {
    GUID guid{};
    wchar_t text[39]{};
    if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, text, 39)) return {};
    return Utf8(std::wstring_view(text + 1, 36));
}

std::filesystem::path ImagePath(const std::filesystem::path& directory, std::string_view id, bool thumbnail = false) {
    return directory / L"images" / (std::string(id) + (thumbnail ? ".thumb.png" : ".png"));
}

ClipboardImage Thumbnail(const ClipboardImage& original) {
    constexpr UINT edge = 72;
    const auto scale = std::max({edge, original.width, original.height});
    ClipboardImage image{std::max(1u, original.width * edge / scale), std::max(1u, original.height * edge / scale), {}};
    image.pixels.resize(std::size_t{image.width} * image.height * 4);
    for (UINT row = 0; row < image.height; ++row) {
        for (UINT column = 0; column < image.width; ++column) {
            const auto source = (std::size_t{row} * original.height / image.height * original.width +
                std::size_t{column} * original.width / image.width) * 4;
            std::copy_n(original.pixels.data() + source, 4, image.pixels.data() + (std::size_t{row} * image.width + column) * 4);
        }
    }
    return image;
}

std::vector<std::wstring_view> Words(std::wstring_view query) {
    std::vector<std::wstring_view> words;
    while (true) {
        const auto start = query.find_first_not_of(whitespace);
        if (start == query.npos) break;
        query.remove_prefix(start);
        const auto end = query.find_first_of(whitespace);
        words.push_back(query.substr(0, end));
        if (end == query.npos) break;
        query.remove_prefix(end);
    }
    return words;
}
}

std::uint64_t ClipboardNow() {
    FILETIME time{};
    GetSystemTimeAsFileTime(&time);
    const auto ticks = FileTicks(time);
    return ticks >= epoch ? (ticks - epoch) / ticksPerSecond : 0;
}

std::uint64_t ClipboardDayStart(SYSTEMTIME localDate, int dayOffset) {
    localDate.wHour = localDate.wMinute = localDate.wSecond = localDate.wMilliseconds = 0;
    FILETIME date{};
    SYSTEMTIME utc{};
    if (!SystemTimeToFileTime(&localDate, &date)) return 0;
    const auto shifted = static_cast<std::int64_t>(FileTicks(date)) + dayOffset * (86400 * static_cast<std::int64_t>(ticksPerSecond));
    if (shifted < 0) return 0;
    date = TickFileTime(shifted);
    if (!FileTimeToSystemTime(&date, &localDate) || !TzSpecificLocalTimeToSystemTimeEx(nullptr, &localDate, &utc) ||
        !SystemTimeToFileTime(&utc, &date)) return 0;
    const auto ticks = FileTicks(date);
    return ticks >= epoch ? (ticks - epoch) / ticksPerSecond : 0;
}

SYSTEMTIME ClipboardLocalTime(std::uint64_t timestamp) {
    const auto time = TickFileTime(timestamp * ticksPerSecond + epoch);
    SYSTEMTIME utc{}, local{};
    if (FileTimeToSystemTime(&time, &utc)) SystemTimeToTzSpecificLocalTimeEx(nullptr, &utc, &local);
    return local;
}

bool PrepareClipboardDirectory(const std::filesystem::path& directory) {
    if (!directory.is_absolute()) return false;
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) return false;
    const auto probe = CreateFileW((directory / (L"nuvio-" + std::filesystem::path(NewId()).wstring() + L".tmp")).c_str(),
        GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (probe == INVALID_HANDLE_VALUE) return false;
    CloseHandle(probe);
    return true;
}

ClipboardLog::ClipboardLog(std::filesystem::path directory) : directory_(std::move(directory)) {}

ClipboardLog::~ClipboardLog() {
    if (lock_ != INVALID_HANDLE_VALUE) CloseHandle(lock_);
}

bool ClipboardLog::Open() {
    if (lock_ != INVALID_HANDLE_VALUE || !PrepareClipboardDirectory(directory_)) return false;
    lock_ = CreateFileW((directory_ / L".nuvio-clipboard.lock").c_str(), GENERIC_WRITE | DELETE, 0,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (lock_ == INVALID_HANDLE_VALUE) return false;
    const auto path = directory_ / historyFile;
    if (!std::ofstream(path, std::ios::binary | std::ios::app)) return false;
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    cachedFilter_.reset();
    std::uintmax_t completeBytes = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (input.eof()) break;
        completeBytes += line.size() + 1;
        if (auto record = Decode(line)) records_.push_back(std::make_shared<const ClipboardRecord>(std::move(*record)));
    }
    if (input.bad() || !input.eof()) return false;
    input.close();
    std::error_code error;
    const auto actualBytes = std::filesystem::file_size(path, error);
    if (error) return false;
    if (completeBytes != actualBytes) std::filesystem::resize_file(path, completeBytes, error);
    std::stable_sort(records_.begin(), records_.end(), [](const auto& left, const auto& right) { return left->time < right->time; });
    return !error;
}

bool ClipboardLog::Append(std::uint64_t time, std::wstring text, const ClipboardImage& image) {
    const auto id = NewId();
    if (id.empty()) return false;
    if (image.width || image.height || !image.pixels.empty()) {
        if (!ValidClipboardImageSize(image.width, image.height) || image.pixels.size() != std::size_t{image.width} * image.height * 4)
            return false;
        text = L"Image 图片 " + std::to_wstring(image.width) + L"×" + std::to_wstring(image.height);
    } else if (text.size() > clipboardTextLimit || text.find_first_not_of(whitespace) == text.npos) {
        return false;
    }
    auto record = std::make_shared<const ClipboardRecord>(ClipboardRecord{id, time, std::move(text), image.width, image.height});
    const auto line = Encode(*record);
    const auto position = std::upper_bound(records_.begin(), records_.end(), time,
        [](auto timestamp, const auto& item) { return timestamp < item->time; }) - records_.begin();
    if (records_.size() == records_.capacity()) records_.reserve(std::max(std::size_t{16}, records_.size() * 2));
    const auto path = directory_ / historyFile;
    std::error_code error;
    const auto oldSize = std::filesystem::file_size(path, error);
    if (error) return false;
    if (record->IsImage()) {
        std::filesystem::create_directories(directory_ / L"images", error);
        if (error) return false;
        if (!WriteClipboardPngFile(ImagePath(directory_, id), image) ||
            !WriteClipboardPngFile(ImagePath(directory_, id, true), Thumbnail(image))) {
            DeleteFileW(ImagePath(directory_, id).c_str());
            DeleteFileW(ImagePath(directory_, id, true).c_str());
            return false;
        }
    }
    std::ofstream log(path, std::ios::binary | std::ios::app);
    log << line;
    log.close();
    if (!log) {
        std::filesystem::resize_file(path, oldSize, error);
        if (record->IsImage()) {
            DeleteFileW(ImagePath(directory_, id).c_str());
            DeleteFileW(ImagePath(directory_, id, true).c_str());
        }
        return false;
    }
    cachedFilter_.reset();
    records_.insert(records_.begin() + position, std::move(record));
    return true;
}

bool ClipboardLog::Remove(std::string_view id) {
    const auto position = std::find_if(records_.begin(), records_.end(), [id](const auto& item) { return item->id == id; });
    if (position == records_.end()) return true;
    const auto path = directory_ / historyFile;
    const auto stage = directory_ / L"history.jsonl.tmp";
    struct Cleanup {
        const std::filesystem::path& path;
        ~Cleanup() { DeleteFileW(path.c_str()); }
    } cleanup{stage};
    std::ofstream log(stage, std::ios::binary | std::ios::trunc);
    for (const auto& item : records_) if (item->id != id) log << Encode(*item);
    log.close();
    if (!log || !MoveFileExW(stage.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
    const bool image = (*position)->IsImage();
    cachedFilter_.reset();
    std::erase_if(thumbnails_, [&](const auto& item) { return item.first == id; });
    records_.erase(position);
    if (!image) return true;
    std::error_code fullError, thumbError;
    std::filesystem::remove(ImagePath(directory_, id), fullError);
    std::filesystem::remove(ImagePath(directory_, id, true), thumbError);
    return !fullError && !thumbError;
}

void ClipboardLog::FindMatches(const ClipboardFilter& filter) {
    cachedFilter_.reset();
    matches_.clear();
    const auto words = Words(filter.query);
    for (std::size_t index = records_.size(); index-- > 0;) {
        const auto& record = *records_[index];
        if (record.time < filter.from) break;
        if ((filter.until && record.time >= filter.until) || (filter.kind == ClipboardKind::Text && record.IsImage()) ||
            (filter.kind == ClipboardKind::Image && !record.IsImage())) continue;
        std::size_t first = record.text.size();
        const bool matched = std::all_of(words.begin(), words.end(), [&](std::wstring_view word) {
            const auto offset = FindStringOrdinal(FIND_FROMSTART, record.text.data(), static_cast<int>(record.text.size()),
                word.data(), static_cast<int>(word.size()), TRUE);
            if (offset < 0) return false;
            first = std::min(first, static_cast<std::size_t>(offset));
            return true;
        });
        if (matched) matches_.emplace_back(index, first == record.text.size() ? 0 : first);
    }
    cachedFilter_ = filter;
}

std::shared_ptr<const ClipboardImage> ClipboardLog::LoadThumbnail(const std::string& id) {
    const auto found = std::find_if(thumbnails_.begin(), thumbnails_.end(), [&](const auto& item) { return item.first == id; });
    if (found != thumbnails_.end()) return found->second;
    auto image = ReadClipboardPngFile(ImagePath(directory_, id, true));
    if (!image || image->width > 72 || image->height > 72) return {};
    auto thumbnail = std::make_shared<const ClipboardImage>(std::move(*image));
    if (thumbnails_.size() == 3 * clipboardPageSize) thumbnails_.pop_front();
    thumbnails_.emplace_back(id, thumbnail);
    return thumbnail;
}

ClipboardPage ClipboardLog::Search(const ClipboardFilter& filter) {
    if (!cachedFilter_ || cachedFilter_->query != filter.query || cachedFilter_->kind != filter.kind ||
        cachedFilter_->from != filter.from || cachedFilter_->until != filter.until) FindMatches(filter);
    ClipboardPage result;
    result.count = matches_.size();
    if (!result.count) return result;
    result.page = std::min(filter.page, (result.count - 1) / clipboardPageSize);
    const auto begin = result.page * clipboardPageSize;
    const auto end = std::min(result.count, begin + clipboardPageSize);
    result.rows.reserve(end - begin);
    for (auto index = begin; index < end; ++index) {
        const auto [item, offset] = matches_[index];
        const auto& record = *records_[item];
        ClipboardRow row{records_[item], {}, {}};
        if (record.IsImage()) {
            row.thumbnail = LoadThumbnail(record.id);
        } else {
            auto start = offset > 42 ? offset - 42 : 0;
            if (start && record.text[start] >= 0xdc00 && record.text[start] <= 0xdfff) --start;
            row.preview = (start ? L"…" : L"") + record.text.substr(start, 200);
        }
        result.rows.push_back(std::move(row));
    }
    return result;
}

std::optional<ClipboardImage> ClipboardLog::ReadImage(const std::filesystem::path& directory, const ClipboardRecord& record) {
    if (!record.IsImage()) return {};
    auto image = ReadClipboardPngFile(ImagePath(directory, record.id));
    if (image && image->width == record.width && image->height == record.height) return image;
    return {};
}

ClipboardLogWorker::ClipboardLogWorker(HWND notify, std::filesystem::path directory) :
    notify_(notify), directory_(std::move(directory)), log_(directory_), thread_([this] { Run(); }) {}

ClipboardLogWorker::~ClipboardLogWorker() {
    {
        std::scoped_lock lock(mutex_);
        closing_ = true;
    }
    work_.notify_one();
    thread_.join();
}

bool ClipboardLogWorker::Record(std::wstring text, ClipboardImageSource source) {
    const auto bytes = text.size() * sizeof(wchar_t) + source.Bytes();
    {
        std::scoped_lock lock(mutex_);
        if (snapshot_.state == State::Unavailable || bytes > maxPendingBytes - pendingBytes_) return false;
        changes_.push_back({ClipboardNow(), std::move(text), std::move(source), {}});
        pendingBytes_ += bytes;
    }
    work_.notify_one();
    return true;
}

void ClipboardLogWorker::Restore(std::shared_ptr<const ClipboardRecord> record, std::uint64_t token) {
    std::scoped_lock lock(mutex_);
    restoreRecord_ = std::move(record);
    restoreToken_ = token;
    restored_.reset();
    work_.notify_one();
}

std::optional<ClipboardLogWorker::RestoreResult> ClipboardLogWorker::TakeRestore() {
    std::scoped_lock lock(mutex_);
    return std::exchange(restored_, std::nullopt);
}

void ClipboardLogWorker::Remove(std::string id) {
    {
        std::scoped_lock lock(mutex_);
        changes_.push_back({0, {}, {}, std::move(id)});
    }
    work_.notify_one();
}

std::uint64_t ClipboardLogWorker::Search(std::optional<ClipboardFilter> filter) {
    std::scoped_lock lock(mutex_);
    filter_ = std::move(filter);
    searchPending_ = true;
    work_.notify_one();
    return ++revision_;
}

ClipboardLogWorker::Snapshot ClipboardLogWorker::Read() const {
    std::scoped_lock lock(mutex_);
    return snapshot_;
}

void ClipboardLogWorker::Publish(State state, std::uint64_t revision, ClipboardPage page) {
    {
        std::scoped_lock lock(mutex_);
        snapshot_ = {state, revision, std::move(page)};
    }
    if (notify_) PostMessageW(notify_, clipboardLogMessage, 0, 0);
}

void ClipboardLogWorker::Run() {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    State state = State::Unavailable;
    try {
        if (SUCCEEDED(initialized) && log_.Open()) state = State::Ready;
        Publish(state, 0);
        while (state != State::Unavailable) {
            std::optional<ClipboardFilter> filter;
            Change change;
            std::shared_ptr<const ClipboardRecord> restore;
            std::uint64_t token = 0;
            std::uint64_t revision = 0;
            bool changed = false;
            {
                std::unique_lock lock(mutex_);
                work_.wait(lock, [&] { return closing_ || !changes_.empty() || restoreRecord_ || searchPending_; });
                if (restoreRecord_ && !closing_) {
                    restore = std::move(restoreRecord_);
                    token = restoreToken_;
                } else if (!changes_.empty()) {
                    change = std::move(changes_.front());
                    changes_.pop_front();
                    changed = true;
                } else if (closing_) {
                    break;
                } else {
                    filter = filter_;
                    revision = revision_;
                    searchPending_ = false;
                }
            }
            if (restore) {
                auto image = ClipboardLog::ReadImage(directory_, *restore);
                auto dib = image ? PrepareClipboardDib(*image) : ClipboardDib{};
                std::scoped_lock lock(mutex_);
                if (token == restoreToken_ && !closing_) {
                    restored_.emplace(RestoreResult{token, std::move(dib)});
                    if (notify_) PostMessageW(notify_, clipboardRestoreMessage, 0, 0);
                }
                continue;
            }
            if (!changed) {
                Publish(state, revision, filter ? log_.Search(*filter) : ClipboardPage{});
                continue;
            }
            const auto bytes = change.text.size() * sizeof(wchar_t) + change.source.Bytes();
            const auto oldState = state;
            bool saved = true;
            if (!change.remove.empty()) saved = log_.Remove(change.remove);
            else if (auto image = DecodeClipboardImage(change.source)) saved = log_.Append(change.time, {}, *image);
            else if (change.text.find_first_not_of(whitespace) != change.text.npos) saved = log_.Append(change.time, std::move(change.text), {});
            state = saved ? State::Ready : State::WriteFailed;
            std::scoped_lock lock(mutex_);
            pendingBytes_ -= bytes;
            searchPending_ = searchPending_ || filter_.has_value() || state != oldState;
        }
    } catch (...) {
        Publish(State::Unavailable, 0);
    }
    if (SUCCEEDED(initialized)) CoUninitialize();
}
} // namespace dock
