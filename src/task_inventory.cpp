#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <windows.h>
#include <winsvc.h>
#include <shlobj.h>
#include "task_inventory.hpp"
#include <algorithm>
#include <filesystem>
#include <memory>
#include <type_traits>

namespace dock::inventory {
namespace {
using Key = std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&RegCloseKey)>;
using Service = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;
constexpr wchar_t run[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
HKEY Root(const Startup& s) { return s.machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER; }
std::wstring Approval(const Startup& s) {
    return std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\") +
        (s.folder ? L"StartupFolder" : s.wow ? L"Run32" : L"Run");
}
std::optional<bool> Enabled(const Startup& s) {
    BYTE data[12]{};
    DWORD bytes = sizeof(data);
    const auto status = RegGetValueW(Root(s), Approval(s).c_str(), s.name.c_str(), RRF_RT_REG_BINARY, nullptr, data, &bytes);
    if (status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND) return true;
    if (status != ERROR_SUCCESS || bytes != sizeof(data) || data[1] || data[2] || data[3]) return {};
    // Leave policy-managed or unknown records untouched.
    if (data[0] != 2 && data[0] != 3) return {};
    return data[0] == 2;
}
std::wstring Executable(const std::wstring& command) {
    wchar_t expanded[32768]{};
    const auto size = ExpandEnvironmentStringsW(command.c_str(), expanded, static_cast<DWORD>(std::size(expanded)));
    if (!size || size > std::size(expanded)) return {};
    std::wstring path(expanded);
    const auto start = path.find_first_not_of(L" \t");
    if (start == std::wstring::npos) return {};
    path.erase(0, start);
    if (path.front() == L'"') path = path.substr(1, path.find(L'"', 1) - 1);
    else path = path.substr(0, path.find_first_of(L" \t"));
    return path.size() >= 3 && path[1] == L':' && path[2] == L'\\' ? path : L"";
}
void AddStartup(Table& table, Startup s, bool zh) {
    s.enabled = Enabled(s);
    Row r;
    r.group = !s.enabled ? 3 : *s.enabled ? 1 : 2;
    r.cells = {s.name, !s.enabled ? (zh ? L"未知" : L"Unknown") : *s.enabled ? (zh ? L"已启用" : L"Enabled") : (zh ? L"已禁用" : L"Disabled"),
        s.machine ? (zh ? L"所有用户" : L"All users") : (zh ? L"当前用户" : L"Current user"),
        s.folder ? (zh ? L"启动文件夹" : L"Startup folder") : (s.wow ? L"Run (32-bit)" : L"Run"), s.command, L""};
    r.key = Approval(s) + (s.machine ? L"|M|" : L"|U|") + s.name;
    r.path = s.folder ? s.command : Executable(s.command);
    r.startup = std::move(s);
    table.items.push_back(std::move(r));
}
void ReadRun(Table& table, bool machine, bool wow, bool zh) {
    HKEY raw{};
    const auto status = RegOpenKeyExW(machine ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, run, 0,
        KEY_QUERY_VALUE | (wow ? KEY_WOW64_32KEY : KEY_WOW64_64KEY), &raw);
    if (status == ERROR_FILE_NOT_FOUND) return;
    if (status != ERROR_SUCCESS) { table.error = status; return; }
    Key key(raw, RegCloseKey);
    std::vector<wchar_t> name(16384), data(32769);
    for (DWORD i = 0;; ++i) {
        DWORD chars = static_cast<DWORD>(name.size()), bytes = 65536, type{};
        const auto result = RegEnumValueW(raw, i, name.data(), &chars, nullptr, &type, reinterpret_cast<BYTE*>(data.data()), &bytes);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result == ERROR_MORE_DATA) { table.error = result; continue; }
        if (result != ERROR_SUCCESS) { table.error = result; break; }
        if (!chars || (type != REG_SZ && type != REG_EXPAND_SZ)) continue;
        data[bytes / sizeof(wchar_t)] = 0;
        if (data.front()) AddStartup(table, {machine, wow, false, name.data(), data.data(), {}}, zh);
    }
}
void ReadFolder(Table& table, bool machine, bool zh) {
    PWSTR path{};
    const auto result = SHGetKnownFolderPath(machine ? FOLDERID_CommonStartup : FOLDERID_Startup, KF_FLAG_DONT_VERIFY, nullptr, &path);
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> folder(path, CoTaskMemFree);
    if (FAILED(result)) { table.error = HRESULT_CODE(result); return; }
    namespace fs = std::filesystem;
    std::error_code ec;
    for (fs::directory_iterator it(path, ec), end; !ec && it != end; it.increment(ec)) {
        const auto file = it->path().filename().wstring();
        if (!_wcsicmp(file.c_str(), L"desktop.ini") || !it->is_regular_file(ec)) continue;
        AddStartup(table, {machine, false, true, file, it->path().wstring(), {}}, zh);
    }
    if (ec && ec != std::errc::no_such_file_or_directory) table.error = ec.value();
}
DWORD Toggle(const Startup& target) {
    if (!target.enabled) return ERROR_NOT_SUPPORTED;
    Table fresh;
    if (target.folder) ReadFolder(fresh, target.machine, false);
    else ReadRun(fresh, target.machine, target.wow, false);
    if (std::none_of(fresh.items.begin(), fresh.items.end(), [&](const auto& r) { return r.startup == target; }))
        return fresh.error ? fresh.error : ERROR_RETRY;
    HKEY raw{};
    const auto status = RegCreateKeyExW(Root(target), Approval(target).c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &raw, nullptr);
    if (status != ERROR_SUCCESS) return status;
    Key key(raw, RegCloseKey);
    BYTE data[12]{};
    data[0] = *target.enabled ? 3 : 2;
    if (*target.enabled) {
        FILETIME now{};
        GetSystemTimeAsFileTime(&now);
        memcpy(data + 4, &now, sizeof(now));
    }
    return RegSetValueExW(raw, target.name.c_str(), 0, REG_BINARY, data, sizeof(data));
}
using Owners = std::map<DWORD, const ProcessReading*>;
void Owner(Row& r, DWORD pid, const Owners& owners) {
    if (!pid) return;
    r.owner.pid = pid;
    if (const auto it = owners.find(pid); it != owners.end()) {
        r.owner = it->second->identity;
        r.path = it->second->path;
    }
}
void ReadServices(Table& table, bool zh, const Owners& owners, std::stop_token stop) {
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_ENUMERATE_SERVICE | SC_MANAGER_CONNECT), CloseServiceHandle);
    if (!manager) { table.error = GetLastError(); return; }
    std::vector<BYTE> buffer(256 * 1024), config(8192);
    DWORD resume = 0;
    for (;;) {
        DWORD count = 0, needed = 0;
        const BOOL ok = EnumServicesStatusExW(manager.get(), SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL,
            buffer.data(), static_cast<DWORD>(buffer.size()), &needed, &count, &resume, nullptr);
        const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok && (error != ERROR_MORE_DATA || !count)) { table.error = error; return; }
        const auto* items = reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(buffer.data());
        for (DWORD i = 0; i < count && !stop.stop_requested(); ++i) {
            const auto& item = items[i];
            const auto& status = item.ServiceStatusProcess;
            Row r;
            r.key = item.lpServiceName;
            r.state = status.dwCurrentState;
            r.group = r.state == SERVICE_RUNNING ? 1 : r.state == SERVICE_STOPPED ? 2 : 3;
            r.canStop = (status.dwControlsAccepted & SERVICE_ACCEPT_STOP) != 0;
            Owner(r, r.state == SERVICE_STOPPED ? 0 : status.dwProcessId, owners);
            const wchar_t* states[]{L"—", zh ? L"已停止" : L"Stopped", zh ? L"启动中" : L"Starting", zh ? L"停止中" : L"Stopping",
                zh ? L"运行中" : L"Running", zh ? L"恢复中" : L"Resuming", zh ? L"暂停中" : L"Pausing", zh ? L"已暂停" : L"Paused"};
            r.cells = {item.lpDisplayName, r.key, r.owner.pid ? std::to_wstring(r.owner.pid) : L"—",
                states[r.state < std::size(states) ? r.state : 0], L"—", L"—"};
            Service service(OpenServiceW(manager.get(), item.lpServiceName, SERVICE_QUERY_CONFIG), CloseServiceHandle);
            const auto size = static_cast<DWORD>(config.size());
            auto* settings = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(config.data());
            if (service && QueryServiceConfigW(service.get(), settings, size, &needed)) {
                r.disabled = settings->dwStartType == SERVICE_DISABLED;
                r.cells[4] = r.disabled ? (zh ? L"已禁用" : L"Disabled") : settings->dwStartType == SERVICE_AUTO_START ?
                    (zh ? L"自动" : L"Automatic") : (zh ? L"手动" : L"Manual");
                if (r.path.empty() && settings->lpBinaryPathName) r.path = Executable(settings->lpBinaryPathName);
            }
            if (service && QueryServiceConfig2W(service.get(), SERVICE_CONFIG_DESCRIPTION, config.data(), size, &needed)) {
                const auto* description = reinterpret_cast<SERVICE_DESCRIPTIONW*>(config.data())->lpDescription;
                if (description && *description) r.cells[5] = description;
            }
            table.items.push_back(std::move(r));
        }
        if (ok || stop.stop_requested()) return;
    }
}
std::wstring Endpoint(int family, const void* address, DWORD scope, unsigned port) {
    wchar_t ip[INET6_ADDRSTRLEN]{};
    if (!InetNtopW(family, const_cast<void*>(address), ip, std::size(ip))) return L"—";
    std::wstring host(ip);
    if (scope) host += L"%" + std::to_wstring(scope);
    if (family == AF_INET6) host = L"[" + host + L"]";
    return host + L":" + std::to_wstring(port);
}
template<class T, bool tcp, bool v6>
void ReadEndpoints(Table& table, bool zh, const Owners& owners) {
    constexpr int family = v6 ? AF_INET6 : AF_INET;
    std::vector<BYTE> data;
    DWORD bytes = 0;
    // Socket sets can change between the size query and the copy.
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto error = tcp ? GetExtendedTcpTable(data.data(), &bytes, FALSE, family, TCP_TABLE_OWNER_PID_ALL, 0) :
            GetExtendedUdpTable(data.data(), &bytes, FALSE, family, UDP_TABLE_OWNER_PID, 0);
        if (error == ERROR_INSUFFICIENT_BUFFER && bytes <= 64 * 1024 * 1024) { data.resize(bytes); continue; }
        if (error != NO_ERROR) { table.error = error; return; }
        const auto* entries = reinterpret_cast<const T*>(data.data());
        for (DWORD i = 0; i < entries->dwNumEntries; ++i) {
            const auto& entry = entries->table[i];
            Row r;
            const auto pid = entry.dwOwningPid;
            Owner(r, pid, owners);
            r.udp = !tcp;
            r.localPort = ntohs(static_cast<u_short>(entry.dwLocalPort));
            r.cells = {pid && owners.contains(pid) ? owners.at(pid)->name : L"—", pid ? std::to_wstring(pid) : L"—",
                tcp ? (v6 ? L"TCPv6" : L"TCP") : (v6 ? L"UDPv6" : L"UDP"), L"", L"—", zh ? L"已绑定" : L"Bound"};
            if constexpr (v6) r.cells[3] = Endpoint(family, entry.ucLocalAddr, entry.dwLocalScopeId, r.localPort);
            else r.cells[3] = Endpoint(family, &entry.dwLocalAddr, 0, r.localPort);
            r.group = 1;
            if constexpr (tcp) {
                r.state = entry.dwState;
                r.group = r.state == MIB_TCP_STATE_LISTEN ? 1 : r.state == MIB_TCP_STATE_ESTAB ? 2 : 3;
                const wchar_t* labels[]{L"—", L"CLOSED", zh ? L"监听中" : L"Listening", L"SYN_SENT", L"SYN_RCVD",
                    zh ? L"已连接" : L"Established", L"FIN_WAIT1", L"FIN_WAIT2", L"CLOSE_WAIT", L"CLOSING", L"LAST_ACK", L"TIME_WAIT", L"DELETE_TCB"};
                r.cells[5] = labels[r.state < std::size(labels) ? r.state : 0];
                if (r.group != 1) {
                    r.remotePort = ntohs(static_cast<u_short>(entry.dwRemotePort));
                    if constexpr (v6) r.cells[4] = Endpoint(family, entry.ucRemoteAddr, entry.dwRemoteScopeId, r.remotePort);
                    else r.cells[4] = Endpoint(family, &entry.dwRemoteAddr, 0, r.remotePort);
                }
            }
            r.key = r.cells[2] + L"|" + r.cells[3] + L"|" + r.cells[4] + L"|" + r.cells[1] + L"|" + std::to_wstring(r.owner.created);
            table.items.push_back(std::move(r));
        }
        return;
    }
    table.error = ERROR_RETRY;
}
} // namespace
Table Read(Page page, Language language, const ProcessSnapshot& snapshot, std::stop_token stop) {
    Table result;
    result.page = page;
    const bool zh = language == Language::Chinese;
    if (page == Page::Startup) {
        for (const bool machine : {false, true}) {
            ReadRun(result, machine, false, zh);
            if (machine) ReadRun(result, machine, true, zh);
            ReadFolder(result, machine, zh);
        }
    } else {
        Owners owners;
        for (const auto& p : snapshot.processes) owners.emplace(p.identity.pid, &p);
        if (page == Page::Services) ReadServices(result, zh, owners, stop);
        if (page == Page::Ports) {
            ReadEndpoints<MIB_TCPTABLE_OWNER_PID, true, false>(result, zh, owners);
            ReadEndpoints<MIB_TCP6TABLE_OWNER_PID, true, true>(result, zh, owners);
            ReadEndpoints<MIB_UDPTABLE_OWNER_PID, false, false>(result, zh, owners);
            ReadEndpoints<MIB_UDP6TABLE_OWNER_PID, false, true>(result, zh, owners);
        }
    }
    return result;
}
std::vector<std::size_t> Select(const Table& table, const Filter& f) {
    std::vector<std::size_t> result;
    const bool ports = table.page == Page::Ports;
    const bool numeric = ports && !f.query.empty() && f.query.find_first_not_of(L"0123456789") == std::wstring::npos;
    const auto number = numeric ? wcstoull(f.query.c_str(), nullptr, 10) : 0;
    const auto matches = [&](const auto& s) {
        return !s.empty() && FindStringOrdinal(FIND_FROMSTART, s.c_str(), -1, f.query.c_str(), -1, TRUE) >= 0;
    };
    for (std::size_t i = 0; i < table.items.size(); ++i) {
        const auto& r = table.items[i];
        if (f.group && f.group != r.group) continue;
        if (ports && f.protocol && f.protocol != (r.udp ? 2 : 1)) continue;
        if (numeric) {
            if (number != r.localPort && !(r.remotePort && number == r.remotePort) && !(r.owner.pid && number == r.owner.pid)) continue;
        } else if (!f.query.empty() && !matches(r.path) && std::none_of(r.cells.begin(), r.cells.end(), matches)) continue;
        result.push_back(i);
    }
    const auto column = static_cast<std::size_t>(std::clamp(f.column, 0, 5));
    std::sort(result.begin(), result.end(), [&](auto a, auto b) {
        const auto& x = table.items[a];
        const auto& y = table.items[b];
        const auto compare = [](auto l, auto r) { return (l > r) - (l < r); };
        int order = 0;
        if ((ports && column == 1) || (table.page == Page::Services && column == 2)) order = compare(x.owner.pid, y.owner.pid);
        if (ports && column == 3) order = compare(x.localPort, y.localPort);
        if (ports && column == 4) order = compare(x.remotePort, y.remotePort);
        if (!order) order = CompareStringOrdinal(x.cells[column].c_str(), -1, y.cells[column].c_str(), -1, TRUE) - CSTR_EQUAL;
        return order ? (f.descending ? order > 0 : order < 0) : x.key < y.key;
    });
    return result;
}
DWORD Apply(const Row& item, Action action) {
    if (action == Action::Toggle) return item.startup ? Toggle(*item.startup) : ERROR_INVALID_PARAMETER;
    Service manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), CloseServiceHandle);
    if (!manager) return GetLastError();
    const DWORD access = SERVICE_QUERY_STATUS | (action != Action::Stop ? SERVICE_START : 0) | (action != Action::Start ? SERVICE_STOP : 0);
    Service service(OpenServiceW(manager.get(), item.key.c_str(), access), CloseServiceHandle);
    if (!service) return GetLastError();
    SERVICE_STATUS_PROCESS current{};
    DWORD bytes = 0;
    if (!QueryServiceStatusEx(service.get(), SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&current), sizeof(current), &bytes)) return GetLastError();
    if (current.dwCurrentState != item.state || (item.owner.pid && current.dwProcessId != item.owner.pid)) return ERROR_RETRY;
    if (action != Action::Start) {
        SERVICE_STATUS status{};
        if (!ControlService(service.get(), SERVICE_CONTROL_STOP, &status)) return GetLastError();
        if (action == Action::Stop) return ERROR_SUCCESS;
        const auto deadline = GetTickCount64() + 15000;
        while (status.dwCurrentState != SERVICE_STOPPED) {
            if (GetTickCount64() >= deadline) return ERROR_TIMEOUT;
            Sleep(150);
            if (!QueryServiceStatus(service.get(), &status)) return GetLastError();
        }
    }
    return StartServiceW(service.get(), 0, nullptr) ? ERROR_SUCCESS : GetLastError();
}
} // namespace dock::inventory
