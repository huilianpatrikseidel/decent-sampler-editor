#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "CoreLibExport.h"

class ProjectManager;

class CORELIB_EXPORT PresetManager {
public:
    explicit PresetManager(ProjectManager* pm);

    struct Preset {
        std::string name;
        nlohmann::json state;
    };

    void clear();
    void addPreset(const std::string& name);
    bool removePreset(int index);
    bool renamePreset(int index, const std::string& newName);
    bool switchPreset(int index);

    [[nodiscard]] int getActivePresetIndex() const noexcept { return m_activePresetIndex; }
    void setActivePresetIndex(int index) noexcept { m_activePresetIndex = index; }

    [[nodiscard]] std::string getPresetName(int index) const;
    [[nodiscard]] int getPresetCount() const noexcept;
    [[nodiscard]] nlohmann::json getPresetState(int index) const;

    [[nodiscard]] std::vector<Preset>& getPresets() noexcept { return m_presets; }
    [[nodiscard]] const std::vector<Preset>& getPresets() const noexcept { return m_presets; }

private:
    [[nodiscard]] std::string generateUniquePresetName(const std::string& baseName) const;

    ProjectManager* m_pm;
    std::vector<Preset> m_presets;
    int m_activePresetIndex = 0;
};
