#pragma once

#include "dock_model.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <string>
#include <string_view>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <cstdint>
#include <atomic>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <tuple>
#include <array>

namespace dock {

struct IconSpec {
    std::wstring label;
    std::wstring path;
    int stockId = 2;
    bool previewRunning = false;
    int resourceIndex = 0;
    int embeddedResource = 0;
    bool operator==(const IconSpec&) const = default;
};

struct IconImage {
    UINT width = 0, height = 0;
    std::vector<BYTE> pixels;
    mutable Microsoft::WRL::ComPtr<ID2D1RenderTarget> bitmapTarget;
    mutable Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
};

// Settings request only visible icons. A result is keyed by its source and DPI,
// so filtering, reordering and switching lists cannot apply it to another app.
class ListIconCache {
public:
    ListIconCache(HWND receiver, UINT readyMessage);
    ~ListIconCache();
    std::shared_ptr<const IconImage> Get(const IconSpec& spec, int pixels);
    void Clear();
    void AcknowledgeNotifications();
private:
    using Key = std::tuple<std::wstring, int, int, int, int>;
    struct Job { Key key; IconSpec spec; int pixels; std::uint64_t generation; };
    struct CacheEntry { std::shared_ptr<const IconImage> image; std::list<Key>::iterator recent; };
    struct State {
        HWND receiver = nullptr;
        UINT readyMessage = 0;
        std::mutex mutex;
        std::condition_variable_any wake;
        std::map<Key, CacheEntry> images;
        std::list<Key> recent;
        std::deque<Job> jobs;
        std::uint64_t generation = 0;
        bool notificationPending = false;
    };
    static void LoadWorker(std::stop_token stop, std::shared_ptr<State> state);
    std::shared_ptr<State> state_;
    std::jthread loader_;
};

struct DockAppearance {
    float opacity = 80.0f;
    float borderOpacity = 76.0f;
    float cornerRadius = 19.0f;
    COLORREF background = RGB(220, 226, 236);
    Material material = Material::Frosted;
};

std::array<D2D1_GRADIENT_STOP, 3> ShelfGradient(const DockAppearance& appearance);

class Renderer {
public:
    Renderer() = default;
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void Initialize(HWND receiver);
    void StopLoader();
    void AcceptIcons();
    bool IconsReady() const { return pendingIcons_ == 0 && !loaderState_->decoding.load(); }
    void SetAppearance(const DockAppearance& appearance);
    void Resize(int width, int height, float scale);
    void LoadIcons(const std::vector<IconSpec>& icons, int maximumPixels);
    void Draw(HWND window, const POINT& origin, const Layout& layout,
        std::optional<std::size_t> label, std::optional<std::size_t> bouncing,
        float bounceOffset, float hidden, std::optional<std::size_t> dragged = std::nullopt,
        std::wstring_view dragHint = {}, bool fadeDragged = false,
        std::optional<float> insertionX = std::nullopt, std::wstring_view clockTime = {},
        std::wstring_view clockWeekday = {}, const std::vector<std::size_t>& attentionItems = {},
        bool attentionPulse = false);
    void ReleaseText();
    // Shared pixel decoding for the Dock and settings, including native Shell
    // icons, executable resources and the bundled system entry artwork.
    static IconImage DecodeIcon(const IconSpec& icon, int pixels, IWICImagingFactory* imaging);

private:
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    using Image = IconImage;
    struct Result { std::uint64_t generation; std::size_t index; Image image; };
    struct Job { std::uint64_t generation; std::size_t index; IconSpec spec; int size; };
    struct LoaderState {
        std::mutex mutex;
        std::condition_variable_any wake;
        std::vector<Job> jobs;
        std::vector<Result> results;
        std::uint64_t generation = 0;
        std::atomic_bool decoding = false;
        HWND receiver = nullptr;
    };
    static void LoadWorker(std::stop_token stop, std::shared_ptr<LoaderState> state);
    void EnsureTextFactory();
    void EnsureClockFormats();
    void Label(const std::wstring& text, const Rect& icon);
    void RebuildShelfBrush();
    void ReleaseSurface();
    void CreateTarget();

    ComPtr<ID2D1Factory> factory_;
    ComPtr<ID2D1DCRenderTarget> target_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<ID2D1GradientStopCollection> shelfStops_;
    ComPtr<ID2D1LinearGradientBrush> shelfBrush_;
    ComPtr<IDWriteFactory> textFactory_;
    ComPtr<IDWriteTextFormat> textFormat_;
    ComPtr<IDWriteTextLayout> textLayout_;
    ComPtr<IDWriteTextFormat> clockTimeFormat_, clockWeekdayFormat_;
    std::wstring labelText_;
    std::vector<IconSpec> specs_;
    std::vector<ComPtr<ID2D1Bitmap>> icons_;
    HDC dc_ = nullptr;
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ previous_ = nullptr;
    int width_ = 0, height_ = 0;
    int iconPixels_ = 128;
    float scale_ = 1.0f;
    DockAppearance appearance_{};
    bool highContrast_ = false;
    std::shared_ptr<LoaderState> loaderState_ = std::make_shared<LoaderState>();
    std::size_t pendingIcons_ = 0;
    std::jthread loader_;
};

void Check(HRESULT result, const char* operation);

} // namespace dock
