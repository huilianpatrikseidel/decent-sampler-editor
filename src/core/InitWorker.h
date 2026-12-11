#pragma once

#include <atomic>
#include <functional>
#include <string>

#include "CoreLibExport.h"

class ApplicationController;

/// Pure C++20 initialization helper invoked by guik::AppWindowShell::bootAsync().
class CORELIB_EXPORT InitWorker {
public:
    explicit InitWorker(ApplicationController* controller);

    bool run(std::function<void(int, const std::string&)> onProgress = nullptr,
             std::function<bool()> externalCancel = nullptr);
    void cancel() noexcept { m_cancelled.store(true, std::memory_order_release); }
    [[nodiscard]] bool isCancelled() const noexcept { return m_cancelled.load(std::memory_order_acquire); }

private:
    ApplicationController* m_controller{nullptr};
    std::atomic<bool> m_cancelled{false};
};
