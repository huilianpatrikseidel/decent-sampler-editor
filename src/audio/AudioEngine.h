#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <concurrentqueue.h>
#include <guik/realtime_sync/atomic_meter_data.hpp>
#include <guik/realtime_sync/latest_frame_mailbox.hpp>

#include "thirdparty/miniaudio/miniaudio.h"
#include "AudioEngineExport.h"
#include "AudioMessage.h"
#include "AudioState.h"
#include "Vst3Host.h"
#include "dsp/LfoOscillator.h"
#include "dsp/VoiceProcessor.h"

// One mixer channel as the audio thread sees it. Built on the UI thread and published
// whole, so the callback never walks the project model.
struct MixChannel {
    std::vector<Vst3Host*> effects; // insert chain, in order
    float gain = 1.0f;              // linear; groups already applied theirs per voice
    int destination = -1;           // index of the channel this feeds, or -1 for master
};

// Channels in processing order: every channel appears before the one it feeds, so the
// callback can render the vector front to back in a single pass.
struct MixGraph {
    std::vector<MixChannel> channels;
    std::vector<Vst3Host*> masterEffects;
};

struct AudioDeviceInfo {
    std::string id;
    std::string name;
    bool isDefault = false;
};

class AUDIOENGINE_EXPORT AudioEngine {
public:
    static constexpr int MAX_CHANNELS = 64;
    static constexpr int MAX_VOICES = 32;
    static constexpr ma_uint32 DEFAULT_MAX_BLOCK_FRAMES = 8192;

    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool initialize(std::string_view deviceId = {}, int sampleRate = 44100, int bufferSize = 0);
    void start();
    void stop();

    void pushCommand(const AudioMessage& msg);

    // Open a streaming data source for a sample on the CALLING (non-audio) thread and
    // return an opaque handle to embed in AudioMessage::preparedSource. Returns nullptr
    // on failure. The audio callback never opens files or allocates — it only adopts.
    void* prepareSampleSource(const char* filepath);

    // Dispose a handle from prepareSampleSource that was NOT handed to a PlayNote
    // message (mutually exclusive with playing it). Safe on any non-audio thread.
    void disposePreparedSource(void* handle);

    /// Publishes master FX chain atomically; retires previous vector deterministically via audio epoch.
    void setMasterEffectsAsync(std::vector<Vst3Host*>* newEffects);

    /// Publishes mixer graph atomically; retires previous graph deterministically via audio epoch.
    void setMixGraphAsync(MixGraph* newGraph);

    /// Keeps an arbitrary shared resource (e.g. replaced Vst3Host maps) alive until at least
    /// two audio callbacks have completed after the current epoch (zero detached sleep threads!).
    void retireSharedAfterAudioPass(std::shared_ptr<void> resource);

    /// Reclaims retired graphs, FX vectors, shared VST hosts, and finished audio data sources.
    /// Safe to call periodically from the UI thread (and invoked automatically on graph swaps/shutdown).
    void reclaimRetiredResources();

    [[nodiscard]] GlobalAudioState* getAudioState() noexcept { return &m_audioState; }

    // --- Lock-Free UI Telemetry (guik::realtime_sync — zero locks, zero alloc in RT path) ---
    [[nodiscard]] std::shared_ptr<guik::AtomicMeterData> masterMeterL() const noexcept { return m_masterMeterL; }
    [[nodiscard]] std::shared_ptr<guik::AtomicMeterData> masterMeterR() const noexcept { return m_masterMeterR; }
    [[nodiscard]] std::shared_ptr<guik::AtomicMeterData> channelMeter(int channelIdx) const noexcept;
    [[nodiscard]] std::shared_ptr<guik::AtomicNoteActivity> noteActivity() const noexcept { return m_noteActivity; }
    [[nodiscard]] std::shared_ptr<guik::LatestFrameMailbox<guik::ScopeFrame<>>> scopeMailbox() const noexcept { return m_scopeMailbox; }

    [[nodiscard]] uint64_t audioEpoch() const noexcept { return m_audioEpoch.load(std::memory_order_acquire); }
    [[nodiscard]] bool isRunning() const noexcept { return m_isRunning.load(std::memory_order_acquire); }
    [[nodiscard]] size_t pendingRetiredCount() const;

    static std::vector<AudioDeviceInfo> enumerateDevices();
    bool reinitialize(std::string_view deviceId, int sampleRate, int bufferSize);
    [[nodiscard]] const std::string& currentDeviceName() const noexcept { return m_currentDeviceName; }
    [[nodiscard]] int currentSampleRate() const noexcept { return m_currentSampleRate; }

    /// Deterministic offline/test render entrypoint (exercises exact same RT callback path).
    void renderBlockForTest(float* outputBuffer, ma_uint32 frameCount);

private:
    struct RetiredEffects {
        std::vector<Vst3Host*>* ptr{nullptr};
        uint64_t retireEpoch{0};
    };
    struct RetiredGraph {
        MixGraph* ptr{nullptr};
        uint64_t retireEpoch{0};
    };
    struct RetiredShared {
        std::shared_ptr<void> ptr;
        uint64_t retireEpoch{0};
    };

    static void data_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
    void processAudio(float* outputBuffer, ma_uint32 frameCount);
    void processSubBlock(float* outputBuffer, ma_uint32 frameCount);
    void ensurePreallocatedBuffers(size_t maxFrames);

    void drainFreeQueue();
    void releaseAllVoiceSources();

    ma_device m_device{};
    ma_resource_manager m_resourceManager{};
    bool m_isInitialized = false;
    std::atomic<bool> m_isRunning{false};
    std::atomic<uint64_t> m_audioEpoch{0};

    moodycamel::ConcurrentQueue<AudioMessage> m_queue;
    GlobalAudioState m_audioState;

    VoiceProcessor m_voices[MAX_VOICES];
    LfoOscillator m_lfo1;
    LfoOscillator m_lfo2;

    float m_smoothedModWheel = 0.0f;
    float m_smoothedPitchBend = 0.0f;
    float m_smoothedAftertouch = 0.0f;

    moodycamel::ConcurrentQueue<ma_resource_manager_data_source*> m_freeQueue;

    std::atomic<std::vector<Vst3Host*>*> m_activeVstEffects{nullptr};
    std::atomic<MixGraph*> m_activeMixGraph{nullptr};

    // Guarded ONLY on UI/control threads (NEVER touched inside audio callback!)
    mutable std::mutex m_retireMutex;
    std::vector<RetiredEffects> m_retiredEffects;
    std::vector<RetiredGraph> m_retiredGraphs;
    std::vector<RetiredShared> m_retiredShared;

    std::string m_currentDeviceName;
    int m_currentSampleRate = 44100;
    ma_uint32 m_maxBlockFrames = DEFAULT_MAX_BLOCK_FRAMES;

    std::vector<float> m_dryL;
    std::vector<float> m_dryR;
    std::vector<std::vector<float>> m_chanL;
    std::vector<std::vector<float>> m_chanR;
    std::vector<float> m_vstOutL;
    std::vector<float> m_vstOutR;

    // Lock-free telemetry published from RT thread, consumed by guik UI widgets
    std::shared_ptr<guik::AtomicMeterData> m_masterMeterL;
    std::shared_ptr<guik::AtomicMeterData> m_masterMeterR;
    std::vector<std::shared_ptr<guik::AtomicMeterData>> m_channelMeters;
    std::shared_ptr<guik::AtomicNoteActivity> m_noteActivity;
    std::shared_ptr<guik::LatestFrameMailbox<guik::ScopeFrame<>>> m_scopeMailbox;
};
