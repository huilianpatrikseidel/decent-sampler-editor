#include "UiStateSerializer.h"

#include "../ProjectManager.h"
#include "../factories/UiComponentFactory.h"
#include "../models/ProjectStates.h"

nlohmann::json UiStateSerializer::serialize(const ProjectManager* pm) {
    nlohmann::json state = nlohmann::json::object();
    auto* ui = pm->getUiState();

    double vx = 0.0, vy = 0.0, vz = 1.0;
    ui->getViewport(vx, vy, vz);
    state["viewportX"] = vx;
    state["viewportY"] = vy;
    state["viewportZoom"] = vz;

    state["uiWidth"] = ui->getWidth();
    state["uiHeight"] = ui->getHeight();
    state["uiBgImage"] = ui->getBgImage();
    state["uiBgColor"] = ui->getBgColorHex();
    state["uiCoverArt"] = ui->getCoverArt();
    state["uiLayoutMode"] = ui->getLayoutMode();
    state["uiTabs"] = ui->getTabNames();
    state["uiActiveTab"] = ui->getActiveTabName();
    state["uiBgMode"] = static_cast<int>(ui->getBgMode());

    nlohmann::json uiArray = nlohmann::json::array();
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        uiArray.push_back(comp->toJson());
    }
    state["components"] = std::move(uiArray);

    return state;
}

void UiStateSerializer::deserialize(ProjectManager* pm, const nlohmann::json& json) {
    if (!json.is_object()) return;
    auto* ui = pm->getUiState();

    if (json.contains("viewportX") && json.contains("viewportY") && json.contains("viewportZoom")) {
        ui->setViewport(json.value("viewportX", 0.0), json.value("viewportY", 0.0), json.value("viewportZoom", 1.0));
    }
    if (json.contains("uiWidth")) ui->setWidth(json.value("uiWidth", 812));
    if (json.contains("uiHeight")) ui->setHeight(json.value("uiHeight", 375));
    if (json.contains("uiBgImage")) ui->setBgImage(json.value("uiBgImage", std::string{}));
    if (json.contains("uiBgColor")) ui->setBgColorHex(json.value("uiBgColor", std::string{}));
    if (json.contains("uiCoverArt")) ui->setCoverArt(json.value("uiCoverArt", std::string{}));
    if (json.contains("uiLayoutMode")) ui->setLayoutMode(json.value("uiLayoutMode", std::string("relative")));
    if (json.contains("uiTabs") && json["uiTabs"].is_array()) {
        std::vector<std::string> tabs;
        for (const auto& t : json["uiTabs"]) if (t.is_string()) tabs.push_back(t.get<std::string>());
        ui->setTabNames(std::move(tabs));
    }
    if (json.contains("uiActiveTab")) ui->setActiveTabName(json.value("uiActiveTab", std::string("main")));
    if (json.contains("uiBgMode")) ui->setBgMode(static_cast<BgMode>(json.value("uiBgMode", 0)));

    if (json.contains("components") && json["components"].is_array()) {
        for (const auto& item : json["components"]) {
            if (auto comp = UiComponentFactory::fromJson(item)) {
                pm->addUiComponent(std::move(comp));
            }
        }
    }
}
