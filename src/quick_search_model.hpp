#pragma once

#include "applications.hpp"
#include <array>
#include <memory>
#include <optional>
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

struct Hotkey {
    UINT modifiers, key;
    bool doubleTap = false;
    bool SameKeys(const Hotkey& other) const { return modifiers == other.modifiers && key == other.key; }
};

class GlobalHotkey {
public:
    explicit GlobalHotkey(int firstId) : firstId_(firstId), id_(firstId + 1) {}
    ~GlobalHotkey() { Reset(); }
    GlobalHotkey(const GlobalHotkey&) = delete;
    GlobalHotkey& operator=(const GlobalHotkey&) = delete;

    bool Configure(HWND owner, bool enabled, Hotkey shortcut);
    void Reset();
    void ClearPress() { firstPress_.reset(); }
    bool Registered() const { return owner_ != nullptr; }
    bool Uses(Hotkey shortcut) const { return Registered() && shortcut_.SameKeys(shortcut); }
    bool Handles(WPARAM id) const { return Registered() && id == static_cast<WPARAM>(id_); }
    bool ShouldTrigger(DWORD messageTime);

private:
    int firstId_, id_;
    HWND owner_ = nullptr;
    Hotkey shortcut_{};
    std::optional<DWORD> firstPress_;
};
} // namespace dock
