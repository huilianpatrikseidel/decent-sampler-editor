#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace ds {

/// Compact RFC 1321 MD5 hasher (used for FLAC STREAMINFO MD5 and safe bundle export filenames).
class Md5 {
public:
    Md5() { reset(); }

    void reset() noexcept {
        m_state = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
        m_totalBytes = 0;
        m_bufLen = 0;
    }

    void update(const void* data, size_t len) noexcept {
        const auto* bytes = static_cast<const uint8_t*>(data);
        m_totalBytes += len;

        size_t offset = 0;
        if (m_bufLen > 0) {
            const size_t need = 64 - m_bufLen;
            if (len < need) {
                std::memcpy(m_buf.data() + m_bufLen, bytes, len);
                m_bufLen += len;
                return;
            }
            std::memcpy(m_buf.data() + m_bufLen, bytes, need);
            transform(m_buf.data());
            m_bufLen = 0;
            offset += need;
        }

        while (offset + 64 <= len) {
            transform(bytes + offset);
            offset += 64;
        }

        if (offset < len) {
            m_bufLen = len - offset;
            std::memcpy(m_buf.data(), bytes + offset, m_bufLen);
        }
    }

    void update(std::string_view sv) noexcept {
        update(sv.data(), sv.size());
    }

    [[nodiscard]] std::array<uint8_t, 16> finalize() noexcept {
        const uint64_t totalBits = m_totalBytes * 8ULL;
        const uint8_t padStart = 0x80u;
        update(&padStart, 1);

        uint8_t zero = 0;
        while (m_bufLen != 56) {
            update(&zero, 1);
        }

        uint8_t lenBytes[8];
        for (int i = 0; i < 8; ++i) {
            lenBytes[i] = static_cast<uint8_t>((totalBits >> (8 * i)) & 0xFFu);
        }
        update(lenBytes, 8);

        std::array<uint8_t, 16> digest{};
        for (int i = 0; i < 4; ++i) {
            digest[static_cast<size_t>(i * 4 + 0)] = static_cast<uint8_t>(m_state[static_cast<size_t>(i)] & 0xFFu);
            digest[static_cast<size_t>(i * 4 + 1)] = static_cast<uint8_t>((m_state[static_cast<size_t>(i)] >> 8) & 0xFFu);
            digest[static_cast<size_t>(i * 4 + 2)] = static_cast<uint8_t>((m_state[static_cast<size_t>(i)] >> 16) & 0xFFu);
            digest[static_cast<size_t>(i * 4 + 3)] = static_cast<uint8_t>((m_state[static_cast<size_t>(i)] >> 24) & 0xFFu);
        }
        return digest;
    }

    [[nodiscard]] static std::string hexHash(std::string_view sv) {
        Md5 md5;
        md5.update(sv);
        const auto d = md5.finalize();
        char out[33];
        for (size_t i = 0; i < 16; ++i) {
            std::snprintf(out + i * 2, 3, "%02x", d[i]);
        }
        out[32] = '\0';
        return std::string(out, 32);
    }

private:
    static inline uint32_t rotl(uint32_t x, uint32_t n) noexcept {
        return (x << n) | (x >> (32u - n));
    }

    void transform(const uint8_t block[64]) noexcept {
        static constexpr uint32_t kShifts[64] = {
            7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
            5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20, 5,  9, 14, 20,
            4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
            6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
        };
        static constexpr uint32_t kTable[64] = {
            0xd76aa478u, 0xe8c7b756u, 0x242070dbu, 0xc1bdceeeu, 0xf57c0fafu, 0x4787c62au, 0xa8304613u, 0xfd469501u,
            0x698098d8u, 0x8b44f7afu, 0xffff5bb1u, 0x895cd7beu, 0x6b901122u, 0xfd987193u, 0xa679438eu, 0x49b40821u,
            0xf61e2562u, 0xc040b340u, 0x265e5a51u, 0xe9b6c7aau, 0xd62f105du, 0x02441453u, 0xd8a1e681u, 0xe7d3fbc8u,
            0x21e1cde6u, 0xc33707d6u, 0xf4d50d87u, 0x455a14edu, 0xa9e3e905u, 0xfcefa3f8u, 0x676f02d9u, 0x8d2a4c8au,
            0xfffa3942u, 0x8771f681u, 0x6d9d6122u, 0xfde5380cu, 0xa4beea44u, 0x4bdecfa9u, 0xf6bb4b60u, 0xbebfbc70u,
            0x289b7ec6u, 0xeaa127fau, 0xd4ef3085u, 0x04881d05u, 0xd9d4d039u, 0xe6db99e5u, 0x1fa27cf8u, 0xc4ac5665u,
            0xf4292244u, 0x432aff97u, 0xab9423a7u, 0xfc93a039u, 0x655b59c3u, 0x8f0ccc92u, 0xffeff47du, 0x85845dd1u,
            0x6fa87e4fu, 0xfe2ce6e0u, 0xa3014314u, 0x4e0811a1u, 0xf7537e82u, 0xbd3af235u, 0x2ad7d2bbu, 0xeb86d391u
        };

        uint32_t m[16];
        for (int i = 0; i < 16; ++i) {
            m[i] = static_cast<uint32_t>(block[i * 4 + 0])
                 | (static_cast<uint32_t>(block[i * 4 + 1]) << 8)
                 | (static_cast<uint32_t>(block[i * 4 + 2]) << 16)
                 | (static_cast<uint32_t>(block[i * 4 + 3]) << 24);
        }

        uint32_t a = m_state[0], b = m_state[1], c = m_state[2], d = m_state[3];
        for (uint32_t i = 0; i < 64; ++i) {
            uint32_t f = 0, g = 0;
            if (i < 16) {
                f = (b & c) | ((~b) & d);
                g = i;
            } else if (i < 32) {
                f = (d & b) | ((~d) & c);
                g = (5u * i + 1u) % 16u;
            } else if (i < 48) {
                f = b ^ c ^ d;
                g = (3u * i + 5u) % 16u;
            } else {
                f = c ^ (b | (~d));
                g = (7u * i) % 16u;
            }
            const uint32_t tmp = d;
            d = c;
            c = b;
            b = b + rotl(a + f + kTable[i] + m[g], kShifts[i]);
            a = tmp;
        }

        m_state[0] += a;
        m_state[1] += b;
        m_state[2] += c;
        m_state[3] += d;
    }

    std::array<uint32_t, 4> m_state{};
    std::array<uint8_t, 64> m_buf{};
    uint64_t m_totalBytes{0};
    size_t m_bufLen{0};
};

} // namespace ds
