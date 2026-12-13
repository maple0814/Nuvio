#include "applications.hpp"
#include "installed_apps.hpp"
#include "profile_store.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
int notifications = 0;
constexpr UINT eventMessage = WM_APP + 42;
constexpr UINT flashMessage = WM_APP + 43;
HWND flashingWindow = nullptr;

void Require(bool value, const char* message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}

std::wstring ProfileString(const std::filesystem::path& path, const wchar_t* section, const wchar_t* key) {
    std::wstring value(32768, L'\0');
    const DWORD length = GetPrivateProfileStringW(section, key, L"", value.data(),
        static_cast<DWORD>(value.size()), path.c_str());
    value.resize(length);
    return value;
}

void ProfileStoreTests(const std::filesystem::path& root) {
    const auto path = root / L"profile-store.ini";
    std::filesystem::create_directories(root);
    Require(WritePrivateProfileStringW(L"Dock", L"AutoHide", L"0", path.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"UnknownSetting", L"\" keep me \"", path.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"LegacyQuoted", L"\"\"already quoted\"\"", path.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"LegacyEmpty", L"\"\"", path.c_str()) &&
        WritePrivateProfileStringW(L"Dock", L"TaskbarOverride", L"1", path.c_str()) &&
        WritePrivateProfileStringW(L"Other", L"Marker", L"unchanged", path.c_str()),
        "prepare profile store fixture");
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    for (int save = 0; save < 5; ++save) {
        const auto monitor = L"DISPLAY\\Test" + std::to_wstring(save);
        dock::SaveProfileSectionAtomic(path, L"Dock", {{L"autohide", L"1"}, {L"Monitor", monitor}});
        Require(GetPrivateProfileIntW(L"Dock", L"AutoHide", 0, path.c_str()) == 1 &&
            ProfileString(path, L"Dock", L"Monitor") == monitor, "atomic profile update replaces requested values");
        Require(ProfileString(path, L"Dock", L"UnknownSetting") == L" keep me " &&
            ProfileString(path, L"Dock", L"LegacyQuoted") == L"\"already quoted\"" &&
            ProfileString(path, L"Dock", L"LegacyEmpty").empty() &&
            ProfileString(path, L"Dock", L"TaskbarOverride") == L"1" &&
            ProfileString(path, L"Other", L"Marker") == L"unchanged", "repeated saves preserve unrelated settings");
    }
    const auto fresh = root / L"profile-store-new.ini";
    const std::wstring directory = L" C:\\便携应用\\搜索目录 ";
    dock::SaveProfileSectionAtomic(fresh, L"Dock", {{L"SearchAppDirectory", directory}, {L"Empty", L""},
        {L"Quoted", L"\"value\""}});
    dock::SaveProfileSectionAtomic(fresh, L"Dock", {{L"AutoHide", L"1"}});
    Require(GetPrivateProfileIntW(L"Dock", L"AutoHide", 0, fresh.c_str()) == 1 &&
        ProfileString(fresh, L"Dock", L"SearchAppDirectory") == directory &&
        ProfileString(fresh, L"Dock", L"Empty").empty() && ProfileString(fresh, L"Dock", L"Quoted") == L"\"value\"",
        "new Unicode profile round-trips whitespace, quotes and empty values");
    std::filesystem::remove(fresh);
    std::ifstream source(path, std::ios::binary);
    const std::vector<char> before((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    source.close();
    bool rejected = false;
    try {
        dock::SaveProfileSectionAtomic(path, L"Dock", {{L"AutoHide", L"invalid\nvalue"}});
    } catch (const std::exception&) { rejected = true; }
    std::ifstream afterFile(path, std::ios::binary);
    const std::vector<char> after((std::istreambuf_iterator<char>(afterFile)), std::istreambuf_iterator<char>());
    afterFile.close();
    Require(rejected && before == after, "invalid profile update leaves the original file untouched");
    std::filesystem::remove(path);
}

LRESULT CALLBACK FixtureProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == flashMessage) {
        FLASHWINFO info{sizeof(info), window, static_cast<DWORD>(wparam), 3, 100};
        FlashWindowEx(&info);
        return 1;
    }
    if (message == WM_DESTROY && GetWindowLongPtrW(window, GWLP_USERDATA) == 1) PostQuitMessage(0);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT CALLBACK ReceiverProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (dock::WindowEvents::DispatchShell(message, wparam, lparam)) return 0;
    if (message == dock::applicationAttentionMessage && wparam == HSHELL_FLASH) {
        flashingWindow = reinterpret_cast<HWND>(lparam);
        return 0;
    }
    if (message == eventMessage) { ++notifications; return 0; }
    return DefWindowProcW(window, message, wparam, lparam);
}

void Pump(int milliseconds) {
    const auto end = GetTickCount64() + static_cast<ULONGLONG>(milliseconds);
    do {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(10);
    } while (GetTickCount64() < end);
}

int Fixture(const std::wstring& token, bool dragFixture = false, const RECT* fullscreen = nullptr) {
    std::ofstream(std::filesystem::path(L"fixture-" + std::to_wstring(GetCurrentProcessId()) + L".cwd")) << "cwd verified\n";
    WNDCLASSW wc{};
    wc.lpfnWndProc = FixtureProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"WinDock.TestFixture";
    RegisterClassW(&wc);
    const auto create = [&](DWORD ex, const std::wstring& title, HWND owner, bool visible) {
        return CreateWindowExW(ex, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW |
            (visible ? WS_VISIBLE : 0), 80, 80, 260, 160, owner, nullptr, wc.hInstance, nullptr);
    };
    HWND main = fullscreen ? CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, token.c_str(), WS_POPUP | WS_VISIBLE,
        fullscreen->left, fullscreen->top, fullscreen->right - fullscreen->left, fullscreen->bottom - fullscreen->top,
        nullptr, nullptr, wc.hInstance, nullptr) : create(dragFixture ? WS_EX_TOPMOST : 0, token, nullptr, true);
    if (!main) return 2;
    SetWindowLongPtrW(main, GWLP_USERDATA, 1);
    if (fullscreen) {
        SetForegroundWindow(main);
    } else if (dragFixture) {
        ShowWindow(main, SW_SHOWNOACTIVATE);
        ShowWindow(main, SW_SHOWNOACTIVATE);
    } else {
        create(0, token + L" second", nullptr, true);
        create(WS_EX_TOOLWINDOW, token + L" tool", nullptr, true);
        create(WS_EX_NOACTIVATE, token + L" noactivate", nullptr, true);
        create(0, token + L" owned", main, true);
        create(0, token + L" hidden", nullptr, false);
        create(0, L"", nullptr, true);
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}

void ModelTests(const std::filesystem::path& root) {
    Require(dock::PathKey(L"C:/TEST/App.EXE") == dock::PathKey(L"c:\\test\\app.exe"), "path normalization");
    dock::LaunchEntry a{L"Editor", L"C:\\Test\\Editor.exe", L"--profile \"work\"", L"C:\\Test"};
    a.executable = a.iconPath = a.target;
    auto b = a;
    b.label = L"\u4e2d\u6587 \u5feb\u6377\u65b9\u5f0f";
    b.target = L"C:\\Test\\\u5e94\u7528.exe";
    b.arguments = L" --name=\"\u6d4b\u8bd5\" ";
    b.iconIndex = -123;
    auto folder = dock::ResolveEntry(root.wstring());
    folder.label = L"Folder";
    Require(folder.destination, "folder resolution");
    auto recycle = dock::ResolveEntry(L"::{645FF040-5081-101B-9F08-00AA002F954E}");
    recycle.label = L"Recycle Bin";
    auto systemPins = std::vector<dock::LaunchEntry>{a, folder, recycle, recycle};
    Require(dock::EnsureSystemPins(systemPins, true, false), "system pins are normalized");
    Require(systemPins.size() == 4 && systemPins[1] == a && systemPins[2] == folder,
        "user pins keep their relative order after system shortcuts");
    Require(dock::IsSettingsEntry(systemPins[0]) && dock::IsRecycleBin(systemPins[3]),
        "settings is added once at the front and recycle bin is canonicalized to the end");
    Require(!dock::EnsureSystemPins(systemPins, true, false), "system pin normalization is idempotent");
    auto reordered = systemPins;
    Require(dock::MoveUserPin(reordered, a, 2) && reordered[2] == a && reordered[1] == folder, "move a user pin forward");
    Require(dock::MoveUserPin(reordered, a, 1) && reordered == systemPins, "move a user pin back");
    Require(!dock::MoveUserPin(reordered, a, 0) && reordered == systemPins, "cannot cross a protected system item");
    Require(!dock::MoveUserPin(reordered, a, 3) && reordered == systemPins, "cannot move over recycle bin");
    Require(!dock::MoveUserPin(reordered, reordered[0], 1), "cannot drag a system shortcut");
    Require(!dock::MoveUserPin(reordered, a, 100), "reject out-of-range destination");
    Require(!dock::MoveUserPin(reordered, b, 1), "reject missing pin");
    auto inserted = systemPins;
    Require(dock::InsertUserPin(inserted, b, 1) && inserted[1] == b && inserted[2] == a,
        "running app can be inserted before a user pin with launch metadata intact");
    const auto once = inserted;
    Require(!dock::InsertUserPin(inserted, b, 2) && inserted == once, "running app cannot be pinned twice");
    inserted = systemPins;
    Require(!dock::InsertUserPin(inserted, b, 0) && inserted == systemPins, "new pins cannot precede protected system items");
    Require(!dock::InsertUserPin(inserted, b, inserted.size()) && inserted == systemPins, "new pins cannot follow recycle bin");
    Require(dock::InsertUserPin(inserted, b, inserted.size() - 1) && inserted[3] == b && dock::IsRecycleBin(inserted.back()),
        "running app can be appended to the fixed section");
    inserted = {systemPins.front(), recycle};
    Require(dock::InsertUserPin(inserted, b, 1) && inserted[1] == b, "running app can become the first user pin");
    inserted = {recycle};
    Require(dock::InsertUserPin(inserted, b, 0) && inserted.front() == b, "running app can create a fixed section without system shortcuts");
    inserted = systemPins;
    Require(!dock::InsertUserPin(inserted, recycle, 1) && inserted == systemPins, "cannot insert a protected pin as a user pin");
    auto emptyTarget = b; emptyTarget.target.clear();
    Require(!dock::InsertUserPin(inserted, emptyTarget, 1), "reject a running app without a launch target");
    auto fullPins = std::vector<dock::LaunchEntry>(33, a); fullPins.push_back(recycle);
    const auto fullOriginal = fullPins;
    Require(!dock::InsertUserPin(fullPins, b, 1) && fullPins == fullOriginal, "drop at capacity leaves existing pins intact");
    auto allSystemPins = systemPins;
    Require(dock::EnsureSystemPins(allSystemPins, true, true), "all optional system items can be enabled");
    Require(allSystemPins.size() == 5 && dock::IsSettingsEntry(allSystemPins[0]) &&
        dock::IsShowDesktopEntry(allSystemPins[1]) &&
        allSystemPins[2] == a && allSystemPins[3] == folder && dock::IsRecycleBin(allSystemPins[4]),
        "system items are leftmost, followed by ordinary pins and recycle bin");
    const auto desktop = allSystemPins[1];
    Require(desktop.systemAction == dock::SystemAction::ShowDesktop && desktop.executable.empty(),
        "show desktop is a system action with no executable identity");
    auto renamed = desktop;
    renamed.label = L"Custom label";
    Require(dock::IsShowDesktopEntry(renamed), "system action identity is independent of its display label");
    for (int mask = 0; mask < 4; ++mask) {
        auto configured = allSystemPins;
        configured.insert(configured.end(), allSystemPins.begin(), allSystemPins.begin() + 2);
        configured.push_back(recycle);
        const bool settingsEnabled = (mask & 1) != 0;
        const bool desktopEnabled = (mask & 2) != 0;
        dock::EnsureSystemPins(configured, settingsEnabled, desktopEnabled);
        const auto enabledCount = static_cast<std::size_t>(settingsEnabled) +
            static_cast<std::size_t>(desktopEnabled);
        Require(configured.size() == enabledCount + 3 && configured[enabledCount] == a &&
            configured[enabledCount + 1] == folder,
            "system item toggles keep ordinary pins after the enabled system shortcuts");
        std::vector<dock::LaunchEntry> expectedSystemItems;
        if (settingsEnabled) expectedSystemItems.push_back(allSystemPins[0]);
        if (desktopEnabled) expectedSystemItems.push_back(allSystemPins[1]);
        Require(std::equal(expectedSystemItems.begin(), expectedSystemItems.end(), configured.begin()),
            "enabled system shortcuts occupy the far left in settings, desktop order");
        Require(std::count_if(configured.begin(), configured.end(), dock::IsSettingsEntry) == static_cast<int>(settingsEnabled) &&
            std::count_if(configured.begin(), configured.end(), dock::IsShowDesktopEntry) == static_cast<int>(desktopEnabled),
            "every combination enables each requested system item exactly once");
        Require(std::count_if(configured.begin(), configured.end(), dock::IsRecycleBin) == 1 &&
            dock::IsRecycleBin(configured.back()), "recycle bin remains unique and last for every configuration");
        Require(!dock::EnsureSystemPins(configured, settingsEnabled, desktopEnabled),
            "normalization is idempotent for every system item configuration");
    }
    PWSTR downloadsPath = nullptr;
    Require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &downloadsPath)), "resolve Downloads for migration tests");
    auto downloads = dock::ResolveEntry(downloadsPath);
    CoTaskMemFree(downloadsPath);
    downloads.label = L"Downloads";
    downloads.destination = true;
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    auto explorer = dock::ResolveEntry(std::wstring(windows) + L"\\explorer.exe");
    explorer.label = L"File Explorer";
    const auto commandPrompt = dock::ResolveEntry(std::wstring(windows) + L"\\System32\\cmd.exe");
    Require(dock::IsTerminalEntry(commandPrompt), "Command Prompt uses the bundled terminal icon");
    auto unrelatedCommand = commandPrompt;
    unrelatedCommand.executable = L"C:\\Tools\\cmd.exe";
    Require(!dock::IsTerminalEntry(unrelatedCommand) && !dock::IsTerminalEntry(explorer),
        "terminal icon matching stays limited to Windows Command Prompt");
    const auto defaults = dock::DefaultPins();
    Require(std::none_of(defaults.begin(), defaults.end(), [&](const auto& pin) { return dock::SameLaunch(pin, downloads); }),
        "new default pins have no Downloads shortcut");
    Require(std::any_of(defaults.begin(), defaults.end(), [&](const auto& pin) { return dock::SameLaunch(pin, explorer); }),
        "new default pins retain File Explorer");
    const auto legacyIni = root / L"legacy-folder.ini";
    dock::SavePins(legacyIni, {a, downloads, folder, explorer, desktop, recycle});
    Require(WritePrivateProfileStringW(L"Pins", L"FolderShortcutMigrated", nullptr, legacyIni.c_str()) != FALSE,
        "prepare legacy profile without a migration marker");
    Require(WritePrivateProfileStringW(L"Item1", L"Action", L"FolderShortcut", legacyIni.c_str()) != FALSE &&
        WritePrivateProfileStringW(L"Item2", L"Action", L"FolderShortcut", legacyIni.c_str()) != FALSE,
        "prepare legacy built-in and custom folder actions");
    const auto migrated = dock::LoadPins(legacyIni);
    Require(migrated == std::vector<dock::LaunchEntry>{a, folder, explorer, desktop, recycle},
        "migration removes Downloads and preserves File Explorer, custom folders, other pins and their order");
    Require(!dock::IsProtectedPin(migrated[1]), "legacy custom folder becomes an editable ordinary pin");
    dock::SavePins(legacyIni, migrated);
    Require(GetPrivateProfileIntW(L"Pins", L"FolderShortcutMigrated", 0, legacyIni.c_str()) == 1,
        "saving records completed folder shortcut migration");
    Require(dock::LoadPins(legacyIni) == migrated && dock::LoadPins(legacyIni) == migrated,
        "repeated loads never recreate the removed built-in Downloads shortcut");
    dock::SavePins(legacyIni, {downloads, explorer});
    Require(!dock::IsProtectedPin(downloads) && dock::LoadPins(legacyIni) == std::vector<dock::LaunchEntry>{downloads, explorer},
        "a deliberately pinned Downloads folder remains an ordinary user pin after migration");
    Require(WritePrivateProfileStringW(L"Pins", L"FolderShortcutMigrated", nullptr, legacyIni.c_str()) != FALSE,
        "prepare an older profile without action markers");
    Require(dock::LoadPins(legacyIni) == std::vector<dock::LaunchEntry>{explorer},
        "migration also removes the original unmarked default Downloads pin");
    std::filesystem::remove(legacyIni);
    std::filesystem::remove(root / L"legacy-folder.ini.bak");
    const auto ini = root / L"pins.ini";
    dock::SavePins(ini, allSystemPins);
    Require(dock::LoadPins(ini) == allSystemPins, "system action and optional pins survive an INI roundtrip");
    dock::SavePins(ini, {a, b, folder});
    Require(dock::LoadPins(ini) == std::vector<dock::LaunchEntry>{a, b, folder}, "Unicode INI roundtrip");
    Require(dock::LoadPins(ini)[0].systemAction == dock::SystemAction::None,
        "legacy entries without an Action key retain ordinary launch behavior");
    dock::SavePins(ini, {a});
    Require(dock::LoadPins(ini) == std::vector<dock::LaunchEntry>{a}, "replacement drops stale entries");
    dock::SavePins(ini, {});
    Require(dock::LoadPins(ini).empty(), "empty pins remain empty");
    auto bad = a;
    bad.arguments = L"invalid\nvalue";
    bool rejected = false;
    try { dock::SavePins(ini, {bad}); } catch (const std::exception&) { rejected = true; }
    Require(rejected && dock::LoadPins(ini).empty(), "failed write preserves original");
    std::vector<dock::LaunchEntry> tooMany(35, a);
    rejected = false;
    try { dock::SavePins(ini, tooMany); } catch (const std::exception&) { rejected = true; }
    Require(rejected, "pin bound");
    auto atCapacity = std::vector<dock::LaunchEntry>(33, a);
    atCapacity.push_back(recycle);
    const auto previousPins = atCapacity;
    rejected = false;
    try { dock::EnsureSystemPins(atCapacity, true, true); }
    catch (const std::exception&) { rejected = true; }
    Require(rejected && atCapacity == previousPins, "enabling items beyond capacity preserves the original pins");
    dock::AppWindow one{reinterpret_cast<HWND>(1), 1, L"One", L"c:\\test\\editor.exe", L""};
    auto two = one;
    two.handle = reinterpret_cast<HWND>(2);
    two.title = L"Two";
    dock::AppWindow other{reinterpret_cast<HWND>(3), 2, L"Other", L"D:\\Other\\Editor.exe", L""};
    auto merged = dock::MergeApplications({a, folder}, {one, two, other});
    Require(merged.size() == 3, "merge pinned and running destinations");
    Require(merged[0].pinned && merged[0].windows.size() == 2, "group same executable");
    Require(merged[1].pinned && merged[1].entry.destination, "pinned folders stay in fixed section");
    Require(!merged[2].pinned && merged[2].windows.size() == 1, "unmatched running app follows fixed pins");
    auto split = dock::MergeApplications(systemPins, {other});
    Require(split.size() == 5 && split[0].pinned && split[1].pinned &&
        dock::IsSettingsEntry(split[0].entry) && !split[3].pinned && dock::IsRecycleBin(split[4].entry),
        "dock order is fixed items, running apps, then recycle bin");
    split = dock::MergeApplications(allSystemPins, {other});
    Require(split.size() == 6 && split[0].pinned && dock::IsSettingsEntry(split[0].entry) &&
        split[1].pinned && dock::IsShowDesktopEntry(split[1].entry) &&
        split[2].entry == a && split[3].entry == folder &&
        !split[4].pinned && dock::IsRecycleBin(split[5].entry),
        "system shortcuts stay leftmost before user pins, running applications, and recycle bin");
    auto actionWithExecutable = desktop;
    actionWithExecutable.executable = a.executable;
    merged = dock::MergeApplications({actionWithExecutable}, {one});
    Require(merged.size() == 2 && merged[0].windows.empty(), "show desktop cannot absorb an application window");
    auto pwa = a;
    pwa.appId = L"Browser.Profile.App";
    one.appId = pwa.appId;
    two.appId = L"Browser.Other.App";
    merged = dock::MergeApplications({a, pwa}, {one, two});
    Require(merged[1].windows.size() == 1 && merged[0].windows.size() == 1, "specific AUMID pin wins");
    merged = dock::MergeApplications({}, {one, two});
    Require(merged.size() == 2, "separate explicit identities");
    Require(merged[0].entry.target == one.executable, "desktop AUMID is not assumed AppsFolder-launchable");
    one.packaged = true;
    merged = dock::MergeApplications({}, {one});
    Require(merged[0].entry.target == L"shell:AppsFolder\\" + one.appId, "packaged launch target");
    merged = dock::MergeApplications({folder}, {one, two, other}, 2);
    Require(merged.size() == 2 && merged.front().entry.destination && !merged.back().pinned,
        "temporary item limit preserves the fixed section first");
    Require(!dock::ActivateAppWindow({}), "invalid activation is safe");
    std::filesystem::remove(ini);
    std::filesystem::remove(root / L"pins.ini.bak");
}

void InstalledApplicationTests(const std::filesystem::path& root, const std::wstring& self) {
    const auto folder = root / L"scan-shortcuts";
    const auto nested = folder / L"子目录";
    std::filesystem::create_directories(nested);
    const auto shortcut = [&](const std::filesystem::path& path, const std::wstring& target,
        const wchar_t* arguments) {
        Microsoft::WRL::ComPtr<IShellLinkW> link;
        Microsoft::WRL::ComPtr<IPersistFile> file;
        Require(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(link.GetAddressOf()))), "create scan shortcut");
        link->SetPath(target.c_str());
        link->SetArguments(arguments);
        link->SetWorkingDirectory(root.c_str());
        link->SetIconLocation(self.c_str(), 0);
        Require(SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Save(path.c_str(), TRUE)), "save scan shortcut");
    };
    const auto original = folder / L"编辑器.lnk";
    shortcut(original, self, L"--scan-profile work");
    shortcut(nested / L"Duplicate.lnk", self, L"--scan-profile work");
    shortcut(nested / L"Personal.lnk", self, L"--scan-profile personal");
    shortcut(nested / L"Missing.lnk", (root / L"missing.exe").wstring(), L"");
    shortcut(nested / L"Folder.lnk", root.wstring(), L"");
    std::ofstream(folder / L"Broken.lnk") << "not a shortcut";
    std::ofstream(folder / L"Notes.txt") << "not an application";
    const auto portable = nested / L"便携工具.exe";
    std::filesystem::copy_file(self, portable);
    const auto looseExecutable = folder / L"Standalone.exe";
    std::filesystem::copy_file(self, looseExecutable);
    shortcut(nested / L"Portable shortcut.lnk", portable.wstring(), L"");
    const auto found = dock::ScanApplicationShortcuts({folder, folder, root / L"does-not-exist"});
    Require(found.size() == 3, "scan nested shortcuts, deduplicate roots and targets, skip stale, broken and non-app entries");
    Require(std::all_of(found.begin(), found.end(), [](const auto& entry) {
        return dock::PathKey(std::filesystem::path(entry.target).extension().wstring()) == L".lnk";
    }), "shortcut scanning never adds bare executables");
    const auto custom = dock::ScanApplicationDirectory(folder);
    Require(custom.size() == 4, "custom directory includes executables and deduplicates an equivalent shortcut");
    Require(std::any_of(custom.begin(), custom.end(), [&](const auto& entry) {
        return entry.target == looseExecutable.wstring();
    }), "custom directory discovers an executable without a shortcut");
    Require(std::any_of(custom.begin(), custom.end(), [&](const auto& entry) {
        return dock::PathKey(entry.executable) == dock::PathKey(portable.wstring());
    }), "custom directory discovers a nested portable application");
    Require(dock::ScanApplicationDirectory(nested).size() == 3, "custom scan stays inside the chosen subtree");
    Require(dock::ScanApplicationDirectory(root / L"does-not-exist").empty(), "missing custom directory returns no apps");
    Require(dock::ScanApplicationDirectory({}).empty(), "empty custom directory never scans the current directory");
    const auto work = std::find_if(found.begin(), found.end(), [](const auto& entry) {
        return entry.arguments == L"--scan-profile work";
    });
    Require(work != found.end() && work->workingDirectory == root.wstring(), "scan preserves shortcut arguments and working directory");
    Require(dock::PathKey(work->iconPath) == dock::PathKey(self) && work->iconIndex == 0,
        "scan preserves shortcut icon metadata");
    Require(std::filesystem::exists(work->target) && !work->destination, "scanned application retains a launchable shortcut");
    auto copy = *work;
    copy.target = L"C:\\another-shortcut.lnk";
    Require(dock::SameInstalledApplication(*work, copy), "equivalent shortcuts match across locations");
    copy.arguments = L"--scan-profile other";
    Require(!dock::SameInstalledApplication(*work, copy), "different launch arguments remain separate scan entries");
    copy = *work;
    copy.target = L"shell:AppsFolder\\example!app";
    copy.appId = L"example!app";
    auto otherId = copy;
    otherId.target += L"-other";
    otherId.appId += L"-other";
    Require(!dock::SameInstalledApplication(copy, otherId), "different explicit application identities stay separate");
    otherId = copy;
    otherId.target = L"another-shell-target";
    Require(dock::SameInstalledApplication(copy, otherId), "same application identity matches Shell and shortcut entries");
    std::stop_source stopped;
    stopped.request_stop();
    Require(dock::ScanApplicationShortcuts({folder}, stopped.get_token()).empty(), "shortcut scanning honors cancellation");
    Require(dock::ScanApplicationDirectory(folder, stopped.get_token()).empty(), "custom directory scanning honors cancellation");
    Require(dock::ScanInstalledApplications(stopped.get_token()).empty(), "full installed app scanning honors cancellation");
    std::vector<std::wstring> startMenuRoots;
    for (const auto* id : {&FOLDERID_Programs, &FOLDERID_CommonPrograms}) {
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &path)) && path) {
            startMenuRoots.push_back(dock::PathKey(path) + L"\\");
        }
        CoTaskMemFree(path);
    }
    const auto installed = dock::ScanInstalledApplications();
    for (const auto& application : installed) {
        const auto target = dock::PathKey(application.target);
        Require(std::filesystem::path(target).extension() == L".lnk" &&
            std::any_of(startMenuRoots.begin(), startMenuRoots.end(), [&](const auto& prefix) { return target.starts_with(prefix); }),
            "default discovery only returns shortcuts inside the user or shared Start menu");
    }
    const auto pinsPath = root / L"scanned-pins.ini";
    auto pins = dock::DefaultPins();
    const auto recycle = std::find_if(pins.begin(), pins.end(), dock::IsRecycleBin);
    Require(dock::InsertUserPin(pins, *work, static_cast<std::size_t>(recycle - pins.begin())), "scanned app can be pinned in the left section");
    dock::SavePins(pinsPath, pins);
    Require(dock::LoadPins(pinsPath) == pins, "scanned application metadata survives a pinned settings round trip");
    const auto merged = dock::MergeApplications(pins, {});
    Require(merged.size() > 1 && dock::SameLaunch(merged[merged.size() - 2].entry, *work) &&
        dock::IsRecycleBin(merged.back().entry), "scanned pin remains before the rightmost recycle bin");
    std::filesystem::remove(pinsPath);
    for (const auto& path : {original, nested / L"Duplicate.lnk", nested / L"Personal.lnk", nested / L"Missing.lnk",
        nested / L"Folder.lnk", folder / L"Broken.lnk", folder / L"Notes.txt", portable,
        nested / L"Portable shortcut.lnk", looseExecutable}) std::filesystem::remove(path);
    std::filesystem::remove(nested);
    std::filesystem::remove(folder);
}

void IntegrationTests(const std::filesystem::path& root, const std::wstring& self) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = ReceiverProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"WinDock.TestReceiver";
    RegisterClassW(&wc);
    HWND receiver = CreateWindowW(wc.lpszClassName, L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
    Require(receiver != nullptr, "event receiver");
    dock::WindowEvents events;
    events.Start(receiver, eventMessage);
    const auto token = L"WinDock isolated test " + std::to_wstring(GetCurrentProcessId());
    const auto linkPath = root / L"\u6d4b\u8bd5 shortcut.lnk";
    Microsoft::WRL::ComPtr<IShellLinkW> link;
    Microsoft::WRL::ComPtr<IPersistFile> file;
    Require(SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(link.GetAddressOf()))), "create shortcut");
    const auto arguments = L"--fixture \"" + token + L"\"";
    link->SetPath(self.c_str());
    link->SetArguments(arguments.c_str());
    link->SetWorkingDirectory(root.c_str());
    Require(SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Save(linkPath.c_str(), TRUE)), "save shortcut");
    auto entry = dock::ResolveEntry(linkPath.wstring());
    Require(entry.arguments == arguments && entry.workingDirectory == root.wstring(), "shortcut arguments and working directory");
    Require(dock::PathKey(entry.executable) == dock::PathKey(self), "shortcut executable identity");
    Require(dock::PathKey(entry.iconPath) == dock::PathKey(self), "shortcut directly reuses executable icon");
    Require(!entry.shellLaunch && entry.showCommand == SW_SHOWNORMAL, "simple shortcuts use lightweight launch path");
    DWORD error = 0;
    Require(dock::LaunchApplication(receiver, entry, error), "launch shortcut fixture");
    HWND fixture = nullptr;
    for (int i = 0; i < 100 && !fixture; ++i) {
        Pump(50);
        fixture = FindWindowW(L"WinDock.TestFixture", token.c_str());
    }
    struct FixtureCleanup {
        HWND window;
        ~FixtureCleanup() { if (IsWindow(window)) PostMessageW(window, WM_CLOSE, 0, 0); }
    } cleanup{fixture};
    Require(fixture != nullptr, "fixture launched with exact shortcut arguments");
    DWORD pid = 0;
    GetWindowThreadProcessId(fixture, &pid);
    const auto cwdMarker = root / (L"fixture-" + std::to_wstring(pid) + L".cwd");
    Require(std::filesystem::exists(cwdMarker), "shortcut working directory respected");
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    Require(process != nullptr, "fixture process handle");
    struct Handle { HANDLE value; ~Handle() { CloseHandle(value); } } processOwner{process};
    Pump(200);
    Require(notifications > 0, "show hook notification");
    events.Acknowledge();
    auto windows = dock::EnumerateAppWindows();
    std::vector<dock::AppWindow> own;
    for (const auto& window : windows) if (window.processId == pid) own.push_back(window);
    Require(own.size() == 2, "exclude tool owned hidden noactivate and untitled windows");
    auto merged = dock::MergeApplications({entry}, own);
    Require(merged.size() == 1 && merged[0].windows.size() == 2, "real fixture grouping");
    const auto normal = std::find_if(own.begin(), own.end(), [&](const dock::AppWindow& window) {
        return window.handle == fixture;
    });
    Require(normal != own.end(), "main fixture enumerated");
    ShowWindowAsync(fixture, SW_MINIMIZE);
    Pump(200);
    Require(IsIconic(fixture) != FALSE, "fixture minimized");
    for (const auto flags : {FLASHW_TRAY, FLASHW_ALL}) {
        flashingWindow = nullptr;
        SendMessageW(fixture, flashMessage, flags, 0);
        for (int attempt = 0; attempt < 20 && flashingWindow != fixture; ++attempt) Pump(25);
        Require(flashingWindow == fixture, "taskbar flash reaches the Dock through the shell hook");
        SendMessageW(fixture, flashMessage, FLASHW_STOP, 0);
        Pump(100);
    }
    AllowSetForegroundWindow(pid);
    // The foreground lock can legitimately reject SetForegroundWindow under an unattended runner.
    const bool activated = dock::ActivateAppWindow(*normal);
    Pump(300);
    Require(!IsIconic(fixture), "activation restores minimized fixture");
    std::cout << "Foreground activation accepted: " << (activated ? "yes" : "no (Windows lock)") << '\n';
    events.Acknowledge();
    notifications = 0;
    Require(dock::RequestCloseAppWindows(merged[0]), "request graceful close for grouped app windows");
    Require(WaitForSingleObject(process, 5000) == WAIT_OBJECT_0, "grouped fixture windows close gracefully");
    Pump(300);
    Require(notifications > 0, "close hook notification");
    windows = dock::EnumerateAppWindows();
    Require(std::none_of(windows.begin(), windows.end(), [&](const dock::AppWindow& window) {
        return window.processId == pid;
    }), "closed fixture removed");
    events.Stop();
    DestroyWindow(receiver);
    entry.target = (root / L"missing-application.exe").wstring();
    Require(!dock::LaunchApplication(nullptr, entry, error) && error != ERROR_SUCCESS, "launch failure has error without Shell UI");
    std::filesystem::remove(linkPath);
    std::filesystem::remove(cwdMarker);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--fixture") return Fixture(argv[2]);
    if (argc == 3 && std::wstring_view(argv[1]) == L"--drag-fixture") return Fixture(argv[2], true);
    if (argc == 7 && std::wstring_view(argv[1]) == L"--fullscreen-fixture") {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const RECT bounds{wcstol(argv[3], nullptr, 10), wcstol(argv[4], nullptr, 10),
            wcstol(argv[5], nullptr, 10), wcstol(argv[6], nullptr, 10)};
        return Fixture(argv[2], false, &bounds);
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    int result = 0;
    try {
        wchar_t self[32768]{};
        GetModuleFileNameW(nullptr, self, static_cast<DWORD>(std::size(self)));
        const auto root = std::filesystem::path(self).parent_path() /
            (L"application-tests-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::create_directories(root);
        ProfileStoreTests(root);
        ModelTests(root);
        wchar_t local[32768]{};
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)))) {
            const auto profileTest = std::filesystem::path(local) / L"WinDock" / root.filename();
            std::filesystem::create_directories(profileTest);
            ModelTests(profileTest);
            std::filesystem::remove(profileTest);
        }
        InstalledApplicationTests(root, self);
        IntegrationTests(root, self);
        std::filesystem::remove(root);
        std::cout << checks << " application checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << "Check " << checks << " failed: " << error.what() << '\n';
        result = 1;
    }
    CoUninitialize();
    return result;
}
