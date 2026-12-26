#pragma once
#include "process_monitor.hpp"
#include "localization.hpp"
#include <array>

namespace dock::inventory {
enum class Page { Processes, Performance, Startup, Services, Ports };
enum class Action { Toggle, Start, Stop, Restart };
struct Startup {
    bool machine = false, wow = false, folder = false;
    std::wstring name, command;
    std::optional<bool> enabled;
    bool operator==(const Startup&) const = default;
};
struct Row {
    std::array<std::wstring, 6> cells;
    std::wstring key, path;
    ProcessIdentity owner;
    std::optional<Startup> startup;
    DWORD state = 0;
    bool canStop = false, disabled = false, udp = false;
    unsigned localPort = 0, remotePort = 0;
    int group = 0;
};
struct Table {
    Page page = Page::Startup;
    std::vector<Row> items;
    DWORD error = 0;
};
struct Filter {
    std::wstring query, selected;
    int group = 0, protocol = 0, column = 0;
    bool descending = false;
};
Table Read(Page page, Language language, const ProcessSnapshot& snapshot, std::stop_token stop = {});
std::vector<std::size_t> Select(const Table& table, const Filter& filter);
DWORD Apply(const Row& item, Action action);
} // namespace dock::inventory
