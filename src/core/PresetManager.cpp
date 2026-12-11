#include "PresetManager.h"

#include "ProjectManager.h"
#include "ProjectSerializer.h"

PresetManager::PresetManager(ProjectManager* pm) : m_pm(pm) {
    clear();
}

void PresetManager::clear() {
    m_presets.clear();
    Preset p;
    p.name = "Init";
    p.state = nlohmann::json::object();
    m_presets.push_back(std::move(p));
    m_activePresetIndex = 0;
}

std::string PresetManager::generateUniquePresetName(const std::string& baseName) const {
    std::string name = baseName;
    int counter = 1;
    for (;;) {
        bool unique = true;
        for (const auto& p : m_presets) {
            if (p.name == name) {
                unique = false;
                break;
            }
        }
        if (unique) return name;
        name = baseName + " (" + std::to_string(counter++) + ")";
    }
}

void PresetManager::addPreset(const std::string& name) {
    Preset p;
    p.name = generateUniquePresetName(name);
    p.state = nlohmann::json::object();
    m_presets.push_back(std::move(p));
    m_pm->setDirty(true);
}

bool PresetManager::removePreset(int index) {
    if (m_presets.size() <= 1 || index < 0 || index >= static_cast<int>(m_presets.size())) return false;
    m_presets.erase(m_presets.begin() + index);
    if (m_activePresetIndex == index) {
        switchPreset(0);
    } else if (m_activePresetIndex > index) {
        --m_activePresetIndex;
    }
    m_pm->setDirty(true);
    return true;
}

bool PresetManager::renamePreset(int index, const std::string& newName) {
    if (index < 0 || index >= static_cast<int>(m_presets.size())) return false;
    for (size_t i = 0; i < m_presets.size(); ++i) {
        if (static_cast<int>(i) != index && m_presets[i].name == newName) return false;
    }
    m_presets[static_cast<size_t>(index)].name = newName;
    m_pm->setDirty(true);
    return true;
}

bool PresetManager::switchPreset(int index) {
    if (index < 0 || index >= static_cast<int>(m_presets.size())) return false;
    if (m_activePresetIndex == index) return true;

    if (m_activePresetIndex >= 0 && m_activePresetIndex < static_cast<int>(m_presets.size())) {
        m_presets[static_cast<size_t>(m_activePresetIndex)].state = ProjectSerializer::serializeState(m_pm);
    }

    m_activePresetIndex = index;
    m_pm->clearProjectNodes();

    ProjectSerializer::deserializeState(m_pm, m_presets[static_cast<size_t>(m_activePresetIndex)].state);

    m_pm->setDirty(true);
    m_pm->onProjectLoaded.emit();
    return true;
}

int PresetManager::getPresetCount() const noexcept {
    return static_cast<int>(m_presets.size());
}

std::string PresetManager::getPresetName(int index) const {
    if (index >= 0 && index < static_cast<int>(m_presets.size())) {
        return m_presets[static_cast<size_t>(index)].name;
    }
    return {};
}

nlohmann::json PresetManager::getPresetState(int index) const {
    if (index == m_activePresetIndex) return ProjectSerializer::serializeState(m_pm);
    if (index >= 0 && index < static_cast<int>(m_presets.size())) {
        return m_presets[static_cast<size_t>(index)].state;
    }
    return nlohmann::json::object();
}
