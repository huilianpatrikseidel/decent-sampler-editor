#pragma once

#include <guik/guik.hpp>

#include "GuikVst3PlugView.h"

namespace ds::plugins {

/// Interactive 24-band parametric Equalizer UI powered by guik::EqualizerGraph (zero VSTGUI).
class GuikEqualizerView : public GuikVst3PlugView {
public:
    explicit GuikEqualizerView(Steinberg::Vst::EditController* controller);

protected:
    void buildUi(guik::ApplicationContext& app, guik::Widget* contentHost) override;
    void syncFromController() override;
    void onBeforeDetach() override;

private:
    void refreshBandControlsFromController();
    void refreshGraphFromController();
    [[nodiscard]] double evalBandFreqHz(int bandIdx) const noexcept;
    [[nodiscard]] double evalBandGainDb(int bandIdx) const noexcept;
    [[nodiscard]] double evalBandQ(int bandIdx) const noexcept;
    [[nodiscard]] int evalBandTypeIdx(int bandIdx) const noexcept;

    guik::DropdownList* m_bandCombo{nullptr};
    guik::Toggle* m_enableToggle{nullptr};
    guik::DropdownList* m_typeCombo{nullptr};
    guik::EqualizerGraph* m_graph{nullptr};
    guik::Knob* m_freqKnob{nullptr};
    guik::Label* m_freqLbl{nullptr};
    guik::Knob* m_gainKnob{nullptr};
    guik::Label* m_gainLbl{nullptr};
    guik::Knob* m_qKnob{nullptr};
    guik::Label* m_qLbl{nullptr};

    int m_selectedBand{0};
    bool m_syncing{false};
    bool m_freqDragging{false};
    bool m_gainDragging{false};
    bool m_qDragging{false};
};

} // namespace ds::plugins
