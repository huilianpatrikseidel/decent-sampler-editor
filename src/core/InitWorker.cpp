#include "InitWorker.h"

#include "ApplicationController.h"

InitWorker::InitWorker(ApplicationController* controller) : m_controller(controller) {}

bool InitWorker::run(std::function<void(int, const std::string&)> onProgress,
                     std::function<bool()> externalCancel) {
    if (!m_controller) return false;
    auto checkCancel = [this, &externalCancel]() {
        return m_cancelled.load(std::memory_order_acquire) || (externalCancel && externalCancel());
    };

    if (onProgress) onProgress(0, "Starting initialization...");
    const bool ok = m_controller->initializeSubsystems(std::move(onProgress), checkCancel);
    if (checkCancel()) return false;
    return ok;
}
