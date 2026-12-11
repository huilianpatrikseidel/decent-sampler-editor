#include "ModifyPropertyCommand.h"

ModifyPropertyCommand::ModifyPropertyCommand(ProjectManager* pm, const ds::Uuid& nodeId,
                                             const std::string& propertyPath,
                                             nlohmann::json oldVal, nlohmann::json newVal)
    : ds::UndoCommand("Change " + propertyPath),
      m_pm(pm),
      m_nodeId(nodeId),
      m_propertyPath(propertyPath),
      m_oldVal(std::move(oldVal)),
      m_newVal(std::move(newVal)) {}

void ModifyPropertyCommand::undo() { applyValue(m_oldVal); }
void ModifyPropertyCommand::redo() { applyValue(m_newVal); }

void ModifyPropertyCommand::applyValue(const nlohmann::json& val) {
    Node* node = m_pm->getNode(m_nodeId);
    if (!node) return;

    if (m_propertyPath.empty()) {
        node->loadFromJson(val);
    } else if (m_propertyPath == "name") {
        node->name = val.get<std::string>();
    } else if (m_propertyPath == "bypassed") {
        node->bypassed = val.get<bool>();
    } else if (m_propertyPath == "muted") {
        node->muted = val.get<bool>();
    } else if (m_propertyPath == "soloed") {
        node->soloed = val.get<bool>();
    } else if (m_propertyPath == "tags") {
        node->tags = val.get<std::string>();
    } else if (m_propertyPath == "parentGroupId") {
        node->parentGroupId = val.is_string() ? ds::Uuid::fromString(val.get<std::string>()) : ds::Uuid{};
    } else if (node->type == "SampleGroup") {
        auto* sg = static_cast<SampleGroup*>(node);
        if (m_propertyPath == "volume") sg->volume = val.get<double>();
        else if (m_propertyPath == "pan") sg->pan = val.get<double>();
        else if (m_propertyPath == "tuning") sg->tuning = val.get<double>();
        else if (m_propertyPath == "ampEnv") sg->ampEnv = ADSR::fromJson(val);
        else if (m_propertyPath == "modEnv") sg->modEnv = ADSR::fromJson(val);
        else if (m_propertyPath == "trigger") sg->trigger = val.get<std::string>();
        else if (m_propertyPath == "seqMode") sg->seqMode = val.get<std::string>();
        else if (m_propertyPath == "loCC64") sg->loCC64 = val.get<int>();
        else if (m_propertyPath == "hiCC64") sg->hiCC64 = val.get<int>();
        else if (m_propertyPath == "legatoEnabled") sg->legatoEnabled = val.get<bool>();
        else if (m_propertyPath == "glideTime") sg->glideTime = val.get<double>();
        else if (m_propertyPath == "glideMode") sg->glideMode = val.get<std::string>();
        else if (m_propertyPath == "ampVelTrack") sg->ampVelTrack = val.get<double>();
        else if (m_propertyPath == "pitchKeyTrack") sg->pitchKeyTrack = val.get<double>();
        else if (m_propertyPath == "customTags") {
            sg->customTags = val.get<std::string>();
            sg->tags = sg->customTags;
        }
        else if (m_propertyPath == "silencedByTags") sg->silencedByTags = val.get<std::string>();
        else if (m_propertyPath == "silencingMode") sg->silencingMode = val.get<std::string>();
        else if (m_propertyPath == "isOscillator") sg->isOscillator = val.get<bool>();
        else if (m_propertyPath == "oscEnabled") sg->oscEnabled = val.get<bool>();
        else if (m_propertyPath == "filterEnabled") sg->filterEnabled = val.get<bool>();
        else if (m_propertyPath == "filterType") sg->filterType = val.get<std::string>();
        else if (m_propertyPath == "filterCutoff") sg->filterCutoff = val.get<double>();
        else if (m_propertyPath == "filterResonance") sg->filterResonance = val.get<double>();
        else if (m_propertyPath == "filterEnvDepth") sg->filterEnvDepth = val.get<double>();
        else if (m_propertyPath == "filterKeyTrack") sg->filterKeyTrack = val.get<double>();
        else if (m_propertyPath == "outputBusId") sg->outputBusId = ds::Uuid::fromString(val.get<std::string>());
        else if (m_propertyPath == "oscParams") sg->oscParams = OscillatorParams::fromJson(val);
        else if (m_propertyPath == "routings" && val.is_array()) {
            sg->routings.clear();
            for (const auto& item : val) sg->routings.push_back(ModRouting::fromJson(item));
        } else if (m_propertyPath == "insertEffects" && val.is_array()) {
            sg->insertEffects.clear();
            for (const auto& item : val) {
                if (item.is_string()) {
                    const auto u = ds::Uuid::fromString(item.get<std::string>());
                    if (!u.isNull()) sg->insertEffects.push_back(u);
                }
            }
        }
    } else if (node->type == "Bus") {
        auto* bus = static_cast<BusNode*>(node);
        if (m_propertyPath == "volume") bus->volume = val.get<double>();
        else if (m_propertyPath == "auxOutputTarget") bus->auxOutputTarget = val.get<std::string>();
        else if (m_propertyPath == "busIndex") bus->busIndex = val.get<int>();
        else if (m_propertyPath == "outputBusId") bus->outputBusId = ds::Uuid::fromString(val.get<std::string>());
        else if (m_propertyPath == "insertEffects" && val.is_array()) {
            bus->insertEffects.clear();
            for (const auto& item : val) {
                if (item.is_string()) {
                    const auto u = ds::Uuid::fromString(item.get<std::string>());
                    if (!u.isNull()) bus->insertEffects.push_back(u);
                }
            }
        }
    } else if (node->type == "Delay") {
        auto* d = static_cast<DelayNode*>(node);
        if (m_propertyPath == "time") d->time = val.get<double>();
        else if (m_propertyPath == "feedback") d->feedback = val.get<double>();
        else if (m_propertyPath == "wetLevel") d->wetLevel = val.get<double>();
        else if (m_propertyPath == "stereoOffset") d->stereoOffset = val.get<double>();
    } else if (node->type == "Reverb") {
        auto* r = static_cast<ReverbNode*>(node);
        if (m_propertyPath == "size") r->size = val.get<double>();
        else if (m_propertyPath == "damp") r->damp = val.get<double>();
        else if (m_propertyPath == "wetLevel") r->wetLevel = val.get<double>();
        else if (m_propertyPath == "irPath") r->irPath = val.get<std::string>();
    } else if (node->type == "Filter") {
        auto* f = static_cast<FilterNode*>(node);
        if (m_propertyPath == "cutoff") f->cutoff = val.get<double>();
        else if (m_propertyPath == "resonance") f->resonance = val.get<double>();
        else if (m_propertyPath == "filterType") f->filterType = val.get<std::string>();
    } else if (node->type == "Chorus") {
        auto* c = static_cast<ChorusNode*>(node);
        if (m_propertyPath == "rate") c->rate = val.get<double>();
        else if (m_propertyPath == "depth") c->depth = val.get<double>();
        else if (m_propertyPath == "mix") c->mix = val.get<double>();
    } else if (node->type == "Gain") {
        auto* g = static_cast<GainNode*>(node);
        if (m_propertyPath == "level") g->level = val.get<double>();
        else if (m_propertyPath == "levelUnit") g->levelUnit = val.get<std::string>();
    } else if (node->type == "Phaser") {
        auto* p = static_cast<PhaserNode*>(node);
        if (m_propertyPath == "mix") p->mix = val.get<double>();
        else if (m_propertyPath == "modDepth") p->modDepth = val.get<double>();
        else if (m_propertyPath == "modRate") p->modRate = val.get<double>();
        else if (m_propertyPath == "centerFrequency") p->centerFrequency = val.get<double>();
        else if (m_propertyPath == "feedback") p->feedback = val.get<double>();
    } else if (node->type == "PitchShifter") {
        auto* p = static_cast<PitchShifterNode*>(node);
        if (m_propertyPath == "pitchShift") p->pitchShift = val.get<double>();
        else if (m_propertyPath == "mix") p->mix = val.get<double>();
    } else if (node->type == "WaveFolder") {
        auto* w = static_cast<WaveFolderNode*>(node);
        if (m_propertyPath == "drive") w->drive = val.get<double>();
        else if (m_propertyPath == "threshold") w->threshold = val.get<double>();
    } else if (node->type == "WaveShaper") {
        auto* w = static_cast<WaveShaperNode*>(node);
        if (m_propertyPath == "drive") w->drive = val.get<double>();
        else if (m_propertyPath == "driveBoost") w->driveBoost = val.get<double>();
        else if (m_propertyPath == "outputLevel") w->outputLevel = val.get<double>();
        else if (m_propertyPath == "highQuality") w->highQuality = val.get<bool>();
    } else if (node->type == "StereoSimulator") {
        auto* s = static_cast<StereoSimulatorNode*>(node);
        if (m_propertyPath == "algorithm") s->algorithm = val.get<std::string>();
        else if (m_propertyPath == "width") s->width = val.get<double>();
        else if (m_propertyPath == "delayTime") s->delayTime = val.get<double>();
        else if (m_propertyPath == "modRate") s->modRate = val.get<double>();
        else if (m_propertyPath == "modDepth") s->modDepth = val.get<double>();
    } else if (node->type == "BitCrusher") {
        auto* b = static_cast<BitCrusherNode*>(node);
        if (m_propertyPath == "bitDepth") b->bitDepth = val.get<int>();
        else if (m_propertyPath == "sampleRateReduction") b->sampleRateReduction = val.get<int>();
        else if (m_propertyPath == "mix") b->mix = val.get<double>();
    } else if (node->type == "Equalizer") {
        auto* eq = static_cast<EqualizerNode*>(node);
        if (m_propertyPath == "bands" && val.is_array()) {
            eq->bands.clear();
            for (const auto& item : val) eq->bands.push_back(EqBand::fromJson(item));
        }
    } else if (node->type == "Compressor") {
        auto* comp = static_cast<CompressorNode*>(node);
        if (m_propertyPath == "threshold") comp->threshold = val.get<double>();
        else if (m_propertyPath == "ratio") comp->ratio = val.get<double>();
        else if (m_propertyPath == "attack") comp->attack = val.get<double>();
        else if (m_propertyPath == "release") comp->release = val.get<double>();
        else if (m_propertyPath == "inputGain") comp->inputGain = val.get<double>();
        else if (m_propertyPath == "outputGain") comp->outputGain = val.get<double>();
        else if (m_propertyPath == "autoBypass") comp->autoBypass = val.get<bool>();
    } else if (node->type == "MasterOutput") {
        auto* mo = static_cast<MasterOutputNode*>(node);
        if (m_propertyPath == "masterVolume") mo->masterVolume = val.get<double>();
        else if (m_propertyPath == "masterPan") mo->masterPan = val.get<double>();
    } else if (node->type == "AuxOutput") {
        auto* ao = static_cast<AuxOutputNode*>(node);
        if (m_propertyPath == "outputIndex") ao->outputIndex = val.get<int>();
        else if (m_propertyPath == "volume") ao->volume = val.get<double>();
    } else if (node->type == "Subgraph") {
        auto* sg = static_cast<SubgraphNode*>(node);
        if (m_propertyPath == "kind") sg->kind = subgraphKindFromString(val.get<std::string>());
        else if (m_propertyPath == "accentTag") sg->accentTag = val.get<std::string>();
    } else if (node->type == "Lfo") {
        auto* lfo = static_cast<LfoNode*>(node);
        if (m_propertyPath == "shape") lfo->shape = val.get<std::string>();
        else if (m_propertyPath == "frequency") lfo->frequency = val.get<double>();
        else if (m_propertyPath == "modAmount") lfo->modAmount = val.get<double>();
        else if (m_propertyPath == "scope") lfo->scope = val.get<std::string>();
        else if (m_propertyPath == "delayTime") lfo->delayTime = val.get<double>();
        else if (m_propertyPath == "phase") lfo->phase = val.get<double>();
    } else if (node->type == "EnvelopeMod") {
        auto* env = static_cast<EnvelopeModNode*>(node);
        if (m_propertyPath == "attack") env->attack = val.get<double>();
        else if (m_propertyPath == "decay") env->decay = val.get<double>();
        else if (m_propertyPath == "sustain") env->sustain = val.get<double>();
        else if (m_propertyPath == "release") env->release = val.get<double>();
        else if (m_propertyPath == "scope") env->scope = val.get<std::string>();
    } else if (node->type == "MidiMod") {
        auto* mm = static_cast<MidiModNode*>(node);
        if (m_propertyPath == "sourceType") mm->sourceType = val.get<std::string>();
        else if (m_propertyPath == "ccNumber") mm->ccNumber = val.get<int>();
    } else if (node->type == "Macro") {
        auto* mc = static_cast<MacroNode*>(node);
        if (m_propertyPath == "defaultValue") mc->defaultValue = val.get<double>();
        else if (m_propertyPath == "minValue") mc->minValue = val.get<double>();
        else if (m_propertyPath == "maxValue") mc->maxValue = val.get<double>();
    } else if (node->type == "TagRule") {
        auto* tr = static_cast<TagRuleNode*>(node);
        if (m_propertyPath == "tagName") tr->tagName = val.get<std::string>();
        else if (m_propertyPath == "polyphony") tr->polyphony = val.get<int>();
        else if (m_propertyPath == "silencedByTags") tr->silencedByTags = val.get<std::string>();
        else if (m_propertyPath == "silencingMode") tr->silencingMode = val.get<std::string>();
    } else if (node->type == "NoteSequence") {
        auto* seq = static_cast<NoteSequenceNode*>(node);
        if (m_propertyPath == "numSteps") seq->numSteps = val.get<int>();
        else if (m_propertyPath == "stepLength") seq->stepLength = val.get<double>();
    }

    m_pm->setNodeModified(m_nodeId, m_propertyPath);
}

bool ModifyPropertyCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyPropertyCommand*>(command);
    if (cmd->m_nodeId != m_nodeId || cmd->m_propertyPath != m_propertyPath) return false;
    m_newVal = cmd->m_newVal;
    return true;
}

AddLfoCommand::AddLfoCommand(ProjectManager* pm, const LFO& lfo)
    : ds::UndoCommand("Add " + lfo.name), m_pm(pm), m_lfo(lfo) {}
void AddLfoCommand::undo() { m_pm->getAudioState()->removeGlobalLfo(m_lfo.id); }
void AddLfoCommand::redo() { m_pm->getAudioState()->addGlobalLfo(m_lfo); }

RemoveLfoCommand::RemoveLfoCommand(ProjectManager* pm, const LFO& lfo)
    : ds::UndoCommand("Remove " + lfo.name), m_pm(pm), m_lfo(lfo) {}
void RemoveLfoCommand::undo() { m_pm->getAudioState()->addGlobalLfo(m_lfo); }
void RemoveLfoCommand::redo() { m_pm->getAudioState()->removeGlobalLfo(m_lfo.id); }

ModifyLfoCommand::ModifyLfoCommand(ProjectManager* pm, const ds::Uuid& lfoId, const LFO& oldLfo, const LFO& newLfo)
    : ds::UndoCommand("Modify " + newLfo.name), m_pm(pm), m_lfoId(lfoId), m_oldLfo(oldLfo), m_newLfo(newLfo) {}
void ModifyLfoCommand::undo() { m_pm->getAudioState()->updateGlobalLfo(m_lfoId, m_oldLfo); }
void ModifyLfoCommand::redo() { m_pm->getAudioState()->updateGlobalLfo(m_lfoId, m_newLfo); }
bool ModifyLfoCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyLfoCommand*>(command);
    if (cmd->m_lfoId != m_lfoId) return false;
    m_newLfo = cmd->m_newLfo;
    return true;
}

SetMasterEffectsCommand::SetMasterEffectsCommand(ProjectManager* pm,
                                                 std::vector<ds::Uuid> oldFx,
                                                 std::vector<ds::Uuid> newFx)
    : ds::UndoCommand("Update Master Effects"),
      m_pm(pm), m_oldFx(std::move(oldFx)), m_newFx(std::move(newFx)) {}
void SetMasterEffectsCommand::undo() {
    m_pm->getAudioState()->setMasterEffects(m_oldFx);
    m_pm->setDirty(true);
}
void SetMasterEffectsCommand::redo() {
    m_pm->getAudioState()->setMasterEffects(m_newFx);
    m_pm->setDirty(true);
}

SetGlobalAudioParamCommand::SetGlobalAudioParamCommand(ProjectManager* pm,
                                                       std::string prop,
                                                       double oldVal,
                                                       double newVal)
    : ds::UndoCommand("Change " + prop),
      m_pm(pm), m_prop(std::move(prop)), m_oldVal(oldVal), m_newVal(newVal) {}
void SetGlobalAudioParamCommand::undo() { applyValue(m_oldVal); }
void SetGlobalAudioParamCommand::redo() { applyValue(m_newVal); }
void SetGlobalAudioParamCommand::applyValue(double v) {
    auto* as = m_pm->getAudioState();
    if (m_prop == "globalVolume") as->setGlobalVolume(v);
    else if (m_prop == "globalPan") as->setGlobalPan(v);
    else if (m_prop == "globalTuning") as->setGlobalTuning(v);
    m_pm->setDirty(true);
}
bool SetGlobalAudioParamCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const SetGlobalAudioParamCommand*>(command);
    if (cmd->m_prop != m_prop) return false;
    m_newVal = cmd->m_newVal;
    return true;
}

AddMacroCommand::AddMacroCommand(ProjectManager* pm, const GlobalMacro& macro)
    : ds::UndoCommand("Add " + macro.name), m_pm(pm), m_macro(macro) {}
void AddMacroCommand::undo() { m_pm->getAudioState()->removeGlobalMacro(m_macro.id); }
void AddMacroCommand::redo() { m_pm->getAudioState()->addGlobalMacro(m_macro); }

RemoveMacroCommand::RemoveMacroCommand(ProjectManager* pm, const GlobalMacro& macro)
    : ds::UndoCommand("Remove " + macro.name), m_pm(pm), m_macro(macro) {}
void RemoveMacroCommand::undo() { m_pm->getAudioState()->addGlobalMacro(m_macro); }
void RemoveMacroCommand::redo() { m_pm->getAudioState()->removeGlobalMacro(m_macro.id); }

ModifyMacroCommand::ModifyMacroCommand(ProjectManager* pm,
                                       const ds::Uuid& macroId,
                                       const GlobalMacro& oldMacro,
                                       const GlobalMacro& newMacro)
    : ds::UndoCommand("Modify " + newMacro.name),
      m_pm(pm), m_macroId(macroId), m_oldMacro(oldMacro), m_newMacro(newMacro) {}
void ModifyMacroCommand::undo() { m_pm->getAudioState()->updateGlobalMacro(m_macroId, m_oldMacro); }
void ModifyMacroCommand::redo() { m_pm->getAudioState()->updateGlobalMacro(m_macroId, m_newMacro); }
bool ModifyMacroCommand::mergeWith(const ds::UndoCommand* command) {
    if (!command || command->id() != id()) return false;
    const auto* cmd = static_cast<const ModifyMacroCommand*>(command);
    if (cmd->m_macroId != m_macroId) return false;
    m_newMacro = cmd->m_newMacro;
    return true;
}

SetNoteSequencesCommand::SetNoteSequencesCommand(ProjectManager* pm,
                                                 std::vector<NoteSequence> oldSeqs,
                                                 std::vector<NoteSequence> newSeqs)
    : ds::UndoCommand("Edit Note Sequence"),
      m_pm(pm), m_oldSeqs(std::move(oldSeqs)), m_newSeqs(std::move(newSeqs)) {}
void SetNoteSequencesCommand::undo() {
    m_pm->getAudioState()->setNoteSequences(m_oldSeqs);
    m_pm->setDirty(true);
}
void SetNoteSequencesCommand::redo() {
    m_pm->getAudioState()->setNoteSequences(m_newSeqs);
    m_pm->setDirty(true);
}
