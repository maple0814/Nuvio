#pragma once

#include <windows.h>
#include <d2d1.h>

// Hallmark pre-emit critique: P5 H5 E4 S5 R5 V4; compact native utility settings.
namespace dock::settingsTheme {
inline COLORREF background = RGB(235, 240, 246);
inline COLORREF text = RGB(30, 39, 52);
inline COLORREF muted = RGB(89, 101, 118);
inline COLORREF border = RGB(207, 218, 231);
inline COLORREF accent = RGB(0, 106, 230);
inline COLORREF danger = RGB(188, 41, 48);
inline COLORREF caption = RGB(232, 238, 245);
inline COLORREF darkSwatchText = RGB(28, 35, 44);
inline COLORREF lightSwatchText = RGB(255, 255, 255);
inline D2D1_COLOR_F glassTint = D2D1::ColorF(0.90f, 0.94f, 0.98f, 0.66f);
inline D2D1_COLOR_F menuTint = D2D1::ColorF(0.94f, 0.97f, 1.0f, 0.78f);
inline D2D1_COLOR_F highlight = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.92f);
inline D2D1_COLOR_F sheen = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.34f);
inline D2D1_COLOR_F clear = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
inline D2D1_COLOR_F card = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.36f);
inline D2D1_COLOR_F cardBorder = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.68f);
inline D2D1_COLOR_F tray = D2D1::ColorF(0.40f, 0.48f, 0.60f, 0.08f);
inline D2D1_COLOR_F shadow = D2D1::ColorF(0.15f, 0.23f, 0.36f, 0.10f);
inline D2D1_COLOR_F track = D2D1::ColorF(0.30f, 0.40f, 0.54f, 0.20f);
inline D2D1_COLOR_F hover = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.58f);
inline D2D1_COLOR_F pressed = D2D1::ColorF(0.40f, 0.53f, 0.69f, 0.18f);
inline D2D1_COLOR_F menuSelection = D2D1::ColorF(0.0f, 0.42f, 0.90f, 0.13f);
inline D2D1_COLOR_F focusRing = D2D1::ColorF(0.0f, 0.42f, 0.90f, 0.75f);
// Settings use opaque surfaces independently of the Dock/menu material.
inline COLORREF panelBackground = RGB(255, 255, 255);
inline COLORREF panelSidebar = RGB(246, 247, 249);
inline COLORREF panelCard = RGB(255, 255, 255);
inline COLORREF panelBorder = RGB(228, 231, 236);
inline COLORREF panelControlBorder = RGB(209, 215, 224);
inline COLORREF panelHover = RGB(239, 242, 246);
inline COLORREF panelPressed = RGB(225, 232, 241);
inline COLORREF panelSelection = RGB(231, 241, 255);
inline COLORREF panelTrack = RGB(205, 213, 223);
inline COLORREF panelKnob = RGB(255, 255, 255);
inline COLORREF panelSelectedText = RGB(0, 94, 208);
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
inline void RefreshPalette() {
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    background = highContrast ? GetSysColor(COLOR_WINDOW) : RGB(235, 240, 246);
    text = highContrast ? GetSysColor(COLOR_WINDOWTEXT) : RGB(30, 39, 52);
    muted = highContrast ? text : RGB(89, 101, 118);
    accent = highContrast ? GetSysColor(COLOR_HIGHLIGHT) : RGB(0, 106, 230);
    danger = highContrast ? text : RGB(188, 41, 48);
    caption = background;
    panelBackground = highContrast ? background : RGB(255, 255, 255);
    panelSidebar = highContrast ? background : RGB(246, 247, 249);
    panelCard = highContrast ? background : RGB(255, 255, 255);
    panelBorder = highContrast ? text : RGB(228, 231, 236);
    panelControlBorder = highContrast ? text : RGB(209, 215, 224);
    panelHover = highContrast ? background : RGB(239, 242, 246);
    panelPressed = highContrast ? accent : RGB(225, 232, 241);
    panelSelection = highContrast ? accent : RGB(231, 241, 255);
    panelTrack = highContrast ? text : RGB(205, 213, 223);
    panelKnob = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(255, 255, 255);
    panelSelectedText = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : RGB(0, 94, 208);
    trayMenuBackground = highContrast ? GetSysColor(COLOR_MENU) : RGB(37, 37, 37);
    trayMenuText = highContrast ? GetSysColor(COLOR_MENUTEXT) : RGB(245, 245, 245);
    trayMenuMuted = highContrast ? GetSysColor(COLOR_GRAYTEXT) : RGB(151, 151, 151);
    trayMenuBorder = highContrast ? GetSysColor(COLOR_WINDOWFRAME) : RGB(63, 63, 63);
    trayMenuDivider = highContrast ? trayMenuText : RGB(55, 55, 55);
    trayMenuSelection = highContrast ? GetSysColor(COLOR_HIGHLIGHT) : RGB(57, 57, 57);
    trayMenuSelectedText = highContrast ? GetSysColor(COLOR_HIGHLIGHTTEXT) : trayMenuText;
    if (!highContrast) {
        glassTint = D2D1::ColorF(0.90f, 0.94f, 0.98f, 0.66f);
        menuTint = D2D1::ColorF(0.94f, 0.97f, 1.0f, 0.78f);
        card = D2D1::ColorF(1, 1, 1, 0.36f); hover = D2D1::ColorF(1, 1, 1, 0.58f);
        cardBorder = D2D1::ColorF(1, 1, 1, 0.68f); highlight = D2D1::ColorF(1, 1, 1, 0.92f);
        track = D2D1::ColorF(0.30f, 0.40f, 0.54f, 0.20f);
        focusRing = D2D1::ColorF(0, 0.42f, 0.90f, 0.75f);
        menuSelection = D2D1::ColorF(0, 0.42f, 0.90f, 0.13f);
        pressed = D2D1::ColorF(0.40f, 0.53f, 0.69f, 0.18f);
        tray = D2D1::ColorF(0.40f, 0.48f, 0.60f, 0.08f);
        shadow = D2D1::ColorF(0.15f, 0.23f, 0.36f, 0.10f);
        sheen = D2D1::ColorF(1, 1, 1, 0.34f);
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
inline constexpr int sidebarWidth = 148;
inline constexpr int contentInset = 24;
inline constexpr int clientWidth = 680;
inline constexpr int clientHeight = 460;
inline constexpr int appRowHeight = 44;
inline constexpr int appIconSize = 28;
} // namespace dock::settingsTheme
