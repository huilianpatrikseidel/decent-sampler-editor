#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>

namespace ds {

/// Abstraction for marshaling worker-thread callbacks onto the UI (or test) thread.
/// Kept free of guik headers so CoreLib never depends on UI libraries.
class IUiDispatcher {
public:
    virtual ~IUiDispatcher() = default;
    virtual void post(std::function<void()> fn) = 0;
};

/// Deterministic manual dispatcher for headless Catch2 unit & integration tests.
class ManualUiDispatcher final : public IUiDispatcher {
public:
    void post(std::function<void()> fn) override {
        {
            std::lock_guard lock(m_mutex);
            m_queue.push_back(std::move(fn));
        }
        m_cv.notify_all();
    }

    size_t drain() {
        std::deque<std::function<void()>> batch;
        {
            std::lock_guard lock(m_mutex);
            batch.swap(m_queue);
        }
        for (auto& fn : batch) {
            if (fn) fn();
        }
        return batch.size();
    }

    template <typename Pred>
    bool waitUntil(Pred&& pred, int timeoutMs = 10000) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        for (;;) {
            drain();
            if (pred()) return true;
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) return false;
            std::unique_lock lock(m_mutex);
            m_cv.wait_until(lock, std::min(deadline, now + std::chrono::milliseconds(15)),
                            [this]() { return !m_queue.empty(); });
        }
    }

private:
    std::mutex m_mutex;
    std::condition_variable m_cv;
    std::deque<std::function<void()>> m_queue;
};

} // namespace ds
