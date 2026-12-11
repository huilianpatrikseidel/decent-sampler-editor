#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

#include <guik/guik.hpp>

#include "common/Signal.h"
#include "core/ApplicationController.h"
#include "ui/AppUiLibExport.h"

namespace ds::ui {

/// Live XML (.dspreset) and SFZ (.sfz) transpiler preview workspace using guik::CodeEditor.
class APPUILIB_EXPORT CodeWorkspaceView {
public:
    CodeWorkspaceView(guik::ApplicationContext& app,
                      guik::Widget* parent,
                      ApplicationController& ctrl,
                      std::function<void()> onExportDsPreset,
                      std::function<void()> onExportDsBundle,
                      std::function<void()> onExportSfz);
    ~CodeWorkspaceView();

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }
    [[nodiscard]] guik::CodeEditor* codeEditor() const noexcept { return m_editor; }

    void refreshCode();
    void refreshLocalization();
    void setShowSfz(bool showSfz);
    [[nodiscard]] bool showingSfz() const noexcept { return m_showSfz; }

private:
    void scheduleRefresh();
    void updateValidatorBar();

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;

    guik::Widget* m_root{nullptr};
    guik::SegmentedButton* m_formatSeg{nullptr};
    guik::Textbox* m_searchBox{nullptr};
    guik::Label* m_matchLabel{nullptr};
    guik::Button* m_refreshBtn{nullptr};
    guik::Button* m_copyBtn{nullptr};
    guik::Button* m_expXmlBtn{nullptr};
    guik::Button* m_expBundleBtn{nullptr};
    guik::Button* m_expSfzBtn{nullptr};
    guik::Container* m_validatorBar{nullptr};
    guik::Label* m_validatorLabel{nullptr};
    guik::CodeEditor* m_editor{nullptr};
    bool m_showSfz{false};
    bool m_refreshScheduled{false};
    std::shared_ptr<std::atomic<bool>> m_alive{std::make_shared<std::atomic<bool>>(true)};
    std::vector<ds::ScopedConnection> m_connections;
};

} // namespace ds::ui
