#pragma once

#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

#include "audio/AudioEngine.h"
#include "common/Signal.h"
#include "common/UiDispatcher.h"
#include "common/Uuid.h"
#include "CoreLibExport.h"
#include "models/SequenceStructures.h"

class CORELIB_EXPORT PlaybackSequencer {
public:
    explicit PlaybackSequencer(AudioEngine* audioEngine, ds::IUiDispatcher* dispatcher = nullptr);
    ~PlaybackSequencer();

    PlaybackSequencer(const PlaybackSequencer&) = delete;
    PlaybackSequencer& operator=(const PlaybackSequencer&) = delete;

    void setDispatcher(ds::IUiDispatcher* dispatcher) noexcept { m_dispatcher = dispatcher; }
    void setTargetGroup(const ds::Uuid& groupId);
    void setSequenceAndRate(const std::vector<SequenceStep>& steps, double bpm, double rateMultiplier);

    void play();
    void stop();
    [[nodiscard]] bool isPlaying() const noexcept { return m_playing.load(std::memory_order_acquire); }

    ds::Signal<int> onStepChanged;

private:
    void workerLoop();
    void postStepChanged(int stepIdx);

    AudioEngine* m_audioEngine{nullptr};
    ds::IUiDispatcher* m_dispatcher{nullptr};

    mutable std::mutex m_mutex;
    ds::Uuid m_targetGroupId;
    std::vector<SequenceStep> m_steps;
    double m_bpm = 120.0;
    double m_rateMultiplier = 1.0;

    std::atomic<bool> m_playing{false};
    std::atomic<bool> m_stopRequested{false};
    std::thread m_worker;
};
