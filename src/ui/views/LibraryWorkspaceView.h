#pragma once

#include <functional>
#include <string>
#include <vector>

#include <guik/guik.hpp>

#include "core/ApplicationController.h"
#include "core/DatabaseManager.h"
#include "ui/AppUiLibExport.h"

namespace ds::ui {

/// Libraries Gallery workspace: responsive 3-column project card grid, search filter,
/// starter templates (+ New), and .dspreset / .dslibrary XML importer.
class APPUILIB_EXPORT LibraryWorkspaceView {
public:
    LibraryWorkspaceView(guik::ApplicationContext& app,
                         guik::Widget* parent,
                         ApplicationController& ctrl,
                         std::function<void()> onProjectOpened,
                         guik::MessageDialog* messageDialog = nullptr,
                         guik::Window* ownerWindow = nullptr);

    [[nodiscard]] guik::Widget* root() const noexcept { return m_root; }

    void refreshProjects();
    void refreshLocalization();

    void createNewProject();
    void importFromDiskDialog();
    bool importFileFromPath(const std::string& path);
    void openSelectedProject();
    void renameSelectedProject();
    void duplicateSelectedProject();
    void deleteSelectedProject();

private:
    void applyTemplateByIndex(int templateIdx, const std::string& projectName);
    void rebuildGalleryCards();
    void updateDetailPanel();
    void selectProjectIndex(int idx);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    std::function<void()> m_onProjectOpened;
    guik::MessageDialog* m_messageDlg{nullptr};
    guik::Window* m_ownerWindow{nullptr};

    guik::Widget* m_root{nullptr};
    guik::Label* m_headingLabel{nullptr};
    guik::Badge* m_countBadge{nullptr};
    guik::Textbox* m_searchBox{nullptr};
    guik::Textbox* m_newNameBox{nullptr};
    guik::DropdownList* m_templateCombo{nullptr};
    guik::Button* m_newBtn{nullptr};
    guik::Button* m_importBtn{nullptr};

    guik::ScrollView* m_galleryScroll{nullptr};
    guik::Widget* m_galleryContent{nullptr};
    guik::Card* m_detailCard{nullptr};

    guik::Label* m_detailTitle{nullptr};
    guik::Label* m_detailMeta{nullptr};
    guik::Textbox* m_renameBox{nullptr};
    guik::Button* m_renameBtn{nullptr};
    guik::Button* m_openBtn{nullptr};
    guik::Button* m_dupBtn{nullptr};
    guik::Button* m_delBtn{nullptr};

    std::vector<ProjectRecord> m_visibleRecords;
    int m_selectedIdx{-1};
};

} // namespace ds::ui
