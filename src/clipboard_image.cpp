#include "clipboard_image.hpp"

#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>

namespace dock {
namespace {
class ClipboardMemory {
public:
    explicit ClipboardMemory(UINT format) : handle(GetClipboardData(format)),
        size(handle ? GlobalSize(handle) : 0), data(size ? static_cast<BYTE*>(GlobalLock(handle)) : nullptr) {}
    ~ClipboardMemory() { if (data) GlobalUnlock(handle); }

    ClipboardMemory(const ClipboardMemory&) = delete;
    ClipboardMemory& operator=(const ClipboardMemory&) = delete;

    const HANDLE handle;
    const SIZE_T size;
    BYTE* const data;
};

using Microsoft::WRL::ComPtr;

std::optional<ClipboardImage> DecodePng(IWICImagingFactory* factory, IWICBitmapDecoder* decoder) {
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    ClipboardImage image;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&image.width, &image.height)) ||
        !ValidClipboardImageSize(image.width, image.height) || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return std::nullopt;
    image.pixels.resize(std::size_t{image.width} * image.height * 4);
    if (FAILED(converter->CopyPixels(nullptr, image.width * 4, static_cast<UINT>(image.pixels.size()), image.pixels.data())))
        return std::nullopt;
    return image;
}

std::optional<ClipboardImage> ReadClipboardPng(UINT format) {
    const ClipboardMemory memory(format);
    if (!memory.data || memory.size > clipboardImageLimit) return std::nullopt;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(memory.data, static_cast<DWORD>(memory.size))) ||
        FAILED(factory->CreateDecoder(GUID_ContainerFormatPng, nullptr, &decoder)) ||
        FAILED(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand))) return std::nullopt;
    return DecodePng(factory.Get(), decoder.Get());
}

struct ColorChannel {
    DWORD mask;
    int shift = std::countr_zero(mask);
    DWORD max = mask ? mask >> shift : 0;
    BYTE Read(DWORD pixel) const {
        if (!mask) return 255;
        return static_cast<BYTE>((std::uint64_t{(pixel & mask) >> shift} * 255 + max / 2) / max);
    }
};

std::optional<ClipboardImage> ReadClipboardDib(UINT format) {
    const ClipboardMemory memory(format);
    if (!memory.data || memory.size < sizeof(BITMAPINFOHEADER)) return std::nullopt;
    BITMAPV5HEADER header{};
    std::memcpy(&header, memory.data, std::min(memory.size, sizeof(header)));
    if (header.bV5Size != sizeof(BITMAPINFOHEADER) && header.bV5Size != sizeof(BITMAPV4HEADER) &&
        header.bV5Size != sizeof(BITMAPV5HEADER) && header.bV5Size != 52 && header.bV5Size != 56) return std::nullopt;
    if (header.bV5Size > memory.size || header.bV5Width <= 0 || !header.bV5Height || header.bV5Planes != 1)
        return std::nullopt;
    const bool topDown = header.bV5Height < 0;
    const auto height = static_cast<UINT>(topDown ? -static_cast<std::int64_t>(header.bV5Height) : header.bV5Height);
    const auto width = static_cast<UINT>(header.bV5Width);
    if (!ValidClipboardImageSize(width, height)) return std::nullopt;
    const auto bits = header.bV5BitCount;
    const bool bitfields = header.bV5Compression == BI_BITFIELDS && (bits == 16 || bits == 32);
    if (!bitfields && (header.bV5Compression != BI_RGB || (bits != 24 && bits != 32))) return std::nullopt;

    std::uint64_t offset = header.bV5Size + std::uint64_t{header.bV5ClrUsed} * sizeof(RGBQUAD);
    DWORD masks[]{0x000000ff, 0x0000ff00, 0x00ff0000, 0};
    if (bitfields) {
        if (header.bV5Size == sizeof(BITMAPINFOHEADER)) offset += 3 * sizeof(DWORD);
        if (memory.size < sizeof(BITMAPINFOHEADER) + 3 * sizeof(DWORD)) return std::nullopt;
        masks[0] = header.bV5BlueMask;
        masks[1] = header.bV5GreenMask;
        masks[2] = header.bV5RedMask;
        if (header.bV5Size >= 56) masks[3] = header.bV5AlphaMask;
        if (!masks[0] || !masks[1] || !masks[2]) return std::nullopt;
        DWORD occupied = 0;
        for (const auto mask : masks) {
            const ColorChannel channel{mask};
            if ((occupied & mask) || (bits == 16 && mask > 0xffff) || (channel.max & (channel.max + 1))) return std::nullopt;
            occupied |= mask;
        }
    }
    const auto stride = (std::size_t{width} * bits / 8 + 3) & ~std::size_t{3};
    const auto end = offset + stride * height;
    if (end > memory.size || (header.bV5Size == sizeof(header) && header.bV5ProfileSize && header.bV5ProfileData < end))
        return std::nullopt;

    ClipboardImage image{width, height, std::vector<BYTE>(std::size_t{width} * height * 4)};
    const ColorChannel channels[]{ {masks[0]}, {masks[1]}, {masks[2]}, {masks[3]} };
    for (UINT row = 0; row < height; ++row) {
        const auto* source = memory.data + static_cast<std::size_t>(offset) + (topDown ? row : height - 1 - row) * stride;
        auto* destination = image.pixels.data() + std::size_t{row} * width * 4;
        for (UINT column = 0; column < width; ++column) {
            if (bitfields) {
                DWORD pixel = 0;
                std::memcpy(&pixel, source, bits / 8);
                for (std::size_t channel = 0; channel < std::size(channels); ++channel) destination[channel] = channels[channel].Read(pixel);
            } else {
                std::memcpy(destination, source, 3);
                destination[3] = 255;
            }
            source += bits / 8;
            destination += 4;
        }
    }
    return image;
}
}

std::optional<ClipboardImage> ReadClipboardImage() {
    static const UINT png = RegisterClipboardFormatW(L"PNG");
    if (png && IsClipboardFormatAvailable(png)) {
        if (auto image = ReadClipboardPng(png)) return image;
    }
    if (auto image = ReadClipboardDib(CF_DIBV5)) return image;
    return ReadClipboardDib(CF_DIB);
}

std::optional<ClipboardImage> ReadClipboardPngFile(const std::filesystem::path& path) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_READ)) ||
        FAILED(factory->CreateDecoder(GUID_ContainerFormatPng, nullptr, &decoder)) ||
        FAILED(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand))) return std::nullopt;
    return DecodePng(factory.Get(), decoder.Get());
}

bool WriteClipboardPngFile(const std::filesystem::path& path, const ClipboardImage& image) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    auto format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
        SUCCEEDED(factory->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(image.width, image.height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA) &&
        SUCCEEDED(frame->WritePixels(image.height, image.width * 4, static_cast<UINT>(image.pixels.size()),
            const_cast<BYTE*>(image.pixels.data()))) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

bool WriteClipboardImage(const ClipboardImage& image) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = static_cast<LONG>(image.width);
    header.bV5Height = -static_cast<LONG>(image.height);
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5SizeImage = static_cast<DWORD>(image.pixels.size());
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    header.bV5CSType = LCS_sRGB;
    header.bV5Intent = LCS_GM_IMAGES;
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(header) + image.pixels.size());
    if (!memory) return false;
    if (auto* data = static_cast<BYTE*>(GlobalLock(memory))) {
        std::memcpy(data, &header, sizeof(header));
        std::memcpy(data + sizeof(header), image.pixels.data(), image.pixels.size());
        GlobalUnlock(memory);
        if (EmptyClipboard() && SetClipboardData(CF_DIBV5, memory)) return true;
    }
    GlobalFree(memory);
    return false;
}
}
