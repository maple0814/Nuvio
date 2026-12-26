#pragma once
#include "applications.hpp"
#include "system_performance.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <stop_token>
namespace dock {
struct ProcessIdentity {
    DWORD pid = 0;
    std::uint64_t created = 0;
    bool operator==(const ProcessIdentity&) const = default;
};
struct ProcessReading {
    ProcessIdentity identity;
    DWORD parentPid = 0;
    std::wstring name, path, title;
    HWND window = nullptr;
    DWORD threads = 0;
    std::optional<double> cpu, ioBytesPerSecond;
    std::optional<std::uint64_t> memory;
};
struct ProcessSnapshot {
    SystemPerformance performance;
    std::vector<ProcessReading> processes;
    std::optional<double> cpu;
    std::uint64_t memoryUsed = 0, memoryTotal = 0;
    double sampleMilliseconds = 0;
};
enum class ProcessColumn { Name, Pid, Cpu, Memory, Io };
std::vector<std::size_t> SelectProcesses(const std::vector<ProcessReading>& processes,
    const std::wstring& query, bool applicationsOnly, ProcessColumn column, bool descending);
bool MatchesProcessIdentity(HANDLE process, ProcessIdentity identity);
bool CanEndProcess(HANDLE process, ProcessIdentity identity);
class ProcessSampler {
public:
    ProcessSnapshot Sample(std::stop_token stop = {});
    void Reset();
private:
    struct Previous {
        ProcessIdentity identity;
        std::wstring path;
        std::uint64_t cpu = 0, io = 0;
        bool hasIo = false;
    };
    std::map<DWORD, Previous> previous_;
    std::uint64_t previousTotal_ = 0, previousIdle_ = 0;
    std::chrono::steady_clock::time_point previousAt_{};
};
} // namespace dock
