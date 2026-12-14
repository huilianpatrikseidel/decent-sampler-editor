#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "audio/AudioEngine.h"
#include "audio/MidiEngine.h"
#include "common/UiDispatcher.h"
#include "core/AudioAnalyzer.h"
#include "core/AudioGraphBuilder.h"
#include "core/CoreLibExport.h"
#include "core/DatabaseManager.h"
#include "core/PlaybackSequencer.h"
#include "core/ProjectManager.h"
#include "core/VstPluginManager.h"

class CORELIB_EXPORT ApplicationController {
public:
    explicit ApplicationController(ds::IUiDispatcher* dispatcher = nullptr);
    ~ApplicationController();

    ApplicationController(const ApplicationController&) = delete;
    ApplicationController& operator=(const ApplicationController&) = delete;

    void setDispatcher(ds::IUiDispatcher* dispatcher);

    bool initializeSubsystems(std::function<void(int, const std::string&)> progressCallback = nullptr,
                              std::function<bool()> cancelCheck = nullptr);
    void shutdownSubsystems();

    /// Periodic UI-thread tick: drives auto-save debounce & reclaims retired RT audio resources.
    void tickUiMaintenance();

    [[nodiscard]] bool isAudioReady() const noexcept { return m_audioInitialized; }
    [[nodiscard]] ProjectManager* getProjectManager() noexcept { return &m_projectManager; }
    [[nodiscard]] DatabaseManager* getDatabaseManager() noexcept { return &m_databaseManager; }
    [[nodiscard]] AudioEngine* getAudioEngine() noexcept { return &m_audioEngine; }
    [[nodiscard]] MidiEngine* getMidiEngine() noexcept { return &m_midiEngine; }
    [[nodiscard]] VstPluginManager* getVstPluginManager() noexcept { return m_vstPluginManager.get(); }
    [[nodiscard]] PlaybackSequencer* getPlaybackSequencer() noexcept { return m_playbackSequencer.get(); }
    [[nodiscard]] AudioAnalyzer* getAudioAnalyzer() noexcept { return m_audioAnalyzer.get(); }

    void updateRenderGraph();
    void updateLfos();
    void playNote(int midiNote, int velocity);
    void stopNote(int midiNote);

    [[nodiscard]] class LivePreviewEngine* livePreviewEngine() noexcept { return m_livePreviewEngine.get(); }
    [[nodiscard]] const class LivePreviewEngine* livePreviewEngine() const noexcept { return m_livePreviewEngine.get(); }

private:
    void setupConnections();

    ds::IUiDispatcher* m_dispatcher{nullptr};
    ProjectManager m_projectManager;
    DatabaseManager m_databaseManager;
    AudioEngine m_audioEngine;
    MidiEngine m_midiEngine;

    std::unique_ptr<VstPluginManager> m_vstPluginManager;
    std::unique_ptr<PlaybackSequencer> m_playbackSequencer;
    std::unique_ptr<AudioAnalyzer> m_audioAnalyzer;
    std::shared_ptr<class LivePreviewEngine> m_livePreviewEngine;

    mutable std::mutex m_renderZonesMutex;
    std::shared_ptr<const std::vector<RenderZone>> m_renderZones;
    bool m_connectionsSetup{false};
    bool m_audioInitialized{false};
};
