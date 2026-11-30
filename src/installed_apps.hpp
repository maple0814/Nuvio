#pragma once

#include "applications.hpp"

#include <stop_token>

namespace dock {
// Default discovery is limited to the user's and shared Start menu shortcuts.
// The caller initializes COM on the scanning thread. Scanning never launches apps.
std::vector<LaunchEntry> ScanInstalledApplications(std::stop_token cancel = {});
std::vector<LaunchEntry> ScanApplicationShortcuts(
    const std::vector<std::filesystem::path>& directories, std::stop_token cancel = {});
// Executables are discovered only inside a directory explicitly chosen by the user.
std::vector<LaunchEntry> ScanApplicationDirectory(const std::filesystem::path& directory,
    std::stop_token cancel = {});
// Keep distinct launch arguments and explicit app identities (for example profiles).
bool SameInstalledApplication(const LaunchEntry& a, const LaunchEntry& b);
} // namespace dock
