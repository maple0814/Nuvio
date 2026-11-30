#pragma once

#include <windows.h>
#include <atomic>
#include <memory>

namespace dock {
enum class UpdateStatus { Unavailable, Idle, Checking, Current, Available, Ready, Failed };
inline constexpr UINT updateCheckedMessage = WM_APP + 50;

void InitializeUpdates(bool applyPending) noexcept;
bool UpdatesEnabled() noexcept;
std::shared_ptr<std::atomic<UpdateStatus>> CheckForUpdates(HWND notifyWindow);
} // namespace dock
