#pragma once

#include <string>

#include "../transpilers/TranspilersLibExport.h"

class ProjectManager;

struct DsImportResult {
    bool success = false;
    std::string projectName;
    std::string errorMsg;
    int groupCount = 0;
    int zoneCount = 0;
    int effectCount = 0;
    int busCount = 0;
    int uiControlCount = 0;
    int modulatorCount = 0;
    int presetCount = 0;
};

class TRANSPILERSLIB_EXPORT DsPresetImporter {
public:
    /// Import either a `.dspreset` XML file or a `.dslibrary`/`.dsbundle` archive into `pm`.
    [[nodiscard]] static DsImportResult importFromFile(ProjectManager* pm, const std::string& filePath);

    /// Parse and populate `pm` directly from Decent Sampler XML text.
    [[nodiscard]] static DsImportResult importDsPresetXml(
        ProjectManager* pm,
        const std::string& xmlText,
        const std::string& baseDir = {},
        const std::string& fallbackName = "Imported Instrument");
};
