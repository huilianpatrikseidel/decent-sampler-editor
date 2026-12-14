#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

#include "common/Utf8.h"

namespace ds {

struct DsRgba8 {
    uint8_t r{255};
    uint8_t g{255};
    uint8_t b{255};
    uint8_t a{255};
};

/// Parses a Decent Sampler color token (AARRGGBB, #AARRGGBB, RRGGBB, #RRGGBB, or common CSS names) into 8-bit RGBA.
[[nodiscard]] inline std::optional<DsRgba8> parseDsColorRgba8(std::string_view raw) {
    std::string s = ds::toLowerAscii(ds::trim(raw));
    if (s.empty()) return std::nullopt;
    if (s == "transparent") return DsRgba8{0, 0, 0, 0};
    if (s == "black") return DsRgba8{0, 0, 0, 255};
    if (s == "white") return DsRgba8{255, 255, 255, 255};
    if (s == "red") return DsRgba8{255, 0, 0, 255};
    if (s == "green") return DsRgba8{0, 255, 0, 255};
    if (s == "blue") return DsRgba8{0, 0, 255, 255};
    if (s == "grey" || s == "gray") return DsRgba8{128, 128, 128, 255};

    if (!s.empty() && s.front() == '#') s.erase(s.begin());
    if (s.size() != 6 && s.size() != 8) return std::nullopt;
    for (char ch : s) {
        if (!std::isxdigit(static_cast<unsigned char>(ch))) return std::nullopt;
    }

    auto hexByte = [&](size_t pos) -> uint8_t {
        char buf[3] = {s[pos], s[pos + 1], '\0'};
        return static_cast<uint8_t>(std::strtoul(buf, nullptr, 16) & 0xFFu);
    };

    if (s.size() == 6) {
        return DsRgba8{hexByte(0), hexByte(2), hexByte(4), 255};
    }
    // 8-digit hex in Decent Sampler Appendix A is AARRGGBB.
    return DsRgba8{hexByte(2), hexByte(4), hexByte(6), hexByte(0)};
}

/// Normalizes any valid DS color string to uppercase "#AARRGGBB" (preserving alpha).
[[nodiscard]] inline std::string normalizeDsHashArgb(std::string_view raw,
                                                   std::string_view fallback = "#FFFFFFFF") {
    const auto parsed = parseDsColorRgba8(raw);
    if (!parsed) return std::string(fallback);
    static constexpr char kHex[] = "0123456789ABCDEF";
    auto pushByte = [](std::string& out, uint8_t v) {
        out.push_back(kHex[(v >> 4) & 0xF]);
        out.push_back(kHex[v & 0xF]);
    };
    std::string out = "#";
    pushByte(out, parsed->a);
    pushByte(out, parsed->r);
    pushByte(out, parsed->g);
    pushByte(out, parsed->b);
    return out;
}

/// Formats any valid DS color string to uppercase "AARRGGBB" (without '#') for DS XML output.
[[nodiscard]] inline std::string toDsXmlArgb(std::string_view raw,
                                             std::string_view fallback = "FFFFFFFF") {
    const std::string normalized = normalizeDsHashArgb(raw, "");
    if (normalized.size() == 9 && normalized.front() == '#') {
        return normalized.substr(1);
    }
    return std::string(fallback);
}

} // namespace ds
