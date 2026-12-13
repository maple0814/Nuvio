#include "clipboard_image.hpp"

#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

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

std::optional<ClipboardImage> DecodePng(IWICImagingFactory* factory, IWICBitmapDecoder* decoder, UINT maxEdge = 0) {
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    ClipboardImage image;
    if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(frame->GetSize(&image.width, &image.height)) ||
        !ValidClipboardImageSize(image.width, image.height)) return std::nullopt;
    ComPtr<IWICBitmapScaler> scaler;
    IWICBitmapSource* source = frame.Get();
    const UINT edge = std::max(image.width, image.height);
    if (maxEdge && edge > maxEdge) {
        image.width = std::max(1u, static_cast<UINT>(std::uint64_t{image.width} * maxEdge / edge));
        image.height = std::max(1u, static_cast<UINT>(std::uint64_t{image.height} * maxEdge / edge));
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source, image.width, image.height, WICBitmapInterpolationModeFant))) return std::nullopt;
        source = scaler.Get();
    }
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom))) return std::nullopt;
    image.pixels.resize(std::size_t{image.width} * image.height * 4);
    if (FAILED(converter->CopyPixels(nullptr, image.width * 4, static_cast<UINT>(image.pixels.size()), image.pixels.data())))
        return std::nullopt;
    return image;
}

std::optional<ClipboardImage> DecodeClipboardPng(std::vector<BYTE>& png) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(png.data(), static_cast<DWORD>(png.size()))) ||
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

bool ReadDib(std::span<const BYTE> bytes, ClipboardImage* output) {
    if (bytes.size() < sizeof(BITMAPINFOHEADER)) return false;
    BITMAPV5HEADER header{};
    std::memcpy(&header, bytes.data(), std::min(bytes.size(), sizeof(header)));
    if (header.bV5Size != sizeof(BITMAPINFOHEADER) && header.bV5Size != sizeof(BITMAPV4HEADER) &&
        header.bV5Size != sizeof(BITMAPV5HEADER) && header.bV5Size != 52 && header.bV5Size != 56) return false;
    if (header.bV5Size > bytes.size() || header.bV5Width <= 0 || !header.bV5Height || header.bV5Planes != 1)
        return false;
    const bool topDown = header.bV5Height < 0;
    const auto height = static_cast<UINT>(topDown ? -static_cast<std::int64_t>(header.bV5Height) : header.bV5Height);
    const auto width = static_cast<UINT>(header.bV5Width);
    if (!ValidClipboardImageSize(width, height)) return false;
    const auto bits = header.bV5BitCount;
    const bool bitfields = header.bV5Compression == BI_BITFIELDS && (bits == 16 || bits == 32);
    if (!bitfields && (header.bV5Compression != BI_RGB || (bits != 24 && bits != 32))) return false;

    std::uint64_t offset = header.bV5Size + std::uint64_t{header.bV5ClrUsed} * sizeof(RGBQUAD);
    DWORD masks[]{0x000000ff, 0x0000ff00, 0x00ff0000, 0};
    if (bitfields) {
        if (header.bV5Size == sizeof(BITMAPINFOHEADER)) {
            if (bytes.size() < sizeof(BITMAPINFOHEADER) + 3 * sizeof(DWORD)) return false;
            offset += 3 * sizeof(DWORD);
            masks[0] = *reinterpret_cast<const DWORD*>(bytes.data() + sizeof(BITMAPINFOHEADER) + 2 * sizeof(DWORD));
            masks[1] = *reinterpret_cast<const DWORD*>(bytes.data() + sizeof(BITMAPINFOHEADER) + sizeof(DWORD));
            masks[2] = *reinterpret_cast<const DWORD*>(bytes.data() + sizeof(BITMAPINFOHEADER));
        } else if (header.bV5Size >= 52) {
            std::memcpy(masks, bytes.data() + 40, sizeof(DWORD));
            std::memcpy(masks + 1, bytes.data() + 44, sizeof(DWORD));
            std::memcpy(masks + 2, bytes.data() + 48, sizeof(DWORD));
            std::swap(masks[0], masks[2]);
        }
        if (header.bV5Size >= 56) masks[3] = header.bV5AlphaMask;
        if (!masks[0] || !masks[1] || !masks[2]) return false;
        DWORD occupied = 0;
        for (const auto mask : masks) {
            const ColorChannel channel{mask};
            if ((occupied & mask) || (bits == 16 && mask > 0xffff) || (channel.max & (channel.max + 1))) return false;
            occupied |= mask;
        }
    }
    const auto stride = (std::size_t{width} * bits / 8 + 3) & ~std::size_t{3};
    if (bitfields && header.bV5Size >= 52 && bytes.size() == offset + 3 * sizeof(DWORD) + stride * height) {
        DWORD extraMasks[3]{};
        std::memcpy(extraMasks, bytes.data() + offset, sizeof(extraMasks));
        if (extraMasks[0] == header.bV5RedMask && extraMasks[1] == header.bV5GreenMask &&
            extraMasks[2] == header.bV5BlueMask) offset += sizeof(extraMasks);
    }
    const auto end = offset + stride * height;
    if (end > bytes.size() || (header.bV5Size == sizeof(header) && header.bV5ProfileSize && header.bV5ProfileData < end))
        return false;

    if (!output) return true;
    ClipboardImage image{width, height, std::vector<BYTE>(std::size_t{width} * height * 4)};
    const bool nativeBgra = bitfields && bits == 32 && masks[0] == 0xff && masks[1] == 0xff00 &&
        masks[2] == 0xff0000 && masks[3] == 0xff000000;
    const ColorChannel channels[]{ {masks[0]}, {masks[1]}, {masks[2]}, {masks[3]} };
    for (UINT row = 0; row < height; ++row) {
        const auto* source = bytes.data() + static_cast<std::size_t>(offset) + (topDown ? row : height - 1 - row) * stride;
        auto* destination = image.pixels.data() + std::size_t{row} * width * 4;
        if (nativeBgra) {
            std::memcpy(destination, source, stride);
            continue;
        }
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
    *output = std::move(image);
    return true;
}
}

ClipboardImageSource SnapshotClipboardImage() {
    ClipboardImageSource source;
    static const UINT png = RegisterClipboardFormatW(L"PNG");
    if (png && IsClipboardFormatAvailable(png)) {
        const ClipboardMemory memory(png);
        if (memory.data && memory.size <= clipboardImageLimit) source.png.assign(memory.data, memory.data + memory.size);
    }
    for (UINT format : {CF_DIBV5, CF_DIB}) {
        if (!IsClipboardFormatAvailable(format)) continue;
        const ClipboardMemory memory(format);
        if (!memory.data || memory.size > clipboardImageLimit + sizeof(BITMAPV5HEADER)) continue;
        if (ReadDib({memory.data, memory.size}, nullptr)) {
            source.dib.assign(memory.data, memory.data + memory.size);
            break;
        }
    }
    return source;
}

std::optional<ClipboardImage> DecodeClipboardImage(ClipboardImageSource& source) {
    if (!source.png.empty()) {
        if (auto image = DecodeClipboardPng(source.png)) return image;
    }
    ClipboardImage image;
    if (ReadDib(source.dib, &image)) return image;
    return {};
}

std::optional<ClipboardImage> ReadClipboardImage() {
    auto source = SnapshotClipboardImage();
    return DecodeClipboardImage(source);
}

std::optional<ClipboardImage> ReadClipboardPngFile(const std::filesystem::path& path, UINT maxEdge) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_READ)) ||
        FAILED(factory->CreateDecoder(GUID_ContainerFormatPng, nullptr, &decoder)) ||
        FAILED(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand))) return std::nullopt;
    return DecodePng(factory.Get(), decoder.Get(), maxEdge);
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

ClipboardDib PrepareClipboardDib(const ClipboardImage& image) {
    if (!ValidClipboardImageSize(image.width, image.height) || image.pixels.size() != std::size_t{image.width} * image.height * 4) return {};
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
    ClipboardDib memory(GlobalAlloc(GMEM_MOVEABLE, sizeof(header) + image.pixels.size()));
    if (!memory) return {};
    auto* data = static_cast<BYTE*>(GlobalLock(memory.get()));
    if (!data) return {};
    std::memcpy(data, &header, sizeof(header));
    std::memcpy(data + sizeof(header), image.pixels.data(), image.pixels.size());
    GlobalUnlock(memory.get());
    return memory;
}

bool PublishClipboardDib(ClipboardDib dib) {
    if (!dib || !EmptyClipboard() || !SetClipboardData(CF_DIBV5, dib.get())) return false;
    dib.release();
    return true;
}

bool WriteClipboardImage(const ClipboardImage& image) {
    return PublishClipboardDib(PrepareClipboardDib(image));
}
}
