#include "clipboard_history.hpp"
#include "clipboard_image.hpp"
#include <objbase.h>
// SDK 26100 uses this alias on Windows 10 but gates its declaration on Windows 11.
#if defined(NTDDI_WIN11_ZN) && NTDDI_VERSION < NTDDI_WIN11_ZN
using sqlite3_filename = const char*;
#endif
#include <winsqlite/winsqlite3.h>
#include <chrono>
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

bool PinnedSuffix(std::string_view& line, bool& pinned) {
    if (line == "}") return true;
    if (Consume(line, ",\"pinned\":true}")) {
        pinned = true;
        return line.empty();
    }
    if (Consume(line, ",\"pinned\":false}")) return line.empty();
    return false;
}

bool TextSuffix(std::string_view& line, bool& pinned) {
    constexpr std::string_view pinnedTrue = ",\"pinned\":true}";
    constexpr std::string_view pinnedFalse = ",\"pinned\":false}";
    if (line.ends_with(pinnedTrue)) {
        line.remove_suffix(pinnedTrue.size());
        pinned = true;
    } else if (line.ends_with(pinnedFalse)) {
        line.remove_suffix(pinnedFalse.size());
    } else {
        if (!line.ends_with("\"}")) return false;
        line.remove_suffix(2);
        return true;
    }
    if (!line.ends_with('"')) return false;
    line.remove_suffix(1);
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
            !NumberField(line, record.height) || !PinnedSuffix(line, record.pinned) ||
            !ValidClipboardImageSize(record.width, record.height)) return std::nullopt;
        record.text = L"Image 图片 " + std::to_wstring(record.width) + L"×" + std::to_wstring(record.height);
        return record;
    }
    if (!Consume(line, ",\"text\":\"") || !TextSuffix(line, record.pinned)) return std::nullopt;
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

bool StartsWithOrdinal(std::wstring_view value, std::wstring_view prefix) {
    return value.size() >= prefix.size() &&
        CompareStringOrdinal(value.data(), static_cast<int>(prefix.size()), prefix.data(),
            static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

bool IsUrl(std::wstring_view value) {
    const auto first = value.find_first_not_of(whitespace);
    if (first == value.npos) return false;
    value.remove_prefix(first);
    const bool www = StartsWithOrdinal(value, L"www.");
    const bool email = StartsWithOrdinal(value, L"mailto:");
    std::wstring_view scheme;
    if (!www && !email) {
        constexpr std::wstring_view schemes[] = {L"http://", L"https://", L"ftp://"};
        for (const auto candidate : schemes) {
            if (StartsWithOrdinal(value, candidate)) {
                scheme = candidate;
                break;
            }
        }
        if (scheme.empty()) return false;
    }
    const auto last = value.find_last_not_of(whitespace);
    value = value.substr(0, last + 1);
    if (value.find_first_of(whitespace) != value.npos) return false;
    if (www) {
        const auto hostEnd = value.find_first_of(L"/?#");
        const auto host = value.substr(0, hostEnd);
        return host.size() > 4 && host.find(L'.', 4) != host.npos && host.back() != L'.';
    }
    if (email) {
        const auto addressEnd = value.find_first_of(L"?#", 7);
        const auto address = value.substr(7, addressEnd == value.npos ? value.npos : addressEnd - 7);
        const auto separator = address.find(L'@');
        return separator != address.npos && separator > 0 && separator + 1 < address.size();
    }

    const auto authorityStart = scheme.size();
    const auto authorityEnd = value.find_first_of(L"/?#", authorityStart);
    const auto authority = value.substr(authorityStart, authorityEnd - authorityStart);
    const auto userInfoEnd = authority.rfind(L'@');
    const auto hostPort = authority.substr(userInfoEnd == authority.npos ? 0 : userInfoEnd + 1);
    if (hostPort.empty()) return false;
    if (hostPort.front() == L'[') {
        const auto closingBracket = hostPort.find(L']');
        return closingBracket != hostPort.npos && closingBracket > 1 &&
            (closingBracket + 1 == hostPort.size() || hostPort[closingBracket + 1] == L':');
    }
    const auto hostEnd = hostPort.find(L':');
    const auto host = hostPort.substr(0, hostEnd);
    return !host.empty() && host.front() != L'.' && host.back() != L'.';
}

struct DatabaseError {};

void CheckSql(int status) {
    if (status != SQLITE_OK) throw DatabaseError{};
}

void Execute(sqlite3* db, const char* sql) {
    CheckSql(sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

class Transaction {
public:
    explicit Transaction(sqlite3* db) : db_(db) { Execute(db_, "BEGIN IMMEDIATE"); }
    ~Transaction() { if (db_) sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr); }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;
    void Commit() {
        Execute(db_, "COMMIT");
        db_ = nullptr;
    }
private:
    sqlite3* db_;
};

class Statement {
public:
    Statement(sqlite3* db, const char* sql) {
        CheckSql(sqlite3_prepare_v2(db, sql, -1, &statement_, nullptr));
    }
    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    void Bind(int i, std::int64_t number) { CheckSql(sqlite3_bind_int64(statement_, i, number)); }
    void Bind(int i, std::string_view text) {
        CheckSql(sqlite3_bind_text(statement_, i, text.data(), static_cast<int>(text.size()), SQLITE_TRANSIENT));
    }
    bool Next() {
        const int status = sqlite3_step(statement_);
        if (status == SQLITE_ROW) return true;
        if (status != SQLITE_DONE) throw DatabaseError{};
        return false;
    }
    void Reset() { CheckSql(sqlite3_reset(statement_)); }
    void Run() {
        if (Next()) throw DatabaseError{};
        Reset();
    }
    std::int64_t Number(int i) const { return sqlite3_column_int64(statement_, i); }
    std::string Id() const {
        const auto value = reinterpret_cast<const char*>(sqlite3_column_text(statement_, 0));
        if (!value || sqlite3_column_bytes(statement_, 0) != 36 ||
            std::string_view(value, 36).find_first_not_of("0123456789abcdefABCDEF-") != std::string_view::npos) throw DatabaseError{};
        return value;
    }
    std::wstring_view Text(int i) const {
        const auto value = static_cast<const wchar_t*>(sqlite3_column_text16(statement_, i));
        if (!value) throw DatabaseError{};
        return {value, static_cast<std::size_t>(sqlite3_column_bytes16(statement_, i)) / sizeof(wchar_t)};
    }
    std::wstring_view ReadText(int i, std::vector<wchar_t>& buffer) const {
        const auto utf8 = reinterpret_cast<const char*>(sqlite3_column_text(statement_, i));
        const int bytes = sqlite3_column_bytes(statement_, i);
        if (!utf8 || bytes <= 0 || bytes > static_cast<int>(clipboardTextLimit * 4)) throw DatabaseError{};
        if (buffer.size() < static_cast<std::size_t>(bytes)) buffer.resize(bytes);
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, bytes, buffer.data(), bytes);
        if (!length) throw DatabaseError{};
        return {buffer.data(), static_cast<std::size_t>(length)};
    }
private:
    sqlite3_stmt* statement_ = nullptr;
};

constexpr char insertRecord[] = "INSERT INTO records(id,stamp,body,width,height,pinned,kind,bytes) "
    "SELECT ?1,?2,?3,?4,?5,?6,?7,?8 WHERE NOT EXISTS (SELECT 1 FROM legacy_conflicts WHERE id=?1) "
    "ON CONFLICT(id) DO NOTHING";

void Insert(Statement& insert, const ClipboardRecord& record, const std::filesystem::path& directory) {
    const auto text = Utf8(record.text);
    const auto kind = record.IsImage() ? ClipboardKind::Image : record.IsLink() ? ClipboardKind::Link : ClipboardKind::Text;
    auto bytes = text.size();
    if (record.IsImage()) {
        bytes = 0;
        for (const bool thumb : {false, true}) {
            std::error_code error;
            const auto size = std::filesystem::file_size(ImagePath(directory, record.id, thumb), error);
            if (!error) bytes += size;
        }
    }
    insert.Bind(1, record.id);
    insert.Bind(2, record.time);
    insert.Bind(3, text);
    insert.Bind(4, record.width);
    insert.Bind(5, record.height);
    insert.Bind(6, record.pinned);
    insert.Bind(7, static_cast<int>(kind));
    insert.Bind(8, bytes);
    insert.Run();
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

bool ClipboardRecord::IsLink() const {
    return !IsImage() && IsUrl(text);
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
    sqlite3_close(database_);
    if (lock_ != INVALID_HANDLE_VALUE) CloseHandle(lock_);
}

bool ClipboardLog::Open() try {
    if (lock_ != INVALID_HANDLE_VALUE || !PrepareClipboardDirectory(directory_)) return false;
    lock_ = CreateFileW((directory_ / L".nuvio-clipboard.lock").c_str(), GENERIC_WRITE | DELETE, 0,
        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (lock_ == INVALID_HANDLE_VALUE) return false;
    const auto path = Utf8((directory_ / L"history.sqlite3").native());
    CheckSql(sqlite3_open_v2(path.c_str(), &database_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr));
    Execute(database_,
        "PRAGMA page_size=16384; PRAGMA auto_vacuum=FULL; PRAGMA secure_delete=ON; PRAGMA cache_size=-2048;"
        "CREATE TABLE IF NOT EXISTS records(seq INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE, stamp INTEGER NOT NULL,"
        " body TEXT NOT NULL, width INTEGER NOT NULL, height INTEGER NOT NULL, pinned INTEGER NOT NULL,"
        " kind INTEGER NOT NULL, bytes INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS recency ON records(pinned DESC,stamp DESC,seq DESC,kind,bytes);"
        "CREATE TABLE IF NOT EXISTS legacy_conflicts(id TEXT PRIMARY KEY);"
        "CREATE TABLE IF NOT EXISTS pending_images(id TEXT PRIMARY KEY);"
        "CREATE TRIGGER IF NOT EXISTS queue_image AFTER DELETE ON records WHEN OLD.width>0 BEGIN "
        " INSERT OR IGNORE INTO pending_images VALUES(OLD.id); END;");
    if (!ImportLegacy()) return false;
    RetryDeletes();
    return true;
} catch (DatabaseError&) {
    return false;
}

bool ClipboardLog::ImportLegacy() {
    const auto path = directory_ / historyFile;
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return !error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || !size) return !error;
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    struct Stage {
        std::filesystem::path path;
        ~Stage() { DeleteFileW(path.c_str()); }
    } stage{directory_ / ("nuvio-" + NewId() + ".tmp")};
    std::ofstream remainder(stage.path, std::ios::binary | std::ios::trunc);
    if (!remainder) return false;
    Transaction transaction(database_);
    Statement insert(database_, insertRecord);
    Statement existing(database_, "SELECT stamp,body,width,height,pinned FROM records WHERE id=?");
    Statement conflict(database_, "INSERT OR IGNORE INTO legacy_conflicts VALUES(?)");
    bool imported = false, first = true, oversized = false;
    // An escaped control character takes six bytes. Stream longer damaged lines straight through.
    std::vector<char> buffer(clipboardTextLimit * 6 + 256);
    while (input.getline(buffer.data(), buffer.size()) || input.gcount()) {
        if (input.bad()) return false;
        const bool partial = input.fail() && !input.eof();
        const bool newline = !partial && !input.eof();
        const auto length = static_cast<std::size_t>(input.gcount()) - (newline ? 1 : 0);
        if (partial || oversized) {
            remainder.write(buffer.data(), length);
            if (newline) remainder.put('\n');
            if (partial) input.clear();
            oversized = partial;
            first = false;
            continue;
        }
        std::string_view json(buffer.data(), length);
        if (first && json.starts_with("\xef\xbb\xbf")) json.remove_prefix(3);
        first = false;
        if (json.ends_with('\r')) json.remove_suffix(1);
        if (auto record = Decode(json)) {
            Insert(insert, *record, directory_);
            bool stored = sqlite3_changes(database_) != 0;
            if (!stored) {
                // A crash after COMMIT can leave the original file in place. Keep conflicting lines intact.
                existing.Bind(1, record->id);
                stored = existing.Next() && static_cast<std::uint64_t>(existing.Number(0)) == record->time &&
                    existing.Text(1) == record->text && existing.Number(2) == record->width &&
                    existing.Number(3) == record->height && (existing.Number(4) != 0) == record->pinned;
                existing.Reset();
            }
            if (stored) {
                imported = true;
                continue;
            }
            // A conflicting line stays in the original file, even after the user deletes the imported entry.
            conflict.Bind(1, record->id);
            conflict.Run();
        }
        remainder.write(buffer.data(), length);
        if (newline) remainder.put('\n');
    }
    if (input.bad() || !input.eof()) return false;
    input.close();
    remainder.close();
    if (!remainder) return false;
    transaction.Commit();
    return !imported || MoveFileExW(stage.path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

bool ClipboardLog::Append(std::uint64_t time, std::wstring text, const ClipboardImage& image) try {
    const auto id = NewId();
    if (id.empty() || time > 253402300799) return false;
    if (image.width || image.height || !image.pixels.empty()) {
        if (!ValidClipboardImageSize(image.width, image.height) || image.pixels.size() != std::size_t{image.width} * image.height * 4)
            return false;
        text = L"Image 图片 " + std::to_wstring(image.width) + L"×" + std::to_wstring(image.height);
        std::error_code error;
        std::filesystem::create_directories(directory_ / L"images", error);
        if (error) return false;
        // Claim both files before creating either. Committing the record cancels cleanup atomically.
        Statement pending(database_, "INSERT INTO pending_images VALUES(?)");
        pending.Bind(1, id);
        pending.Run();
        if (!WriteClipboardPngFile(ImagePath(directory_, id), image) ||
            !WriteClipboardPngFile(ImagePath(directory_, id, true), Thumbnail(image))) {
            RetryDeletes();
            return false;
        }
    } else if (text.size() > clipboardTextLimit || text.find_first_not_of(whitespace) == text.npos) {
        return false;
    }
    Transaction transaction(database_);
    Statement insert(database_, insertRecord);
    Insert(insert, {id, time, std::move(text), image.width, image.height}, directory_);
    if (!sqlite3_changes(database_)) throw DatabaseError{};
    if (image.width) {
        Statement cancel(database_, "DELETE FROM pending_images WHERE id=?");
        cancel.Bind(1, id);
        cancel.Run();
    }
    transaction.Commit();
    cachedFilter_.reset();
    return true;
} catch (DatabaseError&) {
    if (image.width) pendingDeletes_ = true;
    return false;
}

bool ClipboardLog::RetryDeletes() {
    pendingDeletes_ = true;
    Statement pending(database_, "SELECT id FROM pending_images");
    std::vector<std::string> removed;
    bool failed = false;
    while (pending.Next()) {
        auto id = pending.Id();
        std::error_code fullError, thumbError;
        std::filesystem::remove(ImagePath(directory_, id), fullError);
        std::filesystem::remove(ImagePath(directory_, id, true), thumbError);
        if (fullError || thumbError) failed = true;
        else removed.push_back(std::move(id));
    }
    if (!removed.empty()) {
        Transaction transaction(database_);
        Statement clear(database_, "DELETE FROM pending_images WHERE id=?");
        for (const auto& id : removed) {
            clear.Bind(1, id);
            clear.Run();
        }
        transaction.Commit();
    }
    pendingDeletes_ = failed;
    return !failed;
}

bool ClipboardLog::Remove(std::string_view id) try {
    Statement remove(database_, "DELETE FROM records WHERE id=?");
    remove.Bind(1, id);
    remove.Run();
    cachedFilter_.reset();
    std::erase_if(thumbnails_, [&](const auto& item) { return item.first == id; });
    return RetryDeletes();
} catch (DatabaseError&) {
    return false;
}

bool ClipboardLog::SetPinned(std::string_view id, bool pinned) try {
    Statement update(database_, "UPDATE records SET pinned=? WHERE id=?");
    update.Bind(1, pinned);
    update.Bind(2, id);
    update.Run();
    cachedFilter_.reset();
    return true;
} catch (DatabaseError&) {
    return false;
}

bool ClipboardLog::Maintain(const ClipboardRetention& retention, std::uint64_t now) try {
    if (retention.days || retention.bytes) {
        Transaction transaction(database_);
        bool changed = false;
        const auto age = retention.days * 86400ULL;
        if (age && age < now) {
            Statement expire(database_, "DELETE FROM records WHERE pinned=0 AND stamp<?");
            expire.Bind(1, now - age);
            expire.Run();
            changed = sqlite3_changes(database_) != 0;
        }
        if (retention.bytes) {
            Statement sizes(database_, "SELECT stamp,seq,bytes FROM records WHERE pinned=0 ORDER BY stamp DESC,seq DESC");
            auto remaining = retention.bytes;
            while (sizes.Next()) {
                const auto bytes = static_cast<std::uint64_t>(sizes.Number(2));
                if (bytes > remaining) {
                    Statement trim(database_, "DELETE FROM records WHERE pinned=0 AND (stamp,seq)<=(?,?)");
                    trim.Bind(1, sizes.Number(0));
                    trim.Bind(2, sizes.Number(1));
                    sizes.Reset();
                    trim.Run();
                    changed = true;
                    break;
                }
                remaining -= bytes;
            }
        }
        transaction.Commit();
        if (changed) {
            cachedFilter_.reset();
            thumbnails_.clear();
            pendingDeletes_ = true;
        }
    }
    return !pendingDeletes_ || RetryDeletes();
} catch (DatabaseError&) {
    return false;
}

bool ClipboardLog::FindMatches(const ClipboardFilter& filter, const std::stop_token& cancel) {
    cachedFilter_.reset();
    matchingIds_.clear();
    const auto words = Words(filter.query);
    std::string sql = words.empty() ? "SELECT seq" : "SELECT seq,body";
    sql += " FROM records WHERE stamp>=? AND stamp<? AND (?=0 OR kind=?)";
    if (filter.pinnedOnly) sql += " AND pinned=1";
    sql += " ORDER BY pinned DESC,stamp DESC,seq DESC";
    Statement scan(database_, sql.c_str());
    scan.Bind(1, filter.from);
    scan.Bind(2, filter.until ? filter.until : 253402300800ULL);
    scan.Bind(3, static_cast<int>(filter.kind));
    scan.Bind(4, static_cast<int>(filter.kind));
    std::vector<wchar_t> buffer;
    while (scan.Next()) {
        if (cancel.stop_requested()) return false;
        const auto text = words.empty() ? std::wstring_view{} : scan.ReadText(1, buffer);
        std::size_t first = text.size();
        const bool matched = std::all_of(words.begin(), words.end(), [&](std::wstring_view word) {
            const auto offset = FindStringOrdinal(FIND_FROMSTART, text.data(), static_cast<int>(text.size()),
                word.data(), static_cast<int>(word.size()), TRUE);
            if (offset < 0) return false;
            first = std::min(first, static_cast<std::size_t>(offset));
            return true;
        });
        if (matched) matchingIds_.emplace_back(scan.Number(0), first == text.size() ? 0 : first);
    }
    cachedFilter_ = filter;
    return true;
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

ClipboardPage ClipboardLog::Search(const ClipboardFilter& filter, std::string_view focus, std::stop_token cancel) {
    if (!cachedFilter_ || cachedFilter_->query != filter.query || cachedFilter_->kind != filter.kind ||
        cachedFilter_->from != filter.from || cachedFilter_->until != filter.until || cachedFilter_->pinnedOnly != filter.pinnedOnly) {
        if (!FindMatches(filter, cancel)) return {};
    }
    ClipboardPage result;
    result.count = matchingIds_.size();
    if (!result.count) return result;
    result.page = std::min(filter.page, (result.count - 1) / clipboardPageSize);
    if (!focus.empty()) {
        Statement lookup(database_, "SELECT seq FROM records WHERE id=?");
        lookup.Bind(1, focus);
        if (lookup.Next()) {
            const auto seq = lookup.Number(0);
            const auto found = std::find_if(matchingIds_.begin(), matchingIds_.end(),
                [seq](const auto& match) { return match.first == seq; });
            if (found != matchingIds_.end()) result.page = (found - matchingIds_.begin()) / clipboardPageSize;
        }
    }
    const auto begin = result.page * clipboardPageSize;
    const auto end = std::min(result.count, begin + clipboardPageSize);
    result.rows.reserve(end - begin);
    Statement read(database_, "SELECT id,stamp,body,width,height,pinned FROM records WHERE seq=?");
    for (auto index = begin; index < end; ++index) {
        if (cancel.stop_requested()) return {};
        const auto [item, offset] = matchingIds_[index];
        read.Bind(1, item);
        if (!read.Next()) throw DatabaseError{};
        ClipboardRow row{std::make_shared<const ClipboardRecord>(ClipboardRecord{read.Id(),
            static_cast<std::uint64_t>(read.Number(1)), std::wstring(read.Text(2)), static_cast<UINT>(read.Number(3)),
            static_cast<UINT>(read.Number(4)), read.Number(5) != 0}), {}, {}};
        read.Reset();
        const auto& record = *row.record;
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
        searchCancel_.request_stop();
    }
    work_.notify_one();
    thread_.join();
}

bool ClipboardLogWorker::Record(std::wstring text, ClipboardImageSource source) {
    const auto bytes = text.size() * sizeof(wchar_t) + source.Bytes();
    {
        std::scoped_lock lock(mutex_);
        if (snapshot_.state == State::Unavailable || bytes > maxPendingBytes - pendingBytes_) return false;
        changes_.push_back({Change::Kind::Capture, ClipboardNow(), std::move(text), std::move(source), {}, false});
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

void ClipboardLogWorker::Preview(std::shared_ptr<const ClipboardRecord> record) {
    std::scoped_lock lock(mutex_);
    previewRecord_ = std::move(record);
    preview_.reset();
    if (previewRecord_) work_.notify_one();
}

std::optional<ClipboardLogWorker::PreviewResult> ClipboardLogWorker::TakePreview() {
    std::scoped_lock lock(mutex_);
    return std::exchange(preview_, std::nullopt);
}

void ClipboardLogWorker::Remove(std::string id) {
    {
        std::scoped_lock lock(mutex_);
        changes_.push_back({Change::Kind::Remove, 0, {}, {}, std::move(id), false});
    }
    work_.notify_one();
}

void ClipboardLogWorker::SetPinned(std::string id, bool pinned) {
    {
        std::scoped_lock lock(mutex_);
        focusId_ = id;
        changes_.push_back({Change::Kind::SetPinned, 0, {}, {}, std::move(id), pinned});
    }
    work_.notify_one();
}

void ClipboardLogWorker::SetRetention(ClipboardRetention retention) {
    std::scoped_lock lock(mutex_);
    if (retention_ == retention) return;
    retention_ = retention;
    maintenancePending_ = true;
    work_.notify_one();
}

std::uint64_t ClipboardLogWorker::Search(std::optional<ClipboardFilter> filter) {
    std::scoped_lock lock(mutex_);
    searchCancel_.request_stop();
    searchCancel_ = std::stop_source{};
    focusId_.clear();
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
        if (revision && revision != revision_) return;
        if (revision && filter_) filter_->page = page.page;
        snapshot_ = {state, revision, std::move(page)};
    }
    if (notify_) PostMessageW(notify_, clipboardLogMessage, 0, 0);
}

void ClipboardLogWorker::Run() {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    State state = State::Unavailable;
    try {
        if (SUCCEEDED(initialized) && log_.Open()) state = log_.HasPendingDeletes() ? State::WriteFailed : State::Ready;
        Publish(state, 0);
        using Clock = std::chrono::steady_clock;
        auto nextMaintenance = Clock::now() + (log_.HasPendingDeletes() ? std::chrono::seconds(5) : std::chrono::hours(1));
        while (state != State::Unavailable) {
            std::optional<ClipboardFilter> filter;
            std::stop_token cancel;
            Change change;
            std::shared_ptr<const ClipboardRecord> restore, preview;
            std::uint64_t token = 0;
            std::uint64_t revision = 0;
            std::string focus;
            ClipboardRetention retention;
            bool changed = false, maintain = false;
            {
                std::unique_lock lock(mutex_);
                work_.wait_until(lock, nextMaintenance, [&] {
                    return closing_ || !changes_.empty() || restoreRecord_ || searchPending_ || maintenancePending_ || previewRecord_;
                });
                retention = retention_;
                if (restoreRecord_ && !closing_) {
                    restore = std::move(restoreRecord_);
                    token = restoreToken_;
                } else if (!changes_.empty()) {
                    change = std::move(changes_.front());
                    changes_.pop_front();
                    changed = true;
                } else if (closing_) {
                    break;
                } else if (maintenancePending_ || Clock::now() >= nextMaintenance) {
                    maintain = true;
                    maintenancePending_ = false;
                } else if (!searchPending_ && previewRecord_) {
                    preview = previewRecord_;
                } else {
                    filter = filter_;
                    cancel = searchCancel_.get_token();
                    focus = std::exchange(focusId_, {});
                    revision = revision_;
                    searchPending_ = false;
                }
            }
            if (preview) {
                auto image = ReadClipboardPngFile(ImagePath(directory_, preview->id), 1024);
                std::scoped_lock lock(mutex_);
                if (preview == previewRecord_ && !closing_) {
                    previewRecord_.reset();
                    preview_.emplace(PreviewResult{preview->id, std::move(image)});
                    if (notify_) PostMessageW(notify_, clipboardPreviewMessage, 0, 0);
                }
                continue;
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
            if (maintain) {
                const auto oldState = state;
                const bool retry = log_.HasPendingDeletes();
                if (!log_.Maintain(retention, ClipboardNow())) state = State::WriteFailed;
                else if (retry) state = State::Ready;
                nextMaintenance = Clock::now() + (log_.HasPendingDeletes() ? std::chrono::seconds(5) : std::chrono::hours(1));
                std::scoped_lock lock(mutex_);
                searchPending_ = searchPending_ || filter_.has_value() || state != oldState;
                continue;
            }
            if (!changed) {
                Publish(state, revision, filter ? log_.Search(*filter, focus, cancel) : ClipboardPage{});
                continue;
            }
            const auto bytes = change.kind == Change::Kind::Capture ? change.text.size() * sizeof(wchar_t) + change.source.Bytes() : 0;
            const auto oldState = state;
            bool saved = true;
            if (change.kind == Change::Kind::Remove) saved = log_.Remove(change.id);
            else if (change.kind == Change::Kind::SetPinned) saved = log_.SetPinned(change.id, change.pinned);
            else if (auto image = DecodeClipboardImage(change.source)) saved = log_.Append(change.time, {}, *image);
            else if (change.text.find_first_not_of(whitespace) != change.text.npos) saved = log_.Append(change.time, std::move(change.text), {});
            if (saved && (retention.days || retention.bytes)) saved = log_.Maintain(retention, ClipboardNow());
            if (log_.HasPendingDeletes()) nextMaintenance = std::min(nextMaintenance, Clock::now() + std::chrono::seconds(5));
            state = saved && !log_.HasPendingDeletes() ? State::Ready : State::WriteFailed;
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
