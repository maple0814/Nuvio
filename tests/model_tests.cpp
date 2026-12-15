#include "dock_model.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int checks = 0;
void Require(bool condition, const char* description) {
    ++checks;
    if (!condition) throw std::runtime_error(description);
}
bool Near(float a, float b, float tolerance = 0.01f) { return std::abs(a - b) <= tolerance; }
}

int main() {
    try {
        dock::Metrics metrics;
        Require(Near(dock::BaseWidth(9, metrics), 607), "Base row width");
        const auto empty = dock::ComputeLayout(0, metrics, 100, 200, std::nullopt, 0, 0);
        Require(empty.slots.empty(), "Empty row");
        Require(!dock::HitTest(empty, -1, -1), "Empty row hit test");

        for (std::size_t count = 1; count <= 32; ++count) {
            for (float iconSize : {36.0f, 54.0f, 72.0f}) {
                metrics.iconSize = iconSize;
                const float width = dock::FrameWidth(count, metrics);
                const float height = dock::FrameHeight(metrics);
                const auto rest = dock::ComputeLayout(count, metrics, width, height, std::nullopt, 0, 0);
                Require(rest.slots.size() == count, "Slot count");
                Require(Near(rest.shelf.right - rest.shelf.left, dock::BaseWidth(count, metrics)), "Idle width");
                for (int position = -2; position <= 22; ++position) {
                    const float pointer = width * static_cast<float>(position) / 20;
                    const auto layout = dock::ComputeLayout(count, metrics, width, height, pointer, 1, 0);
                    Require(layout.shelf.left >= 20, "Left frame margin");
                    Require(layout.shelf.right <= width - 20, "Right frame margin");
                    for (std::size_t i = 0; i < count; ++i) {
                        const auto& slot = layout.slots[i];
                        Require(slot.scale >= 1 && slot.scale <= metrics.maxScale + 0.001f, "Magnification bound");
                        Require(slot.bounds.top > 35, "Tooltip and bounce headroom");
                        Require(Near(slot.bounds.bottom, rest.slots[i].bounds.bottom), "Bottom anchored zoom");
                        if (i > 0) Require(slot.bounds.left > layout.slots[i - 1].bounds.right, "No icon overlap");
                        Require(dock::HitTest(layout, (slot.bounds.left + slot.bounds.right) * 0.5f,
                            (slot.bounds.top + slot.bounds.bottom) * 0.5f) == i, "Icon hit test");
                    }
                }
                const auto hidden = dock::ComputeLayout(count, metrics, width, height, std::nullopt, 0, 1);
                Require(Near(hidden.shelf.top, height - 2), "Hidden edge trigger position");
                Require(Near(hidden.trigger.bottom, height) && Near(hidden.trigger.top, height - 2),
                    "Hidden trigger stays on the bottom two DIP");
                Require(Near(hidden.trigger.left + hidden.trigger.right, width), "Hidden trigger stays centered");
                Require(hidden.trigger.left > hidden.shelf.left && hidden.trigger.right < hidden.shelf.right,
                    "Hidden trigger uses the visible line inset");
                const auto sharedTrigger = dock::HiddenTriggerBounds(hidden, 200);
                Require(sharedTrigger.right - sharedTrigger.left <= 200.001f &&
                    Near(sharedTrigger.left + sharedTrigger.right, width), "Shared taskbar edge reserves both sides");
            }
        }
        metrics = dock::Metrics{};
        metrics.separatorsBefore = {0, 0};
        const float width = dock::FrameWidth(9, metrics);
        const float height = dock::FrameHeight(metrics);
        const auto centered = dock::ComputeLayout(9, metrics, width, height, width * 0.5f, 1, 0);
        Require(Near(centered.slots[4].scale, metrics.maxScale), "Centered peak magnification");
        const float gapX = (centered.slots[3].bounds.right + centered.slots[4].bounds.left) * 0.5f;
        const float gapY = std::max(centered.slots[3].bounds.top, centered.slots[4].bounds.top) + 2;
        Require(!dock::HitTest(centered, gapX, gapY), "Gap is not an application icon");
        Require(dock::InteractionBounds(centered).Contains(gapX, gapY), "Gaps retain hover interaction");
        Require(dock::InteractionBounds(centered).Contains(width * 0.5f, height - 1),
            "Bottom inset keeps the revealed Dock open");
        for (std::size_t i = 0; i < 4; ++i) {
            Require(Near(centered.slots[i].scale, centered.slots[8 - i].scale), "Symmetric falloff");
        }
        for (int offset = -2; offset <= 2; ++offset) {
            const float pointer = width * 0.5f + static_cast<float>(offset) * 48;
            const auto layout = dock::ComputeLayout(9, metrics, width, height, pointer, 1, 0);
            const auto nearest = std::min_element(layout.slots.begin(), layout.slots.end(),
                [pointer](const dock::Slot& a, const dock::Slot& b) {
                    return std::abs((a.bounds.left + a.bounds.right) * 0.5f - pointer)
                        < std::abs((b.bounds.left + b.bounds.right) * 0.5f - pointer);
                });
            Require(nearest->scale >= 1.65f, "Magnification peak follows the actual cursor");
        }
        auto previous = centered;
        for (int offset = 1; offset <= 120; ++offset) {
            const auto next = dock::ComputeLayout(9, metrics, width, height,
                width * 0.5f + static_cast<float>(offset), 1, 0);
            for (std::size_t i = 0; i < next.slots.size(); ++i) {
                Require(std::abs(next.slots[i].bounds.left - previous.slots[i].bounds.left) < 2,
                    "No discontinuity across neighboring cursor positions");
            }
            previous = next;
        }
        for (float hidden : {-1.0f, 0.0f, 0.5f, 1.0f, 2.0f}) {
            const auto layout = dock::ComputeLayout(9, metrics, width, height, width * 0.5f, 2, hidden);
            Require(layout.slots[4].scale <= metrics.maxScale, "Clamped hover");
        }
        metrics.separatorsBefore = {3, 8};
        const auto dividedWidth = dock::BaseWidth(9, metrics);
        Require(Near(dividedWidth, 9 * metrics.iconSize + 8 * metrics.gap +
            2 * metrics.padding + 2 * metrics.separatorWidth), "Two section separators included in width");
        const auto divided = dock::ComputeLayout(9, metrics, dock::FrameWidth(9, metrics), height,
            std::nullopt, 0, 0);
        Require(divided.separatorX[0] >= 0 && divided.separatorX[1] > divided.separatorX[0],
            "Both section separators are laid out in order");
        metrics.separatorsBefore = {9, 8};
        const auto noRunningSection = dock::ComputeLayout(9, metrics,
            dock::FrameWidth(9, metrics), height, std::nullopt, 0, 0);
        Require(noRunningSection.separatorX[0] < 0 && noRunningSection.separatorX[1] >= 0,
            "Empty running section omits its separator");
        metrics.separatorsBefore = {3, 3};
        Require(Near(dock::BaseWidth(9, metrics),
            9 * metrics.iconSize + 8 * metrics.gap + 2 * metrics.padding + metrics.separatorWidth),
            "Duplicate divider index is counted once");
        const float widthWithoutClock = dock::BaseWidth(9, metrics);
        metrics.clockWidth = 128;
        const float clockFrameWidth = dock::FrameWidth(9, metrics);
        Require(Near(dock::BaseWidth(9, metrics), widthWithoutClock + metrics.clockWidth + metrics.gap),
            "Dock width includes the clock and its gap");
        for (bool onLeft : {false, true}) {
            metrics.clockOnLeft = onLeft;
            for (float hover : {0.0f, 1.0f}) {
                const auto layout = dock::ComputeLayout(9, metrics, clockFrameWidth, height, clockFrameWidth * 0.5f, hover, 0);
                Require(Near(layout.clock.right - layout.clock.left, metrics.clockWidth), "Clock keeps its width during magnification");
                Require(onLeft ? Near(layout.clock.left - layout.shelf.left, metrics.padding)
                    : Near(layout.shelf.right - layout.clock.right, metrics.padding), "Clock stays on its selected edge");
                Require(onLeft ? (layout.clock.right < layout.clockSeparatorX && layout.clockSeparatorX < layout.slots.front().bounds.left)
                    : (layout.slots.back().bounds.right < layout.clockSeparatorX && layout.clockSeparatorX < layout.clock.left),
                    "Clock separator leaves space between the clock and icons");
                Require(!dock::HitTest(layout, (layout.clock.left + layout.clock.right) * 0.5f,
                    (layout.clock.top + layout.clock.bottom) * 0.5f), "Clock has no application hit target");
            }
        }
        const auto clockOnly = dock::ComputeLayout(0, metrics, dock::FrameWidth(0, metrics), height, std::nullopt, 0, 0);
        Require(Near(clockOnly.clock.left - clockOnly.shelf.left, metrics.padding) &&
            Near(clockOnly.shelf.right - clockOnly.clock.right, metrics.padding) && clockOnly.clockSeparatorX < 0,
            "Clock-only shelf has symmetric padding and no separator");
        Require(clockOnly.trigger.right > clockOnly.trigger.left, "Clock-only Dock retains its edge trigger");
        auto compactMetrics = metrics;
        compactMetrics.iconSize = 6;
        const auto compact = dock::ComputeLayout(9, compactMetrics, dock::FrameWidth(9, compactMetrics),
            dock::FrameHeight(compactMetrics), std::nullopt, 0, 0);
        Require(compact.clock.bottom - compact.clock.top >= 46, "Clock keeps room for both rows when icons shrink to fit");
        const float oneStep = dock::Approach(0, 1, 0.1f, 0.065f);
        const float twoSteps = dock::Approach(dock::Approach(0, 1, 0.05f, 0.065f), 1, 0.05f, 0.065f);
        Require(Near(oneStep, twoSteps), "Frame-rate-independent smoothing");
        Require(dock::Approach(0, 1, 0, 0.065f) == 0, "Zero elapsed time");
        Require(dock::Approach(0.9999f, 1, 0.016f, 0.065f) == 1, "Animation snaps to rest");
        Require(dock::Bounce(-1) == 0 && dock::Bounce(0) == 0 && dock::Bounce(0.8f) == 0,
            "Bounded bounce duration");
        Require(dock::Bounce(0.15f) > 0, "Bounce displacement");
        const dock::Rect primary{0, 0, 2560, 1440};
        const dock::Rect primaryWork{0, 0, 2560, 1392};
        Require(dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1439), "Physical monitor bottom edge");
        Require(dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1437), "Three-pixel edge tolerance");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1436), "Interior below taskbar is not an edge");
        Require(dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1391), "Work-area edge above taskbar");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1392), "Taskbar interior is not the work edge");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1388), "Work-area interior does not trigger");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 2560, 1439), "Right monitor boundary is exclusive");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1440), "Bottom monitor boundary is exclusive");
        Require(dock::AtMonitorBottomEdge(primary, primaryWork, 0, 1439), "Left monitor boundary is inclusive");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, -1, 1439), "Outside monitor horizontally");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1439, 0), "Zero strip disables the trigger");
        Require(!dock::AtMonitorBottomEdge(primary, primaryWork, 1280, 1439, -1), "Negative strip disables the trigger");
        const dock::Rect secondary{-2560, 0, -512, 1152};
        Require(dock::AtMonitorBottomEdge(secondary, secondary, -1600, 1151), "Negative desktop coordinates");
        Require(!dock::AtMonitorBottomEdge(secondary, secondary, -1600, 1100), "Unequal monitor height interior");
        Require(!dock::AtMonitorBottomEdge(secondary, secondary, -256, 1151), "Virtual desktop gap does not trigger");
        const dock::Rect stacked{-1920, -1080, 0, 0};
        Require(dock::AtMonitorBottomEdge(stacked, stacked, -960, -1), "Stacked monitor with negative vertical coordinates");
        Require(!dock::AtMonitorBottomEdge(stacked, stacked, -960, 0), "Stacked monitor bottom is exclusive");
        const dock::Rect insetWork{40, 0, 2500, 1392};
        Require(!dock::AtMonitorBottomEdge(primary, insetWork, 20, 1391), "Work edge requires work-area horizontal membership");
        Require(dock::AtMonitorBottomEdge(primary, insetWork, 20, 1439), "Physical edge independent of work-area inset");
        std::cout << "PASS: " << checks << " layout and animation checks\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
