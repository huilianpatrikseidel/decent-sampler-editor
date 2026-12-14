#include "e2e_harness.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>

#include <SDL3/SDL_scancode.h>
#include <catch2/catch_test_macros.hpp>
#include <miniz.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "core/AppSettings.h"

namespace ds_e2e {

namespace {

std::optional<std::string> getEnvVar(const char* name) {
#ifdef _WIN32
    char* buf = nullptr;
    size_t len = 0;
    if (_dupenv_s(&buf, &len, name) != 0 || !buf) {
        return std::nullopt;
    }
    std::string val(buf);
    std::free(buf);
    return val;
#else
    const char* val = std::getenv(name);
    if (!val) {
        return std::nullopt;
    }
    return std::string(val);
#endif
}

void setEnvVar(const char* name, const std::optional<std::string>& val) {
#ifdef _WIN32
    _putenv_s(name, val.has_value() ? val->c_str() : "");
#else
    if (val.has_value()) {
        ::setenv(name, val->c_str(), 1);
    } else {
        ::unsetenv(name);
    }
#endif
}

void appendLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

void appendLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

uint32_t readBe32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

guik::ApplicationConfig makeHeadlessAppConfig(const HeadlessUiConfig& cfg) {
    guik::ApplicationConfig appCfg;
    appCfg.initial_theme = cfg.initialTheme;
    appCfg.locale = cfg.locale;
    appCfg.headless = true;
    appCfg.task_pool_workers = cfg.taskPoolWorkers;
    return appCfg;
}

class DeterministicUuidGen {
public:
    std::string next(bool withBraces) {
        const uint64_t a = ++m_seq;
        const uint64_t b = 0x9E3779B97F4A7C15ULL ^ (a * 0xBF58476D1CE4E5B9ULL);
        char buf[40]{};
        const uint32_t p1 = static_cast<uint32_t>(a & 0xFFFFFFFFu);
        const uint16_t p2 = static_cast<uint16_t>((a >> 32) & 0xFFFFu);
        const uint16_t p3 = static_cast<uint16_t>(0x4000u | ((b >> 48) & 0x0FFFu));
        const uint16_t p4 = static_cast<uint16_t>(0x8000u | ((b >> 32) & 0x3FFFu));
        const uint64_t p5 = (b & 0x0000FFFFFFFFFFFFULL) ^ 0x0000A1B2C3D4E5F6ULL;
        std::snprintf(buf, sizeof(buf),
                      withBraces ? "{%08x-%04x-%04x-%04x-%012llx}"
                                 : "%08x-%04x-%04x-%04x-%012llx",
                      p1, p2, p3, p4, static_cast<unsigned long long>(p5 & 0xFFFFFFFFFFFFULL));
        return std::string(buf);
    }

private:
    uint64_t m_seq = 0x1000u;
};

struct SqliteCloser {
    sqlite3* db = nullptr;
    ~SqliteCloser() {
        if (db) {
            sqlite3_close(db);
        }
    }
};

struct StmtFinalizer {
    sqlite3_stmt* stmt = nullptr;
    ~StmtFinalizer() {
        if (stmt) {
            sqlite3_finalize(stmt);
        }
    }
};

void appendUtf8Codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

std::string decodeXmlEntities(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '&') {
            out.push_back(input[i]);
            continue;
        }
        const size_t semi = input.find(';', i + 1);
        if (semi == std::string_view::npos || semi - i > 12) {
            out.push_back(input[i]);
            continue;
        }
        const std::string_view entity = input.substr(i + 1, semi - i - 1);
        if (entity == "amp") {
            out.push_back('&');
        } else if (entity == "lt") {
            out.push_back('<');
        } else if (entity == "gt") {
            out.push_back('>');
        } else if (entity == "quot") {
            out.push_back('"');
        } else if (entity == "apos") {
            out.push_back('\'');
        } else if (entity.size() >= 2 && entity[0] == '#') {
            uint32_t cp = 0;
            bool ok = true;
            if (entity[1] == 'x' || entity[1] == 'X') {
                if (entity.size() == 2) ok = false;
                for (size_t k = 2; k < entity.size(); ++k) {
                    const char c = entity[k];
                    cp <<= 4;
                    if (c >= '0' && c <= '9') cp |= static_cast<uint32_t>(c - '0');
                    else if (c >= 'a' && c <= 'f') cp |= static_cast<uint32_t>(c - 'a' + 10);
                    else if (c >= 'A' && c <= 'F') cp |= static_cast<uint32_t>(c - 'A' + 10);
                    else { ok = false; break; }
                }
            } else {
                for (size_t k = 1; k < entity.size(); ++k) {
                    const char c = entity[k];
                    if (c >= '0' && c <= '9') {
                        cp = cp * 10u + static_cast<uint32_t>(c - '0');
                    } else {
                        ok = false;
                        break;
                    }
                }
            }
            if (ok && cp > 0) {
                appendUtf8Codepoint(out, cp);
            } else {
                out.append(input.substr(i, semi - i + 1));
            }
        } else {
            out.append(input.substr(i, semi - i + 1));
        }
        i = semi;
    }
    return out;
}

class XmlParser {
public:
    explicit XmlParser(std::string_view src) : m_src(src) {
        // Strip UTF-8 BOM if present
        if (m_src.size() >= 3 &&
            static_cast<uint8_t>(m_src[0]) == 0xEF &&
            static_cast<uint8_t>(m_src[1]) == 0xBB &&
            static_cast<uint8_t>(m_src[2]) == 0xBF) {
            m_pos = 3;
        }
    }

    std::optional<XmlElement> parseRoot(std::string* outError) {
        skipMisc();
        if (m_pos >= m_src.size() || m_src[m_pos] != '<') {
            if (outError) *outError = "Expected root '<' element";
            return std::nullopt;
        }
        auto root = parseElement(outError);
        if (!root) {
            return std::nullopt;
        }
        skipMisc();
        if (m_pos < m_src.size()) {
            if (outError) {
                *outError = "Unexpected trailing content after root element at offset " +
                            std::to_string(m_pos);
            }
            return std::nullopt;
        }
        return root;
    }

private:
    void skipWs() noexcept {
        while (m_pos < m_src.size() &&
               (m_src[m_pos] == ' ' || m_src[m_pos] == '\t' ||
                m_src[m_pos] == '\r' || m_src[m_pos] == '\n')) {
            ++m_pos;
        }
    }

    void skipMisc() {
        for (;;) {
            skipWs();
            if (m_src.substr(m_pos).starts_with("<?")) {
                const size_t end = m_src.find("?>", m_pos + 2);
                if (end == std::string_view::npos) {
                    m_pos = m_src.size();
                    return;
                }
                m_pos = end + 2;
            } else if (m_src.substr(m_pos).starts_with("<!--")) {
                const size_t end = m_src.find("-->", m_pos + 4);
                if (end == std::string_view::npos) {
                    m_pos = m_src.size();
                    return;
                }
                m_pos = end + 3;
            } else if (m_src.substr(m_pos).starts_with("<!DOCTYPE")) {
                const size_t end = m_src.find('>', m_pos + 9);
                if (end == std::string_view::npos) {
                    m_pos = m_src.size();
                    return;
                }
                m_pos = end + 1;
            } else {
                break;
            }
        }
    }

    static bool isNameChar(char c) noexcept {
        return std::isalnum(static_cast<unsigned char>(c)) != 0 ||
               c == '_' || c == '-' || c == ':' || c == '.';
    }

    std::string_view parseName() noexcept {
        const size_t start = m_pos;
        while (m_pos < m_src.size() && isNameChar(m_src[m_pos])) {
            ++m_pos;
        }
        return m_src.substr(start, m_pos - start);
    }

    std::optional<XmlElement> parseElement(std::string* outError) {
        if (m_pos >= m_src.size() || m_src[m_pos] != '<') {
            if (outError) *outError = "Expected '<' at offset " + std::to_string(m_pos);
            return std::nullopt;
        }
        ++m_pos;
        const std::string_view tag = parseName();
        if (tag.empty()) {
            if (outError) *outError = "Empty XML tag name at offset " + std::to_string(m_pos);
            return std::nullopt;
        }

        XmlElement elem;
        elem.tag = std::string(tag);

        for (;;) {
            skipWs();
            if (m_pos >= m_src.size()) {
                if (outError) *outError = "Unexpected EOF in tag <" + elem.tag + ">";
                return std::nullopt;
            }
            if (m_src.substr(m_pos).starts_with("/>")) {
                m_pos += 2;
                return elem;
            }
            if (m_src[m_pos] == '>') {
                ++m_pos;
                break;
            }

            const std::string_view attrName = parseName();
            if (attrName.empty()) {
                if (outError) {
                    *outError = "Invalid attribute name in <" + elem.tag + "> at offset " +
                                std::to_string(m_pos);
                }
                return std::nullopt;
            }
            skipWs();
            if (m_pos >= m_src.size() || m_src[m_pos] != '=') {
                if (outError) {
                    *outError = "Expected '=' after attribute '" + std::string(attrName) + "'";
                }
                return std::nullopt;
            }
            ++m_pos;
            skipWs();
            if (m_pos >= m_src.size() || (m_src[m_pos] != '"' && m_src[m_pos] != '\'')) {
                if (outError) {
                    *outError = "Expected quoted attribute value for '" + std::string(attrName) + "'";
                }
                return std::nullopt;
            }
            const char quote = m_src[m_pos++];
            const size_t valStart = m_pos;
            const size_t valEnd = m_src.find(quote, valStart);
            if (valEnd == std::string_view::npos) {
                if (outError) {
                    *outError = "Unterminated attribute value for '" + std::string(attrName) + "'";
                }
                return std::nullopt;
            }
            const std::string_view rawVal = m_src.substr(valStart, valEnd - valStart);
            m_pos = valEnd + 1;
            elem.attributes.emplace_back(std::string(attrName), decodeXmlEntities(rawVal));
        }

        // Parse children & text until matching </tag>
        for (;;) {
            if (m_pos >= m_src.size()) {
                if (outError) *outError = "Unclosed element <" + elem.tag + ">";
                return std::nullopt;
            }
            if (m_src.substr(m_pos).starts_with("<!--")) {
                const size_t end = m_src.find("-->", m_pos + 4);
                if (end == std::string_view::npos) {
                    if (outError) *outError = "Unterminated XML comment";
                    return std::nullopt;
                }
                m_pos = end + 3;
                continue;
            }
            if (m_src.substr(m_pos).starts_with("<![CDATA[")) {
                const size_t end = m_src.find("]]>", m_pos + 9);
                if (end == std::string_view::npos) {
                    if (outError) *outError = "Unterminated CDATA section";
                    return std::nullopt;
                }
                elem.text.append(m_src.substr(m_pos + 9, end - (m_pos + 9)));
                m_pos = end + 3;
                continue;
            }
            if (m_src.substr(m_pos).starts_with("</")) {
                m_pos += 2;
                const std::string_view closeTag = parseName();
                skipWs();
                if (m_pos >= m_src.size() || m_src[m_pos] != '>' || closeTag != elem.tag) {
                    if (outError) {
                        *outError = "Mismatched closing tag </" + std::string(closeTag) +
                                    "> for <" + elem.tag + ">";
                    }
                    return std::nullopt;
                }
                ++m_pos;
                return elem;
            }
            if (m_src[m_pos] == '<') {
                auto child = parseElement(outError);
                if (!child) {
                    return std::nullopt;
                }
                elem.children.push_back(std::move(*child));
                continue;
            }
            const size_t nextLt = m_src.find('<', m_pos);
            const size_t chunkEnd = (nextLt == std::string_view::npos) ? m_src.size() : nextLt;
            elem.text.append(decodeXmlEntities(m_src.substr(m_pos, chunkEnd - m_pos)));
            m_pos = chunkEnd;
        }
    }

    std::string_view m_src;
    size_t m_pos = 0;
};

void collectElementsByTag(const XmlElement& el, std::string_view tagName,
                          std::vector<const XmlElement*>& out) {
    if (el.tag == tagName) {
        out.push_back(&el);
    }
    for (const auto& c : el.children) {
        collectElementsByTag(c, tagName, out);
    }
}

bool validateNoAbsolutePathsRec(const XmlElement& el, std::string* outOffendingPath) {
    for (const auto& [k, v] : el.attributes) {
        (void)k;
        if (XmlHelper::containsAbsoluteMachinePath(v)) {
            if (outOffendingPath) {
                *outOffendingPath = v;
            }
            return false;
        }
    }
    for (const auto& c : el.children) {
        if (!validateNoAbsolutePathsRec(c, outOffendingPath)) {
            return false;
        }
    }
    return true;
}

bool isValidExamplesRoot(const std::string& dir) {
    if (dir.empty() || !ds::isDirectory(dir)) {
        return false;
    }
    const std::string probe = ds::joinPath(dir, "The One Pipe Organ/The One Pipe Organ.dspreset");
    return ds::fileExists(probe);
}

} // namespace

// ---------------------------------------------------------------------------
// TempDir & AppDataOverrideGuard
// ---------------------------------------------------------------------------
TempDir::TempDir() {
    static std::atomic<uint64_t> s_counter{0};
    const uint64_t id = ++s_counter;
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    path = ds::joinPath(ds::tempDir(),
                        "ds_e2e_" + std::to_string(now) + "_" + std::to_string(id));
    ds::createDirectories(path);
}

TempDir::~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(ds::pathFromUtf8(path), ec);
}

std::string TempDir::filePath(std::string_view rel) const {
    return ds::joinPath(path, rel);
}

std::string TempDir::ensureSubdir(std::string_view rel) const {
    const std::string dir = ds::joinPath(path, rel);
    ds::createDirectories(dir);
    return dir;
}

AppDataOverrideGuard::AppDataOverrideGuard(bool reloadSettings)
    : m_ownedTemp(std::make_unique<TempDir>()) {
    install(m_ownedTemp->path, reloadSettings);
}

AppDataOverrideGuard::AppDataOverrideGuard(const std::string& customDir, bool reloadSettings) {
    install(customDir, reloadSettings);
}

void AppDataOverrideGuard::install(const std::string& dir, bool reloadSettings) {
    m_root = dir;
    m_reloadSettings = reloadSettings;
    m_prevOverride = ds::appDataDirOverride();
#ifdef _WIN32
    m_prevEnvAppData = getEnvVar("APPDATA");
    setEnvVar("APPDATA", m_root);
#else
    m_prevEnvAppData = getEnvVar("XDG_DATA_HOME");
    setEnvVar("XDG_DATA_HOME", m_root);
#endif
    ds::createDirectories(m_root);
    ds::createDirectories(projectsPoolDir());
    ds::setAppDataDirOverride(m_root);
    if (m_reloadSettings) {
        AppSettings::instance().reload();
    }
}

AppDataOverrideGuard::~AppDataOverrideGuard() {
    ds::setAppDataDirOverride(m_prevOverride);
#ifdef _WIN32
    setEnvVar("APPDATA", m_prevEnvAppData);
#else
    setEnvVar("XDG_DATA_HOME", m_prevEnvAppData);
#endif
    if (m_reloadSettings) {
        AppSettings::instance().reload();
    }
}

std::string AppDataOverrideGuard::librariesDbPath() const {
    return ds::joinPath(m_root, "Databases/Libraries/libraries.db");
}

std::string AppDataOverrideGuard::projectsPoolDir() const {
    return ds::joinPath(m_root, "Databases/Libraries/Projects");
}

std::string AppDataOverrideGuard::settingsJsonPath() const {
    return ds::joinPath(m_root, "settings.json");
}

// ---------------------------------------------------------------------------
// Synthetic Audio, Binary & Image Fixtures
// ---------------------------------------------------------------------------
bool writeFileBytes(const std::string& path, std::span<const uint8_t> bytes) {
    const std::string parent = ds::parentDirOf(path);
    if (!parent.empty()) {
        ds::createDirectories(parent);
    }
    std::ofstream out(ds::pathFromUtf8(path), std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<std::streamsize>(bytes.size()));
    }
    return out.good();
}

bool writeTextFile(const std::string& path, std::string_view text) {
    const auto* ptr = reinterpret_cast<const uint8_t*>(text.data());
    return writeFileBytes(path, std::span<const uint8_t>(ptr, text.size()));
}

std::optional<std::vector<uint8_t>> readFileBytes(const std::string& path) {
    std::ifstream in(ds::pathFromUtf8(path), std::ios::binary | std::ios::ate);
    if (!in.is_open()) {
        return std::nullopt;
    }
    const auto sz = in.tellg();
    if (sz < 0) {
        return std::nullopt;
    }
    std::vector<uint8_t> buf(static_cast<size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (!buf.empty()) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    }
    if (!in.good() && !in.eof()) {
        return std::nullopt;
    }
    return buf;
}

std::optional<std::string> readTextFile(const std::string& path) {
    auto bytes = readFileBytes(path);
    if (!bytes) {
        return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

bool writePcmWav(const std::string& path, const WavSpec& spec,
                 std::vector<int32_t>* outRightAlignedIntSamples) {
    if (spec.sampleRate <= 0 || spec.channels <= 0 || spec.frames < 0) {
        return false;
    }

    uint16_t bitsPerSample = 16;
    uint16_t formatTag = 1;
    uint32_t fmtSize = 16;
    switch (spec.format) {
        case WavFormat::Pcm8: bitsPerSample = 8; formatTag = 1; fmtSize = 16; break;
        case WavFormat::Pcm16: bitsPerSample = 16; formatTag = 1; fmtSize = 16; break;
        case WavFormat::Pcm24: bitsPerSample = 24; formatTag = 1; fmtSize = 16; break;
        case WavFormat::Pcm32: bitsPerSample = 32; formatTag = 1; fmtSize = 16; break;
        case WavFormat::Float32: bitsPerSample = 32; formatTag = 3; fmtSize = 16; break;
        case WavFormat::ExtensiblePcm16: bitsPerSample = 16; formatTag = 0xFFFEu; fmtSize = 40; break;
    }

    const uint16_t channels = static_cast<uint16_t>(spec.channels);
    const uint16_t blockAlign = static_cast<uint16_t>(channels * (bitsPerSample / 8u));
    const uint32_t byteRate = static_cast<uint32_t>(spec.sampleRate) * blockAlign;
    const uint32_t dataSize = static_cast<uint32_t>(spec.frames) * blockAlign;
    const uint32_t riffSize = 4u + (8u + fmtSize) + (8u + dataSize);

    std::vector<uint8_t> wav;
    wav.reserve(12u + 8u + fmtSize + 8u + dataSize);

    // RIFF header
    wav.insert(wav.end(), {'R', 'I', 'F', 'F'});
    appendLe32(wav, riffSize);
    wav.insert(wav.end(), {'W', 'A', 'V', 'E'});

    // fmt chunk
    wav.insert(wav.end(), {'f', 'm', 't', ' '});
    appendLe32(wav, fmtSize);
    appendLe16(wav, formatTag);
    appendLe16(wav, channels);
    appendLe32(wav, static_cast<uint32_t>(spec.sampleRate));
    appendLe32(wav, byteRate);
    appendLe16(wav, blockAlign);
    appendLe16(wav, bitsPerSample);

    if (spec.format == WavFormat::ExtensiblePcm16) {
        appendLe16(wav, 22);                  // cbSize
        appendLe16(wav, 16);                  // wValidBitsPerSample
        appendLe32(wav, channels == 1 ? 4u : 3u); // dwChannelMask
        // KSDATAFORMAT_SUBTYPE_PCM = {00000001-0000-0010-8000-00aa00389b71}
        constexpr std::array<uint8_t, 16> kSubTypePcm = {
            0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00,
            0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71
        };
        wav.insert(wav.end(), kSubTypePcm.begin(), kSubTypePcm.end());
    }

    // data chunk
    wav.insert(wav.end(), {'d', 'a', 't', 'a'});
    appendLe32(wav, dataSize);

    if (outRightAlignedIntSamples) {
        outRightAlignedIntSamples->clear();
        if (spec.format != WavFormat::Float32) {
            outRightAlignedIntSamples->reserve(static_cast<size_t>(spec.frames) * channels);
        }
    }

    uint32_t rng = spec.seed;
    const auto nextNoise = [&rng]() -> double {
        rng = rng * 1664525u + 1013904223u;
        const int32_t signedVal = static_cast<int32_t>(rng);
        return static_cast<double>(signedVal) / 2147483648.0;
    };

    const int32_t intMax = (bitsPerSample == 8) ? 127
                         : (bitsPerSample == 16) ? 32767
                         : (bitsPerSample == 24) ? 8388607
                                                 : 2147483647;
    const int32_t intMin = -intMax - 1;

    for (int f = 0; f < spec.frames; ++f) {
        const double t = static_cast<double>(f) / static_cast<double>(spec.sampleRate);
        double baseSample = 0.0;

        switch (spec.mode) {
            case WavSignalMode::Silence:
                baseSample = 0.0;
                break;
            case WavSignalMode::Sine:
                baseSample = spec.amplitude *
                             std::sin(2.0 * std::numbers::pi * spec.freqHz * t);
                break;
            case WavSignalMode::Impulse:
                baseSample = (f == spec.impulseOffset) ? spec.amplitude : 0.0;
                break;
            case WavSignalMode::Square: {
                const double phase = std::fmod(spec.freqHz * t, 1.0);
                baseSample = (phase < 0.5 ? spec.amplitude : -spec.amplitude);
                break;
            }
            case WavSignalMode::Saw: {
                const double phase = std::fmod(spec.freqHz * t, 1.0);
                baseSample = spec.amplitude * (2.0 * phase - 1.0);
                break;
            }
            case WavSignalMode::Noise:
                baseSample = spec.amplitude * nextNoise();
                break;
            case WavSignalMode::MixedFlacCoverage: {
                const int q1 = spec.frames / 4;
                const int q2 = spec.frames / 2;
                if (f < q1) {
                    baseSample = 0.0;
                } else if (f < q2) {
                    baseSample = spec.amplitude *
                                 std::sin(2.0 * std::numbers::pi * 220.0 * t);
                } else {
                    baseSample = spec.amplitude * nextNoise();
                }
                break;
            }
            case WavSignalMode::LinearRamp: {
                if (spec.frames <= 1) {
                    baseSample = 0.0;
                } else {
                    const double u = static_cast<double>(f) / static_cast<double>(spec.frames - 1);
                    baseSample = spec.amplitude * (2.0 * u - 1.0);
                }
                break;
            }
        }

        int32_t ch0Int = 0;
        for (int ch = 0; ch < spec.channels; ++ch) {
            double s = baseSample;
            if (spec.mode == WavSignalMode::Noise && ch > 0) {
                s = spec.amplitude * nextNoise();
            }
            s = std::clamp(s, -1.0, 1.0);

            if (spec.format == WavFormat::Float32) {
                const float fval = static_cast<float>(s);
                uint32_t bits = 0;
                std::memcpy(&bits, &fval, sizeof(bits));
                appendLe32(wav, bits);
                continue;
            }

            int64_t q = 0;
            if (spec.mode == WavSignalMode::MixedFlacCoverage && ch == 1) {
                q = static_cast<int64_t>(ch0Int / 2) + 7;
            } else {
                q = static_cast<int64_t>(std::llround(s * static_cast<double>(intMax)));
            }
            q = std::clamp<int64_t>(q, intMin, intMax);
            const int32_t qi = static_cast<int32_t>(q);
            if (ch == 0) {
                ch0Int = qi;
            }

            if (outRightAlignedIntSamples) {
                outRightAlignedIntSamples->push_back(qi);
            }

            switch (bitsPerSample) {
                case 8:
                    wav.push_back(static_cast<uint8_t>(qi + 128));
                    break;
                case 16:
                    appendLe16(wav, static_cast<uint16_t>(qi));
                    break;
                case 24: {
                    const uint32_t u = static_cast<uint32_t>(qi);
                    wav.push_back(static_cast<uint8_t>(u & 0xFFu));
                    wav.push_back(static_cast<uint8_t>((u >> 8) & 0xFFu));
                    wav.push_back(static_cast<uint8_t>((u >> 16) & 0xFFu));
                    break;
                }
                case 32:
                    appendLe32(wav, static_cast<uint32_t>(qi));
                    break;
                default:
                    return false;
            }
        }
    }

    return writeFileBytes(path, wav);
}

bool writePngRgba(const std::string& path, int width, int height,
                  std::span<const uint8_t> rgbaPixels) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (rgbaPixels.size() != expected) {
        return false;
    }
    const std::string parent = ds::parentDirOf(path);
    if (!parent.empty()) {
        ds::createDirectories(parent);
    }
    return guik::OffscreenSdfRenderer::writePngFile(path, width, height, rgbaPixels);
}

bool writePngFile(const std::string& path, int width, int height,
                  uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (size_t i = 0; i < pixels.size(); i += 4) {
        pixels[i + 0] = r;
        pixels[i + 1] = g;
        pixels[i + 2] = b;
        pixels[i + 3] = a;
    }
    return writePngRgba(path, width, height, pixels);
}

bool writeFilmstripPng(const std::string& path, int frameW, int frameH,
                       int numFrames, bool vertical) {
    if (frameW <= 0 || frameH <= 0 || numFrames <= 0) {
        return false;
    }
    const int totalW = vertical ? frameW : frameW * numFrames;
    const int totalH = vertical ? frameH * numFrames : frameH;
    std::vector<uint8_t> pixels(static_cast<size_t>(totalW) * static_cast<size_t>(totalH) * 4u, 0);

    for (int f = 0; f < numFrames; ++f) {
        const float t = (numFrames > 1)
                            ? static_cast<float>(f) / static_cast<float>(numFrames - 1)
                            : 0.5f;
        const uint8_t fr = static_cast<uint8_t>(std::round(40.0f + 215.0f * t));
        const uint8_t fg = static_cast<uint8_t>(std::round(102.0f + 80.0f * (1.0f - t)));
        const uint8_t fb = static_cast<uint8_t>(std::round(20.0f + 180.0f * (1.0f - t)));
        const int x0 = vertical ? 0 : f * frameW;
        const int y0 = vertical ? f * frameH : 0;

        for (int y = 0; y < frameH; ++y) {
            for (int x = 0; x < frameW; ++x) {
                const size_t idx =
                    (static_cast<size_t>(y0 + y) * static_cast<size_t>(totalW) +
                     static_cast<size_t>(x0 + x)) * 4u;
                const bool indicator = (y < std::max(2, frameH / 6));
                pixels[idx + 0] = indicator ? 255 : fr;
                pixels[idx + 1] = indicator ? 102 : fg;
                pixels[idx + 2] = indicator ? 0 : fb;
                pixels[idx + 3] = 255;
            }
        }
    }
    return writePngRgba(path, totalW, totalH, pixels);
}

// ---------------------------------------------------------------------------
// SQLite libraries.db & JSON v1.0.0 Builders
// ---------------------------------------------------------------------------
bool createLegacyLibrariesDb(const std::string& dbPath,
                             const std::vector<LegacyDbProjectRow>& rows,
                             std::vector<int>* outInsertedIds,
                             std::string* outError) {
    const std::string parent = ds::parentDirOf(dbPath);
    if (!parent.empty()) {
        ds::createDirectories(parent);
    }

    SqliteCloser closer;
    if (sqlite3_open_v2(dbPath.c_str(), &closer.db,
                        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        if (outError) {
            *outError = closer.db ? sqlite3_errmsg(closer.db) : "sqlite3_open_v2 failed";
        }
        return false;
    }

    const char* kCreateSql =
        "CREATE TABLE IF NOT EXISTS projects ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT NOT NULL,"
        "created_at DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "modified_at DATETIME DEFAULT CURRENT_TIMESTAMP,"
        "thumbnail_path TEXT,"
        "project_data TEXT"
        ");";

    char* errMsg = nullptr;
    if (sqlite3_exec(closer.db, kCreateSql, nullptr, nullptr, &errMsg) != SQLITE_OK) {
        if (outError) *outError = errMsg ? errMsg : "CREATE TABLE failed";
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }

    if (sqlite3_exec(closer.db, "BEGIN IMMEDIATE;", nullptr, nullptr, &errMsg) != SQLITE_OK) {
        if (outError) *outError = errMsg ? errMsg : "BEGIN IMMEDIATE failed";
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }

    if (outInsertedIds) {
        outInsertedIds->clear();
    }

    const char* kInsertSql =
        "INSERT INTO projects (name, created_at, modified_at, thumbnail_path, project_data) "
        "VALUES (?, COALESCE(NULLIF(?, ''), CURRENT_TIMESTAMP), "
        "COALESCE(NULLIF(?, ''), CURRENT_TIMESTAMP), ?, ?);";

    StmtFinalizer stmt;
    if (sqlite3_prepare_v2(closer.db, kInsertSql, -1, &stmt.stmt, nullptr) != SQLITE_OK) {
        if (outError) *outError = sqlite3_errmsg(closer.db);
        sqlite3_exec(closer.db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    for (const auto& row : rows) {
        sqlite3_reset(stmt.stmt);
        sqlite3_clear_bindings(stmt.stmt);

        sqlite3_bind_text(stmt.stmt, 1, row.name.c_str(),
                          static_cast<int>(row.name.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 2, row.createdAt.c_str(),
                          static_cast<int>(row.createdAt.size()), SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt.stmt, 3, row.modifiedAt.c_str(),
                          static_cast<int>(row.modifiedAt.size()), SQLITE_TRANSIENT);
        if (row.nullThumbnail) {
            sqlite3_bind_null(stmt.stmt, 4);
        } else {
            sqlite3_bind_text(stmt.stmt, 4, row.thumbnailPath.c_str(),
                              static_cast<int>(row.thumbnailPath.size()), SQLITE_TRANSIENT);
        }
        sqlite3_bind_text(stmt.stmt, 5, row.projectData.c_str(),
                          static_cast<int>(row.projectData.size()), SQLITE_TRANSIENT);

        if (sqlite3_step(stmt.stmt) != SQLITE_DONE) {
            if (outError) *outError = sqlite3_errmsg(closer.db);
            sqlite3_exec(closer.db, "ROLLBACK;", nullptr, nullptr, nullptr);
            return false;
        }
        if (outInsertedIds) {
            outInsertedIds->push_back(static_cast<int>(sqlite3_last_insert_rowid(closer.db)));
        }
    }

    if (sqlite3_exec(closer.db, "COMMIT;", nullptr, nullptr, &errMsg) != SQLITE_OK) {
        if (outError) *outError = errMsg ? errMsg : "COMMIT failed";
        if (errMsg) sqlite3_free(errMsg);
        sqlite3_exec(closer.db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return false;
    }

    return true;
}

LegacyProjectResult buildLegacyProjectJsonV2(const LegacyProjectSpec& spec) {
    using nlohmann::json;

    DeterministicUuidGen uuid;
    LegacyProjectResult res;

    json presetsJson = json::array();
    const std::vector<std::string> names =
        spec.presetNames.empty() ? std::vector<std::string>{"Default"} : spec.presetNames;

    for (size_t pIdx = 0; pIdx < names.size(); ++pIdx) {
        json nodes = json::array();
        json connections = json::array();
        json masterEffects = json::array();
        json globalLfos = json::array();
        json globalMacros = json::array();
        json noteSequences = json::array();
        json uiComponents = json::array();

        std::string busUnbraced;
        std::string busBraced;
        if (spec.includeBuses) {
            busUnbraced = uuid.next(false);
            busBraced = "{" + busUnbraced + "}";
            if (pIdx == 0) res.busIdsUnbraced.push_back(busUnbraced);

            json busFx = json::array();
            if (!spec.irPath.empty()) {
                const std::string revId = uuid.next(true);
                if (pIdx == 0) res.effectIdsBraced.push_back(revId);
                busFx.push_back(revId);
                nodes.push_back({
                    {"id", revId},
                    {"name", "Bus Reverb"},
                    {"type", "Reverb"},
                    {"bypassed", false},
                    {"muted", false},
                    {"soloed", false},
                    {"tags", ""},
                    {"ui_x", 420.0},
                    {"ui_y", 80.0},
                    {"size", 0.65},
                    {"damp", 0.4},
                    {"wetLevel", 0.35},
                    {"irPath", spec.irPath}
                });
            }

            nodes.push_back({
                {"id", busBraced},
                {"name", "Main Bus"},
                {"type", "Bus"},
                {"bypassed", false},
                {"muted", false},
                {"soloed", false},
                {"tags", ""},
                {"ui_x", 320.0},
                {"ui_y", 160.0},
                {"volume", -1.5},
                {"insertEffects", busFx},
                {"outputBusId", ""}
            });
        }

        // Primary SampleGroup
        const std::string groupId = uuid.next(true);
        if (pIdx == 0) res.groupIdsBraced.push_back(groupId);

        json zoneObj = {
            {"samplePath", spec.samplePath},
            {"loNote", 36},
            {"hiNote", 84},
            {"rootNote", 60},
            {"loVel", 1},
            {"hiVel", 127},
            {"seqPosition", 1},
            {"keySwitchNote", -1},
            {"micLayer", "Close"},
            {"loopEnabled", false},
            {"loopStart", 0},
            {"loopEnd", 0},
            {"loopCrossfade", 0},
            {"useLocalAmpEnv", false},
            {"sampleStart", 0},
            {"sampleEnd", 0}
        };
        if (!spec.omitOptionalNewFields) {
            zoneObj["tuning"] = 0.0;
            zoneObj["volume"] = -2.0;
            zoneObj["pan"] = 0.0;
        }

        std::string lfoUnbraced;
        std::string macroUnbraced;
        json routings = json::array();
        if (spec.includeModulatorsAndMacros) {
            lfoUnbraced = uuid.next(false);
            macroUnbraced = uuid.next(false);
            if (pIdx == 0) {
                res.lfoIdsUnbraced.push_back(lfoUnbraced);
                res.macroIdsUnbraced.push_back(macroUnbraced);
            }
            globalLfos.push_back({
                {"id", lfoUnbraced},
                {"name", "Vibrato LFO"},
                {"shape", "sine"},
                {"frequency", 4.5},
                {"amount", 0.25},
                {"scope", "global"},
                {"delayTime", 0.0},
                {"enabled", true}
            });
            globalMacros.push_back({
                {"id", macroUnbraced},
                {"name", "Cutoff Macro"},
                {"value", 0.65}
            });

            json r1 = {
                {"source", "LFO1"},
                {"destination", "Cutoff"},
                {"amount", 0.4}
            };
            json r2 = {
                {"source", "MACRO_" + macroUnbraced},
                {"destination", "Volume"},
                {"amount", 0.5}
            };
            if (!spec.omitOptionalNewFields) {
                r1["sourceId"] = "{" + lfoUnbraced + "}";
                r1["bipolar"] = true;
                r1["translation"] = "linear";
                r1["translationTable"] = "";
                r1["translationValue"] = 0.0;
                r1["modBehavior"] = "add";

                r2["sourceId"] = "{00000000-0000-0000-0000-000000000000}";
                r2["bipolar"] = false;
                r2["translation"] = "linear";
                r2["translationTable"] = "";
                r2["translationValue"] = 0.0;
                r2["modBehavior"] = "add";
            }
            routings.push_back(r1);
            routings.push_back(r2);
        }

        json groupNode = {
            {"id", groupId},
            {"name", "Main Sampler Group"},
            {"type", "SampleGroup"},
            {"bypassed", false},
            {"muted", false},
            {"soloed", false},
            {"tags", ""},
            {"ui_x", 100.0},
            {"ui_y", 160.0},
            {"volume", -3.0},
            {"pan", 0.0},
            {"tuning", 0.0},
            {"ampEnv", {{"attack", 0.01}, {"decay", 0.2}, {"sustain", 0.8}, {"release", 0.25}}},
            {"modEnv", {{"attack", 0.02}, {"decay", 0.3}, {"sustain", 0.5}, {"release", 0.3}}},
            {"isOscillator", false},
            {"isSynthContainer", false},
            {"synthParentId", ""},
            {"oscEnabled", true},
            {"oscParams", {
                {"waveform", "saw"},
                {"wavetableFile", ""},
                {"wavetablePosition", 0.0},
                {"wavetableFrameInterpolation", true},
                {"pluckType", "karplus_strong"},
                {"damping", 0.5}
            }},
            {"filterEnabled", true},
            {"filterType", "LowPass"},
            {"filterCutoff", 2400.0},
            {"filterResonance", 1.2},
            {"filterEnvDepth", 0.0},
            {"filterKeyTrack", 0.0},
            {"trigger", "attack"},
            {"seqMode", "normal"},
            {"loCC64", 0},
            {"hiCC64", 127},
            {"legatoEnabled", false},
            {"glideTime", 0.05},
            {"customTags", ""},
            {"silencedByTags", ""},
            {"silencingMode", "fast"},
            {"zones", json::array({zoneObj})},
            {"routings", routings},
            {"insertEffects", json::array()}
        };
        if (!spec.omitOptionalNewFields) {
            groupNode["outputBusId"] = busUnbraced;
        }
        nodes.push_back(groupNode);

        if (spec.includeBuses) {
            connections.push_back({
                {"sourceId", groupId},
                {"sourcePort", "audio_out"},
                {"targetId", busBraced},
                {"targetPort", "audio_in"}
            });
        }

        if (spec.includeSynthContainer) {
            const std::string synthUnbraced = uuid.next(false);
            const std::string synthBraced = "{" + synthUnbraced + "}";
            const std::string oscBraced = uuid.next(true);
            if (pIdx == 0) {
                res.synthContainerIdUnbraced = synthUnbraced;
                res.groupIdsBraced.push_back(synthBraced);
                res.groupIdsBraced.push_back(oscBraced);
            }
            nodes.push_back({
                {"id", synthBraced},
                {"name", "Lead Synth"},
                {"type", "SampleGroup"},
                {"bypassed", false},
                {"muted", false},
                {"soloed", false},
                {"tags", ""},
                {"ui_x", 100.0},
                {"ui_y", 320.0},
                {"volume", 0.0},
                {"pan", 0.0},
                {"tuning", 0.0},
                {"ampEnv", {{"attack", 0.005}, {"decay", 0.15}, {"sustain", 0.9}, {"release", 0.2}}},
                {"modEnv", {{"attack", 0.01}, {"decay", 0.2}, {"sustain", 0.5}, {"release", 0.2}}},
                {"isOscillator", false},
                {"isSynthContainer", true},
                {"synthParentId", ""},
                {"outputBusId", ""},
                {"oscEnabled", true},
                {"oscParams", {{"waveform", "saw"}, {"wavetableFile", ""}, {"wavetablePosition", 0.0},
                               {"wavetableFrameInterpolation", true}, {"pluckType", "karplus_strong"}, {"damping", 0.5}}},
                {"zones", json::array()},
                {"routings", json::array()},
                {"insertEffects", json::array()}
            });
            nodes.push_back({
                {"id", oscBraced},
                {"name", "Osc 1"},
                {"type", "SampleGroup"},
                {"bypassed", false},
                {"muted", false},
                {"soloed", false},
                {"tags", ""},
                {"ui_x", 100.0},
                {"ui_y", 420.0},
                {"volume", 0.0},
                {"pan", 0.0},
                {"tuning", 0.0},
                {"ampEnv", {{"attack", 0.005}, {"decay", 0.15}, {"sustain", 0.9}, {"release", 0.2}}},
                {"modEnv", {{"attack", 0.01}, {"decay", 0.2}, {"sustain", 0.5}, {"release", 0.2}}},
                {"isOscillator", true},
                {"isSynthContainer", false},
                {"synthParentId", synthUnbraced},
                {"outputBusId", ""},
                {"oscEnabled", true},
                {"oscParams", {
                    {"waveform", spec.wavetablePath.empty() ? "pluck" : "wavetable"},
                    {"wavetableFile", spec.wavetablePath},
                    {"wavetablePosition", 0.35},
                    {"wavetableFrameInterpolation", true},
                    {"pluckType", "karplus_strong"},
                    {"damping", 0.45}
                }},
                {"zones", json::array()},
                {"routings", json::array()},
                {"insertEffects", json::array()}
            });
        }

        if (spec.includeAll12FxNodes) {
            const auto addFx = [&](json fxObj) {
                const std::string fxId = uuid.next(true);
                fxObj["id"] = fxId;
                fxObj["bypassed"] = false;
                fxObj["muted"] = false;
                fxObj["soloed"] = false;
                fxObj["tags"] = "";
                fxObj["ui_x"] = 500.0;
                fxObj["ui_y"] = 100.0;
                if (pIdx == 0) res.effectIdsBraced.push_back(fxId);
                masterEffects.push_back(fxId);
                nodes.push_back(std::move(fxObj));
            };
            addFx({{"name", "Gain"}, {"type", "Gain"}, {"level", -3.0}, {"levelUnit", "decibels"}});
            addFx({{"name", "Filter"}, {"type", "Filter"}, {"filterType", "LowPass"}, {"cutoff", 1800.0}, {"resonance", 1.1}});
            addFx({{"name", "EQ"}, {"type", "Equalizer"},
                   {"bands", json::array({
                       {{"type", "LowShelf"}, {"freq", 100.0}, {"gain", 0.0}, {"q", 1.0}},
                       {{"type", "Peak"}, {"freq", 500.0}, {"gain", 1.5}, {"q", 1.0}},
                       {{"type", "Peak"}, {"freq", 2000.0}, {"gain", -1.0}, {"q", 1.0}},
                       {{"type", "HighShelf"}, {"freq", 8000.0}, {"gain", 0.5}, {"q", 1.0}}
                   })}});
            addFx({{"name", "Chorus"}, {"type", "Chorus"}, {"rate", 1.2}, {"depth", 0.4}, {"mix", 0.35}});
            addFx({{"name", "Phaser"}, {"type", "Phaser"}, {"mix", 0.4}, {"modDepth", 0.3}, {"modRate", 0.5}, {"centerFrequency", 600.0}, {"feedback", 0.5}});
            addFx({{"name", "PitchShifter"}, {"type", "PitchShifter"}, {"pitchShift", 0.0}, {"mix", 0.25}});
            addFx({{"name", "WaveFolder"}, {"type", "WaveFolder"}, {"drive", 1.5}, {"threshold", 0.4}});
            addFx({{"name", "WaveShaper"}, {"type", "WaveShaper"}, {"drive", 1.2}, {"driveBoost", 1.0}, {"outputLevel", 0.5}, {"highQuality", true}});
            addFx({{"name", "StereoSim"}, {"type", "StereoSimulator"}, {"algorithm", "adt"}, {"width", 0.6}, {"delayTime", 0.006}, {"modRate", 0.4}, {"modDepth", 0.25}});
            addFx({{"name", "BitCrusher"}, {"type", "BitCrusher"}, {"bitDepth", 16}, {"sampleRateReduction", 2}, {"mix", 0.3}});
            addFx({{"name", "Delay"}, {"type", "Delay"}, {"time", 0.35}, {"feedback", 0.25}, {"wetLevel", 0.3}, {"stereoOffset", 0.05}});
            addFx({{"name", "Reverb"}, {"type", "Reverb"}, {"size", 0.55}, {"damp", 0.45}, {"wetLevel", 0.25}, {"irPath", spec.irPath}});
        }

        if (spec.includeNoteSequences) {
            noteSequences.push_back({
                {"id", uuid.next(true)},
                {"name", "Pattern 1"},
                {"length", 4},
                {"rate", 4},
                {"tsNum", 4},
                {"tsDen", 4},
                {"steps", json::array({
                    {{"position", 0.0}, {"velocity", 0.78}, {"note", 60}, {"length", 0.5}},
                    {{"position", 1.0}, {"velocity", 0.71}, {"note", 64}, {"length", 0.5}},
                    {{"position", 2.0}, {"velocity", 0.75}, {"note", 67}, {"length", 0.5}},
                    {{"position", 3.0}, {"velocity", 0.86}, {"note", 72}, {"length", 0.5}}
                })}
            });
        }

        const auto addUi = [&](json uObj) {
            const std::string cid = uuid.next(true);
            uObj["id"] = cid;
            if (!uObj.contains("bindings")) {
                uObj["bindings"] = nlohmann::json::array();
            }
            if (pIdx == 0) res.uiComponentIdsBraced.push_back(cid);
            uiComponents.push_back(std::move(uObj));
        };

        if (spec.includeAllUiComponents) {
            const json kFilterBinding = {
                {"type", "effect"}, {"level", "instrument"}, {"position", 0},
                {"parameter", "FX_FILTER_FREQUENCY"}, {"translation", "linear"},
                {"translationOutputMin", 80.0}, {"translationOutputMax", 18000.0},
                {"targetNodeId", groupId}
            };
            addUi({{"type", "UiKnob"}, {"name", "CutoffKnob"}, {"x", 40.0}, {"y", 60.0},
                   {"width", 60.0}, {"height", 60.0}, {"zIndex", 1},
                   {"style", "rotary_vertical_drag"}, {"bindings", json::array({kFilterBinding})},
                   {"filmstripPath", spec.filmstripPath}, {"frameCount", 16}, {"currentValue", 0.5}});
            addUi({{"type", "UiSlider"}, {"name", "GainSlider"}, {"x", 120.0}, {"y", 60.0},
                   {"width", 30.0}, {"height", 120.0}, {"zIndex", 1}, {"style", "linear_vertical"},
                   {"filmstripPath", spec.filmstripPath}, {"frameCount", 16}, {"currentValue", 0.7}});
            addUi({{"type", "UiButton"}, {"name", "Solo"}, {"x", 180.0}, {"y", 60.0},
                   {"width", 80.0}, {"height", 30.0}, {"zIndex", 1}, {"style", "image"},
                   {"mainImage", spec.buttonOnPath}, {"hoverImage", spec.buttonOffPath},
                   {"states", json::array({{{"name", "Off"}, {"mainImage", spec.buttonOffPath}},
                                           {{"name", "On"}, {"mainImage", spec.buttonOnPath}}})}});
            addUi({{"type", "UiLabel"}, {"name", "TitleLabel"}, {"x", 40.0}, {"y", 20.0},
                   {"width", 140.0}, {"height", 24.0}, {"zIndex", 2},
                   {"text", "Modern Patch"}, {"font", "Jost"}, {"fontSize", 14}, {"colorHex", "#FFFFFFFF"}});
            addUi({{"type", "UiShape"}, {"name", "PanelRect"}, {"x", 20.0}, {"y", 15.0},
                   {"width", 300.0}, {"height", 180.0}, {"zIndex", 0},
                   {"shapeType", "Rectangle"}, {"fillColorHex", "#FF252525"}, {"strokeColorHex", "#FF555555"}, {"strokeWidth", 1}});
            addUi({{"type", "UiImage"}, {"name", "LogoImg"}, {"x", 340.0}, {"y", 20.0},
                   {"width", 80.0}, {"height", 80.0}, {"zIndex", 1},
                   {"imagePath", spec.uiImagePath}});
            addUi({{"type", "UiMultiFrameImage"}, {"name", "MeterImg"}, {"x", 440.0}, {"y", 20.0},
                   {"width", 60.0}, {"height", 60.0}, {"zIndex", 1},
                   {"imagePath", spec.filmstripPath}, {"numFrames", 16}, {"orientation", "vertical"}});
            addUi({{"type", "UiLine"}, {"name", "Divider"},
                   {"x1", 20.0}, {"y1", 210.0}, {"x2", 420.0}, {"y2", 210.0},
                   {"x", 20.0}, {"y", 210.0}, {"width", 400.0}, {"height", 1.0}, {"zIndex", 1},
                   {"color", "#FFFF6600"}, {"thickness", 2.0}});
            addUi({{"type", "UiMenu"}, {"name", "PresetMenu"}, {"x", 180.0}, {"y", 110.0},
                   {"width", 120.0}, {"height", 24.0}, {"zIndex", 2},
                   {"optionItems", json::array({{{"name", "Clean"}}, {{"name", "Warm"}}})},
                   {"font", "Jost"}, {"fontSize", 12},
                   {"textColorHex", "#FFFFFFFF"}, {"bgColorHex", "#FF222222"}});
            addUi({{"type", "UiXYPad"}, {"name", "XY"}, {"x", 520.0}, {"y", 20.0},
                   {"width", 100.0}, {"height", 100.0}, {"zIndex", 1},
                   {"fillColorHex", "#FF181818"}, {"indicatorColorHex", "#FFFF6600"}, {"currentX", 0.5}, {"currentY", 0.5}});
            addUi({{"type", "UiOscilloscope"}, {"name", "Scope"}, {"x", 520.0}, {"y", 130.0},
                   {"width", 150.0}, {"height", 50.0}, {"zIndex", 1},
                   {"lineColorHex", "#FFFF6600"}, {"bgColorHex", "#FF111111"}});
        }

        json audioObj = {
            {"globalVolume", 0.0},
            {"globalPan", 0.0},
            {"globalTuning", 0.0},
            {"globalLfos", globalLfos},
            {"masterEffects", masterEffects},
            {"midiBindings", json::array()},
            {"noteSequences", noteSequences},
            {"tagPolyphony", json::object()},
            {"keyboardColors", json::array()}
        };
        if (!spec.omitOptionalNewFields) {
            audioObj["globalMacros"] = globalMacros;
        }

        presetsJson.push_back({
            {"name", names[pIdx]},
            {"state", {
                {"audio", std::move(audioObj)},
                {"ui", {
                    {"viewportX", 0.0},
                    {"viewportY", 0.0},
                    {"viewportZoom", 1.0},
                    {"uiWidth", 812},
                    {"uiHeight", 375},
                    {"uiBgImage", spec.uiImagePath},
                    {"uiBgMode", 0},
                    {"components", uiComponents}
                }},
                {"graph", {
                    {"nodes", nodes},
                    {"connections", connections}
                }}
            }}
        });
    }

    const int clampedActive = std::clamp(spec.activePresetIndex, 0,
                                         static_cast<int>(names.size()) - 1);
    json root = {
        {"version", "1.0.0"},
        {"projectName", spec.projectName},
        {"activePresetIndex", clampedActive},
        {"presets", presetsJson}
    };

    res.jsonText = root.dump(2);
    return res;
}

// ---------------------------------------------------------------------------
// HeadlessUiHarness
// ---------------------------------------------------------------------------
HeadlessUiHarness::HeadlessUiHarness(const HeadlessUiConfig& cfg)
    : app_(makeHeadlessAppConfig(cfg)) {
    auto off = std::make_unique<guik::OffscreenSdfRenderer>();
    offscreen_ = off.get();
    app_.setRenderer(std::move(off));
    app_.theme().setAccentColor(cfg.accentColor);
}

HeadlessUiHarness::~HeadlessUiHarness() {
    app_.windows().pruneClosedWindows();
}

guik::Window* HeadlessUiHarness::createWindow(std::string title, guik::Vec2I size) {
    guik::WindowDesc desc;
    desc.title = std::move(title);
    desc.size = size;
    desc.headless_offscreen = true;
    return app_.windows().createWindow(desc);
}

guik::SplashWindow* HeadlessUiHarness::createSplash(const guik::SplashWindowDesc& desc) {
    guik::SplashWindowDesc d = desc;
    d.headless_offscreen = true;
    return app_.windows().createSplash(d);
}

guik::DialogWindow* HeadlessUiHarness::createDialog(const guik::DialogWindowDesc& desc) {
    guik::DialogWindowDesc d = desc;
    d.headless_offscreen = true;
    return app_.windows().createDialog(d);
}

void HeadlessUiHarness::pumpFrames(int count, float dtMs) {
    for (int i = 0; i < count; ++i) {
        dispatcher_.drain();
        app_.pumpOnce(dtMs);
    }
}

void HeadlessUiHarness::settleAnimations(int maxFrames, float dtMs) {
    for (int i = 0; i < maxFrames; ++i) {
        const size_t drained = dispatcher_.drain();
        app_.pumpOnce(dtMs);
        if (drained == 0 &&
            !app_.theme().isMorphing() &&
            !app_.animations().hasActiveAnimations() &&
            !app_.mainExecutor().hasPending()) {
            break;
        }
    }
}

guik::FrameStats HeadlessUiHarness::render(guik::Window& win) {
    return win.renderFrame(*offscreen_, app_.tokens(), app_.yogaDebugOverlay());
}

std::vector<uint8_t> HeadlessUiHarness::copyPixels(const guik::Window& win,
                                                   int32_t& outW, int32_t& outH) const {
    outW = 0;
    outH = 0;
    if (!offscreen_) {
        return {};
    }
    const auto* buf = offscreen_->surfacePixels(win.renderSurface(), outW, outH);
    if (!buf) {
        return {};
    }
    return *buf;
}

bool HeadlessUiHarness::savePng(const guik::Window& win, std::string_view path) const {
    if (!offscreen_) {
        return false;
    }
    const std::string parent = ds::parentDirOf(path);
    if (!parent.empty()) {
        ds::createDirectories(parent);
    }
    return offscreen_->saveSurfacePng(win.renderSurface(), path);
}

double HeadlessUiHarness::pixelDiff(std::span<const uint8_t> a,
                                    std::span<const uint8_t> b) noexcept {
    return guik::OffscreenSdfRenderer::compareRgbaBuffers(a, b);
}

guik::Color HeadlessUiHarness::samplePixel(const guik::Window& win,
                                           int32_t x, int32_t y) const {
    if (!offscreen_) {
        return guik::Color{0.0f, 0.0f, 0.0f, 0.0f};
    }
    int32_t w = 0;
    int32_t h = 0;
    const auto* buf = offscreen_->surfacePixels(win.renderSurface(), w, h);
    if (!buf || x < 0 || y < 0 || x >= w || y >= h) {
        return guik::Color{0.0f, 0.0f, 0.0f, 0.0f};
    }
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(w) +
                        static_cast<size_t>(x)) * 4u;
    if (idx + 3 >= buf->size()) {
        return guik::Color{0.0f, 0.0f, 0.0f, 0.0f};
    }
    return guik::Color::fromRgba8((*buf)[idx + 0], (*buf)[idx + 1],
                                  (*buf)[idx + 2], (*buf)[idx + 3]);
}

size_t HeadlessUiHarness::countPixelsMatching(const guik::Window& win,
                                              guik::RectF logicalRegion,
                                              const std::function<bool(guik::Color)>& pred) const {
    if (!offscreen_ || !pred) {
        return 0;
    }
    int32_t w = 0;
    int32_t h = 0;
    const auto* buf = offscreen_->surfacePixels(win.renderSurface(), w, h);
    if (!buf || w <= 0 || h <= 0) {
        return 0;
    }
    const float sc = std::max(1.0f, win.effectiveDpiScale());
    const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(logicalRegion.x * sc)), 0, w);
    const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(logicalRegion.y * sc)), 0, h);
    const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(logicalRegion.right() * sc)), 0, w);
    const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(logicalRegion.bottom() * sc)), 0, h);

    size_t matches = 0;
    for (int32_t py = y0; py < y1; ++py) {
        for (int32_t px = x0; px < x1; ++px) {
            const size_t idx = (static_cast<size_t>(py) * static_cast<size_t>(w) +
                                static_cast<size_t>(px)) * 4u;
            const auto c = guik::Color::fromRgba8((*buf)[idx + 0], (*buf)[idx + 1],
                                                  (*buf)[idx + 2], (*buf)[idx + 3]);
            if (pred(c)) {
                ++matches;
            }
        }
    }
    return matches;
}

bool HeadlessUiHarness::click(guik::Window& win, guik::Vec2F logicalPos,
                              guik::PointerButton btn, uint8_t clickCount,
                              guik::KeyMod mods) {
    guik::PointerEvent mv{};
    mv.kind = guik::PointerEventKind::Move;
    mv.pos = logicalPos;
    mv.mods = mods;
    win.eventRouter().dispatchPointer(win.rootWidget(), mv);

    guik::PointerEvent dn{};
    dn.kind = guik::PointerEventKind::Down;
    dn.button = btn;
    dn.pos = logicalPos;
    dn.click_count = clickCount;
    dn.mods = mods;
    const bool downHandled = win.eventRouter().dispatchPointer(win.rootWidget(), dn);

    guik::PointerEvent up{};
    up.kind = guik::PointerEventKind::Up;
    up.button = btn;
    up.pos = logicalPos;
    up.click_count = clickCount;
    up.mods = mods;
    const bool upHandled = win.eventRouter().dispatchPointer(win.rootWidget(), up);

    win.requestRepaint();
    return downHandled || upHandled;
}

bool HeadlessUiHarness::clickWidget(guik::Window& win, const guik::Widget& w,
                                    guik::PointerButton btn) {
    return click(win, w.bounds().center(), btn);
}

bool HeadlessUiHarness::movePointer(guik::Window& win, guik::Vec2F logicalPos,
                                    guik::Vec2F delta, guik::KeyMod mods) {
    guik::PointerEvent mv{};
    mv.kind = guik::PointerEventKind::Move;
    mv.pos = logicalPos;
    mv.delta = delta;
    mv.mods = mods;
    const bool handled = win.eventRouter().dispatchPointer(win.rootWidget(), mv);
    win.requestRepaint();
    return handled;
}

bool HeadlessUiHarness::wheel(guik::Window& win, guik::Vec2F logicalPos,
                              guik::Vec2F scrollDelta, guik::KeyMod mods) {
    guik::WheelEvent we{};
    we.pos = logicalPos;
    we.scroll_delta = scrollDelta;
    we.mods = mods;
    const bool handled = win.eventRouter().dispatchWheel(win.rootWidget(), we);
    win.requestRepaint();
    return handled;
}

bool HeadlessUiHarness::pressKey(guik::Window& win, uint32_t sdlScancode,
                                 guik::KeyMod mods, uint32_t sdlKeycode) {
    if (app_.shortcuts().dispatch(sdlScancode, mods,
                                  win.focusManager().isTextInputFocused())) {
        win.requestRepaint();
        return true;
    }

    if (sdlScancode == SDL_SCANCODE_TAB &&
        !guik::hasMod(mods, guik::KeyMod::Ctrl) &&
        !guik::hasMod(mods, guik::KeyMod::Alt) &&
        !guik::hasMod(mods, guik::KeyMod::Super)) {
        const bool moved =
            win.focusManager().moveFocus(win.rootWidget(), guik::hasMod(mods, guik::KeyMod::Shift));
        win.requestRepaint();
        return moved;
    }

    guik::KeyEvent dn{};
    dn.pressed = true;
    dn.scancode = sdlScancode;
    dn.keycode = sdlKeycode;
    dn.mods = mods;
    const bool downHandled = win.eventRouter().dispatchKey(win.rootWidget(), dn);

    guik::KeyEvent up{};
    up.pressed = false;
    up.scancode = sdlScancode;
    up.keycode = sdlKeycode;
    up.mods = mods;
    const bool upHandled = win.eventRouter().dispatchKey(win.rootWidget(), up);

    win.requestRepaint();
    return downHandled || upHandled;
}

bool HeadlessUiHarness::typeText(guik::Window& win, std::string utf8) {
    guik::TextInputEvent te{};
    te.utf8_text = std::move(utf8);
    const bool handled = win.eventRouter().dispatchTextInput(te);
    win.requestRepaint();
    return handled;
}

bool HeadlessUiHarness::dropFiles(guik::Window& win, guik::Vec2F logicalPos,
                                  std::vector<std::string> paths) {
    guik::FileDropEvent fde{};
    fde.pos = logicalPos;
    fde.paths = std::move(paths);
    win.eventRouter().dispatchFileDrop(win.rootWidget(), fde);
    bool emitted = false;
    if (!fde.handled && !fde.paths.empty()) {
        win.onFilesDropped.emit(fde.paths);
        emitted = true;
    }
    win.requestRepaint();
    return fde.handled || emitted;
}

void HeadlessUiHarness::switchTheme(guik::ThemePreset preset, bool animate) {
    app_.theme().setPreset(preset, animate);
}

WcagCheckResult HeadlessUiHarness::auditWcag(const guik::ThemeTokens& t) {
    WcagCheckResult result;
    result.failures = guik::ThemeManager::auditWcag(t);

    const float textReq = t.is_high_contrast ? 7.0f : 4.5f;
    const auto checkExtra = [&](const char* name, guik::Color fg, guik::Color bg, float req) {
        const float ratio = guik::Color::contrastRatio(fg, bg);
        if (ratio < req) {
            result.failures.push_back({name, ratio, req});
        }
    };
    checkExtra("text.primary / bg.canvas", t.color.text.primary, t.color.bg.canvas, textReq);
    checkExtra("text.secondary / bg.canvas", t.color.text.secondary, t.color.bg.canvas, textReq);
    checkExtra("text.primary / bg.input", t.color.text.primary, t.color.bg.input, textReq);
    checkExtra("text.primary / bg.surface_selected",
               t.color.text.primary, t.color.bg.surface_selected, textReq);

    result.passed = result.failures.empty();
    return result;
}

void HeadlessUiHarness::requireWcagCompliant(const guik::ThemeTokens& t) {
    const WcagCheckResult res = auditWcag(t);
    for (const auto& f : res.failures) {
        INFO("WCAG contrast failure on '" << f.pair_name << "': actual=" << f.actual_ratio
                                          << " required=" << f.required_ratio);
        CHECK(f.actual_ratio >= f.required_ratio);
    }
    CHECK(res.passed);
}

// ---------------------------------------------------------------------------
// decentsampler-examples & Bundled VST3 Resolution
// ---------------------------------------------------------------------------
std::optional<std::string> resolveExamplesDir() {
    if (auto env = getEnvVar("DSE_EXAMPLES_DIR"); env && isValidExamplesRoot(*env)) {
        return ds::fromNativeSeparators(*env);
    }
#ifdef DSE_EXAMPLES_DIR
    {
        const std::string compiled = DSE_EXAMPLES_DIR;
        if (isValidExamplesRoot(compiled)) {
            return ds::fromNativeSeparators(compiled);
        }
    }
#endif
    const auto searchUpwards = [](const std::string& startDir) -> std::optional<std::string> {
        if (startDir.empty()) return std::nullopt;
        std::filesystem::path cur = ds::pathFromUtf8(startDir);
        for (int depth = 0; depth < 5; ++depth) {
            const std::string candidate =
                ds::joinPath(ds::pathToUtf8(cur), "decentsampler-examples");
            if (isValidExamplesRoot(candidate)) {
                return candidate;
            }
            if (!cur.has_parent_path() || cur == cur.parent_path()) break;
            cur = cur.parent_path();
        }
        return std::nullopt;
    };

    if (auto found = searchUpwards(ds::executableDir())) {
        return found;
    }
#ifdef DSE_REPO_ROOT_DIR
    if (auto found = searchUpwards(DSE_REPO_ROOT_DIR)) {
        return found;
    }
#endif
    if (isValidExamplesRoot("z:/Development Projects/decentsampler-examples")) {
        return std::string("z:/Development Projects/decentsampler-examples");
    }
    return std::nullopt;
}

std::optional<std::string> resolveExamplePreset(ExampleFixture fixture) {
    auto root = resolveExamplesDir();
    if (!root) {
        return std::nullopt;
    }
    std::string rel;
    switch (fixture) {
        case ExampleFixture::TheOnePipeOrgan:
            rel = "The One Pipe Organ/The One Pipe Organ.dspreset";
            break;
        case ExampleFixture::BandolaSwarm:
            rel = "Bandola_Andina_Colombiana/Bandola Swarm.dspreset";
            break;
        case ExampleFixture::BandolaRealista:
            rel = "Bandola_Andina_Colombiana/Bandola Realista.dspreset";
            break;
        case ExampleFixture::Fm470:
            rel = "FM-470/FM-470.dspreset";
            break;
        case ExampleFixture::FrancisBaconBabyGrand:
            rel = "Francis Bacon Baby Grand (DS)/francis baby grand.dspreset";
            break;
    }
    const std::string full = ds::joinPath(*root, rel);
    if (!ds::fileExists(full)) {
        return std::nullopt;
    }
    return full;
}

std::optional<std::string> resolveBundledVst3Dir() {
    if (auto env = getEnvVar("DSE_BUNDLED_VST3_DIR"); env && ds::isDirectory(*env)) {
        return ds::fromNativeSeparators(*env);
    }
#ifdef DSE_BUNDLED_VST3_DIR
    {
        const std::string compiled = DSE_BUNDLED_VST3_DIR;
        if (ds::isDirectory(compiled)) {
            return ds::fromNativeSeparators(compiled);
        }
    }
#endif
    const std::string exeVst3 = ds::joinPath(ds::executableDir(), "VST3");
    if (ds::isDirectory(exeVst3)) {
        return exeVst3;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------------------
// ZipInspector (miniz)
// ---------------------------------------------------------------------------
struct ZipInspector::Impl {
    mz_zip_archive archive{};
    std::vector<uint8_t> buffer;
    bool initialized = false;
};

ZipInspector::ZipInspector() = default;

ZipInspector::~ZipInspector() {
    close();
}

void ZipInspector::close() {
    if (m_impl && m_impl->initialized) {
        mz_zip_reader_end(&m_impl->archive);
        m_impl->initialized = false;
    }
    m_impl.reset();
    m_open = false;
}

bool ZipInspector::openFile(const std::string& zipPath) {
    close();
    auto bytes = readFileBytes(zipPath);
    if (!bytes) {
        return false;
    }
    auto impl = std::make_unique<Impl>();
    impl->buffer = std::move(*bytes);
    mz_zip_zero_struct(&impl->archive);
    if (!mz_zip_reader_init_mem(&impl->archive, impl->buffer.data(), impl->buffer.size(), 0)) {
        return false;
    }
    impl->initialized = true;
    m_impl = std::move(impl);
    m_open = true;
    return true;
}

bool ZipInspector::openMemory(std::span<const uint8_t> bytes) {
    close();
    auto impl = std::make_unique<Impl>();
    impl->buffer.assign(bytes.begin(), bytes.end());
    mz_zip_zero_struct(&impl->archive);
    if (!mz_zip_reader_init_mem(&impl->archive, impl->buffer.data(), impl->buffer.size(), 0)) {
        return false;
    }
    impl->initialized = true;
    m_impl = std::move(impl);
    m_open = true;
    return true;
}

bool ZipInspector::validateArchive() const {
    if (!m_open || !m_impl) {
        return false;
    }
    return mz_zip_validate_archive(&m_impl->archive,
                                   MZ_ZIP_FLAG_VALIDATE_LOCATE_FILE_FLAG) == MZ_TRUE;
}

std::vector<ZipEntryInfo> ZipInspector::entries() const {
    std::vector<ZipEntryInfo> out;
    if (!m_open || !m_impl) {
        return out;
    }
    const mz_uint count = mz_zip_reader_get_num_files(&m_impl->archive);
    out.reserve(count);
    for (mz_uint i = 0; i < count; ++i) {
        mz_zip_archive_file_stat st{};
        if (mz_zip_reader_file_stat(&m_impl->archive, i, &st)) {
            ZipEntryInfo info;
            info.filename = st.m_filename;
            info.uncompressedSize = st.m_uncomp_size;
            info.compressedSize = st.m_comp_size;
            info.method = st.m_method;
            info.crc32 = st.m_crc32;
            info.isDirectory = (st.m_is_directory != 0);
            out.push_back(std::move(info));
        }
    }
    return out;
}

bool ZipInspector::contains(std::string_view entryName) const {
    if (!m_open || !m_impl) {
        return false;
    }
    const std::string name(entryName);
    mz_uint32 idx = 0;
    return mz_zip_reader_locate_file_v2(&m_impl->archive, name.c_str(), nullptr, 0, &idx) == MZ_TRUE;
}

std::vector<std::string> ZipInspector::findBySuffix(std::string_view suffix) const {
    std::vector<std::string> out;
    for (const auto& e : entries()) {
        if (!e.isDirectory && e.filename.ends_with(suffix)) {
            out.push_back(e.filename);
        }
    }
    return out;
}

std::optional<std::vector<uint8_t>> ZipInspector::readEntryBytes(std::string_view entryName) const {
    if (!m_open || !m_impl) {
        return std::nullopt;
    }
    const std::string name(entryName);
    mz_uint32 idx = 0;
    if (!mz_zip_reader_locate_file_v2(&m_impl->archive, name.c_str(), nullptr, 0, &idx)) {
        return std::nullopt;
    }
    size_t sz = 0;
    void* ptr = mz_zip_reader_extract_to_heap(&m_impl->archive, idx, &sz, 0);
    if (!ptr) {
        return std::nullopt;
    }
    std::vector<uint8_t> out(static_cast<const uint8_t*>(ptr),
                             static_cast<const uint8_t*>(ptr) + sz);
    mz_free(ptr);
    return out;
}

std::optional<std::string> ZipInspector::readEntryText(std::string_view entryName) const {
    auto bytes = readEntryBytes(entryName);
    if (!bytes) {
        return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

// ---------------------------------------------------------------------------
// PngValidator
// ---------------------------------------------------------------------------
PngValidationResult PngValidator::validateFile(const std::string& path) {
    auto bytes = readFileBytes(path);
    if (!bytes) {
        PngValidationResult res;
        res.error = "Unable to read PNG file: " + path;
        return res;
    }
    return validateMemory(*bytes);
}

PngValidationResult PngValidator::validateMemory(std::span<const uint8_t> bytes) {
    PngValidationResult res;
    constexpr std::array<uint8_t, 8> kPngSig = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
    };
    if (bytes.size() < 8u + 12u + 13u + 12u ||
        !std::equal(kPngSig.begin(), kPngSig.end(), bytes.begin())) {
        res.error = "Invalid PNG magic header";
        return res;
    }

    res.allCrcsValid = true;
    size_t pos = 8;
    bool firstChunk = true;

    while (pos + 12u <= bytes.size()) {
        const uint32_t len = readBe32(&bytes[pos]);
        if (pos + 12u + static_cast<size_t>(len) > bytes.size()) {
            res.error = "Truncated PNG chunk";
            return res;
        }
        const uint8_t* typeAndData = &bytes[pos + 4];
        const std::string_view chunkType(reinterpret_cast<const char*>(typeAndData), 4);
        const uint32_t storedCrc = readBe32(&bytes[pos + 8 + len]);
        const uint32_t computedCrc = static_cast<uint32_t>(
            mz_crc32(MZ_CRC32_INIT, typeAndData, 4u + static_cast<size_t>(len)));

        if (storedCrc != computedCrc) {
            res.allCrcsValid = false;
            res.error = "CRC mismatch in chunk " + std::string(chunkType);
            return res;
        }

        if (firstChunk) {
            firstChunk = false;
            if (chunkType != "IHDR" || len != 13u) {
                res.error = "First chunk must be 13-byte IHDR";
                return res;
            }
            res.width = readBe32(&bytes[pos + 8]);
            res.height = readBe32(&bytes[pos + 12]);
            res.bitDepth = bytes[pos + 16];
            res.colorType = bytes[pos + 17];
        } else if (chunkType == "IDAT") {
            res.hasIdat = true;
        } else if (chunkType == "IEND") {
            res.hasIend = (len == 0);
            pos += 12u + static_cast<size_t>(len);
            break;
        }

        pos += 12u + static_cast<size_t>(len);
    }

    res.valid = res.allCrcsValid && res.width > 0 && res.height > 0 &&
                res.hasIdat && res.hasIend;
    if (!res.valid && res.error.empty()) {
        res.error = "Missing required PNG chunks (IHDR/IDAT/IEND)";
    }
    return res;
}

// ---------------------------------------------------------------------------
// XmlElement & XmlHelper
// ---------------------------------------------------------------------------
bool XmlElement::hasAttr(std::string_view name) const {
    return attrIndex(name).has_value();
}

std::optional<std::string_view> XmlElement::attr(std::string_view name) const {
    for (const auto& [k, v] : attributes) {
        if (k == name) {
            return std::string_view(v);
        }
    }
    return std::nullopt;
}

std::optional<size_t> XmlElement::attrIndex(std::string_view name) const {
    for (size_t i = 0; i < attributes.size(); ++i) {
        if (attributes[i].first == name) {
            return i;
        }
    }
    return std::nullopt;
}

bool XmlElement::attrPrecedes(std::string_view firstAttr, std::string_view secondAttr) const {
    const auto idx1 = attrIndex(firstAttr);
    const auto idx2 = attrIndex(secondAttr);
    return idx1.has_value() && idx2.has_value() && (*idx1 < *idx2);
}

std::vector<const XmlElement*> XmlElement::findAll(std::string_view tagName) const {
    std::vector<const XmlElement*> out;
    collectElementsByTag(*this, tagName, out);
    return out;
}

const XmlElement* XmlElement::findFirst(std::string_view tagName) const {
    if (tag == tagName) {
        return this;
    }
    for (const auto& c : children) {
        if (const auto* found = c.findFirst(tagName)) {
            return found;
        }
    }
    return nullptr;
}

std::optional<XmlElement> XmlHelper::parse(std::string_view xml, std::string* outError) {
    XmlParser parser(xml);
    return parser.parseRoot(outError);
}

bool XmlHelper::containsAbsoluteMachinePath(std::string_view value) {
    if (value.empty()) {
        return false;
    }
    // Windows drive path: C:\ or C:/
    if (value.size() >= 3 &&
        std::isalpha(static_cast<unsigned char>(value[0])) != 0 &&
        value[1] == ':' && (value[2] == '\\' || value[2] == '/')) {
        return true;
    }
    // Windows UNC path: \\server\share
    if (value.starts_with("\\\\")) {
        return true;
    }
    // file:// URI
    if (value.starts_with("file://")) {
        return true;
    }
    // POSIX / macOS absolute roots commonly leaked from local machines
    constexpr std::array<std::string_view, 7> kUnixRoots = {
        "/Users/", "/home/", "/var/", "/tmp/", "/opt/", "/Volumes/", "/mnt/"
    };
    for (const auto prefix : kUnixRoots) {
        if (value.starts_with(prefix)) {
            return true;
        }
    }
    return false;
}

bool XmlHelper::validateBundleHasNoAbsolutePaths(const XmlElement& root,
                                                 std::string* outOffendingPath) {
    return validateNoAbsolutePathsRec(root, outOffendingPath);
}

} // namespace ds_e2e
