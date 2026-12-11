#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace ds {

using ConnectionId = uint64_t;

/// Re-entrancy-safe, self-destruction-safe C++20 Signal (zero Qt / zero heap alloc on empty emit).
template <typename... Args>
class Signal {
public:
    using Slot = std::function<void(Args...)>;

    Signal() : alive_(std::make_shared<std::atomic<bool>>(true)) {}

    ~Signal() {
        if (alive_) alive_->store(false, std::memory_order_release);
    }

    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;

    Signal(Signal&& other) noexcept
        : next_id_(other.next_id_),
          slots_(std::move(other.slots_)),
          alive_(std::make_shared<std::atomic<bool>>(true)) {
        if (other.alive_) other.alive_->store(false, std::memory_order_release);
        other.alive_ = std::make_shared<std::atomic<bool>>(true);
    }

    Signal& operator=(Signal&& other) noexcept {
        if (this != &other) {
            if (alive_) alive_->store(false, std::memory_order_release);
            if (other.alive_) other.alive_->store(false, std::memory_order_release);
            next_id_ = other.next_id_;
            slots_ = std::move(other.slots_);
            alive_ = std::make_shared<std::atomic<bool>>(true);
            other.alive_ = std::make_shared<std::atomic<bool>>(true);
        }
        return *this;
    }

    ConnectionId connect(Slot slot) {
        const ConnectionId id = ++next_id_;
        slots_.push_back({id, std::move(slot), true});
        return id;
    }

    void disconnect(ConnectionId id) {
        for (auto& entry : slots_) {
            if (entry.id == id) {
                entry.active = false;
                break;
            }
        }
        if (emitting_depth_ == 0) {
            compact();
        }
    }

    void disconnectAll() {
        for (auto& entry : slots_) {
            entry.active = false;
        }
        if (emitting_depth_ == 0) {
            slots_.clear();
        }
    }

    void emit(Args... args) {
        if (slots_.empty()) return;
        const auto guard = alive_;
        ++emitting_depth_;

        std::vector<std::pair<ConnectionId, Slot>> snapshot;
        snapshot.reserve(slots_.size());
        for (const auto& entry : slots_) {
            if (entry.active && entry.slot) {
                snapshot.emplace_back(entry.id, entry.slot);
            }
        }

        for (auto& [id, fn] : snapshot) {
            if (!guard->load(std::memory_order_acquire)) {
                return;
            }
            if (isSlotActive(id)) {
                fn(args...);
            }
        }

        if (!guard->load(std::memory_order_acquire)) {
            return;
        }
        --emitting_depth_;
        if (emitting_depth_ == 0) {
            compact();
        }
    }

    [[nodiscard]] size_t slotCount() const noexcept {
        size_t n = 0;
        for (const auto& e : slots_) {
            if (e.active) ++n;
        }
        return n;
    }

private:
    struct Entry {
        ConnectionId id{0};
        Slot slot;
        bool active{true};
    };

    [[nodiscard]] bool isSlotActive(ConnectionId id) const noexcept {
        for (const auto& e : slots_) {
            if (e.id == id) return e.active;
        }
        return false;
    }

    void compact() {
        std::erase_if(slots_, [](const Entry& e) { return !e.active; });
    }

    ConnectionId next_id_{0};
    std::vector<Entry> slots_;
    int emitting_depth_{0};
    std::shared_ptr<std::atomic<bool>> alive_;
};

/// RAII handle that automatically disconnects a Signal slot on destruction.
class ScopedConnection {
public:
    ScopedConnection() = default;
    ScopedConnection(std::function<void()> disconnector)
        : disconnector_(std::move(disconnector)) {}

    ~ScopedConnection() { reset(); }

    ScopedConnection(const ScopedConnection&) = delete;
    ScopedConnection& operator=(const ScopedConnection&) = delete;

    ScopedConnection(ScopedConnection&& other) noexcept
        : disconnector_(std::move(other.disconnector_)) {
        other.disconnector_ = nullptr;
    }

    ScopedConnection& operator=(ScopedConnection&& other) noexcept {
        if (this != &other) {
            reset();
            disconnector_ = std::move(other.disconnector_);
            other.disconnector_ = nullptr;
        }
        return *this;
    }

    void reset() {
        if (disconnector_) {
            auto fn = std::move(disconnector_);
            disconnector_ = nullptr;
            fn();
        }
    }

private:
    std::function<void()> disconnector_;
};

template <typename... Args, typename Fn>
[[nodiscard]] ScopedConnection connectScoped(Signal<Args...>& sig, Fn&& fn) {
    const ConnectionId id = sig.connect(std::forward<Fn>(fn));
    return ScopedConnection([&sig, id]() { sig.disconnect(id); });
}

} // namespace ds
