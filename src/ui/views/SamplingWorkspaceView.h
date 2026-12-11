#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Sampling & Synthesizer workspace: colored Group/Synth badge, KeyZoneEditor + VirtualKeyboard (sampling),
/// and 3-column Studio Synthesizer view (Oscillator, Filter, Dual ADSR, Legato/Glide, LFO).
class APPUILIB_EXPORT SamplingWorkspaceView {
public:
    SamplingWorkspaceView(guik::ApplicationContext& app,
                          guik::Widget* parent,
                          ApplicationController& ctrl,
                          SelectionState& selection,
                          guik::Window* ownerWindow);
    ~SamplingWorkspaceView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    [[nodiscard]] guik::KeyZoneEditor* keyZoneEditor() const noexcept { return m_zoneEditor; }
    [[nodiscard]] guik::VirtualKeyboard* virtualKeyboard() const noexcept { return m_keyboard; }

    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();
    void ensureActiveGroupSelected();
    SampleGroup* activeGroup() const;
    void addSampleGroup(bool asOscillator);
    void deleteActiveGroup();
    void importSamplesDialog();
    void importSampleFiles(const std::vector<std::string>& paths, int dropNote = -1, int dropVel = -1);
    void autoMapActiveGroup();
    void deleteSelectedZone();
    void refreshSynthPanel(const SampleGroup* sg);
    void buildSynthWorkspace();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;
    guik::Window* m_ownerWindow{nullptr};

    guik::Widget* m_root{nullptr};
    guik::Container* m_groupTypeBadge{nullptr};
    guik::Label* m_groupTypeBadgeLabel{nullptr};
    guik::DropdownList* m_groupDropdown{nullptr};
    guik::Button* m_addGrpBtn{nullptr};
    guik::Button* m_delGrpBtn{nullptr};
    guik::Button* m_addOscBtn{nullptr};
    guik::Button* m_importBtn{nullptr};
    guik::DropdownList* m_mapModeCombo{nullptr};
    guik::Button* m_autoMapBtn{nullptr};
    guik::Button* m_delZoneBtn{nullptr};
    guik::Widget* m_zoneNavGroup{nullptr};
    guik::Label* m_groupInfoLabel{nullptr};
    guik::KeyZoneEditor* m_zoneEditor{nullptr};

    // 3-Column Synthesizer Workspace
    guik::ScrollView* m_synthWorkspace{nullptr};
    guik::Card* m_oscCard{nullptr};
    guik::Toggle* m_oscEnableToggle{nullptr};
    std::vector<std::pair<std::string, guik::Button*>> m_waveButtons;
    guik::WaveformPlot* m_waveformPlot{nullptr};
    guik::Knob* m_octKnob{nullptr};
    guik::Knob* m_semiKnob{nullptr};
    guik::Knob* m_fineKnob{nullptr};
    guik::Knob* m_oscVolKnob{nullptr};
    guik::Knob* m_oscPanKnob{nullptr};
    guik::Widget* m_wtExtraRow{nullptr};
    guik::Slider* m_wtPosSlider{nullptr};
    guik::PathPicker* m_wtPathPicker{nullptr};
    guik::Widget* m_pluckExtraRow{nullptr};
    guik::Slider* m_pluckDampSlider{nullptr};

    guik::Card* m_filterCard{nullptr};
    guik::Toggle* m_filterToggle{nullptr};
    std::vector<std::pair<std::string, guik::Button*>> m_filterButtons;
    guik::FilterResponsePlot* m_filterPlot{nullptr};
    guik::Knob* m_cutoffKnob{nullptr};
    guik::Knob* m_resoKnob{nullptr};
    guik::Knob* m_envDepthKnob{nullptr};
    guik::Knob* m_keyTrackKnob{nullptr};

    guik::ADSREnvelopeEditor* m_ampEnvEditor{nullptr};
    guik::Knob* m_ampA{nullptr};
    guik::Knob* m_ampD{nullptr};
    guik::Knob* m_ampS{nullptr};
    guik::Knob* m_ampR{nullptr};

    guik::ADSREnvelopeEditor* m_modEnvEditor{nullptr};
    guik::Knob* m_modA{nullptr};
    guik::Knob* m_modD{nullptr};
    guik::Knob* m_modS{nullptr};
    guik::Knob* m_modR{nullptr};

    guik::DropdownList* m_glideModeCombo{nullptr};
    guik::Knob* m_glideKnob{nullptr};

    guik::Card* m_lfoCard{nullptr};
    std::vector<std::pair<std::string, guik::Button*>> m_lfoButtons;
    guik::LfoEditor* m_lfoEditor{nullptr};
    guik::Knob* m_lfoRateKnob{nullptr};
    guik::Knob* m_lfoDepthKnob{nullptr};
    guik::Knob* m_lfoPhaseKnob{nullptr};
    guik::Button* m_addLfoBtn{nullptr};

    guik::VirtualKeyboard* m_keyboard{nullptr};

    std::vector<ds::Uuid> m_groupIds;
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
