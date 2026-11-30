#include "quick_search_model.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void Require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
dock::LaunchEntry Entry(const wchar_t* label, const wchar_t* path, const wchar_t* arguments = L"") {
    dock::LaunchEntry entry;
    entry.label = label; entry.target = entry.executable = path; entry.arguments = arguments;
    return entry;
}
void Matching() {
    dock::LaunchEntry chat;
    chat.label = L"ChatGPT";
    chat.appId = L"OpenAI.Codex_example!App";
    chat.target = L"shell:AppsFolder\\" + chat.appId;
    chat.shellLaunch = true;
    auto index = dock::BuildSearchIndex({
        Entry(L"Code", L"C:\\Apps\\code.exe"), Entry(L"Visual Studio Code", L"C:\\Editors\\code.exe"),
        Entry(L"Decode", L"C:\\Tools\\decode.exe"), Entry(L"Calculator", L"C:\\Code\\calc.exe"),
        Entry(L"Developer PowerShell for VS", L"C:\\Tools\\powershell.exe"),
        Entry(L"记事本", L"C:\\Windows\\notepad.exe"), Entry(L"Work profile", L"C:\\Apps\\browser.exe", L"--work"),
        Entry(L"Personal profile", L"C:\\Apps\\browser.exe", L"--personal"), chat});
    const auto labels = [&](const std::wstring& query) {
        std::vector<std::wstring> result;
        for (const auto i : dock::MatchApplications(index, query)) result.push_back(index[i].entry.label);
        return result;
    };
    auto result = labels(L"  CoDE  ");
    Require(result == std::vector<std::wstring>{L"Code", L"Decode", L"Visual Studio Code"},
        "Code matches application names but excludes install folders and package IDs");
    Require(labels(L"chatgpt") == std::vector<std::wstring>{L"ChatGPT"}, "packaged apps match their display name");
    result = labels(L"studio CODE");
    Require(result.size() == 1 && result.front() == L"Visual Studio Code", "multiword intersection");
    Require(labels(L"vs") == std::vector<std::wstring>{L"Visual Studio Code", L"Developer PowerShell for VS"},
        "VS Code appears ahead of incidental VS substrings");
    for (const auto* alias : {L"vscode", L" VS  Code "}) {
        Require(labels(alias) == std::vector<std::wstring>{L"Visual Studio Code"}, "VS Code accepts common aliases");
    }
    auto preview = dock::BuildSearchIndex({Entry(L"Visual Studio Code - Insiders", L"C:\\Editors\\Code - Insiders.exe")});
    Require(dock::MatchApplications(preview, L"vscode ins").size() == 1, "VS Code Insiders accepts its alias");
    result = labels(L"记事");
    Require(result.size() == 1 && result.front() == L"记事本", "Chinese substring search");
    result = labels(L"notepad.exe");
    Require(result.size() == 1 && result.front() == L"记事本", "executable filename matches localized name");
    Require(labels(L"missing-no-application").empty(), "no stale results on a miss");
    Require(labels(L"profile").size() == 2, "different launch profiles remain searchable");
    Require(labels(L"").empty(), "empty query returns no applications");
    Require(labels(L" \t\u3000").empty(), "whitespace-only query returns no applications");
    Require(dock::MatchApplications(index, L"code", 0).empty(), "zero result limit");
    Require(dock::MatchApplications({}, L"code").empty(), "empty catalog");
    Require(dock::MatchApplications(index, L"code") == dock::MatchApplications(index, L"code"), "stable ranking");
    auto folder = Entry(L"Folder", L"C:\\folder"); folder.destination = true;
    Require(dock::BuildSearchIndex({folder}).empty(), "application catalog excludes files and directories");
}
void ClipboardMatching() {
    dock::ClipboardHistory history;
    Require(history.Match(L"").empty(), "clipboard history starts empty");
    Require(!history.Remember(L" \r\n\t\u3000"), "blank clipboard content is ignored");
    Require(!history.Remember(std::wstring(dock::clipboardTextLimit + 1, L'x')), "oversized clipboard content is ignored");
    Require(history.Remember(L"Hello\r\n世界"), "clipboard accepts Unicode multiline text");
    Require(history.Remember(L"Other text"), "second clipboard entry stored");
    Require(history.Match(L"") == std::vector<std::size_t>{0, 1} && history.Text(0) == L"Other text", "empty query shows the newest item first");
    Require(history.Match(L"  世界\u3000HELLO\t") == std::vector<std::size_t>{1}, "all keywords match regardless of order, case or line breaks");
    Require(history.Match(L"Other missing").empty(), "each clipboard search term is required");
    Require(history.Remember(L"Hello\r\n世界") && !history.Remember(L"Hello\r\n世界") &&
        history.Match(L"hello") == std::vector<std::size_t>{0} && history.Text(0) == L"Hello\r\n世界", "repeated text moves to the top without changing or duplicating it");
    Require(!history.Remove(L"hello") && history.Remove(L"Hello\r\n世界") && !history.Remove(L"Hello\r\n世界"),
        "removal targets the exact original text");
    Require(history.Match(L"hello").empty() && history.Match(L"Other") == std::vector<std::size_t>{0} &&
        history.Text(0) == L"Other text", "removal leaves other searchable entries intact");
    for (std::size_t index = 0; index < dock::clipboardHistoryLimit; ++index) history.Remember(std::to_wstring(index));
    Require(history.Match(L" ").size() == dock::clipboardHistoryLimit && history.Match(L"hello").empty(), "old entries are evicted at capacity");
    history.Clear();
    Require(history.Match(L"").empty(), "history can be discarded");
}
void Hotkeys() {
    Require(dock::ValidSearchHotkey(MOD_CONTROL | MOD_ALT, VK_SPACE), "default hotkey");
    Require(dock::ValidSearchHotkey(0, VK_F4), "single F4 hotkey");
    Require(dock::ValidSearchHotkey(MOD_WIN | MOD_SHIFT, 'K'), "Win modifier supported");
    Require(!dock::ValidSearchHotkey(0, 'A'), "unmodified text keys rejected");
    Require(!dock::ValidSearchHotkey(0, VK_F12), "debugger-reserved F12 rejected");
    Require(!dock::ValidSearchHotkey(MOD_CONTROL, VK_CONTROL), "modifier-only binding rejected");
    Require(!dock::ValidSearchHotkey(0xffff, VK_F4), "invalid modifier bits rejected");
    Require(dock::SearchHotkeyName(MOD_CONTROL | MOD_ALT, VK_SPACE) == L"Ctrl + Alt + Space", "hotkey display");
    if (RegisterHotKey(nullptr, 0x5750, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9)) {
        Require(!RegisterHotKey(nullptr, 0x5751, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9), "Windows detects hotkey conflict");
        UnregisterHotKey(nullptr, 0x5750);
        Require(RegisterHotKey(nullptr, 0x5751, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, VK_F9) != FALSE, "released hotkey can be registered");
        UnregisterHotKey(nullptr, 0x5751);
    }
}
void Benchmark(std::size_t count) {
    std::vector<dock::LaunchEntry> entries;
    for (std::size_t i = 0; i < count; ++i) {
        const auto name = L"Application " + std::to_wstring(i);
        const auto path = L"C:\\Apps\\app" + std::to_wstring(i) + L".exe";
        entries.push_back(Entry(name.c_str(), path.c_str()));
    }
    const auto index = dock::BuildSearchIndex(std::move(entries));
    std::vector<double> times;
    for (int iteration = 0; iteration < 300; ++iteration) {
        const auto start = std::chrono::steady_clock::now();
        const auto result = dock::MatchApplications(index, iteration % 3 == 0 ? L"app" : iteration % 3 == 1 ? L"application 49" : L"no-match");
        const auto stop = std::chrono::steady_clock::now();
        Require(result.size() <= 100, "large catalogs return a bounded result set");
        times.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::sort(times.begin(), times.end());
    std::cout << count << " entries: match P50=" << times[times.size() / 2] << "ms P95=" << times[times.size() * 95 / 100]
        << "ms max=" << times.back() << "ms (matching only)\n";
}
}
int wmain() {
    try {
        Matching(); ClipboardMatching(); Hotkeys(); Benchmark(500); Benchmark(5000);
        std::stop_source stopped; stopped.request_stop();
        Require(dock::DiscoverSearchApplications(stopped.get_token()).empty(), "application discovery honors cancellation");
        std::cout << checks << " quick search checks passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
