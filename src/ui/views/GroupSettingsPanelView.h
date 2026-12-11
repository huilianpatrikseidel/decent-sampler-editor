#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Bottom-dock Group Settings panel: Amp ADSR envelope, Gain/Pan/Tuning, Trigger, Round-Robin, CC64, Legato, Tags.
class APPUILIB_EXPORT GroupSettingsPanelView {
public:
    GroupSettingsPanelView(guik::ApplicationContext& app,
                           guik::Widget* parent,
                           ApplicationController& ctrl,
                           SelectionState& selection);
    ~GroupSettingsPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();
    SampleGroup* activeGroup() const;

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Label* m_titleLabel{nullptr};
    guik::Label* m_envLabel{nullptr};
    guik::ADSREnvelopeEditor* m_adsr{nullptr};
    guik::Slider* m_volSlider{nullptr};
    guik::Slider* m_panSlider{nullptr};
    guik::Slider* m_tuneSlider{nullptr};
    guik::Slider* m_velTrackSlider{nullptr};
    guik::DropdownList* m_triggerCombo{nullptr};
    guik::DropdownList* m_seqModeCombo{nullptr};
    guik::InputStepper* m_seqLengthStep{nullptr};
    guik::InputStepper* m_loCC64{nullptr};
    guik::InputStepper* m_hiCC64{nullptr};
    guik::Toggle* m_legatoToggle{nullptr};
    guik::Slider* m_glideSlider{nullptr};
    guik::Textbox* m_tagsBox{nullptr};
    guik::Textbox* m_silencedByBox{nullptr};

    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
