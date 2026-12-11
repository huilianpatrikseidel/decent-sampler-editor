#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ProjectManager.h"
#include "../transpilers/TranspilersLibExport.h"

class TRANSPILERSLIB_EXPORT BundleExporter {
public:
    /// Callback returning encoded PNG bytes for the instrument background (e.g. via guik::DesignerCanvas::renderToOffscreenPng).
    using BackgroundRasterizer = std::function<std::vector<uint8_t>(const ProjectManager*)>;

    static void setRasterizer(BackgroundRasterizer r);

    static bool exportToDsPreset(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg);
    static bool exportToDecentSampler(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg);
    static bool exportToSfz(const ProjectManager* pm, std::string_view outputPath, std::string& errorMsg);

    [[nodiscard]] static std::string getSafeExportName(std::string_view originalPath, bool asFlac);
    [[nodiscard]] static std::string getBundleSampleName(std::string_view originalPath);
};
