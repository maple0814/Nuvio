#include "dock_model.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dock {
namespace {
constexpr float shadowMargin = 24.0f;

float ClockSpace(std::size_t count, const Metrics& m) {
    return m.clockWidth > 0 ? m.clockWidth + (count ? m.gap : 0.0f) : 0.0f;
}

bool HasSeparatorAt(std::size_t count, const Metrics& m, std::size_t index) {
    return index > 0 && index < count &&
        (index == m.separatorsBefore[0] || index == m.separatorsBefore[1]);
}

std::size_t SeparatorCount(std::size_t count, const Metrics& m) {
    std::size_t result = 0;
    for (std::size_t index : m.separatorsBefore) {
        if (index > 0 && index < count &&
            (result == 0 || index != m.separatorsBefore[0])) ++result;
    }
    return result;
}

std::vector<float> Centers(std::size_t count, const Metrics& m) {
    std::vector<float> centers;
    centers.reserve(count);
    const float clockReservation = m.clockOnLeft ? ClockSpace(count, m) : 0.0f;
    float x = -BaseWidth(count, m) * 0.5f + m.padding + clockReservation;
    for (std::size_t i = 0; i < count; ++i) {
        if (HasSeparatorAt(count, m, i)) x += m.separatorWidth;
        centers.push_back(x + m.iconSize * 0.5f);
        x += m.iconSize + m.gap;
    }
    return centers;
}

std::vector<float> Sizes(const std::vector<float>& centers, const Metrics& m,
    float logicalPointer, float hover) {
    std::vector<float> sizes;
    sizes.reserve(centers.size());
    const float radius = (m.iconSize + m.gap) * m.influenceSlots;
    for (float center : centers) {
        const float distance = std::min(1.0f, std::abs(center - logicalPointer) / radius);
        const float weight = 0.5f + 0.5f * std::cos(distance * std::numbers::pi_v<float>);
        sizes.push_back(m.iconSize * (1.0f + (m.maxScale - 1.0f) * weight * hover));
    }
    return sizes;
}

float Width(const std::vector<float>& sizes, const Metrics& m) {
    float width = m.padding * 2 + ClockSpace(sizes.size(), m);
    for (float size : sizes) width += size;
    if (!sizes.empty()) width += static_cast<float>(sizes.size() - 1) * m.gap;
    width += static_cast<float>(SeparatorCount(sizes.size(), m)) * m.separatorWidth;
    return width;
}

float MapPointer(const std::vector<float>& centers, const std::vector<float>& sizes,
    const Metrics& m, float logicalPointer) {
    std::vector<float> visual;
    visual.reserve(sizes.size());
    const float clockReservation = m.clockOnLeft ? ClockSpace(sizes.size(), m) : 0.0f;
    float x = -Width(sizes, m) * 0.5f + m.padding + clockReservation;
    for (std::size_t i = 0; i < sizes.size(); ++i) {
        if (HasSeparatorAt(sizes.size(), m, i)) x += m.separatorWidth;
        visual.push_back(x + sizes[i] * 0.5f);
        x += sizes[i] + m.gap;
    }
    if (logicalPointer <= centers.front()) return visual.front() + logicalPointer - centers.front();
    for (std::size_t i = 1; i < centers.size(); ++i) {
        if (logicalPointer <= centers[i]) {
            const float t = (logicalPointer - centers[i - 1]) / (centers[i] - centers[i - 1]);
            return std::lerp(visual[i - 1], visual[i], t);
        }
    }
    return visual.back() + logicalPointer - centers.back();
}
} // namespace

bool Rect::Contains(float x, float y) const noexcept {
    return x >= left && x <= right && y >= top && y <= bottom;
}

float BaseWidth(std::size_t count, const Metrics& m) {
    const float clock = ClockSpace(count, m);
    if (count == 0) return m.padding * 2 + clock;
    return static_cast<float>(count) * m.iconSize + static_cast<float>(count - 1) * m.gap
        + m.padding * 2 + static_cast<float>(SeparatorCount(count, m)) * m.separatorWidth + clock;
}

float FrameWidth(std::size_t count, const Metrics& m) {
    // The cosine support spans fewer than six slots, regardless of item count.
    return BaseWidth(count, m) + static_cast<float>(std::min(count, std::size_t{6}))
        * m.iconSize * (m.maxScale - 1.0f) + shadowMargin * 2;
}

float FrameHeight(const Metrics& m) {
    return m.bottomInset + m.iconSize * m.maxScale + 108.0f;
}

Layout ComputeLayout(std::size_t count, const Metrics& m, float frameWidth,
    float frameHeight, std::optional<float> pointerX, float hover, float hidden) {
    Layout result;
    result.frameBottom = frameHeight;
    hover = std::clamp(hover, 0.0f, 1.0f);
    hidden = std::clamp(hidden, 0.0f, 1.0f);
    constexpr float minimumClockShelfHeight = 46.0f;
    const float shelfHeight = std::max(m.iconSize + 23.0f, m.clockWidth > 0 ? minimumClockShelfHeight : 0.0f);
    const float shelfTop = frameHeight - m.bottomInset - shelfHeight;
    const float shift = (frameHeight - 2.0f - shelfTop) * hidden;
    if (count == 0) {
        const float width = BaseWidth(count, m);
        result.shelf = {frameWidth * 0.5f - width * 0.5f, shelfTop + shift,
            frameWidth * 0.5f + width * 0.5f, frameHeight - m.bottomInset + shift};
        if (m.clockWidth > 0) {
            const float left = result.shelf.left + m.padding;
            result.clock = {left, shelfTop + shift, left + m.clockWidth, frameHeight - m.bottomInset + shift};
        }
        result.trigger = HiddenTriggerBounds(result, frameWidth);
        return result;
    }
    const auto centers = Centers(count, m);
    const float targetPointer = pointerX.value_or(frameWidth * 0.5f) - frameWidth * 0.5f;
    float low = -BaseWidth(count, m), high = BaseWidth(count, m);
    // Invert the expanded row so the magnification peak stays under the cursor.
    for (int iteration = 0; iteration < 18; ++iteration) {
        const float mid = (low + high) * 0.5f;
        const auto trial = Sizes(centers, m, mid, hover);
        if (MapPointer(centers, trial, m, mid) < targetPointer) low = mid;
        else high = mid;
    }
    const auto sizes = Sizes(centers, m, (low + high) * 0.5f, hover);
    const float width = Width(sizes, m);
    const float left = (frameWidth - width) * 0.5f;
    result.shelf = {left, shelfTop + shift, left + width,
        frameHeight - m.bottomInset + shift};
    if (m.clockWidth > 0) {
        const float clockLeft = m.clockOnLeft ? left + m.padding : left + width - m.padding - m.clockWidth;
        result.clock = {clockLeft, shelfTop + shift, clockLeft + m.clockWidth, frameHeight - m.bottomInset + shift};
        result.clockSeparatorX = m.clockOnLeft ? result.clock.right + m.gap * 0.5f : result.clock.left - m.gap * 0.5f;
    }
    float x = left + m.padding + (m.clockOnLeft ? ClockSpace(count, m) : 0.0f);
    const float baseline = frameHeight - m.bottomInset - 14.0f + shift;
    result.slots.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t separator = 0; separator < m.separatorsBefore.size(); ++separator) {
            if (!HasSeparatorAt(count, m, i) || i != m.separatorsBefore[separator] ||
                (separator > 0 && m.separatorsBefore[separator] == m.separatorsBefore[0])) continue;
            result.separatorX[separator] = x - m.gap * 0.5f + m.separatorWidth * 0.5f;
            x += m.separatorWidth;
            break;
        }
        result.slots.push_back({{x, baseline - sizes[i], x + sizes[i], baseline}, sizes[i] / m.iconSize});
        x += sizes[i] + m.gap;
    }
    result.trigger = HiddenTriggerBounds(result, frameWidth);
    return result;
}

Rect HiddenTriggerBounds(const Layout& layout, float maximumWidth) {
    const float shelfWidth = layout.shelf.right - layout.shelf.left;
    const float inset = std::min(20.0f, shelfWidth * 0.25f);
    const float width = std::clamp(maximumWidth, 0.0f, shelfWidth - 2 * inset);
    const float center = (layout.shelf.left + layout.shelf.right) * 0.5f;
    return {center - width * 0.5f, layout.frameBottom - 2, center + width * 0.5f, layout.frameBottom};
}

std::optional<std::size_t> HitTest(const Layout& layout, float x, float y) {
    for (std::size_t i = 0; i < layout.slots.size(); ++i) {
        if (layout.slots[i].bounds.Contains(x, y)) return i;
    }
    return std::nullopt;
}

Rect InteractionBounds(const Layout& layout) {
    Rect result = layout.shelf;
    result.bottom = std::max(result.bottom, layout.frameBottom);
    for (const auto& slot : layout.slots) result.top = std::min(result.top, slot.bounds.top);
    return result;
}

bool AtMonitorBottomEdge(const Rect& monitor, const Rect& work, float x, float y, float thickness) noexcept {
    if (thickness <= 0 || x < monitor.left || x >= monitor.right || y < monitor.top || y >= monitor.bottom) return false;
    if (y >= std::max(monitor.top, monitor.bottom - thickness)) return true;
    return work.bottom > monitor.top && work.bottom <= monitor.bottom &&
        x >= work.left && x < work.right && y < work.bottom &&
        y >= std::max(work.top, work.bottom - thickness);
}

float Approach(float current, float target, float dt, float timeConstant) {
    const float next = target + (current - target) * std::exp(-std::max(dt, 0.0f) / timeConstant);
    return std::abs(next - target) < 0.001f ? target : next;
}

float Bounce(float elapsed) {
    if (elapsed <= 0.0f || elapsed >= 0.8f) return 0.0f;
    const float t = elapsed / 0.8f;
    return std::abs(std::sin(t * 2.0f * std::numbers::pi_v<float>)) * 26.0f * (1.0f - t);
}
} // namespace dock
