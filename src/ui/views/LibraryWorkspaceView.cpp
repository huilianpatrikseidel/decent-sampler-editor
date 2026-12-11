#include "ui/views/LibraryWorkspaceView.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <nlohmann/json.hpp>

#include "common/I18n.h"
#include "common/Utf8.h"
#include "core/PresetManager.h"
#include "core/ProjectManager.h"
#include "core/ProjectSerializer.h"
#include "core/factories/NodeFactory.h"
#include "core/models/AudioNodes.h"
#include "core/models/UiComponents.h"
#include "importers/DsPresetImporter.h"

namespace ds::ui {

namespace {

struct ProjectSummaryMeta {
    int nodeCount{0};
    int presetCount{1};
    int uiCount{0};
    bool hasSynth{false};
    bool hasCompressor{false};
    bool hasBuses{false};
    std::string bgColorHex;
};

ProjectSummaryMeta extractMeta(const std::string& jsonText) {
    ProjectSummaryMeta meta;
    if (jsonText.empty()) return meta;
    const auto j = nlohmann::json::parse(jsonText, nullptr, false);
    if (!j.is_object()) return meta;

    if (j.contains("presets") && j["presets"].is_array() && !j["presets"].empty()) {
        meta.presetCount = static_cast<int>(j["presets"].size());
    }
    const nlohmann::json* activeState = &j;
    if (j.contains("presets") && j["presets"].is_array() && !j["presets"].empty()) {
        const auto& p0 = j["presets"].front();
        if (p0.contains("state") && p0["state"].is_object()) {
            activeState = &p0["state"];
        }
    }

    if (activeState->contains("nodes") && activeState->at("nodes").is_array()) {
        const auto& nodes = activeState->at("nodes");
        meta.nodeCount = static_cast<int>(nodes.size());
        for (const auto& n : nodes) {
            if (!n.is_object()) continue;
            const std::string t = n.value("type", std::string{});
            if (t == "SampleGroup" && n.value("isOscillator", false)) meta.hasSynth = true;
            if (t == "Compressor") meta.hasCompressor = true;
            if (t == "Bus") meta.hasBuses = true;
        }
    }
    if (activeState->contains("uiComponents") && activeState->at("uiComponents").is_array()) {
        meta.uiCount = static_cast<int>(activeState->at("uiComponents").size());
    }
    if (activeState->contains("uiState") && activeState->at("uiState").is_object()) {
        meta.bgColorHex = activeState->at("uiState").value("bgColorHex", std::string{});
    }
    return meta;
}

/// Interactive card preview tile that renders a miniature Decent Sampler instrument faceplate
/// and handles click-to-select & double-click-to-open.
class LibraryFaceplateThumb final : public guik::Control {
public:
    LibraryFaceplateThumb(std::string title,
                          ProjectSummaryMeta meta,
                          bool selected,
                          guik::ApplicationContext* ctx)
        : guik::Control(ctx), m_title(std::move(title)), m_meta(meta), m_selected(selected) {
        style().height = 96.0f;
        setAccessibleLabel("Library preview " + m_title);
    }

    void setSelected(bool sel) noexcept {
        if (m_selected != sel) {
            m_selected = sel;
            markVisualDirty();
        }
    }

    void onPointerEvent(guik::PointerEvent& ev) override {
        if (ev.kind == guik::PointerEventKind::Down && ev.button == guik::PointerButton::Left) {
            const auto now = std::chrono::steady_clock::now();
            const bool isDouble = (m_lastClick.time_since_epoch().count() != 0) &&
                (std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastClick).count() < 400);
            m_lastClick = now;
            onClicked.emit();
            if (isDouble) onDoubleClicked.emit();
            ev.consume();
        }
    }

    void onRender(guik::DrawList& dl, const guik::ThemeTokens& theme) override {
        const auto r = bounds();
        if (r.w <= 8.0f || r.h <= 8.0f) return;

        // Choose accent hue per instrument architecture
        guik::Color accent = theme.color.accent.primary;
        if (m_meta.hasSynth) accent = theme.color.status.info;
        else if (m_meta.hasCompressor) accent = theme.color.status.warning;
        else if (m_meta.hasBuses) accent = theme.color.status.success;

        // Outer instrument frame
        guik::Color bg = theme.color.bg.canvas;
        if (!m_meta.bgColorHex.empty() && m_meta.bgColorHex.size() >= 6) {
            std::string h = m_meta.bgColorHex;
            if (h.front() == '#') h.erase(h.begin());
            if (h.size() == 8) h = h.substr(2);
            if (h.size() == 6) {
                try {
                    const uint32_t rgb = static_cast<uint32_t>(std::stoul(h, nullptr, 16));
                    bg = guik::Color::fromRgba8(
                        static_cast<uint8_t>((rgb >> 16) & 0xFF),
                        static_cast<uint8_t>((rgb >> 8) & 0xFF),
                        static_cast<uint8_t>(rgb & 0xFF), 255);
                } catch (...) {}
            }
        }
        const guik::Color border = m_selected ? theme.color.accent.primary : theme.color.border.subtle;
        dl.drawRoundedRect(r, 6.0f, bg, border, m_selected ? 2.0f : 1.0f);

        // Mini Decent Sampler top header bar
        const guik::RectF headerR{r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, 16.0f};
        dl.drawRoundedRect(headerR, 4.0f, theme.color.bg.surface_elevated);
        dl.drawRoundedRect({headerR.x + 6.0f, headerR.y + 6.0f, 36.0f, 4.0f}, 2.0f, accent.withAlpha(0.85f));
        dl.drawRoundedRect({headerR.x + headerR.w - 28.0f, headerR.y + 5.0f, 20.0f, 6.0f}, 2.0f, theme.color.border.strong);

        // Mini faceplate controls: knobs (matching UI/node richness) + waveform/empty glyph
        const float bodyY = r.y + 22.0f;
        const float bodyH = r.h - 42.0f;
        if (m_meta.nodeCount == 0 && m_meta.uiCount == 0) {
            dl.drawText({r.x + 12.0f, bodyY + bodyH * 0.35f},
                        "Empty Instrument",
                        theme.color.text.muted,
                        theme.typography.size_xs);
        } else {
            const int knobCount = std::clamp(m_meta.uiCount > 0 ? m_meta.uiCount : 2, 1, 4);
            const float knobR = std::min(12.0f, bodyH * 0.33f);
            const float baseY = bodyY + bodyH * 0.52f;
            for (int i = 0; i < knobCount; ++i) {
                const float cx = r.x + 22.0f + static_cast<float>(i) * (knobR * 2.5f);
                if (cx + knobR > r.x + r.w - 64.0f) break;
                dl.drawCircle({cx, baseY}, knobR, theme.color.bg.surface, theme.color.border.strong, 1.5f);
                dl.drawArc({cx, baseY}, knobR - 1.5f, 2.0f, 135.0f, 175.0f + static_cast<float>(i * 25), accent);
            }

            // Mini waveform preview card on the right
            const float waveW = std::min(66.0f, r.w * 0.28f);
            const guik::RectF waveR{r.x + r.w - waveW - 10.0f, bodyY + 4.0f, waveW, std::max(18.0f, bodyH - 8.0f)};
            dl.drawRoundedRect(waveR, 3.0f, theme.color.bg.surface, theme.color.border.subtle, 1.0f);
            const int steps = 18;
            guik::Vec2F prevPt{};
            for (int i = 0; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float yOff = std::sin(t * 6.28318f * (m_meta.hasSynth ? 2.0f : 1.0f)) * (waveR.h * 0.28f);
                const guik::Vec2F pt{waveR.x + 4.0f + t * (waveR.w - 8.0f), waveR.center().y + yOff};
                if (i > 0) dl.drawLine(prevPt, pt, 1.5f, accent);
                prevPt = pt;
            }
        }

        // Mini piano keyboard strip at the bottom
        const guik::RectF kbR{r.x + 6.0f, r.y + r.h - 15.0f, r.w - 12.0f, 10.0f};
        dl.drawRoundedRect(kbR, 2.0f, theme.color.text.primary.withAlpha(0.88f));
        const int whiteKeys = 14;
        const float kw = kbR.w / static_cast<float>(whiteKeys);
        for (int k = 0; k < whiteKeys; ++k) {
            const int pc = k % 7;
            if (pc == 0 || pc == 1 || pc == 3 || pc == 4 || pc == 5) {
                const float bx = kbR.x + (static_cast<float>(k) + 0.68f) * kw;
                dl.drawRoundedRect({bx, kbR.y, kw * 0.56f, kbR.h * 0.6f}, 1.0f, theme.color.bg.canvas);
            }
        }
    }

    guik::Signal<> onClicked;
    guik::Signal<> onDoubleClicked;

private:
    std::string m_title;
    ProjectSummaryMeta m_meta;
    bool m_selected{false};
    std::chrono::steady_clock::time_point m_lastClick{};
};

const std::vector<std::string> kStarterTemplates = {
    "Blank Sampler",
    "3-Osc Synthesizer",
    "Multi-Bus Piano",
    "Drum Kit + Compressor"
};

} // namespace

LibraryWorkspaceView::LibraryWorkspaceView(guik::ApplicationContext& app,
                                           guik::Widget* parent,
                                           ApplicationController& ctrl,
                                           std::function<void()> onProjectOpened,
                                           guik::MessageDialog* messageDialog,
                                           guik::Window* ownerWindow)
    : m_app(app),
      m_ctrl(ctrl),
      m_onProjectOpened(std::move(onProjectOpened)),
      m_messageDlg(messageDialog),
      m_ownerWindow(ownerWindow) {
    m_root = parent->emplaceChild<guik::Container>(&m_app);
    m_root->style().direction = guik::FlexDirection::Column;
    m_root->style().flex_grow = 1.0f;
    m_root->setPadding(guik::SpacingToken::Md);
    m_root->setGap(guik::SpacingToken::Sm);

    // Top Header Bar: Title + Badge + Search + Starter Template + New + Import XML/DSLibrary
    auto* topBar = m_root->emplaceChild<guik::Container>(&m_app);
    topBar->style().direction = guik::FlexDirection::Row;
    topBar->style().align_items = guik::AlignItems::Center;
    topBar->setGap(guik::SpacingToken::Sm);

    auto* libIcon = topBar->emplaceChild<guik::Icon>("library", 20.0f, &m_app);
    (void)libIcon;

    m_headingLabel = topBar->emplaceChild<guik::Label>(ds::tr("Library", "Heading"), &m_app);
    m_headingLabel->setRole(guik::TextRole::Title);

    m_countBadge = topBar->emplaceChild<guik::Badge>("0 libraries", guik::BadgeVariant::Neutral, &m_app);

    auto* spacer = topBar->emplaceChild<guik::Widget>(&m_app);
    spacer->style().flex_grow = 1.0f;

    m_searchBox = topBar->emplaceChild<guik::Textbox>(ds::tr("Library", "SearchPlaceholder"), &m_app);
    m_searchBox->style().width = 180.0f;
    m_searchBox->onValueChanged.connect([this](std::string_view) { refreshProjects(); });

    m_newNameBox = topBar->emplaceChild<guik::Textbox>(ds::tr("Library", "NewPlaceholder"), &m_app);
    m_newNameBox->style().width = 150.0f;

    m_templateCombo = topBar->emplaceChild<guik::DropdownList>(&m_app);
    m_templateCombo->style().width = 155.0f;
    m_templateCombo->setOptions(kStarterTemplates);
    m_templateCombo->setSelectedIndex(0, false);

    m_newBtn = topBar->emplaceChild<guik::Button>(ds::tr("Library", "NewButton"), guik::ButtonVariant::Primary, &m_app);
    m_newBtn->setLeadingIcon("plus");
    m_newBtn->onClick.connect([this]() { createNewProject(); });

    m_importBtn = topBar->emplaceChild<guik::Button>("Import .dspreset", guik::ButtonVariant::Secondary, &m_app);
    m_importBtn->setLeadingIcon("import");
    m_importBtn->onClick.connect([this]() { importFromDiskDialog(); });

    // Main Split: Scrollable 3-Column Card Gallery (left, 72%) + Selected Details Card (right, 300dp)
    auto* splitRow = m_root->emplaceChild<guik::Container>(&m_app);
    splitRow->style().direction = guik::FlexDirection::Row;
    splitRow->style().flex_grow = 1.0f;
    splitRow->setGap(guik::SpacingToken::Md);

    m_galleryScroll = splitRow->emplaceChild<guik::ScrollView>(&m_app);
    m_galleryScroll->style().flex_grow = 1.0f;
    m_galleryScroll->style().min_height = 0.0f;
    m_galleryScroll->style().direction = guik::FlexDirection::Column;

    m_galleryContent = m_galleryScroll->emplaceChild<guik::Container>(&m_app);
    m_galleryContent->style().direction = guik::FlexDirection::Column;
    m_galleryContent->setGap(guik::SpacingToken::Md);

    m_detailCard = splitRow->emplaceChild<guik::Card>("", &m_app);
    m_detailCard->style().width = 300.0f;
    m_detailCard->style().direction = guik::FlexDirection::Column;
    m_detailCard->setPadding(guik::SpacingToken::Md);
    m_detailCard->setGap(guik::SpacingToken::Sm);

    m_detailTitle = m_detailCard->emplaceChild<guik::Label>(ds::tr("Library", "NoSelected"), &m_app);
    m_detailTitle->setRole(guik::TextRole::SectionTitle);

    m_detailMeta = m_detailCard->emplaceChild<guik::Label>("", &m_app);
    m_detailMeta->setRole(guik::TextRole::Caption);
    m_detailMeta->setWordWrap(true);

    auto* renameRow = m_detailCard->emplaceChild<guik::Container>(&m_app);
    renameRow->style().direction = guik::FlexDirection::Row;
    renameRow->setGap(guik::SpacingToken::Xs);
    m_renameBox = renameRow->emplaceChild<guik::Textbox>("Rename instrument...", &m_app);
    m_renameBox->style().flex_grow = 1.0f;
    m_renameBtn = renameRow->emplaceChild<guik::Button>(ds::tr("Library", "Rename"), guik::ButtonVariant::Secondary, &m_app);
    m_renameBtn->setLeadingIcon("edit");
    m_renameBtn->onClick.connect([this]() { renameSelectedProject(); });

    auto* openDupRow = m_detailCard->emplaceChild<guik::Container>(&m_app);
    openDupRow->style().direction = guik::FlexDirection::Row;
    openDupRow->setGap(guik::SpacingToken::Sm);

    m_openBtn = openDupRow->emplaceChild<guik::Button>(ds::tr("Library", "OpenStudio"), guik::ButtonVariant::Primary, &m_app);
    m_openBtn->style().flex_grow = 1.0f;
    m_openBtn->setLeadingIcon("folder_open");
    m_openBtn->onClick.connect([this]() { openSelectedProject(); });

    m_dupBtn = openDupRow->emplaceChild<guik::Button>(ds::tr("Library", "Duplicate"), guik::ButtonVariant::Secondary, &m_app);
    m_dupBtn->setLeadingIcon("duplicate");
    m_dupBtn->onClick.connect([this]() { duplicateSelectedProject(); });

    m_delBtn = m_detailCard->emplaceChild<guik::Button>(ds::tr("Library", "DeleteLibrary"), guik::ButtonVariant::Danger, &m_app);
    m_delBtn->setLeadingIcon("trash");
    m_delBtn->onClick.connect([this]() { deleteSelectedProject(); });

    refreshProjects();
}

void LibraryWorkspaceView::refreshLocalization() {
    m_headingLabel->setText(ds::tr("Library", "Heading"));
    m_searchBox->setPlaceholder(ds::tr("Library", "SearchPlaceholder"));
    m_newNameBox->setPlaceholder(ds::tr("Library", "NewPlaceholder"));
    m_newBtn->setLabel(ds::tr("Library", "NewButton"));
    m_renameBtn->setLabel(ds::tr("Library", "Rename"));
    m_openBtn->setLabel(ds::tr("Library", "OpenStudio"));
    m_dupBtn->setLabel(ds::tr("Library", "Duplicate"));
    m_delBtn->setLabel(ds::tr("Library", "DeleteLibrary"));
    updateDetailPanel();
}

void LibraryWorkspaceView::refreshProjects() {
    const std::string filter = m_searchBox ? ds::toLowerUtf8(m_searchBox->text()) : std::string{};
    const auto all = m_ctrl.getDatabaseManager()->getProjects();

    const int prevId = (m_selectedIdx >= 0 && m_selectedIdx < static_cast<int>(m_visibleRecords.size()))
        ? m_visibleRecords[static_cast<size_t>(m_selectedIdx)].id
        : -1;

    m_visibleRecords.clear();
    for (const auto& rec : all) {
        if (filter.empty() || ds::toLowerUtf8(rec.name).find(filter) != std::string::npos) {
            m_visibleRecords.push_back(rec);
        }
    }

    if (m_countBadge) {
        const size_t n = m_visibleRecords.size();
        m_countBadge->setText(std::to_string(n) + (n == 1 ? " library" : " libraries"));
    }

    m_selectedIdx = m_visibleRecords.empty() ? -1 : 0;
    for (size_t i = 0; i < m_visibleRecords.size(); ++i) {
        if (m_visibleRecords[i].id == prevId) {
            m_selectedIdx = static_cast<int>(i);
            break;
        }
    }

    rebuildGalleryCards();
    updateDetailPanel();
}

void LibraryWorkspaceView::rebuildGalleryCards() {
    if (!m_galleryContent) return;
    m_galleryContent->clearChildren();

    if (m_visibleRecords.empty()) {
        auto* emptyCard = m_galleryContent->emplaceChild<guik::Card>("No Libraries Found", &m_app);
        emptyCard->setPadding(guik::SpacingToken::Lg);
        emptyCard->setGap(guik::SpacingToken::Sm);
        auto* hint = emptyCard->emplaceChild<guik::Label>(
            "Choose a starter template above and click + New, or import an existing .dspreset / .dslibrary instrument.",
            &m_app);
        hint->setRole(guik::TextRole::Body);
        hint->setWordWrap(true);
        return;
    }

    constexpr int kCols = 3;
    guik::Widget* row = nullptr;
    for (size_t i = 0; i < m_visibleRecords.size(); ++i) {
        if (i % kCols == 0) {
            row = m_galleryContent->emplaceChild<guik::Container>(&m_app);
            row->style().direction = guik::FlexDirection::Row;
            row->setGap(guik::SpacingToken::Md);
        }

        const ProjectRecord& rec = m_visibleRecords[i];
        const bool isSelected = (static_cast<int>(i) == m_selectedIdx);
        const ProjectSummaryMeta meta = extractMeta(rec.projectData);

        auto* card = row->emplaceChild<guik::Card>("", &m_app);
        card->style().flex_grow = 1.0f;
        card->style().width = 0.0f;
        card->style().direction = guik::FlexDirection::Column;
        card->setPadding(guik::SpacingToken::Sm);
        card->setGap(guik::SpacingToken::Xs);
        if (isSelected) {
            card->setBorderStyleOverride(guik::CardBorderStyle::AccentSolid);
        }

        auto* thumb = card->emplaceChild<LibraryFaceplateThumb>(rec.name, meta, isSelected, &m_app);
        const int idx = static_cast<int>(i);
        thumb->onClicked.connect([this, idx]() { selectProjectIndex(idx); });
        thumb->onDoubleClicked.connect([this, idx]() {
            selectProjectIndex(idx);
            openSelectedProject();
        });

        auto* titleRow = card->emplaceChild<guik::Container>(&m_app);
        titleRow->style().direction = guik::FlexDirection::Row;
        titleRow->style().align_items = guik::AlignItems::Center;
        titleRow->setGap(guik::SpacingToken::Xs);

        auto* titleBtn = titleRow->emplaceChild<guik::Button>(rec.name, guik::ButtonVariant::Ghost, &m_app);
        titleBtn->style().flex_grow = 1.0f;
        titleBtn->onClick.connect([this, idx]() { selectProjectIndex(idx); });

        auto* typeBadge = titleRow->emplaceChild<guik::Badge>(
            meta.hasSynth ? "SYNTH" : (meta.hasBuses ? "BUS" : "SAMPLER"),
            meta.hasSynth ? guik::BadgeVariant::Info : guik::BadgeVariant::Primary,
            &m_app);
        (void)typeBadge;

        auto* metaLbl = card->emplaceChild<guik::Label>(
            std::to_string(meta.nodeCount) + " nodes · " +
            std::to_string(meta.presetCount) + (meta.presetCount == 1 ? " preset" : " presets") +
            " · " + (rec.modifiedAt.size() >= 10 ? rec.modifiedAt.substr(0, 10) : rec.modifiedAt),
            &m_app);
        metaLbl->setRole(guik::TextRole::Caption);

        auto* actionsRow = card->emplaceChild<guik::Container>(&m_app);
        actionsRow->style().direction = guik::FlexDirection::Row;
        actionsRow->setGap(guik::SpacingToken::Xs);

        auto* cardOpenBtn = actionsRow->emplaceChild<guik::Button>(
            "Open",
            isSelected ? guik::ButtonVariant::Primary : guik::ButtonVariant::Secondary,
            &m_app);
        cardOpenBtn->style().flex_grow = 1.0f;
        cardOpenBtn->setLeadingIcon("folder_open");
        cardOpenBtn->onClick.connect([this, idx]() {
            selectProjectIndex(idx);
            openSelectedProject();
        });

        auto* cardDupBtn = actionsRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
        cardDupBtn->setIconOnly("duplicate", ds::tr("Library", "Duplicate"));
        cardDupBtn->onClick.connect([this, idx]() {
            selectProjectIndex(idx);
            duplicateSelectedProject();
        });

        auto* cardDelBtn = actionsRow->emplaceChild<guik::Button>("", guik::ButtonVariant::Ghost, &m_app);
        cardDelBtn->setIconOnly("trash", ds::tr("Library", "Delete"));
        cardDelBtn->onClick.connect([this, idx]() {
            selectProjectIndex(idx);
            deleteSelectedProject();
        });
    }

    // Pad trailing slots on the incomplete row so card widths match a true 3-column grid
    const size_t rem = m_visibleRecords.size() % kCols;
    if (rem != 0 && row) {
        for (size_t pad = rem; pad < kCols; ++pad) {
            auto* ghost = row->emplaceChild<guik::Widget>(&m_app);
            ghost->style().flex_grow = 1.0f;
            ghost->style().width = 0.0f;
        }
    }
}

void LibraryWorkspaceView::selectProjectIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_visibleRecords.size())) return;
    if (m_selectedIdx == idx) return;
    m_selectedIdx = idx;
    rebuildGalleryCards();
    updateDetailPanel();
}

void LibraryWorkspaceView::updateDetailPanel() {
    const bool valid = m_selectedIdx >= 0 && m_selectedIdx < static_cast<int>(m_visibleRecords.size());
    m_openBtn->setEnabled(valid);
    m_dupBtn->setEnabled(valid);
    m_delBtn->setEnabled(valid);
    m_renameBtn->setEnabled(valid);
    m_renameBox->setEnabled(valid);

    if (!valid) {
        m_detailTitle->setText(ds::tr("Library", "NoSelected"));
        m_detailMeta->setText(ds::tr("Library", "SelectHint"));
        m_renameBox->setText("", false);
        return;
    }
    const ProjectRecord& rec = m_visibleRecords[static_cast<size_t>(m_selectedIdx)];
    const ProjectSummaryMeta meta = extractMeta(rec.projectData);
    m_detailTitle->setText(rec.name);
    m_detailMeta->setText(
        "Modified: " + rec.modifiedAt +
        "\nCreated: " + rec.createdAt +
        "\nNodes: " + std::to_string(meta.nodeCount) +
        "  |  Presets: " + std::to_string(meta.presetCount) +
        "  |  UI Controls: " + std::to_string(meta.uiCount));
    m_renameBox->setText(rec.name, false);
}

void LibraryWorkspaceView::applyTemplateByIndex(int templateIdx, const std::string& projectName) {
    auto* pm = m_ctrl.getProjectManager();
    pm->createNewProject(projectName);

    const ds::Uuid masterId = pm->ensureMasterNode();
    pm->setNodePosition(masterId, 920.0, 140.0);

    if (templateIdx == 1) {
        // 3-Osc Synthesizer
        pm->clearProjectNodes();
        const ds::Uuid mId = pm->ensureMasterNode();
        pm->setNodePosition(mId, 920.0, 160.0);

        auto osc1 = std::make_unique<SampleGroup>();
        osc1->name = "Osc 1 Saw";
        osc1->isOscillator = true;
        osc1->oscEnabled = true;
        osc1->oscParams.waveform = "saw";
        osc1->ampEnv.attack = 0.01;
        osc1->ampEnv.decay = 0.3;
        osc1->ampEnv.sustain = 0.8;
        osc1->ampEnv.release = 0.35;
        const ds::Uuid o1Id = osc1->id;
        pm->addNode(std::move(osc1));
        pm->setNodePosition(o1Id, 160.0, 80.0);

        auto osc2 = std::make_unique<SampleGroup>();
        osc2->name = "Osc 2 Square";
        osc2->isOscillator = true;
        osc2->oscEnabled = true;
        osc2->oscParams.waveform = "square";
        osc2->tuning = -12.0;
        const ds::Uuid o2Id = osc2->id;
        pm->addNode(std::move(osc2));
        pm->setNodePosition(o2Id, 160.0, 220.0);

        auto osc3 = std::make_unique<SampleGroup>();
        osc3->name = "Osc 3 Sub Sine";
        osc3->isOscillator = true;
        osc3->oscEnabled = true;
        osc3->oscParams.waveform = "sine";
        osc3->tuning = -24.0;
        osc3->volume = -6.0;
        const ds::Uuid o3Id = osc3->id;
        pm->addNode(std::move(osc3));
        pm->setNodePosition(o3Id, 160.0, 360.0);

        auto rev = std::make_unique<ReverbNode>();
        rev->name = "Hall Reverb";
        const ds::Uuid revId = rev->id;
        pm->addNode(std::move(rev));
        pm->setNodePosition(revId, 620.0, 160.0);
        pm->getAudioState()->setMasterEffects({revId});

        pm->addConnection({o1Id, "audio_out", revId, "audio_in"});
        pm->addConnection({o2Id, "audio_out", revId, "audio_in"});
        pm->addConnection({o3Id, "audio_out", revId, "audio_in"});
        pm->addConnection({revId, "audio_out", mId, "audio_in"});
    } else if (templateIdx == 2) {
        // Multi-Bus Piano
        auto busClose = std::make_unique<BusNode>();
        busClose->name = "Close Mic Bus";
        busClose->busIndex = 0;
        const ds::Uuid bCloseId = busClose->id;
        pm->addNode(std::move(busClose));
        pm->setNodePosition(bCloseId, 520.0, 80.0);

        auto busRoom = std::make_unique<BusNode>();
        busRoom->name = "Room Ambience Bus";
        busRoom->busIndex = 1;
        busRoom->volume = -4.0;
        const ds::Uuid bRoomId = busRoom->id;
        pm->addNode(std::move(busRoom));
        pm->setNodePosition(bRoomId, 520.0, 220.0);

        auto rev = std::make_unique<ReverbNode>();
        rev->name = "Concert Hall";
        rev->size = 0.72;
        const ds::Uuid revId = rev->id;
        pm->addNode(std::move(rev));
        pm->setNodePosition(revId, 720.0, 220.0);

        pm->addConnection({bCloseId, "audio_out", masterId, "audio_in"});
        pm->addConnection({bRoomId, "audio_out", revId, "audio_in"});
        pm->addConnection({revId, "audio_out", masterId, "audio_in"});
    } else if (templateIdx == 3) {
        // Drum Kit + Compressor
        auto busDrums = std::make_unique<BusNode>();
        busDrums->name = "Drum Smash Bus";
        busDrums->busIndex = 0;
        const ds::Uuid busId = busDrums->id;
        pm->addNode(std::move(busDrums));
        pm->setNodePosition(busId, 480.0, 140.0);

        auto comp = std::make_unique<CompressorNode>();
        comp->name = "Master Compressor";
        comp->threshold = -14.0;
        comp->ratio = 4.0;
        comp->attack = 8.0;
        comp->release = 90.0;
        const ds::Uuid compId = comp->id;
        pm->addNode(std::move(comp));
        pm->setNodePosition(compId, 690.0, 140.0);
        pm->getAudioState()->setMasterEffects({compId});

        pm->addConnection({busId, "audio_out", compId, "audio_in"});
        pm->addConnection({compId, "audio_out", masterId, "audio_in"});
    }
}

void LibraryWorkspaceView::createNewProject() {
    std::string name = ds::trim(m_newNameBox->text());
    if (name.empty()) name = "Untitled Instrument";
    m_newNameBox->setText("", false);

    const int tmplIdx = m_templateCombo ? static_cast<int>(m_templateCombo->selectedIndex()) : 0;
    applyTemplateByIndex(tmplIdx, name);

    const std::string data = ProjectSerializer::saveProject(m_ctrl.getProjectManager());
    const int newId = m_ctrl.getDatabaseManager()->addProject(name, {}, data);
    m_ctrl.getProjectManager()->setCurrentProjectId(newId);
    m_ctrl.getProjectManager()->setDirty(false);
    refreshProjects();
    if (m_onProjectOpened) m_onProjectOpened();
}

void LibraryWorkspaceView::importFromDiskDialog() {
    guik::FileDialogs::openFiles(
        m_app, m_ownerWindow,
        {{"Decent Sampler Preset / Library", "dspreset;dslibrary;dsbundle"},
         {"Decent Sampler XML", "dspreset;xml"},
         {"All Files", "*"}},
        false, {},
        [this](std::vector<std::string> files) {
            if (files.empty()) return;
            importFileFromPath(files.front());
        });
}

bool LibraryWorkspaceView::importFileFromPath(const std::string& path) {
    if (path.empty()) return false;
    auto* pm = m_ctrl.getProjectManager();
    const DsImportResult res = DsPresetImporter::importFromFile(pm, path);
    if (!res.success) {
        if (m_messageDlg) {
            m_messageDlg->showMessage(
                "Import Failed",
                res.errorMsg,
                guik::MessageButtons::Ok,
                guik::MessageSeverity::Danger);
        }
        return false;
    }

    const std::string data = ProjectSerializer::saveProject(pm);
    auto* db = m_ctrl.getDatabaseManager();
    int targetId = -1;
    const std::string importedBase = pm->getProjectBaseDir();
    for (const auto& existing : db->getProjects()) {
        if (!importedBase.empty() && !existing.projectData.empty()) {
            const auto j = nlohmann::json::parse(existing.projectData, nullptr, false);
            if (j.is_object() && j.value("projectBaseDir", std::string{}) == importedBase &&
                existing.name == res.projectName) {
                targetId = existing.id;
                break;
            }
        }
        if (existing.name == res.projectName) {
            targetId = existing.id;
        }
    }

    if (targetId > 0) {
        db->updateProjectData(targetId, data);
    } else {
        targetId = db->addProject(res.projectName, {}, data);
    }
    pm->setCurrentProjectId(targetId);
    pm->setDirty(false);
    refreshProjects();
    if (m_onProjectOpened) m_onProjectOpened();
    return true;
}

void LibraryWorkspaceView::openSelectedProject() {
    if (m_selectedIdx < 0 || m_selectedIdx >= static_cast<int>(m_visibleRecords.size())) return;
    const auto& rec = m_visibleRecords[static_cast<size_t>(m_selectedIdx)];
    const std::string data = m_ctrl.getDatabaseManager()->getProjectData(rec.id);
    if (ProjectSerializer::loadProject(m_ctrl.getProjectManager(), data)) {
        m_ctrl.getProjectManager()->setCurrentProjectId(rec.id);
        m_ctrl.getProjectManager()->setCurrentProjectName(rec.name);
        m_ctrl.getProjectManager()->setDirty(false);
        if (m_onProjectOpened) m_onProjectOpened();
    }
}

void LibraryWorkspaceView::renameSelectedProject() {
    if (m_selectedIdx < 0 || m_selectedIdx >= static_cast<int>(m_visibleRecords.size())) return;
    const std::string newName = ds::trim(m_renameBox->text());
    if (newName.empty()) return;
    ProjectRecord rec = m_visibleRecords[static_cast<size_t>(m_selectedIdx)];
    rec.name = newName;
    if (m_ctrl.getDatabaseManager()->updateProject(rec)) {
        if (m_ctrl.getProjectManager()->getCurrentProjectId() == rec.id) {
            m_ctrl.getProjectManager()->setCurrentProjectName(newName);
        }
        refreshProjects();
    }
}

void LibraryWorkspaceView::duplicateSelectedProject() {
    if (m_selectedIdx < 0 || m_selectedIdx >= static_cast<int>(m_visibleRecords.size())) return;
    const auto& rec = m_visibleRecords[static_cast<size_t>(m_selectedIdx)];
    const std::string copyName = rec.name + " (Copy)";
    const std::string data = m_ctrl.getDatabaseManager()->getProjectData(rec.id);
    m_ctrl.getDatabaseManager()->addProject(copyName, rec.thumbnailPath, data);
    refreshProjects();
}

void LibraryWorkspaceView::deleteSelectedProject() {
    if (m_selectedIdx < 0 || m_selectedIdx >= static_cast<int>(m_visibleRecords.size())) return;
    const ProjectRecord rec = m_visibleRecords[static_cast<size_t>(m_selectedIdx)];
    const auto performDelete = [this, rec]() {
        m_ctrl.getDatabaseManager()->deleteProject(rec.id);
        refreshProjects();
    };
    if (m_messageDlg) {
        m_messageDlg->showMessage(
            ds::tr("Dialog", "ConfirmDeleteTitle"),
            ds::tr("Dialog", "ConfirmDeleteBody") + "\n\n" + rec.name,
            guik::MessageButtons::YesNo,
            guik::MessageSeverity::Danger,
            [performDelete](guik::MessageButton r) {
                if (r == guik::MessageButton::Yes) performDelete();
            });
    } else {
        performDelete();
    }
}

} // namespace ds::ui
