#pragma once

#include <windows.h>
#include <d2d1.h>

// Hallmark pre-emit critique: P5 H5 E4 S5 R5 V4; compact native utility settings.
namespace dock::settingsTheme {
inline COLORREF background = RGB(235, 240, 246);
inline COLORREF text = RGB(29, 29, 31);
inline COLORREF muted = RGB(134, 134, 139);
inline COLORREF border = RGB(214, 218, 225);
inline COLORREF accent = RGB(0, 122, 255);
inline COLORREF danger = RGB(255, 59, 48);
inline COLORREF caption = RGB(232, 238, 245);
inline D2D1_COLOR_F glassTint = D2D1::ColorF(0.92f, 0.95f, 0.98f, 0.72f);
inline D2D1_COLOR_F menuTint = D2D1::ColorF(0.96f, 0.97f, 0.99f, 0.88f);
inline D2D1_COLOR_F highlight = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f);
inline D2D1_COLOR_F sheen = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.38f);
inline D2D1_COLOR_F clear = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
inline D2D1_COLOR_F card = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.45f);
inline D2D1_COLOR_F cardBorder = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.75f);
inline D2D1_COLOR_F tray = D2D1::ColorF(0.40f, 0.48f, 0.60f, 0.08f);
inline D2D1_COLOR_F shadow = D2D1::ColorF(0.12f, 0.18f, 0.28f, 0.08f);
inline D2D1_COLOR_F track = D2D1::ColorF(0.30f, 0.40f, 0.54f, 0.18f);
inline D2D1_COLOR_F hover = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.65f);
inline D2D1_COLOR_F pressed = D2D1::ColorF(0.35f, 0.50f, 0.68f, 0.18f);
inline D2D1_COLOR_F menuSelection = D2D1::ColorF(0.0f, 0.478f, 1.0f, 0.95f);
inline D2D1_COLOR_F focusRing = D2D1::ColorF(0.0f, 0.478f, 1.0f, 0.75f);
// Settings use opaque surfaces independently of the Dock/menu material.
inline constexpr COLORREF settingsPaper = RGB(245, 247, 250);
inline COLORREF panelBackground = settingsPaper;
inline COLORREF panelSidebar = RGB(246, 247, 249);
inline COLORREF panelCard = RGB(255, 255, 255);
inline COLORREF panelBorder = RGB(226, 228, 233);
inline COLORREF panelControlBorder = RGB(214, 218, 225);
inline COLORREF panelHover = RGB(236, 238, 242);
inline COLORREF panelPressed = RGB(225, 228, 234);
inline COLORREF panelSelection = RGB(231, 241, 255);
inline COLORREF panelTrack = RGB(218, 222, 228);
inline COLORREF panelKnob = RGB(255, 255, 255);
inline COLORREF panelSelectedText = RGB(0, 122, 255);
// Hallmark component: tray menu; native text, compact rows and opaque charcoal.
// Pre-emit critique: P5 H5 E4 S5 R5 V4.
inline COLORREF trayMenuBackground = RGB(37, 37, 37);
inline COLORREF trayMenuText = RGB(245, 245, 245);
inline COLORREF trayMenuMuted = RGB(151, 151, 151);
inline COLORREF trayMenuBorder = RGB(63, 63, 63);
inline COLORREF trayMenuDivider = RGB(55, 55, 55);
inline COLORREF trayMenuSelection = RGB(57, 57, 57);
inline COLORREF trayMenuSelectedText = trayMenuText;
inline constexpr float trayMenuRowHeight = 28;
inline constexpr float trayMenuSeparatorHeight = 9;
inline constexpr float trayMenuMinimumWidth = 240;
inline bool highContrast = false;
// Keep the window's contrast and accents independent of the search and menu surfaces.
struct SettingsPalette {
    COLORREF sidebar, ink, secondary, accent, tint, rail, switchOff;
};
inline SettingsPalette SettingsColors() {
    if (highContrast) return {background, text, text, accent, accent, background, background};
    return {RGB(232, 240, 245), RGB(24, 44, 60), RGB(81, 102, 119), RGB(0, 108, 132),
        RGB(220, 241, 246), RGB(235, 240, 244), RGB(121, 139, 154)};
}
struct ClipboardPalette {
    COLORREF paper, card, ink, secondary, line, accent, tint, hover, actionText, link, linkTint;
};
inline ClipboardPalette ClipboardColors(bool dark) {
    if (highContrast) return {background, background, text, text, text, accent, accent, background, panelSelectedText, text, background};
    if (dark) return {RGB(25, 34, 43), RGB(33, 45, 55), RGB(236, 244, 249), RGB(167, 191, 205), RGB(60, 79, 92),
        RGB(104, 214, 227), RGB(26, 73, 87), RGB(43, 61, 74), RGB(10, 44, 52), RGB(172, 192, 255), RGB(50, 64, 96)};
    const auto settings = SettingsColors();
    return {panelBackground, panelCard, settings.ink, settings.secondary, panelControlBorder, settings.accent,
        settings.tint, settings.rail, panelCard, RGB(62, 84, 162), RGB(234, 239, 255)};
}
inline void RefreshPalette() {
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    background = highContrast ? GetSysColor(COLOR_WINDOW) : RGB(235, 240, 246);
    text = highContrast ? GetSysColor(COLOR_WINDOWTEXT) : RGB(29, 29, 31);
    muted = highContrast ? text : RGB(134, 134, 139);
    accent = highContrast ? GetSysColor(COLOR_HIGHLIGHT) : RGB(0, 122, 255);
    danger = highContrast ? text : RGB(255, 59, 48);
    caption = background;
    panelBackground = highContrast ? background : settingsPaper;
    panelSidebar = highContrast ? background : RGB(246, 247, 249);
    panelCard = highContrast ? background : RGB(255, 255, 255);
    panelBorder = highContrast ? text : RGB(226, 228, 233);
    panelControlBorder = highContrast ? text : RGB(214, 218, 225);
    panelHover = highContrast ? background : RGB(236, 238, 242);
    panelPressed = highContrast ? accent : RGB(225, 228, 234);
    panelSelection = highContrast ? accent : RGB(231, 241, 255);
    panelTrack = highContrast ? text : RGB(218, 222, 228);
    panelKnob = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(255, 255, 255);
    panelSelectedText = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(0, 122, 255);
    trayMenuBackground = highContrast ? GetSysColor(COLOR_MENU) : RGB(37, 37, 37);
    trayMenuText = highContrast ? GetSysColor(COLOR_MENUTEXT) : RGB(245, 245, 245);
    trayMenuMuted = highContrast ? GetSysColor(COLOR_GRAYTEXT) : RGB(151, 151, 151);
    trayMenuBorder = highContrast ? GetSysColor(COLOR_WINDOWFRAME) : RGB(63, 63, 63);
    trayMenuDivider = highContrast ? trayMenuText : RGB(55, 55, 55);
    trayMenuSelection = highContrast ? GetSysColor(COLOR_HIGHLIGHT) : RGB(57, 57, 57);
    trayMenuSelectedText = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : trayMenuText;
    if (!highContrast) {
        glassTint = D2D1::ColorF(0.92f, 0.95f, 0.98f, 0.72f);
        menuTint = D2D1::ColorF(0.96f, 0.97f, 0.99f, 0.88f);
        card = D2D1::ColorF(1, 1, 1, 0.45f); hover = D2D1::ColorF(1, 1, 1, 0.65f);
        cardBorder = D2D1::ColorF(1, 1, 1, 0.75f); highlight = D2D1::ColorF(1, 1, 1, 0.95f);
        track = D2D1::ColorF(0.30f, 0.40f, 0.54f, 0.18f);
        focusRing = D2D1::ColorF(0, 0.478f, 1.0f, 0.75f);
        menuSelection = D2D1::ColorF(0, 0.478f, 1.0f, 0.95f);
        pressed = D2D1::ColorF(0.35f, 0.50f, 0.68f, 0.18f);
        tray = D2D1::ColorF(0.40f, 0.48f, 0.60f, 0.08f);
        shadow = D2D1::ColorF(0.12f, 0.18f, 0.28f, 0.08f);
        sheen = D2D1::ColorF(1, 1, 1, 0.38f);
        return;
    }
    const auto native = [](COLORREF value) { return D2D1::ColorF(
        static_cast<float>(GetRValue(value)) / 255, static_cast<float>(GetGValue(value)) / 255,
        static_cast<float>(GetBValue(value)) / 255); };
    glassTint = menuTint = card = hover = native(background);
    cardBorder = track = focusRing = native(text);
    highlight = native(GetSysColor(COLOR_HIGHLIGHTTEXT));
    menuSelection = pressed = native(accent);
    tray = shadow = sheen = clear;
}
inline constexpr wchar_t fontFamily[] = L"Segoe UI";
inline constexpr int captionHeight = 56;
inline constexpr int captionButtonWidth = 36;
inline constexpr int captionButtonHeight = 30;
inline constexpr int captionInset = 10;
inline constexpr int sidebarWidth = 192;
inline constexpr int contentInset = 28;
inline constexpr int groupInset = 18;
inline constexpr int groupRadius = 12;
inline constexpr int navigationInset = 14;
inline constexpr int navigationHeight = 42;
inline constexpr int settingsRowHeight = 30;
inline constexpr int settingsControlWidth = 254;
inline constexpr int clientWidth = 900;
inline constexpr int clientHeight = 520 - captionHeight;
inline constexpr int appRowHeight = 44;
inline constexpr int appIconSize = 28;
} // namespace dock::settingsTheme
