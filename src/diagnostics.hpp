#pragma once

#include <windows.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "localization.hpp"

namespace dock {
struct MemorySample {
    double seconds = 0;
    std::uint64_t workingSet = 0;
    std::uint64_t privateWorkingSet = 0;
    std::uint64_t privateCommit = 0;
    DWORD handles = 0;
    DWORD gdiObjects = 0;
    DWORD userObjects = 0;
};

struct TimingStats {
    double renderMilliseconds = 0;
    double maxRenderMilliseconds = 0;
    double intervalMilliseconds = 0;
    double maxIntervalMilliseconds = 0;
    std::uint64_t animationFrames = 0;
};

[[nodiscard]] MemorySample SampleMemory(double seconds);
[[nodiscard]] double ProcessCpuSeconds();
void WriteReport(const std::filesystem::path& path, const std::vector<MemorySample>& samples,
    std::size_t itemCount, float scale, int width, int height, std::uint64_t frames,
    const TimingStats& timing, bool idleRenderPassed, double idleCpuPercent, bool passed,
    bool trackApplications);
[[nodiscard]] std::wstring MemoryDescription(Language language);
} // namespace dock
