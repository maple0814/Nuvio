#pragma once

#include "dock_model.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dock { struct IconImage; struct DockAppearance; }

namespace dock::glass {
class Session {
public:
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
};

// Batch child-window changes. WM_SETREDRAW also changes WS_VISIBLE, so leave hidden
// windows alone and restore keyboard focus only after the update has finished.
class PageUpdate {
public:
    explicit PageUpdate(HWND window) : owner_(IsWindowVisible(window) ? window : nullptr) {
        if (owner_) SendMessageW(owner_, WM_SETREDRAW, FALSE, 0);
    }
    ~PageUpdate() {
        if (!owner_) return;
        SendMessageW(owner_, WM_SETREDRAW, TRUE, 0);
        RedrawWindow(owner_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
    PageUpdate(const PageUpdate&) = delete;
    PageUpdate& operator=(const PageUpdate&) = delete;
private:
    HWND owner_;
};

enum class Font { Body, Small, Title, Emphasis, Compact, Heading, Section, Detail, Result, StatusBar, Count };
class LayeredSurface {
public:
    explicit LayeredSurface(SIZE size);
    ~LayeredSurface();
    LayeredSurface(const LayeredSurface&) = delete;
    LayeredSurface& operator=(const LayeredSurface&) = delete;
    HDC Dc() const { return dc_; }
    SIZE Size() const { return size_; }
    bool CaptureDesktop(POINT origin);
    std::optional<COLORREF> BackdropColor(const LayeredSurface& desktop, POINT origin, LONG x, LONG y) const;
    void Present(HWND window);
private:
    SIZE size_;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_ = nullptr;
    const RGBQUAD* pixels_ = nullptr;
    std::optional<POINT> presentedAt_;
};

class Canvas {
public:
    Canvas(HDC destination, RECT rectangle, UINT dpi);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    void Translate(float x, float y);
    void Clear(D2D1_COLOR_F color);
    void Fill(D2D1_RECT_F rectangle, D2D1_COLOR_F color);
    void Shelf(D2D1_RECT_F rectangle, const DockAppearance& appearance);
    void Round(D2D1_RECT_F rectangle, float radius, D2D1_COLOR_F fill);
    void Rim(D2D1_RECT_F rectangle, float radius, D2D1_COLOR_F color, float thickness = 1);
    void Line(float x1, float y1, float x2, float y2, D2D1_COLOR_F color, float thickness = 1);
    void Circle(float x, float y, float radius, D2D1_COLOR_F color);
    void Image(const IconImage& image, D2D1_RECT_F rectangle);
    void SvgIcon(UINT resourceId, D2D1_POINT_2F origin, float size, D2D1_COLOR_F stroke);
    void Text(std::wstring_view text, D2D1_RECT_F rectangle, D2D1_COLOR_F color,
        Font font = Font::Body, DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING,
        bool multiline = false);
    void Sheen(D2D1_RECT_F rectangle, float radius);
private:
    float scale_;
};

D2D1_COLOR_F Color(COLORREF color, float alpha = 1);
D2D1_COLOR_F Alpha(D2D1_COLOR_F color, float alpha);
float TextWidth(std::wstring_view text, Font font = Font::Body);
float WrappedTextHeight(std::wstring_view text, float width, Font font = Font::Body);
bool TransparencyEnabled();
void ApplyBackdrop(HWND window, bool allowGlass = true);
void ApplyBackdrop(HWND window, Material material);
bool HasBackdrop(HWND window);
void SetMaterial(Material material);
float SurfaceAlpha(HWND window, float alpha);

enum class ControlKind { Button, Switch, Slider, Combo };
inline constexpr UINT paintControlMessage = WM_APP + 40;
struct ControlPaint {
    HWND window;
    HDC dc;
    RECT rectangle;
    UINT state;
};
void StyleControl(HWND window, ControlKind kind = ControlKind::Button);
bool Hovered(HWND window);

enum class Symbol { None, Open, Add, AutoHide, Settings, Help, Info, Replay, Quit, Close, Pin, Desktop };
struct MenuItem {
    UINT command;
    std::wstring label;
    Symbol symbol = Symbol::None;
    bool disabled = false;
    bool checked = false;
    bool separator = false;
    bool destructive = false;
};
enum class MenuStyle { Glass, SolidDock, SolidTray };
UINT TrackMenu(HWND owner, POINT point, std::vector<MenuItem> items, MenuStyle style = MenuStyle::Glass);
bool MeasureMenu(MEASUREITEMSTRUCT* item);
bool DrawMenu(DRAWITEMSTRUCT* item);
} // namespace dock::glass
