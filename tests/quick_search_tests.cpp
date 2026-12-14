#include "quick_search_model.hpp"
#include "clipboard_image.hpp"
#include "clipboard_history.hpp"
#include "quick_search.hpp"
#include <commctrl.h>
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void Require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
dock::LaunchEntry Entry(const wchar_t* label, const wchar_t* path, const wchar_t* arguments = L"") {
    dock::LaunchEntry entry;
    entry.label = label; entry.target = entry.executable = path; entry.arguments = arguments;
    return entry;
}
void Matching() {
    dock::LaunchEntry chat;
    chat.label = L"ChatGPT";
    chat.appId = L"OpenAI.Codex_example!App";
    chat.target = L"shell:AppsFolder\\" + chat.appId;
    chat.shellLaunch = true;
    auto index = dock::BuildSearchIndex({
        Entry(L"Code", L"C:\\Apps\\code.exe"), Entry(L"Visual Studio Code", L"C:\\Editors\\code.exe"),
        Entry(L"Decode", L"C:\\Tools\\decode.exe"), Entry(L"Calculator", L"C:\\Code\\calc.exe"),
        Entry(L"Developer PowerShell for VS", L"C:\\Tools\\powershell.exe"),
        Entry(L"记事本", L"C:\\Windows\\notepad.exe"), Entry(L"Work profile", L"C:\\Apps\\browser.exe", L"--work"),
        Entry(L"Personal profile", L"C:\\Apps\\browser.exe", L"--personal"), chat});
    const auto labels = [&](const std::wstring& query) {
        std::vector<std::wstring> result;
        for (const auto i : dock::MatchApplications(index, query)) result.push_back(index[i].entry.label);
        return result;
    };
    auto result = labels(L"  CoDE  ");
    Require(result == std::vector<std::wstring>{L"Code", L"Decode", L"Visual Studio Code"},
        "Code matches application names but excludes install folders and package IDs");
    Require(labels(L"chatgpt") == std::vector<std::wstring>{L"ChatGPT"}, "packaged apps match their display name");
    result = labels(L"studio CODE");
    Require(result.size() == 1 && result.front() == L"Visual Studio Code", "multiword intersection");
    Require(labels(L"vs") == std::vector<std::wstring>{L"Visual Studio Code", L"Developer PowerShell for VS"},
        "VS Code appears ahead of incidental VS substrings");
    for (const auto* alias : {L"vscode", L" VS  Code "}) {
        Require(labels(alias) == std::vector<std::wstring>{L"Visual Studio Code"}, "VS Code accepts common aliases");
    }
    auto preview = dock::BuildSearchIndex({Entry(L"Visual Studio Code - Insiders", L"C:\\Editors\\Code - Insiders.exe")});
    Require(dock::MatchApplications(preview, L"vscode ins").size() == 1, "VS Code Insiders accepts its alias");
    result = labels(L"记事");
    Require(result.size() == 1 && result.front() == L"记事本", "Chinese substring search");
    result = labels(L"notepad.exe");
    Require(result.size() == 1 && result.front() == L"记事本", "executable filename matches localized name");
    Require(labels(L"missing-no-application").empty(), "no stale results on a miss");
    Require(labels(L"profile").size() == 2, "different launch profiles remain searchable");
    Require(labels(L"").empty(), "empty query returns no applications");
    Require(labels(L" \t\u3000").empty(), "whitespace-only query returns no applications");
    Require(dock::MatchApplications(index, L"code", 0).empty(), "zero result limit");
    Require(dock::MatchApplications({}, L"code").empty(), "empty catalog");
    Require(dock::MatchApplications(index, L"code") == dock::MatchApplications(index, L"code"), "stable ranking");
    auto folder = Entry(L"Folder", L"C:\\folder"); folder.destination = true;
    Require(dock::BuildSearchIndex({folder}).empty(), "application catalog excludes files and directories");

    index = dock::BuildSearchIndex({
        Entry(L"微信", L"Weixin.exe"), Entry(L"微信输入法", L"wetype_update.exe", L"-showsetting"),
        Entry(L"卸载微信", L"Uninstall.exe"), Entry(L"卸载微信输入法", L"maintenance.exe"),
        Entry(L"微信维护", L"Unins012.exe"), Entry(L"微信组件", L"msiexec.exe", L"/X{12345678}"),
        Entry(L"微信设置", L"setup.exe", L"--UNINSTALL"), Entry(L"Uninstall Chat", L"helper.exe"),
        Entry(L"Uninstall Tool", L"UninstallTool.exe"), Entry(L"Chat guide", L"reader.exe", LR"("C:\Help\uninstall guide.txt")")});
    Require(labels(L"微信") == std::vector<std::wstring>{L"微信", L"微信输入法"}, "app search omits uninstall launchers");
    Require(labels(L"uninstall") == std::vector<std::wstring>{L"Uninstall Tool"}, "a standalone uninstall utility stays searchable");
    Require(labels(L"Chat guide").size() == 1, "a document argument mentioning uninstall remains searchable");
}
void ClipboardPanelBenchmark(const std::filesystem::path& directory, const SYSTEMTIME& today, const std::wstring& sample);

struct FixtureDirectory {
    std::filesystem::path path = std::filesystem::temp_directory_path() / (L"NuvioClipboardTest-" +
        std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    ~FixtureDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

void ClipboardMigration() {
    FixtureDirectory fixture;
    std::filesystem::create_directories(fixture.path);
    const auto path = fixture.path / L"history.jsonl";
    const std::string first = R"({"id":"00000000-0000-0000-0000-000000000001","time":1,"text":"第一条","pinned":true})";
    const std::string second = R"({"id":"00000000-0000-0000-0000-000000000002","time":2,"text":"two\u000alines"})";
    const std::string final = R"({"id":"00000000-0000-0000-0000-000000000003","time":3,"text":"final"})";
    const std::string conflict = R"({"id":"00000000-0000-0000-0000-000000000001","time":4,"text":"conflict"})";
    const auto damaged = std::string(500000, 'x') + '\0' + "tail\r\n";
    const auto original = "\xef\xbb\xbf" + first + "\r\n" + second + "\ninvalid\r\n" + damaged + conflict + "\n" + final;
    std::ofstream(path, std::ios::binary) << original;
    const auto readFile = [&] {
        std::ifstream input(path, std::ios::binary);
        return std::string{std::istreambuf_iterator<char>(input), {}};
    };
    {
        const auto lock = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, 0, nullptr);
        Require(lock != INVALID_HANDLE_VALUE, "hold the original file through the migration commit");
        dock::ClipboardLog log(fixture.path);
        const bool opened = log.Open();
        CloseHandle(lock);
        Require(!opened && readFile() == original, "failed file replacement preserves the original history");
    }
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open(), "resume an interrupted migration");
        const auto page = log.Search({});
        Require(page.count == 3 && page.rows.front().record->pinned && page.rows.front().record->text == L"第一条" &&
            page.rows[1].record->text == L"final" && page.rows[2].record->text == L"two\nlines",
            "import BOM, CRLF, LF and a complete final record exactly once");
        Require(log.Remove(page.rows.front().record->id), "remove an imported record with a conflicting legacy line");
    }
    std::ofstream(path, std::ios::binary | std::ios::app) << final << "\n{\"id\":\"unfinished";
    dock::ClipboardLog reopened(fixture.path);
    Require(reopened.Open() && reopened.Search({}).count == 2, "duplicate import never resurrects a deleted entry");
    Require(readFile() == "invalid\r\n" + damaged + conflict + "\n{\"id\":\"unfinished",
        "preserve oversized lines, embedded NULs, conflicts and truncated legacy bytes verbatim");
}

void ClipboardCleanup() {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Require(SUCCEEDED(initialized), "initialize image cleanup fixture");
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    FixtureDirectory fixture;
    const dock::ClipboardImage image{1, 1, {0, 0, 255, 255}};
    std::filesystem::path full;
    HANDLE viewer = INVALID_HANDLE_VALUE;
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open() && log.Append(1, {}, image), "store image for deferred cleanup");
        const auto id = log.Search({}).rows.front().record->id;
        full = fixture.path / L"images" / (id + ".png");
        viewer = CreateFileW(full.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Require(viewer != INVALID_HANDLE_VALUE, "hold the full image open");
        Require(!log.Remove(id) && log.HasPendingDeletes() && !log.Search({}).count && std::filesystem::exists(full) &&
            !std::filesystem::exists(fixture.path / L"images" / (id + ".thumb.png")), "queue cleanup after partial image deletion");
    }
    {
        dock::ClipboardLogWorker worker(nullptr, fixture.path);
        const auto revision = worker.Search(dock::ClipboardFilter{});
        const auto wait = [&](dock::ClipboardLogWorker::State state, int seconds) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
            do {
                const auto snapshot = worker.Read();
                if (snapshot.revision == revision && snapshot.state == state && !snapshot.page.count) return true;
                Sleep(10);
            } while (std::chrono::steady_clock::now() < deadline);
            return false;
        };
        const bool deferred = wait(dock::ClipboardLogWorker::State::WriteFailed, 2);
        CloseHandle(viewer);
        Require(deferred, "restart while locked keeps the deletion pending and the record hidden");
        Require(wait(dock::ClipboardLogWorker::State::Ready, 7) && !std::filesystem::exists(full),
            "retry a pending deletion automatically after the viewer releases the file");
    }
    dock::ClipboardLog log(fixture.path);
    Require(log.Open() && !log.HasPendingDeletes() && !log.Search({}).count, "persist completed cleanup");
    constexpr std::uint64_t now = 10 * 86400;
    Require(log.Append(10, L"keep pinned", {}) && log.SetPinned(log.Search({}).rows.front().record->id, true) &&
        log.Append(11, L"expire", {}) && log.Append(now - 86400, L"boundary", {}) && log.Append(now - 1, {}, image) &&
        log.Append(now, L"你好", {}) && log.Append(now, L"new", {}), "create text and image retention fixture");
    Require(log.Maintain({}, now) && log.Search({}).count == 6, "retention defaults to unlimited");
    Require(log.Maintain({1, 0}, now) && log.Search({}).count == 5 && !log.Search({L"expire"}).count,
        "age limit keeps pins and the exact cutoff");
    const auto id = log.Search({L"", dock::ClipboardKind::Image}).rows.front().record->id;
    const auto original = fixture.path / L"images" / (id + ".png");
    const auto thumb = fixture.path / L"images" / (id + ".thumb.png");
    const auto bytes = std::filesystem::file_size(original) + std::filesystem::file_size(thumb) + 9;
    Require(log.Maintain({1, bytes}, now) && log.Search({}).count == 4 && std::filesystem::exists(original),
        "count UTF-8 text, original and thumbnail bytes against capacity");
    Require(log.Maintain({0, bytes - 1}, now) && log.Search({}).count == 3 &&
        !std::filesystem::exists(original) && !std::filesystem::exists(thumb), "trim both image files when over capacity");
    Require(log.Maintain({0, 3}, now), "reduce the content limit");
    const auto page = log.Search({});
    Require(page.count == 2 && page.rows[0].record->pinned && page.rows[1].record->text == L"new",
        "exempt pins and prefer the most recent insertion for equal timestamps");
}

void WriteNumberedLegacyText(std::ostream& history, std::size_t index, std::uint64_t time, std::string_view escapedPrefix) {
    const auto number = std::to_string(index);
    history << "{\"id\":\"" << std::string(36 - number.size(), '0') << number << "\",\"time\":" << time
        << ",\"text\":\"" << escapedPrefix << number << "\"}\n";
}

void ClipboardPagination() {
    using Clock = std::chrono::steady_clock;
    FixtureDirectory fixture;
    std::filesystem::create_directories(fixture.path);
    {
        std::ofstream history(fixture.path / L"history.jsonl", std::ios::binary);
        const auto text = std::string(256, 'x') + " needle ";
        for (std::size_t index = 0; index < 10000; ++index) WriteNumberedLegacyText(history, index, index, text);
    }
    dock::ClipboardLog log(fixture.path);
    Require(log.Open(), "open large pagination fixture");
    dock::ClipboardFilter filter{L"needle", dock::ClipboardKind::Text};
    std::stop_source canceled;
    canceled.request_stop();
    Require(!log.Search(filter, {}, canceled.get_token()).count, "abandon a superseded query without caching partial results");
    auto begin = Clock::now();
    const auto initial = log.Search(filter);
    Require(initial.count == 10000 && !initial.rows.front().record->pinned,
        "legacy records without pin metadata remain ordinary history entries");
    const auto scan = Clock::now() - begin;
    begin = Clock::now();
    for (std::size_t page = 1; page < 200; ++page) {
        filter.page = page;
        const auto result = log.Search(filter);
        Require(result.page == page && result.rows.size() == 50 && result.rows.front().record->time == 9999 - page * 50 &&
            result.rows.front().preview.find(L"needle") != std::wstring::npos, "cached page preserves order and match context");
    }
    const auto paging = Clock::now() - begin;
    filter.page = SIZE_MAX;
    const auto last = log.Search(filter);
    IO_COUNTERS before{}, after{};
    const auto& oldest = last.rows.back().record->id;
    Require(GetProcessIoCounters(GetCurrentProcess(), &before) && log.SetPinned(oldest, true) &&
        GetProcessIoCounters(GetCurrentProcess(), &after) && after.WriteTransferCount - before.WriteTransferCount < 1024 * 1024,
        "pinning one entry does not rewrite the multi-megabyte history");
    const auto pinned = log.Search(filter, oldest);
    Require(pinned.page == 0 && pinned.rows.front().record->id == oldest, "pin moves the selected record to the first page");
    auto pins = filter;
    pins.pinnedOnly = true;
    const auto onlyPin = log.Search(pins);
    Require(onlyPin.page == 0 && onlyPin.count == 1 && onlyPin.rows.front().record->id == oldest,
        "pin filter rebuilds matching IDs and clamps the page");
    Require(log.Search(filter).count == 10000, "clearing the pin filter restores ordinary matches");
    pins.from = 1;
    Require(!log.Search(pins).count, "date range also applies to pins");
    pins.from = 0;
    Require(log.SetPinned(oldest, false) && !log.Search(pins).count, "unpinning removes the last pin from filtered results");
    filter.page = 0;
    const auto unpinned = log.Search(filter, oldest);
    Require(unpinned.page == 199 && unpinned.rows.back().record->id == oldest, "follow an unpinned record to its original page");
    Require(last.page == 199 && log.Remove(last.rows.back().record->id) && log.Search(filter).count == 9999,
        "deleting invalidates the cached last page");
    Require(log.Append(12000, L"needle new", {}) && log.Search(filter).count == 10000, "append invalidates cached matches");
    filter.from = 11999;
    Require(log.Search(filter).rows.front().record->text == L"needle new", "date filter rebuilds match indices");
    filter.kind = dock::ClipboardKind::Image;
    Require(!log.Search(filter).count, "kind filter invalidates cache");
    std::cout << "Clipboard 10000 texts, first filtered page " << std::chrono::duration<double, std::milli>(scan).count()
        << " ms, next 199 pages " << std::chrono::duration<double, std::milli>(paging).count() << " ms total (storage only)\n";
}

void ClipboardLinkClassification() {
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Require(SUCCEEDED(initialized), "initialize clipboard link classification");
    struct ComScope { ~ComScope() { CoUninitialize(); } } com;
    FixtureDirectory fixture;
    dock::ClipboardLog log(fixture.path);
    Require(log.Open(), "open link classification fixture");
    const dock::ClipboardImage image{2, 1, {0, 0, 255, 255, 0, 255, 0, 128}};
    Require(log.Append(1, L"  https://example.com/path?q=1  ", {}) &&
        log.Append(2, L"HTTP://example.org", {}) &&
        log.Append(3, L"www.example.net/docs", {}) &&
        log.Append(4, L"mailto:user@example.com", {}) &&
        log.Append(5, L"See https://example.com for details", {}) &&
        log.Append(6, L"ordinary clipboard text", {}) &&
        log.Append(7, L"https:///missing-host", {}) &&
        log.Append(8, L"", image), "append links, regular text, and an image");

    const auto links = log.Search({L"", dock::ClipboardKind::Link});
    const auto texts = log.Search({L"", dock::ClipboardKind::Text});
    const auto images = log.Search({L"", dock::ClipboardKind::Image});
    const auto all = log.Search({});
    Require(links.count == 4 && std::all_of(links.rows.begin(), links.rows.end(), [](const auto& row) {
        return row.record->IsLink();
    }), "link filter accepts complete web, www, and email links");
    Require(texts.count == 3 && std::all_of(texts.rows.begin(), texts.rows.end(), [](const auto& row) {
        return !row.record->IsImage() && !row.record->IsLink();
    }), "text filter excludes links and images");
    Require(images.count == 1 && images.rows.front().record->IsImage(), "image filter returns only images");
    Require(all.count == 8, "all-types filter retains links, text, and images");
}

void ClipboardMatching() {
    using Clock = std::chrono::steady_clock;
    FixtureDirectory fixture;
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Require(SUCCEEDED(initialized), "initialize clipboard image storage");
    struct ComScope { ~ComScope() { CoUninitialize(); } } com;
    constexpr std::size_t fixtureCount = 500;
    SYSTEMTIME today{};
    GetLocalTime(&today);
    const auto start = dock::ClipboardDayStart(today);
    const auto tomorrow = dock::ClipboardDayStart(today, 1);
    Require(start <= dock::ClipboardNow() && dock::ClipboardNow() < tomorrow, "date preset uses local calendar boundaries");
    const auto first = start - 1000;
    const dock::ClipboardImage image{2, 1, {0, 0, 255, 255, 0, 255, 0, 128}};
    const auto sample = std::wstring(1024, L'x') + L" Searchable " + L"\r\n世界 \"quoted\" C:\\folder 😀";
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open() && log.Search({}).count == 0, "new clipboard log starts empty");
        dock::ClipboardLog duplicate(fixture.path);
        Require(!duplicate.Open(), "another writer cannot open the same log");
        Require(!log.Append(first, L" \r\n\t\u3000", {}) &&
            !log.Append(first, std::wstring(dock::clipboardTextLimit + 1, L'x'), {}), "reject blank and oversized text");
        Require(!log.Append(first, L"", {2, 1, {0}}) && !dock::ValidClipboardImageSize(0xffffffff, 2),
            "malformed and oversized images are rejected");
        // Exercise real text and PNG appends, but import the remaining text in one transaction.
        // Hundreds of individual disk flushes can exhaust the CI timeout before the benchmark starts.
        Require(log.Append(first, sample + L" #0", {}), "append benchmark text");
        std::ofstream history(fixture.path / L"history.jsonl", std::ios::binary);
        const auto text = std::string(1024, 'x') + R"( Searchable \u000d\u000a世界 \"quoted\" C:\\folder 😀 #)";
        for (std::size_t index = 1; index < fixtureCount; ++index) {
            const auto stamp = index < fixtureCount / 2 ? first + index : start + index;
            if (index % 10 == 9) Require(log.Append(stamp, {}, image), "append benchmark image");
            else WriteNumberedLegacyText(history, index, stamp, text);
        }
        history.close();
        Require(history.good(), "write benchmark text fixture");
    }
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open() && std::filesystem::file_size(fixture.path / L"history.jsonl") == 0,
            "import the complete benchmark fixture before timing");
    }
    const auto ready = [](const dock::ClipboardLogWorker& worker, std::uint64_t revision, auto deadline) {
        do {
            auto snapshot = worker.Read();
            if (snapshot.revision == revision && snapshot.state == dock::ClipboardLogWorker::State::Ready) return snapshot.page;
            if (snapshot.state == dock::ClipboardLogWorker::State::Unavailable) break;
            Sleep(1);
        } while (Clock::now() < deadline);
        throw std::runtime_error("clipboard background query exceeded the 1 second budget or failed");
    };
    {
        std::ofstream interrupted(fixture.path / L"history.jsonl", std::ios::binary | std::ios::app);
        interrupted << "{\"interrupted\":";
    }
    {
        const auto before = Clock::now();
        dock::ClipboardLogWorker worker(nullptr, fixture.path);
        const auto page = ready(worker, worker.Search(dock::ClipboardFilter{}), before + std::chrono::seconds(1));
        const auto initial = Clock::now() - before;
        Require(initial < std::chrono::seconds(1) && page.count == fixtureCount && page.rows.size() == dock::clipboardPageSize &&
            page.rows.front().thumbnail, "cold replay plus first mixed page in under one second");
        const auto filteredAt = Clock::now();
        const dock::ClipboardFilter terms{L"  世界\u3000SEARCHABLE\t", dock::ClipboardKind::Text, first, start, 4};
        const auto filtered = ready(worker, worker.Search(terms), filteredAt + std::chrono::seconds(1));
        const auto search = Clock::now() - filteredAt;
        Require(search < std::chrono::seconds(1) && filtered.count == 225 && filtered.rows.size() == 25 &&
            filtered.rows.back().record->text == sample + L" #0" && filtered.rows.back().preview.find(L"Searchable") != std::wstring::npos,
            "type, date and full text query retrieves the oldest record from the last page in under one second");
        const auto pinnedId = filtered.rows.back().record->id;
        auto firstPage = terms;
        firstPage.page = 0;
        worker.SetPinned(pinnedId, true);
        const auto pinned = ready(worker, worker.Search(firstPage), Clock::now() + std::chrono::seconds(1));
        Require(pinned.count == 225 && pinned.rows.front().record->id == pinnedId && pinned.rows.front().record->pinned,
            "background pin updates persist and move the selected record to the first page");
        worker.SetPinned(pinnedId, false);
        const auto unpinned = ready(worker, worker.Search(firstPage), Clock::now() + std::chrono::seconds(1));
        Require(unpinned.rows.front().record->id != pinnedId &&
            std::none_of(unpinned.rows.begin(), unpinned.rows.end(), [&](const auto& row) { return row.record->pinned; }),
            "background unpin restores recent ordering without changing search results");
        const auto imagesAt = Clock::now();
        const auto images = ready(worker, worker.Search(dock::ClipboardFilter{L"图片 2×1", dock::ClipboardKind::Image, start, tomorrow}),
            imagesAt + std::chrono::seconds(1));
        const auto imageSearch = Clock::now() - imagesAt;
        Require(imageSearch < std::chrono::seconds(1) && images.count == 25 && images.rows.front().thumbnail,
            "image search and thumbnails complete in under one second");
        std::cout << "Clipboard 500 records (450 multi-line Unicode texts, 50 PNGs): open+first page "
            << std::chrono::duration<double, std::milli>(initial).count() << " ms, text+date+type query "
            << std::chrono::duration<double, std::milli>(search).count() << " ms, image+date query "
            << std::chrono::duration<double, std::milli>(imageSearch).count() << " ms\n";
    }
    ClipboardPanelBenchmark(fixture.path, today, sample);
    std::string deletedImage, deletedText, pinnedImage, pinnedText;
    std::size_t matchingZeroCount = 0;
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open(), "reopen persisted history");
        const auto images = log.Search({L"", dock::ClipboardKind::Image});
        const auto& record = *images.rows.front().record;
        const auto restored = dock::ClipboardLog::ReadImage(fixture.path, record);
        Require(restored && restored->pixels == image.pixels, "original pixels and transparency survive restart");
        deletedImage = record.id;
        pinnedImage = images.rows[1].record->id;
        pinnedText = log.Search({L"#1", dock::ClipboardKind::Text}).rows.front().record->id;
        Require(log.SetPinned(pinnedImage, true) && log.SetPinned(pinnedText, true), "pin image and text entries");
        auto pinned = log.Search({});
        Require(pinned.rows[0].record->id == pinnedImage && pinned.rows[1].record->id == pinnedText &&
            pinned.rows[0].record->pinned && pinned.rows[1].record->pinned,
            "pinned entries sort ahead of recent history while keeping recency order");
        Require(log.SetPinned(pinnedText, false) && !log.Search({}).rows[1].record->pinned &&
            log.SetPinned(pinnedText, true), "unpinning returns an entry to the recent-history order");
        const auto matchingZero = log.Search({L"#0", dock::ClipboardKind::Text});
        deletedText = matchingZero.rows.front().record->id;
        matchingZeroCount = matchingZero.count;
        Require(log.Remove(deletedImage) && log.Remove(deletedText), "delete persisted image and text");
    }
    dock::ClipboardLog reopened(fixture.path);
    const bool reopenedOk = reopened.Open();
    const auto reopenedCount = reopened.Search({}).count;
    const auto reopenedZeroCount = reopened.Search({L"#0", dock::ClipboardKind::Text}).count;
    Require(reopenedOk && reopenedCount == 498 && reopenedZeroCount + 1 == matchingZeroCount,
        "deleted entries stay absent after restart and reduce matching search results");
    const auto persistedPins = reopened.Search({});
    Require(persistedPins.rows.size() >= 2 && persistedPins.rows[0].record->id == pinnedImage &&
        persistedPins.rows[1].record->id == pinnedText && persistedPins.rows[0].record->pinned &&
        persistedPins.rows[1].record->pinned, "pin state persists for image and text entries after restart");
    std::ifstream persisted(fixture.path / L"history.jsonl", std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(persisted), {}};
    Require(bytes.find(deletedText) == bytes.npos && bytes.find(deletedImage) == bytes.npos &&
        !std::filesystem::exists(fixture.path / L"images" / (deletedImage + ".png")) &&
        !std::filesystem::exists(fixture.path / L"images" / (deletedImage + ".thumb.png")), "delete removes the text and image payloads from disk");
}

class ClipboardTestDesktop {
public:
    ClipboardTestDesktop() {
        originalDesktop_ = GetThreadDesktop(GetCurrentThreadId());
        originalStation_ = GetProcessWindowStation();
        station_ = CreateWindowStationW(nullptr, 0, WINSTA_ALL_ACCESS, nullptr);
        if (!originalDesktop_ || !originalStation_ || !station_ || !SetProcessWindowStation(station_)) return;
        desktop_ = CreateDesktopW(L"NuvioClipboardTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
        if (desktop_ && SetThreadDesktop(desktop_)) {
            owner = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, nullptr, nullptr);
        }
    }
    ~ClipboardTestDesktop() {
        if (owner) DestroyWindow(owner);
        if (desktop_) {
            SetThreadDesktop(originalDesktop_);
            CloseDesktop(desktop_);
        }
        if (station_) {
            SetProcessWindowStation(originalStation_);
            CloseWindowStation(station_);
        }
    }
    ClipboardTestDesktop(const ClipboardTestDesktop&) = delete;
    ClipboardTestDesktop& operator=(const ClipboardTestDesktop&) = delete;
    HWND owner = nullptr;
private:
    HWINSTA originalStation_ = nullptr, station_ = nullptr;
    HDESK originalDesktop_ = nullptr, desktop_ = nullptr;
};

void ClipboardPanelBenchmark(const std::filesystem::path& directory, const SYSTEMTIME& today, const std::wstring& sample) {
    using Clock = std::chrono::steady_clock;
    const ClipboardTestDesktop desktop;
    if (!desktop.owner) {
        std::cout << "Clipboard panel benchmark skipped: isolated window station unavailable\n";
        return;
    }
    dock::QuickSearch search(desktop.owner, {});
    const auto opened = Clock::now();
    search.SetClipboardHistory(true, directory);
    Require(search.ClipboardListening(), "listen to clipboard updates on the isolated window station");
    search.ToggleClipboard();
    HWND panel = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM result) -> BOOL {
        wchar_t type[64]{};
        GetClassNameW(window, type, static_cast<int>(std::size(type)));
        if (std::wstring_view(type) != L"WinDock.QuickSearch") return TRUE;
        *reinterpret_cast<HWND*>(result) = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&panel));
    Require(panel != nullptr, "open the standalone clipboard panel");
    const auto checkPanelPosition = [&](dock::ClipboardPosition position) {
        search.SetClipboardPosition(position);
        RECT bounds{};
        Require(GetWindowRect(panel, &bounds) != FALSE, "read the clipboard panel bounds");
        MONITORINFO monitor{sizeof(monitor)};
        Require(GetMonitorInfoW(MonitorFromWindow(panel, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE,
            "read the clipboard panel work area");
        const int width = bounds.right - bounds.left;
        const int height = bounds.bottom - bounds.top;
        const bool center = position == dock::ClipboardPosition::Center;
        Require(center ? width > height : height > width, "clipboard panel orientation follows its selected position");
        const int margin = MulDiv(8, static_cast<int>(GetDpiForWindow(panel)), 96);
        if (!center) {
            const int available = monitor.rcWork.bottom - monitor.rcWork.top - 2 * margin;
            Require(height >= std::min(available, width * 3 / 2) && height <= available,
                "corner panels stay tall even before search results arrive, within the work area");
        }
        const auto aligned = [](int actual, int expected) { return std::abs(actual - expected) <= 2; };
        if (position == dock::ClipboardPosition::TopLeft) {
            Require(aligned(bounds.left, monitor.rcWork.left + margin) && aligned(bounds.top, monitor.rcWork.top + margin),
                "clipboard panel aligns with the top-left work-area corner");
        } else if (position == dock::ClipboardPosition::TopRight) {
            Require(aligned(bounds.right, monitor.rcWork.right - margin) && aligned(bounds.top, monitor.rcWork.top + margin),
                "clipboard panel aligns with the top-right work-area corner");
        } else if (position == dock::ClipboardPosition::BottomLeft) {
            Require(aligned(bounds.left, monitor.rcWork.left + margin) && aligned(bounds.bottom, monitor.rcWork.bottom - margin),
                "clipboard panel aligns with the bottom-left work-area corner");
        } else if (position == dock::ClipboardPosition::BottomRight) {
            Require(aligned(bounds.right, monitor.rcWork.right - margin) && aligned(bounds.bottom, monitor.rcWork.bottom - margin),
                "clipboard panel aligns with the bottom-right work-area corner");
        } else {
            const int panelCenterX = (bounds.left + bounds.right) / 2;
            const int panelCenterY = (bounds.top + bounds.bottom) / 2;
            const int workCenterX = (monitor.rcWork.left + monitor.rcWork.right) / 2;
            const int workCenterY = (monitor.rcWork.top + monitor.rcWork.bottom) / 2;
            Require(aligned(panelCenterX, workCenterX) && aligned(panelCenterY, workCenterY),
                "clipboard panel centers in the work area");
        }
    };
    checkPanelPosition(dock::ClipboardPosition::BottomRight);
    checkPanelPosition(dock::ClipboardPosition::TopLeft);
    checkPanelPosition(dock::ClipboardPosition::TopRight);
    checkPanelPosition(dock::ClipboardPosition::BottomLeft);
    checkPanelPosition(dock::ClipboardPosition::Center);
    checkPanelPosition(dock::ClipboardPosition::BottomRight);
    SetWindowPos(panel, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    const auto shown = [](HWND window) { return (GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0; };
    Require(shown(panel), "show the standalone clipboard panel");
    const auto input = GetDlgItem(panel, 101), list = GetDlgItem(panel, 102);
    const auto type = GetDlgItem(panel, 108), period = GetDlgItem(panel, 109), from = GetDlgItem(panel, 111), until = GetDlgItem(panel, 112);
    const auto select = [&](HWND control, int index) {
        SendMessageW(control, CB_SETCURSEL, index, 0);
        SendMessageW(panel, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(control), CBN_SELCHANGE), reinterpret_cast<LPARAM>(control));
    };
    const auto click = [&](int id) {
        SendMessageW(panel, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(panel, id)));
    };
    struct PaintSurface {
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bitmap = nullptr;
        HGDIOBJ previous = nullptr;
        ~PaintSurface() {
            if (previous) SelectObject(dc, previous);
            if (bitmap) DeleteObject(bitmap);
            if (dc) DeleteDC(dc);
        }
    } surface;
    const auto waitForPage = [&](Clock::time_point begin, std::size_t count, std::size_t rows) {
        const auto deadline = begin + std::chrono::seconds(1);
        while (Clock::now() < deadline && IsWindow(panel)) {
            MSG message{};
            if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.hwnd != desktop.owner || !search.HandleMessage(message.message, message.wParam)) DispatchMessageW(&message);
            } else {
                MsgWaitForMultipleObjectsEx(0, nullptr, 5, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            }
            if (reinterpret_cast<UINT_PTR>(GetPropW(panel, L"Nuvio.ClipboardResults")) != count + 1) continue;
            Require(static_cast<std::size_t>(SendMessageW(list, LB_GETCOUNT, 0, 0)) == rows, "clipboard panel displays the expected page size");
            Require(RedrawWindow(panel, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN) != FALSE && IsWindow(panel),
                "paint the clipboard panel and its rows");
            if (!surface.bitmap) {
                BITMAPINFO bitmap{};
                bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bitmap.bmiHeader.biWidth = 1024;
                bitmap.bmiHeader.biHeight = -768;
                bitmap.bmiHeader.biPlanes = 1;
                bitmap.bmiHeader.biBitCount = 32;
                void* pixels = nullptr;
                surface.bitmap = CreateDIBSection(surface.dc, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
                Require(surface.bitmap && pixels, "allocate the off-screen paint surface");
                surface.previous = SelectObject(surface.dc, surface.bitmap);
                Require(surface.previous != nullptr, "select the off-screen paint surface");
            }
            if (!rows) return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
            const COLORREF emptyPixel = RGB(199, 43, 188);
            SetPixelV(surface.dc, 7, 7, emptyPixel);
            SendMessageW(list, WM_PRINT, reinterpret_cast<WPARAM>(surface.dc), PRF_CLIENT | PRF_ERASEBKGND);
            const auto painted = GetPixel(surface.dc, 7, 7);
            Require(painted != emptyPixel && painted != CLR_INVALID, "render the result rows to the off-screen surface");
            const auto elapsed = Clock::now() - begin;
            Require(elapsed < std::chrono::seconds(1), "clipboard panel results must paint within one second");
            return std::chrono::duration<double, std::milli>(elapsed).count();
        }
        throw std::runtime_error("clipboard panel results did not arrive within one second (expected " + std::to_string(count) +
            ", window " + std::to_string(IsWindow(panel)) + ", result property " +
            std::to_string(reinterpret_cast<UINT_PTR>(GetPropW(panel, L"Nuvio.ClipboardResults"))) + ")");
    };
    const auto openMs = waitForPage(opened, 500, 50);
    RECT listBounds{};
    GetClientRect(list, &listBounds);
    const int dpi = static_cast<int>(GetDpiForWindow(panel));
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(panel, MONITOR_DEFAULTTONEAREST), &monitor);
    if (monitor.rcWork.bottom - monitor.rcWork.top >= MulDiv(720, dpi, 96)) {
        Require(listBounds.bottom >= 9 * SendMessageW(list, LB_GETITEMHEIGHT, 0, 0),
            "corner clipboard shows nine full rows when space permits");
    }
    const auto hoverRow = [&](int row) {
        RECT item{};
        Require(SendMessageW(list, LB_GETITEMRECT, row, reinterpret_cast<LPARAM>(&item)) != LB_ERR, "locate hover row");
        const auto point = MAKELPARAM(20, item.top + 5);
        const auto selection = SendMessageW(list, LB_GETCURSEL, 0, 0);
        const auto focus = GetFocus();
        SendMessageW(list, WM_MOUSEMOVE, 0, point);
        SendMessageW(list, WM_MOUSEHOVER, 0, point);
        HWND tip = nullptr;
        EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM output) -> BOOL {
            wchar_t title[32]{};
            GetWindowTextW(window, title, static_cast<int>(std::size(title)));
            if (std::wstring_view(title) != L"Preview") return TRUE;
            *reinterpret_cast<HWND*>(output) = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&tip));
        Require(tip && shown(tip) && GetWindow(tip, GW_OWNER) == panel, "hover shows an owned preview");
        Require(selection == SendMessageW(list, LB_GETCURSEL, 0, 0) && focus == GetFocus(), "hover preserves selection and focus");
        return tip;
    };
    for (const auto position : {dock::ClipboardPosition::TopLeft, dock::ClipboardPosition::TopRight,
        dock::ClipboardPosition::BottomLeft, dock::ClipboardPosition::BottomRight, dock::ClipboardPosition::Center}) {
        search.SetClipboardPosition(position);
        const auto tip = hoverRow(1);
        RECT bounds{}, popup{};
        GetWindowRect(panel, &bounds);
        GetWindowRect(tip, &popup);
        const auto& work = monitor.rcWork;
        Require(popup.left >= work.left && popup.right <= work.right && popup.top >= work.top && popup.bottom <= work.bottom,
            "hover preview stays in the same work area");
        if (position != dock::ClipboardPosition::Center && work.right - work.left >= MulDiv(720, dpi, 96)) {
            const bool onLeft = position == dock::ClipboardPosition::TopLeft || position == dock::ClipboardPosition::BottomLeft;
            Require(onLeft ? popup.left > bounds.right : popup.right < bounds.left, "preview opens inward at all four corners");
        }
        SendMessageW(list, WM_MOUSELEAVE, 0, 0);
        Require(!IsWindow(tip), "leaving the clipboard clears the floating preview");
    }
    search.SetClipboardPosition(dock::ClipboardPosition::BottomRight);
    const auto imageTip = hoverRow(0);
    SendMessageW(list, LB_SETTOPINDEX, 1, 0);
    Require(!IsWindow(imageTip), "scrolling away dismisses an image preview");
    const auto textTip = hoverRow(1);
    const auto filteredAt = Clock::now();
    SetWindowTextW(input, L"世界 SEARCHABLE");
    Require(!IsWindow(textTip), "filtering dismisses the old hover preview");
    select(type, 1);
    select(period, 3);
    Require(shown(from) && shown(until), "custom date controls appear");
    const auto setDate = [&](HWND control) {
        Require(SendMessageW(control, DTM_SETSYSTEMTIME, GDT_VALID, reinterpret_cast<LPARAM>(&today)) != FALSE,
            "set custom date");
        const auto id = static_cast<UINT_PTR>(GetDlgCtrlID(control));
        const NMDATETIMECHANGE change{{control, id, static_cast<UINT>(DTN_DATETIMECHANGE)}, GDT_VALID, today};
        SendMessageW(panel, WM_NOTIFY, id, reinterpret_cast<LPARAM>(&change));
    };
    setDate(from);
    setDate(until);
    const auto filteredMs = waitForPage(filteredAt, 225, 50);
    MSG selectNext{input, WM_KEYDOWN, VK_DOWN};
    Require(search.PreTranslate(selectNext) && SendMessageW(list, LB_GETCURSEL, 0, 0) == 1,
        "select the next clipboard entry from the search box");
    wchar_t query[32]{};
    GetWindowTextW(input, query, static_cast<int>(std::size(query)));
    Require(std::wstring_view(query) == L"世界 SEARCHABLE" && !GetDlgItem(panel, 104) && !shown(GetDlgItem(panel, 116)),
        "selecting an entry leaves the search query intact and displays no separate preview");
    wchar_t page[80]{};
    for (int number = 2; number <= 5; ++number) {
        const auto next = Clock::now();
        click(114);
        waitForPage(next, 225, number == 5 ? 25 : 50);
        GetWindowTextW(GetDlgItem(panel, 115), page, static_cast<int>(std::size(page)));
        Require(std::wstring_view(page).ends_with(std::to_wstring(number) + L" / 5"), "next opens the requested page");
    }
    SendMessageW(list, LB_SETCURSEL, 24, 0);
    MSG preview{input, WM_KEYDOWN, VK_F2};
    Require(search.PreTranslate(preview) && shown(GetDlgItem(panel, 116)), "open the full text preview with F2");
    std::wstring fullText(sample.size() + 20, L'\0');
    fullText.resize(GetWindowTextW(GetDlgItem(panel, 116), fullText.data(), static_cast<int>(fullText.size())));
    Require(fullText == sample + L" #250", "preview displays the complete original text");
    MSG selectPrevious{input, WM_KEYDOWN, VK_UP};
    Require(search.PreTranslate(selectPrevious), "move selection while the full preview is open");
    const auto previewContents = [&] {
        std::wstring value(sample.size() + 20, L'\0');
        value.resize(GetWindowTextW(GetDlgItem(panel, 116), value.data(), static_cast<int>(value.size())));
        return value;
    };
    Require(previewContents() == sample + L" #251", "the preview follows keyboard navigation");
    SendMessageW(list, LB_SETCURSEL, 24, 0);
    SendMessageW(panel, WM_COMMAND, MAKEWPARAM(102, LBN_SELCHANGE), reinterpret_cast<LPARAM>(list));
    Require(previewContents() == fullText, "the preview follows list selection notifications");
    const auto imageAt = Clock::now();
    SetWindowTextW(input, L"图片 2×1");
    select(type, 2);
    const auto imageMs = waitForPage(imageAt, 25, 25);
    const auto sequence = GetClipboardSequenceNumber();
    const auto view = GetDlgItem(panel, 119);
    click(119);
    wchar_t buttonText[32]{};
    GetWindowTextW(view, buttonText, static_cast<int>(std::size(buttonText)));
    Require(std::wstring_view(buttonText) == L"Collapse" && !shown(GetDlgItem(panel, 116)), "preview an image without a text field");
    Require(search.PreTranslate(preview) && GetClipboardSequenceNumber() == sequence, "F2 closes image preview without copying the image");
    Require(!shown(GetDlgItem(panel, 114)) && !shown(GetDlgItem(panel, 115)), "single-page results hide the pager");
    RemovePropW(panel, L"Nuvio.ClipboardResults");
    click(120);
    waitForPage(Clock::now(), 25, 25);
    const auto pins = GetDlgItem(panel, 118);
    SendMessageW(pins, BM_CLICK, 0, 0);
    waitForPage(Clock::now(), 1, 1);
    Require(SendMessageW(pins, BM_GETCHECK, 0, 0) == BST_CHECKED, "pinned only combines with keyword, type and date");
    click(119);
    click(120);
    waitForPage(Clock::now(), 0, 0);
    Require(!shown(view) && !shown(GetDlgItem(panel, 120)) && !shown(GetDlgItem(panel, 121)), "unpinning the last match hides all selection actions");
    SendMessageW(pins, BM_CLICK, 0, 0);
    waitForPage(Clock::now(), 25, 25);
    const auto clearedAt = Clock::now();
    SetWindowTextW(input, L"");
    waitForPage(clearedAt, 25, 25);
    const auto resetAt = Clock::now();
    SendMessageW(pins, BM_CLICK, 0, 0);
    click(110);
    const auto resetMs = waitForPage(resetAt, 500, 50);
    Require(!shown(from) && !shown(until) && SendMessageW(pins, BM_GETCHECK, 0, 0) == BST_UNCHECKED,
        "reset clears date, type, keyword and pin filters");
    const auto printControl = [&](HWND control) {
        RECT bounds{};
        GetClientRect(control, &bounds);
        FillRect(surface.dc, &bounds, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        SendMessageW(control, WM_PRINT, reinterpret_cast<WPARAM>(surface.dc), PRF_CLIENT | PRF_ERASEBKGND);
        return bounds;
    };
    const auto reset = GetDlgItem(panel, 110);
    const auto previous = GetDlgItem(panel, 113);
    Require(!IsWindowEnabled(previous) && IsWindowEnabled(GetDlgItem(panel, 114)), "pager exposes its enabled states");
    const auto verifyTheme = [&](dock::SearchTheme theme) {
        search.SetPresentation(dock::minSearchWidth, theme);
        const auto field = printControl(type);
        const COLORREF fieldFill = GetPixel(surface.dc, field.right / 2, field.bottom / 2);
        const auto button = printControl(reset);
        Require(field.bottom == button.bottom && field.bottom > 0, "filters and buttons align at minimum panel width");
        const COLORREF buttonFill = GetPixel(surface.dc, 8, button.bottom / 2);
        Require(fieldFill != CLR_INVALID && buttonFill != CLR_INVALID, "draw the filter and reset button to the test surface");
        COMBOBOXINFO info{sizeof(info)};
        Require(GetComboBoxInfo(type, &info) && info.hwndList, "use the native keyboard-accessible filter popup");
        SendMessageW(type, CB_SHOWDROPDOWN, TRUE, 0);
        Require(SendMessageW(type, CB_GETDROPPEDSTATE, 0, 0) != 0, "open the filter popup");
        const auto popup = printControl(info.hwndList);
        const int rowHeight = static_cast<int>(SendMessageW(type, CB_GETITEMHEIGHT, 0, 0));
        Require(popup.bottom >= rowHeight * 3, "all filter options fit in the popup");
        const COLORREF selected = GetPixel(surface.dc, popup.right / 2, rowHeight / 2);
        const COLORREF unselected = GetPixel(surface.dc, popup.right / 2, rowHeight + rowHeight / 2);
        Require(selected != unselected, "draw a distinct selected filter option");
        bool labelPainted = false;
        for (int row = rowHeight + rowHeight / 4; row < rowHeight * 7 / 4 && !labelPainted; ++row) {
            for (int column = popup.right / 20; column < popup.right / 3; ++column) {
                if (GetPixel(surface.dc, column, row) != unselected) {
                    labelPainted = true;
                    break;
                }
            }
        }
        Require(labelPainted, "draw the native list option label");
        SendMessageW(type, CB_SHOWDROPDOWN, FALSE, 0);
        return std::array{fieldFill, buttonFill, selected, unselected};
    };
    const auto light = verifyTheme(dock::SearchTheme::Light);
    const auto dark = verifyTheme(dock::SearchTheme::Dark);
    HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) && !(contrast.dwFlags & HCF_HIGHCONTRASTON)) {
        for (std::size_t index = 0; index < light.size(); ++index)
            Require(light[index] != dark[index], "apply theme colors to filters, buttons and popup options");
    }
    select(type, 1);
    waitForPage(Clock::now(), 450, 50);
    click(114);
    waitForPage(Clock::now(), 450, 50);
    SendMessageW(list, LB_SETCURSEL, 24, 0);
    Require(search.PreTranslate(preview) && shown(GetDlgItem(panel, 116)), "preview a text on the second page");
    const auto expected = previewContents();
    const auto togglePin = [&](wchar_t key) {
        // The English menu accepts P for Pin and U for Unpin on the isolated desktop.
        RemovePropW(panel, L"Nuvio.ClipboardResults");
        PostMessageW(panel, WM_CHAR, key, 0);
        const auto timer = SetTimer(panel, 900, 1000, [](HWND, UINT, UINT_PTR, DWORD) { EndMenu(); });
        SendMessageW(panel, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(list), -1);
        KillTimer(panel, timer);
        waitForPage(Clock::now(), 450, 50);
        GetWindowTextW(GetDlgItem(panel, 115), page, static_cast<int>(std::size(page)));
    };
    togglePin(L'P');
    Require(std::wstring_view(page).ends_with(L"1 / 9") && SendMessageW(list, LB_GETCURSEL, 0, 0) == 0 &&
        previewContents() == expected, "pinning moves the selected entry and its preview to the first page");
    togglePin(L'U');
    Require(std::wstring_view(page).ends_with(L"2 / 9") && SendMessageW(list, LB_GETCURSEL, 0, 0) == 24 &&
        previewContents() == expected, "unpinning restores both selection and preview on the original page");
    click(121);
    GetWindowTextW(GetDlgItem(panel, 121), buttonText, static_cast<int>(std::size(buttonText)));
    Require(IsWindow(panel) && std::wstring_view(buttonText) == L"Copied" && GetClipboardSequenceNumber() != sequence,
        "the copy button acknowledges success and keeps history open");
    Require(search.PreTranslate(selectNext), "change selection after copying");
    GetWindowTextW(GetDlgItem(panel, 121), buttonText, static_cast<int>(std::size(buttonText)));
    Require(std::wstring_view(buttonText) == L"Copy" && search.PreTranslate(selectPrevious), "clear feedback when selection changes");
    MSG enter{input, WM_KEYDOWN, VK_RETURN};
    Require(!expected.empty() && search.PreTranslate(enter) && OpenClipboard(desktop.owner), "copy the selected entry with Enter");
    const auto text = GetClipboardData(CF_UNICODETEXT);
    const auto copied = static_cast<const wchar_t*>(GlobalLock(text));
    const bool same = copied && expected == copied;
    if (copied) GlobalUnlock(text);
    CloseClipboard();
    Require(same, "Enter copies the complete preview to the isolated clipboard");
    std::cout << "Clipboard panel 500 records, through forced paint: open " << openMs << " ms, text+type+date " << filteredMs
        << " ms, image+date " << imageMs << " ms, reset " << resetMs << " ms\n";
}

void ClipboardImageRoundTrip() {
    const ClipboardTestDesktop desktop;
    if (!desktop.owner) {
        std::cout << "Clipboard format test skipped: isolated window station unavailable\n";
        return;
    }
    Require(OpenClipboard(desktop.owner) != FALSE, "open isolated clipboard");
    struct CloseScope {
        bool open = true;
        ~CloseScope() { if (open) CloseClipboard(); }
    } clipboard;
    const BYTE rows[]{255, 0, 0, 255, 255, 255, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0};
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = 2;
    header.biHeight = 2;
    header.biPlanes = 1;
    header.biBitCount = 24;
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(header) + sizeof(rows));
    Require(memory != nullptr, "allocate packed DIB");
    auto* data = static_cast<BYTE*>(GlobalLock(memory));
    Require(data != nullptr, "lock DIB handle");
    std::memcpy(data, &header, sizeof(header));
    std::memcpy(data + sizeof(header), rows, sizeof(rows));
    GlobalUnlock(memory);
    Require(EmptyClipboard() && SetClipboardData(CF_DIB, memory), "publish a 24-bit DIB");
    const auto captured = dock::ReadClipboardImage();
    const std::vector<BYTE> expected{0, 0, 255, 255, 0, 255, 0, 255, 255, 0, 0, 255, 255, 255, 255, 255};
    Require(captured && captured->width == 2 && captured->height == 2 && captured->pixels == expected,
        "padded bottom-up bitmaps normalize to top-down BGRA");
    auto transparent = *captured;
    transparent.pixels[3] = 120;
    Require(dock::WriteClipboardImage(transparent), "restore image as a Windows bitmap");
    CloseClipboard();
    clipboard.open = OpenClipboard(desktop.owner) != FALSE;
    Require(clipboard.open, "reopen clipboard after Windows converts image formats");
    const auto restored = dock::ReadClipboardImage();
    Require(restored && restored->width == 2 && restored->height == 2 && restored->pixels == transparent.pixels,
        "restored DIBV5 preserves color, orientation and alpha");
    Require(GetClipboardData(CF_BITMAP) != nullptr, "Windows can supply a bitmap to apps requesting CF_BITMAP");

    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader = header;
    void* bitmapPixels = nullptr;
    const HBITMAP bitmap = CreateDIBSection(nullptr, &bitmapInfo, DIB_RGB_COLORS, &bitmapPixels, nullptr, 0);
    Require(bitmap && bitmapPixels, "allocate native Windows bitmap");
    std::memcpy(bitmapPixels, rows, sizeof(rows));
    if (!EmptyClipboard() || !SetClipboardData(CF_BITMAP, bitmap)) {
        DeleteObject(bitmap);
        Require(false, "publish native Windows bitmap");
    }
    CloseClipboard();
    clipboard.open = OpenClipboard(desktop.owner) != FALSE;
    Require(clipboard.open, "reopen after publishing native Windows bitmap");
    const auto fromBitmap = dock::ReadClipboardImage();
    Require(fromBitmap && fromBitmap->width == 2 && fromBitmap->height == 2 && fromBitmap->pixels == expected,
        "clipboard also captures apps that publish only CF_BITMAP");
    BITMAPINFOHEADER bitfields{};
    bitfields.biSize = sizeof(bitfields);
    bitfields.biWidth = 2;
    bitfields.biHeight = 1;
    bitfields.biPlanes = 1;
    bitfields.biBitCount = 32;
    bitfields.biCompression = BI_BITFIELDS;
    const DWORD masks[]{0x00ff0000, 0x0000ff00, 0x000000ff};
    const DWORD pixels[]{0x00ff0000, 0x0000ff00};
    const HGLOBAL packed = GlobalAlloc(GMEM_MOVEABLE, sizeof(bitfields) + sizeof(masks) + sizeof(pixels));
    Require(packed != nullptr, "allocate a bitfield DIB with external channel masks");
    data = static_cast<BYTE*>(GlobalLock(packed));
    Require(data != nullptr, "lock a bitfield DIB");
    std::memcpy(data, &bitfields, sizeof(bitfields));
    std::memcpy(data + sizeof(bitfields), masks, sizeof(masks));
    std::memcpy(data + sizeof(bitfields) + sizeof(masks), pixels, sizeof(pixels));
    GlobalUnlock(packed);
    Require(EmptyClipboard() && SetClipboardData(CF_DIB, packed), "publish a 32-bit RGB bitfield DIB");
    const auto masked = dock::ReadClipboardImage();
    Require(masked && masked->width == 2 && masked->height == 1 &&
        masked->pixels == std::vector<BYTE>({0, 0, 255, 255, 0, 255, 0, 255}),
        "external channel masks are excluded from pixel data and map to BGRA correctly");
    BITMAPV5HEADER extended{};
    extended.bV5Size = sizeof(extended);
    extended.bV5Width = extended.bV5Height = 1;
    extended.bV5Planes = 1;
    extended.bV5BitCount = 32;
    extended.bV5Compression = BI_BITFIELDS;
    extended.bV5SizeImage = sizeof(DWORD);
    extended.bV5RedMask = 0x00ff0000;
    extended.bV5GreenMask = 0x0000ff00;
    extended.bV5BlueMask = 0x000000ff;
    extended.bV5CSType = LCS_sRGB;
    const DWORD duplicateMasks[]{extended.bV5RedMask, extended.bV5GreenMask, extended.bV5BlueMask};
    const DWORD red = 0x00ff0000;
    const HGLOBAL extendedDib = GlobalAlloc(GMEM_MOVEABLE, sizeof(extended) + sizeof(duplicateMasks) + sizeof(red));
    Require(extendedDib != nullptr, "allocate an extended clipboard DIB");
    data = static_cast<BYTE*>(GlobalLock(extendedDib));
    Require(data != nullptr, "lock the extended clipboard DIB");
    std::memcpy(data, &extended, sizeof(extended));
    std::memcpy(data + sizeof(extended), duplicateMasks, sizeof(duplicateMasks));
    std::memcpy(data + sizeof(extended) + sizeof(duplicateMasks), &red, sizeof(red));
    GlobalUnlock(extendedDib);
    Require(EmptyClipboard() && SetClipboardData(CF_DIBV5, extendedDib), "publish an extended DIB with its compatibility masks");
    const auto extendedImage = dock::ReadClipboardImage();
    Require(extendedImage && extendedImage->pixels == std::vector<BYTE>({0, 0, 255, 255}),
        "extended DIB compatibility masks do not shift its pixels");
}
void ClipboardLargeImage() {
    using Clock = std::chrono::steady_clock;
    const ClipboardTestDesktop desktop;
    if (!desktop.owner) return;
    FixtureDirectory fixture;
    dock::ClipboardLogWorker worker(nullptr, fixture.path);
    dock::ClipboardImage image{3840, 2160, {}};
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height * 4, 0x77);
    image.pixels.front() = 0x90;
    image.pixels.back() = 0x81;
    Require(OpenClipboard(desktop.owner) && dock::WriteClipboardImage(image) && CloseClipboard(), "publish 4K test image");
    const auto start = Clock::now();
    Require(OpenClipboard(desktop.owner) != FALSE, "open source clipboard");
    auto source = dock::SnapshotClipboardImage();
    Require(CloseClipboard() && source.Bytes(), "own 4K clipboard bytes before releasing the clipboard");
    source.png = {1, 2, 3}; // A broken preferred format must fall back to the DIB.
    Require(worker.Record({}, std::move(source)) && worker.Record(L"later", {}), "queue image followed by text");
    const auto queued = Clock::now();
    const auto revision = worker.Search(dock::ClipboardFilter{});
    const auto deadline = start + std::chrono::seconds(8);
    dock::ClipboardLogWorker::Snapshot snapshot;
    do {
        snapshot = worker.Read();
        if (snapshot.revision == revision && snapshot.page.count == 2) break;
        Sleep(1);
    } while (Clock::now() < deadline);
    Require(snapshot.page.count == 2 && snapshot.page.rows.front().record->text == L"later", "text and image persist in capture order");
    const auto entry = snapshot.page.rows.back().record;
    const auto sequence = GetClipboardSequenceNumber();
    worker.Preview(entry);
    std::optional<dock::ClipboardLogWorker::PreviewResult> preview;
    while (Clock::now() < deadline && !(preview = worker.TakePreview())) Sleep(1);
    Require(preview && preview->id == entry->id && preview->image && preview->image->width == 1024 && preview->image->height == 576 &&
        GetClipboardSequenceNumber() == sequence && !worker.TakeRestore(), "4K preview is downscaled without writing the clipboard or scheduling a restore");
    worker.Restore(entry, 1);
    worker.Restore(entry, 2);
    std::optional<dock::ClipboardLogWorker::RestoreResult> result;
    while (Clock::now() < deadline && !(result = worker.TakeRestore())) Sleep(1);
    Require(result && result->token == 2 && result->dib, "only the latest restore is returned");
    Require(OpenClipboard(desktop.owner) && dock::PublishClipboardDib(std::move(result->dib)) && CloseClipboard(), "publish prepared image");
    Require(OpenClipboard(desktop.owner) != FALSE, "reopen restored bitmap");
    auto restored = dock::ReadClipboardImage();
    Require(CloseClipboard() && restored && restored->width == image.width && restored->height == image.height && restored->pixels == image.pixels,
        "4K pixels including alpha survive background storage and restore");
    std::cout << "4K DIB clipboard snapshot and enqueue " << std::chrono::duration<double, std::milli>(queued - start).count() << " ms\n";
}

void Hotkeys() {
    Require(dock::ValidSearchHotkey(MOD_CONTROL | MOD_ALT, VK_SPACE), "default hotkey");
    Require(dock::ValidSearchHotkey(0, VK_F4), "single F4 hotkey");
    Require(dock::ValidSearchHotkey(MOD_WIN | MOD_SHIFT, 'K'), "Win modifier supported");
    Require(!dock::ValidSearchHotkey(0, 'A'), "unmodified text keys rejected");
    Require(!dock::ValidSearchHotkey(0, VK_F12), "debugger-reserved F12 rejected");
    Require(!dock::ValidSearchHotkey(MOD_CONTROL, VK_CONTROL), "modifier-only binding rejected");
    Require(!dock::ValidSearchHotkey(0xffff, VK_F4), "invalid modifier bits rejected");
    Require(dock::SearchHotkeyName(MOD_CONTROL | MOD_ALT, VK_SPACE) == L"Ctrl + Alt + Space", "hotkey display");
    const HWND owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, nullptr, nullptr);
    Require(owner != nullptr, "create a message-only hotkey test window");
    struct WindowScope {
        HWND window;
        ~WindowScope() { DestroyWindow(window); }
    } window{owner};
    constexpr dock::Hotkey dockKeys{MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F9};
    constexpr dock::Hotkey searchKeys{MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F10, true};
    dock::GlobalHotkey dockHotkey(0x5750), searchHotkey(0x5752);
    Require(dockHotkey.Configure(owner, true, dockKeys) && dockHotkey.ShouldTrigger(100),
        "hotkeys trigger on one press by default");
    Require(searchHotkey.Configure(owner, true, searchKeys), "register a distinct search hotkey");
    Require(!searchHotkey.Configure(owner, true, dockKeys) && searchHotkey.Uses(searchKeys),
        "a conflicting replacement preserves the existing registration");

    auto dockDoubleTap = dockKeys;
    dockDoubleTap.doubleTap = true;
    Require(dockHotkey.Configure(owner, true, dockDoubleTap), "change trigger mode on a registered hotkey");
    const DWORD interval = GetDoubleClickTime();
    Require(!dockHotkey.ShouldTrigger(100) && !searchHotkey.ShouldTrigger(100), "first presses wait for a pair");
    Require(dockHotkey.ShouldTrigger(100 + interval) && searchHotkey.ShouldTrigger(100 + interval),
        "each shortcut counts its own pair within the system interval");
    Require(!dockHotkey.ShouldTrigger(101 + interval) && !dockHotkey.ShouldTrigger(102 + 2 * interval),
        "a completed pair is consumed and a late second press starts another pair");
    Require(dockHotkey.ShouldTrigger(103 + 2 * interval), "a late press can pair with the next press");
    Require(!dockHotkey.ShouldTrigger(104 + 2 * interval) && dockHotkey.Configure(owner, true, dockKeys) &&
        dockHotkey.Configure(owner, true, dockDoubleTap) && !dockHotkey.ShouldTrigger(105 + 2 * interval),
        "changing the trigger mode clears a pending press");
    Require(dockHotkey.Configure(owner, false, dockKeys) && !dockHotkey.Registered() &&
        searchHotkey.Configure(owner, true, dockKeys), "disabling a shortcut releases its registration");
}
void Benchmark(std::size_t count) {
    std::vector<dock::LaunchEntry> entries;
    for (std::size_t i = 0; i < count; ++i) {
        const auto name = L"Application " + std::to_wstring(i);
        const auto path = L"C:\\Apps\\app" + std::to_wstring(i) + L".exe";
        entries.push_back(Entry(name.c_str(), path.c_str()));
    }
    const auto index = dock::BuildSearchIndex(std::move(entries));
    std::vector<double> times;
    for (int iteration = 0; iteration < 300; ++iteration) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = dock::MatchApplications(index, iteration % 3 == 0 ? L"app" : iteration % 3 == 1 ? L"application 49" : L"no-match");
        const auto stop = std::chrono::steady_clock::now();
        Require(result.size() <= 100, "large catalogs return a bounded result set");
        times.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::sort(times.begin(), times.end());
    std::cout << count << " entries: match P50=" << times[times.size() / 2] << "ms P95=" << times[times.size() * 95 / 100]
        << "ms max=" << times.back() << "ms (matching only)\n";
}
}
int wmain(int argc, wchar_t** argv) {
    try {
        const std::wstring_view suite = argc > 1 ? argv[1] : L"";
        if (argc > 2 || (argc == 2 && suite != L"--search" && suite != L"--storage")) {
            throw std::runtime_error("Usage: dock_quick_search_tests [--search|--storage]");
        }
        if (suite.empty() || suite == L"--search") {
            ClipboardImageRoundTrip();
            ClipboardLargeImage();
            Matching();
            ClipboardMatching();
            Hotkeys();
            Benchmark(500);
            Benchmark(5000);
            std::stop_source stopped;
            stopped.request_stop();
            Require(dock::DiscoverSearchApplications(stopped.get_token()).empty(), "application discovery honors cancellation");
        }
        if (suite.empty() || suite == L"--storage") {
            ClipboardPagination();
            ClipboardMigration();
            ClipboardCleanup();
            ClipboardLinkClassification();
        }
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
