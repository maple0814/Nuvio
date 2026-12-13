#pragma once

#include "quick_search_model.hpp"
#include <optional>

namespace dock {
struct ClipboardImageSource {
    std::vector<BYTE> png, dib;
    std::size_t Bytes() const { return png.size() + dib.size(); }
};
ClipboardImageSource SnapshotClipboardImage();
std::optional<ClipboardImage> DecodeClipboardImage(ClipboardImageSource& source);
std::optional<ClipboardImage> ReadClipboardImage();
struct FreeClipboardMemory { void operator()(HGLOBAL memory) const { GlobalFree(memory); } };
using ClipboardDib = std::unique_ptr<std::remove_pointer_t<HGLOBAL>, FreeClipboardMemory>;
ClipboardDib PrepareClipboardDib(const ClipboardImage& image);
bool PublishClipboardDib(ClipboardDib dib);
bool WriteClipboardImage(const ClipboardImage& image);
std::optional<ClipboardImage> ReadClipboardPngFile(const std::filesystem::path& path, UINT maxEdge = 0);
bool WriteClipboardPngFile(const std::filesystem::path& path, const ClipboardImage& image);
}
