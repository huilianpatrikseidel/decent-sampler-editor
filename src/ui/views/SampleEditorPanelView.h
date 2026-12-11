#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Bottom-dock Sample Editor panel: Async WaveformDisplay, Trim/Loop/Xfade controls, Pitch Detect, Auto-Loop & Audition.
class APPUILIB_EXPORT SampleEditorPanelView {
public:
    SampleEditorPanelView(guik::ApplicationContext& app,
                          guik::Widget* parent,
                          ApplicationController& ctrl,
                          SelectionState& selection);
    ~SampleEditorPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();

private:
    void scheduleRefresh();
    bool getSelectedZone(SampleGroup*& outGroup, Zone*& outZone, int& outIdx) const;
    void loadWaveformForPathAsync(const std::string& path);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    guik::Widget* m_root{nullptr};
    guik::Label* m_fileLabel{nullptr};
    guik::Label* m_infoLabel{nullptr};
    guik::Toggle* m_loopToggle{nullptr};
    guik::Button* m_auditionBtn{nullptr};
    guik::Button* m_pitchBtn{nullptr};
    guik::Button* m_loopBtn{nullptr};
    guik::WaveformDisplay* m_waveform{nullptr};
    guik::InputStepper* m_startStep{nullptr};
    guik::InputStepper* m_endStep{nullptr};
    guik::InputStepper* m_xfadeStep{nullptr};
    guik::Slider* m_volSlider{nullptr};
    guik::Slider* m_panSlider{nullptr};
    guik::Slider* m_tuneSlider{nullptr};

    std::string m_loadedPath;
    uint64_t m_loadGeneration{0};
    std::shared_ptr<const guik::WaveformPeakData> m_peakData;
    size_t m_totalFrames{0};
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
