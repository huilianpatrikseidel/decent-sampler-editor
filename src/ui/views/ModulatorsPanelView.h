#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Bottom-dock Modulators panel: Global LFOs, Per-Group Mod Matrix Routings (editable!), and Mod Envelope ADSR.
class APPUILIB_EXPORT ModulatorsPanelView {
public:
    ModulatorsPanelView(guik::ApplicationContext& app,
                        guik::Widget* parent,
                        ApplicationController& ctrl,
                        SelectionState& selection);
    ~ModulatorsPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();
    void addLfo();
    void removeSelectedLfo();
    void addRouting();
    void removeSelectedRouting();
    void syncRoutingEditor();
    void commitRoutingEdit(const ModRouting& updated);
    SampleGroup* activeGroup() const;

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Label* m_lfoTitleLbl{nullptr};
    guik::Button* m_addLfoBtn{nullptr};
    guik::Button* m_remLfoBtn{nullptr};
    guik::Listbox* m_lfoList{nullptr};
    guik::LfoEditor* m_lfoPreview{nullptr};
    guik::DropdownList* m_shapeCombo{nullptr};
    guik::Slider* m_freqSlider{nullptr};
    guik::Slider* m_amountSlider{nullptr};

    guik::Label* m_modTitleLbl{nullptr};
    guik::Button* m_addRtBtn{nullptr};
    guik::Button* m_remRtBtn{nullptr};
    guik::Listbox* m_routingList{nullptr};
    guik::DropdownList* m_rtSourceCombo{nullptr};
    guik::DropdownList* m_rtDestCombo{nullptr};
    guik::Slider* m_rtAmountSlider{nullptr};
    guik::DropdownList* m_rtTransCombo{nullptr};
    guik::ADSREnvelopeEditor* m_modEnvEditor{nullptr};

    std::vector<std::string> m_sourceOptions;
    int m_selectedLfoIdx{-1};
    int m_selectedRoutingIdx{-1};
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

/// Bottom-dock Macros panel: GlobalMacro knobs with Add/Remove, Rename, Undo/Redo, and Group Binding.
class APPUILIB_EXPORT MacrosPanelView {
public:
    MacrosPanelView(guik::ApplicationContext& app,
                    guik::Widget* parent,
                    ApplicationController& ctrl,
                    SelectionState& selection);
    ~MacrosPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Label* m_titleLbl{nullptr};
    guik::Button* m_addBtn{nullptr};
    guik::ScrollView* m_knobsScroll{nullptr};
    guik::Widget* m_knobsRow{nullptr};
    std::unordered_map<ds::Uuid, guik::Knob*> m_knobById;
    bool m_syncing{false};
    bool m_suppressRebuild{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

/// Bottom-dock Sequencer panel: full StepSequencer (per-row MIDI pitch, M/S, velocity, gate, swing, steps).
class APPUILIB_EXPORT SequencerPanelView {
public:
    SequencerPanelView(guik::ApplicationContext& app,
                       guik::Widget* parent,
                       ApplicationController& ctrl,
                       SelectionState& selection);

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    struct SeqCell {
        float velocity{0.0f};
        float gate{0.8f};
        float probability{1.0f};
    };

    void rebuildLaneControls();
    void syncSequenceToEngine(bool persistToModel);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Button* m_playBtn{nullptr};
    guik::Button* m_clearBtn{nullptr};
    guik::InputStepper* m_bpmStepper{nullptr};
    guik::InputStepper* m_stepsStepper{nullptr};
    guik::DropdownList* m_rateCombo{nullptr};
    guik::InputStepper* m_swingStepper{nullptr};
    guik::DropdownList* m_dirCombo{nullptr};
    guik::Widget* m_laneControlsCol{nullptr};
    guik::StepSequencer* m_stepGrid{nullptr};

    size_t m_lanes{4};
    size_t m_stepsCount{16};
    std::vector<int> m_laneNotes{72, 67, 64, 60};
    std::vector<bool> m_laneMuted{false, false, false, false};
    std::vector<bool> m_laneSoloed{false, false, false, false};
    std::vector<SeqCell> m_gridCells;
    bool m_syncing{false};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
