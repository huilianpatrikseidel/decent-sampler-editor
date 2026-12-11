#include "ui/views/MixerPanelView.h"

#include <algorithm>

#include "commands/AddNodeCommand.h"
#include "commands/ModifyPropertyCommand.h"
#include "commands/RemoveNodeCommand.h"
#include "common/I18n.h"
#include "core/GraphCompiler.h"
#include "core/MixerTopology.h"
#include "core/factories/NodeFactory.h"

namespace ds::ui {

namespace {

const std::vector<std::string> kFxTypes = {
    "Compressor", "Reverb", "Delay", "Filter", "Chorus", "Equalizer",
    "Gain", "Phaser", "PitchShifter", "WaveFolder", "WaveShaper",
    "StereoSimulator", "BitCrusher"
};

nlohmann::json uuidVecToJson(const std::vector<ds::Uuid>& ids) {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& id : ids) arr.push_back(id.toString());
    return arr;
}

} // namespace

MixerPanelView::MixerPanelView(guik::ApplicationContext& app,
                               guik::Widget* parent,
                               ApplicationController& ctrl,
                               SelectionState& selection,
                               std::function<void(const ds::Uuid&)> onOpenEffectEditor)
    : m_app(app),
      m_ctrl(ctrl),
      m_selection(selection),
      m_onOpenEffectEditor(std::move(onOpenEffectEditor)) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Xs);
    m_root->setGap(guik::SpacingToken::Xs);

    auto* toolbar = m_root->emplaceChild<guik::Toolbar>(&m_app);
    toolbar->setPadding(guik::SpacingToken::Xs, guik::SpacingToken::Sm);
    toolbar->setGap(guik::SpacingToken::Sm);

    m_addBusBtn = toolbar->emplaceChild<guik::Button>(ds::tr("Mixer", "AddBus"), guik::ButtonVariant::Secondary, &m_app);
    m_addBusBtn->setLeadingIcon("node_bus");
    m_addBusBtn->onClick.connect([this]() { addBusNode(); });

    m_fxLbl = toolbar->emplaceChild<guik::Label>(ds::tr("Mixer", "InsertFx"), &m_app);
    m_fxLbl->setRole(guik::TextRole::FieldLabel);

    m_fxTypeCombo = toolbar->emplaceChild<guik::DropdownList>(&m_app);
    m_fxTypeCombo->style().width = 160.0f;
    m_fxTypeCombo->setOptions(kFxTypes);

    m_removeFxBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    m_removeFxBtn->setIconOnly("trash", ds::tr("Mixer", "RemoveSelectedFx"));
    m_removeFxBtn->onClick.connect([this]() { removeSelectedFx(); });

    auto* prevBankBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    prevBankBtn->setIconOnly("chevron_left", "Scroll Left");
    prevBankBtn->onClick.connect([this]() {
        if (m_channelsScroll) {
            const auto off = m_channelsScroll->scrollOffset();
            m_channelsScroll->setScrollOffset({std::max(0.0f, off.x - 240.0f), off.y});
        }
    });

    auto* nextBankBtn = toolbar->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
    nextBankBtn->setIconOnly("chevron_right", "Scroll Right");
    nextBankBtn->onClick.connect([this]() {
        if (m_channelsScroll) {
            const auto off = m_channelsScroll->scrollOffset();
            m_channelsScroll->setScrollOffset({off.x + 240.0f, off.y});
        }
    });

    auto* spacer = toolbar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_hintLabel = toolbar->emplaceChild<guik::Label>(ds::tr("Mixer", "Hint"), &m_app);
    m_hintLabel->setRole(guik::TextRole::Caption);

    m_stripsRow = m_root->emplaceChild<guik::Container>(&m_app);
    m_stripsRow->style().direction = guik::FlexDirection::Row;
    m_stripsRow->style().flex_grow = 1.0f;
    m_stripsRow->style().min_height = 0.0f;
    m_stripsRow->setPadding(guik::SpacingToken::Xs);
    m_stripsRow->setGap(guik::SpacingToken::Sm);

    m_channelsScroll = m_stripsRow->emplaceChild<guik::ScrollView>(&m_app);
    m_channelsScroll->style().direction = guik::FlexDirection::Row;
    m_channelsScroll->style().flex_grow = 1.0f;
    m_channelsScroll->style().min_width = 0.0f;
    m_channelsScroll->setScrollXEnabled(true);
    m_channelsScroll->setScrollYEnabled(false);

    m_channelsContent = m_channelsScroll->emplaceChild<guik::Widget>(&m_app);
    m_channelsContent->style().direction = guik::FlexDirection::Row;
    m_channelsContent->setGap(guik::SpacingToken::Sm);

    auto* div = m_stripsRow->emplaceChild<guik::Divider>(true, &m_app);
    div->style().width = 2.0f;

    m_masterHost = m_stripsRow->emplaceChild<guik::Widget>(&m_app);
    m_masterHost->style().direction = guik::FlexDirection::Row;
    m_masterHost->style().flex_shrink = 0.0f;
    m_masterHost->style().width = 128.0f;

    auto* pm = m_ctrl.getProjectManager();
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [this]() { m_stripOffset = 0; scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [this](const ds::Uuid&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [this](const ds::Uuid&, const std::string& prop) {
        if (prop == "volume" || prop == "pan" || prop == "muted" || prop == "soloed") {
            syncStripStatesInPlace();
        } else {
            scheduleRefresh();
        }
    }));
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onMasterEffectsChanged, [this]() { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionAdded, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionModified, [this](const Connection&) { scheduleRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->getAudioState()->onAudioStateModified, [this]() { syncStripStatesInPlace(); }));
    m_connections.push_back(ds::connectScoped(m_selection.onSelectionChanged, [this]() { syncStripStatesInPlace(); }));

    refresh();
}

MixerPanelView::~MixerPanelView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void MixerPanelView::refreshLocalization() {
    if (m_addBusBtn) m_addBusBtn->setLabel(ds::tr("Mixer", "AddBus"));
    if (m_fxLbl) m_fxLbl->setText(ds::tr("Mixer", "InsertFx"));
    if (m_removeFxBtn) m_removeFxBtn->setTooltipText(ds::tr("Mixer", "RemoveSelectedFx"));
    if (m_hintLabel) m_hintLabel->setText(ds::tr("Mixer", "Hint"));
}

void MixerPanelView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refresh();
    });
}

void MixerPanelView::tickMeters(float dtSec) {
    for (auto* m : m_meters) {
        if (m) m->tickDisplay(dtSec);
    }
}

void MixerPanelView::syncStripStatesInPlace() {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;
    m_syncing = true;

    bool anySolo = false;
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (node && (node->type == "SampleGroup" || node->type == "Bus") && node->soloed) {
            anySolo = true;
            break;
        }
    }

    for (const auto& [chId, strip] : m_stripByNode) {
        if (!strip) continue;
        Node* n = pm->getNode(chId);
        if (!n) continue;
        strip->setSelected(m_selection.selectedNodeId() == chId);
        if (n->type == "SampleGroup") {
            const auto* sg = static_cast<const SampleGroup*>(n);
            if (strip->fader()) strip->fader()->setValue(sg->volume, false);
            if (strip->panControl()) strip->panControl()->setValue(sg->pan, false);
        } else if (n->type == "Bus") {
            const auto* bus = static_cast<const BusNode*>(n);
            if (strip->fader()) strip->fader()->setValue(bus->volume, false);
        }
        if (strip->stateControls()) {
            const bool implicitMuted = anySolo && !n->soloed;
            strip->stateControls()->setStates(n->muted, implicitMuted, n->soloed, false);
        }
    }

    if (m_masterStrip) {
        if (m_masterStrip->fader()) m_masterStrip->fader()->setValue(pm->getAudioState()->getGlobalVolume(), false);
        if (m_masterStrip->panControl()) m_masterStrip->panControl()->setValue(pm->getAudioState()->getGlobalPan(), false);
    }

    m_syncing = false;
}

void MixerPanelView::addBusNode() {
    auto* pm = m_ctrl.getProjectManager();
    auto bus = std::make_unique<BusNode>();
    int busCount = 0;
    for (const auto& [id, n] : pm->getAllNodes()) {
        if (n && n->type == "Bus") ++busCount;
    }
    bus->name = "Bus " + std::to_string(busCount + 1);
    const ds::Uuid newId = bus->id;
    pm->getUndoStack()->push(std::make_unique<AddNodeCommand>(
        pm, std::move(bus), Point2D{420.0, 120.0 + static_cast<double>(busCount) * 110.0}));
    m_selection.selectNode(newId, -1);
}

void MixerPanelView::addEffectToChannel(const ds::Uuid& channelId, bool isMaster) {
    auto* pm = m_ctrl.getProjectManager();
    const size_t idx = m_fxTypeCombo ? m_fxTypeCombo->selectedIndex() : 0;
    const std::string fxType = (idx < kFxTypes.size()) ? kFxTypes[idx] : "Reverb";

    auto fx = NodeFactory::createByType(fxType);
    if (!fx) fx = std::make_unique<ReverbNode>();
    fx->name = fxType;
    const ds::Uuid fxId = fx->id;

    auto* undo = pm->getUndoStack();
    undo->beginMacro("Insert " + fxType);
    undo->push(std::make_unique<AddNodeCommand>(pm, std::move(fx), Point2D{320.0, 260.0}));

    if (isMaster) {
        auto oldFx = pm->getAudioState()->getMasterEffects();
        auto newFx = oldFx;
        newFx.push_back(fxId);
        undo->push(std::make_unique<SetMasterEffectsCommand>(pm, std::move(oldFx), std::move(newFx)));
    } else if (Node* ch = pm->getNode(channelId)) {
        std::vector<ds::Uuid> oldFx;
        if (ch->type == "SampleGroup") oldFx = static_cast<SampleGroup*>(ch)->insertEffects;
        else if (ch->type == "Bus") oldFx = static_cast<BusNode*>(ch)->insertEffects;
        std::vector<ds::Uuid> newFx = oldFx;
        newFx.push_back(fxId);
        undo->push(std::make_unique<ModifyPropertyCommand>(
            pm, channelId, "insertEffects", uuidVecToJson(oldFx), uuidVecToJson(newFx)));
    }
    undo->endMacro();
    m_selection.selectNode(fxId, -1);
}

void MixerPanelView::removeSelectedFx() {
    auto* pm = m_ctrl.getProjectManager();
    const ds::Uuid selId = m_selection.selectedNodeId();
    if (!pm || selId.isNull()) return;
    Node* n = pm->getNode(selId);
    if (!n || n->type == "SampleGroup" || n->type == "Bus") return;

    pm->getUndoStack()->push(std::make_unique<RemoveNodeCommand>(pm, selId));
    m_selection.clearAll();
}

void MixerPanelView::refresh() {
    if (!m_channelsContent || !m_masterHost) return;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    m_syncing = true;
    m_channelsContent->clearChildren();
    m_masterHost->clearChildren();
    m_meters.clear();
    m_fxFastToUuid.clear();
    m_stripByNode.clear();
    m_masterStrip = nullptr;

    const CompiledGraph compiled = GraphCompiler::compile(pm);
    const MixerTopology topo = MixerTopology::build(pm, AudioEngine::MAX_CHANNELS);

    bool anySolo = false;
    for (const auto& [id, node] : pm->getAllNodes()) {
        if (node && (node->type == "SampleGroup" || node->type == "Bus") && node->soloed) {
            anySolo = true;
            break;
        }
    }

    auto buildFxListFromNodes = [&](const std::vector<const Node*>& fxNodes) {
        std::vector<guik::FxSlotInfo> slots;
        slots.reserve(fxNodes.size());
        for (const Node* fxNode : fxNodes) {
            if (!fxNode) continue;
            const uint64_t fastId = fxNode->id.fastId();
            m_fxFastToUuid[fastId] = fxNode->id;
            slots.push_back({fastId, fxNode->name.empty() ? fxNode->type : fxNode->name, fxNode->bypassed, true});
        }
        return slots;
    };

    std::unordered_map<ds::Uuid, std::vector<const Node*>> compiledInserts;
    std::unordered_map<ds::Uuid, std::string> compiledTargets;
    for (const auto& gr : compiled.groups) {
        if (!gr.group) continue;
        compiledInserts[gr.group->id] = gr.insertEffects;
        compiledTargets[gr.group->id] = gr.sends.empty() ? "MAIN" : gr.sends.front().targetName;
    }
    for (const auto& br : compiled.buses) {
        if (!br.bus) continue;
        compiledInserts[br.bus->id] = br.insertEffects;
        compiledTargets[br.bus->id] = br.sends.empty() ? "MAIN" : br.sends.front().targetName;
    }

    auto attachFxSignals = [&](guik::MixerStrip* strip, const ds::Uuid& channelId, bool isMaster) {
        strip->onAddFxRequested.connect([this, channelId, isMaster]() {
            addEffectToChannel(channelId, isMaster);
        });
        strip->onFxSlotClicked.connect([this](uint64_t fastId) {
            const auto it = m_fxFastToUuid.find(fastId);
            if (it == m_fxFastToUuid.end()) return;
            m_selection.selectNode(it->second, -1);
            if (m_onOpenEffectEditor) m_onOpenEffectEditor(it->second);
        });
        strip->onFxSlotBypassToggled.connect([this](uint64_t fastId, bool bypassed) {
            const auto it = m_fxFastToUuid.find(fastId);
            if (it == m_fxFastToUuid.end()) return;
            if (Node* n = m_ctrl.getProjectManager()->getNode(it->second)) {
                m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                    m_ctrl.getProjectManager(), it->second, "bypassed", n->bypassed, bypassed));
            }
        });
        strip->onFxSlotReordered.connect([this, channelId, isMaster](size_t fromIdx, size_t toIdx) {
            auto* pmLocal = m_ctrl.getProjectManager();
            std::vector<ds::Uuid> list;
            if (isMaster) {
                list = pmLocal->getAudioState()->getMasterEffects();
            } else if (Node* ch = pmLocal->getNode(channelId)) {
                if (ch->type == "SampleGroup") list = static_cast<SampleGroup*>(ch)->insertEffects;
                else if (ch->type == "Bus") list = static_cast<BusNode*>(ch)->insertEffects;
            }
            if (fromIdx >= list.size() || toIdx >= list.size() || fromIdx == toIdx) return;
            std::vector<ds::Uuid> reordered = list;
            const ds::Uuid moved = reordered[fromIdx];
            reordered.erase(reordered.begin() + static_cast<ptrdiff_t>(fromIdx));
            reordered.insert(reordered.begin() + static_cast<ptrdiff_t>(toIdx), moved);

            if (isMaster) {
                pmLocal->getUndoStack()->push(std::make_unique<SetMasterEffectsCommand>(
                    pmLocal, std::move(list), std::move(reordered)));
            } else {
                pmLocal->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                    pmLocal, channelId, "insertEffects", uuidVecToJson(list), uuidVecToJson(reordered)));
            }
        });
    };

    // 1. SampleGroup and Bus strips in topological order inside horizontal ScrollView (BUG-15, BUG-34)
    for (int chIdx = 0; chIdx < topo.channelCount(); ++chIdx) {
        const ds::Uuid chId = topo.order[static_cast<size_t>(chIdx)];
        Node* node = pm->getNode(chId);
        if (!node) continue;

        const bool isGroup = (node->type == "SampleGroup");
        const std::string title = (isGroup ? "" : "[BUS] ") + (node->name.empty() ? node->type : node->name);
        auto* strip = m_channelsContent->emplaceChild<guik::MixerStrip>(title, std::nullopt, &m_app);
        strip->style().width = 116.0f;
        strip->style().flex_shrink = 0.0f;
        strip->setSelected(m_selection.selectedNodeId() == chId);
        if (const auto tIt = compiledTargets.find(chId); tIt != compiledTargets.end()) {
            strip->setAccessibleLabel(title + " -> " + tIt->second);
        }
        m_stripByNode[chId] = strip;

        if (isGroup) {
            auto* sg = static_cast<SampleGroup*>(node);
            strip->setFxSlots(buildFxListFromNodes(compiledInserts[chId]));
            if (strip->fader()) {
                strip->fader()->setRange(-48.0, 12.0);
                strip->fader()->setDefaultValue(0.0);
                strip->fader()->setValue(sg->volume, false);
                strip->fader()->onValueCommitted.connect([this, chId](double v) {
                    if (m_syncing) return;
                    if (Node* n = m_ctrl.getProjectManager()->getNode(chId); n && n->type == "SampleGroup") {
                        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                            m_ctrl.getProjectManager(), chId, "volume", static_cast<SampleGroup*>(n)->volume, v));
                    }
                });
            }
            if (strip->panControl()) {
                strip->panControl()->setRange(-100.0, 100.0);
                strip->panControl()->setDefaultValue(0.0);
                strip->panControl()->setValue(sg->pan, false);
                strip->panControl()->onValueCommitted.connect([this, chId](double v) {
                    if (m_syncing) return;
                    if (Node* n = m_ctrl.getProjectManager()->getNode(chId); n && n->type == "SampleGroup") {
                        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                            m_ctrl.getProjectManager(), chId, "pan", static_cast<SampleGroup*>(n)->pan, v));
                    }
                });
            }
        } else {
            auto* bus = static_cast<BusNode*>(node);
            strip->setFxSlots(buildFxListFromNodes(compiledInserts[chId]));
            if (strip->fader()) {
                strip->fader()->setRange(-48.0, 12.0);
                strip->fader()->setDefaultValue(0.0);
                strip->fader()->setValue(bus->volume, false);
                strip->fader()->onValueCommitted.connect([this, chId](double v) {
                    if (m_syncing) return;
                    if (Node* n = m_ctrl.getProjectManager()->getNode(chId); n && n->type == "Bus") {
                        m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                            m_ctrl.getProjectManager(), chId, "volume", static_cast<BusNode*>(n)->volume, v));
                    }
                });
            }
        }

        if (strip->stateControls()) {
            const bool implicitMuted = anySolo && !node->soloed;
            strip->stateControls()->setStates(node->muted, implicitMuted, node->soloed, false);
            strip->stateControls()->onMuteChanged.connect([this, chId](bool m) {
                if (m_syncing) return;
                if (Node* n = m_ctrl.getProjectManager()->getNode(chId)) {
                    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        m_ctrl.getProjectManager(), chId, "muted", n->muted, m));
                }
            });
            strip->stateControls()->onSoloChanged.connect([this, chId](bool s) {
                if (m_syncing) return;
                if (Node* n = m_ctrl.getProjectManager()->getNode(chId)) {
                    m_ctrl.getProjectManager()->getUndoStack()->push(std::make_unique<ModifyPropertyCommand>(
                        m_ctrl.getProjectManager(), chId, "soloed", n->soloed, s));
                }
            });
        }

        if (strip->meter()) {
            strip->meter()->setSources(m_ctrl.getAudioEngine()->channelMeter(chIdx));
            m_meters.push_back(strip->meter());
        }

        strip->onSelected.connect([this, chId]() { m_selection.selectNode(chId, -1); });
        attachFxSignals(strip, chId, false);
    }

    // 2. Pinned Master Strip (always visible on the right regardless of horizontal scroll — BUG-15)
    m_masterStrip = m_masterHost->emplaceChild<guik::MixerStrip>("MASTER", std::nullopt, &m_app);
    m_masterStrip->style().width = 128.0f;
    m_masterStrip->style().flex_shrink = 0.0f;
    m_masterStrip->setFxSlots(buildFxListFromNodes(compiled.masterEffects));
    if (m_masterStrip->fader()) {
        m_masterStrip->fader()->setRange(-48.0, 12.0);
        m_masterStrip->fader()->setDefaultValue(0.0);
        m_masterStrip->fader()->setValue(pm->getAudioState()->getGlobalVolume(), false);
        m_masterStrip->fader()->onValueCommitted.connect([this](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            const double oldV = pmLocal->getAudioState()->getGlobalVolume();
            pmLocal->getUndoStack()->push(std::make_unique<SetGlobalAudioParamCommand>(
                pmLocal, "globalVolume", oldV, v));
        });
    }
    if (m_masterStrip->panControl()) {
        m_masterStrip->panControl()->setRange(-100.0, 100.0);
        m_masterStrip->panControl()->setDefaultValue(0.0);
        m_masterStrip->panControl()->setValue(pm->getAudioState()->getGlobalPan(), false);
        m_masterStrip->panControl()->onValueCommitted.connect([this](double v) {
            if (m_syncing) return;
            auto* pmLocal = m_ctrl.getProjectManager();
            const double oldV = pmLocal->getAudioState()->getGlobalPan();
            pmLocal->getUndoStack()->push(std::make_unique<SetGlobalAudioParamCommand>(
                pmLocal, "globalPan", oldV, v));
        });
    }
    if (m_masterStrip->meter()) {
        m_masterStrip->meter()->setSources(m_ctrl.getAudioEngine()->masterMeterL(),
                                           m_ctrl.getAudioEngine()->masterMeterR());
        m_meters.push_back(m_masterStrip->meter());
    }
    attachFxSignals(m_masterStrip, ds::Uuid{}, true);

    m_syncing = false;
}

} // namespace ds::ui
