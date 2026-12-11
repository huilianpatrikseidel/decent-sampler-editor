#include "AudioEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

inline float linearToDb(float lin) noexcept {
    if (lin <= 1e-5f) return guik::AtomicMeterData::kFloorDb;
    const float db = 20.0f * std::log10(lin);
    return std::max(guik::AtomicMeterData::kFloorDb, db);
}

} // namespace

AudioEngine::AudioEngine()
    : m_masterMeterL(std::make_shared<guik::AtomicMeterData>()),
      m_masterMeterR(std::make_shared<guik::AtomicMeterData>()),
      m_noteActivity(std::make_shared<guik::AtomicNoteActivity>()),
      m_scopeMailbox(std::make_shared<guik::LatestFrameMailbox<guik::ScopeFrame<>>>()) {
    m_channelMeters.reserve(MAX_CHANNELS);
    for (int i = 0; i < MAX_CHANNELS; ++i) {
        m_channelMeters.push_back(std::make_shared<guik::AtomicMeterData>());
    }
    ensurePreallocatedBuffers(DEFAULT_MAX_BLOCK_FRAMES);
}

AudioEngine::~AudioEngine() {
    stop();
    if (m_isInitialized) {
        releaseAllVoiceSources();
        ma_device_uninit(&m_device);
        ma_resource_manager_uninit(&m_resourceManager);
        m_isInitialized = false;
    }

    if (auto* fx = m_activeVstEffects.exchange(nullptr, std::memory_order_acq_rel)) {
        delete fx;
    }
    if (auto* graph = m_activeMixGraph.exchange(nullptr, std::memory_order_acq_rel)) {
        delete graph;
    }

    // Device is guaranteed stopped — safe to reclaim every retired resource immediately.
    reclaimRetiredResources();
}

void AudioEngine::ensurePreallocatedBuffers(size_t maxFrames) {
    const size_t target = std::max<size_t>(maxFrames, DEFAULT_MAX_BLOCK_FRAMES);
    m_maxBlockFrames = static_cast<ma_uint32>(target);
    m_dryL.assign(target, 0.0f);
    m_dryR.assign(target, 0.0f);
    m_vstOutL.assign(target, 0.0f);
    m_vstOutR.assign(target, 0.0f);
    m_chanL.assign(MAX_CHANNELS, std::vector<float>(target, 0.0f));
    m_chanR.assign(MAX_CHANNELS, std::vector<float>(target, 0.0f));
}

std::shared_ptr<guik::AtomicMeterData> AudioEngine::channelMeter(int channelIdx) const noexcept {
    if (channelIdx < 0 || channelIdx >= static_cast<int>(m_channelMeters.size())) {
        return nullptr;
    }
    return m_channelMeters[static_cast<size_t>(channelIdx)];
}

void AudioEngine::pushCommand(const AudioMessage& msg) {
    m_queue.enqueue(msg);
}

void* AudioEngine::prepareSampleSource(const char* filepath) {
    // Runs on the note-trigger thread (MIDI/UI), never the audio callback.
    reclaimRetiredResources();
    if (!m_isInitialized || !filepath || filepath[0] == '\0') {
        return nullptr;
    }

    auto* src = new ma_resource_manager_data_source();
    const ma_result res = ma_resource_manager_data_source_init(
        &m_resourceManager,
        filepath,
        MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_STREAM | MA_RESOURCE_MANAGER_DATA_SOURCE_FLAG_ASYNC,
        nullptr,
        src);
    if (res != MA_SUCCESS) {
        delete src;
        return nullptr;
    }
    return src;
}

void AudioEngine::disposePreparedSource(void* handle) {
    if (handle) {
        m_freeQueue.enqueue(static_cast<ma_resource_manager_data_source*>(handle));
    }
    drainFreeQueue();
}

void AudioEngine::drainFreeQueue() {
    ma_resource_manager_data_source* src = nullptr;
    while (m_freeQueue.try_dequeue(src)) {
        if (src) {
            ma_resource_manager_data_source_uninit(src);
            delete src;
        }
    }
}

void AudioEngine::releaseAllVoiceSources() {
    for (int i = 0; i < MAX_VOICES; ++i) {
        m_voices[i].releaseSource();
    }
    drainFreeQueue();
}

void AudioEngine::setMasterEffectsAsync(std::vector<Vst3Host*>* newEffects) {
    auto* oldEffects = m_activeVstEffects.exchange(newEffects, std::memory_order_acq_rel);
    if (oldEffects) {
        const uint64_t safeEpoch = m_audioEpoch.load(std::memory_order_acquire) + 2;
        std::lock_guard lock(m_retireMutex);
        m_retiredEffects.push_back({oldEffects, safeEpoch});
    }
    reclaimRetiredResources();
}

void AudioEngine::setMixGraphAsync(MixGraph* newGraph) {
    auto* oldGraph = m_activeMixGraph.exchange(newGraph, std::memory_order_acq_rel);
    if (oldGraph) {
        const uint64_t safeEpoch = m_audioEpoch.load(std::memory_order_acquire) + 2;
        std::lock_guard lock(m_retireMutex);
        m_retiredGraphs.push_back({oldGraph, safeEpoch});
    }
    reclaimRetiredResources();
}

void AudioEngine::retireSharedAfterAudioPass(std::shared_ptr<void> resource) {
    if (!resource) return;
    const uint64_t safeEpoch = m_audioEpoch.load(std::memory_order_acquire) + 2;
    {
        std::lock_guard lock(m_retireMutex);
        m_retiredShared.push_back({std::move(resource), safeEpoch});
    }
    reclaimRetiredResources();
}

void AudioEngine::reclaimRetiredResources() {
    drainFreeQueue();

    const bool running = m_isRunning.load(std::memory_order_acquire);
    const uint64_t currentEpoch = m_audioEpoch.load(std::memory_order_acquire);

    std::vector<std::vector<Vst3Host*>*> deadFx;
    std::vector<MixGraph*> deadGraphs;
    std::vector<std::shared_ptr<void>> deadShared;

    {
        std::lock_guard lock(m_retireMutex);

        auto fxIt = m_retiredEffects.begin();
        while (fxIt != m_retiredEffects.end()) {
            if (!running || currentEpoch >= fxIt->retireEpoch) {
                deadFx.push_back(fxIt->ptr);
                fxIt = m_retiredEffects.erase(fxIt);
            } else {
                ++fxIt;
            }
        }

        auto gIt = m_retiredGraphs.begin();
        while (gIt != m_retiredGraphs.end()) {
            if (!running || currentEpoch >= gIt->retireEpoch) {
                deadGraphs.push_back(gIt->ptr);
                gIt = m_retiredGraphs.erase(gIt);
            } else {
                ++gIt;
            }
        }

        auto sIt = m_retiredShared.begin();
        while (sIt != m_retiredShared.end()) {
            if (!running || currentEpoch >= sIt->retireEpoch) {
                deadShared.push_back(std::move(sIt->ptr));
                sIt = m_retiredShared.erase(sIt);
            } else {
                ++sIt;
            }
        }
    }

    // Destroy outside lock
    for (auto* p : deadFx) delete p;
    for (auto* g : deadGraphs) delete g;
    deadShared.clear();
}

size_t AudioEngine::pendingRetiredCount() const {
    std::lock_guard lock(m_retireMutex);
    return m_retiredEffects.size() + m_retiredGraphs.size() + m_retiredShared.size();
}

void AudioEngine::data_callback(ma_device* pDevice, void* pOutput, const void* /*pInput*/, ma_uint32 frameCount) {
    auto* engine = static_cast<AudioEngine*>(pDevice->pUserData);
    engine->processAudio(static_cast<float*>(pOutput), frameCount);
}

bool AudioEngine::initialize(std::string_view deviceId, int sampleRate, int bufferSize) {
    ma_resource_manager_config rmConfig = ma_resource_manager_config_init();
    rmConfig.decodedFormat     = ma_format_f32;
    rmConfig.decodedChannels   = 2;
    rmConfig.decodedSampleRate = static_cast<ma_uint32>(sampleRate);

    if (ma_resource_manager_init(&rmConfig, &m_resourceManager) != MA_SUCCESS) {
        return false;
    }

    ma_device_config config = ma_device_config_init(ma_device_type_playback);
    config.playback.format   = ma_format_f32;
    config.playback.channels = 2;
    config.sampleRate        = static_cast<ma_uint32>(sampleRate);
    config.dataCallback      = data_callback;
    config.pUserData         = this;
    if (bufferSize > 0) {
        config.periodSizeInFrames = static_cast<ma_uint32>(bufferSize);
    }

    ma_context context{};
    ma_device_id* pSelectedDeviceId = nullptr;
    ma_device_id selectedDeviceId{};
    bool contextInitialized = false;

    if (!deviceId.empty()) {
        if (ma_context_init(nullptr, 0, nullptr, &context) == MA_SUCCESS) {
            contextInitialized = true;
            ma_device_info* pPlaybackInfos = nullptr;
            ma_uint32 playbackCount = 0;
            ma_device_info* pCaptureInfos = nullptr;
            ma_uint32 captureCount = 0;
            if (ma_context_get_devices(&context, &pPlaybackInfos, &playbackCount, &pCaptureInfos, &captureCount) == MA_SUCCESS) {
                for (ma_uint32 i = 0; i < playbackCount; ++i) {
                    if (deviceId == pPlaybackInfos[i].name) {
                        selectedDeviceId = pPlaybackInfos[i].id;
                        pSelectedDeviceId = &selectedDeviceId;
                        break;
                    }
                }
            }
        }
    }

    config.playback.pDeviceID = pSelectedDeviceId;

    if (ma_device_init(nullptr, &config, &m_device) != MA_SUCCESS) {
        if (contextInitialized) ma_context_uninit(&context);
        ma_resource_manager_uninit(&m_resourceManager);
        return false;
    }

    m_currentDeviceName = std::string(m_device.playback.name);
    m_currentSampleRate = static_cast<int>(m_device.sampleRate);

    const double deviceRate = static_cast<double>(m_currentSampleRate);
    for (int i = 0; i < MAX_VOICES; ++i) {
        m_voices[i].setSampleRate(deviceRate);
    }
    m_lfo1.setSampleRate(static_cast<float>(deviceRate));
    m_lfo2.setSampleRate(static_cast<float>(deviceRate));

    if (contextInitialized) ma_context_uninit(&context);

    const size_t maxFrames = (bufferSize > 0)
        ? std::max<size_t>(static_cast<size_t>(bufferSize), DEFAULT_MAX_BLOCK_FRAMES)
        : DEFAULT_MAX_BLOCK_FRAMES;
    ensurePreallocatedBuffers(maxFrames);

    m_isInitialized = true;
    return true;
}

std::vector<AudioDeviceInfo> AudioEngine::enumerateDevices() {
    std::vector<AudioDeviceInfo> result;
    ma_context context{};
    if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS) {
        return result;
    }

    ma_device_info* pPlaybackInfos = nullptr;
    ma_uint32 playbackCount = 0;
    ma_device_info* pCaptureInfos = nullptr;
    ma_uint32 captureCount = 0;

    if (ma_context_get_devices(&context, &pPlaybackInfos, &playbackCount, &pCaptureInfos, &captureCount) == MA_SUCCESS) {
        result.reserve(playbackCount);
        for (ma_uint32 i = 0; i < playbackCount; ++i) {
            AudioDeviceInfo info;
            info.name = std::string(pPlaybackInfos[i].name);
            info.id = info.name;
            info.isDefault = pPlaybackInfos[i].isDefault != 0;
            result.push_back(std::move(info));
        }
    }

    ma_context_uninit(&context);
    return result;
}

bool AudioEngine::reinitialize(std::string_view deviceId, int sampleRate, int bufferSize) {
    const std::string oldDeviceName = m_currentDeviceName;
    const int oldSampleRate = m_currentSampleRate;

    stop();
    if (m_isInitialized) {
        releaseAllVoiceSources();
        ma_device_uninit(&m_device);
        ma_resource_manager_uninit(&m_resourceManager);
        m_isInitialized = false;
    }

    if (!initialize(deviceId, sampleRate, bufferSize)) {
        initialize(oldDeviceName, oldSampleRate, 0);
        start();
        return false;
    }

    start();
    return true;
}

void AudioEngine::start() {
    if (m_isInitialized) {
        m_isRunning.store(true, std::memory_order_release);
        if (ma_device_start(&m_device) != MA_SUCCESS) {
            m_isRunning.store(false, std::memory_order_release);
        }
    }
}

void AudioEngine::stop() {
    if (m_isInitialized) {
        ma_device_stop(&m_device);
    }
    m_isRunning.store(false, std::memory_order_release);
    if (m_masterMeterL) m_masterMeterL->silence();
    if (m_masterMeterR) m_masterMeterR->silence();
    if (m_noteActivity) m_noteActivity->clearAll();
    reclaimRetiredResources();
}

void AudioEngine::renderBlockForTest(float* outputBuffer, ma_uint32 frameCount) {
    processAudio(outputBuffer, frameCount);
}

void AudioEngine::processAudio(float* outputBuffer, ma_uint32 frameCount) {
    // 1. Drain lock-free command queue (zero heap alloc / zero locks)
    AudioMessage msg;
    while (m_queue.try_dequeue(msg)) {
        if (msg.type == AudioCommandType::PlayNote) {
            auto* prepared = static_cast<ma_resource_manager_data_source*>(msg.preparedSource);
            bool preparedAdopted = false;
            bool handledLegato = false;

            if (msg.isLegato && msg.groupId != 0) {
                for (int i = 0; i < MAX_VOICES; ++i) {
                    if (m_voices[i].isActive() && !m_voices[i].isReleasing() &&
                        m_voices[i].getGroupId() == msg.groupId) {
                        m_voices[i].setTargetNote(msg.note, msg.glideTime);
                        handledLegato = true;
                        break;
                    }
                }
            }

            if (!handledLegato) {
                for (int i = 0; i < MAX_VOICES; ++i) {
                    if (!m_voices[i].isActive() || m_voices[i].isReleasing()) {
                        ma_resource_manager_data_source* old = nullptr;
                        if (msg.isOscillator) {
                            old = m_voices[i].adopt(nullptr);
                            m_voices[i].trigger(msg, msg.note);
                        } else if (prepared) {
                            old = m_voices[i].adopt(prepared);
                            preparedAdopted = true;
                            m_voices[i].trigger(msg);
                        }
                        if (old) m_freeQueue.enqueue(old);
                        break;
                    }
                }
            }

            if (prepared && !preparedAdopted) {
                m_freeQueue.enqueue(prepared);
            }
            if (m_noteActivity && msg.note >= 0 && msg.note < 128) {
                m_noteActivity->setNote(static_cast<uint8_t>(msg.note), true);
            }
        } else if (msg.type == AudioCommandType::StopNote) {
            for (int i = 0; i < MAX_VOICES; ++i) {
                if (m_voices[i].isActive() && m_voices[i].getPlayingNote() == msg.note && !m_voices[i].isReleasing()) {
                    m_voices[i].release();
                }
            }
            if (m_noteActivity && msg.note >= 0 && msg.note < 128) {
                m_noteActivity->setNote(static_cast<uint8_t>(msg.note), false);
            }
        } else if (msg.type == AudioCommandType::SetMasterVolume) {
            m_audioState.masterVolume.store(msg.value, std::memory_order_relaxed);
        } else if (msg.type == AudioCommandType::SetLFO) {
            LfoOscillator* targetLfo = (msg.lfoIndex == 1) ? &m_lfo1 : &m_lfo2;
            targetLfo->setShape(static_cast<LfoShape>(msg.lfoShape));
            targetLfo->setFrequency(msg.lfoFreq);
            targetLfo->setAmount(msg.lfoAmount);
        } else if (msg.type == AudioCommandType::SetParameter || msg.type == AudioCommandType::RebuildGraph) {
            for (int i = 0; i < MAX_VOICES; ++i) {
                if (m_voices[i].isActive()) {
                    m_voices[i].updateParameters(msg);
                }
            }
        }
    }

    // 2. Process audio in guaranteed allocation-free sub-blocks <= m_maxBlockFrames (NO resize() EVER!)
    ma_uint32 offset = 0;
    while (offset < frameCount) {
        const ma_uint32 chunk = std::min<ma_uint32>(frameCount - offset, m_maxBlockFrames);
        processSubBlock(outputBuffer + static_cast<size_t>(offset) * 2u, chunk);
        offset += chunk;
    }

    // 3. Advance epoch so UI thread can deterministically reclaim retired graphs/VSTs
    m_audioEpoch.fetch_add(1, std::memory_order_release);
}

void AudioEngine::processSubBlock(float* outputBuffer, ma_uint32 frameCount) {
    const float modWheelTarget = m_audioState.modWheel.load(std::memory_order_relaxed);
    const float pitchBendTarget = m_audioState.pitchBend.load(std::memory_order_relaxed);
    const float aftertouchTarget = m_audioState.aftertouch.load(std::memory_order_relaxed);
    constexpr float kCtrlSmoothing = 0.005f;

    MixGraph* graph = m_activeMixGraph.load(std::memory_order_acquire);
    const int channelCount = graph
        ? std::min(static_cast<int>(graph->channels.size()), MAX_CHANNELS)
        : 0;

    for (int c = 0; c < channelCount; ++c) {
        std::fill_n(m_chanL[static_cast<size_t>(c)].data(), frameCount, 0.0f);
        std::fill_n(m_chanR[static_cast<size_t>(c)].data(), frameCount, 0.0f);
    }

    ModInputs mods{};

    for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
        m_smoothedModWheel += kCtrlSmoothing * (modWheelTarget - m_smoothedModWheel);
        m_smoothedPitchBend += kCtrlSmoothing * (pitchBendTarget - m_smoothedPitchBend);
        m_smoothedAftertouch += kCtrlSmoothing * (aftertouchTarget - m_smoothedAftertouch);

        mods.lfo1 = m_lfo1.process();
        mods.lfo2 = m_lfo2.process();
        mods.modWheel = m_smoothedModWheel;
        mods.pitchBend = m_smoothedPitchBend;
        mods.aftertouch = m_smoothedAftertouch;

        float masterL = 0.0f;
        float masterR = 0.0f;

        for (int i = 0; i < MAX_VOICES; ++i) {
            if (!m_voices[i].isActive()) continue;

            float vL = 0.0f, vR = 0.0f;
            m_voices[i].process(mods, vL, vR, &m_audioState);

            const int channel = m_voices[i].getChannelIndex();
            if (channel >= 0 && channel < channelCount) {
                m_chanL[static_cast<size_t>(channel)][frame] += vL;
                m_chanR[static_cast<size_t>(channel)][frame] += vR;
            } else {
                masterL += vL;
                masterR += vR;
            }
        }

        m_dryL[frame] = masterL;
        m_dryR[frame] = masterR;
    }

    for (int c = 0; c < channelCount; ++c) {
        const MixChannel& channel = graph->channels[static_cast<size_t>(c)];
        float* chL = m_chanL[static_cast<size_t>(c)].data();
        float* chR = m_chanR[static_cast<size_t>(c)].data();

        if (!channel.effects.empty()) {
            float* inputs[2] = { chL, chR };
            float* outputs[2] = { m_vstOutL.data(), m_vstOutR.data() };
            for (Vst3Host* host : channel.effects) {
                if (!host) continue;
                host->processAudio(inputs, 2, outputs, 2, static_cast<int>(frameCount));
                std::copy_n(outputs[0], frameCount, inputs[0]);
                std::copy_n(outputs[1], frameCount, inputs[1]);
            }
        }

        const float gain = channel.gain;
        const int dest = channel.destination;
        float* dstL = (dest >= 0 && dest < channelCount) ? m_chanL[static_cast<size_t>(dest)].data() : m_dryL.data();
        float* dstR = (dest >= 0 && dest < channelCount) ? m_chanR[static_cast<size_t>(dest)].data() : m_dryR.data();

        float chPeak = 0.0f;
        double chSumSq = 0.0;
        for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
            const float sL = chL[frame] * gain;
            const float sR = chR[frame] * gain;
            dstL[frame] += sL;
            dstR[frame] += sR;
            const float m = std::max(std::abs(sL), std::abs(sR));
            if (m > chPeak) chPeak = m;
            chSumSq += 0.5 * (static_cast<double>(sL) * sL + static_cast<double>(sR) * sR);
        }
        if (c < static_cast<int>(m_channelMeters.size()) && m_channelMeters[static_cast<size_t>(c)]) {
            const float rms = (frameCount > 0) ? static_cast<float>(std::sqrt(chSumSq / frameCount)) : 0.0f;
            m_channelMeters[static_cast<size_t>(c)]->publish(linearToDb(chPeak), linearToDb(rms), linearToDb(chPeak), chPeak >= 1.0f);
        }
    }

    const float masterVol = m_audioState.masterVolume.load(std::memory_order_relaxed);
    for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
        m_dryL[frame] *= masterVol;
        m_dryR[frame] *= masterVol;
    }

    const std::vector<Vst3Host*>* masterFx = nullptr;
    if (graph && !graph->masterEffects.empty()) {
        masterFx = &graph->masterEffects;
    } else if (auto* legacy = m_activeVstEffects.load(std::memory_order_acquire)) {
        if (!legacy->empty()) masterFx = legacy;
    }

    float* finalL = m_dryL.data();
    float* finalR = m_dryR.data();
    if (masterFx) {
        float* inputs[2] = { finalL, finalR };
        float* outputs[2] = { m_vstOutL.data(), m_vstOutR.data() };
        for (Vst3Host* host : *masterFx) {
            if (!host) continue;
            host->processAudio(inputs, 2, outputs, 2, static_cast<int>(frameCount));
            std::copy_n(outputs[0], frameCount, inputs[0]);
            std::copy_n(outputs[1], frameCount, inputs[1]);
        }
    }

    float peakL = 0.0f, peakR = 0.0f;
    double sumSqL = 0.0, sumSqR = 0.0;
    bool clipL = false, clipR = false;

    for (ma_uint32 frame = 0; frame < frameCount; ++frame) {
        float outL = finalL[frame];
        float outR = finalR[frame];
        if (std::abs(outL) >= 1.0f) clipL = true;
        if (std::abs(outR) >= 1.0f) clipR = true;
        outL = std::clamp(outL, -1.0f, 1.0f);
        outR = std::clamp(outR, -1.0f, 1.0f);

        outputBuffer[frame * 2u]      = outL;
        outputBuffer[frame * 2u + 1u] = outR;

        peakL = std::max(peakL, std::abs(outL));
        peakR = std::max(peakR, std::abs(outR));
        sumSqL += static_cast<double>(outL) * outL;
        sumSqR += static_cast<double>(outR) * outR;
    }

    // Publish lock-free master telemetry & oscilloscope snapshot
    if (frameCount > 0) {
        const float rmsL = static_cast<float>(std::sqrt(sumSqL / frameCount));
        const float rmsR = static_cast<float>(std::sqrt(sumSqR / frameCount));
        if (m_masterMeterL) m_masterMeterL->publish(linearToDb(peakL), linearToDb(rmsL), linearToDb(peakL), clipL);
        if (m_masterMeterR) m_masterMeterR->publish(linearToDb(peakR), linearToDb(rmsR), linearToDb(peakR), clipR);

        if (m_scopeMailbox) {
            auto& scope = m_scopeMailbox->writeBuffer();
            const uint32_t copyN = std::min<uint32_t>(frameCount, static_cast<uint32_t>(scope.left.size()));
            scope.sample_count = copyN;
            double dot = 0.0;
            for (uint32_t i = 0; i < copyN; ++i) {
                const float l = outputBuffer[i * 2u];
                const float r = outputBuffer[i * 2u + 1u];
                scope.left[i] = l;
                scope.right[i] = r;
                dot += static_cast<double>(l) * r;
            }
            const double denom = std::sqrt(sumSqL * sumSqR);
            scope.phase_correlation = (denom > 1e-9) ? static_cast<float>(std::clamp(dot / denom, -1.0, 1.0)) : 0.0f;
            m_scopeMailbox->publish();
        }
    }
}
