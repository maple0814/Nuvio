#include "renderer.hpp"
#include "theme.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace dock {
namespace {
D2D1_RECT_F Native(const Rect& rect) {
    return D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom);
}

struct BitmapHandle {
    HBITMAP value = nullptr;
    ~BitmapHandle() { if (value) DeleteObject(value); }
};

struct IconHandle {
    HICON value = nullptr;
    ~IconHandle() { if (value) DestroyIcon(value); }
};

float Channel(COLORREF color, int shift) {
    return static_cast<float>((color >> shift) & 0xff) / 255.0f;
}

float Tint(float value, float factor) {
    return std::clamp(value * factor, 0.0f, 1.0f);
}
} // namespace

void Check(HRESULT result, const char* operation) {
    if (FAILED(result)) {
        std::ostringstream message;
        message << operation << " failed (0x" << std::hex << static_cast<unsigned long>(result) << ')';
        throw std::runtime_error(message.str());
    }
}

Renderer::~Renderer() {
    StopLoader();
    target_.Reset();
    ReleaseSurface();
}

void Renderer::Initialize(HWND receiver) {
    loaderState_->receiver = receiver;
    Check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
        factory_.GetAddressOf()), "D2D1CreateFactory");
    CreateTarget();
}

void Renderer::CreateTarget() {
    const auto properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    Check(factory_->CreateDCRenderTarget(&properties, target_.GetAddressOf()), "D2D DC target");
    Check(target_->CreateSolidColorBrush(theme::rim, brush_.GetAddressOf()), "Solid brush");
    RebuildShelfBrush();
}

void Renderer::SetAppearance(const DockAppearance& appearance) {
    DockAppearance next = appearance;
    HIGHCONTRASTW contrast{sizeof(HIGHCONTRASTW), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0);
    highContrast_ = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
    if (highContrast_) { next.opacity = 100; next.borderOpacity = 100; next.material = Material::Solid; next.background = GetSysColor(COLOR_WINDOW); }
    next.opacity = std::clamp(next.opacity, 20.0f, 100.0f);
    next.borderOpacity = std::clamp(next.borderOpacity, 0.0f, 100.0f);
    next.cornerRadius = std::clamp(next.cornerRadius, 0.0f, 36.0f);
    next.background &= 0x00ffffffu;
    if (next.opacity == appearance_.opacity && next.borderOpacity == appearance_.borderOpacity && next.cornerRadius == appearance_.cornerRadius &&
        next.background == appearance_.background && next.material == appearance_.material) return;
    const bool colorChanged = next.background != appearance_.background || next.material != appearance_.material;
    appearance_ = next;
    if (target_) {
        if (colorChanged) RebuildShelfBrush();
        else shelfBrush_->SetOpacity(appearance_.material == Material::Solid ? 1.0f : appearance_.opacity / 100.0f * (appearance_.material == Material::Clear ? 0.7f : 1.0f));
    }
}

std::array<D2D1_GRADIENT_STOP, 3> ShelfGradient(const DockAppearance& appearance) {
    const float red = Channel(appearance.background, 0);
    const float green = Channel(appearance.background, 8);
    const float blue = Channel(appearance.background, 16);
    const bool solid = appearance.material == Material::Solid;
    return {{
        {0.0f, D2D1::ColorF(Tint(solid ? red : red * 0.82f + 0.18f, solid ? 1.0f : 1.15f),
                            Tint(solid ? green : green * 0.82f + 0.18f, solid ? 1.0f : 1.15f),
                            Tint(solid ? blue : blue * 0.82f + 0.18f, solid ? 1.0f : 1.15f))},
        {0.40f, D2D1::ColorF(Tint(red, solid ? 1.0f : 1.04f), Tint(green, solid ? 1.0f : 1.04f), Tint(blue, solid ? 1.0f : 1.04f))},
        {1.0f, D2D1::ColorF(Tint(red, solid ? 1.0f : 0.88f), Tint(green, solid ? 1.0f : 0.88f), Tint(blue, solid ? 1.0f : 0.88f))}
    }};
}

void Renderer::RebuildShelfBrush() {
    if (!target_) return;
    const auto stops = ShelfGradient(appearance_);
    shelfBrush_.Reset();
    shelfStops_.Reset();
    Check(target_->CreateGradientStopCollection(stops.data(), static_cast<UINT32>(stops.size()), shelfStops_.GetAddressOf()), "Gradient stops");
    Check(target_->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(), D2D1::Point2F(0, 1)),
        shelfStops_.Get(), shelfBrush_.GetAddressOf()), "Gradient brush");
    shelfBrush_->SetOpacity(appearance_.material == Material::Solid ? 1.0f : appearance_.opacity / 100.0f * (appearance_.material == Material::Clear ? 0.7f : 1.0f));
}

void Renderer::ReleaseSurface() {
    if (dc_ && previous_) SelectObject(dc_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (dc_) DeleteDC(dc_);
    bitmap_ = nullptr;
    dc_ = nullptr;
    previous_ = nullptr;
}

void Renderer::Resize(int width, int height, float scale) {
    if (width <= 0 || height <= 0) throw std::runtime_error("Invalid surface size");
    if (width == width_ && height == height_ && scale == scale_) return;
    ReleaseSurface();
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) throw std::runtime_error("CreateCompatibleDC failed");
    void* pixels = nullptr;
    bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!bitmap_) throw std::runtime_error("CreateDIBSection failed");
    previous_ = SelectObject(dc_, bitmap_);
    RECT bounds{0, 0, width, height};
    Check(target_->BindDC(dc_, &bounds), "BindDC");
    width_ = width;
    height_ = height;
    scale_ = scale;
}

Renderer::Image Renderer::DecodeIcon(const IconSpec& icon, int pixels, IWICImagingFactory* imaging) {
    ComPtr<IWICBitmap> image;
    if (icon.embeddedResource) {
        const HMODULE module = GetModuleHandleW(nullptr);
        const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(icon.embeddedResource), RT_RCDATA);
        const DWORD length = resource ? SizeofResource(module, resource) : 0;
        const HGLOBAL data = resource ? LoadResource(module, resource) : nullptr;
        auto* bytes = data ? static_cast<BYTE*>(LockResource(data)) : nullptr;
        if (!bytes || !length) throw std::runtime_error("Embedded icon resource is unavailable");
        ComPtr<IWICStream> stream;
        Check(imaging->CreateStream(stream.GetAddressOf()), "Icon stream");
        Check(stream->InitializeFromMemory(bytes, length), "Embedded icon stream");
        ComPtr<IWICBitmapDecoder> decoder;
        Check(imaging->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad,
            decoder.GetAddressOf()), "Embedded icon decoder");
        ComPtr<IWICBitmapFrameDecode> frame;
        Check(decoder->GetFrame(0, frame.GetAddressOf()), "Embedded icon frame");
        Check(imaging->CreateBitmapFromSource(frame.Get(), WICBitmapCacheOnLoad,
            image.GetAddressOf()), "Embedded icon bitmap");
    }
    if (!image && !icon.path.empty()) {
        const auto extension = std::filesystem::path(icon.path).extension().wstring();
        if (_wcsicmp(extension.c_str(), L".exe") == 0 || _wcsicmp(extension.c_str(), L".dll") == 0) {
            IconHandle extracted;
            if (SUCCEEDED(SHDefExtractIconW(icon.path.c_str(), icon.resourceIndex, 0, &extracted.value, nullptr,
                MAKELONG(pixels, 0))) && extracted.value) {
                Check(imaging->CreateBitmapFromHICON(extracted.value, image.GetAddressOf()), "Executable icon");
            }
        }
    }
    if (!image && !icon.path.empty()) {
        ComPtr<IShellItemImageFactory> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(icon.path.c_str(), nullptr,
            IID_PPV_ARGS(item.GetAddressOf())))) {
            BitmapHandle bitmap;
            if (SUCCEEDED(item->GetImage({pixels, pixels},
                static_cast<SIIGBF>(SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK), &bitmap.value))) {
                Check(imaging->CreateBitmapFromHBITMAP(bitmap.value, nullptr,
                    WICBitmapUsePremultipliedAlpha, image.GetAddressOf()), "Shell bitmap");
            }
        }
    }
    if (!image) {
        SHSTOCKICONINFO stock{};
        stock.cbSize = sizeof(stock);
        Check(SHGetStockIconInfo(static_cast<SHSTOCKICONID>(icon.stockId),
            SHGSI_ICON | SHGSI_LARGEICON, &stock), "Stock icon");
        IconHandle handle{stock.hIcon};
        Check(imaging->CreateBitmapFromHICON(handle.value, image.GetAddressOf()), "Icon bitmap");
    }
    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* source = image.Get();
    {
        Check(imaging->CreateBitmapScaler(scaler.GetAddressOf()), "Icon scaler");
        Check(scaler->Initialize(source, static_cast<UINT>(pixels), static_cast<UINT>(pixels),
            WICBitmapInterpolationModeFant), "Embedded icon scale");
        source = scaler.Get();
    }
    ComPtr<IWICFormatConverter> converter;
    Check(imaging->CreateFormatConverter(converter.GetAddressOf()), "Icon converter");
    Check(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom), "Icon format");
    Image result;
    Check(converter->GetSize(&result.width, &result.height), "Decoded icon size");
    result.pixels.resize(static_cast<std::size_t>(result.width) * result.height * 4);
    Check(converter->CopyPixels(nullptr, result.width * 4, static_cast<UINT>(result.pixels.size()), result.pixels.data()), "Decoded icon pixels");
    return result;
}

ListIconCache::ListIconCache(HWND receiver, UINT readyMessage) : state_(std::make_shared<State>()) {
    state_->receiver = receiver;
    state_->readyMessage = readyMessage;
}

ListIconCache::~ListIconCache() {
    if (!loader_.joinable()) return;
    loader_.request_stop();
    {
        std::lock_guard lock(state_->mutex);
        state_->receiver = nullptr;
        state_->jobs.clear();
        state_->images.clear();
        state_->recent.clear();
        ++state_->generation;
        state_->notificationPending = false;
    }
    state_->wake.notify_all();
    loader_.detach();
}

void ListIconCache::Clear() {
    std::lock_guard lock(state_->mutex);
    ++state_->generation;
    state_->jobs.clear();
    state_->images.clear();
    state_->recent.clear();
    state_->notificationPending = false;
}

void ListIconCache::AcknowledgeNotifications() {
    std::lock_guard lock(state_->mutex);
    state_->notificationPending = false;
}

std::shared_ptr<const IconImage> ListIconCache::Get(const IconSpec& spec, int pixels) {
    pixels = std::clamp(pixels, 16, 256);
    const Key key{spec.path, spec.stockId, spec.resourceIndex, spec.embeddedResource, pixels};
    std::lock_guard lock(state_->mutex);
    if (!loader_.joinable()) {
        const auto state = state_;
        loader_ = std::jthread([state](std::stop_token stop) { LoadWorker(stop, state); });
    }
    const auto [found, inserted] = state_->images.try_emplace(key);
    if (!inserted) {
        state_->recent.splice(state_->recent.begin(), state_->recent, found->second.recent);
        return found->second.image;
    }
    state_->recent.push_front(key);
    found->second.recent = state_->recent.begin();
    constexpr std::size_t maximumCachedIcons = 128;
    while (state_->images.size() > maximumCachedIcons) {
        const auto oldest = state_->recent.back();
        state_->jobs.erase(std::remove_if(state_->jobs.begin(), state_->jobs.end(), [&](const Job& job) {
            return job.key == oldest;
        }), state_->jobs.end());
        state_->images.erase(oldest);
        state_->recent.pop_back();
    }
    state_->jobs.push_back({key, spec, pixels, state_->generation});
    state_->wake.notify_one();
    return state_->images.at(key).image;
}

void ListIconCache::LoadWorker(std::stop_token stop, std::shared_ptr<State> state) {
    while (!stop.stop_requested()) {
        {
            std::unique_lock lock(state->mutex);
            if (!state->wake.wait(lock, stop, [&] { return !state->jobs.empty(); })) break;
        }
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(initialized)) return;
        {
            Microsoft::WRL::ComPtr<IWICImagingFactory> imaging;
            const HRESULT created = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(imaging.GetAddressOf()));
            while (!stop.stop_requested()) {
                Job job;
                {
                    std::lock_guard lock(state->mutex);
                    if (state->jobs.empty()) break;
                    job = std::move(state->jobs.front());
                    state->jobs.pop_front();
                }
                auto image = std::make_shared<IconImage>();
                try {
                    if (SUCCEEDED(created)) *image = Renderer::DecodeIcon(job.spec, job.pixels, imaging.Get());
                } catch (...) { OutputDebugStringW(L"Nuvio: list icon unavailable; placeholder retained.\n"); }
                std::lock_guard lock(state->mutex);
                const auto found = state->images.find(job.key);
                if (!stop.stop_requested() && job.generation == state->generation && found != state->images.end()) {
                    found->second.image = std::move(image);
                    if (state->receiver && !state->notificationPending &&
                        PostMessageW(state->receiver, state->readyMessage, 0, 0)) state->notificationPending = true;
                }
            }
        }
        CoFreeUnusedLibrariesEx(0, 0);
        CoUninitialize();
    }
}

void Renderer::StopLoader() {
    if (loader_.joinable()) loader_.request_stop();
    {
        std::lock_guard lock(loaderState_->mutex);
        loaderState_->receiver = nullptr;
        loaderState_->jobs.clear();
        loaderState_->results.clear();
        ++loaderState_->generation;
    }
    loaderState_->wake.notify_all();
    if (loader_.joinable()) loader_.detach();
}

void Renderer::LoadWorker(std::stop_token stop, std::shared_ptr<LoaderState> state) {
    while (!stop.stop_requested()) {
        {
            std::unique_lock lock(state->mutex);
            if (!state->wake.wait(lock, stop, [&] { return !state->jobs.empty(); })) break;
            state->decoding = true;
        }
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(initialized)) {
            state->decoding = false;
            return;
        }
        {
            ComPtr<IWICImagingFactory> imaging;
            const HRESULT created = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                IID_PPV_ARGS(imaging.GetAddressOf()));
            while (!stop.stop_requested()) {
                Job job;
                {
                    std::lock_guard lock(state->mutex);
                    if (state->jobs.empty()) break;
                    job = std::move(state->jobs.back()); state->jobs.pop_back();
                }
                Image image;
                try {
                    if (SUCCEEDED(created)) image = DecodeIcon(job.spec, job.size, imaging.Get());
                } catch (...) { OutputDebugStringW(L"Nuvio: icon decode failed; placeholder retained.\n"); }
                std::lock_guard lock(state->mutex);
                if (!stop.stop_requested() && job.generation == state->generation) {
                    state->results.push_back({job.generation, job.index, std::move(image)});
                    if (state->receiver) PostMessageW(state->receiver, WM_APP + 2, 0, 0);
                }
            }
        }
        // No Shell/WIC interfaces remain. Release the apartment and unused COM modules between batches.
        CoFreeUnusedLibrariesEx(0, 0);
        CoUninitialize();
        {
            std::lock_guard lock(state->mutex);
            state->decoding = false;
            if (state->jobs.empty() && !stop.stop_requested() && state->receiver) PostMessageW(state->receiver, WM_APP + 2, 0, 0);
        }
    }
}

void Renderer::AcceptIcons() {
    std::vector<Result> ready;
    {
        std::lock_guard lock(loaderState_->mutex);
        ready.swap(loaderState_->results);
    }
    for (const auto& result : ready) {
        if (result.generation != loaderState_->generation || result.index >= icons_.size()) continue;
        if (pendingIcons_) --pendingIcons_;
        const auto& image = result.image;
        if (image.pixels.empty()) continue;
        Check(target_->CreateBitmap(D2D1::SizeU(image.width, image.height), image.pixels.data(), image.width * 4,
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
            icons_[result.index].ReleaseAndGetAddressOf()), "Icon upload");
    }
}

void Renderer::LoadIcons(const std::vector<IconSpec>& icons, int maximumPixels) {
    const int pixels = std::clamp(((maximumPixels + 15) / 16) * 16, 32, 256);
    if (specs_ == icons && pixels == iconPixels_ && !icons_.empty()) return;
    const bool reuse = pixels == iconPixels_;
    iconPixels_ = pixels;
    std::vector<ComPtr<ID2D1Bitmap>> next;
    next.reserve(icons.size());
    for (std::size_t i = 0; i < icons.size(); ++i) {
        const auto old = std::find_if(specs_.begin(), specs_.end(), [&](const IconSpec& candidate) {
            return candidate.path == icons[i].path && candidate.stockId == icons[i].stockId &&
                candidate.resourceIndex == icons[i].resourceIndex &&
                candidate.embeddedResource == icons[i].embeddedResource;
        });
        if (reuse && old != specs_.end() && icons_[static_cast<std::size_t>(old - specs_.begin())]) {
            next.push_back(icons_[static_cast<std::size_t>(old - specs_.begin())]);
            continue;
        }
        const auto cached = std::find_if(icons.begin(), icons.begin() + static_cast<std::ptrdiff_t>(i),
            [&](const IconSpec& candidate) {
                return candidate.path == icons[i].path && candidate.stockId == icons[i].stockId &&
                    candidate.resourceIndex == icons[i].resourceIndex &&
                    candidate.embeddedResource == icons[i].embeddedResource;
            });
        if (cached != icons.begin() + static_cast<std::ptrdiff_t>(i)) {
            next.push_back(next[static_cast<std::size_t>(cached - icons.begin())]);
        } else {
            next.emplace_back();
        }
    }
    specs_ = icons;
    icons_ = std::move(next);
    {
        std::lock_guard lock(loaderState_->mutex);
        ++loaderState_->generation;
        loaderState_->jobs.clear(); loaderState_->results.clear();
        for (std::size_t i = icons.size(); i > 0; --i) if (!icons_[i - 1]) {
            loaderState_->jobs.push_back({loaderState_->generation, i - 1, icons[i - 1], pixels});
        }
        pendingIcons_ = loaderState_->jobs.size();
    }
    if (!loader_.joinable()) {
        const auto state = loaderState_;
        loader_ = std::jthread([state](std::stop_token stop) { LoadWorker(stop, state); });
    }
    loaderState_->wake.notify_one();
}

void Renderer::ReleaseText() {
    textLayout_.Reset(); textFormat_.Reset(); labelText_.clear();
    if (!clockTimeFormat_) textFactory_.Reset();
}

void Renderer::EnsureTextFactory() {
    if (!textFactory_) {
        Check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(textFactory_.GetAddressOf())), "DirectWrite factory");
    }
}

void Renderer::Label(const std::wstring& text, const Rect& icon) {
    if (!textFormat_) {
        EnsureTextFactory();
        NONCLIENTMETRICSW metrics{}; metrics.cbSize = sizeof(metrics);
        const wchar_t* family = SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0) ? metrics.lfMessageFont.lfFaceName : theme::labelFont;
        Check(textFactory_->CreateTextFormat(family, nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            theme::labelFontSize, L"en-us", textFormat_.GetAddressOf()), "Label format");
        Check(textFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "Label wrapping");
    }
    if (!textLayout_ || labelText_ != text) {
        textLayout_.Reset();
        Check(textFactory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
            textFormat_.Get(), 300.0f, 32.0f, textLayout_.GetAddressOf()), "Label layout");
        labelText_ = text;
    }
    DWRITE_TEXT_METRICS metrics{};
    Check(textLayout_->GetMetrics(&metrics), "Label metrics");
    const float width = metrics.width + theme::labelPadding * 2;
    const float center = std::clamp((icon.left + icon.right) * 0.5f,
        width * 0.5f + 6.0f, static_cast<float>(width_) / scale_ - width * 0.5f - 6.0f);
    const float bottom = icon.top - 14.0f;
    const auto rect = D2D1::RectF(center - width * 0.5f, bottom - metrics.height - 12.0f,
        center + width * 0.5f, bottom);
    brush_->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.22f));
    target_->FillRoundedRectangle(D2D1::RoundedRect(
        D2D1::RectF(rect.left - 2, rect.top + 1, rect.right + 2, rect.bottom + 4),
        theme::labelRadius + 2, theme::labelRadius + 2), brush_.Get());
    const auto nativeColor = [](COLORREF value) { return D2D1::ColorF(static_cast<float>(GetRValue(value)) / 255,
        static_cast<float>(GetGValue(value)) / 255, static_cast<float>(GetBValue(value)) / 255); };
    brush_->SetColor(highContrast_ ? nativeColor(GetSysColor(COLOR_WINDOW)) : theme::labelFill);
    target_->FillRoundedRectangle(D2D1::RoundedRect(rect, theme::labelRadius, theme::labelRadius), brush_.Get());
    brush_->SetColor(highContrast_ ? nativeColor(GetSysColor(COLOR_WINDOWTEXT)) : theme::labelRim);
    target_->DrawRoundedRectangle(D2D1::RoundedRect(rect, theme::labelRadius, theme::labelRadius), brush_.Get(), 0.75f);
    brush_->SetColor(highContrast_ ? nativeColor(GetSysColor(COLOR_WINDOWTEXT)) : theme::labelText);
    target_->DrawTextLayout(D2D1::Point2F(rect.left + theme::labelPadding, rect.top + 6),
        textLayout_.Get(), brush_.Get());
}

void Renderer::EnsureClockFormats() {
    if (clockTimeFormat_) return;
    EnsureTextFactory();
    const auto centeredFormat = [this](DWRITE_FONT_WEIGHT weight, float size) {
        ComPtr<IDWriteTextFormat> format;
        Check(textFactory_->CreateTextFormat(theme::labelFont, nullptr, weight,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", format.GetAddressOf()), "Clock text format");
        Check(format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER), "Clock text alignment");
        Check(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "Clock vertical alignment");
        Check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "Clock text wrapping");
        return format;
    };
    clockWeekdayFormat_ = centeredFormat(DWRITE_FONT_WEIGHT_SEMI_BOLD, 12.0f);
    clockTimeFormat_ = centeredFormat(DWRITE_FONT_WEIGHT_BOLD, 18.0f);
}

void Renderer::Draw(HWND window, const POINT& origin, const Layout& layout,
    std::optional<std::size_t> label, std::optional<std::size_t> bouncing,
    float bounceOffset, float hidden, std::optional<std::size_t> dragged, std::wstring_view dragHint,
    bool fadeDragged, std::optional<float> insertionX, std::wstring_view clockTime, std::wstring_view clockWeekday,
    const std::vector<std::size_t>& attentionItems, bool attentionPulse) {
    const bool drawClock = !clockTime.empty() && !clockWeekday.empty() && layout.clock.right > layout.clock.left;
    if (drawClock) EnsureClockFormats();
    target_->BeginDraw();
    target_->SetTransform(D2D1::Matrix3x2F::Identity());
    target_->Clear(D2D1::ColorF(0, 0.0f));
    target_->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_));
    const auto shelf = Native(layout.shelf);
    const float radius = std::min(appearance_.cornerRadius,
        std::min(shelf.right - shelf.left, shelf.bottom - shelf.top) * 0.5f);
    const float luminance = 0.2126f * Channel(appearance_.background, 0) +
        0.7152f * Channel(appearance_.background, 8) + 0.0722f * Channel(appearance_.background, 16);
    const bool darkBackground = luminance < 0.43f;
    const COLORREF contrast = GetSysColor(COLOR_WINDOWTEXT);
    const auto contrastInk = D2D1::ColorF(static_cast<float>(GetRValue(contrast)) / 255,
        static_cast<float>(GetGValue(contrast)) / 255, static_cast<float>(GetBValue(contrast)) / 255);
    if (hidden < 0.999f) {
        // Alpha-zero pixels in layered windows cannot receive mouse input.
        // Keep gaps between magnified icons interactive without a visible panel.
        brush_->SetColor(theme::hitRegion);
        target_->FillRectangle(Native(InteractionBounds(layout)), brush_.Get());
        for (int step = 10; step > 0; --step) {
            const float spread = static_cast<float>(step) * 1.5f;
            auto color = theme::shadow;
            color.a *= 1.0f - hidden;
            brush_->SetColor(color);
            target_->FillRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(shelf.left - spread, shelf.top - spread * 0.4f,
                    shelf.right + spread, shelf.bottom + spread * 0.7f),
                radius + spread, radius + spread), brush_.Get());
        }
        shelfBrush_->SetStartPoint(D2D1::Point2F(0, shelf.top));
        shelfBrush_->SetEndPoint(D2D1::Point2F(0, shelf.bottom));
        target_->FillRoundedRectangle(D2D1::RoundedRect(shelf, radius, radius), shelfBrush_.Get());
        if (appearance_.borderOpacity > 0) {
            const float borderAlpha = appearance_.borderOpacity / 100.0f;
            auto edge = darkBackground ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f) : theme::innerRim;
            // Scale both edge layers together; 76% preserves the original outline.
            edge.a = std::min(1.0f, edge.a * borderAlpha / theme::rim.a);
            brush_->SetColor(edge);
            target_->DrawRoundedRectangle(D2D1::RoundedRect(shelf, radius, radius), brush_.Get(), 1.5f);
            auto highlight = theme::rim;
            highlight.a = borderAlpha;
            brush_->SetColor(highContrast_ ? contrastInk : highlight);
            target_->DrawRoundedRectangle(D2D1::RoundedRect(
                D2D1::RectF(shelf.left + 0.7f, shelf.top + 0.7f, shelf.right - 0.7f, shelf.bottom - 0.7f),
                std::max(0.0f, radius - 0.7f), std::max(0.0f, radius - 0.7f)), brush_.Get(), 0.75f);
        }
        for (const float separatorX : {layout.separatorX[0], layout.separatorX[1], layout.clockSeparatorX}) {
            if (separatorX < 0) continue;
            brush_->SetColor(highContrast_ ? contrastInk : darkBackground ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.38f) : theme::separator);
            target_->DrawLine(D2D1::Point2F(separatorX, shelf.top + 13),
                D2D1::Point2F(separatorX, shelf.bottom - 13), brush_.Get(), 1.0f);
            if (!highContrast_) {
                brush_->SetColor(darkBackground ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.18f) : theme::separatorHighlight);
                target_->DrawLine(D2D1::Point2F(separatorX + 1.0f, shelf.top + 13),
                    D2D1::Point2F(separatorX + 1.0f, shelf.bottom - 13), brush_.Get(), 0.75f);
            }
        }
        if (layout.slots.empty() && !drawClock) {
            brush_->SetColor(darkBackground ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.38f) : theme::separator);
            const auto center = D2D1::Point2F((shelf.left + shelf.right) * 0.5f, (shelf.top + shelf.bottom) * 0.5f);
            target_->DrawLine(D2D1::Point2F(center.x - 6, center.y), D2D1::Point2F(center.x + 6, center.y), brush_.Get(), 1.5f);
            target_->DrawLine(D2D1::Point2F(center.x, center.y - 6), D2D1::Point2F(center.x, center.y + 6), brush_.Get(), 1.5f);
        }
        for (std::size_t i = 0; i < layout.slots.size() && i < icons_.size(); ++i) {
            auto rect = Native(layout.slots[i].bounds);
            if (bouncing == i) { rect.top -= bounceOffset; rect.bottom -= bounceOffset; }
            const auto shadowEllipse = D2D1::Ellipse(
                D2D1::Point2F((rect.left + rect.right) * 0.5f, layout.slots[i].bounds.bottom + 1),
                (rect.right - rect.left) * 0.30f, 2.2f);
            brush_->SetColor(D2D1::ColorF(theme::shadow.r, theme::shadow.g, theme::shadow.b, 0.13f));
            target_->FillEllipse(shadowEllipse, brush_.Get());
            if (icons_[i]) target_->DrawBitmap(icons_[i].Get(), rect, dragged == i && fadeDragged ? 0.4f : 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            else {
                brush_->SetColor(theme::innerRim);
                target_->FillRoundedRectangle(D2D1::RoundedRect(rect, 12, 12), brush_.Get());
                brush_->SetColor(theme::separator);
                target_->DrawRoundedRectangle(D2D1::RoundedRect(rect, 12, 12), brush_.Get(), 1);
            }
            if (specs_[i].previewRunning) {
                if (!highContrast_ && !darkBackground) {
                    brush_->SetColor(theme::runningDotGlow);
                    target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F((rect.left + rect.right) * 0.5f,
                        layout.slots[i].bounds.bottom + 7.0f), 2.6f, 2.6f), brush_.Get());
                }
                brush_->SetColor(highContrast_ ? contrastInk : darkBackground ? D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f) : theme::runningDot);
                target_->FillEllipse(D2D1::Ellipse(D2D1::Point2F((rect.left + rect.right) * 0.5f,
                    layout.slots[i].bounds.bottom + 7.0f), 1.8f, 1.8f), brush_.Get());
            }
            if (std::find(attentionItems.begin(), attentionItems.end(), i) != attentionItems.end()) {
                const auto center = D2D1::Point2F(rect.right - 5.0f, rect.top + 5.0f);
                if (attentionPulse) {
                    brush_->SetColor(D2D1::ColorF(1.0f, 0.22f, 0.16f, 0.28f));
                    target_->FillEllipse(D2D1::Ellipse(center, 7.0f, 7.0f), brush_.Get());
                }
                brush_->SetColor(D2D1::ColorF(1.0f, 0.22f, 0.16f, attentionPulse ? 1.0f : 0.32f));
                target_->FillEllipse(D2D1::Ellipse(center, 4.2f, 4.2f), brush_.Get());
                brush_->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, attentionPulse ? 0.95f : 0.45f));
                target_->DrawEllipse(D2D1::Ellipse(center, 4.2f, 4.2f), brush_.Get(), 1.0f);
            }
        }
        if (drawClock) {
            const auto snap = [this](float coordinate) { return std::round(coordinate * scale_) / scale_; };
            const auto& clock = layout.clock;
            constexpr float timeHeight = 22.0f, weekdayHeight = 16.0f;
            const float centerX = snap((clock.left + clock.right) * 0.5f);
            const float halfWidth = (clock.right - clock.left) * 0.5f;
            const float top = snap((clock.top + clock.bottom - timeHeight - weekdayHeight) * 0.5f);
            const float weekdayTop = snap(top + timeHeight);
            const float bottom = snap(top + timeHeight + weekdayHeight);
            const auto timeRow = D2D1::RectF(centerX - halfWidth, top, centerX + halfWidth, weekdayTop);
            const auto weekdayRow = D2D1::RectF(timeRow.left, weekdayTop, timeRow.right, bottom);

            constexpr float minimumClockOpacity = 0.78f;
            const float shelfOpacity = shelfBrush_->GetOpacity();
            if (shelfOpacity < minimumClockOpacity) {
                const float opacity = (minimumClockOpacity - shelfOpacity) / (1.0f - shelfOpacity);
                brush_->SetColor(darkBackground ? D2D1::ColorF(0.08f, 0.09f, 0.12f, opacity)
                    : D2D1::ColorF(0.95f, 0.96f, 0.98f, opacity));
                target_->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(timeRow.left + 1, top - 3, timeRow.right - 1, bottom + 3), 9, 9), brush_.Get());
            }
            const auto previousAntialiasMode = target_->GetTextAntialiasMode();
            target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            brush_->SetColor(highContrast_ ? contrastInk : darkBackground ? D2D1::ColorF(0.98f, 0.99f, 1.0f)
                : D2D1::ColorF(0.09f, 0.11f, 0.15f));
            target_->DrawText(clockTime.data(), static_cast<UINT32>(clockTime.size()), clockTimeFormat_.Get(),
                timeRow, brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            target_->DrawText(clockWeekday.data(), static_cast<UINT32>(clockWeekday.size()), clockWeekdayFormat_.Get(),
                weekdayRow, brush_.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            target_->SetTextAntialiasMode(previousAntialiasMode);
        }
        if (insertionX) {
            brush_->SetColor(highContrast_ ? contrastInk : theme::pinInsertion);
            target_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(*insertionX - 1.5f, shelf.top + 12,
                *insertionX + 1.5f, shelf.bottom - 12), 1.5f, 1.5f), brush_.Get());
        }
        if (dragged && !dragHint.empty()) {
            Label(std::wstring(dragHint), layout.slots[*dragged].bounds);
        }
        if (!dragged && label && *label < specs_.size() && hidden < 0.01f) {
            Label(specs_[*label].label, layout.slots[*label].bounds);
        }
    } else {
        brush_->SetColor(theme::trigger);
        const float bottom = static_cast<float>(height_) / scale_;
        const float inset = std::min(20.0f, (shelf.right - shelf.left) * 0.25f);
        target_->FillRoundedRectangle(D2D1::RoundedRect(
            D2D1::RectF(shelf.left + inset, bottom - 2, shelf.right - inset, bottom), 1, 1), brush_.Get());
    }
    const HRESULT result = target_->EndDraw();
    if (result == D2DERR_RECREATE_TARGET) {
        auto specs = specs_;
        icons_.clear(); specs_.clear(); brush_.Reset(); shelfBrush_.Reset(); shelfStops_.Reset(); target_.Reset();
        CreateTarget();
        RECT bounds{0, 0, width_, height_};
        Check(target_->BindDC(dc_, &bounds), "Rebind recovered target");
        LoadIcons(specs, iconPixels_);
        PostMessageW(window, WM_APP + 3, 0, 0);
        return;
    }
    Check(result, "Direct2D draw");
    SIZE size{width_, height_};
    POINT destination = origin;
    POINT source{};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(window, nullptr, &destination, &size, dc_, &source, 0, &blend, ULW_ALPHA)) {
        throw std::runtime_error("UpdateLayeredWindow failed");
    }
}
} // namespace dock
