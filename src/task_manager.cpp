#include "task_manager.hpp"
#include "process_monitor.hpp"
#include "glass_ui.hpp"
#include "renderer.hpp"
#include "resource_ids.h"
#include "settings_theme.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <windowsx.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace dock {
namespace {
constexpr wchar_t taskWindowClass[] = L"Nuvio.TaskManager";
constexpr UINT snapshotReady = WM_APP + 70, iconReady = WM_APP + 71;
constexpr UINT_PTR sampleTimer = 1;
enum Control { Search = 510, Processes, All, Apps, Pause, Refresh, Activate, Folder, End, CopyPath };
constexpr COLORREF paper = RGB(18, 23, 30), card = RGB(27, 34, 43), ink = RGB(233, 240, 247);
constexpr COLORREF secondary = RGB(147, 166, 183), line = RGB(47, 59, 72), cyan = RGB(108, 221, 207);
constexpr COLORREF purple = RGB(177, 163, 244), selection = RGB(34, 67, 76), danger = RGB(255, 158, 158);
COLORREF Surface() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOW) : paper; }
COLORREF TextColor() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOWTEXT) : ink; }
COLORREF Muted() { return settingsTheme::highContrast ? TextColor() : secondary; }
COLORREF Accent() { return settingsTheme::highContrast ? GetSysColor(COLOR_HIGHLIGHT) : cyan; }
std::wstring Number(double value, const wchar_t* suffix = L"") {
    wchar_t text[64]{};
    swprintf_s(text, L"%.1f%s", value, suffix);
    return text;
}
std::wstring Percent(std::optional<double> value) { return value ? Number(*value, L"%") : L"—"; }
std::wstring CellText(const ProcessReading& process, int column) {
    switch (static_cast<ProcessColumn>(column)) {
    case ProcessColumn::Name: return process.name;
    case ProcessColumn::Pid: return std::to_wstring(process.identity.pid);
    case ProcessColumn::Cpu: return Percent(process.cpu);
    case ProcessColumn::Memory: return process.memory ? Number(static_cast<double>(*process.memory) / 1048576.0) : L"—";
    case ProcessColumn::Io: return process.ioBytesPerSecond ? Number(*process.ioBytesPerSecond / 1048576.0, L" MB/s") : L"—";
    }
    return {};
}
} // namespace

struct TaskManager::Impl {
    Language language;
    HWND window = nullptr, search = nullptr, list = nullptr;
    HFONT font = nullptr;
    HBRUSH background = nullptr;
    std::unique_ptr<glass::Session> graphics;
    std::unique_ptr<ListIconCache> icons;
    ProcessSnapshot snapshot;
    std::vector<std::size_t> rows;
    std::optional<ProcessIdentity> selected;
    std::wstring query, feedback;
    ProcessColumn sort = ProcessColumn::Memory;
    bool descending = true, applicationsOnly = false, paused = false, updating = false, failed = false;
    std::deque<double> cpuHistory, memoryHistory;
    std::mutex mutex;
    std::condition_variable_any wake;
    bool active = false, requested = false, workerFailed = false;
    unsigned generation = 0;
    std::optional<ProcessSnapshot> completed;
    std::jthread worker;

    explicit Impl(Language value) : language(value) {}
    ~Impl() {
        if (worker.joinable()) { worker.request_stop(); wake.notify_all(); worker.join(); }
        if (window) DestroyWindow(window);
        icons.reset();
        if (font) DeleteObject(font);
        if (background) DeleteObject(background);
    }
    const wchar_t* T(const wchar_t* chinese, const wchar_t* english) const {
        return language == Language::Chinese ? chinese : english;
    }
    int Px(int dip) const { return MulDiv(dip, static_cast<int>(GetDpiForWindow(window)), 96); }
    const ProcessReading* Selection() const {
        if (!selected) return nullptr;
        const auto found = std::find_if(snapshot.processes.begin(), snapshot.processes.end(), [&](const auto& value) {
            return value.identity == *selected;
        });
        return found == snapshot.processes.end() ? nullptr : &*found;
    }
    void StartWorker() {
        worker = std::jthread([this](std::stop_token stop) {
            ProcessSampler sampler;
            unsigned sampledGeneration = 0;
            while (!stop.stop_requested()) {
                std::unique_lock lock(mutex);
                if (!wake.wait(lock, stop, [&] { return active && requested; })) break;
                requested = false;
                const unsigned current = generation;
                lock.unlock();
                if (sampledGeneration != current) { sampler.Reset(); sampledGeneration = current; }
                std::optional<ProcessSnapshot> result;
                try { result = sampler.Sample(stop); } catch (...) {}
                lock.lock();
                if (!stop.stop_requested() && active && generation == current) {
                    workerFailed = !result;
                    completed = std::move(result);
                    PostMessageW(window, snapshotReady, 0, 0);
                }
            }
        });
    }
    void SetActive() {
        const bool enabled = IsWindowVisible(window) && !IsIconic(window) && !paused;
        {
            std::lock_guard lock(mutex);
            if (active != enabled) {
                active = enabled;
                ++generation;
                completed.reset();
                requested = enabled;
                if (enabled) { cpuHistory.clear(); memoryHistory.clear(); }
            }
        }
        KillTimer(window, sampleTimer);
        if (enabled) { SetTimer(window, sampleTimer, 1000, nullptr); wake.notify_one(); }
    }
    void Request() {
        { std::lock_guard lock(mutex); if (!active) return; requested = true; }
        wake.notify_one();
    }
    void Create() {
        graphics = std::make_unique<glass::Session>();
        settingsTheme::RefreshPalette();
        background = CreateSolidBrush(Surface());
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
        if (!InitCommonControlsEx(&controls)) throw std::runtime_error("Task manager controls unavailable");
        WNDCLASSEXW type{};
        type.cbSize = sizeof(type);
        type.lpfnWndProc = WindowProc;
        type.hInstance = GetModuleHandleW(nullptr);
        type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        type.hIcon = LoadIconW(type.hInstance, MAKEINTRESOURCEW(IDI_WINDOCK));
        type.lpszClassName = taskWindowClass;
        if (!RegisterClassExW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) throw std::runtime_error("Task manager class registration failed");
        POINT point{};
        GetCursorPos(&point);
        MONITORINFO monitor{sizeof(monitor), {}, {}, 0};
        GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor);
        const int width = std::min(1060L, monitor.rcWork.right - monitor.rcWork.left);
        const int height = std::min(760L, monitor.rcWork.bottom - monitor.rcWork.top);
        window = CreateWindowExW(WS_EX_APPWINDOW, taskWindowClass, T(L"Nuvio 任务管理器", L"Nuvio Task Manager"),
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2,
            monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2, width, height,
            nullptr, nullptr, type.hInstance, this);
        if (!window) throw std::runtime_error("Task manager window creation failed");
        const int scaledWidth = std::min(MulDiv(1060, static_cast<int>(GetDpiForWindow(window)), 96),
            static_cast<int>(monitor.rcWork.right - monitor.rcWork.left));
        const int scaledHeight = std::min(MulDiv(820, static_cast<int>(GetDpiForWindow(window)), 96),
            static_cast<int>(monitor.rcWork.bottom - monitor.rcWork.top));
        SetWindowPos(window, nullptr, monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - scaledWidth) / 2,
            monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - scaledHeight) / 2, scaledWidth, scaledHeight,
            SWP_NOZORDER | SWP_NOACTIVATE);
        icons = std::make_unique<ListIconCache>(window, iconReady);
        StartWorker();
    }
    void Controls() {
        const auto child = [&](const wchar_t* type, const wchar_t* title, DWORD style, int id) {
            const HWND control = CreateWindowExW(0, type, title, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style,
                0, 0, 1, 1, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            if (!control) throw std::runtime_error("Task manager control creation failed");
            return control;
        };
        search = child(L"EDIT", L"", ES_AUTOHSCROLL, Search);
        SendMessageW(search, EM_SETLIMITTEXT, 512, 0);
        list = child(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_OWNERDRAWFIXED | LVS_SINGLESEL | LVS_SHOWSELALWAYS, Processes);
        ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        for (int index = 0; index < 5; ++index) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
            column.pszText = const_cast<wchar_t*>(L"");
            column.cx = 100;
            column.fmt = index ? LVCFMT_RIGHT : LVCFMT_LEFT;
            ListView_InsertColumn(list, index, &column);
        }
        for (int id : {All, Apps, Pause, Refresh, Activate, Folder, End}) child(L"BUTTON", L"", BS_OWNERDRAW, id);
        SetWindowTheme(list, L"DarkMode_Explorer", nullptr);
        SetWindowTheme(ListView_GetHeader(list), L"DarkMode_ItemsView", nullptr);
        // The header forwards custom-draw notifications to its ListView parent.
        SetWindowSubclass(list, ListProc, 1, reinterpret_cast<DWORD_PTR>(this));
        BOOL dark = !settingsTheme::highContrast;
        DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        UpdateLanguage();
        Layout();
    }
    void UpdateLanguage() {
        if (!window) return;
        SetWindowTextW(window, T(L"Nuvio 任务管理器", L"Nuvio Task Manager"));
        SetWindowTextW(search, query.c_str());
        SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(T(L"搜索进程、PID 或窗口标题", L"Search processes, PID or window title")));
        const std::pair<int, const wchar_t*> labels[]{
            {All, T(L"全部进程", L"All processes")}, {Apps, T(L"窗口应用", L"Windowed apps")},
            {Pause, paused ? T(L"继续", L"Resume") : T(L"暂停", L"Pause")},
            {Refresh, T(L"刷新", L"Refresh")}, {Activate, T(L"切换窗口", L"Switch to")},
            {Folder, T(L"文件位置", L"File location")}, {End, T(L"结束进程", L"End process")}
        };
        for (const auto& [id, label] : labels) SetWindowTextW(GetDlgItem(window, id), label);
        const wchar_t* headings[]{T(L"进程", L"Process"), L"PID", L"CPU", T(L"内存 · MB", L"Memory · MB"), L"I/O"};
        for (int index = 0; index < 5; ++index) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT;
            column.pszText = const_cast<wchar_t*>(headings[index]);
            ListView_SetColumn(list, index, &column);
        }
        UpdateButtons();
        InvalidateRect(window, nullptr, FALSE);
        InvalidateRect(list, nullptr, FALSE);
    }
    static LRESULT CALLBACK ListProc(HWND control, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR parameter) {
        auto* self = reinterpret_cast<Impl*>(parameter);
        if (message == WM_NOTIFY) {
            auto* header = reinterpret_cast<NMHDR*>(lparam);
            if (header->hwndFrom == ListView_GetHeader(control) && header->code == NM_CUSTOMDRAW) return self->Notify(header);
        }
        if (message == WM_NCDESTROY) RemoveWindowSubclass(control, ListProc, 1);
        return DefSubclassProc(control, message, wparam, lparam);
    }
    void Layout() {
        if (!list) return;
        RECT client{};
        GetClientRect(window, &client);
        const int width = MulDiv(client.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(client.bottom, 96, GetDpiForWindow(window));
        const auto place = [&](int id, int x, int y, int w, int h) {
            SetWindowPos(GetDlgItem(window, id), nullptr, Px(x), Px(y), Px(w), Px(h), SWP_NOZORDER | SWP_NOACTIVATE);
        };
        place(Search, 38, 222, width - 364, 27);
        place(All, width - 304, 216, 130, 38);
        place(Apps, width - 172, 216, 146, 38);
        place(Pause, width - 200, 26, 80, 34);
        place(Refresh, width - 110, 26, 84, 34);
        place(Processes, 26, 274, width - 52, std::max(80, height - 402));
        place(Activate, width - 380, height - 55, 108, 32);
        place(Folder, width - 262, height - 55, 108, 32);
        place(End, width - 144, height - 55, 118, 32);
        RECT listClient{};
        GetClientRect(list, &listClient);
        const int available = listClient.right - Px(18);
        ListView_SetColumnWidth(list, 0, std::max(Px(210), available - Px(432)));
        ListView_SetColumnWidth(list, 1, Px(80));
        ListView_SetColumnWidth(list, 2, Px(96));
        ListView_SetColumnWidth(list, 3, Px(128));
        ListView_SetColumnWidth(list, 4, Px(128));
        if (font) DeleteObject(font);
        font = CreateFontW(-Px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        for (int id : {Search, Processes, All, Apps, Pause, Refresh, Activate, Folder, End})
            SendMessageW(GetDlgItem(window, id), WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        ListView_SetBkColor(list, Surface());
        ListView_SetTextBkColor(list, Surface());
        ListView_SetTextColor(list, TextColor());
        // Owner-drawn list rows retain native keyboard, scrolling and accessibility behavior.
        SetWindowPos(list, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        InvalidateRect(window, nullptr, FALSE);
    }
    void Rebuild() {
        updating = true;
        rows = SelectProcesses(snapshot.processes, query, applicationsOnly, sort, descending);
        ListView_SetItemCountEx(list, static_cast<int>(rows.size()), LVSICF_NOSCROLL);
        ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        bool found = false;
        for (std::size_t index = 0; selected && index < rows.size(); ++index) {
            if (snapshot.processes[rows[index]].identity == *selected) {
                ListView_SetItemState(list, static_cast<int>(index), LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                found = true;
                break;
            }
        }
        if (!found) selected.reset();
        const HWND header = ListView_GetHeader(list);
        for (int index = 0; index < 5; ++index) {
            HDITEMW item{};
            item.mask = HDI_FORMAT;
            Header_GetItem(header, index, &item);
            item.fmt &= ~(HDF_SORTDOWN | HDF_SORTUP);
            if (index == static_cast<int>(sort)) item.fmt |= descending ? HDF_SORTDOWN : HDF_SORTUP;
            Header_SetItem(header, index, &item);
        }
        updating = false;
        UpdateButtons();
        InvalidateRect(list, nullptr, FALSE);
        InvalidateRect(window, nullptr, FALSE);
    }
    void UpdateButtons() {
        const auto* process = Selection();
        EnableWindow(GetDlgItem(window, Activate), process && process->window);
        EnableWindow(GetDlgItem(window, Folder), process && !process->path.empty());
        EnableWindow(GetDlgItem(window, End), process && process->identity.created && process->identity.pid > 4 && process->identity.pid != GetCurrentProcessId());
    }
    void Receive() {
        {
            std::lock_guard lock(mutex);
            if (!active) return;
            failed = workerFailed;
            if (completed) { snapshot = std::move(*completed); completed.reset(); }
        }
        if (snapshot.cpu) cpuHistory.push_back(*snapshot.cpu);
        if (snapshot.memoryTotal) memoryHistory.push_back(100.0 * static_cast<double>(snapshot.memoryUsed) / static_cast<double>(snapshot.memoryTotal));
        if (cpuHistory.size() > 60) cpuHistory.pop_front();
        if (memoryHistory.size() > 60) memoryHistory.pop_front();
        Rebuild();
    }
    void Graph(glass::Canvas& canvas, const std::deque<double>& values, D2D1_RECT_F bounds, COLORREF color) {
        const auto grid = glass::Color(settingsTheme::highContrast ? Muted() : line);
        for (int index = 0; index < 3; ++index) {
            const float y = bounds.top + (bounds.bottom - bounds.top) * static_cast<float>(index) / 2;
            canvas.Line(bounds.left, y, bounds.right, y, grid);
        }
        for (std::size_t index = 1; index < values.size(); ++index) {
            const float step = (bounds.right - bounds.left) / 59;
            const float x = bounds.right - static_cast<float>(values.size() - index) * step;
            const float height = bounds.bottom - bounds.top;
            canvas.Line(x, bounds.bottom - height * static_cast<float>(values[index - 1]) / 100,
                x + step, bounds.bottom - height * static_cast<float>(values[index]) / 100, glass::Color(color), 1.7f);
        }
    }
    void Paint(HDC dc, const RECT& client) {
        const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
        const float width = static_cast<float>(client.right) / scale;
        const float height = static_cast<float>(client.bottom) / scale;
        const auto text = glass::Color(TextColor()), muted = glass::Color(Muted());
        glass::Canvas canvas(dc, client, GetDpiForWindow(window));
        canvas.Clear(glass::Color(Surface()));
        canvas.Text(T(L"任务管理器", L"Task Manager"), D2D1::RectF(26, 20, width - 220, 52), text, glass::Font::Heading);
        canvas.Circle(30, 68, 3, glass::Color(failed ? danger : paused ? secondary : Accent()));
        canvas.Text(failed ? T(L"采样失败，正在重试", L"Sampling failed. Retrying") : paused ? T(L"已暂停", L"Updates paused") :
            T(L"实时监测 · 每秒刷新", L"Live · Updated every second"), D2D1::RectF(42, 56, width - 220, 80), muted, glass::Font::Detail);
        const float cardWidth = (width - 76) / 3;
        for (int index = 0; index < 3; ++index) {
            const float left = 26 + static_cast<float>(index) * (cardWidth + 12);
            canvas.Round(D2D1::RectF(left, 96, left + cardWidth, 194), 12, glass::Color(settingsTheme::highContrast ? Surface() : card));
            canvas.Rim(D2D1::RectF(left, 96, left + cardWidth, 194), 12, glass::Color(settingsTheme::highContrast ? Muted() : line));
            const wchar_t* label = index == 0 ? L"CPU" : index == 1 ? T(L"物理内存", L"Physical memory") : T(L"进程", L"Processes");
            canvas.Text(label, D2D1::RectF(left + 16, 108, left + cardWidth - 16, 128), muted, glass::Font::Section);
            const auto value = index == 0 ? Percent(snapshot.cpu) : index == 1 ? (snapshot.memoryTotal ?
                Number(100.0 * static_cast<double>(snapshot.memoryUsed) / static_cast<double>(snapshot.memoryTotal), L"%") : L"—") :
                snapshot.processes.empty() ? std::wstring(L"—") : std::to_wstring(snapshot.processes.size());
            canvas.Text(value, D2D1::RectF(left + 16, 134, left + cardWidth / 2, 167), text, glass::Font::Heading);
            if (index < 2) Graph(canvas, index == 0 ? cpuHistory : memoryHistory,
                D2D1::RectF(left + cardWidth * 0.5f, 134, left + cardWidth - 16, 174), index ? purple : Accent());
            const auto detail = index == 1 ? Number(static_cast<double>(snapshot.memoryUsed) / 1073741824.0) + L" / " +
                Number(static_cast<double>(snapshot.memoryTotal) / 1073741824.0, L" GB") : index == 2 ?
                T(L"CPU 按整机总量计算", L"CPU uses total system capacity") : T(L"最近 60 次采样", L"Last 60 samples");
            canvas.Text(detail, D2D1::RectF(left + 16, 168, left + cardWidth - 12, 187), muted, glass::Font::Detail);
        }
        canvas.Round(D2D1::RectF(26, 215, width - 316, 256), 9, glass::Color(settingsTheme::highContrast ? Surface() : card));
        canvas.Rim(D2D1::RectF(26, 215, width - 316, 256), 9, glass::Color(line));
        const auto* process = Selection();
        const auto name = process ? process->name + L" · PID " + std::to_wstring(process->identity.pid) + L" · " +
            std::to_wstring(process->threads) + T(L" 个线程", L" threads") :
            std::to_wstring(rows.size()) + T(L" 个进程 · 选中后查看详情", L" processes · Select one for details");
        canvas.Line(26, height - 115, width - 26, height - 115, glass::Color(line));
        canvas.Text(name, D2D1::RectF(26, height - 108, width - 26, height - 83), text, glass::Font::Emphasis);
        canvas.Text(process ? (process->path.empty() ? T(L"该进程的路径不可访问", L"Path unavailable for this process") : process->path) :
            T(L"Ctrl + F 搜索    Enter 切换窗口    Delete 结束进程", L"Ctrl + F to search    Enter to switch    Delete to end process"),
            D2D1::RectF(26, height - 84, width - 26, height - 63), muted, glass::Font::Detail);
        canvas.Text(feedback.empty() ? T(L"I/O 为进程读写吞吐量", L"I/O measures process read/write throughput") : feedback,
            D2D1::RectF(26, height - 53, width - 395, height - 22), muted, glass::Font::Detail);
    }
    void DrawRow(const DRAWITEMSTRUCT& item) {
        if (item.itemID >= rows.size()) return;
        const auto& process = snapshot.processes[rows[item.itemID]];
        const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
        const float width = static_cast<float>(item.rcItem.right - item.rcItem.left) / scale;
        const float height = static_cast<float>(item.rcItem.bottom - item.rcItem.top) / scale;
        glass::Canvas canvas(item.hDC, item.rcItem, GetDpiForWindow(window));
        const bool chosen = (item.itemState & ODS_SELECTED) != 0;
        const COLORREF fill = chosen ? (settingsTheme::highContrast ? Accent() : selection) : Surface();
        const COLORREF foreground = chosen && settingsTheme::highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : TextColor();
        canvas.Clear(glass::Color(fill));
        if (chosen) canvas.Fill(D2D1::RectF(0, 7, 3, height - 7), glass::Color(settingsTheme::highContrast ? foreground : Accent()));
        float left = 0;
        for (int column = 0; column < 5; ++column) {
            const float columnWidth = static_cast<float>(ListView_GetColumnWidth(list, column)) / scale;
            if (column == 0) {
                const IconSpec spec{process.name, process.path};
                const auto image = icons ? icons->Get(spec, Px(26)) : nullptr;
                if (image && image->width) canvas.Image(*image, D2D1::RectF(12, (height - 26) / 2, 38, (height + 26) / 2));
                else canvas.Round(D2D1::RectF(12, (height - 26) / 2, 38, (height + 26) / 2), 7, glass::Color(line));
                canvas.Text(process.name, D2D1::RectF(50, 4, columnWidth - 10, 27), glass::Color(foreground), glass::Font::Emphasis);
                const auto detail = process.title.empty() ? T(L"后台进程", L"Background process") : process.title.c_str();
                canvas.Text(detail, D2D1::RectF(50, 26, columnWidth - 10, height - 3), glass::Color(chosen && settingsTheme::highContrast ? foreground : Muted()), glass::Font::Detail);
            } else {
                const auto value = CellText(process, column);
                if (!settingsTheme::highContrast && (column == 2 || column == 3)) {
                    const double fraction = column == 2 ? process.cpu.value_or(0) / 100 :
                        snapshot.memoryTotal ? static_cast<double>(process.memory.value_or(0)) / static_cast<double>(snapshot.memoryTotal) : 0;
                    const float fillWidth = (columnWidth - 16) * static_cast<float>(std::clamp(fraction, 0.0, 1.0));
                    if (fillWidth > 1) canvas.Round(D2D1::RectF(left + 8, 8, left + 8 + fillWidth, height - 8), 4,
                        glass::Color(column == 2 ? cyan : purple, 0.12f));
                }
                canvas.Text(value, D2D1::RectF(left + 8, 0, left + columnWidth - 12, height),
                    glass::Color(column == 2 && process.cpu.value_or(0) > 1 && !settingsTheme::highContrast ? cyan : foreground),
                    glass::Font::Body, DWRITE_TEXT_ALIGNMENT_TRAILING);
            }
            left += columnWidth;
        }
        canvas.Line(10, height - 0.5f, width - 10, height - 0.5f, glass::Color(line, 0.45f));
        if (item.itemState & ODS_FOCUS) canvas.Rim(D2D1::RectF(1, 1, width - 1, height - 1), 2, glass::Color(Accent()));
    }
    void DrawButton(const DRAWITEMSTRUCT& item) {
        RECT rect{};
        GetClientRect(item.hwndItem, &rect);
        const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
        const float width = static_cast<float>(rect.right) / scale, height = static_cast<float>(rect.bottom) / scale;
        glass::Canvas canvas(item.hDC, rect, GetDpiForWindow(window));
        canvas.Clear(glass::Color(Surface()));
        const bool selectedFilter = (item.CtlID == All && !applicationsOnly) || (item.CtlID == Apps && applicationsOnly);
        const bool enabled = IsWindowEnabled(item.hwndItem) != FALSE;
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const auto tint = settingsTheme::highContrast ? Surface() : pressed || selectedFilter ? selection : card;
        canvas.Round(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), 7, glass::Color(tint));
        canvas.Rim(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), 7, glass::Color(selectedFilter ? Accent() : line));
        wchar_t text[128]{};
        GetWindowTextW(item.hwndItem, text, static_cast<int>(std::size(text)));
        const auto color = !enabled ? Muted() : item.CtlID == End && !settingsTheme::highContrast ? danger : selectedFilter ? Accent() : TextColor();
        canvas.Text(text, D2D1::RectF(4, 0, width - 4, height), glass::Color(color), glass::Font::Emphasis, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (item.itemState & ODS_FOCUS) canvas.Rim(D2D1::RectF(3, 3, width - 3, height - 3), 5, glass::Color(Accent()));
    }
    void Error(const wchar_t* text) { feedback = text; InvalidateRect(window, nullptr, FALSE); }
    void Execute(int command) {
        if (command == All || command == Apps) { applicationsOnly = command == Apps; Rebuild(); InvalidateRect(window, nullptr, FALSE); return; }
        if (command == Pause) { paused = !paused; SetActive(); UpdateLanguage(); return; }
        if (command == Refresh) { if (paused) { paused = false; SetActive(); UpdateLanguage(); } Request(); return; }
        const auto* value = Selection();
        if (!value) return;
        // A modal confirmation can pump snapshot messages. Keep the selected identity stable.
        const ProcessReading process = *value;
        if (command == Activate && process.window) {
            if (!ActivateAppWindow({process.window, process.identity.pid, process.title, process.path, {}, false}))
                Error(T(L"窗口已关闭或无法切换", L"The window closed or could not be activated"));
        } else if (command == Folder && !process.path.empty()) {
            PIDLIST_ABSOLUTE path = nullptr;
            const HRESULT parsed = SHParseDisplayName(process.path.c_str(), nullptr, &path, 0, nullptr);
            const HRESULT opened = SUCCEEDED(parsed) ? SHOpenFolderAndSelectItems(path, 0, nullptr, 0) : parsed;
            CoTaskMemFree(path);
            if (FAILED(opened)) Error(T(L"无法打开文件位置", L"Could not open file location"));
        } else if (command == CopyPath && !process.path.empty()) {
            const SIZE_T size = (process.path.size() + 1) * sizeof(wchar_t);
            const HGLOBAL text = GlobalAlloc(GMEM_MOVEABLE, size);
            if (!text) return;
            void* buffer = GlobalLock(text);
            if (!buffer) { GlobalFree(text); return; }
            memcpy(buffer, process.path.c_str(), size);
            GlobalUnlock(text);
            bool copied = false;
            if (OpenClipboard(window)) {
                if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, text)) copied = true;
                CloseClipboard();
            }
            if (!copied) GlobalFree(text);
            Error(copied ? T(L"路径已复制", L"Path copied") : T(L"无法复制路径", L"Could not copy path"));
        } else if (command == End) {
            const std::unique_ptr<void, decltype(&CloseHandle)> handle(OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                FALSE, process.identity.pid), CloseHandle);
            if (!handle || !CanEndProcess(handle.get(), process.identity)) {
                Error(T(L"该进程已退出、受系统保护或权限不足", L"Process exited, is protected, or access was denied")); return;
            }
            const auto message = process.name + L" (PID " + std::to_wstring(process.identity.pid) + L")\r\n\r\n" +
                T(L"结束进程可能丢失未保存的内容。确定继续？", L"Ending this process can lose unsaved work. Continue?");
            if (MessageBoxW(window, message.c_str(), T(L"结束进程", L"End process"), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
            if (!CanEndProcess(handle.get(), process.identity) || !TerminateProcess(handle.get(), 1))
                Error(T(L"结束进程失败，进程可能已退出或权限不足", L"Could not end process. It may have exited or access was denied"));
            else Error(T(L"已发送结束请求", L"Termination requested"));
            Request();
        }
    }
    void Menu(POINT point) {
        const auto* process = Selection();
        if (!process) return;
        const ProcessIdentity identity = process->identity;
        const UINT command = glass::TrackMenu(window, point, {
            {Activate, T(L"切换到窗口", L"Switch to window"), glass::Symbol::Open, !process->window},
            {Folder, T(L"打开文件位置", L"Open file location"), glass::Symbol::Open, process->path.empty()},
            {CopyPath, T(L"复制文件路径", L"Copy file path"), glass::Symbol::None, process->path.empty()},
            {0, L"", glass::Symbol::None, false, false, true},
            {End, T(L"结束进程…", L"End process…"), glass::Symbol::Close,
                !process->identity.created || process->identity.pid <= 4 || process->identity.pid == GetCurrentProcessId(), false, false, true}
        }, glass::MenuStyle::SolidTray);
        // Preserve the menu's process while its nested message loop receives samples.
        if (Selection() && Selection()->identity == identity) Execute(static_cast<int>(command));
    }
    LRESULT Notify(NMHDR* header) {
        if (header->hwndFrom == ListView_GetHeader(list) && header->code == NM_CUSTOMDRAW) {
            const auto* draw = reinterpret_cast<NMCUSTOMDRAW*>(header);
            if (draw->dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw->dwDrawStage == CDDS_ITEMPREPAINT) {
                const auto brush = CreateSolidBrush(settingsTheme::highContrast ? Surface() : card);
                FillRect(draw->hdc, &draw->rc, brush);
                DeleteObject(brush);
                SetTextColor(draw->hdc, Muted()); SetBkMode(draw->hdc, TRANSPARENT);
                wchar_t text[96]{};
                HDITEMW item{};
                item.mask = HDI_TEXT | HDI_FORMAT; item.pszText = text; item.cchTextMax = static_cast<int>(std::size(text));
                Header_GetItem(header->hwndFrom, static_cast<int>(draw->dwItemSpec), &item);
                std::wstring caption = text;
                if (draw->dwItemSpec == static_cast<DWORD_PTR>(sort)) caption += descending ? L"  ↓" : L"  ↑";
                RECT rect = draw->rc; rect.left += Px(12); rect.right -= Px(12);
                DrawTextW(draw->hdc, caption.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | (draw->dwItemSpec ? DT_RIGHT : DT_LEFT));
                return CDRF_SKIPDEFAULT;
            }
        }
        if (header->hwndFrom != list) return 0;
        switch (header->code) {
        case LVN_GETEMPTYMARKUP: {
            auto* empty = reinterpret_cast<NMLVEMPTYMARKUP*>(header);
            empty->dwFlags = EMF_CENTERED;
            const auto text = failed ? T(L"无法读取进程，点击刷新重试", L"Could not read processes. Try Refresh") :
                snapshot.processes.empty() ? T(L"正在读取进程…", L"Reading processes…") : T(L"没有匹配的进程", L"No matching processes");
            lstrcpynW(empty->szMarkup, text, static_cast<int>(std::size(empty->szMarkup)));
            return TRUE;
        }
        case LVN_GETDISPINFOW: {
            auto* info = reinterpret_cast<NMLVDISPINFOW*>(header);
            if ((info->item.mask & LVIF_TEXT) && info->item.iItem >= 0 && static_cast<std::size_t>(info->item.iItem) < rows.size()) {
                const auto text = CellText(snapshot.processes[rows[static_cast<std::size_t>(info->item.iItem)]], info->item.iSubItem);
                lstrcpynW(info->item.pszText, text.c_str(), info->item.cchTextMax);
            }
            return 0;
        }
        case LVN_ITEMCHANGED:
            if (!updating) {
                const int index = ListView_GetNextItem(list, -1, LVNI_SELECTED);
                selected = index >= 0 && static_cast<std::size_t>(index) < rows.size() ?
                    std::optional<ProcessIdentity>(snapshot.processes[rows[static_cast<std::size_t>(index)]].identity) : std::nullopt;
                feedback.clear(); UpdateButtons(); InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case LVN_COLUMNCLICK: {
            const auto* event = reinterpret_cast<NMLISTVIEW*>(header);
            const auto column = static_cast<ProcessColumn>(event->iSubItem);
            descending = sort == column ? !descending : column != ProcessColumn::Name && column != ProcessColumn::Pid;
            sort = column; Rebuild(); return 0;
        }
        case NM_DBLCLK: Execute(Activate); return 0;
        case LVN_KEYDOWN: {
            const auto* event = reinterpret_cast<NMLVKEYDOWN*>(header);
            if (event->wVKey == VK_DELETE) Execute(End);
            else if (event->wVKey == VK_RETURN) Execute(Activate);
            return 0;
        }
        }
        return 0;
    }
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(lparam)->lpCreateParams);
            self->window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, message, wparam, lparam);
        try { return self->Message(message, wparam, lparam); }
        catch (...) {
            if (message == WM_CREATE) return -1;
            OutputDebugStringW(L"Nuvio: task manager operation failed.\n");
            self->Error(self->T(L"操作失败，请重试", L"Operation failed. Please try again"));
            return 0;
        }
    }
    LRESULT Message(UINT message, WPARAM wparam, LPARAM lparam) {
        switch (message) {
        case WM_CREATE: Controls(); return 0;
        case WM_SIZE: Layout(); SetActive(); return 0;
        case WM_SHOWWINDOW: SetActive(); return 0;
        case WM_WINDOWPOSCHANGED: SetActive(); break;
        case WM_TIMER: if (wparam == sampleTimer) Request(); return 0;
        case snapshotReady: Receive(); return 0;
        case iconReady: if (icons) icons->AcknowledgeNotifications(); InvalidateRect(list, nullptr, FALSE); return 0;
        case WM_CLOSE: ShowWindow(window, SW_HIDE); SetActive(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint{}; BeginPaint(window, &paint);
            try { RECT client{}; GetClientRect(window, &client); Paint(paint.hdc, client); }
            catch (...) { EndPaint(window, &paint); throw; }
            EndPaint(window, &paint); return 0;
        }
        case WM_DRAWITEM: {
            const auto& item = *reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
            if (glass::DrawMenu(const_cast<DRAWITEMSTRUCT*>(&item))) return TRUE;
            if (item.CtlID == Processes) DrawRow(item); else DrawButton(item);
            return TRUE;
        }
        case WM_MEASUREITEM: {
            auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
            if (glass::MeasureMenu(item)) return TRUE;
            if (item->CtlID == Processes) { item->itemHeight = static_cast<UINT>(Px(52)); return TRUE; }
            break;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            settingsTheme::RefreshPalette();
            if (background) DeleteObject(background);
            background = CreateSolidBrush(Surface());
            Layout();
            return 0;
        case WM_CTLCOLOREDIT: {
            const HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, TextColor()); SetBkColor(dc, Surface()); return reinterpret_cast<LRESULT>(background);
        }
        case WM_NOTIFY: return Notify(reinterpret_cast<NMHDR*>(lparam));
        case WM_COMMAND:
            if (LOWORD(wparam) == Search && HIWORD(wparam) == EN_CHANGE) {
                const int length = GetWindowTextLengthW(search);
                query.resize(static_cast<std::size_t>(length) + 1);
                GetWindowTextW(search, query.data(), length + 1); query.resize(static_cast<std::size_t>(length));
                Rebuild();
            } else if (HIWORD(wparam) == BN_CLICKED) Execute(LOWORD(wparam));
            return 0;
        case WM_CONTEXTMENU:
            if (reinterpret_cast<HWND>(wparam) == list) {
                POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                if (point.x == -1 && point.y == -1) { point = {Px(80), Px(315)}; ClientToScreen(window, &point); }
                Menu(point);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize = {Px(820), Px(580)}; return 0;
        }
        case WM_DPICHANGED: {
            const auto& rect = *reinterpret_cast<RECT*>(lparam);
            SetWindowPos(window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
            Layout(); return 0;
        }
        case WM_NCDESTROY: {
            const HWND destroyed = window;
            SetWindowLongPtrW(destroyed, GWLP_USERDATA, 0);
            window = nullptr;
            return DefWindowProcW(destroyed, message, wparam, lparam);
        }
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }
};

TaskManager::TaskManager(Language language) : impl_(std::make_unique<Impl>(language)) {}
TaskManager::~TaskManager() = default;
void TaskManager::Show() {
    if (!impl_->window) impl_->Create();
    if (IsIconic(impl_->window)) ShowWindow(impl_->window, SW_RESTORE);
    // Explicit visibility also handles launches with STARTF_USESHOWWINDOW/SW_HIDE.
    SetWindowPos(impl_->window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(impl_->window);
    impl_->SetActive();
    SetFocus(impl_->search);
}
void TaskManager::SetLanguage(Language language) {
    if (impl_->language == language) return;
    impl_->language = language;
    impl_->UpdateLanguage();
}
bool TaskManager::PreTranslate(MSG& message) {
    const HWND window = impl_->window;
    if (!window || !IsWindowVisible(window) || (message.hwnd != window && !IsChild(window, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN) {
        const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (message.wParam == VK_ESCAPE) { SendMessageW(window, WM_CLOSE, 0, 0); return true; }
        if (control && message.wParam == 'F') { SetFocus(impl_->search); SendMessageW(impl_->search, EM_SETSEL, 0, -1); return true; }
        if (message.wParam == VK_F5) { impl_->Execute(Refresh); return true; }
        if (message.hwnd == impl_->search && message.wParam == VK_DOWN) {
            SetFocus(impl_->list);
            if (!impl_->rows.empty()) ListView_SetItemState(impl_->list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            return true;
        }
        if (message.hwnd == impl_->list && (message.wParam == VK_RETURN || message.wParam == VK_DELETE)) {
            impl_->Execute(message.wParam == VK_RETURN ? Activate : End); return true;
        }
        if (message.wParam == VK_TAB) return IsDialogMessageW(window, &message) != FALSE;
    }
    return false;
}
} // namespace dock
