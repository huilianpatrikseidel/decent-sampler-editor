#pragma once

#include <RtMidi.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "AudioEngineExport.h"

struct MidiDeviceConfig {
    int portIndex = 0;
};

namespace ds::audio {
class PipeWireMidiBackend;
}

class AUDIOENGINE_EXPORT MidiEngine {
public:
    using MidiCallbackFn = std::function<void(unsigned char, unsigned char, unsigned char)>;

    MidiEngine();
    ~MidiEngine();

    MidiEngine(const MidiEngine&) = delete;
    MidiEngine& operator=(const MidiEngine&) = delete;

    bool initialize(int portIndex = 0);
    void stop();

    /// Lock-free swap with deferred retirement so an active RT MIDI callback never sees a freed target.
    void setCallback(MidiCallbackFn callback);

    /// Reclaims any retired callbacks once no MIDI thread is actively invoking them.
    void reclaimRetiredCallbacks();

    std::vector<std::string> enumeratePorts() const;
    std::vector<std::string> activeBackends() const;
    bool switchPort(int portIndex);
    int currentPort() const noexcept { return m_currentPort; }
    std::string currentPortName() const;

private:
    struct RetiredCallback {
        MidiCallbackFn* fn{nullptr};
        uint64_t retireEpoch{0};
    };

    struct RtMidiBackend {
        RtMidi::Api api{RtMidi::UNSPECIFIED};
        std::string label;
        std::unique_ptr<RtMidiIn> client;
    };

    struct PortEntry {
        enum class Kind {
            PipeWire = 0,
            RtMidi = 1,
        };
        Kind kind{Kind::RtMidi};
        size_t rtBackendIdx{0};
        unsigned int rtPortIdx{0};
        uint32_t pwNodeId{0};
        uint32_t pwPortId{0};
        std::string displayName;
    };

    std::vector<PortEntry> buildCatalogLocked() const;
    bool openEntryLocked(int portIndex, const PortEntry& entry);
    void stopLocked();
    bool hasOpenPortLocked() const noexcept;
    void dispatchMidiBytes(const uint8_t* data, size_t size) noexcept;

    std::vector<RtMidiBackend> m_rtBackends;
    std::unique_ptr<ds::audio::PipeWireMidiBackend> m_pipewire;

    std::atomic<MidiCallbackFn*> m_callback{nullptr};
    std::atomic<uint32_t> m_inCallback{0};
    std::atomic<uint64_t> m_callbackEpoch{0};

    // Guarded ONLY on UI/control threads (NEVER touched inside RT MIDI callbacks!)
    mutable std::mutex m_portMutex;
    std::mutex m_retireMutex;
    std::vector<RetiredCallback> m_retiredCallbacks;

    int m_activeRtBackend{-1};
    bool m_pipewirePortOpen{false};
    int m_currentPort = -1;
    std::string m_currentPortName;

    static void rtMidiCallback(double timeStamp, std::vector<unsigned char>* message, void* userData);
    static void pipeWireMidiCallback(const uint8_t* data, size_t size, void* userData);
};
