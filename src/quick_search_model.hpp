#pragma once

#include "applications.hpp"
#include <array>
#include <memory>
#include <stop_token>
#include <string_view>

namespace dock {
struct SearchApplication {
    LaunchEntry entry;
    std::wstring name, filename;
    std::array<std::wstring_view, 2> aliases{};
};

std::vector<SearchApplication> BuildSearchIndex(std::vector<LaunchEntry> entries);
std::vector<std::size_t> MatchApplications(const std::vector<SearchApplication>& index,
    const std::wstring& query, std::size_t limit = 100);

inline constexpr std::size_t clipboardTextLimit = 32768;
inline constexpr std::size_t clipboardImageLimit = 64 * 1024 * 1024;
struct ClipboardImage {
    UINT width = 0, height = 0;
    std::vector<BYTE> pixels;
};
bool ValidClipboardImageSize(UINT width, UINT height);

// Includes launchable Shell applications, without changing the settings scanner's scope.
std::vector<LaunchEntry> DiscoverSearchApplications(std::stop_token cancel = {});
bool ValidSearchHotkey(UINT modifiers, UINT key);
std::wstring SearchHotkeyName(UINT modifiers, UINT key);
} // namespace dock
