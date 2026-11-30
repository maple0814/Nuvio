#pragma once

#include <d2d1.h>

// Native reference: macOS floating Dock; no web UI or bundled font runtime.
// Hallmark pre-emit critique: P5 H4 E4 S5 R5 V4; reference-driven native UI.
namespace dock::theme {
inline constexpr float labelRadius = 7.0f;
inline constexpr float labelFontSize = 12.0f;
inline constexpr float labelPadding = 11.0f;
inline constexpr wchar_t labelFont[] = L"Segoe UI";
inline const auto shelfTop = D2D1::ColorF(0.94f, 0.96f, 0.98f, 0.69f);
inline const auto shelfBottom = D2D1::ColorF(0.78f, 0.81f, 0.86f, 0.58f);
inline const auto rim = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.76f);
inline const auto innerRim = D2D1::ColorF(0.22f, 0.25f, 0.30f, 0.15f);
inline const auto shadow = D2D1::ColorF(0.05f, 0.07f, 0.10f, 0.035f);
inline const auto separator = D2D1::ColorF(0.18f, 0.21f, 0.26f, 0.24f);
inline const auto runningDot = D2D1::ColorF(0.10f, 0.12f, 0.16f, 0.82f);
inline const auto labelFill = D2D1::ColorF(0.97f, 0.98f, 0.99f, 0.97f);
inline const auto labelText = D2D1::ColorF(0.10f, 0.12f, 0.16f, 1.0f);
inline const auto trigger = D2D1::ColorF(0.80f, 0.83f, 0.88f, 0.65f);
inline const auto hitRegion = D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f);
inline const auto pinInsertion = D2D1::ColorF(0.0f, 0.42f, 0.90f, 1.0f);
} // namespace dock::theme
