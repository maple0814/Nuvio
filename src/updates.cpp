#include "updates.hpp"
#include "version.h"

#include <winhttp.h>
#include <array>
#include <limits>
#include <optional>
#include <string_view>
#include <thread>

#if WINDOCK_HAS_UPDATER
#include <Velopack.hpp>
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

namespace {
using ReleaseVersion = std::array<unsigned, 3>;
using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;

constexpr std::optional<ReleaseVersion> ParseReleaseVersion(std::wstring_view text) noexcept {
    ReleaseVersion version{};
    for (std::size_t index = 0; index < version.size(); ++index) {
        const auto delimiter = text.find(L'.');
        const auto number = text.substr(0, delimiter);
        const bool last = index + 1 == version.size();
        if (number.empty() || (delimiter == text.npos) != last) return std::nullopt;
        auto& part = version[index];
        for (const auto character : number) {
            if (character < L'0' || character > L'9') return std::nullopt;
            const auto digit = static_cast<unsigned>(character - L'0');
            if (part > (std::numeric_limits<unsigned>::max() - digit) / 10) return std::nullopt;
            part = part * 10 + digit;
        }
        if (!last) text.remove_prefix(delimiter + 1);
    }
    return version;
}

UpdateStatus CheckPublicRelease() noexcept {
    const HttpHandle session(WinHttpOpen(L"Nuvio/" WINDOCK_VERSION_TEXT, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 5000, 5000, 10000, 10000)) return UpdateStatus::Failed;
    const HttpHandle connection(WinHttpConnect(session.get(), L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0), WinHttpCloseHandle);
    if (!connection) return UpdateStatus::Failed;
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"HEAD", WINDOCK_LATEST_RELEASE_PATH, nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE), WinHttpCloseHandle);
    DWORD disabledFeatures = WINHTTP_DISABLE_REDIRECTS;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabledFeatures, sizeof(disabledFeatures)) ||
        !WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) return UpdateStatus::Failed;

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX) ||
        statusCode < 300 || statusCode >= 400) return UpdateStatus::Failed;

    wchar_t location[256]{};
    DWORD length = sizeof(location);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, location, &length,
        WINHTTP_NO_HEADER_INDEX)) return UpdateStatus::Failed;
    constexpr std::wstring_view tagPrefix = WINDOCK_RELEASE_TAG_URL;
    const std::wstring_view target = location;
    if (!target.starts_with(tagPrefix)) return UpdateStatus::Failed;
    const auto latest = ParseReleaseVersion(target.substr(tagPrefix.size()));
    constexpr auto current = ParseReleaseVersion(WINDOCK_VERSION_TEXT).value();
    if (!latest) return UpdateStatus::Failed;
    return *latest > current ? UpdateStatus::Available : UpdateStatus::Current;
}

#if WINDOCK_HAS_UPDATER
UpdateStatus DownloadUpdate() noexcept {
    std::optional<Velopack::UpdateManager> manager;
    try {
        manager.emplace(std::make_unique<Velopack::HttpSource>(WINDOCK_UPDATE_URL));
    } catch (...) {
        return CheckPublicRelease();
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
#endif
} // namespace

std::shared_ptr<std::atomic<UpdateStatus>> CheckForUpdates(HWND notifyWindow) {
    auto status = std::make_shared<std::atomic<UpdateStatus>>(UpdateStatus::Checking);
    std::thread([notifyWindow, status] {
#if WINDOCK_HAS_UPDATER
        status->store(DownloadUpdate());
#else
        status->store(CheckPublicRelease());
#endif
        PostMessageW(notifyWindow, updateCheckedMessage, 0, 0);
    }).detach();
    return status;
}
} // namespace dock
