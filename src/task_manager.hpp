#pragma once

#include "localization.hpp"
#include <windows.h>
#include <memory>

namespace dock {
class TaskManager {
public:
    explicit TaskManager(Language language);
    ~TaskManager();
    TaskManager(const TaskManager&) = delete;
    TaskManager& operator=(const TaskManager&) = delete;
    void Show();
    void SetLanguage(Language language);
    bool PreTranslate(MSG& message);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace dock
