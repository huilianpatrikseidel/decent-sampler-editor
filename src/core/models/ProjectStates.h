#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "../CoreLibExport.h"
#include "AudioNodes.h"
#include "SequenceStructures.h"

struct GlobalMacro {
    ds::Uuid id;
    std::string name = "Macro";
    double value = 0.5;

    GlobalMacro() : id(ds::Uuid::createUuid()) {}

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"id", id.toString(false)},
            {"name", name},
            {"value", value}
        };
    }

    [[nodiscard]] static GlobalMacro fromJson(const nlohmann::json& obj) {
        GlobalMacro m;
        if (!obj.is_object()) return m;
        if (obj.contains("id") && obj["id"].is_string()) {
            const auto parsed = ds::Uuid::fromString(obj["id"].get<std::string>());
            if (!parsed.isNull()) m.id = parsed;
        }
        m.name = obj.value("name", std::string("Macro"));
        m.value = obj.value("value", 0.5);
        return m;
    }
};

enum class BgMode {
    Stretch,
    Center,
    Absolute,
    TopLeft
};

struct MidiBinding {
    int ccNumber = 1;
    std::string type = "effect";
    int position = 0;
    std::string parameter = "FX_FILTER_FREQUENCY";
    std::string translation = "linear";
    double outputMin = 0.0;
    double outputMax = 1.0;

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"ccNumber", ccNumber},
            {"type", type},
            {"position", position},
            {"parameter", parameter},
            {"translation", translation},
            {"outputMin", outputMin},
            {"outputMax", outputMax}
        };
    }

    [[nodiscard]] static MidiBinding fromJson(const nlohmann::json& obj) {
        MidiBinding b;
        if (!obj.is_object()) return b;
        b.ccNumber = obj.value("ccNumber", 1);
        b.type = obj.value("type", std::string("effect"));
        b.position = obj.value("position", 0);
        b.parameter = obj.value("parameter", std::string("FX_FILTER_FREQUENCY"));
        b.translation = obj.value("translation", std::string("linear"));
        b.outputMin = obj.value("outputMin", 0.0);
        b.outputMax = obj.value("outputMax", 1.0);
        return b;
    }
};

struct KeyboardColor {
    int loNote = 0;
    int hiNote = 127;
    std::string color = "FF000000";

    [[nodiscard]] nlohmann::json toJson() const {
        return {
            {"loNote", loNote},
            {"hiNote", hiNote},
            {"color", color}
        };
    }

    [[nodiscard]] static KeyboardColor fromJson(const nlohmann::json& obj) {
        KeyboardColor kc;
        if (!obj.is_object()) return kc;
        kc.loNote = obj.value("loNote", 0);
        kc.hiNote = obj.value("hiNote", 127);
        kc.color = obj.value("color", std::string("FF000000"));
        return kc;
    }
};

class CORELIB_EXPORT UiStateModel {
public:
    UiStateModel() = default;

    [[nodiscard]] int getWidth() const noexcept { return m_width; }
    void setWidth(int w);

    [[nodiscard]] int getHeight() const noexcept { return m_height; }
    void setHeight(int h);

    void clear();

    [[nodiscard]] const std::string& getBgImage() const noexcept { return m_bgImage; }
    void setBgImage(const std::string& path);

    [[nodiscard]] BgMode getBgMode() const noexcept { return m_bgMode; }
    void setBgMode(BgMode mode);

    [[nodiscard]] const std::string& getBgColorHex() const noexcept { return m_bgColorHex; }
    void setBgColorHex(const std::string& hex);

    [[nodiscard]] const std::string& getCoverArt() const noexcept { return m_coverArt; }
    void setCoverArt(const std::string& path);

    [[nodiscard]] const std::string& getLayoutMode() const noexcept { return m_layoutMode; }
    void setLayoutMode(const std::string& mode);

    [[nodiscard]] const std::vector<std::string>& getTabNames() const noexcept { return m_tabNames; }
    void setTabNames(std::vector<std::string> tabs);
    [[nodiscard]] const std::string& getActiveTabName() const noexcept { return m_activeTabName; }
    void setActiveTabName(const std::string& name);

    void setViewport(double x, double y, double zoom);
    void getViewport(double& x, double& y, double& zoom) const noexcept;

    ds::Signal<int, int> onCanvasSizeChanged;
    ds::Signal<const std::string&> onBgImageChanged;
    ds::Signal<BgMode> onBgModeChanged;
    ds::Signal<double, double, double> onViewportChanged;
    ds::Signal<> onStateModified;

private:
    int m_width = 812;
    int m_height = 375;
    std::string m_bgImage;
    std::string m_bgColorHex;
    std::string m_coverArt;
    std::string m_layoutMode = "relative";
    std::vector<std::string> m_tabNames = {"main"};
    std::string m_activeTabName = "main";
    BgMode m_bgMode = BgMode::TopLeft;
    double m_viewportX = 0.0;
    double m_viewportY = 0.0;
    double m_viewportZoom = 1.0;
};

class CORELIB_EXPORT AudioStateModel {
public:
    AudioStateModel() = default;

    [[nodiscard]] double getGlobalVolume() const noexcept { return m_globalVolume; }
    void setGlobalVolume(double v);

    [[nodiscard]] double getGlobalPan() const noexcept { return m_globalPan; }
    void setGlobalPan(double p);

    void clear();

    [[nodiscard]] double getGlobalTuning() const noexcept { return m_globalTuning; }
    void setGlobalTuning(double t);

    [[nodiscard]] double getEditorBpm() const noexcept { return m_editorBpm; }
    void setEditorBpm(double bpm);

    [[nodiscard]] const std::vector<LFO>& getGlobalLfos() const noexcept { return m_globalLfos; }
    void setGlobalLfos(const std::vector<LFO>& lfos);
    void addGlobalLfo(const LFO& lfo);
    void removeGlobalLfo(const ds::Uuid& id);
    void updateGlobalLfo(const ds::Uuid& id, const LFO& lfo);

    [[nodiscard]] const std::vector<ds::Uuid>& getMasterEffects() const noexcept { return m_masterEffects; }
    void setMasterEffects(const std::vector<ds::Uuid>& fx);

    [[nodiscard]] const std::vector<MidiBinding>& getMidiBindings() const noexcept { return m_midiBindings; }
    void setMidiBindings(const std::vector<MidiBinding>& bindings);

    [[nodiscard]] const std::vector<NoteSequence>& getNoteSequences() const noexcept { return m_noteSequences; }
    void setNoteSequences(const std::vector<NoteSequence>& seqs);

    [[nodiscard]] const std::unordered_map<std::string, int>& getTagPolyphony() const noexcept { return m_tagPolyphony; }
    void setTagPolyphony(const std::unordered_map<std::string, int>& tags);
    void setSingleTagPolyphony(const std::string& tag, int polyphony);

    [[nodiscard]] const std::vector<KeyboardColor>& getKeyboardColors() const noexcept { return m_keyboardColors; }
    void setKeyboardColors(const std::vector<KeyboardColor>& colors);

    [[nodiscard]] const std::vector<GlobalMacro>& getGlobalMacros() const noexcept { return m_globalMacros; }
    void setGlobalMacros(const std::vector<GlobalMacro>& macros);
    void addGlobalMacro(const GlobalMacro& macro);
    void removeGlobalMacro(const ds::Uuid& id);
    void updateGlobalMacro(const ds::Uuid& id, const GlobalMacro& macro);

    ds::Signal<> onGlobalLfoChanged;
    ds::Signal<> onMasterEffectsChanged;
    ds::Signal<> onGlobalMacrosChanged;
    ds::Signal<> onAudioStateModified;

private:
    double m_globalVolume = 0.0;
    double m_globalPan = 0.0;
    double m_globalTuning = 0.0;

    std::vector<LFO> m_globalLfos;
    std::vector<ds::Uuid> m_masterEffects;
    std::vector<MidiBinding> m_midiBindings;
    std::vector<NoteSequence> m_noteSequences;
    std::unordered_map<std::string, int> m_tagPolyphony;
    std::vector<KeyboardColor> m_keyboardColors;
    std::vector<GlobalMacro> m_globalMacros;
    double m_editorBpm = 120.0;
};
