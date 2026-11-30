#include "diagnostics.hpp"
#include "version.h"

#include <psapi.h>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace dock {

MemorySample SampleMemory(double seconds) {
    MemorySample sample;
    sample.seconds = seconds;
    const HANDLE process = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    if (!GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {
        throw std::runtime_error("GetProcessMemoryInfo failed");
    }
    sample.workingSet = counters.WorkingSetSize;
    sample.privateCommit = counters.PrivateUsage;
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    std::vector<ULONG_PTR> buffer(static_cast<std::size_t>(counters.WorkingSetSize / system.dwPageSize) + 4096);
    bool queried = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (QueryWorkingSet(process, buffer.data(), static_cast<DWORD>(buffer.size() * sizeof(ULONG_PTR)))) {
            queried = true;
            break;
        }
        if (GetLastError() != ERROR_BAD_LENGTH) break;
        buffer.resize(buffer.size() * 2);
    }
    if (!queried) throw std::runtime_error("QueryWorkingSet failed");
    const auto* workingSet = reinterpret_cast<const PSAPI_WORKING_SET_INFORMATION*>(buffer.data());
    for (ULONG_PTR i = 0; i < workingSet->NumberOfEntries; ++i) {
        if (!workingSet->WorkingSetInfo[i].Shared) sample.privateWorkingSet += system.dwPageSize;
    }
    GetProcessHandleCount(process, &sample.handles);
    sample.gdiObjects = GetGuiResources(process, GR_GDIOBJECTS);
    sample.userObjects = GetGuiResources(process, GR_USEROBJECTS);
    return sample;
}

double ProcessCpuSeconds() {
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        throw std::runtime_error("GetProcessTimes failed");
    }
    const auto convert = [](FILETIME time) {
        return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    };
    return static_cast<double>(convert(kernel) + convert(user)) / 10000000.0;
}

void WriteReport(const std::filesystem::path& path, const std::vector<MemorySample>& samples,
    std::size_t itemCount, float scale, int width, int height, std::uint64_t frames,
    const TimingStats& timing, bool idleRenderPassed, double idleCpuPercent, bool passed,
    bool trackApplications) {
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    if (!out) throw std::runtime_error("Cannot open diagnostic report");
    out << std::fixed << std::setprecision(3)
        << "{\n  \"prototype\": true,\n  \"renderer\": \"Direct2D software DC + layered window\",\n"
        << "  \"version\": \"0.2\",\n  \"application_tracking\": " << (trackApplications ? "true" : "false") << ",\n"
        << "  \"items\": " << itemCount << ",\n  \"scale\": " << scale
        << ",\n  \"surface_width_px\": " << width << ",\n  \"surface_height_px\": " << height
        << ",\n  \"rendered_frames\": " << frames
        << ",\n  \"mean_render_ms\": " << timing.renderMilliseconds / static_cast<double>(std::max(frames, std::uint64_t{1}))
        << ",\n  \"max_render_ms\": " << timing.maxRenderMilliseconds
        << ",\n  \"mean_active_frame_interval_ms\": " << timing.intervalMilliseconds / static_cast<double>(std::max(timing.animationFrames, std::uint64_t{1}))
        << ",\n  \"max_active_frame_interval_ms\": " << timing.maxIntervalMilliseconds
        << ",\n  \"idle_render_passed\": " << (idleRenderPassed ? "true" : "false")
        << ",\n  \"idle_cpu_one_core_percent\": " << idleCpuPercent
        << ",\n  \"smoke_test_passed\": " << (passed ? "true" : "false")
        << ",\n  \"units\": \"bytes; CPU percent is relative to one logical core\",\n"
        << "  \"samples\": [\n";
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& s = samples[i];
        out << "    {\"seconds\": " << s.seconds << ", \"working_set\": " << s.workingSet
            << ", \"private_working_set\": " << s.privateWorkingSet
            << ", \"private_commit\": " << s.privateCommit << ", \"handles\": " << s.handles
            << ", \"gdi_objects\": " << s.gdiObjects << ", \"user_objects\": " << s.userObjects
            << '}' << (i + 1 < samples.size() ? "," : "") << '\n';
    }
    out << "  ]\n}\n";
    if (!out) throw std::runtime_error("Cannot write diagnostic report");
}

std::wstring MemoryDescription(Language language) {
    const auto sample = SampleMemory(0);
    const auto& strings = Texts(language);
    constexpr double mib = 1024.0 * 1024.0;
    std::wostringstream text;
    text << std::fixed << std::setprecision(1)
        << strings.privateWorkingSet << static_cast<double>(sample.privateWorkingSet) / mib << L" MiB\n"
        << strings.totalWorkingSet << static_cast<double>(sample.workingSet) / mib << L" MiB\n"
        << strings.privateCommit << static_cast<double>(sample.privateCommit) / mib << L" MiB\n"
        << strings.handles << sample.handles << L" | GDI: " << sample.gdiObjects << L"\n\n"
        << L"Nuvio " WINDOCK_VERSION_TEXT L" / " << (language == Language::Chinese ? L"原生应用 Dock。\n" : L"native application Dock.\n")
        << strings.runningDotsNote << L"\n" << strings.rendererNote;
    return text.str();
}
} // namespace dock
