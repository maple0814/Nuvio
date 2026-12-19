#include "process_monitor.hpp"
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
}
int main() {
    using namespace dock;
    try {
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
