#include "process_monitor.hpp"
#include "task_inventory.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
int checks = 0;
void Require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
void TestInventory() {
    using namespace dock::inventory;
    Table table;
    table.page = Page::Ports;
    Row a, b, c;
    a.localPort = 8080; a.owner.pid = 123; a.cells[0] = L"Editor.exe"; a.group = 1;
    b.localPort = 80; b.owner.pid = 1234; b.udp = true; b.group = 1;
    c.localPort = 50001; c.remotePort = 80; c.owner.pid = 4321; c.group = 2;
    table.items = {a, b, c};
    Filter f;
    f.column = 3; f.query = L"80";
    Require(Select(table, f) == std::vector<std::size_t>({1, 2}), "Port search is exact on either side");
    f.protocol = 1;
    Require(Select(table, f) == std::vector<std::size_t>{2}, "Protocol and port filters compose");
    f.group = 1; f.query = L"123";
    Require(Select(table, f) == std::vector<std::size_t>{0}, "Exact owner PID lookup");
    f.protocol = 0; f.query = L"";
    Require(Select(table, f) == std::vector<std::size_t>({1, 0}), "Local ports sort numerically");
    f.query = L"EDITOR";
    Require(Select(table, f) == std::vector<std::size_t>{0}, "Endpoint owner name search");
}
void TestStartup() {
    using namespace dock::inventory;
    // Redirect HKCU only inside the test process. Never install a real logon entry.
    const auto path = L"Software\\NuvioStartupTest-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    HKEY root{};
    DWORD disposition{};
    Require(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS,
        nullptr, &root, &disposition) == ERROR_SUCCESS && disposition == REG_CREATED_NEW_KEY, "Temporary startup hive");
    struct Cleanup {
        HKEY key;
        const std::wstring& path;
        ~Cleanup() {
            RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
            RegCloseKey(key);
            RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
        }
    } cleanup{root, path};
    Require(RegOverridePredefKey(HKEY_CURRENT_USER, root) == ERROR_SUCCESS, "Redirect startup registry access");
    constexpr wchar_t name[] = L"NuvioFixture";
    constexpr wchar_t command[] = L"fixture-only.exe";
    constexpr wchar_t run[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    Require(RegSetKeyValueW(root, run, name, REG_SZ, command, sizeof(command)) == ERROR_SUCCESS, "Create isolated fixture");
    const auto read = [&]() -> Row {
        const auto items = Read(Page::Startup, dock::Language::English, {});
        for (const auto& r : items.items) {
            if (r.startup && !r.startup->machine && !r.startup->folder && r.startup->name == name) return r;
        }
        throw std::runtime_error("Missing startup fixture");
    };
    const auto original = read();
    Require(original.startup->enabled == true && original.cells[4] == command, "Startup item command and default state");
    Require(Apply(original, Action::Toggle) == ERROR_SUCCESS, "Disable isolated fixture");
    const auto disabled = read();
    Require(disabled.startup->enabled == false && disabled.key == original.key, "Disabled state has a stable identity");
    Require(Apply(original, Action::Toggle) == ERROR_RETRY, "Ignore stale startup selection");
    Require(Apply(disabled, Action::Toggle) == ERROR_SUCCESS && read().startup->enabled == true, "Re-enable isolated fixture");
}
}
int main() {
    using namespace dock;
    try {
        TestInventory();
        TestStartup();
        const std::vector<NetworkCounter> before{{1,1000,2000},{2,5000,6000}};
        const std::vector<NetworkCounter> after{{1,3000,3000},{2,100,50},{3,999999,88888}};
        const auto rate = NetworkCounterRate(before, after, 2);
        Require(rate && rate->received == 1000 && rate->sent == 500, "Network counters handle resets and new adapters without spikes");
        Require(!NetworkCounterRate(before, after, 0) && !NetworkCounterRate(before, after, -1), "Invalid sampling interval is unavailable");
        Require(NetworkCounterRate(before, {}, 1)->received == 0, "Disconnected adapters do not contribute traffic");
        const auto gpu = BusiestGpuEngine({{L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D",30},
            {L"pid_2_luid_0x0_0x1_phys_0_eng_0_engtype_3D",40},
            {L"pid_1_luid_0x0_0x1_phys_0_eng_1_engtype_Copy",65}});
        Require(gpu && *gpu == 70, "GPU aggregates processes by hardware engine before choosing busiest");
        Require(BusiestGpuEngine({{L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D",140}}) == std::optional<double>(100), "GPU load is bounded");
        Require(!BusiestGpuEngine({{L"invalid",25}}) && !BusiestGpuEngine({}), "Missing GPU counters remain unknown");
        SystemPerformanceSampler performance;
        const auto baseline = performance.Sample();
        Require(!baseline.networkReceive.value && !baseline.networkSend.value, "Network starts without a rate baseline");
        Sleep(200);
        const auto hardware = performance.Sample();
        Require(hardware.sampledAt > baseline.sampledAt && hardware.logicalProcessors > 0, "Hardware samples carry time and logical processor count");
        for (const auto& metric : {hardware.diskBusy, hardware.diskRead, hardware.diskWrite, hardware.networkReceive, hardware.networkSend, hardware.gpuBusy, hardware.gpuMemory})
            Require(metric.value ? std::isfinite(*metric.value) && *metric.value >= 0 && metric.error == 0 : metric.error != 0, "Hardware counters report a valid reading or an explicit error after warmup");
        Require(!hardware.diskBusy.value || *hardware.diskBusy.value <= 100, "Disk activity is bounded");
        Require(!hardware.gpuBusy.value || *hardware.gpuBusy.value <= 100, "GPU activity is bounded");
        performance.Reset();
        Require(!performance.Sample().networkReceive.value, "Resume resets hardware rate baselines");
        std::cout << "Hardware: disk=" << hardware.diskBusy.value.value_or(-1) << "%, receive=" << hardware.networkReceive.value.value_or(-1)
            << " B/s, GPU=" << hardware.gpuBusy.value.value_or(-1) << "%, GPU error=" << hardware.gpuBusy.error << '\n';
        ProcessReading a, b, c;
        a.identity = {101, 1}; a.name = L"Editor.EXE"; a.path = L"C:\\Apps\\Editor.exe";
        a.title = L"项目文档"; a.window = reinterpret_cast<HWND>(1); a.cpu = 4; a.memory = 2048; a.ioBytesPerSecond = 12;
        b.identity = {102, 2}; b.name = L"Browser.exe"; b.cpu = 50; b.memory = 4096; b.ioBytesPerSecond = 24;
        c.identity = {103, 3}; c.name = L"Protected.exe";
        std::vector<ProcessReading> entries{a,b,c};
        Require(SelectProcesses(entries, L"EDITOR", false, ProcessColumn::Name, false) == std::vector<std::size_t>{0}, "Case-insensitive name filter");
        Require(SelectProcesses(entries, L"项目", false, ProcessColumn::Name, false) == std::vector<std::size_t>{0}, "Unicode title filter");
        entries[0].title = L"ÜBER 文档";
        Require(SelectProcesses(entries, L"über", false, ProcessColumn::Name, false) == std::vector<std::size_t>{0}, "Unicode case-insensitive title filter");
        Require(SelectProcesses(entries, L"C:\\Apps", false, ProcessColumn::Name, false) == std::vector<std::size_t>{0}, "Path filter");
        Require(SelectProcesses(entries, L"102", false, ProcessColumn::Name, false) == std::vector<std::size_t>{1}, "PID filter");
        Require(SelectProcesses(entries, L"", true, ProcessColumn::Cpu, true) == std::vector<std::size_t>{0}, "Windowed application filter");
        for (const auto column : {ProcessColumn::Cpu, ProcessColumn::Memory, ProcessColumn::Io}) {
            Require(SelectProcesses(entries, L"", false, column, true) == std::vector<std::size_t>({1,0,2}), "Descending counters keep unknown last");
            Require(SelectProcesses(entries, L"", false, column, false) == std::vector<std::size_t>({0,1,2}), "Ascending counters keep unknown last");
        }
        Require(SelectProcesses({}, L"", false, ProcessColumn::Cpu, true).empty(), "Empty process list");
        Require(SelectProcesses(entries, L"missing", false, ProcessColumn::Name, false).empty(), "No matches");
        ProcessSampler sampler;
        const auto first = sampler.Sample();
        Require(!first.cpu.has_value(), "First system sample has no CPU delta");
        Require(!first.processes.empty() && first.memoryTotal > 0 && first.memoryUsed <= first.memoryTotal, "System snapshot data");
        Sleep(150);
        const auto second = sampler.Sample();
        Require(second.cpu.has_value() && *second.cpu >= 0 && *second.cpu <= 100, "System CPU is normalized");
        const auto self = std::find_if(second.processes.begin(), second.processes.end(), [](const auto& process) { return process.identity.pid == GetCurrentProcessId(); });
        Require(self != second.processes.end(), "Current process is enumerated");
        Require(self->identity.created && !self->path.empty() && self->memory.value_or(0) > 0, "Process metadata and working set");
        Require(self->cpu.has_value() && *self->cpu >= 0 && *self->cpu <= 100, "Process CPU uses total system capacity");
        Require(self->ioBytesPerSecond.has_value() && *self->ioBytesPerSecond >= 0, "Process I/O delta");
        Require(MatchesProcessIdentity(GetCurrentProcess(), self->identity), "Creation time identity matches live process");
        auto reused = self->identity; ++reused.created;
        Require(!MatchesProcessIdentity(GetCurrentProcess(), reused), "Reused PID cannot match a stale creation time");
        Require(!CanEndProcess(GetCurrentProcess(), self->identity), "Task manager cannot terminate itself");
        Require(!CanEndProcess(GetCurrentProcess(), {4, self->identity.created}), "System process is excluded from termination");
        sampler.Reset();
        const auto reset = sampler.Sample();
        Require(!reset.cpu.has_value(), "Resume resets system sampling baseline");
        const auto resetSelf = std::find_if(reset.processes.begin(), reset.processes.end(), [](const auto& process) { return process.identity.pid == GetCurrentProcessId(); });
        Require(resetSelf != reset.processes.end() && !resetSelf->cpu && !resetSelf->ioBytesPerSecond, "Resume resets per-process baselines");
        std::cout << checks << " checks passed; " << second.processes.size() << " processes, sample " << second.sampleMilliseconds << " ms\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
