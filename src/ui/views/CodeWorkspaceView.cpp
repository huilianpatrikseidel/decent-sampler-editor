#include "ui/views/CodeWorkspaceView.h"

#include <SDL3/SDL_clipboard.h>

#include "common/I18n.h"
#include "common/Utf8.h"
#include "core/models/AudioNodes.h"
#include "transpilers/DecentSamplerTranspiler.h"
#include "transpilers/SfzTranspiler.h"

namespace ds::ui {

CodeWorkspaceView::CodeWorkspaceView(guik::ApplicationContext& app,
                                     guik::Widget* parent,
                                     ApplicationController& ctrl,
                                     std::function<void()> onExportDsPreset,
                                     std::function<void()> onExportDsBundle,
                                     std::function<void()> onExportSfz)
    : m_app(app), m_ctrl(ctrl) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setGap(guik::SpacingToken::Xs);

    auto* toolbar = m_root->emplaceChild<guik::Toolbar>(&m_app);
    toolbar->style().flex_wrap = guik::FlexWrap::Wrap;
    toolbar->setPadding(guik::SpacingToken::Xs, guik::SpacingToken::Sm);
    toolbar->setGap(guik::SpacingToken::Sm);

    m_formatSeg = toolbar->emplaceChild<guik::SegmentedButton>(&m_app);
    m_formatSeg->setSegments({"DS XML", "SFZ"});
    m_formatSeg->style().width = 180.0f;
    m_formatSeg->style().min_width = 180.0f;
    m_formatSeg->style().flex_shrink = 0.0f;
    m_formatSeg->onSelectionChanged.connect([this](size_t idx) {
        m_showSfz = (idx == 1);
        refreshCode();
    });

    m_searchBox = toolbar->emplaceChild<guik::Textbox>(ds::tr("CodeEditor", "SearchPlaceholder"), &m_app);
    m_searchBox->style().width = 175.0f;
    m_searchBox->style().min_width = 140.0f;
    m_searchBox->setClearable(true);
    m_searchBox->onValueChanged.connect([this](std::string_view q) {
        if (m_editor) {
            m_editor->setSearchQuery(std::string(q));
            if (m_matchLabel) {
                m_matchLabel->setText(q.empty()
                    ? std::to_string(m_editor->lineCount()) + " lines"
                    : std::to_string(m_editor->searchMatchCount()) + " matches");
            }
        }
    });

    m_matchLabel = toolbar->emplaceChild<guik::Label>("0 lines", &m_app);
    m_matchLabel->setRole(guik::TextRole::Caption);
    m_matchLabel->style().width = 76.0f;
    m_matchLabel->style().flex_shrink = 0.0f;

    auto* spacer = toolbar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_refreshBtn = toolbar->emplaceChild<guik::Button>(ds::tr("CodeEditor", "Refresh"), guik::ButtonVariant::Ghost, &m_app);
    m_refreshBtn->style().flex_shrink = 0.0f;
    m_refreshBtn->onClick.connect([this]() { refreshCode(); });

    m_copyBtn = toolbar->emplaceChild<guik::Button>(ds::tr("CodeEditor", "Copy"), guik::ButtonVariant::Ghost, &m_app);
    m_copyBtn->style().flex_shrink = 0.0f;
    m_copyBtn->onClick.connect([this]() {
        if (m_editor) {
            SDL_SetClipboardText(m_editor->sourceCode().c_str());
        }
    });

    m_expXmlBtn = toolbar->emplaceChild<guik::Button>(ds::tr("CodeEditor", "ExportDsPreset"), guik::ButtonVariant::Secondary, &m_app);
    m_expXmlBtn->style().flex_shrink = 0.0f;
    m_expXmlBtn->onClick.connect([cb = std::move(onExportDsPreset)]() { if (cb) cb(); });

    m_expBundleBtn = toolbar->emplaceChild<guik::Button>(ds::tr("CodeEditor", "ExportDsBundle"), guik::ButtonVariant::Primary, &m_app);
    m_expBundleBtn->style().flex_shrink = 0.0f;
    m_expBundleBtn->onClick.connect([cb = std::move(onExportDsBundle)]() { if (cb) cb(); });

    m_expSfzBtn = toolbar->emplaceChild<guik::Button>(ds::tr("CodeEditor", "ExportSfz"), guik::ButtonVariant::Secondary, &m_app);
    m_expSfzBtn->style().flex_shrink = 0.0f;
    m_expSfzBtn->onClick.connect([cb = std::move(onExportSfz)]() { if (cb) cb(); });

    m_validatorBar = m_root->emplaceChild<guik::Container>(&m_app);
    m_validatorBar->style().direction = guik::FlexDirection::Row;
    m_validatorBar->style().align_items = guik::AlignItems::Center;
    m_validatorBar->setPadding(guik::SpacingToken::Xxs, guik::SpacingToken::Sm);
    m_validatorBar->setBackground(m_app.tokens().color.bg.surface_subtle);
    m_validatorLabel = m_validatorBar->emplaceChild<guik::Label>("Validator: Checking...", &m_app);
    m_validatorLabel->setRole(guik::TextRole::Caption);

    m_editor = m_root->emplaceChild<guik::CodeEditor>(&m_app);
    m_editor->style().flex_grow = 1.0f;
    m_editor->setReadOnly(true);

    auto* pm = m_ctrl.getProjectManager();
    auto maybeRefresh = [this]() {
        if (m_root && m_root->visible()) {
            scheduleRefresh();
        }
    };
    m_connections.push_back(ds::connectScoped(pm->onProjectLoaded, [maybeRefresh]() { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeAdded, [maybeRefresh](const ds::Uuid&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeRemoved, [maybeRefresh](const ds::Uuid&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onNodeModified, [maybeRefresh](const ds::Uuid&, const std::string&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionAdded, [maybeRefresh](const Connection&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onConnectionRemoved, [maybeRefresh](const Connection&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentAdded, [maybeRefresh](const ds::Uuid&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentRemoved, [maybeRefresh](const ds::Uuid&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onUiComponentModified, [maybeRefresh](const ds::Uuid&, const std::string&) { maybeRefresh(); }));
    m_connections.push_back(ds::connectScoped(pm->onProjectDirtyChanged, [maybeRefresh](bool) { maybeRefresh(); }));

    refreshCode();
}

CodeWorkspaceView::~CodeWorkspaceView() {
    if (m_alive) m_alive->store(false, std::memory_order_release);
}

void CodeWorkspaceView::scheduleRefresh() {
    if (m_refreshScheduled) return;
    m_refreshScheduled = true;
    auto alive = m_alive;
    m_app.post([this, alive]() {
        if (!alive->load(std::memory_order_acquire)) return;
        m_refreshScheduled = false;
        refreshCode();
    });
}

void CodeWorkspaceView::refreshLocalization() {
    if (m_searchBox) m_searchBox->setPlaceholder(ds::tr("CodeEditor", "SearchPlaceholder"));
    if (m_refreshBtn) m_refreshBtn->setLabel(ds::tr("CodeEditor", "Refresh"));
    if (m_copyBtn) m_copyBtn->setLabel(ds::tr("CodeEditor", "Copy"));
    if (m_expXmlBtn) m_expXmlBtn->setLabel(ds::tr("CodeEditor", "ExportDsPreset"));
    if (m_expBundleBtn) m_expBundleBtn->setLabel(ds::tr("CodeEditor", "ExportDsBundle"));
    if (m_expSfzBtn) m_expSfzBtn->setLabel(ds::tr("CodeEditor", "ExportSfz"));
}

void CodeWorkspaceView::setShowSfz(bool showSfz) {
    m_showSfz = showSfz;
    if (m_formatSeg) m_formatSeg->setSelectedIndex(showSfz ? 1u : 0u, false);
    refreshCode();
}

void CodeWorkspaceView::updateValidatorBar() {
    if (!m_validatorLabel) return;
    const auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    int warnings = 0;
    std::string summary;
    auto addIssue = [&](const std::string& msg) {
        if (warnings == 0) summary = msg;
        ++warnings;
    };

    int groupCount = 0;
    int missingAssets = 0;
    for (const auto& [id, n] : pm->getAllNodes()) {
        (void)id;
        if (!n) continue;
        if (n->type == "SampleGroup") {
            ++groupCount;
            const auto* sg = static_cast<const SampleGroup*>(n.get());
            for (const auto& z : sg->zones) {
                if (!z.samplePath.empty() && !ds::fileExists(pm->resolveAssetPath(z.samplePath))) {
                    ++missingAssets;
                }
                if (z.loNote > z.hiNote) {
                    addIssue("Invalid zone note range in " + sg->name);
                }
            }
        } else if (n->type == "Reverb") {
            const auto* rv = static_cast<const ReverbNode*>(n.get());
            if (!rv->irPath.empty() && !ds::fileExists(pm->resolveAssetPath(rv->irPath))) {
                ++missingAssets;
            }
        }
    }
    if (const auto* ui = pm->getUiState(); ui && !ui->getBgImage().empty()) {
        if (!ds::fileExists(pm->resolveAssetPath(ui->getBgImage()))) ++missingAssets;
    }
    if (groupCount == 0) addIssue("No <group> nodes in project");
    if (missingAssets > 0) addIssue(std::to_string(missingAssets) + " missing asset file(s)");

    if (warnings == 0) {
        m_validatorLabel->setText("Validator: 0 issues (" + std::string(m_showSfz ? "SFZ ready" : "Decent Sampler XML valid") + ")");
        m_validatorLabel->setColor(m_app.tokens().color.status.success);
    } else {
        m_validatorLabel->setText("Validator: " + std::to_string(warnings) + " warning(s) — " + summary);
        m_validatorLabel->setColor(m_app.tokens().color.status.warning);
    }
}

void CodeWorkspaceView::refreshCode() {
    if (!m_editor) return;
    const auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    std::string generated;
    if (m_showSfz) {
        SfzTranspiler sfz;
        generated = sfz.generate(pm, false);
    } else {
        DecentSamplerTranspiler ds;
        generated = ds.generate(pm, false);
    }

    m_editor->setSourceCode(std::move(generated));
    if (m_matchLabel) {
        if (m_searchBox && !m_searchBox->text().empty()) {
            m_matchLabel->setText(std::to_string(m_editor->searchMatchCount()) + " matches");
        } else {
            m_matchLabel->setText(std::to_string(m_editor->lineCount()) + " lines");
        }
    }
    updateValidatorBar();
}

} // namespace ds::ui
