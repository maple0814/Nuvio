#pragma once
#include "process_monitor.hpp"
#include "glass_ui.hpp"
#include "localization.hpp"
#include <array>
#include <deque>

namespace dock::taskui {
inline constexpr int overviewTop = 138, overviewHeight = 96, contentTop = overviewTop + overviewHeight + 12;
inline constexpr COLORREF teal = RGB(108, 221, 207), lavender = RGB(185, 166, 255), amber = RGB(248, 190, 108),
    mint = RGB(114, 220, 163), rose = RGB(245, 150, 197);
enum class Resource { Cpu, Memory, Disk, Network, Gpu };
COLORREF ResourceColor(Resource resource);
struct HistoryPoint {
    std::chrono::steady_clock::time_point at;
    std::array<std::optional<double>, 5> values;
};
using History = std::deque<HistoryPoint>;
SystemMetric Reading(const ProcessSnapshot& snapshot, Resource resource);
std::wstring ResourceName(Resource resource, Language language);
std::wstring ResourceSummary(const ProcessSnapshot& snapshot, Resource resource, Language language);
void DrawOverview(glass::Canvas& canvas, const ProcessSnapshot& snapshot, const History& history, Language language, float width);
void DrawPerformance(glass::Canvas& canvas, const ProcessSnapshot& snapshot, const History& history, Language language,
    Resource resource, float width, float height);
void DrawHistory(glass::Canvas& canvas, const ProcessSnapshot& snapshot, const History& history, Language language, float width, float height);
} // namespace dock::taskui
