#include "app.hpp"

#include <windows.h>
#include <fstream>
#include <stdexcept>
#include <string_view>

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    if (dock::UpdatesEnabled() && std::wstring_view(commandLine).starts_with(L"--veloapp-")) {
        dock::InitializeUpdates(false);
        return 0;
    }
    dock::Options options;
    HANDLE mutex = nullptr;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized)) {
        MessageBoxW(nullptr, L"COM initialization failed.", L"Nuvio", MB_OK | MB_ICONERROR);
        return 1;
    }
    int result = 1;
    try {
        dock::ParseOptions(options);
        if (!options.smokeTest) {
            mutex = CreateMutexW(nullptr, FALSE, L"Local\\WinDock.VisualPrototype.SingleInstance");
            const DWORD error = GetLastError();
            if (!mutex) throw std::runtime_error("Cannot create instance mutex");
            if (error == ERROR_ALREADY_EXISTS) {
                HWND existing = nullptr;
                for (int attempt = 0; attempt < 30 && !existing; ++attempt) {
                    existing = FindWindowW(L"WinDock.VisualPrototype", nullptr);
                    if (!existing) Sleep(100);
                }
                bool activated = false;
                if (existing) {
                    DWORD process = 0;
                    GetWindowThreadProcessId(existing, &process);
                    if (process) AllowSetForegroundWindow(process);
                    activated = PostMessageW(existing, dock::activateSettingsMessage, 0, 0) != FALSE;
                }
                if (!activated) {
                    MessageBoxW(nullptr, L"Nuvio or an earlier WinDock version is already running. Right-click its Dock to quit.",
                        L"Nuvio", MB_OK | MB_ICONINFORMATION);
                }
                CloseHandle(mutex);
                CoUninitialize();
                return 0;
            }
        }
        if (!options.smokeTest && options.profileDirectory.empty()) dock::InitializeUpdates(true);
        dock::App app(options);
        result = app.Run(instance);
    } catch (const std::exception& error) {
        OutputDebugStringA(error.what());
        if (options.smokeTest) {
            if (!options.report.empty()) {
                auto path = options.report;
                path += L".error.txt";
                if (path.has_parent_path()) {
                    std::error_code ignored;
                    std::filesystem::create_directories(path.parent_path(), ignored);
                }
                std::ofstream(path) << error.what() << '\n';
            }
        } else {
            MessageBoxA(nullptr, error.what(), "Nuvio - Error", MB_OK | MB_ICONERROR);
        }
    }
    if (mutex) CloseHandle(mutex);
    CoUninitialize();
    return result;
}
