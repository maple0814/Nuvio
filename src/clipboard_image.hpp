#pragma once

#include "quick_search_model.hpp"
#include <optional>

namespace dock {
std::optional<ClipboardImage> ReadClipboardImage();
bool WriteClipboardImage(const ClipboardImage& image);
std::optional<ClipboardImage> ReadClipboardPngFile(const std::filesystem::path& path);
bool WriteClipboardPngFile(const std::filesystem::path& path, const ClipboardImage& image);
}
