#include "ApplicationController.h"

#include <cstdio>
#include <cstring>

#include "AppSettings.h"
#include "DecibelUtils.h"
#include "LivePreviewEngine.h"

ApplicationController::ApplicationController(ds::IUiDispatcher* dispatcher)
    : m_dispatcher(dispatcher) {
    m_vstPluginManager = std::make_unique<VstPluginManager>(&m_projectManager, &m_audioEngine);
    m_playbackSequencer = std::make_unique<PlaybackSequencer>(&m_audioEngine, m_dispatcher);
    m_audioAnalyzer = std::make_unique<AudioAnalyzer>(m_dispatcher);
    m_livePreviewEngine = std::make_shared<LivePreviewEngine>(
        &m_projectManager, &m_audioEngine, m_vstPluginManager.get(), [this]() { updateLfos(); });
}

ApplicationController::~ApplicationController() {
    shutdownSubsystems();
}

void ApplicationController::setDispatcher(ds::IUiDispatcher* dispatcher) {
    m_dispatcher = dispatcher;
    if (m_playbackSequencer) m_playbackSequencer->setDispatcher(dispatcher);
    if (m_audioAnalyzer) m_audioAnalyzer->setDispatcher(dispatcher);
}

bool ApplicationController::initializeSubsystems(
    std::function<void(int, const std::string&)> progressCallback,
    std::function<bool()> cancelCheck) {
    if (cancelCheck && cancelCheck()) return false;

    if (progressCallback) progressCallback(15, "Loading project library...");
    const bool dbOk = m_databaseManager.initialize();
    if (!dbOk) {
        std::fprintf(stderr, "[ApplicationController] Failed to initialize DatabaseManager\n");
    }

    if (cancelCheck && cancelCheck()) return false;

    if (progressCallback) progressCallback(45, "Starting audio engine...");
    AppSettings& settings = AppSettings::instance();
    m_audioInitialized = m_audioEngine.initialize(
        settings.audioDeviceId(), settings.sampleRate(), settings.bufferSize());
    if (m_audioInitialized) {
        m_audioEngine.start();
    } else {
        std::fprintf(stderr, "[ApplicationController] Warning: audio device unavailable; running without audio output\n");
    }

    if (cancelCheck && cancelCheck()) return false;

    if (progressCallback) progressCallback(75, "Connecting MIDI engine...");
    m_midiEngine.initialize(settings.midiPortIndex());

    if (cancelCheck && cancelCheck()) return false;

    if (progressCallback) progressCallback(92, "Wiring audio graph...");
    setupConnections();
    updateRenderGraph();
    updateLfos();

    if (progressCallback) progressCallback(100, "Ready");
    return dbOk;
}

void ApplicationController::shutdownSubsystems() {
    if (m_playbackSequencer) m_playbackSequencer->stop();
    if (m_audioAnalyzer) m_audioAnalyzer->cancel();

    m_midiEngine.stop();
    m_audioEngine.pushCommand({AudioCommandType::Shutdown, 0.0f});
    m_audioEngine.stop();
}

void ApplicationController::tickUiMaintenance() {
    m_projectManager.tickAutoSave();
    m_audioEngine.reclaimRetiredResources();
    m_midiEngine.reclaimRetiredCallbacks();
}

void ApplicationController::setupConnections() {
    if (m_connectionsSetup) return;
    m_connectionsSetup = true;

    m_midiEngine.setCallback([this](unsigned char status, unsigned char data1, unsigned char data2) {
        GlobalAudioState* audioState = m_audioEngine.getAudioState();

        switch (status & 0xF0) {
            case 0x90:
                if (data2 > 0) playNote(data1, data2);
                else stopNote(data1);
                break;
            case 0x80:
                stopNote(data1);
                break;
            case 0xB0:
                if (data1 == 1) {
                    audioState->modWheel.store(data2 / 127.0f, std::memory_order_relaxed);
                }
                break;
            case 0xE0: {
                const int raw = (static_cast<int>(data2) << 7) | static_cast<int>(data1);
                audioState->pitchBend.store((raw - 8192) / 8192.0f, std::memory_order_relaxed);
                break;
            }
            case 0xD0:
                audioState->aftertouch.store(data1 / 127.0f, std::memory_order_relaxed);
                break;
            case 0xA0:
                audioState->aftertouch.store(data2 / 127.0f, std::memory_order_relaxed);
                break;
            default:
                break;
        }
    });

    auto onGraphChanged = [this]() {
        updateRenderGraph();
        if (m_vstPluginManager) m_vstPluginManager->updateMasterEffects();
    };

    m_projectManager.onNodeAdded.connect([onGraphChanged](const ds::Uuid&) { onGraphChanged(); });
    m_projectManager.onNodeRemoved.connect([onGraphChanged](const ds::Uuid&) { onGraphChanged(); });
    m_projectManager.onNodeModified.connect([onGraphChanged](const ds::Uuid&, const std::string&) { onGraphChanged(); });
    m_projectManager.onProjectLoaded.connect([this, onGraphChanged]() {
        onGraphChanged();
        updateLfos();
        if (m_livePreviewEngine && m_livePreviewEngine->isActive()) {
            m_livePreviewEngine->enter();
        } else {
            AudioMessage volMsg{};
            volMsg.type = AudioCommandType::SetMasterVolume;
            volMsg.value = DecibelUtils::dbToLinear(m_projectManager.getAudioState()->getGlobalVolume());
            m_audioEngine.pushCommand(volMsg);
        }
    });
    m_projectManager.getAudioState()->onGlobalLfoChanged.connect([this]() { updateLfos(); });
    m_projectManager.getAudioState()->onMasterEffectsChanged.connect([this]() {
        if (m_vstPluginManager) m_vstPluginManager->updateMasterEffects();
    });

    m_projectManager.onProjectSaved.connect([this]() {
        const int id = m_projectManager.getCurrentProjectId();
        if (id != -1) {
            m_databaseManager.updateProjectModifiedAt(id);
        }
    });

    m_projectManager.onProjectSavedWithData.connect([this](int id, const std::string& data) {
        if (id != -1) {
            m_databaseManager.updateProjectData(id, data);
        }
    });
}

void ApplicationController::updateRenderGraph() {
    auto newZones = std::make_shared<const std::vector<RenderZone>>(
        AudioGraphBuilder::buildRenderGraph(&m_projectManager, &m_audioEngine));
    std::lock_guard lock(m_renderZonesMutex);
    m_renderZones = std::move(newZones);
}

void ApplicationController::playNote(int midiNote, int velocity) {
    std::shared_ptr<const std::vector<RenderZone>> zones;
    {
        std::lock_guard lock(m_renderZonesMutex);
        zones = m_renderZones;
    }
    if (!zones) return;

    for (const auto& z : *zones) {
        const bool groupActive = m_livePreviewEngine
            ? m_livePreviewEngine->isGroupEnabled(z.groupId, z.groupEnabled)
            : z.groupEnabled;
        if (!groupActive) continue;

        if (midiNote >= z.loNote && midiNote <= z.hiNote &&
            velocity >= z.loVel && velocity <= z.hiVel) {
            AudioMessage msg{};
            msg.type = AudioCommandType::PlayNote;
            msg.note = midiNote;
            msg.velocity = velocity;

            const size_t copyLen = std::min(z.sampleId.size(), sizeof(msg.sampleId) - 1);
            std::memcpy(msg.sampleId, z.sampleId.data(), copyLen);
            msg.sampleId[copyLen] = '\0';

            msg.attack = static_cast<float>(z.attack);
            msg.decay = static_cast<float>(z.decay);
            msg.sustain = static_cast<float>(z.sustain);
            msg.release = static_cast<float>(z.release);
            msg.volume = static_cast<float>(z.volume);

            msg.modAttack = z.modAttack;
            msg.modDecay = z.modDecay;
            msg.modSustain = z.modSustain;
            msg.modRelease = z.modRelease;

            msg.isLegato = z.legatoEnabled;
            msg.glideTime = z.glideTime;
            msg.groupId = z.groupId.fastId();
            msg.paramBlockIndex = z.paramBlockIndex;
            msg.channelIndex = z.channelIndex;

            msg.hasFilter = z.hasFilter;
            msg.filterCutoff = z.filterCutoff;
            msg.filterResonance = z.filterResonance;
            msg.filterType = z.filterType;

            msg.isOscillator = z.isOscillator;
            msg.oscWaveform = z.oscWaveform;
            msg.oscDamping = z.oscDamping;

            if (!z.isOscillator) {
                msg.preparedSource = m_audioEngine.prepareSampleSource(z.sampleId.c_str());
            }

            msg.numRoutings = z.numRoutings;
            for (int i = 0; i < z.numRoutings; ++i) {
                msg.routings[i] = z.routings[i];
            }

            if (m_livePreviewEngine) {
                m_livePreviewEngine->applyPlaybackOverrides(z, msg);
            }

            m_audioEngine.pushCommand(msg);
        }
    }
}

void ApplicationController::updateLfos() {
    auto sendLfoMsg = [this](const LFO& lfo, int idx) {
        double effFreq = lfo.frequency;
        double effAmount = (lfo.amount > 0.0) ? lfo.amount : 1.0;
        bool effEnabled = lfo.enabled;
        if (m_livePreviewEngine) {
            m_livePreviewEngine->resolveEffectiveLfo(
                static_cast<size_t>(idx - 1), lfo, effFreq, effAmount, effEnabled);
        }

        AudioMessage msg{};
        msg.type = AudioCommandType::SetLFO;
        msg.lfoIndex = idx;
        msg.lfoFreq = static_cast<float>(effFreq);
        msg.lfoAmount = effEnabled ? static_cast<float>(effAmount) : 0.0f;

        if (lfo.shape == "sine") msg.lfoShape = 0;
        else if (lfo.shape == "triangle") msg.lfoShape = 1;
        else if (lfo.shape == "square") msg.lfoShape = 2;
        else if (lfo.shape == "saw") msg.lfoShape = 3;

        m_audioEngine.pushCommand(msg);
    };

    const auto& lfos = m_projectManager.getAudioState()->getGlobalLfos();
    for (size_t i = 0; i < lfos.size(); ++i) {
        sendLfoMsg(lfos[i], static_cast<int>(i) + 1);
    }
}

void ApplicationController::stopNote(int midiNote) {
    AudioMessage msg{};
    msg.type = AudioCommandType::StopNote;
    msg.note = midiNote;
    m_audioEngine.pushCommand(msg);
}
