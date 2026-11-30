#pragma once

#include "applications.hpp"
#include <array>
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

inline constexpr std::size_t clipboardHistoryLimit = 50, clipboardTextLimit = 32768;
class ClipboardHistory {
public:
    bool Remember(std::wstring text);
    bool Remove(std::wstring_view text);
    void Clear() { entries_.clear(); }
    std::vector<std::size_t> Match(std::wstring_view query) const;
    const std::wstring& Text(std::size_t index) const { return entries_[index]; }
private:
    std::vector<std::wstring> entries_;
};

// Includes launchable Shell applications, without changing the settings scanner's scope.
std::vector<LaunchEntry> DiscoverSearchApplications(std::stop_token cancel = {});
bool ValidSearchHotkey(UINT modifiers, UINT key);
std::wstring SearchHotkeyName(UINT modifiers, UINT key);
} // namespace dock
