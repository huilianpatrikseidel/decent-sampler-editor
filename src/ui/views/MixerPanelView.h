#pragma once

#include <atomic>
#include <functional>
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

/// Bottom-dock Studio Mixer panel: MixerStrips for all SampleGroups, Buses, and Master with FX racks & live meters.
class APPUILIB_EXPORT MixerPanelView {
public:
    MixerPanelView(guik::ApplicationContext& app,
                   guik::Widget* parent,
                   ApplicationController& ctrl,
                   SelectionState& selection,
                   std::function<void(const ds::Uuid&)> onOpenEffectEditor);
    ~MixerPanelView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    void refresh();
    void refreshLocalization();
    void tickMeters(float dtSec);

private:
    void scheduleRefresh();
    void syncStripStatesInPlace();
    void addBusNode();
    void addEffectToChannel(const ds::Uuid& channelId, bool isMaster);
    void removeSelectedFx();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;
    std::function<void(const ds::Uuid&)> m_onOpenEffectEditor;

    guik::Widget* m_root{nullptr};
    guik::Button* m_addBusBtn{nullptr};
    guik::Label* m_fxLbl{nullptr};
    guik::DropdownList* m_fxTypeCombo{nullptr};
    guik::Button* m_removeFxBtn{nullptr};
    guik::Label* m_hintLabel{nullptr};
    guik::Widget* m_stripsRow{nullptr};
    guik::ScrollView* m_channelsScroll{nullptr};
    guik::Widget* m_channelsContent{nullptr};
    guik::Widget* m_masterHost{nullptr};

    std::vector<guik::LevelMeter*> m_meters;
    std::unordered_map<uint64_t, ds::Uuid> m_fxFastToUuid;
    std::unordered_map<ds::Uuid, guik::MixerStrip*> m_stripByNode;
    guik::MixerStrip* m_masterStrip{nullptr};
    int m_stripOffset{0};
    bool m_syncing{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
