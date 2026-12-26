#include "process_monitor.hpp"

#include <dwmapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace dock {
namespace {
using Handle = std::unique_ptr<void, decltype(&CloseHandle)>;
std::uint64_t Ticks(FILETIME time) {
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
struct ProcessWindow { HWND window; std::wstring title; };
BOOL CALLBACK CollectProcessWindow(HWND window, LPARAM parameter) {
    if (!IsWindowVisible(window) || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
    if (GetWindow(window, GW_OWNER) && !(GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_APPWINDOW)) return TRUE;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    wchar_t title[512]{};
    if (!GetWindowTextW(window, title, static_cast<int>(std::size(title)))) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    try {
        auto& windows = *reinterpret_cast<std::map<DWORD, ProcessWindow>*>(parameter);
        windows.try_emplace(pid, ProcessWindow{window, title});
    } catch (...) { return FALSE; }
    return TRUE;
}
} // namespace

bool MatchesProcessIdentity(HANDLE process, ProcessIdentity identity) {
    FILETIME created{}, exited{}, kernel{}, user{};
    return identity.created && GetProcessId(process) == identity.pid &&
        GetProcessTimes(process, &created, &exited, &kernel, &user) && Ticks(created) == identity.created && !Ticks(exited);
}
bool CanEndProcess(HANDLE process, ProcessIdentity identity) {
    if (identity.pid <= 4 || identity.pid == GetCurrentProcessId() || !MatchesProcessIdentity(process, identity)) return false;
    BOOL critical = TRUE;
    return IsProcessCritical(process, &critical) && !critical;
}
std::vector<std::size_t> SelectProcesses(const std::vector<ProcessReading>& processes,
    const std::wstring& query, bool applicationsOnly, ProcessColumn column, bool descending) {
    std::vector<std::size_t> result;
    for (std::size_t index = 0; index < processes.size(); ++index) {
        const auto& process = processes[index];
        if (applicationsOnly && !process.window) continue;
        if (!query.empty()) {
            const auto text = process.name + L" " + process.path + L" " + process.title + L" " + std::to_wstring(process.identity.pid);
            if (FindStringOrdinal(FIND_FROMSTART, text.c_str(), static_cast<int>(text.size()),
                query.c_str(), static_cast<int>(query.size()), TRUE) < 0) continue;
        }
        result.push_back(index);
    }
    std::sort(result.begin(), result.end(), [&](std::size_t left, std::size_t right) {
        const auto& a = processes[left];
        const auto& b = processes[right];
        // Unavailable counters always follow measured values in either direction.
        const auto compare = [descending](const auto& x, const auto& y) {
            if (x.has_value() != y.has_value()) return x ? -1 : 1;
            if (x == y) return 0;
            return (*x < *y) != descending ? -1 : 1;
        };
        int order = 0;
        switch (column) {
        case ProcessColumn::Name: {
            const int compared = CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE);
            order = compared == CSTR_LESS_THAN ? -1 : compared == CSTR_GREATER_THAN ? 1 : 0;
            if (descending) order = -order;
            break;
        }
        case ProcessColumn::Pid: order = a.identity.pid == b.identity.pid ? 0 : ((a.identity.pid < b.identity.pid) != descending ? -1 : 1); break;
        case ProcessColumn::Cpu: order = compare(a.cpu, b.cpu); break;
        case ProcessColumn::Memory: order = compare(a.memory, b.memory); break;
        case ProcessColumn::Io: order = compare(a.ioBytesPerSecond, b.ioBytesPerSecond); break;
        }
        return order ? order < 0 : a.identity.pid < b.identity.pid;
    });
    return result;
}
void ProcessSampler::Reset() {
    previous_.clear();
    previousTotal_ = previousIdle_ = 0;
    previousAt_ = {};
}
ProcessSnapshot ProcessSampler::Sample(std::stop_token stop) {
    const auto started = std::chrono::steady_clock::now();
    ProcessSnapshot snapshot;
    FILETIME idle{}, kernel{}, user{};
    if (!GetSystemTimes(&idle, &kernel, &user)) throw std::runtime_error("Cannot read system CPU times");
    const auto total = Ticks(kernel) + Ticks(user);
    const auto idleNow = Ticks(idle);
    const auto elapsed = total > previousTotal_ && previousTotal_ ? total - previousTotal_ : 0;
    const double seconds = previousAt_ == std::chrono::steady_clock::time_point{} ? 0 :
        std::chrono::duration<double>(started - previousAt_).count();
    if (elapsed && idleNow >= previousIdle_) snapshot.cpu = std::clamp(
        100.0 * (1.0 - static_cast<double>(idleNow - previousIdle_) / static_cast<double>(elapsed)), 0.0, 100.0);
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) {
        snapshot.memoryTotal = memory.ullTotalPhys;
        snapshot.memoryUsed = memory.ullTotalPhys - memory.ullAvailPhys;
    }
    std::map<DWORD, ProcessWindow> windows;
    EnumWindows(CollectProcessWindow, reinterpret_cast<LPARAM>(&windows));
    const HANDLE raw = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (raw == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot enumerate processes");
    const Handle enumeration(raw, CloseHandle);
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(enumeration.get(), &entry)) throw std::runtime_error("Cannot read process snapshot");
    std::map<DWORD, Previous> next;
    do {
        if (stop.stop_requested()) break;
        ProcessReading reading;
        reading.identity.pid = entry.th32ProcessID;
        reading.parentPid = entry.th32ParentProcessID;
        reading.name = entry.szExeFile;
        reading.threads = entry.cntThreads;
        if (const auto window = windows.find(reading.identity.pid); window != windows.end()) {
            reading.window = window->second.window;
            reading.title = window->second.title;
        }
        const Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, reading.identity.pid), CloseHandle);
        FILETIME created{}, exited{}, processKernel{}, processUser{};
        if (process && GetProcessTimes(process.get(), &created, &exited, &processKernel, &processUser)) {
            reading.identity.created = Ticks(created);
            Previous counters{reading.identity, {}, Ticks(processKernel) + Ticks(processUser)};
            IO_COUNTERS io{};
            counters.hasIo = GetProcessIoCounters(process.get(), &io) != FALSE;
            counters.io = io.ReadTransferCount + io.WriteTransferCount;
            const auto old = previous_.find(reading.identity.pid);
            if (old != previous_.end() && old->second.identity == reading.identity) {
                counters.path = old->second.path;
                if (elapsed && counters.cpu >= old->second.cpu) reading.cpu = std::clamp(
                    100.0 * static_cast<double>(counters.cpu - old->second.cpu) / static_cast<double>(elapsed), 0.0, 100.0);
                if (seconds > 0 && counters.hasIo && old->second.hasIo && counters.io >= old->second.io)
                    reading.ioBytesPerSecond = static_cast<double>(counters.io - old->second.io) / seconds;
            } else {
                std::wstring path(32768, L'\0');
                DWORD size = static_cast<DWORD>(path.size());
                if (QueryFullProcessImageNameW(process.get(), 0, path.data(), &size)) {
                    path.resize(size);
                    counters.path = std::move(path);
                }
            }
            reading.path = counters.path;
            PROCESS_MEMORY_COUNTERS memoryCounters{};
            if (GetProcessMemoryInfo(process.get(), &memoryCounters, sizeof(memoryCounters))) reading.memory = memoryCounters.WorkingSetSize;
            next.emplace(reading.identity.pid, std::move(counters));
        }
        snapshot.processes.push_back(std::move(reading));
    } while (Process32NextW(enumeration.get(), &entry));
    previous_ = std::move(next);
    previousTotal_ = total;
    previousIdle_ = idleNow;
    previousAt_ = started;
    snapshot.sampleMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return snapshot;
}
} // namespace dock
