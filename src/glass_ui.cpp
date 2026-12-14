#include "glass_ui.hpp"
#include "renderer.hpp"
#include "settings_theme.hpp"

#include <commctrl.h>
#include <d2d1_3.h>
#include <dwmapi.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <unordered_map>

namespace dock::glass {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t backdropProperty[] = L"WinDock.GlassBackdrop";
constexpr wchar_t hoverProperty[] = L"WinDock.GlassHover";
constexpr UINT_PTR controlSubclass = 0x574401;
constexpr UINT_PTR menuSubclass = 0x574402;

struct SvgIconResource {
    ComPtr<ID2D1SvgDocument> document;
    ComPtr<ID2D1SvgPaint> stroke;
};

struct Resources {
    ComPtr<ID2D1Factory> factory;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    ComPtr<ID2D1GradientStopCollection> sheenStops;
    ComPtr<ID2D1LinearGradientBrush> sheenBrush;
    ComPtr<IDWriteFactory> textFactory;
    std::array<ComPtr<IDWriteTextFormat>, static_cast<std::size_t>(Font::Count)> fonts;
    ComPtr<ID2D1DeviceContext5> svgContext;
    std::unordered_map<UINT, SvgIconResource> svgIcons;

    Resources() {
        Check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "UI factory");
        const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        Check(factory->CreateDCRenderTarget(&properties, target.GetAddressOf()), "UI target");
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        Check(target->CreateSolidColorBrush(settingsTheme::highlight, brush.GetAddressOf()), "UI brush");
        const D2D1_GRADIENT_STOP stops[] = {
            {0, settingsTheme::sheen}, {1, settingsTheme::clear}
        };
        Check(target->CreateGradientStopCollection(stops, 2, sheenStops.GetAddressOf()), "UI sheen");
        Check(target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(), D2D1::Point2F(0, 1)), sheenStops.Get(), sheenBrush.GetAddressOf()), "UI sheen brush");
        Check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(textFactory.GetAddressOf())), "UI text factory");
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        const wchar_t* family = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0) ?
            metrics.lfMessageFont.lfFaceName : settingsTheme::fontFamily;
        constexpr std::array<float, static_cast<std::size_t>(Font::Count)> sizes{
            13, 13, 18, 13, 10.5f, 22, 12, 11.5f, 10.5f, 13
        };
        for (std::size_t i = 0; i < fonts.size(); ++i) {
            const auto font = static_cast<Font>(i);
            // Share body formats to avoid extra Latin/CJK font caches in short-lived panels.
            if (font == Font::Small) {
                fonts[i] = fonts[0];
                continue;
            }
            const bool semibold = font == Font::Title || font == Font::Emphasis || font == Font::Heading ||
                font == Font::Section || font == Font::Result;
            Check(textFactory->CreateTextFormat(family, nullptr,
                semibold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sizes[i], L"en-us",
                fonts[i].GetAddressOf()), "UI font");
            ComPtr<IDWriteInlineObject> ellipsis;
            Check(textFactory->CreateEllipsisTrimmingSign(fonts[i].Get(), ellipsis.GetAddressOf()), "UI ellipsis");
            const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            fonts[i]->SetTrimming(&trimming, ellipsis.Get());
        }
    }
};
std::unique_ptr<Resources> resources;
unsigned sessionCount = 0;
Material material = Material::Frosted;
Resources& Graphics() {
    if (!resources) resources = std::make_unique<Resources>();
    return *resources;
}

struct Subclasses {
    HMODULE module = LoadLibraryW(L"comctl32.dll");
    using SetFunction = BOOL(WINAPI*)(HWND, SUBCLASSPROC, UINT_PTR, DWORD_PTR);
    using RemoveFunction = BOOL(WINAPI*)(HWND, SUBCLASSPROC, UINT_PTR);
    using DefaultFunction = LRESULT(WINAPI*)(HWND, UINT, WPARAM, LPARAM);
    SetFunction set = module ? reinterpret_cast<SetFunction>(GetProcAddress(module, "SetWindowSubclass")) : nullptr;
    RemoveFunction remove = module ? reinterpret_cast<RemoveFunction>(GetProcAddress(module, "RemoveWindowSubclass")) : nullptr;
    DefaultFunction original = module ? reinterpret_cast<DefaultFunction>(GetProcAddress(module, "DefSubclassProc")) : nullptr;
};
Subclasses& SubclassApi() { static Subclasses api; return api; }

LRESULT CALLBACK ControlProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) {
    auto& api = SubclassApi();
    const auto kind = static_cast<ControlKind>(data);
    if (message == WM_MOUSEMOVE && !Hovered(window)) {
        SetPropW(window, hoverProperty, reinterpret_cast<HANDLE>(1));
        TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE, window, 0};
        TrackMouseEvent(&tracking);
        InvalidateRect(window, nullptr, FALSE);
    } else if (message == WM_MOUSELEAVE) {
        RemovePropW(window, hoverProperty);
        InvalidateRect(window, nullptr, FALSE);
    }
    if (kind != ControlKind::Button &&
        (message == WM_PAINT || message == WM_PRINTCLIENT || message == WM_PRINT)) {
        PAINTSTRUCT paint{};
        const HDC dc = message == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wparam);
        ControlPaint request{window, dc, {}, 0};
        GetClientRect(window, &request.rectangle);
        if (GetFocus() == window) request.state |= ODS_FOCUS;
        if (!IsWindowEnabled(window)) request.state |= ODS_DISABLED;
        if (kind == ControlKind::Switch && (SendMessageW(window, BM_GETSTATE, 0, 0) & BST_PUSHED)) {
            request.state |= ODS_SELECTED;
        }
        SendMessageW(GetParent(window), paintControlMessage, 0, reinterpret_cast<LPARAM>(&request));
        if (message == WM_PAINT) EndPaint(window, &paint);
        return 0;
    }
    if (kind != ControlKind::Button && message == WM_ERASEBKGND) return 1;
    if (message == WM_NCDESTROY) {
        RemovePropW(window, hoverProperty);
        api.remove(window, ControlProc, controlSubclass);
    }
    const LRESULT result = api.original(window, message, wparam, lparam);
    if (message == WM_SETFOCUS || message == WM_KILLFOCUS || message == WM_ENABLE ||
        message == BM_SETCHECK || message == TBM_SETPOS || message == WM_UPDATEUISTATE) {
        InvalidateRect(window, nullptr, FALSE);
    }
    return result;
}

struct MenuContext {
    HMENU menu;
    HWND popup = nullptr;
    UINT dpi;
    std::vector<MenuItem>* items;
    MenuStyle style;
    float width = 0;
};
thread_local MenuContext* activeMenu = nullptr;
bool SolidMenu() { return activeMenu && activeMenu->style != MenuStyle::Glass; }
bool DockMenu() { return activeMenu && activeMenu->style == MenuStyle::SolidDock; }

constexpr float solidMenuTextInset = 26;
constexpr float solidMenuTextEndInset = 16;
constexpr float dockMenuMinimumWidth = 152;

void DrawSymbol(Canvas& canvas, Symbol symbol, float x, float y, D2D1_COLOR_F color) {
    const auto line = [&](float a, float b, float c, float d) { canvas.Line(x + a, y + b, x + c, y + d, color, 1.4f); };
    switch (symbol) {
    case Symbol::Add: line(8, 2, 8, 14); line(2, 8, 14, 8); break;
    case Symbol::Close: case Symbol::Quit:
        canvas.Rim(D2D1::RectF(x + 1, y + 1, x + 15, y + 15), 7, color, 1.3f);
        line(5, 5, 11, 11); line(5, 11, 11, 5); break;
    case Symbol::Settings:
        canvas.Rim(D2D1::RectF(x + 4, y + 4, x + 12, y + 12), 4, color, 1.3f);
        for (int i = 0; i < 8; ++i) {
            const float angle = static_cast<float>(i) * 0.785398f;
            line(8 + std::cos(angle) * 5, 8 + std::sin(angle) * 5,
                8 + std::cos(angle) * 7.5f, 8 + std::sin(angle) * 7.5f);
        }
        break;
    case Symbol::Help: case Symbol::Info:
        canvas.Rim(D2D1::RectF(x + 1, y + 1, x + 15, y + 15), 7, color, 1.3f);
        canvas.Text(symbol == Symbol::Help ? L"?" : L"i", D2D1::RectF(x, y - 1, x + 16, y + 17),
            color, Font::Small, DWRITE_TEXT_ALIGNMENT_CENTER); break;
    case Symbol::AutoHide:
        canvas.Rim(D2D1::RectF(x + 1, y + 3, x + 15, y + 13), 3, color, 1.3f);
        line(5, 10, 11, 10); break;
    case Symbol::Pin: line(5, 2, 11, 2); line(5, 2, 5, 7); line(11, 2, 11, 7);
        line(3, 9, 13, 9); line(5, 7, 3, 9); line(11, 7, 13, 9); line(8, 9, 8, 15); break;
    case Symbol::Replay: canvas.Rim(D2D1::RectF(x + 3, y + 3, x + 14, y + 14), 5, color, 1.3f);
        line(2, 1, 2, 6); line(2, 6, 7, 6); break;
    case Symbol::Desktop:
        canvas.Rim(D2D1::RectF(x + 1, y + 2, x + 15, y + 12), 2, color, 1.3f);
        line(8, 12, 8, 15); line(5, 15, 11, 15); break;
    case Symbol::Open: canvas.Rim(D2D1::RectF(x + 1, y + 5, x + 11, y + 15), 2, color, 1.3f);
        line(7, 1, 15, 1); line(15, 1, 15, 9); line(7, 9, 15, 1); break;
    default: break;
    }
}

void MenuBase(Canvas& canvas, D2D1_RECT_F rect) {
    if (SolidMenu()) {
        canvas.Clear(Color(settingsTheme::trayMenuBackground));
        return;
    }
    const bool backdrop = activeMenu && HasBackdrop(activeMenu->popup);
    canvas.Clear(Alpha(settingsTheme::menuTint, backdrop ? SurfaceAlpha(activeMenu->popup, settingsTheme::menuTint.a) : 1));
    canvas.Sheen(rect, 10);
}

void MenuRow(Canvas& canvas, const MenuItem& entry, float width, float height, UINT state) {
    if (SolidMenu()) {
        if (entry.separator) {
            canvas.Line(10, height * 0.5f, width - 10, height * 0.5f, Color(settingsTheme::trayMenuDivider));
            return;
        }
        const bool disabled = entry.disabled || (state & (ODS_DISABLED | ODS_GRAYED));
        const bool selected = !disabled && (state & ODS_SELECTED);
        if (selected) {
            canvas.Round(D2D1::RectF(4, 1, width - 4, height - 1), 5, Color(settingsTheme::trayMenuSelection));
        }
        const auto text = Color(disabled ? settingsTheme::trayMenuMuted :
            selected ? settingsTheme::trayMenuSelectedText : settingsTheme::trayMenuText);
        canvas.Text(entry.label, D2D1::RectF(solidMenuTextInset, 0, width - solidMenuTextEndInset, height), text);
        if (entry.checked) {
            canvas.Line(9, height * 0.5f, 12, height * 0.5f + 3, text, 1.5f);
            canvas.Line(12, height * 0.5f + 3, 18, height * 0.5f - 4, text, 1.5f);
        } else if (DockMenu()) {
            DrawSymbol(canvas, entry.symbol, 6, (height - 16) * 0.5f, text);
        }
        return;
    }
    const bool disabled = entry.disabled || (state & (ODS_DISABLED | ODS_GRAYED));
    const bool selected = !disabled && (state & ODS_SELECTED);
    if (entry.separator) {
        canvas.Line(12, height * 0.5f, width - 12, height * 0.5f, Alpha(Color(settingsTheme::muted), 0.22f));
        return;
    }
    if (disabled) {
        canvas.Text(entry.label, D2D1::RectF(41, 0, width - 30, height), Color(settingsTheme::muted), Font::Body);
        return;
    }
    if (selected) {
        const auto fill = entry.destructive ? Alpha(Color(settingsTheme::danger), 0.18f) : settingsTheme::menuSelection;
        canvas.Round(D2D1::RectF(5, 2, width - 5, height - 2), 6, fill);
    }
    const auto text = (selected && !entry.destructive && !settingsTheme::highContrast) ?
        D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f) :
        (entry.destructive ? Color(settingsTheme::danger) : Color(settingsTheme::text));
    DrawSymbol(canvas, entry.symbol, 14, (height - 16) * 0.5f, text);
    canvas.Text(entry.label, D2D1::RectF(41, 0, width - 30, height), text);
    if (entry.checked) {
        canvas.Line(width - 23, height * 0.5f, width - 20, height * 0.5f + 3, text, 1.6f);
        canvas.Line(width - 20, height * 0.5f + 3, width - 14, height * 0.5f - 4, text, 1.6f);
    }
}

void PaintMenuWindow(HWND window, HDC dc) {
    if (!activeMenu || !activeMenu->items) return;
    RECT client{};
    GetClientRect(window, &client);
    const float scale = static_cast<float>(activeMenu->dpi) / 96;
    Canvas canvas(dc, client, activeMenu->dpi);
    const float width = static_cast<float>(client.right) / scale;
    const float height = static_cast<float>(client.bottom) / scale;
    MenuBase(canvas, D2D1::RectF(0, 0, width, height));
    for (std::size_t index = 0; index < activeMenu->items->size(); ++index) {
        RECT rectangle{};
        if (!GetMenuItemRect(window, activeMenu->menu, static_cast<UINT>(index), &rectangle)) continue;
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&rectangle), 2);
        if (rectangle.bottom <= 0 || rectangle.top >= client.bottom) continue;
        MENUITEMINFOW item{sizeof(MENUITEMINFOW)};
        item.fMask = MIIM_STATE;
        GetMenuItemInfoW(activeMenu->menu, static_cast<UINT>(index), TRUE, &item);
        canvas.Translate(static_cast<float>(rectangle.left) / scale, static_cast<float>(rectangle.top) / scale);
        MenuRow(canvas, (*activeMenu->items)[index], static_cast<float>(rectangle.right - rectangle.left) / scale,
            static_cast<float>(rectangle.bottom - rectangle.top) / scale, item.fState & MFS_HILITE ? ODS_SELECTED : 0);
    }
    canvas.Translate(0, 0);
    if (!SolidMenu()) {
        canvas.Rim(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), 10, settingsTheme::cardBorder);
    }
}

void PaintMenuFrame(HWND window, HDC destination = nullptr) {
    const HDC dc = destination ? destination : GetWindowDC(window);
    if (!dc) return;
    RECT bounds{}, client{};
    GetWindowRect(window, &bounds);
    GetClientRect(window, &client);
    POINT origin{};
    ClientToScreen(window, &origin);
    OffsetRect(&client, origin.x - bounds.left, origin.y - bounds.top);
    OffsetRect(&bounds, -bounds.left, -bounds.top);
    // Native popup menus retain a nonclient frame even when their rows are owner-drawn.
    const HBRUSH brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const COLORREF previous = SetDCBrushColor(dc, settingsTheme::trayMenuBackground);
    const RECT edges[]{
        {0, 0, bounds.right, client.top}, {0, client.bottom, bounds.right, bounds.bottom},
        {0, client.top, client.left, client.bottom}, {client.right, client.top, bounds.right, client.bottom}
    };
    for (const auto& edge : edges) FillRect(dc, &edge, brush);
    SetDCBrushColor(dc, settingsTheme::trayMenuBorder);
    FrameRect(dc, &bounds, brush);
    SetDCBrushColor(dc, previous);
    if (!destination) ReleaseDC(window, dc);
}

void ApplyMenuAppearance(HWND window) {
    ApplyBackdrop(window, !SolidMenu());
    if (!SolidMenu()) return;
    const BOOL dark = !settingsTheme::highContrast;
    const auto corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &settingsTheme::trayMenuBorder, sizeof(COLORREF));
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &settingsTheme::trayMenuBackground, sizeof(COLORREF));
}

LRESULT CALLBACK MenuProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    auto& api = SubclassApi();
    if (message == WM_NCDESTROY) {
        RemovePropW(window, backdropProperty);
        api.remove(window, MenuProc, menuSubclass);
        if (activeMenu && activeMenu->popup == window) activeMenu->popup = nullptr;
        return api.original(window, message, wparam, lparam);
    }
    try {
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_PRINTCLIENT) { PaintMenuWindow(window, reinterpret_cast<HDC>(wparam)); return 0; }
        if (message == WM_NCPAINT) {
            if (SolidMenu()) PaintMenuFrame(window);
            return 0;
        }
        if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            const HDC dc = BeginPaint(window, &paint);
            try { PaintMenuWindow(window, dc); } catch (...) { EndPaint(window, &paint); throw; }
            EndPaint(window, &paint);
            return 0;
        }
        const LRESULT result = api.original(window, message, wparam, lparam);
        if (message == WM_PRINT && SolidMenu() && (lparam & PRF_NONCLIENT)) {
            PaintMenuFrame(window, reinterpret_cast<HDC>(wparam));
        }
        if (message == WM_CREATE || message == WM_THEMECHANGED || message == WM_SETTINGCHANGE) {
            ApplyMenuAppearance(window);
            InvalidateRect(window, nullptr, FALSE);
        }
        return result;
    } catch (...) { return 0; }
}

LRESULT CALLBACK MenuHook(int code, WPARAM wparam, LPARAM lparam) {
    if (code >= 0 && activeMenu) {
        const auto* event = reinterpret_cast<CWPSTRUCT*>(lparam);
        if (event->message == WM_CREATE) {
            wchar_t name[32]{};
            GetClassNameW(event->hwnd, name, 32);
            if (wcscmp(name, L"#32768") == 0) {
                auto& api = SubclassApi();
                if (api.set && api.set(event->hwnd, MenuProc, menuSubclass, 0)) activeMenu->popup = event->hwnd;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

MenuItem* Entry(ULONG_PTR data) {
    if (!activeMenu || activeMenu->items->empty()) return nullptr;
    const auto first = reinterpret_cast<std::uintptr_t>(activeMenu->items->data());
    const auto last = first + sizeof(MenuItem) * activeMenu->items->size();
    if (data < first || data >= last || (data - first) % sizeof(MenuItem)) return nullptr;
    return reinterpret_cast<MenuItem*>(data);
}
} // namespace

Session::Session() { ++sessionCount; }
Session::~Session() { if (--sessionCount == 0) resources.reset(); }

D2D1_COLOR_F Color(COLORREF color, float alpha) {
    return D2D1::ColorF(static_cast<float>(GetRValue(color)) / 255,
        static_cast<float>(GetGValue(color)) / 255, static_cast<float>(GetBValue(color)) / 255, alpha);
}
D2D1_COLOR_F Alpha(D2D1_COLOR_F color, float alpha) { color.a = alpha; return color; }

float TextWidth(std::wstring_view text, Font font) {
    if (text.empty()) return 0;
    auto& graphics = Graphics();
    ComPtr<IDWriteTextLayout> layout;
    Check(graphics.textFactory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
        graphics.fonts[static_cast<std::size_t>(font)].Get(), 1000, 100, layout.GetAddressOf()), "UI text measurement");
    DWRITE_TEXT_METRICS metrics{};
    Check(layout->GetMetrics(&metrics), "UI text metrics");
    return metrics.widthIncludingTrailingWhitespace;
}

float WrappedTextHeight(std::wstring_view text, float width, Font font) {
    auto& graphics = Graphics();
    ComPtr<IDWriteTextLayout> layout;
    Check(graphics.textFactory->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()),
        graphics.fonts[static_cast<std::size_t>(font)].Get(), width, 10000, layout.GetAddressOf()), "UI text measurement");
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    DWRITE_TEXT_METRICS metrics{};
    Check(layout->GetMetrics(&metrics), "UI text metrics");
    return metrics.height;
}

LayeredSurface::LayeredSurface(SIZE size) : size_(size) {
    if (size.cx <= 0 || size.cy <= 0) throw std::runtime_error("Invalid layered surface size");
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size.cx;
    info.bmiHeader.biHeight = -size.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) throw std::runtime_error("Layered surface DC creation failed");
    void* pixels = nullptr;
    bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap_) {
        DeleteDC(dc_);
        throw std::runtime_error("Layered surface bitmap creation failed");
    }
    pixels_ = static_cast<const RGBQUAD*>(pixels);
    previous_ = SelectObject(dc_, bitmap_);
}
LayeredSurface::~LayeredSurface() {
    if (previous_) SelectObject(dc_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (dc_) DeleteDC(dc_);
}
bool LayeredSurface::CaptureDesktop(POINT origin) {
    const HDC screen = GetDC(nullptr);
    if (!screen) return false;
    const BOOL copied = BitBlt(dc_, 0, 0, size_.cx, size_.cy, screen, origin.x, origin.y, SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screen);
    // Finish the GDI write before accessing the DIB pixels directly.
    return copied && GdiFlush();
}
std::optional<COLORREF> LayeredSurface::BackdropColor(const LayeredSurface& desktop, POINT origin, LONG x, LONG y) const {
    if (desktop.size_.cx != size_.cx || desktop.size_.cy != size_.cy || x < 0 || x >= size_.cx || y < 0 || y >= size_.cy) return {};
    const auto index = static_cast<std::size_t>(y) * size_.cx + x;
    const auto& composite = desktop.pixels_[index];
    if (!presentedAt_ || origin.x != presentedAt_->x || origin.y != presentedAt_->y)
        return RGB(composite.rgbRed, composite.rgbGreen, composite.rgbBlue);

    // Recover the backdrop from the desktop's composited color and our premultiplied pixel.
    const auto& pixel = pixels_[index];
    if (pixel.rgbReserved > 229) return {};
    const auto recover = [&](int channel, int rendered) {
        return std::clamp((channel - rendered) * 255 / (255 - pixel.rgbReserved), 0, 255);
    };
    return RGB(recover(composite.rgbRed, pixel.rgbRed), recover(composite.rgbGreen, pixel.rgbGreen),
        recover(composite.rgbBlue, pixel.rgbBlue));
}
void LayeredSurface::Present(HWND window) {
    RECT bounds{};
    if (!IsWindow(window) || !GetWindowRect(window, &bounds)) return;
    POINT destination{bounds.left, bounds.top}, source{};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(window, nullptr, &destination, &size_, dc_, &source, 0, &blend, ULW_ALPHA)) {
        throw std::runtime_error("Layered surface presentation failed");
    }
    presentedAt_ = destination;
}

Canvas::Canvas(HDC destination, RECT rectangle, UINT dpi) :
    scale_(static_cast<float>(dpi) / 96) {
    auto& r = Graphics();
    Check(r.target->BindDC(destination, &rectangle), "UI surface binding");
    r.target->BeginDraw();
    Translate(0, 0);
}
Canvas::~Canvas() {
    if (resources && resources->target->EndDraw() == D2DERR_RECREATE_TARGET) resources.reset();
}
void Canvas::Translate(float x, float y) {
    Graphics().target->SetTransform(D2D1::Matrix3x2F::Translation(x, y) * D2D1::Matrix3x2F::Scale(scale_, scale_));
}
void Canvas::Clear(D2D1_COLOR_F color) { Graphics().target->Clear(color); }
void Canvas::Fill(D2D1_RECT_F rectangle, D2D1_COLOR_F color) {
    auto& r = Graphics(); r.brush->SetColor(color); r.target->FillRectangle(rectangle, r.brush.Get());
}
void Canvas::Shelf(D2D1_RECT_F rectangle, const DockAppearance& appearance) {
    auto& r = Graphics();
    const auto stops = ShelfGradient(appearance);
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> brush;
    Check(r.target->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()),
        collection.GetAddressOf()), "UI shelf gradient");
    Check(r.target->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
        D2D1::Point2F(0, rectangle.top), D2D1::Point2F(0, rectangle.bottom)),
        collection.Get(), brush.GetAddressOf()), "UI shelf brush");
    brush->SetOpacity(appearance.material == Material::Solid ? 1.0f : appearance.opacity / 100.0f *
        (appearance.material == Material::Clear ? 0.7f : 1.0f));
    r.target->FillRectangle(rectangle, brush.Get());
}
void Canvas::Round(D2D1_RECT_F rectangle, float radius, D2D1_COLOR_F color) {
    auto& r = Graphics(); r.brush->SetColor(color);
    r.target->FillRoundedRectangle(D2D1::RoundedRect(rectangle, radius, radius), r.brush.Get());
}
void Canvas::Rim(D2D1_RECT_F rectangle, float radius, D2D1_COLOR_F color, float thickness) {
    auto& r = Graphics(); r.brush->SetColor(color);
    r.target->DrawRoundedRectangle(D2D1::RoundedRect(rectangle, radius, radius), r.brush.Get(), thickness);
}
void Canvas::Line(float x1, float y1, float x2, float y2, D2D1_COLOR_F color, float thickness) {
    auto& r = Graphics(); r.brush->SetColor(color);
    r.target->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), r.brush.Get(), thickness);
}
void Canvas::Circle(float x, float y, float radius, D2D1_COLOR_F color) {
    auto& r = Graphics(); r.brush->SetColor(color);
    r.target->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), r.brush.Get());
}
void Canvas::Image(const IconImage& image, D2D1_RECT_F rectangle) {
    if (image.pixels.empty() || !image.width || !image.height) return;
    auto& r = Graphics();
    if (!image.bitmap || image.bitmapTarget.Get() != r.target.Get()) {
        image.bitmap.Reset();
        image.bitmapTarget = r.target;
        Check(r.target->CreateBitmap(D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4,
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
            image.bitmap.GetAddressOf()), "List icon upload");
    }
    r.target->DrawBitmap(image.bitmap.Get(), rectangle, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}
void Canvas::SvgIcon(UINT resourceId, D2D1_POINT_2F origin, float size, D2D1_COLOR_F stroke) {
    auto& graphics = Graphics();
    if (!graphics.svgContext) Check(graphics.target.As(&graphics.svgContext), "UI SVG context");
    auto& icon = graphics.svgIcons[resourceId];
    if (!icon.document) {
        const auto module = GetModuleHandleW(nullptr);
        const auto resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        const auto loaded = resource ? LoadResource(module, resource) : nullptr;
        const auto* bytes = loaded ? static_cast<const BYTE*>(LockResource(loaded)) : nullptr;
        if (!bytes) throw std::runtime_error("UI SVG resource");
        ComPtr<IStream> stream;
        stream.Attach(SHCreateMemStream(bytes, SizeofResource(module, resource)));
        if (!stream) throw std::runtime_error("UI SVG stream");
        SvgIconResource parsed;
        Check(graphics.svgContext->CreateSvgDocument(stream.Get(), D2D1::SizeF(size, size), parsed.document.GetAddressOf()), "UI SVG document");
        ComPtr<ID2D1SvgElement> root;
        parsed.document->GetRoot(root.GetAddressOf());
        Check(root->GetAttributeValue(L"stroke", parsed.stroke.GetAddressOf()), "UI SVG stroke");
        icon = std::move(parsed);
    }
    Check(icon.document->SetViewportSize(D2D1::SizeF(size, size)), "UI SVG size");
    Check(icon.stroke->SetColor(stroke), "UI SVG color");
    D2D1_MATRIX_3X2_F transform{};
    graphics.target->GetTransform(&transform);
    graphics.target->SetTransform(D2D1::Matrix3x2F::Translation(origin.x, origin.y) * transform);
    graphics.svgContext->DrawSvgDocument(icon.document.Get());
    graphics.target->SetTransform(transform);
}
void Canvas::Text(std::wstring_view text, D2D1_RECT_F rectangle, D2D1_COLOR_F color, Font font,
    DWRITE_TEXT_ALIGNMENT alignment, bool multiline) {
    auto& r = Graphics();
    auto* format = r.fonts[static_cast<std::size_t>(font)].Get();
    format->SetTextAlignment(alignment);
    format->SetParagraphAlignment(multiline ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    format->SetWordWrapping(multiline ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    r.brush->SetColor(color);
    r.target->DrawTextW(text.data(), static_cast<UINT32>(text.size()), format, rectangle, r.brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Canvas::Sheen(D2D1_RECT_F rectangle, float radius) {
    auto& r = Graphics();
    if (settingsTheme::highContrast || material == Material::Solid) return;
    r.sheenBrush->SetStartPoint(D2D1::Point2F(rectangle.left, rectangle.top));
    r.sheenBrush->SetEndPoint(D2D1::Point2F(rectangle.left, rectangle.bottom));
    r.target->FillRoundedRectangle(D2D1::RoundedRect(rectangle, radius, radius), r.sheenBrush.Get());
}

bool HasBackdrop(HWND window) { return window && GetPropW(window, backdropProperty) != nullptr; }
void SetMaterial(Material value) { material = value; }
float SurfaceAlpha(HWND window, float alpha) {
    if (!HasBackdrop(window) || settingsTheme::highContrast || material == Material::Solid) return 1;
    return material == Material::Clear ? std::max(0.48f, alpha - 0.20f) : alpha;
}
bool TransparencyEnabled() {
    DWORD transparency = 1, bytes = sizeof(transparency);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &bytes);
    BOOL composition = FALSE;
    DwmIsCompositionEnabled(&composition);
    return composition && transparency && !settingsTheme::highContrast;
}
void ApplyBackdrop(HWND window, bool allowGlass) {
    ApplyBackdrop(window, allowGlass ? material : Material::Solid);
}
void ApplyBackdrop(HWND window, Material windowMaterial) {
    settingsTheme::RefreshPalette();
    bool enabled = false;
    if (windowMaterial != Material::Solid && TransparencyEnabled()) {
        const auto backdrop = DWMSBT_TRANSIENTWINDOW;
        const MARGINS margins{-1, -1, -1, -1};
        enabled = SUCCEEDED(DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop))) &&
            SUCCEEDED(DwmExtendFrameIntoClientArea(window, &margins));
    }
    if (!enabled) {
        const auto backdrop = DWMSBT_NONE;
        const MARGINS margins{};
        DwmSetWindowAttribute(window, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
        DwmExtendFrameIntoClientArea(window, &margins);
    }
    const auto corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    const BOOL dark = FALSE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const COLORREF caption = windowMaterial != Material::Solid ? settingsTheme::caption : settingsTheme::panelSidebar;
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    if (enabled) SetPropW(window, backdropProperty, reinterpret_cast<HANDLE>(1));
    else RemovePropW(window, backdropProperty);
}

void StyleControl(HWND window, ControlKind kind) {
    auto& api = SubclassApi();
    if (!api.set || !api.remove || !api.original ||
        !api.set(window, ControlProc, controlSubclass, static_cast<DWORD_PTR>(kind))) {
        throw std::runtime_error("Glass control styling failed");
    }
}
bool Hovered(HWND window) { return GetPropW(window, hoverProperty) != nullptr; }

UINT TrackMenu(HWND owner, POINT point, std::vector<MenuItem> items, MenuStyle style) {
    Session session;
    settingsTheme::RefreshPalette();
    const HMENU menu = CreatePopupMenu();
    if (!menu) throw std::runtime_error("Glass menu creation failed");
    struct MenuOwner { HMENU menu; ~MenuOwner() { DestroyMenu(menu); } } menuOwner{menu};
    MENUINFO info{sizeof(MENUINFO)};
    info.fMask = MIM_STYLE;
    info.dwStyle = MNS_NOCHECK;
    SetMenuInfo(menu, &info);
    for (std::size_t index = 0; index < items.size(); ++index) {
        auto& entry = items[index];
        MENUITEMINFOW item{sizeof(MENUITEMINFOW)};
        item.fMask = MIIM_ID | MIIM_STRING | MIIM_FTYPE | MIIM_STATE | MIIM_DATA;
        const bool heading = entry.command == 0 && entry.disabled;
        item.fType = MFT_OWNERDRAW | (entry.separator || heading ? MFT_SEPARATOR : 0);
        item.fState = (entry.disabled ? MFS_DISABLED : MFS_ENABLED) | (entry.checked ? MFS_CHECKED : 0);
        item.wID = entry.command;
        item.dwTypeData = entry.label.data();
        item.cch = static_cast<UINT>(entry.label.size());
        item.dwItemData = reinterpret_cast<ULONG_PTR>(&entry);
        if (!InsertMenuItemW(menu, static_cast<UINT>(index), TRUE, &item)) throw std::runtime_error("Glass menu item failed");
    }
    MenuContext context{menu, nullptr, GetDpiForWindow(owner), &items, style};
    struct Active {
        MenuContext* previous;
        ~Active() { activeMenu = previous; }
    } active{activeMenu};
    activeMenu = &context;
    const HHOOK hook = SetWindowsHookExW(WH_CALLWNDPROC, MenuHook, nullptr, GetCurrentThreadId());
    struct HookOwner { HHOOK hook; ~HookOwner() { if (hook) UnhookWindowsHookEx(hook); } } hookOwner{hook};
    return static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        point.x, point.y, 0, owner, nullptr));
}

bool MeasureMenu(MEASUREITEMSTRUCT* item) {
    if (!item || item->CtlType != ODT_MENU || !Entry(item->itemData)) return false;
    if (!activeMenu->width) {
        float maximum = SolidMenu() ? 0.0f : 180.0f;
        for (const auto& entry : *activeMenu->items) {
            if (entry.separator) continue;
            maximum = std::max(maximum, TextWidth(entry.label));
        }
        const float solidMinimum = DockMenu() ? dockMenuMinimumWidth : settingsTheme::trayMenuMinimumWidth;
        activeMenu->width = SolidMenu() ?
            std::clamp(maximum + solidMenuTextInset + solidMenuTextEndInset, solidMinimum, 420.0f) :
            std::clamp(maximum + 66, 240.0f, 420.0f);
    }
    const auto* entry = Entry(item->itemData);
    const float scale = static_cast<float>(activeMenu->dpi) / 96;
    item->itemWidth = static_cast<UINT>(std::ceil(activeMenu->width * scale));
    const float height = SolidMenu() ?
        (entry->separator ? settingsTheme::trayMenuSeparatorHeight : settingsTheme::trayMenuRowHeight) :
        (entry->separator ? 9.0f : entry->disabled ? 30.0f : 32.0f);
    item->itemHeight = static_cast<UINT>(height * scale);
    return true;
}
bool DrawMenu(DRAWITEMSTRUCT* item) {
    if (!item || item->CtlType != ODT_MENU) return false;
    const auto* entry = Entry(item->itemData);
    if (!entry) return false;
    const float scale = static_cast<float>(activeMenu->dpi) / 96;
    Canvas canvas(item->hDC, item->rcItem, activeMenu->dpi);
    const float width = static_cast<float>(item->rcItem.right - item->rcItem.left) / scale;
    const float height = static_cast<float>(item->rcItem.bottom - item->rcItem.top) / scale;
    MenuBase(canvas, D2D1::RectF(0, 0, width, height));
    MenuRow(canvas, *entry, width, height, item->itemState);
    return true;
}
} // namespace dock::glass
