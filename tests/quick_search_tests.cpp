#include "quick_search_model.hpp"
#include "clipboard_image.hpp"
#include "clipboard_history.hpp"
#include "quick_search.hpp"
#include <commctrl.h>
#include <objbase.h>
#include <algorithm>
#include <chrono>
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

void ClipboardPagination() {
    using Clock = std::chrono::steady_clock;
    FixtureDirectory fixture;
    std::filesystem::create_directories(fixture.path);
    {
        std::ofstream history(fixture.path / L"history.jsonl", std::ios::binary);
        for (int index = 0; index < 10000; ++index) {
            const auto number = std::to_string(index);
            history << "{\"id\":\"" << std::string(36 - number.size(), '0') << number << "\",\"time\":" << number
                << ",\"text\":\"" << std::string(256, 'x') << " needle " << number << "\"}\n";
        }
    }
    dock::ClipboardLog log(fixture.path);
    Require(log.Open(), "open large pagination fixture");
    dock::ClipboardFilter filter{L"needle", dock::ClipboardKind::Text};
    auto begin = Clock::now();
    Require(log.Search(filter).count == 10000, "initial search matches every record");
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
        for (std::size_t index = 0; index < fixtureCount; ++index) {
            const auto stamp = index < fixtureCount / 2 ? first + index : start + index;
            const bool isImage = index % 10 == 9;
            Require(log.Append(stamp, isImage ? L"" : sample + L" #" + std::to_wstring(index), isImage ? image : dock::ClipboardImage{}),
                "append benchmark log record");
        }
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
    std::string deletedImage, deletedText;
    {
        dock::ClipboardLog log(fixture.path);
        Require(log.Open(), "reopen persisted history");
        const auto images = log.Search({L"", dock::ClipboardKind::Image});
        const auto& record = *images.rows.front().record;
        const auto restored = dock::ClipboardLog::ReadImage(fixture.path, record);
        Require(restored && restored->pixels == image.pixels, "original pixels and transparency survive restart");
        deletedImage = record.id;
        deletedText = log.Search({L"#0", dock::ClipboardKind::Text}).rows.front().record->id;
        Require(log.Remove(deletedImage) && log.Remove(deletedText), "delete persisted image and text");
    }
    dock::ClipboardLog reopened(fixture.path);
    Require(reopened.Open() && reopened.Search({}).count == 498 && reopened.Search({L"#0"}).count == 0,
        "deleted entries stay absent after restart");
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
    const auto filteredAt = Clock::now();
    SetWindowTextW(input, L"世界 SEARCHABLE");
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
    const auto imageAt = Clock::now();
    SetWindowTextW(input, L"图片 2×1");
    select(type, 2);
    const auto imageMs = waitForPage(imageAt, 25, 25);
    const auto clearedAt = Clock::now();
    SetWindowTextW(input, L"");
    waitForPage(clearedAt, 25, 25);
    const auto resetAt = Clock::now();
    click(110);
    const auto resetMs = waitForPage(resetAt, 500, 50);
    Require(!shown(from) && !shown(until), "reset clears date, type and keyword filters");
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
int wmain() {
    try {
        ClipboardImageRoundTrip(); ClipboardLargeImage(); Matching(); ClipboardMatching(); ClipboardPagination(); Hotkeys(); Benchmark(500); Benchmark(5000);
        std::stop_source stopped; stopped.request_stop();
        Require(dock::DiscoverSearchApplications(stopped.get_token()).empty(), "application discovery honors cancellation");
        std::cout << checks << " quick search checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
