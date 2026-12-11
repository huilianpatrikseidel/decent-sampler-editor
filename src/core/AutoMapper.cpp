#include "AutoMapper.h"

#include <algorithm>
#include <map>
#include <regex>

#include "common/Utf8.h"

int AutoMapper::noteNameToMidi(std::string_view noteName) {
    static const std::regex re(R"(^([A-Ga-g])([#b]?)(-?\d+))");
    std::cmatch match;
    if (!std::regex_search(noteName.data(), noteName.data() + noteName.size(), match, re)) {
        return -1;
    }

    const char noteChar = static_cast<char>(std::toupper(static_cast<unsigned char>(match[1].str()[0])));
    const std::string acc = match[2].str();
    const int octave = ds::parseInt(match[3].str());

    int base = 0;
    switch (noteChar) {
        case 'C': base = 0; break;
        case 'D': base = 2; break;
        case 'E': base = 4; break;
        case 'F': base = 5; break;
        case 'G': base = 7; break;
        case 'A': base = 9; break;
        case 'B': base = 11; break;
        default: return -1;
    }

    if (acc == "#") ++base;
    else if (acc == "b") --base;

    return (octave + 1) * 12 + base;
}

AutoMapper::ParseResult AutoMapper::parseFilename(std::string_view filePath) {
    ParseResult res;
    res.filePath = std::string(filePath);
    const std::string baseName = ds::completeBaseNameOf(filePath);

    static const std::regex noteRe(R"(([A-Ga-g][#b]?-?\d+))");
    std::smatch noteMatch;
    if (std::regex_search(baseName, noteMatch, noteRe)) {
        res.rootNote = noteNameToMidi(noteMatch[1].str());
    }

    static const std::regex velRangeRe(R"(v(?:el)?(\d{1,3})-v?(?:el)?(\d{1,3}))", std::regex_constants::icase);
    std::smatch velRangeMatch;
    if (std::regex_search(baseName, velRangeMatch, velRangeRe)) {
        res.loVel = std::clamp(ds::parseInt(velRangeMatch[1].str()), 1, 127);
        res.hiVel = std::clamp(ds::parseInt(velRangeMatch[2].str()), 1, 127);
    } else {
        static const std::regex velSingleRe(R"(v(?:el)?(\d{1,3}))", std::regex_constants::icase);
        std::smatch velSingleMatch;
        if (std::regex_search(baseName, velSingleMatch, velSingleRe)) {
            res.loVel = 1;
            res.hiVel = std::clamp(ds::parseInt(velSingleMatch[1].str()), 1, 127);
        }
    }

    static const std::regex rrRe(R"(rr(\d+))", std::regex_constants::icase);
    std::smatch rrMatch;
    if (std::regex_search(baseName, rrMatch, rrRe)) {
        res.seqPosition = std::max(1, ds::parseInt(rrMatch[1].str()));
    } else {
        static const std::regex endNumRe(R"(_(\d+)$)");
        std::smatch endNumMatch;
        if (std::regex_search(baseName, endNumMatch, endNumRe)) {
            res.seqPosition = std::max(1, ds::parseInt(endNumMatch[1].str()));
        }
    }

    return res;
}

std::vector<Zone> AutoMapper::mapFiles(const std::vector<std::string>& filePaths, MappingMode mode, int defaultRoot) {
    std::vector<Zone> finalZones;
    std::vector<ParseResult> parsed;
    parsed.reserve(filePaths.size());

    int currentRoot = defaultRoot;
    for (const std::string& path : filePaths) {
        ParseResult r = parseFilename(path);
        if (r.rootNote == -1) {
            r.rootNote = currentRoot;
            if (mode == MappingMode::Percussive) ++currentRoot;
        }
        parsed.push_back(std::move(r));
    }

    std::sort(parsed.begin(), parsed.end(), [](const ParseResult& a, const ParseResult& b) {
        if (a.rootNote != b.rootNote) return a.rootNote < b.rootNote;
        if (a.hiVel != b.hiVel) return a.hiVel < b.hiVel;
        return a.seqPosition < b.seqPosition;
    });

    std::map<int, std::vector<ParseResult*>> noteGroups;
    for (auto& p : parsed) {
        noteGroups[p.rootNote].push_back(&p);
    }

    for (auto& [root, group] : noteGroups) {
        (void)root;
        std::vector<int> velTops;
        for (auto* p : group) {
            if (std::find(velTops.begin(), velTops.end(), p->hiVel) == velTops.end()) {
                velTops.push_back(p->hiVel);
            }
        }
        std::sort(velTops.begin(), velTops.end());

        for (auto* p : group) {
            const auto it = std::find(velTops.begin(), velTops.end(), p->hiVel);
            const size_t idx = static_cast<size_t>(std::distance(velTops.begin(), it));
            p->loVel = (idx == 0) ? 1 : velTops[idx - 1] + 1;
        }
    }

    finalZones.reserve(parsed.size());
    for (const auto& p : parsed) {
        Zone z;
        z.samplePath = p.filePath;
        z.rootNote = p.rootNote;
        z.loNote = p.rootNote;
        z.hiNote = p.rootNote;
        z.loVel = p.loVel;
        z.hiVel = p.hiVel;
        z.seqPosition = p.seqPosition;
        z.micLayer = p.micLayer;
        finalZones.push_back(std::move(z));
    }

    if (mode == MappingMode::Tonal) {
        applyTonalSpread(finalZones);
    }

    return finalZones;
}

void AutoMapper::applyTonalSpread(std::vector<Zone>& zones) {
    if (zones.empty()) return;

    std::map<int, std::vector<Zone*>> noteGroups;
    for (auto& z : zones) {
        noteGroups[z.rootNote].push_back(&z);
    }

    std::vector<int> sortedRoots;
    sortedRoots.reserve(noteGroups.size());
    for (const auto& [root, _] : noteGroups) {
        sortedRoots.push_back(root);
    }

    for (size_t i = 0; i < sortedRoots.size(); ++i) {
        const int currentRoot = sortedRoots[i];
        int loBound = 0;
        int hiBound = 127;

        if (i > 0) {
            const int prevRoot = sortedRoots[i - 1];
            loBound = prevRoot + (currentRoot - prevRoot) / 2 + 1;
        }
        if (i + 1 < sortedRoots.size()) {
            const int nextRoot = sortedRoots[i + 1];
            hiBound = currentRoot + (nextRoot - currentRoot) / 2;
        }

        for (Zone* z : noteGroups[currentRoot]) {
            z->loNote = loBound;
            z->hiNote = hiBound;
        }
    }
}
