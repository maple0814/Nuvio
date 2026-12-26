#include "system_performance.hpp"
#include <pdh.h>
#include <pdhmsg.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <powrprof.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace dock {
std::optional<NetworkRate> NetworkCounterRate(const std::vector<NetworkCounter>& previous,
    const std::vector<NetworkCounter>& current, double seconds) {
    if (!(seconds > 0) || !std::isfinite(seconds)) return {};
    NetworkRate rate;
    for (const auto& counter : current) {
        const auto old = std::find_if(previous.begin(), previous.end(), [&](const auto& item) { return item.identity == counter.identity; });
        if (old == previous.end() || counter.received < old->received || counter.sent < old->sent) continue;
        rate.received += static_cast<double>(counter.received - old->received) / seconds;
        rate.sent += static_cast<double>(counter.sent - old->sent) / seconds;
    }
    return rate;
}
std::optional<double> BusiestGpuEngine(const std::vector<GpuEngineCounter>& counters, std::wstring* name) {
    if (name) name->clear();
    std::map<std::wstring, double> engines;
    for (const auto& counter : counters) {
        const auto luid = counter.name.find(L"luid_");
        if (luid == std::wstring::npos || !std::isfinite(counter.percent) || counter.percent < 0) continue;
        engines[counter.name.substr(luid)] += counter.percent;
    }
    if (engines.empty()) return {};
    const auto best = std::max_element(engines.begin(), engines.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    const auto type = best->first.find(L"engtype_");
    if (name && type != std::wstring::npos) *name = best->first.substr(type + 8);
    return std::clamp(best->second, 0.0, 100.0);
}
struct SystemPerformanceSampler::Impl {
    struct Counter { PDH_HCOUNTER handle = nullptr; DWORD error = ERROR_NOT_SUPPORTED; };
    PDH_HQUERY query = nullptr;
    Counter diskIdle, diskRead, diskWrite, gpuEngine, gpuMemory, gpuShared;
    bool initialized = false, collected = false, networkBaseline = false;
    std::vector<NetworkCounter> previousNetwork;
    std::chrono::steady_clock::time_point previousNetworkAt{}, hardwareAt{};
    std::optional<std::uint64_t> gpuMemoryTotal;
    std::vector<BYTE> buffer;
    ~Impl() { if (query) PdhCloseQuery(query); }
    void Initialize() {
        initialized = true;
        const DWORD status = PdhOpenQueryW(nullptr, 0, &query);
        const auto add = [&](Counter& counter, const wchar_t* path) {
            counter.error = status == ERROR_SUCCESS ? PdhAddEnglishCounterW(query, path, 0, &counter.handle) : status;
        };
        add(diskIdle, L"\\PhysicalDisk(*)\\% Idle Time");
        add(diskRead, L"\\PhysicalDisk(*)\\Disk Read Bytes/sec");
        add(diskWrite, L"\\PhysicalDisk(*)\\Disk Write Bytes/sec");
        add(gpuEngine, L"\\GPU Engine(*)\\Utilization Percentage");
        add(gpuMemory, L"\\GPU Adapter Memory(*)\\Dedicated Usage");
        add(gpuShared, L"\\GPU Adapter Memory(*)\\Shared Usage");
    }
    std::vector<GpuEngineCounter> Read(Counter counter, bool warming, DWORD collectionError, DWORD& error) {
        error = counter.error;
        if (!counter.handle || error) return {};
        if (collectionError) { error = collectionError; return {}; }
        DWORD bytes = 0, count = 0;
        auto status = PdhGetFormattedCounterArrayW(counter.handle, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr);
        if (status != PDH_MORE_DATA) { error = warming ? 0 : status == ERROR_SUCCESS ? PDH_NO_DATA : status; return {}; }
        // Bound provider allocations independently of the number of processes.
        if (bytes > 16 * 1024 * 1024) { error = ERROR_NOT_ENOUGH_MEMORY; return {}; }
        buffer.resize(bytes);
        auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
        status = PdhGetFormattedCounterArrayW(counter.handle, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items);
        if (status != ERROR_SUCCESS) { error = warming ? 0 : status; return {}; }
        std::vector<GpuEngineCounter> result;
        for (DWORD index = 0; index < count; ++index) {
            const auto& value = items[index].FmtValue;
            if ((value.CStatus == PDH_CSTATUS_VALID_DATA || value.CStatus == PDH_CSTATUS_NEW_DATA) && std::isfinite(value.doubleValue))
                result.push_back({items[index].szName, value.doubleValue});
        }
        error = result.empty() && !warming ? PDH_NO_DATA : 0;
        return result;
    }
    SystemMetric Aggregate(Counter counter, bool warming, DWORD collectionError, bool idle = false) {
        SystemMetric metric;
        const auto values = Read(counter, warming, collectionError, metric.error);
        for (const auto& value : values) {
            if (value.name == L"_Total") continue;
            const double reading = idle ? std::clamp(100.0 - value.percent, 0.0, 100.0) : std::max(0.0, value.percent);
            metric.value = idle ? std::max(metric.value.value_or(0), reading) : metric.value.value_or(0) + reading;
        }
        if (!metric.value && !warming && !metric.error) metric.error = PDH_NO_DATA;
        return metric;
    }
    void Network(SystemPerformance& output) {
        DWORD tableSize = 0;
        DWORD error = GetIfTable(nullptr, &tableSize, FALSE);
        if (error != ERROR_INSUFFICIENT_BUFFER || tableSize > 16 * 1024 * 1024) {
            output.networkReceive.error = output.networkSend.error = error;
            networkBaseline = false; previousNetwork.clear(); return;
        }
        std::vector<BYTE> tableBuffer(tableSize);
        auto* table = reinterpret_cast<MIB_IFTABLE*>(tableBuffer.data());
        error = GetIfTable(table, &tableSize, FALSE);
        if (error != NO_ERROR) {
            output.networkReceive.error = output.networkSend.error = error;
            networkBaseline = false; previousNetwork.clear(); return;
        }
        std::vector<NetworkCounter> current;
        for (ULONG index = 0; index < table->dwNumEntries; ++index) {
            const auto& row = table->table[index];
            if (row.dwOperStatus != MIB_IF_OPER_STATUS_OPERATIONAL || row.dwType == MIB_IF_TYPE_LOOPBACK) continue;
            current.push_back({row.dwIndex, row.dwInOctets, row.dwOutOctets});
        }
        const auto now = std::chrono::steady_clock::now();
        if (networkBaseline) {
            const auto rate = NetworkCounterRate(previousNetwork, current, std::chrono::duration<double>(now - previousNetworkAt).count());
            if (rate) { output.networkReceive.value = rate->received; output.networkSend.value = rate->sent; }
        }
        previousNetwork = std::move(current); previousNetworkAt = now; networkBaseline = true;
    }
    void Hardware(SystemPerformance& output) {
        output.logicalProcessors = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        // CPU frequency remains optional in the portable Win32 baseline. The
        // logical processor count is available without privileged sensor APIs.
        // Dedicated GPU memory requires DXGI headers that are absent from some supported
        // Windows SDK installations. Keep the GPU engine provider independent and expose
        // memory as unavailable until a compatible adapter provider is added.
        gpuMemoryTotal.reset();
        output.gpuMemoryTotal = gpuMemoryTotal;
    }
    SystemPerformance Sample() {
        SystemPerformance result;
        result.sampledAt = std::chrono::steady_clock::now();
        if (!initialized) Initialize();
        const DWORD status = query ? PdhCollectQueryData(query) : ERROR_NOT_SUPPORTED;
        const bool warming = !collected;
        if (status == ERROR_SUCCESS) collected = true;
        result.diskBusy = Aggregate(diskIdle, warming, status, true);
        result.diskRead = Aggregate(diskRead, warming, status);
        result.diskWrite = Aggregate(diskWrite, warming, status);
        const auto engines = Read(gpuEngine, warming, status, result.gpuBusy.error);
        result.gpuBusy.value = BusiestGpuEngine(engines, &result.engineName);
        result.gpuShared = Aggregate(gpuShared, warming, status);
        result.gpuMemory = Aggregate(gpuMemory, warming, status);
        Network(result);
        Hardware(result);
        return result;
    }
};
SystemPerformanceSampler::SystemPerformanceSampler() : impl_(std::make_unique<Impl>()) {}
SystemPerformanceSampler::~SystemPerformanceSampler() = default;
SystemPerformance SystemPerformanceSampler::Sample() { return impl_->Sample(); }
void SystemPerformanceSampler::Reset() { impl_ = std::make_unique<Impl>(); }
} // namespace dock
