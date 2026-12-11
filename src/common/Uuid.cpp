#include "common/Uuid.h"

#include <cstdio>
#include <random>

namespace ds {

namespace {

int hexDigit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

} // namespace

Uuid Uuid::createUuid() {
    thread_local std::mt19937_64 rng([]() {
        std::random_device rd;
        std::seed_seq seq{rd(), rd(), rd(), rd()};
        return std::mt19937_64(seq);
    }());

    const uint64_t a = rng();
    const uint64_t b = rng();

    Uuid u;
    for (int i = 0; i < 8; ++i) {
        u.bytes[static_cast<size_t>(i)] = static_cast<uint8_t>((a >> (56 - i * 8)) & 0xFFu);
        u.bytes[static_cast<size_t>(i + 8)] = static_cast<uint8_t>((b >> (56 - i * 8)) & 0xFFu);
    }
    // RFC 4122 Version 4 + Variant 1
    u.bytes[6] = static_cast<uint8_t>((u.bytes[6] & 0x0Fu) | 0x40u);
    u.bytes[8] = static_cast<uint8_t>((u.bytes[8] & 0x3Fu) | 0x80u);
    return u;
}

Uuid Uuid::fromString(std::string_view text) noexcept {
    if (text.empty()) return {};
    if (text.size() >= 2 && text.front() == '{' && text.back() == '}') {
        text.remove_prefix(1);
        text.remove_suffix(1);
    }

    Uuid u;
    size_t byteIdx = 0;
    int highNibble = -1;

    for (char c : text) {
        if (c == '-') continue;
        const int v = hexDigit(c);
        if (v < 0) return {};
        if (highNibble < 0) {
            highNibble = v;
        } else {
            if (byteIdx >= 16) return {};
            u.bytes[byteIdx++] = static_cast<uint8_t>((highNibble << 4) | v);
            highNibble = -1;
        }
    }

    if (byteIdx != 16 || highNibble >= 0) {
        return {};
    }
    return u;
}

std::string Uuid::toString(bool withBraces) const {
    char buf[40];
    std::snprintf(
        buf, sizeof(buf),
        withBraces
            ? "{%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x}"
            : "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
        bytes[0], bytes[1], bytes[2], bytes[3],
        bytes[4], bytes[5],
        bytes[6], bytes[7],
        bytes[8], bytes[9],
        bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
    return std::string(buf);
}

} // namespace ds
