#pragma once

#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "CoreLibExport.h"
#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/AudioGraphBuilder.h"
#include "core/models/UiComponents.h"
#include "core/models/nodes/Modulators.h"
#include "core/models/nodes/SampleGroupNode.h"

struct AudioMessage;
class AudioEngine;
class ProjectManager;
class VstPluginManager;

/// Isolated runtime engine for Decent Sampler 1:1 Live Preview without mutating ProjectManager state.
class CORELIB_EXPORT LivePreviewEngine {
public:
    LivePreviewEngine(ProjectManager* pm, AudioEngine* audioEngine, VstPluginManager* vstManager,
                      std::function<void()> syncLfosCallback = {});

    /// Enters isolated live preview, snapshotting UI defaults and dispatching triggerOnLoad bindings.
    void enter();

    /// Exits live preview and restores audio engine / VST3 / LFO state back to the saved ProjectManager model.
    void exit();

    /// Resets live preview control values back to the project's saved defaults and re-runs triggerOnLoad.
    void resetToProjectDefaults();

    [[nodiscard]] bool isActive() const noexcept { return m_active; }
    [[nodiscard]] bool isDirtyFromProject() const noexcept { return m_active && m_dirtyFromProject; }

    ds::Signal<> onStateChanged;

    /// Commits modified live preview UI values back into ProjectManager (undoable command batch).
    void applyToProject();

    // --- Interactive Live Preview controls ---
    void setControlValue(const ds::Uuid& id, double value);
    void triggerButton(const ds::Uuid& id);
    void selectMenuOption(const ds::Uuid& id, int oneBasedIndex);
    void setXyPadValue(const ds::Uuid& id, double x, double y);

    void setLiveMasterVolumeDb(double db);
    void setLiveGlobalTuning(double semitones);
    void setPitchBend(double valueNormalized);
    void setModWheel(double valueNormalized);
    void setAftertouch(double valueNormalized);

    // --- UI query API (works seamlessly in both Edit and Live modes) ---
    [[nodiscard]] double controlValue(const UiControlBase& ctrl) const;
    [[nodiscard]] int buttonStateIndex(const UiButton& btn) const;
    [[nodiscard]] int menuSelectedIndex(const UiMenu& menu) const;
    void xyPadValues(const UiXYPad& pad, double& outX, double& outY) const;
    [[nodiscard]] bool isUiVisible(const UiComponent& comp) const;
    [[nodiscard]] bool isUiEnabled(const UiComponent& comp) const;
    [[nodiscard]] std::string uiLabelText(const UiLabel& label) const;

    [[nodiscard]] double liveMasterVolumeDb() const;
    [[nodiscard]] double effectiveGlobalTuning() const;
    [[nodiscard]] double pitchBend() const noexcept { return m_pitchBend; }
    [[nodiscard]] double modWheel() const noexcept { return m_modWheel; }

    // --- Audio playback integration ---
    [[nodiscard]] bool isGroupEnabled(const ds::Uuid& groupId, bool baseEnabled) const;
    void applyPlaybackOverrides(const RenderZone& zone, AudioMessage& msg) const;
    void resolveEffectiveLfo(size_t index, const LFO& baseLfo,
                             double& outFreq, double& outAmount, bool& outEnabled) const;

    // --- Static DS specification math helpers ---
    [[nodiscard]] static double applyControlSnap(double value, const UiControlBase& ctrl, bool shiftDown);
    [[nodiscard]] static std::string formatControlValue(double value, const UiControlBase& ctrl);
    [[nodiscard]] static double evaluateTranslation(const UiBinding& binding,
                                                    double inputValue,
                                                    double inputMin,
                                                    double inputMax);
    [[nodiscard]] static double combineModBehavior(const std::string& behavior,
                                                     double baseValue,
                                                     double incomingValue);

private:
    struct ControlLiveState {
        double value = 0.0;
        int stateIndex = 0;
        int selectedIndex = 1;
        double x = 0.5;
        double y = 0.5;
        bool visible = true;
        bool enabled = true;
        std::string labelText;
        bool hasLabelTextOverride = false;

        double initialValue = 0.0;
        int initialStateIndex = 0;
        int initialSelectedIndex = 1;
        double initialX = 0.5;
        double initialY = 0.5;
    };

    struct GroupLiveOverride {
        std::optional<bool> enabled;
        std::optional<double> volumeLinear;
        std::optional<double> tuningSemitones;
        std::optional<double> panNormalized; // -1.0 .. +1.0
        std::optional<double> attack;
        std::optional<double> decay;
        std::optional<double> sustain;
        std::optional<double> release;
        std::optional<double> glideTime;
    };

    struct EffectLiveOverride {
        std::optional<bool> enabled;
        std::unordered_map<std::string, double> params; // normalized DS param key -> value
    };

    struct ModulatorLiveOverride {
        std::optional<bool> enabled;
        std::optional<double> frequency;
        std::optional<double> modAmount;
        std::optional<double> delayTime;
    };

    void clearEphemeralState();
    void snapshotInitialUiState();
    void dispatchTriggerOnLoad();
    void refreshDirtyFlag();

    void dispatchBindings(const ds::Uuid& sourceId,
                          const std::vector<UiBinding>& bindings,
                          double inputValue,
                          double inputMin,
                          double inputMax,
                          bool isLoadPhase,
                          std::unordered_set<ds::Uuid>& visited,
                          int depth);

    void applySingleBinding(const UiBinding& b,
                            double inputValue,
                            double inputMin,
                            double inputMax,
                            std::unordered_set<ds::Uuid>& visited,
                            int depth);

    void applyControlBinding(const UiBinding& b,
                             double evaluatedValue,
                             std::unordered_set<ds::Uuid>& visited,
                             int depth);
    void applyGroupOrAmpBinding(const UiBinding& b, double evaluatedValue);
    void applyEffectBinding(const UiBinding& b, double evaluatedValue);
    void applyModulatorBinding(const UiBinding& b, double evaluatedValue);

    [[nodiscard]] std::vector<const SampleGroup*> orderedSampleGroups() const;
    [[nodiscard]] std::vector<const Node*> orderedInstrumentEffects() const;
    [[nodiscard]] std::vector<const LfoNode*> orderedLfoNodes() const;
    [[nodiscard]] std::vector<const UiComponent*> orderedUiComponents() const;

    void syncGroupNodeParams(const SampleGroup* sg) const;
    void syncAllGroupNodeParams() const;
    void pushEffectiveMasterVolume() const;

    ProjectManager* m_pm{nullptr};
    AudioEngine* m_audioEngine{nullptr};
    VstPluginManager* m_vstManager{nullptr};
    std::function<void()> m_syncLfosCallback;

    bool m_active{false};
    bool m_dirtyFromProject{false};

    std::unordered_map<ds::Uuid, ControlLiveState> m_controlStates;
    std::unordered_map<ds::Uuid, GroupLiveOverride> m_groupOverrides;
    std::unordered_map<ds::Uuid, EffectLiveOverride> m_effectOverrides;
    std::unordered_map<ds::Uuid, ModulatorLiveOverride> m_modulatorOverrides;

    double m_liveMasterVolumeDb{0.0};
    double m_instrumentAmpGain{1.0};
    double m_liveHeaderTuning{0.0};
    double m_bindingGlobalTuning{0.0};
    double m_pitchBend{0.0};
    double m_modWheel{0.0};
};
