#include "task_manager_performance.hpp"
#include "settings_theme.hpp"
#include <algorithm>
#include <cmath>

namespace dock::taskui {
COLORREF ResourceColor(Resource resource) {
    if (settingsTheme::highContrast) return GetSysColor(COLOR_WINDOWTEXT);
    constexpr std::array<COLORREF, 5> colors{teal, lavender, amber, mint, rose};
    return colors[static_cast<std::size_t>(resource)];
}
namespace {
constexpr COLORREF card = RGB(27, 34, 43), ink = RGB(233, 240, 247), muted = RGB(147, 166, 183), line = RGB(47, 59, 72);
const wchar_t* T(Language language, const wchar_t* chinese, const wchar_t* english) { return language == Language::Chinese ? chinese : english; }
COLORREF Ink() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOWTEXT) : ink; }
COLORREF Muted() { return settingsTheme::highContrast ? Ink() : muted; }
COLORREF Card() { return settingsTheme::highContrast ? GetSysColor(COLOR_WINDOW) : card; }
COLORREF Line() { return settingsTheme::highContrast ? Ink() : line; }
std::wstring Number(double value, const wchar_t* suffix = L"") {
    wchar_t buffer[80]{}; swprintf_s(buffer, L"%.1f%s", value, suffix); return buffer;
}
std::wstring Rate(double value) {
    return value >= 1048576 ? Number(value / 1048576, L" MiB/s") : Number(value / 1024, L" KiB/s");
}
std::wstring Value(const ProcessSnapshot& snapshot, Resource resource) {
    const auto metric = Reading(snapshot, resource);
    if (!metric.value) return L"—";
    return resource == Resource::Network ? Rate(*metric.value) : Number(*metric.value, L"%");
}
std::wstring Unavailable(SystemMetric metric, Language language) {
    if (!metric.error) return T(language, L"等待采样基线", L"Waiting for baseline");
    wchar_t code[24]{}; swprintf_s(code, L" (0x%08lX)", metric.error);
    return std::wstring(T(language, L"读数不可用", L"Reading unavailable")) + code;
}
double GraphMaximum(const History& history, Resource resource) {
    if (resource != Resource::Network) return 100;
    double maximum = 1024;
    for (const auto& point : history) maximum = std::max(maximum, point.values[static_cast<std::size_t>(resource)].value_or(0));
    return std::pow(2.0, std::ceil(std::log2(maximum)));
}
void Graph(glass::Canvas& canvas, const History& history, Resource resource, D2D1_RECT_F bounds, bool grid) {
    if (bounds.bottom <= bounds.top || bounds.right <= bounds.left) return;
    if (grid) for (int index = 0; index < 7; ++index) {
        const float y = bounds.top + (bounds.bottom - bounds.top) * static_cast<float>(index) / 6;
        canvas.Line(bounds.left, y, bounds.right, y, glass::Color(Line()));
    }
    if (grid) for (int i = 1; i < 12; ++i) {
        const float x = bounds.left + (bounds.right - bounds.left) * static_cast<float>(i) / 12;
        canvas.Line(x, bounds.top, x, bounds.bottom, glass::Color(Line(), .55f));
    }
    if (history.empty()) return;
    const double maximum = GraphMaximum(history, resource);
    const auto latest = history.back().at;
    std::optional<D2D1_POINT_2F> previous;
    for (const auto& sample : history) {
        const double age = std::chrono::duration<double>(latest - sample.at).count();
        const auto value = sample.values[static_cast<std::size_t>(resource)];
        if (age > 60 || !value) { previous.reset(); continue; }
        const auto point = D2D1::Point2F(bounds.right - static_cast<float>(age / 60) * (bounds.right - bounds.left),
            bounds.bottom - static_cast<float>(std::clamp(*value / maximum, 0.0, 1.0)) * (bounds.bottom - bounds.top));
        if (previous && previous->x + (bounds.right - bounds.left) * .05f >= point.x) canvas.Line(previous->x, previous->y, point.x, point.y, glass::Color(ResourceColor(resource)), 1.7f);
        else canvas.Circle(point.x, point.y, 1.5f, glass::Color(ResourceColor(resource)));
        previous = point;
    }
}
void Panel(glass::Canvas& canvas, D2D1_RECT_F bounds) {
    canvas.Round(bounds, 10, glass::Color(Card())); canvas.Rim(bounds, 10, glass::Color(Line()));
}
} // namespace
SystemMetric Reading(const ProcessSnapshot& snapshot, Resource resource) {
    const auto& performance = snapshot.performance;
    switch (resource) {
    case Resource::Cpu: return {snapshot.cpu, 0};
    case Resource::Memory: return {snapshot.memoryTotal ? std::optional<double>(100.0 * static_cast<double>(snapshot.memoryUsed) / static_cast<double>(snapshot.memoryTotal)) : std::nullopt, 0};
    case Resource::Disk: return performance.diskBusy;
    case Resource::Network:
        return {performance.networkReceive.value && performance.networkSend.value ?
            std::optional<double>(*performance.networkReceive.value + *performance.networkSend.value) : std::nullopt,
            performance.networkReceive.error ? performance.networkReceive.error : performance.networkSend.error};
    case Resource::Gpu: return performance.gpuBusy;
    }
    return {};
}
std::wstring ResourceName(Resource resource, Language language) {
    switch (resource) {
    case Resource::Cpu: return L"CPU";
    case Resource::Memory: return T(language, L"内存", L"Memory");
    case Resource::Disk: return T(language, L"磁盘", L"Disk");
    case Resource::Network: return T(language, L"网络", L"Network");
    case Resource::Gpu: return L"GPU";
    }
    return {};
}
std::wstring ResourceSummary(const ProcessSnapshot& snapshot, Resource resource, Language language) {
    const auto metric = Reading(snapshot, resource);
    const auto& data = snapshot.performance;
    std::wstring result = ResourceName(resource, language) + L"  " + Value(snapshot, resource) + L"    ";
    if (!metric.value) result += Unavailable(metric, language) + L"    ";
    const auto rate = [&](SystemMetric reading) { return reading.value ? Rate(*reading.value) : Unavailable(reading, language); };
    switch (resource) {
    case Resource::Cpu:
        result += std::to_wstring(data.logicalProcessors) + T(language, L" 个逻辑处理器 · 整机总量", L" logical processors · Total system capacity");
        if (data.cpuMHz) result += L" · " + Number(*data.cpuMHz / 1000, L" GHz") + T(language, L"（系统报告）", L" (system reported)");
        break;
    case Resource::Memory:
        result += Number(static_cast<double>(snapshot.memoryUsed) / 1073741824, L" / ") +
            Number(static_cast<double>(snapshot.memoryTotal) / 1073741824, L" GiB") + T(language, L" · 物理内存", L" · Physical memory");
        break;
    case Resource::Disk:
        result += T(language, L"最忙物理磁盘 · 读取 ", L"Busiest physical disk · Read ") + rate(data.diskRead) +
            T(language, L" · 写入 ", L" · Write ") + rate(data.diskWrite); break;
    case Resource::Network:
        result += T(language, L"活动网卡合计 · 接收 ", L"Active adapters · Receive ") + rate(data.networkReceive) +
            T(language, L" · 发送 ", L" · Send ") + rate(data.networkSend); break;
    case Resource::Gpu:
        result += T(language, L"最忙 GPU 引擎 · 专用显存 ", L"Busiest GPU engine · Dedicated memory ");
        result += data.gpuMemory.value ? Number(*data.gpuMemory.value / 1073741824, L" GiB") : Unavailable(data.gpuMemory, language);
        if (data.gpuMemoryTotal) result += L" / " + Number(static_cast<double>(*data.gpuMemoryTotal) / 1073741824, L" GiB");
        result += T(language, L"（适配器合计）", L" (all adapters)"); break;
    }
    return result;
}
namespace {
std::wstring Capacity(std::uint64_t bytes) { return Number(static_cast<double>(bytes) / 1073741824, L" GiB"); }
std::wstring RateText(SystemMetric m) { return m.value ? Rate(*m.value) : L"—"; }
using Fact = std::pair<std::wstring, std::wstring>;
std::array<Fact, 3> Facts(const ProcessSnapshot& s, Resource resource, Language language) {
    const auto& d = s.performance;
    const auto tr = [language](auto zh, auto en) { return T(language, zh, en); };
    switch (resource) {
    case Resource::Cpu: {
        std::uint64_t threads = 0;
        for (const auto& p : s.processes) threads += p.threads;
        return {{{tr(L"逻辑处理器", L"Logical processors"), std::to_wstring(d.logicalProcessors)},
            {tr(L"进程", L"Processes"), std::to_wstring(s.processes.size())}, {tr(L"线程", L"Threads"), std::to_wstring(threads)}}};
    }
    case Resource::Memory:
        return {{{tr(L"使用中", L"In use"), s.memoryTotal ? Capacity(s.memoryUsed) : L"—"},
            {tr(L"可用", L"Available"), s.memoryTotal ? Capacity(s.memoryTotal - s.memoryUsed) : L"—"},
            {tr(L"总容量", L"Total"), s.memoryTotal ? Capacity(s.memoryTotal) : L"—"}}};
    case Resource::Disk:
        return {{{tr(L"读取", L"Read"), RateText(d.diskRead)}, {tr(L"写入", L"Write"), RateText(d.diskWrite)},
            {tr(L"总吞吐量", L"Throughput"), d.diskRead.value && d.diskWrite.value ? Rate(*d.diskRead.value + *d.diskWrite.value) : L"—"}}};
    case Resource::Network: {
        const auto network = Reading(s, resource);
        return {{{tr(L"接收", L"Received"), RateText(d.networkReceive)}, {tr(L"发送", L"Sent"), RateText(d.networkSend)},
            {tr(L"总速率", L"Bit rate"), network.value ? Number(*network.value * 8 / 1000000, L" Mbps") : L"—"}}};
    }
    case Resource::Gpu:
        return {{{tr(L"专用显存", L"Dedicated memory"), d.gpuMemory.value ? Number(*d.gpuMemory.value / 1048576, L" MiB") : L"—"},
            {tr(L"共享显存", L"Shared memory"), d.gpuShared.value ? Number(*d.gpuShared.value / 1048576, L" MiB") : L"—"},
            {tr(L"最忙引擎", L"Busiest engine"), d.engineName.empty() ? L"—" : d.engineName}}};
    }
    return {};
}
} // namespace
void DrawOverview(glass::Canvas& canvas, const ProcessSnapshot& snapshot, const History& history, Language language, float width) {
    const float cardWidth = (width - 80) / 5;
    for (int index = 0; index < 5; ++index) {
        const auto resource = static_cast<Resource>(index);
        const float left = 20 + static_cast<float>(index) * (cardWidth + 10), right = left + cardWidth;
        const auto bounds = D2D1::RectF(left, overviewTop, right, overviewTop + overviewHeight);
        const auto tint = glass::Color(ResourceColor(resource));
        Panel(canvas, bounds);
        if (!settingsTheme::highContrast) canvas.Round(bounds, 10, glass::Alpha(tint, .055f));
        canvas.Text(ResourceName(resource, language), D2D1::RectF(left + 13, overviewTop + 6, right - 10, overviewTop + 32), glass::Color(Ink()), glass::Font::Section);
        canvas.Text(Value(snapshot, resource), D2D1::RectF(left + 12, overviewTop + 30, right - 4, overviewTop + 58), tint,
            cardWidth < 180 && resource == Resource::Network ? glass::Font::Section : glass::Font::Title);
        Graph(canvas, history, resource, D2D1::RectF(left + 13, overviewTop + 61, right - 13, bounds.bottom - 10), false);
    }
}
void DrawPerformance(glass::Canvas& canvas, const ProcessSnapshot& s, const History& history, Language language, Resource resource, float width, float height) {
    DrawOverview(canvas, s, history, language, width);
    const auto tint = glass::Color(ResourceColor(resource)), inkColor = glass::Color(Ink()), mutedColor = glass::Color(Muted());
    Panel(canvas, D2D1::RectF(20, contentTop, width - 20, height - 48));
    canvas.Text(ResourceName(resource, language), D2D1::RectF(40, contentTop + 11, 240, contentTop + 34), mutedColor, glass::Font::Section);
    canvas.Text(Value(s, resource), D2D1::RectF(40, contentTop + 35, 240, contentTop + 68), tint, glass::Font::Title);
    const auto facts = Facts(s, resource, language);
    const float cell = (width - 280) / 3;
    for (std::size_t i = 0; i < facts.size(); ++i) {
        const float x = 240 + cell * static_cast<float>(i);
        canvas.Line(x - 12, contentTop + 16, x - 12, contentTop + 59, glass::Color(Line()));
        canvas.Text(facts[i].first, D2D1::RectF(x, contentTop + 11, x + cell - 15, contentTop + 34), mutedColor, glass::Font::Detail);
        canvas.Text(facts[i].second, D2D1::RectF(x, contentTop + 35, x + cell - 15, contentTop + 64), inkColor, glass::Font::Section);
    }
    const auto maximum = resource == Resource::Network ? Rate(GraphMaximum(history, resource)) : std::wstring(L"100%");
    canvas.Text(maximum, D2D1::RectF(40, contentTop + 66, width - 40, contentTop + 86), mutedColor, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_TRAILING);
    Graph(canvas, history, resource, D2D1::RectF(40, contentTop + 90, width - 40, height - 155), true);
    if (!Reading(s, resource).value) canvas.Text(Unavailable(Reading(s, resource), language),
        D2D1::RectF(40, contentTop + 90, width - 40, height - 155), mutedColor, glass::Font::Body, DWRITE_TEXT_ALIGNMENT_CENTER);
    canvas.Text(T(language, L"60 秒前", L"60s ago"), D2D1::RectF(40, height - 150, width - 40, height - 124), mutedColor, glass::Font::Detail);
    canvas.Text(T(language, L"现在", L"Now"), D2D1::RectF(40, height - 150, width - 40, height - 124), mutedColor, glass::Font::Detail, DWRITE_TEXT_ALIGNMENT_TRAILING);
}
void DrawHistory(glass::Canvas& canvas, const ProcessSnapshot& snapshot, const History& history, Language language, float width, float height) {
    canvas.Text(T(language, L"当前会话 · 最近 60 次采样 · 关闭后不保存", L"Current session · Latest 60 samples · Not saved to disk"),
        D2D1::RectF(20, overviewTop, width - 20, overviewTop + 26), glass::Color(Muted()), glass::Font::Detail);
    const int columns = width >= 1100 ? 3 : 2, rowCount = columns == 3 ? 2 : 3;
    const float cellWidth = (width - 40 - 12 * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    constexpr float gridTop = overviewTop + 34;
    const float cellHeight = (height - gridTop - 48 - 12 * static_cast<float>(rowCount - 1)) / static_cast<float>(rowCount);
    for (int index = 0; index < 5; ++index) {
        const auto resource = static_cast<Resource>(index);
        const float left = 20 + static_cast<float>(index % columns) * (cellWidth + 12);
        const float top = gridTop + static_cast<float>(index / columns) * (cellHeight + 12);
        Panel(canvas, D2D1::RectF(left, top, left + cellWidth, top + cellHeight));
        canvas.Text(ResourceName(resource, language) + L"   " + Value(snapshot, resource),
            D2D1::RectF(left + 14, top + 8, left + cellWidth - 14, top + 32), glass::Color(ResourceColor(resource)), glass::Font::Section);
        Graph(canvas, history, resource, D2D1::RectF(left + 14, top + 40, left + cellWidth - 14, top + cellHeight - 12), true);
    }
}
} // namespace dock::taskui
