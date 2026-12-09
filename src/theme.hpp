#pragma once

#include <d2d1.h>

// Native reference: macOS floating Dock; no web UI or bundled font runtime.
// Hallmark pre-emit critique: P5 H4 E4 S5 R5 V4; reference-driven native UI.
namespace dock::theme {
inline constexpr float labelRadius = 8.0f;
inline constexpr float labelFontSize = 12.0f;
inline constexpr float labelPadding = 12.0f;
inline constexpr wchar_t labelFont[] = L"Segoe UI";
inline const auto shelfTop = D2D1::ColorF(0.97f, 0.98f, 1.0f, 0.78f);
inline const auto shelfBottom = D2D1::ColorF(0.85f, 0.88f, 0.94f, 0.60f);
inline const auto rim = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.82f);
inline const auto innerRim = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.28f);
inline const auto shadow = D2D1::ColorF(0.02f, 0.04f, 0.08f, 0.038f);
inline const auto separator = D2D1::ColorF(0.12f, 0.15f, 0.20f, 0.18f);
inline const auto separatorHighlight = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.40f);
inline const auto runningDot = D2D1::ColorF(0.12f, 0.14f, 0.18f, 0.85f);
inline const auto runningDotGlow = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.35f);
inline const auto labelFill = D2D1::ColorF(0.12f, 0.13f, 0.16f, 0.88f);
inline const auto labelRim = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f);
inline const auto labelText = D2D1::ColorF(0.98f, 0.98f, 0.99f, 1.0f);
inline const auto trigger = D2D1::ColorF(0.80f, 0.83f, 0.88f, 0.65f);
inline const auto hitRegion = D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f);
inline const auto pinInsertion = D2D1::ColorF(0.0f, 0.478f, 1.0f, 1.0f);
} // namespace dock::theme
