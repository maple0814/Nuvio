#include "task_manager.hpp"
#include "process_monitor.hpp"
#include "task_manager_performance.hpp"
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
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <thread>
#include "task_inventory.hpp"
#include <winsvc.h>
#include <set>
#include <map>

namespace dock {
namespace {
constexpr wchar_t taskWindowClass[] = L"Nuvio.TaskManager";
constexpr UINT snapshotReady = WM_APP + 70, iconReady = WM_APP + 71;
constexpr UINT_PTR sampleTimer = 1;
enum Control { Search = 510, Processes, All, Apps, Pause, Refresh, Activate, Folder, End, CopyPath,
    NavProcesses, NavPerformance, NavHistory, Details, PerformanceSummary,
    MetricCpu, MetricMemory, MetricDisk, MetricNetwork, MetricGpu,
    ViewList, ViewTree, ViewDistribution,
    NavStartup, NavServices, NavPorts, InventoryList, GroupAll, GroupActive, GroupInactive,
    ProtocolAll, ProtocolTcp, ProtocolUdp, ToggleStartup, StartSvc, StopSvc, RestartSvc,
    LocateOwner, CopyItem, Inspect, WindowsSettings, UsageCpu, UsageMemory, UsageIo, RankFirst, RankLast = RankFirst + 7 };
using inventory::Page;
constexpr std::array<int, 5> tabs{NavProcesses, NavPerformance, NavStartup, NavServices, NavPorts};
constexpr UINT inventoryReady = WM_APP + 72, actionReady = WM_APP + 73;
constexpr int tabTop = 49, tabHeight = 32, tabDivider = tabTop + tabHeight + 1, toolbarTop = tabDivider + 10;
constexpr int processTop = taskui::contentTop, tableTop = taskui::overviewTop + 2, footer = 44;
enum class ProcessView { List, Tree, Distribution };
constexpr COLORREF paper = RGB(18, 23, 30), card = RGB(27, 34, 43), ink = RGB(233, 240, 247);
constexpr COLORREF secondary = RGB(147, 166, 183), line = RGB(47, 59, 72), cyan = taskui::teal;
constexpr COLORREF purple = taskui::lavender, selection = RGB(34, 67, 76), danger = RGB(255, 158, 158);
COLORREF Surface() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOW) : paper; }
COLORREF TextColor() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOWTEXT) : ink; }
COLORREF Muted() { return settingsTheme::highContrast ? TextColor() : secondary; }
COLORREF Accent() { return settingsTheme::highContrast ? GetSysColor(COLOR_HIGHLIGHT) : cyan; }
COLORREF PageColor(Page page) {
    constexpr std::array<COLORREF, tabs.size()> colors{cyan, purple, taskui::amber, taskui::mint, taskui::rose};
    return settingsTheme::highContrast ? TextColor() : colors[static_cast<std::size_t>(page)];
}
void TabIcon(glass::Canvas& canvas, Page page, float y, D2D1_COLOR_F color) {
    const auto stroke = [&](float x1, float y1, float x2, float y2) {
        canvas.Line(x1, y + y1, x2, y + y2, color, 1.6f);
    };
    switch (page) {
    case Page::Processes:
        for (float dy : {-5.f, 0.f, 5.f}) {
            canvas.Circle(13, y + dy, 1.3f, color);
            stroke(17, dy, 26, dy);
        }
        break;
    case Page::Performance:
        stroke(11, 0, 15, 0); stroke(15, 0, 18, -6); stroke(18, -6, 21, 6);
        stroke(21, 6, 24, 0); stroke(24, 0, 28, 0);
        break;
    case Page::Startup:
        stroke(14, -6, 14, 6); stroke(14, 6, 25, 0); stroke(25, 0, 14, -6);
        break;
    case Page::Services:
        stroke(12, -3.5f, 26, -3.5f); stroke(12, 3.5f, 26, 3.5f);
        canvas.Circle(16, y - 3.5f, 2.4f, color); canvas.Circle(22, y + 3.5f, 2.4f, color);
        break;
    case Page::Ports:
        stroke(14, 4, 19, -5); stroke(19, -5, 24, 4);
        canvas.Circle(19, y - 5, 2.4f, color);
        canvas.Circle(14, y + 4, 2.4f, color); canvas.Circle(24, y + 4, 2.4f, color);
        break;
    }
}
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
    case ProcessColumn::Io: return process.ioBytesPerSecond ? Number(*process.ioBytesPerSecond / 1048576.0, L" MiB/s") : L"—";
    }
    return {};
}
std::optional<double> Usage(const ProcessReading& process, ProcessColumn column) {
    if (column == ProcessColumn::Cpu) return process.cpu;
    if (column == ProcessColumn::Io) return process.ioBytesPerSecond;
    return process.memory ? std::optional<double>(static_cast<double>(*process.memory)) : std::nullopt;
}
} // namespace

struct TaskManager::Impl {
    Language language;
    HWND window = nullptr, search = nullptr, list = nullptr;
    HFONT font = nullptr;
    HBRUSH background = nullptr, summaryBackground = nullptr;
    std::unique_ptr<glass::Session> graphics;
    std::unique_ptr<ListIconCache> icons;
    ProcessSnapshot snapshot;
    std::vector<std::size_t> rows;
    std::optional<ProcessIdentity> selected;
    std::wstring query, feedback;
    ProcessColumn sort = ProcessColumn::Memory;
    bool descending = true, applicationsOnly = false, paused = false, updating = false, failed = false;
    Page page = Page::Processes;
    HWND grid = nullptr;
    bool historyMode = false, loading = false, changing = false, busy = false;
    ProcessColumn usage = ProcessColumn::Cpu;
    std::vector<std::size_t> ranking;
    std::vector<unsigned> depths;
    std::vector<bool> branches;
    std::set<std::pair<DWORD, std::uint64_t>> folded;
    std::array<inventory::Filter, tabs.size()> filters;
    inventory::Table table;
    std::vector<std::size_t> visible;
    std::jthread actionWorker;
    bool InventoryPage() const { return page >= Page::Startup; }
    auto& Filter() { return filters[static_cast<std::size_t>(page)]; }
    bool Distribution() const { return page == Page::Processes && processView == ProcessView::Distribution; }
    bool ShowRows() const { return page == Page::Processes && (wideDetails || !DetailsVisible()); }
    const inventory::Row* Current() const {
        if (!InventoryPage() || !grid) return nullptr;
        const int index = ListView_GetNextItem(grid, -1, LVNI_SELECTED);
        return index >= 0 && static_cast<std::size_t>(index) < visible.size() ? &table.items[visible[static_cast<std::size_t>(index)]] : nullptr;
    }
    ProcessView processView = ProcessView::List;
    taskui::History history;
    taskui::Resource resource = taskui::Resource::Cpu;
    bool detailsRequested = true, compactDetails = false, wideDetails = false;
    bool DetailsVisible() const { return wideDetails ? detailsRequested : compactDetails; }
    std::mutex mutex;
    std::condition_variable_any wake;
    bool active = false, requested = false, workerFailed = false;
    unsigned generation = 0;
    std::optional<ProcessSnapshot> completed;
    std::jthread worker;
    struct Job { Page page; Language language; unsigned ticket; };
    unsigned ticket = 0;
    std::optional<Job> job;
    std::optional<inventory::Table> resultTable;
    ULONGLONG nextRead = 0;

    explicit Impl(Language value) : language(value) { filters[static_cast<std::size_t>(Page::Ports)].column = 3; }
    ~Impl() {
        if (worker.joinable()) { worker.request_stop(); wake.notify_all(); worker.join(); }
        if (actionWorker.joinable()) actionWorker.join();
        if (window) DestroyWindow(window);
        icons.reset();
        if (font) DeleteObject(font);
        if (background) DeleteObject(background);
        if (summaryBackground) DeleteObject(summaryBackground);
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
    void RequestTable(bool force = true) {
        if (!InventoryPage() || !IsWindowVisible(window) || IsIconic(window)) return;
        const auto now = GetTickCount64();
        if (!force && (loading || now < nextRead || paused)) return;
        nextRead = now + (page == Page::Startup ? 10000 : page == Page::Services ? 4000 : 2000);
        {
            std::lock_guard lock(mutex);
            job = Job{page, language, ++ticket};
            resultTable.reset();
        }
        loading = true;
        wake.notify_one();
    }
    void StartWorker() {
        worker = std::jthread([this](std::stop_token stop) {
            const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ProcessSampler sampler;
            SystemPerformanceSampler performance;
            unsigned sampledGeneration = 0;
            while (!stop.stop_requested()) {
                std::unique_lock lock(mutex);
                if (!wake.wait(lock, stop, [&] { return (active && requested) || job.has_value(); })) break;
                const auto pending = job;
                job.reset();
                const bool sample = active && requested;
                requested = false;
                const unsigned current = generation;
                lock.unlock();
                if (sampledGeneration != current) { sampler.Reset(); performance.Reset(); sampledGeneration = current; }
                std::optional<ProcessSnapshot> result;
                std::optional<inventory::Table> data;
                if (sample || (pending && pending->page != Page::Startup)) {
                    try { result = sampler.Sample(stop); } catch (...) {}
                }
                if (pending && !stop.stop_requested()) {
                    try {
                        const ProcessSnapshot empty;
                        data = inventory::Read(pending->page, pending->language, result ? *result : empty, stop);
                    } catch (...) {
                        data.emplace(); data->page = pending->page; data->error = ERROR_GEN_FAILURE;
                    }
                    lock.lock();
                    if (!stop.stop_requested() && pending->ticket == ticket) {
                        resultTable = std::move(data);
                        PostMessageW(window, inventoryReady, 0, 0);
                    }
                    lock.unlock();
                }
                if (!sample || stop.stop_requested()) continue;
                try { if (result) result->performance = performance.Sample(); } catch (...) {}
                lock.lock();
                if (active && generation == current) {
                    workerFailed = !result;
                    completed = std::move(result);
                    PostMessageW(window, snapshotReady, 0, 0);
                }
            }
            if (SUCCEEDED(com)) CoUninitialize();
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
                // Keep session history; rate baselines reset on resume.
            }
        }
        if (!IsWindowVisible(window) || IsIconic(window)) {
            std::lock_guard lock(mutex);
            ++ticket; job.reset(); resultTable.reset(); loading = false; nextRead = 0;
        } else if (!nextRead) RequestTable();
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
        summaryBackground = CreateSolidBrush(settingsTheme::highContrast ? Surface() : card);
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
        const int width = std::min(1200L, monitor.rcWork.right - monitor.rcWork.left);
        const int height = std::min(760L, monitor.rcWork.bottom - monitor.rcWork.top);
        window = CreateWindowExW(WS_EX_APPWINDOW, taskWindowClass, T(L"Nuvio 任务管理器", L"Nuvio Task Manager"),
            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2,
            monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - height) / 2, width, height,
            nullptr, nullptr, type.hInstance, this);
        if (!window) throw std::runtime_error("Task manager window creation failed");
        const int scaledWidth = std::min(MulDiv(1200, static_cast<int>(GetDpiForWindow(window)), 96),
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
        grid = child(WC_LISTVIEWW, L"", LVS_REPORT | LVS_OWNERDATA | LVS_OWNERDRAWFIXED | LVS_SINGLESEL | LVS_SHOWSELALWAYS, InventoryList);
        for (const auto view : {list, grid}) {
            ListView_SetExtendedListViewStyle(view, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
            for (int i = 0; i < (view == list ? 5 : 6); ++i) {
                LVCOLUMNW col{};
                col.mask = LVCF_WIDTH | LVCF_FMT;
                col.cx = 100; col.fmt = view == list && i ? LVCFMT_RIGHT : LVCFMT_LEFT;
                ListView_InsertColumn(view, i, &col);
            }
            SetWindowTheme(view, L"DarkMode_Explorer", nullptr);
            SetWindowTheme(ListView_GetHeader(view), L"DarkMode_ItemsView", nullptr);
            SetWindowSubclass(view, ListProc, 1, reinterpret_cast<DWORD_PTR>(this));
        }
        for (int id = All; id <= RankLast; ++id) {
            if (id == CopyPath || id == InventoryList || id == PerformanceSummary) continue;
            const auto button = child(L"BUTTON", L"", BS_OWNERDRAW, id);
            if (std::find(tabs.begin(), tabs.end(), id) != tabs.end()) glass::StyleControl(button);
        }
        const HWND summary = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, PerformanceSummary);
        SetWindowLongPtrW(summary, GWL_STYLE, GetWindowLongPtrW(summary, GWL_STYLE) & ~WS_TABSTOP);
        BOOL dark = !settingsTheme::highContrast;
        DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        UpdateLanguage();
    }
    void SetPageVisibility() {
        const auto show = [&](int id, bool on) {
            const auto ctrl = GetDlgItem(window, id);
            ShowWindow(ctrl, on ? SW_SHOWNA : SW_HIDE);
            if (on) InvalidateRect(ctrl, nullptr, FALSE);
        };
        const bool proc = page == Page::Processes, perf = page == Page::Performance;
        show(Search, !perf);
        for (int id : {All, Apps, ViewList, ViewTree, ViewDistribution, Details, Activate, Folder, End}) show(id, proc);
        show(Processes, ShowRows() && !Distribution());
        show(InventoryList, InventoryPage());
        for (int id : {MetricCpu, MetricMemory, MetricDisk, MetricNetwork, MetricGpu, NavHistory}) show(id, perf);
        show(PerformanceSummary, perf && !historyMode);
        for (int id : {GroupAll, GroupActive, GroupInactive, CopyItem, Inspect}) show(id, InventoryPage());
        for (int id : {ProtocolAll, ProtocolTcp, ProtocolUdp}) show(id, page == Page::Ports);
        for (int id : {StartSvc, StopSvc, RestartSvc}) show(id, page == Page::Services);
        show(LocateOwner, page == Page::Ports || page == Page::Services);
        show(WindowsSettings, page == Page::Startup || page == Page::Services);
        show(ToggleStartup, page == Page::Startup);
        for (int id : {UsageCpu, UsageMemory, UsageIo}) show(id, Distribution() && ShowRows());
        for (int id : tabs) InvalidateRect(GetDlgItem(window, id), nullptr, FALSE);
        SetWindowTextW(GetDlgItem(window, Details), DetailsVisible() ? T(L"收起详情", L"Hide details") : T(L"查看详情", L"Show details"));
        LayoutRanks();
        UpdatePerformanceSummary(); UpdateButtons();
        InvalidateRect(window, nullptr, FALSE);
    }
    void UpdatePerformanceSummary() {
        if (page == Page::Performance && !historyMode)
            SetWindowTextW(GetDlgItem(window, PerformanceSummary), taskui::ResourceSummary(snapshot, resource, language).c_str());
    }
    std::array<const wchar_t*, 6> Headings() const {
        if (page == Page::Startup) return {T(L"启动项", L"Startup app"), T(L"状态", L"Status"), T(L"范围", L"Scope"),
            T(L"来源", L"Source"), T(L"启动命令 / 位置", L"Command / Location"), L""};
        if (page == Page::Services) return {T(L"显示名称", L"Display name"), T(L"服务名称", L"Service name"), L"PID",
            T(L"状态", L"Status"), T(L"启动类型", L"Start type"), T(L"描述", L"Description")};
        return {T(L"所属进程", L"Process"), L"PID", T(L"协议", L"Protocol"), T(L"本地地址与端口", L"Local endpoint"),
            T(L"远程地址与端口", L"Remote endpoint"), T(L"状态", L"State")};
    }
    void UpdatePageText() {
        changing = true;
        SetWindowTextW(search, InventoryPage() ? Filter().query.c_str() : query.c_str());
        changing = false;
        const auto cue = page == Page::Startup ? T(L"搜索启动项、命令或来源", L"Search apps, commands or sources") :
            page == Page::Services ? T(L"搜索服务名、描述或 PID", L"Search services, descriptions or PID") :
            page == Page::Ports ? T(L"搜索端口、进程、地址或 PID", L"Search ports, processes, addresses or PID") :
            T(L"搜索进程、PID、路径或窗口标题", L"Search processes, PID, path or window title");
        SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
        if (!InventoryPage()) return;
        SetWindowTextW(GetDlgItem(window, GroupActive), page == Page::Startup ? T(L"已启用", L"Enabled") :
            page == Page::Services ? T(L"运行中", L"Running") : T(L"监听 / 绑定", L"Listen / Bound"));
        SetWindowTextW(GetDlgItem(window, GroupInactive), page == Page::Startup ? T(L"已禁用", L"Disabled") :
            page == Page::Services ? T(L"已停止", L"Stopped") : T(L"已连接", L"Established"));
        SetWindowTextW(GetDlgItem(window, WindowsSettings), page == Page::Startup ? T(L"启动设置", L"Startup settings") : T(L"服务管理器", L"Services console"));
        const auto headings = Headings();
        for (int i = 0; i < 6; ++i) {
            LVCOLUMNW col{}; col.mask = LVCF_TEXT;
            col.pszText = const_cast<wchar_t*>(headings[i]); ListView_SetColumn(grid, i, &col);
        }
    }
    void UpdateLanguage() {
        if (!window) return;
        SetWindowTextW(window, T(L"Nuvio 任务管理器", L"Nuvio Task Manager"));
        const std::pair<int, const wchar_t*> labels[]{
            {All, T(L"全部", L"All")}, {Apps, T(L"窗口应用", L"Apps")},
            {Pause, paused ? T(L"继续", L"Resume") : T(L"暂停", L"Pause")},
            {Refresh, T(L"刷新", L"Refresh")}, {Activate, T(L"切换窗口", L"Switch to")},
            {Folder, T(L"文件位置", L"File location")}, {End, T(L"结束进程", L"End process")},
            {NavProcesses, T(L"进程", L"Processes")}, {NavPerformance, T(L"性能", L"Performance")},
            {NavHistory, T(L"会话历史", L"Session history")},
            {MetricCpu, L"CPU"}, {MetricMemory, T(L"内存", L"Memory")}, {MetricDisk, T(L"磁盘", L"Disk")},
            {MetricNetwork, T(L"网络", L"Network")}, {MetricGpu, L"GPU"},
            {ViewList, T(L"列表", L"List")}, {ViewTree, T(L"进程树", L"Tree")},
            {ViewDistribution, T(L"资源分布", L"Usage")}, {NavStartup, T(L"启动", L"Startup")},
            {NavServices, T(L"服务", L"Services")}, {NavPorts, T(L"端口占用", L"Ports")},
            {GroupAll, T(L"全部", L"All")}, {ProtocolAll, T(L"全部协议", L"All protocols")}, {ProtocolTcp, L"TCP"}, {ProtocolUdp, L"UDP"},
            {StartSvc, T(L"启动", L"Start")}, {StopSvc, T(L"停止", L"Stop")}, {RestartSvc, T(L"重新启动", L"Restart")},
            {LocateOwner, T(L"转到进程", L"Go to process")}, {Inspect, T(L"详情", L"Details")}, {CopyItem, T(L"复制", L"Copy")},
            {UsageCpu, L"CPU"}, {UsageMemory, T(L"内存", L"Memory")}, {UsageIo, L"I/O"}
        };
        for (const auto& [id, label] : labels) SetWindowTextW(GetDlgItem(window, id), label);
        const wchar_t* names[]{T(L"进程", L"Process"), L"PID", L"CPU", T(L"内存 · MiB", L"MiB"), L"I/O"};
        for (int i = 0; i < 5; ++i) {
            LVCOLUMNW col{}; col.mask = LVCF_TEXT;
            col.pszText = const_cast<wchar_t*>(names[i]); ListView_SetColumn(list, i, &col);
        }
        UpdatePageText();
        Layout();
    }
    static LRESULT CALLBACK ListProc(HWND control, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR parameter) {
        auto* self = reinterpret_cast<Impl*>(parameter);
        if (control == self->list && message == WM_LBUTTONDOWN && self->processView == ProcessView::Tree) {
            LVHITTESTINFO hit{};
            hit.pt = {GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            const int index = ListView_HitTest(control, &hit);
            if (index >= 0 && static_cast<std::size_t>(index) < self->rows.size()) {
                const auto pos = static_cast<std::size_t>(index);
                const int x = self->Px(14 + static_cast<int>(std::min(6u, self->depths[pos])) * 16);
                if (std::abs(hit.pt.x - x) <= self->Px(10) && self->branches[pos]) {
                    self->Fold(index); return 0;
                }
            }
        }
        if (message == WM_NOTIFY) {
            auto* header = reinterpret_cast<NMHDR*>(lparam);
            if (header->hwndFrom == ListView_GetHeader(control) && header->code == NM_CUSTOMDRAW) return self->Notify(header);
        }
        if (message == WM_NCDESTROY) RemoveWindowSubclass(control, ListProc, 1);
        return DefSubclassProc(control, message, wparam, lparam);
    }
    void Layout() {
        if (!list || !grid || !GetDlgItem(window, RankLast)) return;
        RECT client{}; GetClientRect(window, &client);
        const int width = MulDiv(client.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(client.bottom, 96, GetDpiForWindow(window));
        const auto place = [&](int id, int x, int y, int w, int h) {
            SetWindowPos(GetDlgItem(window, id), nullptr, Px(x), Px(y), Px(std::max(1, w)), Px(std::max(1, h)), SWP_NOZORDER | SWP_NOACTIVATE);
        };
        wideDetails = width >= 1060 && height >= 650;
        const int searchWidth = std::min(490, width - 440);
        place(Search, (width - searchWidth) / 2 + 32, 19, searchWidth - 48, 21);
        place(Pause, width - 192, 12, 82, 32); place(Refresh, width - 102, 12, 82, 32);
        int tabLeft = 20;
        for (const int id : tabs) {
            wchar_t label[64]{};
            GetWindowTextW(GetDlgItem(window, id), label, static_cast<int>(std::size(label)));
            const int tabWidth = 46 + static_cast<int>(std::ceil(glass::TextWidth(label, glass::Font::Emphasis)));
            place(id, tabLeft, tabTop, tabWidth, tabHeight);
            tabLeft += tabWidth + 4;
        }
        const auto tool = [&](int id, int x, int w) { place(id, x, toolbarTop, w, 32); };
        tool(ViewList, 20, 60); tool(ViewTree, 82, 72); tool(ViewDistribution, 156, 90);
        tool(All, 260, 54); tool(Apps, 316, 86);
        tool(Details, width - 394, 98); tool(Activate, width - 290, 78);
        tool(Folder, width - 206, 90); tool(End, width - 110, 90);
        place(Processes, 20, processTop, width - (DetailsVisible() && wideDetails ? 354 : 40), height - processTop - footer);
        const int right = width - (wideDetails && DetailsVisible() ? 334 : 20);
        for (int i = 0; i < 3; ++i) place(UsageCpu + i, right - 222 + i * 70, processTop + 10, 68, 28);
        const int metricWidth = (width - 196) / 5;
        for (int i = 0; i < 5; ++i) tool(MetricCpu + i, 20 + i * (metricWidth + 4), metricWidth);
        tool(NavHistory, width - 150, 130);
        place(PerformanceSummary, 40, height - 114, width - 80, 54);
        place(InventoryList, 20, tableTop, width - 40, height - tableTop - footer);
        tool(GroupAll, 20, 54); tool(GroupActive, 76, 108); tool(GroupInactive, 186, 104);
        tool(ProtocolAll, 304, 106); tool(ProtocolTcp, 412, 54); tool(ProtocolUdp, 468, 54);
        tool(Inspect, width - 82, 62); tool(CopyItem, width - 150, 62);
        tool(LocateOwner, width - 266, 110); tool(ToggleStartup, width - 256, 100);
        tool(RestartSvc, width - 350, 78); tool(StopSvc, width - 418, 62); tool(StartSvc, width - 486, 62);
        const int available = Px(right - 20) - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(window)) - 2;
        const int cols[]{std::max(Px(172), available - Px(372)), Px(74), Px(80), Px(108), Px(110)};
        for (int i = 0; i < 5; ++i) ListView_SetColumnWidth(list, i, cols[i]);
        if (InventoryPage()) LayoutInventory();
        const HFONT old = font;
        font = CreateFontW(-Px(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        for (HWND control = GetWindow(window, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT))
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        if (old) DeleteObject(old);
        for (auto view : {list, grid}) {
            ListView_SetBkColor(view, Surface()); ListView_SetTextBkColor(view, Surface()); ListView_SetTextColor(view, TextColor());
        }
        SetPageVisibility();
    }
    void LayoutInventory() {
        RECT client{}; GetClientRect(window, &client);
        const int width = MulDiv(client.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(client.bottom, 96, GetDpiForWindow(window));
        const bool startup = page == Page::Startup;
        SetWindowPos(GetDlgItem(window, WindowsSettings), nullptr, Px(startup ? width - 398 : 20),
            Px(startup ? toolbarTop : height - 36), Px(136), Px(startup ? 32 : 28), SWP_NOZORDER | SWP_NOACTIVATE);
        const int flexible = width - 60 - 324;
        std::array<int, 6> sizes{};
        if (page == Page::Startup) sizes = {flexible / 3, 94, 106, 124, flexible - flexible / 3, 0};
        else if (page == Page::Services) sizes = {flexible * 36 / 100, flexible * 28 / 100, 72, 116, 136, flexible * 36 / 100};
        else sizes = {flexible * 34 / 100, 78, 96, flexible * 33 / 100 + 18, flexible * 33 / 100 + 18, 114};
        for (int i = 0; i < 6; ++i) ListView_SetColumnWidth(grid, i, Px(sizes[static_cast<std::size_t>(i)]));
    }
    void BindTable(bool restore = true) {
        auto& f = Filter();
        auto next = inventory::Select(table, f);
        updating = true;
        visible = std::move(next);
        ListView_SetItemCountEx(grid, static_cast<int>(visible.size()), LVSICF_NOSCROLL);
        ListView_SetItemState(grid, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        const auto found = std::find_if(visible.begin(), visible.end(), [&](auto index) { return table.items[index].key == f.selected; });
        if (found != visible.end()) {
            const int index = static_cast<int>(found - visible.begin());
            ListView_SetItemState(grid, index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            if (!restore) ListView_EnsureVisible(grid, index, FALSE);
        } else if (!loading) f.selected.clear();
        updating = false;
        UpdateButtons();
        InvalidateRect(ListView_GetHeader(grid), nullptr, TRUE);
        InvalidateRect(grid, nullptr, FALSE);
        InvalidateRect(window, nullptr, FALSE);
    }
    void Navigate(Page next) {
        {
            std::lock_guard lock(mutex);
            ++ticket; job.reset(); resultTable.reset();
        }
        page = next; feedback.clear(); loading = false; nextRead = 0;
        visible.clear(); table = {}; table.page = page;
        if (InventoryPage()) RequestTable();
        {
            // The inventory pages share a list. Publish the new header, rows and controls together.
            glass::PageUpdate update(window);
            UpdatePageText();
            if (InventoryPage()) { LayoutInventory(); BindTable(); }
            else if (page == Page::Processes) Rebuild();
            SetPageVisibility();
        }
        SetFocus(GetDlgItem(window, tabs[static_cast<std::size_t>(page)]));
    }
    void LayoutRanks() {
        RECT client{}; GetClientRect(window, &client);
        const int width = MulDiv(client.right, 96, GetDpiForWindow(window));
        const int height = MulDiv(client.bottom, 96, GetDpiForWindow(window));
        const int top = processTop + 48;
        const int usable = std::max(0, height - top - footer - 8);
        const int count = std::min({8, usable / 29, static_cast<int>(ranking.size())});
        const int rowHeight = count ? std::min(56, usable / count) : 0;
        for (int i = 0; i < 8; ++i) {
            HWND button = GetDlgItem(window, RankFirst + i);
            if (!Distribution() || !ShowRows() || i >= count) { ShowWindow(button, SW_HIDE); continue; }
            const auto& process = snapshot.processes[ranking[static_cast<std::size_t>(i)]];
            const auto caption = process.name + L" · PID " + std::to_wstring(process.identity.pid) + L" · " + UsageLabel(process);
            SetWindowTextW(button, caption.c_str());
            SetWindowPos(button, nullptr, Px(30), Px(top + i * rowHeight), Px(width - (wideDetails && DetailsVisible() ? 374 : 60)),
                Px(rowHeight), SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
            InvalidateRect(button, nullptr, FALSE);
        }
    }
    std::wstring UsageLabel(const ProcessReading& value) const {
        if (usage == ProcessColumn::Io && value.ioBytesPerSecond && *value.ioBytesPerSecond < 1048576)
            return Number(*value.ioBytesPerSecond / 1024, L" KiB/s");
        return CellText(value, static_cast<int>(usage)) + (usage == ProcessColumn::Memory ? L" MiB" : L"");
    }
    void Fold(int index) {
        if (index < 0 || static_cast<std::size_t>(index) >= rows.size() || !branches[static_cast<std::size_t>(index)]) return;
        const auto id = snapshot.processes[rows[static_cast<std::size_t>(index)]].identity;
        const auto key = std::pair{id.pid, id.created};
        if (!folded.erase(key)) folded.insert(key);
        selected = id; Rebuild(); SetFocus(list);
    }
    void TreeRows() {
        const auto& values = snapshot.processes;
        std::map<DWORD, std::size_t> present;
        for (auto index : rows) present.emplace(values[index].identity.pid, index);
        std::vector<std::vector<std::size_t>> children(values.size());
        std::vector<std::size_t> roots;
        for (auto index : rows) {
            const auto& child = values[index];
            const auto parent = present.find(child.parentPid);
            if (child.parentPid && parent != present.end() && index != parent->second &&
                (!child.identity.created || values[parent->second].identity.created <= child.identity.created))
                children[parent->second].push_back(index);
            else roots.push_back(index);
        }
        std::vector<std::size_t> ordered;
        std::vector<bool> visited(values.size());
        struct Node { std::size_t index; unsigned depth; bool hidden; };
        std::vector<Node> stack;
        const auto visit = [&](std::size_t root) {
            stack.push_back({root, 0, false});
            while (!stack.empty()) {
                auto [index, depth, hidden] = stack.back(); stack.pop_back();
                if (visited[index]) continue;
                visited[index] = true;
                if (!hidden) {
                    ordered.push_back(index); depths.push_back(depth); branches.push_back(!children[index].empty());
                }
                const auto id = values[index].identity;
                const bool hideChildren = hidden || folded.contains({id.pid, id.created});
                for (auto it = children[index].rbegin(); it != children[index].rend(); ++it)
                    stack.push_back({*it, depth + 1, hideChildren});
            }
        };
        for (auto root : roots) visit(root);
        for (auto index : rows) if (!visited[index]) visit(index); // Cycles with unavailable creation times.
        rows = std::move(ordered);
    }
    void Rebuild() {
        rows = SelectProcesses(snapshot.processes, query, applicationsOnly, Distribution() ? usage : sort, Distribution() || descending);
        depths.clear(); branches.clear(); ranking.clear();
        if (processView == ProcessView::Tree) TreeRows();
        if (Distribution()) {
            for (auto index : rows) {
                if (ranking.size() == 8 || !Usage(snapshot.processes[index], usage)) break;
                ranking.push_back(index);
            }
        }
        updating = true;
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
        LayoutRanks(); UpdateButtons();
        InvalidateRect(list, nullptr, FALSE);
        InvalidateRect(window, nullptr, FALSE);
    }
    void UpdateButtons() {
        const auto enable = [&](int id, bool allowed) { EnableWindow(GetDlgItem(window, id), allowed); };
        if (InventoryPage()) {
            const auto* r = Current();
            const bool start = r && r->state == SERVICE_STOPPED && !r->disabled;
            const bool stop = r && r->state == SERVICE_RUNNING && r->canStop;
            enable(StartSvc, !busy && start); enable(StopSvc, !busy && stop); enable(RestartSvc, !busy && stop && !r->disabled);
            enable(ToggleStartup, !busy && r && r->startup && r->startup->enabled.has_value());
            SetWindowTextW(GetDlgItem(window, ToggleStartup), r && r->group == 1 ? T(L"禁用", L"Disable") : T(L"启用", L"Enable"));
            enable(LocateOwner, r && r->owner.created); enable(CopyItem, r); enable(Inspect, r);
            return;
        }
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
            if (!completed) { InvalidateRect(window, nullptr, FALSE); return; }
            snapshot = std::move(*completed); completed.reset();
        }
        taskui::HistoryPoint point{snapshot.performance.sampledAt, {}};
        for (int index = 0; index < 5; ++index) point.values[static_cast<std::size_t>(index)] = taskui::Reading(snapshot, static_cast<taskui::Resource>(index)).value;
        history.push_back(std::move(point));
        while (history.size() > 60) history.pop_front();
        if (page == Page::Processes) Rebuild();
        else {
            rows.clear(); ranking.clear();
            if (selected && !Selection()) selected.reset();
            if (page == Page::Performance) { UpdatePerformanceSummary(); InvalidateRect(window, nullptr, FALSE); }
        }
    }

    void Paint(HDC dc, const RECT& client) {
        const float scale = static_cast<float>(GetDpiForWindow(window)) / 96;
        const float width = static_cast<float>(client.right) / scale, height = static_cast<float>(client.bottom) / scale;
        const auto text = glass::Color(TextColor()), muted = glass::Color(Muted());
        glass::Canvas canvas(dc, client, GetDpiForWindow(window)); canvas.Clear(glass::Color(Surface()));
        canvas.Text(T(L"任务管理器", L"Task Manager"), D2D1::RectF(20, 8, 194, 49), text, glass::Font::Title);
        if (page != Page::Performance) {
            const float sw = std::min(490.f, width - 440), x = (width - sw) / 2;
            canvas.Rim(D2D1::RectF(x, 11, x + sw, 46), 7, glass::Color(GetFocus() == search ? Accent() : Muted(), .72f));
            canvas.Circle(x + 15, 26, 6, muted); canvas.Circle(x + 15, 26, 4.5f, glass::Color(Surface()));
            canvas.Line(x + 19, 30, x + 24, 35, muted, 1.5f);
        }
        canvas.Line(0, tabDivider, width, tabDivider, glass::Color(line));
        canvas.Line(0, height - 40, width, height - 40, glass::Color(line));
        const bool error = InventoryPage() ? table.error != 0 : failed;
        const auto state = error ? T(L"读取异常", L"Read error") : paused ? T(L"已暂停", L"Paused") :
            page == Page::Startup ? T(L"每 10 秒刷新", L"Every 10 s") : page == Page::Services ? T(L"每 4 秒刷新", L"Every 4 s") :
            page == Page::Ports ? T(L"每 2 秒刷新", L"Every 2 s") : T(L"每秒刷新", L"Every second");
        canvas.Circle(width - 121, height - 20, 3, glass::Color(error ? danger : paused ? Muted() : Accent()));
        canvas.Text(state, D2D1::RectF(width - 110, height - 40, width - 8, height), muted, glass::Font::Detail);
        std::wstring status;
        if (InventoryPage()) {
            const auto count = std::count_if(table.items.begin(), table.items.end(), [](const auto& r) { return r.group == 1; });
            status = std::to_wstring(visible.size()) + L" / " + std::to_wstring(table.items.size()) +
                (page == Page::Ports ? T(L" 个端点 · 监听或绑定 ", L" endpoints · Listening or bound ") :
                 page == Page::Services ? T(L" 项服务 · 运行中 ", L" services · Running ") : T(L" 个启动项 · 已启用 ", L" startup items · Enabled ")) + std::to_wstring(count);
            if (loading && table.items.empty()) status = T(L"正在读取…", L"Loading…");
            if (error) status += T(L" · 部分数据不可用，错误 ", L" · Incomplete data, error ") + std::to_wstring(table.error);
        } else if (page == Page::Performance) {
            if (historyMode) taskui::DrawHistory(canvas, snapshot, history, language, width, height);
            else taskui::DrawPerformance(canvas, snapshot, history, language, resource, width, height);
            status = T(L"当前会话 · 最近 60 秒", L"Current session · Last 60 seconds");
        } else {
            taskui::DrawOverview(canvas, snapshot, history, language, width);
            status = std::to_wstring(rows.size()) + T(L" 个进程", L" processes");
            if (const auto* target = Selection()) status += L"   ·   " + target->name + L"   PID " + std::to_wstring(target->identity.pid);
            if (Distribution() && ShowRows()) {
                canvas.Text(T(L"资源占用排行", L"Top processes"), D2D1::RectF(30, processTop, 310, processTop + 48), text, glass::Font::Section);
                if (ranking.empty()) canvas.Text(rows.empty() ? T(L"没有匹配的进程", L"No matching processes") : T(L"正在等待读数…", L"Waiting for readings…"),
                    D2D1::RectF(30, processTop + 54, 390, processTop + 98), muted);
            }
            if (DetailsVisible()) {
                const float left = wideDetails ? width - 320 : 20, top = processTop, bottom = height - footer;
                canvas.Round(D2D1::RectF(left, top, width - 20, bottom), 10, glass::Color(settingsTheme::highContrast ? Surface() : card));
                canvas.Rim(D2D1::RectF(left, top, width - 20, bottom), 10, glass::Color(line));
                const auto* process = Selection();
                canvas.Text(process ? T(L"进程详情", L"Process details") : T(L"本机概况", L"System overview"),
                    D2D1::RectF(left + 18, top + 10, width - 38, top + 46), text, glass::Font::Section);
                canvas.Line(left + 18, top + 49, width - 38, top + 49, glass::Color(line));
                const auto stat = [&](int i, const wchar_t* label, const std::wstring& value) {
                    const float y = top + 60 + 33.f * static_cast<float>(i);
                    if (y + 29 > bottom) return;
                    canvas.Text(label, D2D1::RectF(left + 18, y, left + 153, y + 29), muted, glass::Font::Body);
                    canvas.Text(value, D2D1::RectF(left + 150, y, width - 38, y + 29), text, glass::Font::Emphasis, DWRITE_TEXT_ALIGNMENT_TRAILING);
                };
                if (!process) {
                    DWORD threads = 0; int apps = 0;
                    for (const auto& r : snapshot.processes) { threads += r.threads; if (r.window) ++apps; }
                    stat(0, T(L"逻辑处理器", L"Logical CPUs"), std::to_wstring(snapshot.performance.logicalProcessors));
                    stat(1, T(L"物理内存", L"Physical RAM"), Number(static_cast<double>(snapshot.memoryTotal) / 1073741824, L" GiB"));
                    stat(2, T(L"进程", L"Processes"), std::to_wstring(snapshot.processes.size()));
                    stat(3, T(L"窗口应用", L"Windowed apps"), std::to_wstring(apps));
                    stat(4, T(L"线程", L"Threads"), std::to_wstring(threads));
                    stat(5, T(L"运行时间", L"Uptime"), Number(static_cast<double>(GetTickCount64()) / 3600000, T(L" 小时", L" h")));
                    if (bottom - top > 322) canvas.Text(T(L"选择进程查看路径、窗口和资源读数", L"Select a process to see its path, window and resource use."),
                        D2D1::RectF(left + 18, top + 290, width - 38, bottom - 8), muted, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_LEADING, true);
                } else {
                    canvas.Text(process->name, D2D1::RectF(left + 18, top + 56, width - 38, top + 86), text, glass::Font::Emphasis);
                    stat(1, L"PID", std::to_wstring(process->identity.pid)); stat(2, T(L"父 PID", L"Parent PID"), std::to_wstring(process->parentPid));
                    stat(3, T(L"线程", L"Threads"), std::to_wstring(process->threads)); stat(4, L"CPU", Percent(process->cpu));
                    stat(5, T(L"内存", L"Memory"), process->memory ? CellText(*process, 3) + L" MiB" : L"—"); stat(6, L"I/O", CellText(*process, 4));
                    if (bottom - top > 312) canvas.Text(process->title.empty() ? T(L"后台进程", L"Background process") : process->title,
                        D2D1::RectF(left + 18, top + 290, width - 38, top + 315), text, glass::Font::Detail);
                    if (bottom - top > 350) canvas.Text(process->path.empty() ? T(L"路径不可访问", L"Path unavailable") : process->path,
                        D2D1::RectF(left + 18, top + 324, width - 38, bottom - 12), muted, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_LEADING, true);
                }
            }
        }
        if (!feedback.empty()) status = feedback;
        canvas.Text(status, D2D1::RectF(page == Page::Services ? 172.f : 20.f, height - 40, width - 136, height), muted, glass::Font::Detail);
    }
    void DrawInventory(const DRAWITEMSTRUCT& item) {
        if (!InventoryPage() || item.itemID >= visible.size()) return;
        const auto& row = table.items[visible[item.itemID]];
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
        const auto statusColumn = page == Page::Startup ? 1u : page == Page::Services ? 3u : 5u;
        for (unsigned i = 0; i < row.cells.size(); ++i) {
            const float w = static_cast<float>(ListView_GetColumnWidth(grid, i)) / scale;
            if (w < 22) { left += w; continue; }
            auto color = foreground;
            float offset = 10;
            if (i == statusColumn) {
                if (!settingsTheme::highContrast) color = row.group == 1 ? RGB(110,220,169) : page == Page::Ports && row.group == 2 ? cyan : secondary;
                canvas.Circle(left + 13, height / 2, 3, glass::Color(color)); offset = 23;
            } else if (i == 0 && page != Page::Services && !row.path.empty()) {
                const auto icon = icons ? icons->Get({row.cells[0], row.path}, Px(20)) : nullptr;
                if (icon && icon->width) canvas.Image(*icon, D2D1::RectF(left + 10, height / 2 - 10, left + 30, height / 2 + 10));
                offset = 39;
            } else if (i > 0 && !settingsTheme::highContrast) color = secondary;
            canvas.Text(row.cells[i], D2D1::RectF(left + offset, 0, left + w - 7, height), glass::Color(color), i == 0 ? glass::Font::Emphasis : glass::Font::Body);
            left += w;
        }
        canvas.Line(10, height - 0.5f, width - 10, height - 0.5f, glass::Color(line, 0.45f));
        if (item.itemState & ODS_FOCUS) canvas.Rim(D2D1::RectF(1, 1, width - 1, height - 1), 2, glass::Color(Accent()));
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
        float indent = 0;
        if (processView == ProcessView::Tree) {
            const float x = 14 + 16.f * static_cast<float>(std::min(6u, depths[item.itemID]));
            indent = x + 2;
            const float y = height / 2;
            if (branches[item.itemID]) {
                const bool closed = folded.contains({process.identity.pid, process.identity.created});
                const auto color = glass::Color(foreground);
                canvas.Line(x - 4, y - (closed ? 4.f : 2.f), x + (closed ? 1.f : 0.f), y + (closed ? 0.f : 2.f), color, 1.5f);
                canvas.Line(x + (closed ? 1.f : 0.f), y + (closed ? 0.f : 2.f), x + (closed ? -4.f : 4.f), y + (closed ? 4.f : -2.f), color, 1.5f);
            } else if (depths[item.itemID]) canvas.Line(x - 3, y, x + 6, y, glass::Color(Muted()));
        }
        for (int column = 0; column < 5; ++column) {
            const float columnWidth = static_cast<float>(ListView_GetColumnWidth(list, column)) / scale;
            if (column == 0) {
                const IconSpec spec{process.name, process.path};
                const auto image = icons ? icons->Get(spec, Px(26)) : nullptr;
                const float imageLeft = 12 + indent, textLeft = 50 + indent;
                if (image && image->width) canvas.Image(*image, D2D1::RectF(imageLeft, (height - 26) / 2, imageLeft + 26, (height + 26) / 2));
                else canvas.Round(D2D1::RectF(imageLeft, (height - 26) / 2, imageLeft + 26, (height + 26) / 2), 7, glass::Color(line));
                canvas.Text(process.name, D2D1::RectF(textLeft, 4, columnWidth - 10, 27), glass::Color(foreground), glass::Font::Emphasis);
                const auto detail = process.title.empty() ? T(L"后台进程", L"Background process") : process.title.c_str();
                canvas.Text(detail, D2D1::RectF(textLeft, 26, columnWidth - 10, height - 3), glass::Color(chosen && settingsTheme::highContrast ? foreground : Muted()), glass::Font::Detail);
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
        const int id = static_cast<int>(item.CtlID);
        const bool focused = (item.itemState & ODS_FOCUS) != 0;
        if (id >= RankFirst && id <= RankLast) {
            const auto index = static_cast<std::size_t>(id - RankFirst);
            if (index >= ranking.size()) return;
            const auto& proc = snapshot.processes[ranking[index]];
            const bool chosen = selected && proc.identity == *selected;
            const double maxValue = Usage(snapshot.processes[ranking.front()], usage).value_or(0);
            const float fraction = maxValue > 0 ? static_cast<float>(Usage(proc, usage).value_or(0) / maxValue) : 0;
            const float start = width * .38f, end = width - 133, y = height / 2;
            const auto tint = settingsTheme::highContrast ? TextColor() : usage == ProcessColumn::Cpu ? cyan : usage == ProcessColumn::Memory ? purple : taskui::amber;
            if (chosen && !settingsTheme::highContrast) canvas.Clear(glass::Color(selection));
            if (chosen) canvas.Fill(D2D1::RectF(0, 3, 3, height - 3), glass::Color(Accent()));
            canvas.Text(proc.name, D2D1::RectF(12, 0, start - 76, height), glass::Color(TextColor()), glass::Font::Emphasis);
            canvas.Text(std::to_wstring(proc.identity.pid), D2D1::RectF(start - 74, 0, start - 12, height), glass::Color(Muted()), glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_TRAILING);
            canvas.Round(D2D1::RectF(start, y - 4, end, y + 4), 4, glass::Color(line));
            if (fraction > 0) canvas.Round(D2D1::RectF(start, y - 4, start + (end - start) * fraction, y + 4), 4, glass::Color(tint));
            canvas.Text(UsageLabel(proc), D2D1::RectF(end + 5, 0, width - 12, height), glass::Color(TextColor()), glass::Font::Body, DWRITE_TEXT_ALIGNMENT_TRAILING);
            if (focused) canvas.Rim(D2D1::RectF(1, 1, width - 1, height - 1), 4, glass::Color(Accent()));
            return;
        }
        const auto bounds = D2D1::RectF(1, 1, width - 1, height - 1);
        wchar_t label[96]{}; GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
        const bool pressed = (item.itemState & ODS_SELECTED) != 0;
        const auto tab = std::find(tabs.begin(), tabs.end(), id);
        if (tab != tabs.end()) {
            const auto target = static_cast<Page>(tab - tabs.begin());
            const bool activeTab = target == page, hot = glass::Hovered(item.hwndItem) || pressed;
            const auto tint = glass::Color(PageColor(target));
            if ((activeTab || hot) && !settingsTheme::highContrast)
                canvas.Round(bounds, 6, glass::Alpha(tint, pressed ? .20f : activeTab ? .12f : .07f));
            if (activeTab) canvas.Round(D2D1::RectF(12, height - 2.5f, width - 12, height), 1.25f, tint);
            TabIcon(canvas, target, height / 2, tint);
            canvas.Text(label, D2D1::RectF(34, 0, width - 4, height),
                activeTab ? tint : glass::Color(hot ? TextColor() : Muted()), glass::Font::Emphasis);
            if (focused && !(item.itemState & ODS_NOFOCUSRECT)) canvas.Rim(bounds, 6, glass::Color(TextColor()));
            return;
        }
        const bool checked = (id == All && !applicationsOnly) || (id == Apps && applicationsOnly) ||
            (id == NavHistory && historyMode) || (id == Details && DetailsVisible()) ||
            (id >= ViewList && id <= ViewDistribution && id - ViewList == static_cast<int>(processView)) ||
            (id >= UsageCpu && id <= UsageIo && id - UsageCpu == static_cast<int>(usage) - static_cast<int>(ProcessColumn::Cpu)) ||
            (id >= GroupAll && id <= GroupInactive && id - GroupAll == Filter().group) ||
            (id >= ProtocolAll && id <= ProtocolUdp && id - ProtocolAll == Filter().protocol) ||
            (!historyMode && id >= MetricCpu && id <= MetricGpu && id - MetricCpu == static_cast<int>(resource));
        const bool enabled = IsWindowEnabled(item.hwndItem) != FALSE;
        const auto tint = id >= MetricCpu && id <= MetricGpu ? taskui::ResourceColor(resource) :
            id >= UsageCpu && id <= UsageIo ? taskui::ResourceColor(static_cast<taskui::Resource>(id - UsageCpu)) : PageColor(page);
        const auto color = !enabled ? Muted() : (id == End || id == StopSvc) && !settingsTheme::highContrast ? danger : checked ? tint : TextColor();
        if (!settingsTheme::highContrast) {
            canvas.Round(bounds, 6, glass::Color(card));
            if (checked || pressed) canvas.Round(bounds, 6, glass::Color(tint, pressed ? .20f : .12f));
        }
        if (checked || settingsTheme::highContrast) canvas.Rim(bounds, 6, glass::Color(checked ? tint : TextColor()), checked && settingsTheme::highContrast ? 2.f : 1.f);
        canvas.Text(label, bounds, glass::Color(color), checked ? glass::Font::Emphasis : glass::Font::Body, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (focused && !(item.itemState & ODS_NOFOCUSRECT)) canvas.Rim(D2D1::RectF(3, 3, width - 3, height - 3), 4, glass::Color(TextColor()));
    }

    void Error(const wchar_t* text) { feedback = text; InvalidateRect(window, nullptr, FALSE); }
    void CopyText(const std::wstring& value) {
            const SIZE_T size = (value.size() + 1) * sizeof(wchar_t);
            const HGLOBAL text = GlobalAlloc(GMEM_MOVEABLE, size);
            if (!text) return;
            void* buffer = GlobalLock(text);
            if (!buffer) { GlobalFree(text); return; }
            memcpy(buffer, value.c_str(), size);
            GlobalUnlock(text);
            bool copied = false;
            if (OpenClipboard(window)) {
                if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, text)) copied = true;
                CloseClipboard();
            }
            if (!copied) GlobalFree(text);
            Error(copied ? T(L"已复制", L"Copied") : T(L"复制失败", L"Copy failed"));
    }
    void RevealProcess(ProcessIdentity id) {
        const std::unique_ptr<void, decltype(&CloseHandle)> handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id.pid), CloseHandle);
        if (!handle || !MatchesProcessIdentity(handle.get(), id)) {
            Error(T(L"进程已退出或无法访问", L"Process exited or access denied")); RequestTable(); return;
        }
        selected = id; query.clear(); applicationsOnly = false; compactDetails = false;
        processView = ProcessView::List;
        Navigate(Page::Processes);
        if (!selected) { Error(T(L"请刷新后重试", L"Refresh and try again")); return; }
        ListView_EnsureVisible(list, ListView_GetNextItem(list, -1, LVNI_SELECTED), FALSE);
        SetFocus(list);
    }
    void TableCommand(int command) {
        if (command >= GroupAll && command <= ProtocolUdp) {
            if (command <= GroupInactive) Filter().group = command - GroupAll;
            else Filter().protocol = command - ProtocolAll;
            feedback.clear(); BindTable(false); SetPageVisibility(); return;
        }
        if (command == WindowsSettings && page != Page::Ports) {
            std::wstring path = L"ms-settings:startupapps";
            if (page == Page::Services) {
                wchar_t system[MAX_PATH]{};
                const auto length = GetSystemDirectoryW(system, MAX_PATH);
                if (!length || length >= MAX_PATH) return;
                path = std::wstring(system) + L"\\services.msc";
            }
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
                Error(T(L"无法打开系统工具", L"Cannot open system tool"));
            return;
        }
        const auto* current = Current();
        if (!current) return;
        const auto item = *current;
        if (command == LocateOwner) { RevealProcess(item.owner); return; }
        if (command == Inspect || command == CopyItem) {
            std::wstring value;
            const auto labels = Headings();
            for (std::size_t i = 0; i < labels.size(); ++i) {
                if (*labels[i]) value += std::wstring(labels[i]) + L":  " + item.cells[i] + L"\r\n";
            }
            if (!item.path.empty() && !item.startup) value += T(L"路径:  ", L"Path:  ") + item.path;
            if (command == CopyItem) CopyText(value);
            else MessageBoxW(window, value.c_str(), T(L"详细信息", L"Details"), MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (command < ToggleStartup || command > RestartSvc || busy || !IsWindowEnabled(GetDlgItem(window, command))) return;
        if (page != (command == ToggleStartup ? Page::Startup : Page::Services)) return;
        const auto action = static_cast<inventory::Action>(command - ToggleStartup);
        wchar_t label[64]{};
        GetWindowTextW(GetDlgItem(window, command), label, 64);
        const auto prompt = std::wstring(label) + L" “" + item.cells[0] + L"” ?\r\n\r\n" +
            (item.startup ? item.cells[2] + L" · " + item.cells[3] + L"\r\n" + item.cells[4] : item.key +
                (command == StartSvc ? L"" : T(L"\r\n依赖此服务的功能可能暂时不可用。", L"\r\nDependent features may become unavailable.")));
        if (MessageBoxW(window, prompt.c_str(), label, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        actionWorker = std::jthread([hwnd = window, item, action, source = page] {
            DWORD error = ERROR_GEN_FAILURE;
            try { error = inventory::Apply(item, action); } catch (...) {}
            PostMessageW(hwnd, actionReady, error, static_cast<LPARAM>(source));
        });
        busy = true; UpdateButtons(); Error(T(L"正在处理…", L"Working…"));
    }
    void Execute(int command) {
        const auto it = std::find(tabs.begin(), tabs.end(), command);
        if (it != tabs.end()) {
            historyMode = false; Navigate(static_cast<Page>(it - tabs.begin())); return;
        }
        if (command == Pause || command == Refresh) {
            paused = command == Pause && !paused;
            SetActive();
            SetWindowTextW(GetDlgItem(window, Pause), paused ? T(L"继续", L"Resume") : T(L"暂停", L"Pause"));
            InvalidateRect(window, nullptr, FALSE);
            if (!paused) { Request(); RequestTable(); }
            return;
        }
        if (InventoryPage()) { TableCommand(command); return; }
        if (page == Page::Performance) {
            if (command == NavHistory) historyMode = !historyMode;
            else if (command >= MetricCpu && command <= MetricGpu) {
                historyMode = false; resource = static_cast<taskui::Resource>(command - MetricCpu);
            }
            SetPageVisibility(); return;
        }
        if (command >= RankFirst && command <= RankLast && Distribution()) {
            const auto index = static_cast<std::size_t>(command - RankFirst);
            if (index < ranking.size()) { selected = snapshot.processes[ranking[index]].identity; feedback.clear(); Rebuild(); }
            return;
        }
        if (command >= UsageCpu && command <= UsageIo) {
            usage = static_cast<ProcessColumn>(static_cast<int>(ProcessColumn::Cpu) + command - UsageCpu);
            Rebuild(); SetPageVisibility(); return;
        }
        if (command >= ViewList && command <= ViewDistribution) {
            processView = static_cast<ProcessView>(command - ViewList);
            compactDetails = false;
            Rebuild(); Layout(); SetFocus(GetDlgItem(window, command));
            const int position = ListView_GetNextItem(list, -1, LVNI_SELECTED);
            if (position >= 0 && IsWindowVisible(list)) ListView_EnsureVisible(list, position, FALSE);
            return;
        }
        if (command == Details) {
            if (wideDetails) detailsRequested = !detailsRequested; else compactDetails = !compactDetails;
            Layout(); SetFocus(GetDlgItem(window, Details)); return;
        }
        if (command == All || command == Apps) {
            applicationsOnly = command == Apps; compactDetails = false; feedback.clear(); Rebuild(); Layout(); return;
        }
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
            CopyText(process.path);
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
    LRESULT GridNotify(NMHDR* header) {
        if (!InventoryPage()) return 0;
        switch (header->code) {
        case LVN_GETEMPTYMARKUP: {
            auto* empty = reinterpret_cast<NMLVEMPTYMARKUP*>(header);
            empty->dwFlags = EMF_CENTERED;
            const auto message = loading ? T(L"正在读取…", L"Loading…") : table.error && table.items.empty() ?
                T(L"读取失败，请刷新重试", L"Unable to read. Try Refresh") : T(L"没有匹配的项目", L"No matching items");
            lstrcpynW(empty->szMarkup, message, static_cast<int>(std::size(empty->szMarkup))); return TRUE;
        }
        case LVN_GETDISPINFOW: {
            auto& info = reinterpret_cast<NMLVDISPINFOW*>(header)->item;
            if ((info.mask & LVIF_TEXT) && static_cast<std::size_t>(info.iItem) < visible.size() && info.iSubItem >= 0 && info.iSubItem < 6) {
                const auto& s = table.items[visible[static_cast<std::size_t>(info.iItem)]].cells[static_cast<std::size_t>(info.iSubItem)];
                lstrcpynW(info.pszText, s.c_str(), info.cchTextMax);
            }
            break;
        }
        case LVN_ITEMCHANGED:
            if (!updating) {
                const auto* r = Current(); Filter().selected = r ? r->key : L"";
                feedback.clear(); UpdateButtons(); InvalidateRect(window, nullptr, FALSE);
            }
            break;
        case LVN_COLUMNCLICK: {
            auto& f = Filter();
            const int column = reinterpret_cast<NMLISTVIEW*>(header)->iSubItem;
            f.descending = f.column == column && !f.descending; f.column = column;
            BindTable(false); break;
        }
        case NM_DBLCLK:
            if (reinterpret_cast<NMITEMACTIVATE*>(header)->iItem >= 0) TableCommand(page == Page::Ports && Current() && Current()->owner.created ? LocateOwner : Inspect);
            break;
        }
        return 0;
    }
    LRESULT Notify(NMHDR* header) {
        const bool gridHeader = grid && header->hwndFrom == ListView_GetHeader(grid);
        if ((gridHeader || header->hwndFrom == ListView_GetHeader(list)) && header->code == NM_CUSTOMDRAW) {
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
                if (draw->dwItemSpec == static_cast<DWORD_PTR>(gridHeader ? Filter().column : static_cast<int>(sort))) caption += (gridHeader ? Filter().descending : descending) ? L"  ↓" : L"  ↑";
                RECT rect = draw->rc; rect.left += Px(12); rect.right -= Px(12);
                DrawTextW(draw->hdc, caption.c_str(), -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | (!gridHeader && draw->dwItemSpec ? DT_RIGHT : DT_LEFT));
                return CDRF_SKIPDEFAULT;
            }
        }
        if (header->hwndFrom == grid) return GridNotify(header);
        if (header->hwndFrom != list || page != Page::Processes) return 0;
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
        case WM_TIMER: if (wparam == sampleTimer) { Request(); RequestTable(false); } return 0;
        case inventoryReady: {
            {
                std::lock_guard lock(mutex);
                if (!resultTable || resultTable->page != page) return 0;
                table = std::move(*resultTable); resultTable.reset(); loading = false;
            }
            BindTable(); return 0;
        }
        case actionReady: {
            busy = false; UpdateButtons();
            if (wparam) {
                wchar_t reason[512]{};
                FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, static_cast<DWORD>(wparam), 0, reason, 512, nullptr);
                const auto messageText = std::wstring(reason) + L" (" + std::to_wstring(wparam) + L")";
                Error(messageText.c_str());
            } else if (page == static_cast<Page>(lparam)) Error(T(L"操作请求已提交", L"Request submitted"));
            RequestTable(); return 0;
        }
        case WM_WINDOWPOSCHANGED: SetActive(); break;
        case snapshotReady: Receive(); return 0;
        case iconReady: if (icons) icons->AcknowledgeNotifications(); InvalidateRect(list, nullptr, FALSE); InvalidateRect(grid, nullptr, FALSE); return 0;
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
            if (item.CtlID == Processes) DrawRow(item); else if (item.CtlID == InventoryList) DrawInventory(item); else DrawButton(item);
            return TRUE;
        }
        case WM_MEASUREITEM: {
            auto* item = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
            if (glass::MeasureMenu(item)) return TRUE;
            if (item->CtlID == Processes || item->CtlID == InventoryList) { item->itemHeight = static_cast<UINT>(Px(item->CtlID == Processes ? 48 : 38)); return TRUE; }
            break;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            settingsTheme::RefreshPalette();
            if (background) DeleteObject(background);
            background = CreateSolidBrush(Surface());
            if (summaryBackground) DeleteObject(summaryBackground);
            summaryBackground = CreateSolidBrush(settingsTheme::highContrast ? Surface() : card);
            Layout();
            return 0;
        case WM_CTLCOLORBTN:
            // Owner-drawn buttons already fill their bounds. Do not erase them with COLOR_BTNFACE first.
            return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
        case WM_CTLCOLORSTATIC:
            if (GetDlgCtrlID(reinterpret_cast<HWND>(lparam)) == PerformanceSummary) {
                const HDC dc = reinterpret_cast<HDC>(wparam);
                SetTextColor(dc, Muted()); SetBkColor(dc, settingsTheme::highContrast ? Surface() : card);
                return reinterpret_cast<LRESULT>(summaryBackground);
            }
            break;
        case WM_CTLCOLOREDIT: {
            const HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, TextColor()); SetBkColor(dc, Surface()); return reinterpret_cast<LRESULT>(background);
        }
        case WM_NOTIFY: return Notify(reinterpret_cast<NMHDR*>(lparam));
        case WM_COMMAND:
            if (LOWORD(wparam) == Search && HIWORD(wparam) == EN_CHANGE && !changing) {
                const int length = GetWindowTextLengthW(search);
                auto& input = InventoryPage() ? Filter().query : query;
                input.resize(static_cast<std::size_t>(length) + 1);
                GetWindowTextW(search, input.data(), length + 1); input.resize(static_cast<std::size_t>(length));
                feedback.clear();
                if (InventoryPage()) BindTable(false);
                else { Rebuild(); if (compactDetails) { compactDetails = false; Layout(); } }
            } else if (LOWORD(wparam) == Search) InvalidateRect(window, nullptr, FALSE);
            else if (HIWORD(wparam) == BN_CLICKED) Execute(LOWORD(wparam));
            return 0;
        case WM_CONTEXTMENU:
            if (page == Page::Processes && reinterpret_cast<HWND>(wparam) == list) {
                POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
                if (point.x == -1 && point.y == -1) { point = {Px(80), Px(315)}; ClientToScreen(window, &point); }
                Menu(point);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize = {Px(850), Px(640)}; return 0;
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
    SetFocus(impl_->page == Page::Performance ? GetDlgItem(impl_->window, NavPerformance) : impl_->search);
}
void TaskManager::SetLanguage(Language language) {
    if (impl_->language == language) return;
    impl_->language = language;
    impl_->UpdateLanguage();
    if (impl_->window && impl_->InventoryPage()) impl_->RequestTable();
}
bool TaskManager::PreTranslate(MSG& message) {
    const HWND window = impl_->window;
    if (!window || !IsWindowVisible(window) || (message.hwnd != window && !IsChild(window, message.hwnd))) return false;
    if (message.message == WM_KEYDOWN) {
        const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (message.wParam == VK_ESCAPE) { SendMessageW(window, WM_CLOSE, 0, 0); return true; }
        if (control && message.wParam == 'F') {
            if (impl_->page == Page::Performance) impl_->Execute(NavProcesses);
            SetFocus(impl_->search); SendMessageW(impl_->search, EM_SETSEL, 0, -1); return true;
        }
        if (control && message.wParam == VK_TAB) {
            const auto step = (GetKeyState(VK_SHIFT) & 0x8000) ? tabs.size() - 1 : 1;
            impl_->Execute(tabs[(static_cast<std::size_t>(impl_->page) + step) % tabs.size()]); return true;
        }
        if (control && message.wParam >= '1' && message.wParam <= '5') { impl_->Execute(tabs[message.wParam - '1']); return true; }
        if (message.wParam == VK_F5) { impl_->Execute(Refresh); return true; }
        if (message.hwnd == impl_->search && message.wParam == VK_DOWN) {
            if (impl_->Distribution()) { SetFocus(GetDlgItem(window, impl_->ranking.empty() ? UsageCpu : RankFirst)); return true; }
            const auto target = impl_->InventoryPage() ? impl_->grid : impl_->list;
            if (!IsWindowVisible(target)) return true;
            SetFocus(target);
            if (ListView_GetItemCount(target)) {
                ListView_SetItemState(target, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ListView_EnsureVisible(target, 0, FALSE);
            }
            return true;
        }
        if (message.hwnd == impl_->grid) {
            if (control && message.wParam == 'C') { impl_->Execute(CopyItem); return true; }
            if (message.wParam == VK_RETURN) { impl_->Execute(Inspect); return true; }
        }
        if (message.hwnd == impl_->list && impl_->processView == ProcessView::Tree && (message.wParam == VK_LEFT || message.wParam == VK_RIGHT)) {
            const int pos = ListView_GetNextItem(impl_->list, -1, LVNI_SELECTED);
            const auto i = static_cast<std::size_t>(pos);
            if (i < impl_->rows.size() && impl_->branches[i]) {
                const auto id = impl_->snapshot.processes[impl_->rows[i]].identity;
                if (impl_->folded.contains({id.pid, id.created}) == (message.wParam == VK_RIGHT)) impl_->Fold(pos);
            }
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
