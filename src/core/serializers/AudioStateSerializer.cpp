#include "AudioStateSerializer.h"

#include "../models/ProjectStates.h"

nlohmann::json AudioStateSerializer::serialize(const AudioStateModel* audioState) {
    nlohmann::json state = nlohmann::json::object();

    state["globalVolume"] = audioState->getGlobalVolume();
    state["globalPan"] = audioState->getGlobalPan();
    state["globalTuning"] = audioState->getGlobalTuning();
    state["editorBpm"] = audioState->getEditorBpm();

    nlohmann::json globalLfosArray = nlohmann::json::array();
    for (const auto& lfo : audioState->getGlobalLfos()) {
        globalLfosArray.push_back(lfo.toJson());
    }
    state["globalLfos"] = std::move(globalLfosArray);

    nlohmann::json masterEffectsArray = nlohmann::json::array();
    for (const auto& fx : audioState->getMasterEffects()) {
        masterEffectsArray.push_back(fx.toString());
    }
    state["masterEffects"] = std::move(masterEffectsArray);

    nlohmann::json midiArray = nlohmann::json::array();
    for (const auto& mb : audioState->getMidiBindings()) {
        midiArray.push_back(mb.toJson());
    }
    state["midiBindings"] = std::move(midiArray);

    nlohmann::json seqArray = nlohmann::json::array();
    for (const auto& seq : audioState->getNoteSequences()) {
        seqArray.push_back(seq.toJson());
    }
    state["noteSequences"] = std::move(seqArray);

    nlohmann::json tagPolyObj = nlohmann::json::object();
    for (const auto& [k, v] : audioState->getTagPolyphony()) {
        tagPolyObj[k] = v;
    }
    state["tagPolyphony"] = std::move(tagPolyObj);

    nlohmann::json kbColorsArray = nlohmann::json::array();
    for (const auto& kc : audioState->getKeyboardColors()) {
        kbColorsArray.push_back(kc.toJson());
    }
    state["keyboardColors"] = std::move(kbColorsArray);

    nlohmann::json macrosArray = nlohmann::json::array();
    for (const auto& m : audioState->getGlobalMacros()) {
        macrosArray.push_back(m.toJson());
    }
    state["globalMacros"] = std::move(macrosArray);

    return state;
}

void AudioStateSerializer::deserialize(AudioStateModel* audioState, const nlohmann::json& json) {
    if (!json.is_object()) return;

    if (json.contains("globalVolume")) audioState->setGlobalVolume(json.value("globalVolume", 0.0));
    if (json.contains("globalPan")) audioState->setGlobalPan(json.value("globalPan", 0.0));
    if (json.contains("globalTuning")) audioState->setGlobalTuning(json.value("globalTuning", 0.0));
    if (json.contains("editorBpm")) audioState->setEditorBpm(json.value("editorBpm", 120.0));

    if (json.contains("globalLfos") && json["globalLfos"].is_array()) {
        std::vector<LFO> lfos;
        for (const auto& item : json["globalLfos"]) {
            lfos.push_back(LFO::fromJson(item));
        }
        audioState->setGlobalLfos(lfos);
    }

    if (json.contains("masterEffects") && json["masterEffects"].is_array()) {
        std::vector<ds::Uuid> fxs;
        for (const auto& item : json["masterEffects"]) {
            if (item.is_string()) {
                const auto u = ds::Uuid::fromString(item.get<std::string>());
                if (!u.isNull()) fxs.push_back(u);
            }
        }
        audioState->setMasterEffects(fxs);
    }

    if (json.contains("midiBindings") && json["midiBindings"].is_array()) {
        std::vector<MidiBinding> binds;
        for (const auto& item : json["midiBindings"]) {
            binds.push_back(MidiBinding::fromJson(item));
        }
        audioState->setMidiBindings(binds);
    }

    if (json.contains("noteSequences") && json["noteSequences"].is_array()) {
        std::vector<NoteSequence> seqs;
        for (const auto& item : json["noteSequences"]) {
            seqs.push_back(NoteSequence::fromJson(item));
        }
        audioState->setNoteSequences(seqs);
    }

    if (json.contains("tagPolyphony") && json["tagPolyphony"].is_object()) {
        std::unordered_map<std::string, int> tagMap;
        for (auto it = json["tagPolyphony"].begin(); it != json["tagPolyphony"].end(); ++it) {
            if (it.value().is_number_integer()) {
                tagMap[it.key()] = it.value().get<int>();
            }
        }
        audioState->setTagPolyphony(tagMap);
    }

    if (json.contains("keyboardColors") && json["keyboardColors"].is_array()) {
        std::vector<KeyboardColor> colors;
        for (const auto& item : json["keyboardColors"]) {
            colors.push_back(KeyboardColor::fromJson(item));
        }
        audioState->setKeyboardColors(colors);
    }

    if (json.contains("globalMacros") && json["globalMacros"].is_array()) {
        std::vector<GlobalMacro> macros;
        for (const auto& item : json["globalMacros"]) {
            macros.push_back(GlobalMacro::fromJson(item));
        }
        audioState->setGlobalMacros(macros);
    }
}
