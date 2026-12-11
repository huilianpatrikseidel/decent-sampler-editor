#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace ds {

/// 128-bit UUID v4 with exact string compatibility with legacy QUuid::toString()
/// ("{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}") and O(1) 64-bit audio-thread key.
struct Uuid {
    std::array<uint8_t, 16> bytes{};

    constexpr Uuid() noexcept = default;

    [[nodiscard]] static Uuid createUuid();
    [[nodiscard]] static Uuid fromString(std::string_view text) noexcept;

    [[nodiscard]] constexpr bool isNull() const noexcept {
        for (uint8_t b : bytes) {
            if (b != 0) return false;
        }
        return true;
    }

    /// Formats as "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}" (exact QUuid::WithBraces parity).
    [[nodiscard]] std::string toString(bool withBraces = true) const;

    /// Deterministic non-zero 64-bit hash key for RT audio thread lookups (returns 0 iff isNull()).
    [[nodiscard]] uint64_t fastId() const noexcept {
        if (isNull()) return 0;
        uint64_t hi = 0;
        uint64_t lo = 0;
        for (int i = 0; i < 8; ++i) {
            hi = (hi << 8) | bytes[static_cast<size_t>(i)];
            lo = (lo << 8) | bytes[static_cast<size_t>(i + 8)];
        }
        // SplitMix64 combine
        uint64_t h = hi ^ (lo + 0x9e3779b97f4a7c15ULL + (hi << 6) + (hi >> 2));
        h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
        h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
        h = h ^ (h >> 31);
        return h == 0 ? 1ULL : h;
    }

    constexpr auto operator<=>(const Uuid&) const noexcept = default;
};

} // namespace ds

template <>
struct std::hash<ds::Uuid> {
    size_t operator()(const ds::Uuid& u) const noexcept {
        return static_cast<size_t>(u.fastId());
    }
};
