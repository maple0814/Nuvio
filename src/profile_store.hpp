#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace dock {
void SaveProfileSectionAtomic(const std::filesystem::path& path, const std::wstring& section,
    const std::vector<std::pair<std::wstring, std::wstring>>& updates);
} // namespace dock
