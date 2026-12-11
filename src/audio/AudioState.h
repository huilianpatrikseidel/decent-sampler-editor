#pragma once

#include <atomic>
#include <cstdint>

// Lock-free shared state for continuous parameters (100% RT-safe, zero Qt).
struct NodeParamBlock {
    std::atomic<bool> active{false};
    uint64_t nodeId{0}; // ds::Uuid::fastId()

    std::atomic<float> volume{1.0f};
    std::atomic<float> pan{0.0f};
    std::atomic<float> cutoff{20000.0f};
    std::atomic<float> resonance{0.1f};
    std::atomic<float> oscDamping{0.0f};
    std::atomic<float> pitchOffset{0.0f};
};

class GlobalAudioState {
public:
    static constexpr int MAX_NODES = 256;

    std::atomic<float> masterVolume{1.0f};

    // Live MIDI controllers: written by the MIDI thread, read by the audio thread.
    // Stored already normalised so the mod matrix can consume them directly.
    std::atomic<float> modWheel{0.0f};    // CC 1, 0..1
    std::atomic<float> pitchBend{0.0f};   // -1..1, 0 = centred
    std::atomic<float> aftertouch{0.0f};  // channel/poly pressure, 0..1

    NodeParamBlock nodeParams[MAX_NODES];

    int getOrAllocateBlock(uint64_t id) noexcept {
        if (id == 0) return -1;

        for (int i = 0; i < MAX_NODES; ++i) {
            if (nodeParams[i].active.load(std::memory_order_acquire) && nodeParams[i].nodeId == id) {
                return i;
            }
        }
        // Allocate new (UI thread only)
        for (int i = 0; i < MAX_NODES; ++i) {
            bool expected = false;
            if (nodeParams[i].active.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                nodeParams[i].nodeId = id;
                return i;
            }
        }
        return -1;
    }

    void freeBlock(uint64_t id) noexcept {
        if (id == 0) return;
        for (int i = 0; i < MAX_NODES; ++i) {
            if (nodeParams[i].active.load(std::memory_order_acquire) && nodeParams[i].nodeId == id) {
                nodeParams[i].nodeId = 0;
                nodeParams[i].active.store(false, std::memory_order_release);
                return;
            }
        }
    }
};
