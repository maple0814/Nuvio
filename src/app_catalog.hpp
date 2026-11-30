#pragma once

#include "quick_search_model.hpp"
#include <memory>
#include <mutex>
#include <thread>

namespace dock {
class AppCatalog {
public:
    ~AppCatalog();
    void Start(HWND receiver, UINT message, const std::filesystem::path& cache,
        std::vector<LaunchEntry> extra, std::filesystem::path directory = {});
    void Stop();
    void Refresh();
    std::shared_ptr<const std::vector<SearchApplication>> Snapshot(bool& failed);
private:
    struct State;
    std::shared_ptr<State> state_;
    std::jthread worker_;
};
} // namespace dock
