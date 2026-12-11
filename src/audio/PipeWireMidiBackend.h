#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ds::audio {

struct PipeWireMidiPortInfo {
    uint32_t nodeId{0};
    uint32_t portId{0};
    std::string displayName;
};

/// Native PipeWire MIDI input backend (pw_filter + pw_registry + link-factory).
/// Parses both legacy SPA_CONTROL_Midi and MIDI 2.0/1.0 SPA_CONTROL_UMP packets on PipeWire's RT thread
/// with zero heap allocations and zero mutex locks in the real-time callback.
class PipeWireMidiBackend {
public:
    using RawMidiCallback = void (*)(const uint8_t* data, size_t size, void* userData);

    PipeWireMidiBackend();
    ~PipeWireMidiBackend();

    PipeWireMidiBackend(const PipeWireMidiBackend&) = delete;
    PipeWireMidiBackend& operator=(const PipeWireMidiBackend&) = delete;

    bool initialize(RawMidiCallback callback, void* userData);
    void shutdown();

    [[nodiscard]] bool isAvailable() const noexcept;
    [[nodiscard]] std::vector<PipeWireMidiPortInfo> enumerateOutputPorts() const;

    /// Connects a remote PipeWire MIDI output port to our input filter port, or passes
    /// nodeId=0, portId=0 to accept external patchbay links (Helvum / qpwgraph) directly.
    bool connectSourcePort(uint32_t nodeId, uint32_t portId);
    void disconnectSourcePort();
    void setCaptureEnabled(bool enabled) noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace ds::audio
