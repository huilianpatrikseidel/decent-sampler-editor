#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "CoreLibExport.h"
#include "models/AudioNodes.h"

class CORELIB_EXPORT AutoMapper {
public:
    enum class MappingMode {
        Tonal,
        Percussive
    };

    struct ParseResult {
        std::string filePath;
        int rootNote = -1;
        int loVel = 1;
        int hiVel = 127;
        int seqPosition = 1;
        std::string micLayer = "Close";
    };

    [[nodiscard]] static std::vector<Zone> mapFiles(const std::vector<std::string>& filePaths,
                                                    MappingMode mode = MappingMode::Tonal,
                                                    int defaultRoot = 60);

private:
    [[nodiscard]] static ParseResult parseFilename(std::string_view filePath);
    [[nodiscard]] static int noteNameToMidi(std::string_view noteName);
    static void applyTonalSpread(std::vector<Zone>& zones);
};
