#include "updates.hpp"
#include "version.h"

#if WINDOCK_HAS_UPDATER
#include <optional>
#include <Velopack.hpp>
#include <thread>
#endif

namespace dock {
void InitializeUpdates(bool applyPending) noexcept {
#if WINDOCK_HAS_UPDATER
    try {
        Velopack::VelopackApp::Build().SetAutoApplyOnStartup(applyPending).Run();
    } catch (...) {
        OutputDebugStringW(L"Nuvio could not initialize Velopack.\n");
    }
#else
    static_cast<void>(applyPending);
#endif
}

bool UpdatesEnabled() noexcept {
    return WINDOCK_HAS_UPDATER != 0;
}

#if WINDOCK_HAS_UPDATER
namespace {
UpdateStatus DownloadUpdate() noexcept {
    std::optional<Velopack::UpdateManager> manager;
    try {
        manager.emplace(std::make_unique<Velopack::GithubSource>(WINDOCK_UPDATE_URL));
    } catch (...) {
        return UpdateStatus::Unavailable;
    }
    try {
        if (manager->UpdatePendingRestart()) return UpdateStatus::Ready;
        if (const auto update = manager->CheckForUpdates()) {
            manager->DownloadUpdates(*update);
            return UpdateStatus::Ready;
        }
        return UpdateStatus::Current;
    } catch (const std::exception& error) {
        OutputDebugStringA(error.what());
        return UpdateStatus::Failed;
    } catch (...) {
        return UpdateStatus::Failed;
    }
}
} // namespace
#endif

std::shared_ptr<std::atomic<UpdateStatus>> CheckForUpdates(HWND notifyWindow) {
#if WINDOCK_HAS_UPDATER
    auto status = std::make_shared<std::atomic<UpdateStatus>>(UpdateStatus::Checking);
    std::thread([notifyWindow, status] {
        status->store(DownloadUpdate());
        PostMessageW(notifyWindow, updateCheckedMessage, 0, 0);
    }).detach();
    return status;
#else
    static_cast<void>(notifyWindow);
    return {};
#endif
}
} // namespace dock
