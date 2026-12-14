#include "LivePreviewEngine.h"

#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>

#include "DecibelUtils.h"
#include "GraphCompiler.h"
#include "ProjectManager.h"
#include "VstPluginManager.h"
#include "audio/AudioEngine.h"
#include "audio/AudioMessage.h"
#include "commands/UiCommands.h"
#include "common/Utf8.h"
#include "models/nodes/FxNodes.h"
#include "models/nodes/ModulatorNodes.h"

namespace {

constexpr int kMaxBindingChainDepth = 4;

std::vector<std::string> splitTagTokens(std::string_view csv) {
    std::vector<std::string> out;
    for (const std::string& raw : ds::split(csv, ',', true)) {
        const std::string t = ds::toLowerAscii(ds::trim(raw));
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

bool hasMatchingTag(std::string_view candidateA, std::string_view candidateB, std::string_view queryCsv) {
    const std::vector<std::string> queries = splitTagTokens(queryCsv);
    if (queries.empty()) return false;
    std::vector<std::string> tags = splitTagTokens(candidateA);
    const auto extra = splitTagTokens(candidateB);
    tags.insert(tags.end(), extra.begin(), extra.end());
    for (const auto& q : queries) {
        if (std::find(tags.begin(), tags.end(), q) != tags.end()) return true;
    }
    return false;
}

double normalizeDsPan(double rawPan, double rangeMin, double rangeMax) noexcept {
    // DS supports both [-1, +1] and [-100, +100] pan conventions depending on library author.
    if (std::abs(rawPan) > 1.0001 || std::abs(rangeMin) > 1.5 || std::abs(rangeMax) > 1.5) {
        return std::clamp(rawPan / 100.0, -1.0, 1.0);
    }
    return std::clamp(rawPan, -1.0, 1.0);
}

int emittedEffectCount(const Node* n) {
    if (!n || n->bypassed) return 0;
    if (n->type == "Equalizer") {
        return static_cast<int>(static_cast<const EqualizerNode*>(n)->bands.size());
    }
    return 1;
}

} // namespace

LivePreviewEngine::LivePreviewEngine(ProjectManager* pm, AudioEngine* audioEngine, VstPluginManager* vstManager,
                                     std::function<void()> syncLfosCallback)
    : m_pm(pm)
    , m_audioEngine(audioEngine)
    , m_vstManager(vstManager)
    , m_syncLfosCallback(std::move(syncLfosCallback)) {}

void LivePreviewEngine::enter() {
    clearEphemeralState();
    m_active = true;
    m_dirtyFromProject = false;
    if (!m_pm) return;

    m_liveMasterVolumeDb = 0.0;
    m_liveHeaderTuning = m_pm->getAudioState()->getGlobalTuning();
    m_bindingGlobalTuning = 0.0;
    m_instrumentAmpGain = 1.0;

    snapshotInitialUiState();
    dispatchTriggerOnLoad();
    syncAllGroupNodeParams();
    pushEffectiveMasterVolume();
    if (m_syncLfosCallback) m_syncLfosCallback();
    onStateChanged.emit();
}

void LivePreviewEngine::exit() {
    if (!m_active) return;
    m_active = false;
    clearEphemeralState();

    if (!m_pm) {
        onStateChanged.emit();
        return;
    }
    if (m_audioEngine) {
        if (GlobalAudioState* gs = m_audioEngine->getAudioState()) {
            gs->pitchBend.store(0.0f, std::memory_order_relaxed);
            gs->modWheel.store(0.0f, std::memory_order_relaxed);
            gs->aftertouch.store(0.0f, std::memory_order_relaxed);
        }
        AudioMessage volMsg{};
        volMsg.type = AudioCommandType::SetMasterVolume;
        volMsg.value = DecibelUtils::dbToLinear(m_pm->getAudioState()->getGlobalVolume());
        m_audioEngine->pushCommand(volMsg);
    }
    syncAllGroupNodeParams();
    if (m_vstManager) m_vstManager->updateMasterEffects();
    if (m_syncLfosCallback) m_syncLfosCallback();
    onStateChanged.emit();
}

void LivePreviewEngine::resetToProjectDefaults() {
    if (!m_active) return;
    enter();
}

void LivePreviewEngine::clearEphemeralState() {
    m_controlStates.clear();
    m_liveMasterVolumeDb = 0.0;
    m_groupOverrides.clear();
    m_effectOverrides.clear();
    m_modulatorOverrides.clear();
    m_instrumentAmpGain = 1.0;
    m_bindingGlobalTuning = 0.0;
    m_pitchBend = 0.0;
    m_modWheel = 0.0;
    m_dirtyFromProject = false;
}

void LivePreviewEngine::snapshotInitialUiState() {
    if (!m_pm) return;
    for (const auto& [id, ptr] : m_pm->getAllUiComponents()) {
        if (!ptr) continue;
        ControlLiveState st;
        st.visible = ptr->visible;
        st.enabled = ptr->enabled;
        if (ptr->type == "UiKnob" || ptr->type == "UiSlider") {
            const auto* ctrl = static_cast<const UiControlBase*>(ptr.get());
            st.value = ctrl->currentValue;
            st.initialValue = ctrl->currentValue;
        } else if (ptr->type == "UiButton") {
            const auto* btn = static_cast<const UiButton*>(ptr.get());
            st.stateIndex = btn->stateIndex;
            st.initialStateIndex = btn->stateIndex;
        } else if (ptr->type == "UiMenu") {
            const auto* menu = static_cast<const UiMenu*>(ptr.get());
            st.selectedIndex = menu->selectedIndex;
            st.initialSelectedIndex = menu->selectedIndex;
        } else if (ptr->type == "UiXYPad") {
            const auto* pad = static_cast<const UiXYPad*>(ptr.get());
            st.x = pad->currentX;
            st.y = pad->currentY;
            st.initialX = pad->currentX;
            st.initialY = pad->currentY;
        } else if (ptr->type == "UiLabel") {
            st.labelText = static_cast<const UiLabel*>(ptr.get())->text;
        }
        m_controlStates.emplace(id, std::move(st));
    }
}

void LivePreviewEngine::dispatchTriggerOnLoad() {
    for (const UiComponent* comp : orderedUiComponents()) {
        if (!comp) continue;
        std::unordered_set<ds::Uuid> visited{comp->id};
        const auto stIt = m_controlStates.find(comp->id);
        if (stIt == m_controlStates.end()) continue;
        const ControlLiveState& st = stIt->second;

        if (comp->type == "UiKnob" || comp->type == "UiSlider") {
            const auto* ctrl = static_cast<const UiControlBase*>(comp);
            dispatchBindings(comp->id, ctrl->bindings, st.value, ctrl->minValue, ctrl->maxValue, true, visited, 0);
            if (ctrl->valueType == "multi_state" && !ctrl->states.empty()) {
                const int idx = std::clamp(static_cast<int>(std::llround(st.value)), 0,
                                           static_cast<int>(ctrl->states.size()) - 1);
                dispatchBindings(comp->id, ctrl->states[static_cast<size_t>(idx)].bindings,
                                 st.value, ctrl->minValue, ctrl->maxValue, true, visited, 0);
            }
        } else if (comp->type == "UiButton") {
            const auto* btn = static_cast<const UiButton*>(comp);
            if (!btn->states.empty()) {
                const int idx = std::clamp(st.stateIndex, 0, static_cast<int>(btn->states.size()) - 1);
                dispatchBindings(comp->id, btn->states[static_cast<size_t>(idx)].bindings,
                                 static_cast<double>(idx), 0.0, static_cast<double>(btn->states.size() - 1),
                                 true, visited, 0);
            }
            dispatchBindings(comp->id, btn->bindings, static_cast<double>(st.stateIndex), 0.0, 1.0, true, visited, 0);
        } else if (comp->type == "UiMenu") {
            const auto* menu = static_cast<const UiMenu*>(comp);
            if (st.selectedIndex >= 1 && st.selectedIndex <= static_cast<int>(menu->optionItems.size())) {
                const auto& opt = menu->optionItems[static_cast<size_t>(st.selectedIndex - 1)];
                dispatchBindings(comp->id, opt.bindings, static_cast<double>(st.selectedIndex),
                                 1.0, static_cast<double>(menu->optionItems.size()), true, visited, 0);
            }
            dispatchBindings(comp->id, menu->bindings, static_cast<double>(st.selectedIndex), 0.0, 1.0, true, visited, 0);
        } else if (comp->type == "UiXYPad") {
            const auto* pad = static_cast<const UiXYPad*>(comp);
            dispatchBindings(comp->id, pad->xBindings, st.x, 0.0, 1.0, true, visited, 0);
            dispatchBindings(comp->id, pad->yBindings, st.y, 0.0, 1.0, true, visited, 0);
            dispatchBindings(comp->id, pad->bindings, st.x, 0.0, 1.0, true, visited, 0);
        }
    }
}

void LivePreviewEngine::refreshDirtyFlag() {
    if (!m_pm) {
        m_dirtyFromProject = false;
        return;
    }
    for (const auto& [id, st] : m_controlStates) {
        const UiComponent* comp = m_pm->getUiComponent(id);
        if (!comp) continue;
        if (comp->type == "UiKnob" || comp->type == "UiSlider") {
            if (std::abs(st.value - st.initialValue) > 1e-6) {
                m_dirtyFromProject = true;
                return;
            }
        } else if (comp->type == "UiButton") {
            if (st.stateIndex != st.initialStateIndex) {
                m_dirtyFromProject = true;
                return;
            }
        } else if (comp->type == "UiMenu") {
            if (st.selectedIndex != st.initialSelectedIndex) {
                m_dirtyFromProject = true;
                return;
            }
        } else if (comp->type == "UiXYPad") {
            if (std::abs(st.x - st.initialX) > 1e-6 || std::abs(st.y - st.initialY) > 1e-6) {
                m_dirtyFromProject = true;
                return;
            }
        }
    }
    m_dirtyFromProject = false;
}

void LivePreviewEngine::applyToProject() {
    if (!m_active || !m_pm) return;
    auto* stack = m_pm->getUndoStack();
    for (auto& [id, st] : m_controlStates) {
        UiComponent* comp = m_pm->getUiComponent(id);
        if (!comp) continue;

        auto pushProp = [&](const std::string& prop, const nlohmann::json& oldVal, const nlohmann::json& newVal) {
            if (oldVal == newVal) return;
            if (stack) {
                stack->push(std::make_unique<ModifyUiPropertyCommand>(m_pm, id, prop, oldVal, newVal));
            }
        };

        if (comp->type == "UiKnob" || comp->type == "UiSlider") {
            pushProp("currentValue", st.initialValue, st.value);
            st.initialValue = st.value;
        } else if (comp->type == "UiButton") {
            pushProp("stateIndex", st.initialStateIndex, st.stateIndex);
            st.initialStateIndex = st.stateIndex;
        } else if (comp->type == "UiMenu") {
            pushProp("selectedIndex", st.initialSelectedIndex, st.selectedIndex);
            st.initialSelectedIndex = st.selectedIndex;
        } else if (comp->type == "UiXYPad") {
            pushProp("currentX", st.initialX, st.x);
            pushProp("currentY", st.initialY, st.y);
            st.initialX = st.x;
            st.initialY = st.y;
        }
    }
    m_dirtyFromProject = false;
    onStateChanged.emit();
}

void LivePreviewEngine::setControlValue(const ds::Uuid& id, double value) {
    if (!m_active || !m_pm) return;
    UiComponent* comp = m_pm->getUiComponent(id);
    if (!comp || (comp->type != "UiKnob" && comp->type != "UiSlider")) return;
    const auto* ctrl = static_cast<const UiControlBase*>(comp);

    ControlLiveState& st = m_controlStates[id];
    const double clamped = std::clamp(value, ctrl->minValue, ctrl->maxValue);
    st.value = clamped;
    refreshDirtyFlag();

    std::unordered_set<ds::Uuid> visited{id};
    dispatchBindings(id, ctrl->bindings, clamped, ctrl->minValue, ctrl->maxValue, false, visited, 0);
    if (ctrl->valueType == "multi_state" && !ctrl->states.empty()) {
        const int idx = std::clamp(static_cast<int>(std::llround(clamped)), 0,
                                   static_cast<int>(ctrl->states.size()) - 1);
        dispatchBindings(id, ctrl->states[static_cast<size_t>(idx)].bindings,
                         clamped, ctrl->minValue, ctrl->maxValue, false, visited, 0);
    }
    onStateChanged.emit();
}

void LivePreviewEngine::triggerButton(const ds::Uuid& id) {
    if (!m_active || !m_pm) return;
    UiComponent* comp = m_pm->getUiComponent(id);
    if (!comp || comp->type != "UiButton") return;
    const auto* btn = static_cast<const UiButton*>(comp);
    if (btn->states.empty()) return;

    ControlLiveState& st = m_controlStates[id];
    st.stateIndex = (st.stateIndex + 1) % static_cast<int>(btn->states.size());
    refreshDirtyFlag();

    std::unordered_set<ds::Uuid> visited{id};
    const int idx = st.stateIndex;
    dispatchBindings(id, btn->states[static_cast<size_t>(idx)].bindings,
                     static_cast<double>(idx), 0.0, static_cast<double>(btn->states.size() - 1),
                     false, visited, 0);
    dispatchBindings(id, btn->bindings, static_cast<double>(idx), 0.0,
                     static_cast<double>(std::max<size_t>(1, btn->states.size() - 1)),
                     false, visited, 0);
    onStateChanged.emit();
}

void LivePreviewEngine::selectMenuOption(const ds::Uuid& id, int oneBasedIndex) {
    if (!m_active || !m_pm) return;
    UiComponent* comp = m_pm->getUiComponent(id);
    if (!comp || comp->type != "UiMenu") return;
    const auto* menu = static_cast<const UiMenu*>(comp);
    if (oneBasedIndex < 1 || oneBasedIndex > static_cast<int>(menu->optionItems.size())) return;

    ControlLiveState& st = m_controlStates[id];
    st.selectedIndex = oneBasedIndex;
    refreshDirtyFlag();

    std::unordered_set<ds::Uuid> visited{id};
    const auto& opt = menu->optionItems[static_cast<size_t>(oneBasedIndex - 1)];
    dispatchBindings(id, opt.bindings, static_cast<double>(oneBasedIndex),
                     1.0, static_cast<double>(menu->optionItems.size()), false, visited, 0);
    dispatchBindings(id, menu->bindings, static_cast<double>(oneBasedIndex),
                     1.0, static_cast<double>(menu->optionItems.size()), false, visited, 0);
    onStateChanged.emit();
}

void LivePreviewEngine::setXyPadValue(const ds::Uuid& id, double x, double y) {
    if (!m_active || !m_pm) return;
    UiComponent* comp = m_pm->getUiComponent(id);
    if (!comp || comp->type != "UiXYPad") return;
    const auto* pad = static_cast<const UiXYPad*>(comp);

    ControlLiveState& st = m_controlStates[id];
    st.x = std::clamp(x, 0.0, 1.0);
    st.y = std::clamp(y, 0.0, 1.0);
    refreshDirtyFlag();

    std::unordered_set<ds::Uuid> visited{id};
    dispatchBindings(id, pad->xBindings, st.x, 0.0, 1.0, false, visited, 0);
    dispatchBindings(id, pad->yBindings, st.y, 0.0, 1.0, false, visited, 0);
    dispatchBindings(id, pad->bindings, st.x, 0.0, 1.0, false, visited, 0);
    onStateChanged.emit();
}

void LivePreviewEngine::setLiveMasterVolumeDb(double db) {
    m_liveMasterVolumeDb = std::clamp(db, -60.0, 6.0);
    pushEffectiveMasterVolume();
}

void LivePreviewEngine::setLiveGlobalTuning(double semitones) {
    m_liveHeaderTuning = std::clamp(semitones, -24.0, 24.0);
    syncAllGroupNodeParams();
}

void LivePreviewEngine::setPitchBend(double valueNormalized) {
    m_pitchBend = std::clamp(valueNormalized, -1.0, 1.0);
    if (m_audioEngine && m_audioEngine->getAudioState()) {
        m_audioEngine->getAudioState()->pitchBend.store(
            static_cast<float>(m_pitchBend), std::memory_order_relaxed);
    }
}

void LivePreviewEngine::setModWheel(double valueNormalized) {
    m_modWheel = std::clamp(valueNormalized, 0.0, 1.0);
    if (m_audioEngine && m_audioEngine->getAudioState()) {
        m_audioEngine->getAudioState()->modWheel.store(
            static_cast<float>(m_modWheel), std::memory_order_relaxed);
    }
}

void LivePreviewEngine::setAftertouch(double valueNormalized) {
    const double clamped = std::clamp(valueNormalized, 0.0, 1.0);
    if (m_audioEngine && m_audioEngine->getAudioState()) {
        m_audioEngine->getAudioState()->aftertouch.store(
            static_cast<float>(clamped), std::memory_order_relaxed);
    }
}

double LivePreviewEngine::controlValue(const UiControlBase& ctrl) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(ctrl.id); it != m_controlStates.end()) {
            return it->second.value;
        }
    }
    return ctrl.currentValue;
}

int LivePreviewEngine::buttonStateIndex(const UiButton& btn) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(btn.id); it != m_controlStates.end()) {
            return it->second.stateIndex;
        }
    }
    return btn.stateIndex;
}

int LivePreviewEngine::menuSelectedIndex(const UiMenu& menu) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(menu.id); it != m_controlStates.end()) {
            return it->second.selectedIndex;
        }
    }
    return menu.selectedIndex;
}

void LivePreviewEngine::xyPadValues(const UiXYPad& pad, double& outX, double& outY) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(pad.id); it != m_controlStates.end()) {
            outX = it->second.x;
            outY = it->second.y;
            return;
        }
    }
    outX = pad.currentX;
    outY = pad.currentY;
}

bool LivePreviewEngine::isUiVisible(const UiComponent& comp) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(comp.id); it != m_controlStates.end()) {
            return it->second.visible;
        }
    }
    return comp.visible;
}

bool LivePreviewEngine::isUiEnabled(const UiComponent& comp) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(comp.id); it != m_controlStates.end()) {
            return it->second.enabled;
        }
    }
    return comp.enabled;
}

std::string LivePreviewEngine::uiLabelText(const UiLabel& label) const {
    if (m_active) {
        if (const auto it = m_controlStates.find(label.id);
            it != m_controlStates.end() && it->second.hasLabelTextOverride) {
            return it->second.labelText;
        }
    }
    return label.text;
}

double LivePreviewEngine::liveMasterVolumeDb() const {
    if (m_active) return m_liveMasterVolumeDb;
    return 0.0;
}

double LivePreviewEngine::effectiveGlobalTuning() const {
    if (m_active) return m_liveHeaderTuning + m_bindingGlobalTuning;
    return m_pm ? m_pm->getAudioState()->getGlobalTuning() : 0.0;
}

bool LivePreviewEngine::isGroupEnabled(const ds::Uuid& groupId, bool baseEnabled) const {
    if (!m_active) return baseEnabled;
    if (const auto it = m_groupOverrides.find(groupId);
        it != m_groupOverrides.end() && it->second.enabled.has_value()) {
        return *it->second.enabled;
    }
    return baseEnabled;
}

void LivePreviewEngine::applyPlaybackOverrides(const RenderZone& zone, AudioMessage& msg) const {
    if (!m_active) return;

    const auto it = m_groupOverrides.find(zone.groupId);
    if (it != m_groupOverrides.end()) {
        const GroupLiveOverride& ov = it->second;
        if (ov.attack.has_value()) msg.attack = static_cast<float>(*ov.attack);
        if (ov.decay.has_value()) msg.decay = static_cast<float>(*ov.decay);
        if (ov.sustain.has_value()) msg.sustain = static_cast<float>(*ov.sustain);
        if (ov.release.has_value()) msg.release = static_cast<float>(*ov.release);
        if (ov.glideTime.has_value()) msg.glideTime = static_cast<float>(*ov.glideTime);
        if (ov.volumeLinear.has_value()) {
            // Live group volume lives in nodeParams[blockIdx].volume so active voices respond smoothly too.
            msg.volume = 1.0f;
        }
    }

    if (m_pm) {
        if (const Node* gn = m_pm->getNode(zone.groupId); gn && gn->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(gn);
            for (const auto& fxId : sg->insertEffects) {
                const auto fxIt = m_effectOverrides.find(fxId);
                if (fxIt == m_effectOverrides.end()) continue;
                if (const auto cutIt = fxIt->second.params.find("FX_FILTER_FREQUENCY");
                    cutIt != fxIt->second.params.end()) {
                    msg.filterCutoff = static_cast<float>(cutIt->second);
                }
                if (const auto resIt = fxIt->second.params.find("FX_FILTER_RESONANCE");
                    resIt != fxIt->second.params.end()) {
                    msg.filterResonance = static_cast<float>(resIt->second);
                }
                break;
            }
        }
    }
}

void LivePreviewEngine::resolveEffectiveLfo(size_t index, const LFO& baseLfo,
                                            double& outFreq, double& outAmount, bool& outEnabled) const {
    outFreq = baseLfo.frequency;
    outAmount = (baseLfo.amount > 0.0) ? baseLfo.amount : 1.0;
    outEnabled = baseLfo.enabled;
    if (!m_active) return;

    const auto lfoNodes = orderedLfoNodes();
    ds::Uuid targetId = baseLfo.id;
    if (index < lfoNodes.size() && lfoNodes[index]) {
        targetId = lfoNodes[index]->id;
    }

    auto applyFromOverride = [&](const ModulatorLiveOverride& ov) {
        if (ov.enabled.has_value()) outEnabled = *ov.enabled;
        if (ov.frequency.has_value()) outFreq = *ov.frequency;
        if (ov.modAmount.has_value()) outAmount = *ov.modAmount;
    };

    if (const auto it = m_modulatorOverrides.find(targetId); it != m_modulatorOverrides.end()) {
        applyFromOverride(it->second);
    } else if (targetId != baseLfo.id) {
        if (const auto it2 = m_modulatorOverrides.find(baseLfo.id); it2 != m_modulatorOverrides.end()) {
            applyFromOverride(it2->second);
        }
    }
}

double LivePreviewEngine::applyControlSnap(double value, const UiControlBase& ctrl, bool shiftDown) {
    double v = std::clamp(value, ctrl.minValue, ctrl.maxValue);
    if (shiftDown && ctrl.defeatSnapWithShift) {
        return v;
    }

    const std::string mode = ds::toLowerAscii(ds::trim(ctrl.snapMode));
    if (mode == "whole_numbers" || (mode == "none" && ctrl.valueType == "integer")) {
        v = std::round(v);
    } else if (mode == "tenths") {
        v = std::round(v * 10.0) / 10.0;
    } else if (mode == "hundredths") {
        v = std::round(v * 100.0) / 100.0;
    } else if (mode == "thousandths") {
        v = std::round(v * 1000.0) / 1000.0;
    } else if (mode == "stop_points" && !ctrl.snapStopPoints.empty()) {
        double best = v;
        double bestDist = 1e18;
        for (const std::string& tok : ds::split(ctrl.snapStopPoints, ',', true)) {
            for (const std::string& sub : ds::split(tok, ';', true)) {
                bool ok = false;
                const double pt = ds::parseDouble(ds::trim(sub), &ok);
                if (!ok) continue;
                const double dist = std::abs(v - pt);
                if (dist < bestDist) {
                    bestDist = dist;
                    best = pt;
                }
            }
        }
        v = best;
    }
    return std::clamp(v, ctrl.minValue, ctrl.maxValue);
}

std::string LivePreviewEngine::formatControlValue(double value, const UiControlBase& ctrl) {
    const std::string vt = ds::toLowerAscii(ds::trim(ctrl.valueType));
    if (vt == "integer") {
        return ds::formatNumberCompact(std::round(value), 0);
    }
    if (vt == "percent") {
        if (ctrl.minValue >= -0.0001 && ctrl.maxValue <= 1.0001) {
            return ds::formatNumberCompact(std::round(value * 100.0), 0) + "%";
        }
        return ds::formatNumberCompact(std::round(value), 0) + "%";
    }
    if (vt == "multi_state" && !ctrl.states.empty()) {
        const int idx = std::clamp(static_cast<int>(std::llround(value)), 0,
                                   static_cast<int>(ctrl.states.size()) - 1);
        if (!ctrl.states[static_cast<size_t>(idx)].name.empty()) {
            return ctrl.states[static_cast<size_t>(idx)].name;
        }
    }
    const int dec = (std::abs(ctrl.maxValue - ctrl.minValue) >= 100.0) ? 0 : 2;
    return ds::formatNumberCompact(value, dec);
}

double LivePreviewEngine::evaluateTranslation(const UiBinding& b, double inputValue,
                                              double inputMin, double inputMax) {
    const std::string tr = ds::toLowerAscii(ds::trim(b.translation));
    if (tr == "none") {
        return inputValue;
    }
    if (tr == "fixed_value") {
        return b.translationValueNumber(0.0);
    }
    if (tr == "table" && !b.translationTable.empty()) {
        struct Pt { double x; double y; };
        std::vector<Pt> pts;
        for (const std::string& pairStr : ds::split(b.translationTable, ';', true)) {
            const auto kv = ds::split(pairStr, ',', true);
            if (kv.size() >= 2) {
                bool okX = false;
                bool okY = false;
                const double px = ds::parseDouble(ds::trim(kv[0]), &okX);
                const double py = ds::parseDouble(ds::trim(kv[1]), &okY);
                if (okX && okY) pts.push_back({px, py});
            }
        }
        if (pts.empty()) return inputValue;
        std::sort(pts.begin(), pts.end(), [](const Pt& a, const Pt& c) { return a.x < c.x; });
        if (inputValue <= pts.front().x) return pts.front().y;
        if (inputValue >= pts.back().x) return pts.back().y;
        for (size_t i = 1; i < pts.size(); ++i) {
            if (inputValue <= pts[i].x) {
                const double dx = pts[i].x - pts[i - 1].x;
                const double t = (dx > 1e-12) ? ((inputValue - pts[i - 1].x) / dx) : 0.0;
                return pts[i - 1].y + t * (pts[i].y - pts[i - 1].y);
            }
        }
        return pts.back().y;
    }

    // "linear" (default)
    double norm = (std::abs(inputMax - inputMin) > 1e-12)
        ? std::clamp((inputValue - inputMin) / (inputMax - inputMin), 0.0, 1.0)
        : 0.0;
    if (b.translationReverse) norm = 1.0 - norm;
    return b.translationOutputMin + norm * (b.translationOutputMax - b.translationOutputMin);
}

double LivePreviewEngine::combineModBehavior(const std::string& behavior, double baseValue, double incomingValue) {
    const std::string m = ds::toLowerAscii(ds::trim(behavior));
    if (m == "add") return baseValue + incomingValue;
    if (m == "multiply") return baseValue * incomingValue;
    return incomingValue;
}

void LivePreviewEngine::dispatchBindings(const ds::Uuid& /*sourceId*/,
                                         const std::vector<UiBinding>& bindings,
                                         double inputValue,
                                         double inputMin,
                                         double inputMax,
                                         bool isLoadPhase,
                                         std::unordered_set<ds::Uuid>& visited,
                                         int depth) {
    if (depth > kMaxBindingChainDepth) return;
    for (const UiBinding& b : bindings) {
        if (!b.enabled) continue;
        if (isLoadPhase && !b.triggerOnLoad) continue;
        applySingleBinding(b, inputValue, inputMin, inputMax, visited, depth);
    }
}

void LivePreviewEngine::applySingleBinding(const UiBinding& b,
                                           double inputValue,
                                           double inputMin,
                                           double inputMax,
                                           std::unordered_set<ds::Uuid>& visited,
                                           int depth) {
    const double val = evaluateTranslation(b, inputValue, inputMin, inputMax);
    const std::string type = ds::toLowerAscii(ds::trim(b.type));

    if (type == "control") {
        applyControlBinding(b, val, visited, depth);
    } else if (type == "amp" || type == "general") {
        applyGroupOrAmpBinding(b, val);
    } else if (type == "effect") {
        applyEffectBinding(b, val);
    } else if (type == "modulator") {
        applyModulatorBinding(b, val);
    }
}

void LivePreviewEngine::applyControlBinding(const UiBinding& b,
                                            double evaluatedValue,
                                            std::unordered_set<ds::Uuid>& visited,
                                            int depth) {
    if (!m_pm) return;
    const auto comps = orderedUiComponents();
    std::vector<const UiComponent*> targets;

    const std::string tagQuery = !b.controlTags.empty() ? b.controlTags
                               : (!b.tags.empty() ? b.tags : b.identifier);
    if (!tagQuery.empty()) {
        for (const UiComponent* c : comps) {
            if (c && hasMatchingTag(c->tags, c->name, tagQuery)) {
                targets.push_back(c);
            }
        }
    } else {
        const int idx = (b.controlIndex >= 0) ? b.controlIndex : b.position;
        if (idx >= 0 && idx < static_cast<int>(comps.size())) {
            targets.push_back(comps[static_cast<size_t>(idx)]);
        }
    }

    const std::string param = ds::toUpperAscii(ds::trim(b.parameter));
    for (const UiComponent* t : targets) {
        if (!t) continue;
        ControlLiveState& st = m_controlStates[t->id];
        if (param == "VISIBLE") {
            st.visible = (ds::toLowerAscii(b.translation) == "fixed_value")
                ? b.translationValueBool(evaluatedValue >= 0.5)
                : (evaluatedValue >= 0.5);
        } else if (param == "ENABLED") {
            st.enabled = (ds::toLowerAscii(b.translation) == "fixed_value")
                ? b.translationValueBool(evaluatedValue >= 0.5)
                : (evaluatedValue >= 0.5);
        } else if (param == "TEXT") {
            st.hasLabelTextOverride = true;
            if (ds::toLowerAscii(b.translation) == "fixed_value") {
                st.labelText = b.translationValue;
            } else {
                st.labelText = ds::formatNumberCompact(evaluatedValue, 2);
            }
        } else if (param == "VALUE") {
            if (visited.contains(t->id) || depth >= kMaxBindingChainDepth) continue;
            visited.insert(t->id);
            if (t->type == "UiKnob" || t->type == "UiSlider") {
                const auto* ctrl = static_cast<const UiControlBase*>(t);
                const double nextVal = std::clamp(
                    combineModBehavior(b.modBehavior, st.value, evaluatedValue),
                    ctrl->minValue, ctrl->maxValue);
                st.value = nextVal;
                dispatchBindings(t->id, ctrl->bindings, nextVal, ctrl->minValue, ctrl->maxValue,
                                 false, visited, depth + 1);
            } else if (t->type == "UiButton") {
                const auto* btn = static_cast<const UiButton*>(t);
                if (!btn->states.empty()) {
                    const int nextIdx = std::clamp(static_cast<int>(std::llround(evaluatedValue)), 0,
                                                   static_cast<int>(btn->states.size()) - 1);
                    st.stateIndex = nextIdx;
                    dispatchBindings(t->id, btn->states[static_cast<size_t>(nextIdx)].bindings,
                                     static_cast<double>(nextIdx), 0.0,
                                     static_cast<double>(btn->states.size() - 1),
                                     false, visited, depth + 1);
                }
            } else if (t->type == "UiMenu") {
                const auto* menu = static_cast<const UiMenu*>(t);
                const int nextIdx = std::clamp(static_cast<int>(std::llround(evaluatedValue)), 1,
                                               std::max<int>(1, static_cast<int>(menu->optionItems.size())));
                st.selectedIndex = nextIdx;
                if (nextIdx >= 1 && nextIdx <= static_cast<int>(menu->optionItems.size())) {
                    dispatchBindings(t->id, menu->optionItems[static_cast<size_t>(nextIdx - 1)].bindings,
                                     static_cast<double>(nextIdx), 1.0,
                                     static_cast<double>(menu->optionItems.size()),
                                     false, visited, depth + 1);
                }
            }
            visited.erase(t->id);
        }
    }
    refreshDirtyFlag();
}

void LivePreviewEngine::applyGroupOrAmpBinding(const UiBinding& b, double evaluatedValue) {
    if (!m_pm) return;
    const std::string level = ds::toLowerAscii(ds::trim(b.level));
    const std::string param = ds::toUpperAscii(ds::trim(b.parameter));

    if (level == "instrument") {
        if (param == "AMP_VOLUME") {
            m_instrumentAmpGain = std::max(0.0, combineModBehavior(b.modBehavior, m_instrumentAmpGain, evaluatedValue));
            pushEffectiveMasterVolume();
            return;
        }
        if (param == "GLOBAL_TUNING") {
            const double base = m_pm->getAudioState()->getGlobalTuning();
            m_bindingGlobalTuning = combineModBehavior(b.modBehavior, base, evaluatedValue) - base;
            syncAllGroupNodeParams();
            return;
        }
    }

    const auto groups = orderedSampleGroups();
    std::vector<const SampleGroup*> targetGroups;
    const std::string tagQuery = !b.groupTags.empty() ? b.groupTags
                               : (!b.tags.empty() ? b.tags : b.identifier);
    if (level == "instrument" || b.level.empty()) {
        targetGroups = groups;
    } else if ((level == "tag" || !tagQuery.empty()) && !tagQuery.empty()) {
        for (const SampleGroup* sg : groups) {
            if (sg && hasMatchingTag(sg->tags, sg->customTags, tagQuery)) {
                targetGroups.push_back(sg);
            }
        }
    } else if (level == "group") {
        const int idx = (b.groupIndex >= 0) ? b.groupIndex : b.position;
        if (idx >= 0 && idx < static_cast<int>(groups.size())) {
            targetGroups.push_back(groups[static_cast<size_t>(idx)]);
        }
    }

    for (const SampleGroup* sg : targetGroups) {
        if (!sg) continue;
        GroupLiveOverride& ov = m_groupOverrides[sg->id];
        if (param == "ENABLED") {
            const bool flag = (ds::toLowerAscii(b.translation) == "fixed_value")
                ? b.translationValueBool(evaluatedValue >= 0.5)
                : (evaluatedValue >= 0.5);
            ov.enabled = flag;
        } else if (param == "AMP_VOLUME") {
            const double base = DecibelUtils::dbToLinear(sg->volume);
            ov.volumeLinear = std::max(0.0, combineModBehavior(b.modBehavior, base, evaluatedValue));
        } else if (param == "GROUP_TUNING") {
            ov.tuningSemitones = combineModBehavior(b.modBehavior, sg->tuning, evaluatedValue);
        } else if (param == "PAN") {
            const double norm = normalizeDsPan(evaluatedValue, b.translationOutputMin, b.translationOutputMax);
            ov.panNormalized = combineModBehavior(b.modBehavior,
                                                  normalizeDsPan(sg->pan, -100.0, 100.0), norm);
        } else if (param == "ENV_ATTACK") {
            ov.attack = std::max(0.0, combineModBehavior(b.modBehavior, sg->ampEnv.attack, evaluatedValue));
        } else if (param == "ENV_DECAY") {
            ov.decay = std::max(0.0, combineModBehavior(b.modBehavior, sg->ampEnv.decay, evaluatedValue));
        } else if (param == "ENV_SUSTAIN") {
            ov.sustain = std::clamp(combineModBehavior(b.modBehavior, sg->ampEnv.sustain, evaluatedValue), 0.0, 1.0);
        } else if (param == "ENV_RELEASE") {
            ov.release = std::max(0.0, combineModBehavior(b.modBehavior, sg->ampEnv.release, evaluatedValue));
        } else if (param == "GLIDE_TIME") {
            ov.glideTime = std::max(0.0, combineModBehavior(b.modBehavior, sg->glideTime, evaluatedValue));
        }
        syncGroupNodeParams(sg);
    }
}

void LivePreviewEngine::applyEffectBinding(const UiBinding& b, double evaluatedValue) {
    if (!m_pm) return;
    const std::string level = ds::toLowerAscii(ds::trim(b.level));
    const std::string param = ds::toUpperAscii(ds::trim(b.parameter));
    std::vector<const Node*> targetFx;

    const std::string tagQuery = !b.effectTags.empty() ? b.effectTags
                               : (!b.tags.empty() ? b.tags : b.identifier);
    if (!b.targetNodeId.isNull()) {
        if (const Node* direct = m_pm->getNode(b.targetNodeId)) {
            targetFx.push_back(direct);
        }
    }
    if (!targetFx.empty()) {
        // Direct node target resolved above.
    } else if (level == "group" || !b.groupTags.empty() || b.groupIndex >= 0) {
        const auto groups = orderedSampleGroups();
        std::vector<const SampleGroup*> matchingGroups;
        if (!b.groupTags.empty()) {
            for (const SampleGroup* sg : groups) {
                if (sg && hasMatchingTag(sg->tags, sg->customTags, b.groupTags)) matchingGroups.push_back(sg);
            }
        } else {
            const int gi = (b.groupIndex >= 0) ? b.groupIndex : 0;
            if (gi >= 0 && gi < static_cast<int>(groups.size())) {
                matchingGroups.push_back(groups[static_cast<size_t>(gi)]);
            }
        }
        const int ei = (b.effectIndex >= 0) ? b.effectIndex : b.position;
        for (const SampleGroup* sg : matchingGroups) {
            if (!sg) continue;
            if (!tagQuery.empty()) {
                for (const auto& fid : sg->insertEffects) {
                    if (const Node* fn = m_pm->getNode(fid); fn && hasMatchingTag(fn->tags, fn->name, tagQuery)) {
                        targetFx.push_back(fn);
                    }
                }
            } else if (ei >= 0 && ei < static_cast<int>(sg->insertEffects.size())) {
                if (const Node* fn = m_pm->getNode(sg->insertEffects[static_cast<size_t>(ei)])) {
                    targetFx.push_back(fn);
                }
            }
        }
    } else if ((level == "tag" || !tagQuery.empty()) && !tagQuery.empty()) {
        for (const auto& [nid, nptr] : m_pm->getAllNodes()) {
            (void)nid;
            if (nptr && hasMatchingTag(nptr->tags, nptr->name, tagQuery)) {
                targetFx.push_back(nptr.get());
            }
        }
    } else {
        const auto masterFx = orderedInstrumentEffects();
        const int targetPos = (b.effectIndex >= 0) ? b.effectIndex : b.position;
        int curPos = 0;
        for (const Node* fn : masterFx) {
            const int count = emittedEffectCount(fn);
            if (targetPos >= curPos && targetPos < curPos + std::max(1, count)) {
                targetFx.push_back(fn);
                break;
            }
            curPos += count;
        }
    }

    for (const Node* fx : targetFx) {
        if (!fx) continue;
        EffectLiveOverride& ov = m_effectOverrides[fx->id];
        if (param == "ENABLED") {
            ov.enabled = (ds::toLowerAscii(b.translation) == "fixed_value")
                ? b.translationValueBool(evaluatedValue >= 0.5)
                : (evaluatedValue >= 0.5);
        } else {
            ov.params[param] = evaluatedValue;
            if (m_vstManager) {
                m_vstManager->applyLiveEffectParameter(fx, param, evaluatedValue);
            }
        }
    }
}

void LivePreviewEngine::applyModulatorBinding(const UiBinding& b, double evaluatedValue) {
    if (!m_pm) return;
    const auto mods = orderedLfoNodes();
    std::vector<const LfoNode*> targets;

    const std::string tagQuery = !b.modulatorTags.empty() ? b.modulatorTags
                               : (!b.tags.empty() ? b.tags : b.identifier);
    if (!tagQuery.empty()) {
        for (const LfoNode* lfo : mods) {
            if (lfo && hasMatchingTag(lfo->tags, lfo->name, tagQuery)) targets.push_back(lfo);
        }
    } else {
        const int idx = (b.modulatorIndex >= 0) ? b.modulatorIndex : b.position;
        if (idx >= 0 && idx < static_cast<int>(mods.size())) {
            targets.push_back(mods[static_cast<size_t>(idx)]);
        }
    }

    const std::string param = ds::toUpperAscii(ds::trim(b.parameter));
    for (const LfoNode* lfo : targets) {
        if (!lfo) continue;
        ModulatorLiveOverride& ov = m_modulatorOverrides[lfo->id];
        if (param == "ENABLED") {
            ov.enabled = (ds::toLowerAscii(b.translation) == "fixed_value")
                ? b.translationValueBool(evaluatedValue >= 0.5)
                : (evaluatedValue >= 0.5);
        } else if (param == "FREQUENCY") {
            ov.frequency = std::max(0.0, combineModBehavior(b.modBehavior, lfo->frequency, evaluatedValue));
        } else if (param == "MOD_AMOUNT") {
            ov.modAmount = combineModBehavior(b.modBehavior, lfo->modAmount, evaluatedValue);
        } else if (param == "DELAY_TIME") {
            ov.delayTime = std::max(0.0, combineModBehavior(b.modBehavior, lfo->delayTime, evaluatedValue));
        }
    }
    if (m_syncLfosCallback) m_syncLfosCallback();
}

std::vector<const SampleGroup*> LivePreviewEngine::orderedSampleGroups() const {
    std::vector<const SampleGroup*> groups;
    if (!m_pm) return groups;
    for (const auto& [nid, nptr] : m_pm->getAllNodes()) {
        (void)nid;
        if (nptr && nptr->type == "SampleGroup" &&
            !static_cast<const SampleGroup*>(nptr.get())->isSynthContainer) {
            groups.push_back(static_cast<const SampleGroup*>(nptr.get()));
        }
    }
    std::sort(groups.begin(), groups.end(), [](const SampleGroup* a, const SampleGroup* c) {
        if (a->orderIndex != c->orderIndex) return a->orderIndex < c->orderIndex;
        return a->id.toString() < c->id.toString();
    });
    return groups;
}

std::vector<const Node*> LivePreviewEngine::orderedInstrumentEffects() const {
    if (!m_pm) return {};
    return GraphCompiler::compile(m_pm).masterEffects;
}

std::vector<const LfoNode*> LivePreviewEngine::orderedLfoNodes() const {
    std::vector<const LfoNode*> out;
    if (!m_pm) return out;
    for (const auto& [nid, nptr] : m_pm->getAllNodes()) {
        (void)nid;
        if (nptr && nptr->type == "Lfo") {
            out.push_back(static_cast<const LfoNode*>(nptr.get()));
        }
    }
    std::sort(out.begin(), out.end(), [](const LfoNode* a, const LfoNode* c) {
        if (a->orderIndex != c->orderIndex) return a->orderIndex < c->orderIndex;
        return a->id.toString() < c->id.toString();
    });
    return out;
}

std::vector<const UiComponent*> LivePreviewEngine::orderedUiComponents() const {
    std::vector<const UiComponent*> comps;
    if (!m_pm) return comps;
    for (const auto& [id, ptr] : m_pm->getAllUiComponents()) {
        (void)id;
        if (ptr) comps.push_back(ptr.get());
    }
    std::sort(comps.begin(), comps.end(), [](const UiComponent* a, const UiComponent* c) {
        if (a->zIndex != c->zIndex) return a->zIndex < c->zIndex;
        return a->id.toString() < c->id.toString();
    });
    return comps;
}

void LivePreviewEngine::syncGroupNodeParams(const SampleGroup* sg) const {
    if (!sg || !m_audioEngine || !m_audioEngine->getAudioState()) return;
    GlobalAudioState* gs = m_audioEngine->getAudioState();
    const int blockIdx = gs->getOrAllocateBlock(sg->id.fastId());
    if (blockIdx < 0 || blockIdx >= GlobalAudioState::MAX_NODES) return;

    double volLin = DecibelUtils::dbToLinear(sg->volume);
    double tuning = sg->tuning + effectiveGlobalTuning();
    double panNorm = normalizeDsPan(sg->pan, -100.0, 100.0);

    if (m_active) {
        if (const auto it = m_groupOverrides.find(sg->id); it != m_groupOverrides.end()) {
            const GroupLiveOverride& ov = it->second;
            if (ov.volumeLinear.has_value()) volLin = *ov.volumeLinear;
            if (ov.tuningSemitones.has_value()) tuning = *ov.tuningSemitones + effectiveGlobalTuning();
            if (ov.panNormalized.has_value()) panNorm = *ov.panNormalized;
        }
    }

    gs->nodeParams[blockIdx].volume.store(static_cast<float>(volLin), std::memory_order_relaxed);
    gs->nodeParams[blockIdx].pitchOffset.store(static_cast<float>(tuning), std::memory_order_relaxed);
    gs->nodeParams[blockIdx].pan.store(static_cast<float>(panNorm), std::memory_order_relaxed);

    for (const auto& fxId : sg->insertEffects) {
        const Node* fxNode = m_pm ? m_pm->getNode(fxId) : nullptr;
        if (!fxNode || fxNode->type != "Filter" || fxNode->bypassed) continue;
        const auto* fn = static_cast<const FilterNode*>(fxNode);
        float cut = static_cast<float>(fn->cutoff);
        float res = static_cast<float>(fn->resonance);
        if (m_active) {
            if (const auto fxIt = m_effectOverrides.find(fxId); fxIt != m_effectOverrides.end()) {
                if (const auto c = fxIt->second.params.find("FX_FILTER_FREQUENCY");
                    c != fxIt->second.params.end()) {
                    cut = static_cast<float>(c->second);
                }
                if (const auto r = fxIt->second.params.find("FX_FILTER_RESONANCE");
                    r != fxIt->second.params.end()) {
                    res = static_cast<float>(r->second);
                }
            }
        }
        gs->nodeParams[blockIdx].cutoff.store(cut, std::memory_order_relaxed);
        gs->nodeParams[blockIdx].resonance.store(res, std::memory_order_relaxed);
        break;
    }
}

void LivePreviewEngine::syncAllGroupNodeParams() const {
    for (const SampleGroup* sg : orderedSampleGroups()) {
        syncGroupNodeParams(sg);
    }
}

void LivePreviewEngine::pushEffectiveMasterVolume() const {
    if (!m_audioEngine) return;
    const double groupGlobalDb = m_pm ? m_pm->getAudioState()->getGlobalVolume() : 0.0;
    AudioMessage msg{};
    msg.type = AudioCommandType::SetMasterVolume;
    msg.value = static_cast<float>(DecibelUtils::dbToLinear(groupGlobalDb + m_liveMasterVolumeDb) * m_instrumentAmpGain);
    m_audioEngine->pushCommand(msg);
}
