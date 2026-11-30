#pragma once

#include <windows.h>
#include <cstdint>
#include <memory>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace dock {
struct FileSearchResult {
    std::wstring path;
};

enum class FileSearchStatus { Idle, Searching, Ready, Unavailable, Indexing, Timeout, Failed };
struct FileSearchSnapshot {
    std::uint64_t generation = 0;
    FileSearchStatus status = FileSearchStatus::Idle;
    std::vector<FileSearchResult> results;
};

// Everything 1.4+ official IPC, without a DLL or disk traversal fallback.
// One worker coalesces edits and publishes only the latest query's snapshot.
class EverythingProvider {
public:
    ~EverythingProvider();
    std::uint64_t Search(HWND receiver, UINT message, const std::wstring& query);
    void Stop();
    std::shared_ptr<const FileSearchSnapshot> Snapshot();
private:
    struct State;
    std::shared_ptr<State> state_;
    std::jthread worker_;
    std::uint64_t generation_ = 0;
};
} // namespace dock
