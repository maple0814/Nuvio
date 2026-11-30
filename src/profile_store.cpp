#include "profile_store.hpp"

#include <windows.h>
#include <fstream>
#include <stdexcept>

namespace dock {
namespace {
void FlushFile(const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot open staged profile settings");
    const BOOL flushed = FlushFileBuffers(file);
    CloseHandle(file);
    if (!flushed) throw std::runtime_error("Cannot flush staged profile settings");
}
} // namespace

void SaveProfileSectionAtomic(const std::filesystem::path& path, const std::wstring& sectionName,
    const std::vector<std::pair<std::wstring, std::wstring>>& updates) {
    if (sectionName.empty() || updates.empty()) throw std::runtime_error("Invalid profile section update");
    for (const auto& [key, value] : updates) {
        if (key.empty() || key.find_first_of(L"=\r\n") != std::wstring::npos || value.size() > 30000 ||
            value.find_first_of(L"\r\n") != std::wstring::npos) {
            throw std::runtime_error("Profile setting is invalid or too long");
        }
    }

    std::filesystem::create_directories(path.parent_path());
    auto temporary = path;
    temporary += L".tmp";
    DeleteFileW(temporary.c_str());
    if (!CopyFileW(path.c_str(), temporary.c_str(), FALSE)) {
        const DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND) {
            throw std::runtime_error("Cannot stage profile settings");
        }
        const unsigned char bom[]{0xff, 0xfe};
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bom), sizeof(bom));
        if (!out) throw std::runtime_error("Cannot create staged profile settings");
    }
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { DeleteFileW(path.c_str()); }
    } cleanup{temporary};

    for (const auto& [key, value] : updates) {
        const auto quoted = L"\"" + value + L"\"";
        if (!WritePrivateProfileStringW(sectionName.c_str(), key.c_str(), quoted.c_str(), temporary.c_str())) {
            throw std::runtime_error("Cannot write staged profile setting");
        }
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporary.c_str());
    FlushFile(temporary);
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        throw std::runtime_error("Cannot commit profile settings");
    }
}
} // namespace dock
