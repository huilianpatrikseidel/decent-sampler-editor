#include "ProjectStates.h"

#include <algorithm>

// ---------------------------------------------------------
// UiStateModel
// ---------------------------------------------------------

void UiStateModel::clear() {
    m_width = 812;
    m_height = 375;
    m_bgImage.clear();
    m_bgColorHex.clear();
    m_coverArt.clear();
    m_layoutMode = "relative";
    m_tabNames = {"main"};
    m_activeTabName = "main";
    m_bgMode = BgMode::TopLeft;
    m_viewportX = 0.0;
    m_viewportY = 0.0;
    m_viewportZoom = 1.0;
    onCanvasSizeChanged.emit(m_width, m_height);
    onBgImageChanged.emit(m_bgImage);
    onBgModeChanged.emit(m_bgMode);
    onViewportChanged.emit(m_viewportX, m_viewportY, m_viewportZoom);
    onStateModified.emit();
}

void UiStateModel::setWidth(int w) {
    if (m_width != w) {
        m_width = w;
        onCanvasSizeChanged.emit(m_width, m_height);
        onStateModified.emit();
    }
}

void UiStateModel::setHeight(int h) {
    if (m_height != h) {
        m_height = h;
        onCanvasSizeChanged.emit(m_width, m_height);
        onStateModified.emit();
    }
}

void UiStateModel::setBgImage(const std::string& path) {
    if (m_bgImage != path) {
        m_bgImage = path;
        onBgImageChanged.emit(m_bgImage);
        onStateModified.emit();
    }
}

void UiStateModel::setBgMode(BgMode mode) {
    if (m_bgMode != mode) {
        m_bgMode = mode;
        onBgModeChanged.emit(mode);
        onStateModified.emit();
    }
}

void UiStateModel::setBgColorHex(const std::string& hex) {
    if (m_bgColorHex != hex) {
        m_bgColorHex = hex;
        onStateModified.emit();
    }
}

void UiStateModel::setCoverArt(const std::string& path) {
    if (m_coverArt != path) {
        m_coverArt = path;
        onStateModified.emit();
    }
}

void UiStateModel::setLayoutMode(const std::string& mode) {
    if (m_layoutMode != mode) {
        m_layoutMode = mode;
        onStateModified.emit();
    }
}

void UiStateModel::setTabNames(std::vector<std::string> tabs) {
    if (tabs.empty()) tabs.push_back("main");
    if (m_tabNames != tabs) {
        m_tabNames = std::move(tabs);
        if (std::find(m_tabNames.begin(), m_tabNames.end(), m_activeTabName) == m_tabNames.end()) {
            m_activeTabName = m_tabNames.front();
        }
        onStateModified.emit();
    }
}

void UiStateModel::setActiveTabName(const std::string& name) {
    if (!name.empty() && m_activeTabName != name) {
        if (std::find(m_tabNames.begin(), m_tabNames.end(), name) == m_tabNames.end()) {
            m_tabNames.push_back(name);
        }
        m_activeTabName = name;
        onStateModified.emit();
    }
}

void UiStateModel::setViewport(double x, double y, double zoom) {
    if (m_viewportX != x || m_viewportY != y || m_viewportZoom != zoom) {
        m_viewportX = x;
        m_viewportY = y;
        m_viewportZoom = zoom;
        onViewportChanged.emit(x, y, zoom);
        onStateModified.emit();
    }
}

void UiStateModel::getViewport(double& x, double& y, double& zoom) const noexcept {
    x = m_viewportX;
    y = m_viewportY;
    zoom = m_viewportZoom;
}

// ---------------------------------------------------------
// AudioStateModel
// ---------------------------------------------------------

void AudioStateModel::clear() {
    m_globalVolume = 0.0;
    m_globalPan = 0.0;
    m_globalTuning = 0.0;
    m_globalLfos.clear();
    m_masterEffects.clear();
    m_midiBindings.clear();
    m_noteSequences.clear();
    m_tagPolyphony.clear();
    m_keyboardColors.clear();
    m_globalMacros.clear();
    m_editorBpm = 120.0;

    onGlobalLfoChanged.emit();
    onMasterEffectsChanged.emit();
    onGlobalMacrosChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::setGlobalVolume(double v) {
    if (m_globalVolume != v) {
        m_globalVolume = v;
        onAudioStateModified.emit();
    }
}

void AudioStateModel::setGlobalPan(double p) {
    if (m_globalPan != p) {
        m_globalPan = p;
        onAudioStateModified.emit();
    }
}

void AudioStateModel::setGlobalTuning(double t) {
    if (m_globalTuning != t) {
        m_globalTuning = t;
        onAudioStateModified.emit();
    }
}

void AudioStateModel::setEditorBpm(double bpm) {
    if (m_editorBpm != bpm) {
        m_editorBpm = bpm;
        onAudioStateModified.emit();
    }
}

void AudioStateModel::setGlobalLfos(const std::vector<LFO>& lfos) {
    m_globalLfos = lfos;
    onGlobalLfoChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::addGlobalLfo(const LFO& lfo) {
    m_globalLfos.push_back(lfo);
    onGlobalLfoChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::removeGlobalLfo(const ds::Uuid& id) {
    const size_t removed = std::erase_if(m_globalLfos, [&](const LFO& lfo) { return lfo.id == id; });
    if (removed > 0) {
        onGlobalLfoChanged.emit();
        onAudioStateModified.emit();
    }
}

void AudioStateModel::updateGlobalLfo(const ds::Uuid& id, const LFO& lfo) {
    for (auto& existing : m_globalLfos) {
        if (existing.id == id) {
            existing = lfo;
            onGlobalLfoChanged.emit();
            onAudioStateModified.emit();
            return;
        }
    }
}

void AudioStateModel::setMasterEffects(const std::vector<ds::Uuid>& fx) {
    m_masterEffects = fx;
    onMasterEffectsChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::setMidiBindings(const std::vector<MidiBinding>& bindings) {
    m_midiBindings = bindings;
    onAudioStateModified.emit();
}

void AudioStateModel::setNoteSequences(const std::vector<NoteSequence>& seqs) {
    m_noteSequences = seqs;
    onAudioStateModified.emit();
}

void AudioStateModel::setTagPolyphony(const std::unordered_map<std::string, int>& tags) {
    m_tagPolyphony = tags;
    onAudioStateModified.emit();
}

void AudioStateModel::setSingleTagPolyphony(const std::string& tag, int polyphony) {
    m_tagPolyphony[tag] = polyphony;
    onAudioStateModified.emit();
}

void AudioStateModel::setKeyboardColors(const std::vector<KeyboardColor>& colors) {
    m_keyboardColors = colors;
    onAudioStateModified.emit();
}

void AudioStateModel::setGlobalMacros(const std::vector<GlobalMacro>& macros) {
    m_globalMacros = macros;
    onGlobalMacrosChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::addGlobalMacro(const GlobalMacro& macro) {
    m_globalMacros.push_back(macro);
    onGlobalMacrosChanged.emit();
    onAudioStateModified.emit();
}

void AudioStateModel::removeGlobalMacro(const ds::Uuid& id) {
    const size_t removed = std::erase_if(m_globalMacros, [&](const GlobalMacro& m) { return m.id == id; });
    if (removed > 0) {
        onGlobalMacrosChanged.emit();
        onAudioStateModified.emit();
    }
}

void AudioStateModel::updateGlobalMacro(const ds::Uuid& id, const GlobalMacro& macro) {
    for (auto& existing : m_globalMacros) {
        if (existing.id == id) {
            existing = macro;
            onGlobalMacrosChanged.emit();
            onAudioStateModified.emit();
            return;
        }
    }
}
