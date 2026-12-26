#pragma once
#include <windows.h>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dock {
// No value with error == 0 means a rate counter is still establishing its baseline.
struct SystemMetric {
    std::optional<double> value;
    DWORD error = 0;
};
struct SystemPerformance {
    std::chrono::steady_clock::time_point sampledAt{};
    SystemMetric diskBusy, diskRead, diskWrite, networkReceive, networkSend, gpuBusy, gpuMemory, gpuShared;
    std::wstring engineName;
    std::optional<std::uint64_t> gpuMemoryTotal;
    std::optional<double> cpuMHz;
    DWORD logicalProcessors = 0;
};
struct NetworkCounter {
    std::uint64_t identity = 0, received = 0, sent = 0;
};
struct NetworkRate { double received = 0, sent = 0; };
std::optional<NetworkRate> NetworkCounterRate(const std::vector<NetworkCounter>& previous,
    const std::vector<NetworkCounter>& current, double seconds);
struct GpuEngineCounter { std::wstring name; double percent = 0; };
// Windows publishes one instance per process and engine. Sum each engine first.
std::optional<double> BusiestGpuEngine(const std::vector<GpuEngineCounter>& counters, std::wstring* name = nullptr);
class SystemPerformanceSampler {
public:
    SystemPerformanceSampler();
    ~SystemPerformanceSampler();
    SystemPerformanceSampler(const SystemPerformanceSampler&) = delete;
    SystemPerformanceSampler& operator=(const SystemPerformanceSampler&) = delete;
    SystemPerformance Sample();
    void Reset();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace dock
