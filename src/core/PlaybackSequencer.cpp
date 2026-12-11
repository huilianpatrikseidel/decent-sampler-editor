#include "PlaybackSequencer.h"

#include <algorithm>
#include <chrono>

PlaybackSequencer::PlaybackSequencer(AudioEngine* audioEngine, ds::IUiDispatcher* dispatcher)
    : m_audioEngine(audioEngine), m_dispatcher(dispatcher) {}

PlaybackSequencer::~PlaybackSequencer() {
    stop();
}

void PlaybackSequencer::setTargetGroup(const ds::Uuid& groupId) {
    std::lock_guard lock(m_mutex);
    m_targetGroupId = groupId;
}

void PlaybackSequencer::setSequenceAndRate(const std::vector<SequenceStep>& steps, double bpm, double rateMultiplier) {
    std::lock_guard lock(m_mutex);
    m_steps = steps;
    m_bpm = std::clamp(bpm, 20.0, 300.0);
    m_rateMultiplier = std::clamp(rateMultiplier, 0.0625, 16.0);
}

void PlaybackSequencer::play() {
    {
        std::lock_guard lock(m_mutex);
        if (m_steps.empty() || m_targetGroupId.isNull() || !m_audioEngine) return;
    }

    stop();
    m_stopRequested.store(false, std::memory_order_release);
    m_playing.store(true, std::memory_order_release);
    m_worker = std::thread(&PlaybackSequencer::workerLoop, this);
}

void PlaybackSequencer::stop() {
    m_stopRequested.store(true, std::memory_order_release);
    if (m_worker.joinable()) {
        m_worker.join();
    }
    const bool wasPlaying = m_playing.exchange(false, std::memory_order_acq_rel);
    if (wasPlaying) {
        postStepChanged(-1);
    }
}

void PlaybackSequencer::postStepChanged(int stepIdx) {
    if (m_dispatcher) {
        m_dispatcher->post([this, stepIdx]() { onStepChanged.emit(stepIdx); });
    } else {
        onStepChanged.emit(stepIdx);
    }
}

void PlaybackSequencer::workerLoop() {
    int currentStep = 0;

    while (!m_stopRequested.load(std::memory_order_acquire)) {
        SequenceStep step{};
        ds::Uuid targetGroup;
        double bpm = 120.0;
        double rate = 1.0;

        {
            std::lock_guard lock(m_mutex);
            if (m_steps.empty()) break;
            if (currentStep >= static_cast<int>(m_steps.size())) currentStep = 0;
            step = m_steps[static_cast<size_t>(currentStep)];
            targetGroup = m_targetGroupId;
            bpm = m_bpm;
            rate = m_rateMultiplier;
        }

        postStepChanged(currentStep);

        AudioMessage playMsg{};
        playMsg.type = AudioCommandType::PlayNote;
        playMsg.note = step.note;
        playMsg.velocity = std::clamp(static_cast<int>(step.velocity * 127.0), 1, 127);
        playMsg.groupId = targetGroup.fastId();
        playMsg.isOscillator = true;
        m_audioEngine->pushCommand(playMsg);

        const int intervalMs = std::max(10, static_cast<int>((60000.0 / bpm) * rate));
        const int noteDurMs = std::clamp(static_cast<int>(intervalMs * step.length), 5, intervalMs);
        const auto stepStart = std::chrono::steady_clock::now();
        const auto noteOffTime = stepStart + std::chrono::milliseconds(noteDurMs);
        const auto nextStepTime = stepStart + std::chrono::milliseconds(intervalMs);

        bool noteStopped = false;
        while (!m_stopRequested.load(std::memory_order_acquire)) {
            const auto now = std::chrono::steady_clock::now();
            if (!noteStopped && now >= noteOffTime) {
                AudioMessage stopMsg{};
                stopMsg.type = AudioCommandType::StopNote;
                stopMsg.note = step.note;
                stopMsg.groupId = targetGroup.fastId();
                m_audioEngine->pushCommand(stopMsg);
                noteStopped = true;
            }
            if (now >= nextStepTime) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }

        if (!noteStopped) {
            AudioMessage stopMsg{};
            stopMsg.type = AudioCommandType::StopNote;
            stopMsg.note = step.note;
            stopMsg.groupId = targetGroup.fastId();
            m_audioEngine->pushCommand(stopMsg);
        }

        ++currentStep;
    }

    m_playing.store(false, std::memory_order_release);
}
