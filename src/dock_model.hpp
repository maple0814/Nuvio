#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace dock {

enum class Material : int { Solid = 0, Frosted = 1, Clear = 2 };

struct Rect {
    float left{}, top{}, right{}, bottom{};
    [[nodiscard]] bool Contains(float x, float y) const noexcept;
};

struct Metrics {
    float iconSize = 54.0f;
    float gap = 10.0f;
    float clockWidth = 0.0f;
    float padding = 13.0f;
    float maxScale = 1.75f;
    float influenceSlots = 2.35f;
    float bottomInset = 8.0f;
    std::array<std::size_t, 2> separatorsBefore{7, 0};
    float separatorWidth = 15.0f;
    bool clockOnLeft = false;
};

struct Slot {
    Rect bounds;
    float scale = 1.0f;
};

struct Layout {
    Rect shelf;
    Rect clock;
    Rect trigger;
    std::vector<Slot> slots;
    std::array<float, 2> separatorX{-1.0f, -1.0f};
    float clockSeparatorX = -1.0f;
    float frameBottom = 0.0f;
};

[[nodiscard]] float BaseWidth(std::size_t count, const Metrics& metrics);
[[nodiscard]] float FrameWidth(std::size_t count, const Metrics& metrics);
[[nodiscard]] float FrameHeight(const Metrics& metrics);
[[nodiscard]] Layout ComputeLayout(std::size_t count, const Metrics& metrics,
    float frameWidth, float frameHeight, std::optional<float> pointerX,
    float hover, float hidden);
[[nodiscard]] std::optional<std::size_t> HitTest(const Layout& layout, float x, float y);
[[nodiscard]] Rect InteractionBounds(const Layout& layout);
[[nodiscard]] Rect HiddenTriggerBounds(const Layout& layout, float maximumWidth);
[[nodiscard]] bool AtMonitorBottomEdge(const Rect& monitor, const Rect& work,
    float x, float y, float thickness = 3.0f) noexcept;
[[nodiscard]] float Approach(float current, float target, float dt, float timeConstant);
[[nodiscard]] float Bounce(float elapsed);

} // namespace dock
