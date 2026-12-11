#include "DsPresetImporter.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <miniz.h>
#include <unordered_map>
#include <vector>

#include "common/PlatformPaths.h"
#include "common/Utf8.h"
#include "core/PresetManager.h"
#include "core/ProjectManager.h"
#include "core/ProjectSerializer.h"
#include "core/factories/NodeFactory.h"
#include "core/models/AudioNodes.h"
#include "core/models/ProjectStates.h"
#include "core/models/SequenceStructures.h"
#include "core/models/UiComponents.h"

namespace {

struct XmlElem {
    std::string tag;
    std::unordered_map<std::string, std::string> attrs; // lowercased attribute keys
    std::vector<XmlElem> children;

    [[nodiscard]] bool hasAttr(std::string_view key) const {
        return attrs.find(ds::toLowerAscii(key)) != attrs.end();
    }

    [[nodiscard]] std::string attr(std::string_view key, std::string_view def = {}) const {
        const auto it = attrs.find(ds::toLowerAscii(key));
        return it != attrs.end() ? it->second : std::string(def);
    }

    [[nodiscard]] const XmlElem* firstChild(std::string_view tagName) const {
        const std::string target = ds::toLowerAscii(tagName);
        for (const auto& c : children) {
            if (ds::toLowerAscii(c.tag) == target) return &c;
        }
        return nullptr;
    }

    [[nodiscard]] std::vector<const XmlElem*> childrenNamed(std::string_view tagName) const {
        std::vector<const XmlElem*> out;
        const std::string target = ds::toLowerAscii(tagName);
        for (const auto& c : children) {
            if (ds::toLowerAscii(c.tag) == target) out.push_back(&c);
        }
        return out;
    }
};

std::string unescapeXmlEntities(std::string_view s) {
    std::string out = std::string(s);
    out = ds::replaceAll(out, "&quot;", "\"");
    out = ds::replaceAll(out, "&apos;", "'");
    out = ds::replaceAll(out, "&lt;", "<");
    out = ds::replaceAll(out, "&gt;", ">");
    out = ds::replaceAll(out, "&amp;", "&");
    return out;
}

class XmlParser {
public:
    explicit XmlParser(std::string_view src) : m_src(src) {}

    bool parse(XmlElem& rootOut, std::string& errOut) {
        while (m_pos < m_src.size()) {
            skipWhitespaceAndMisc();
            if (m_pos >= m_src.size()) break;
            if (m_src[m_pos] == '<') {
                if (m_pos + 1 < m_src.size() && m_src[m_pos + 1] == '/') {
                    errOut = "Unexpected closing tag at byte " + std::to_string(m_pos);
                    return false;
                }
                if (!parseElement(rootOut, errOut)) return false;
                return true;
            }
            ++m_pos;
        }
        errOut = "Empty XML document (no root element found)";
        return false;
    }

private:
    std::string_view m_src;
    size_t m_pos = 0;

    static bool isNameChar(char c) {
        const unsigned char u = static_cast<unsigned char>(c);
        return std::isalnum(u) || c == '_' || c == '-' || c == ':' || c == '.';
    }

    void skipWs() {
        while (m_pos < m_src.size() && std::isspace(static_cast<unsigned char>(m_src[m_pos]))) {
            ++m_pos;
        }
    }

    bool startsWith(std::string_view tok) const {
        return m_src.substr(m_pos, tok.size()) == tok;
    }

    void skipWhitespaceAndMisc() {
        while (m_pos < m_src.size()) {
            skipWs();
            if (startsWith("<!--")) {
                const size_t end = m_src.find("-->", m_pos + 4);
                m_pos = (end == std::string_view::npos) ? m_src.size() : (end + 3);
            } else if (startsWith("<?")) {
                const size_t end = m_src.find("?>", m_pos + 2);
                m_pos = (end == std::string_view::npos) ? m_src.size() : (end + 2);
            } else if (startsWith("<![CDATA[")) {
                const size_t end = m_src.find("]]>", m_pos + 9);
                m_pos = (end == std::string_view::npos) ? m_src.size() : (end + 3);
            } else if (startsWith("<!")) {
                const size_t end = m_src.find('>', m_pos + 2);
                m_pos = (end == std::string_view::npos) ? m_src.size() : (end + 1);
            } else {
                break;
            }
        }
    }

    std::string parseName() {
        const size_t start = m_pos;
        while (m_pos < m_src.size() && isNameChar(m_src[m_pos])) ++m_pos;
        return std::string(m_src.substr(start, m_pos - start));
    }

    bool parseElement(XmlElem& out, std::string& errOut) {
        if (m_pos >= m_src.size() || m_src[m_pos] != '<') {
            errOut = "Expected '<'";
            return false;
        }
        ++m_pos;
        out.tag = parseName();
        if (out.tag.empty()) {
            errOut = "Malformed empty XML tag name";
            return false;
        }

        while (m_pos < m_src.size()) {
            skipWs();
            if (startsWith("/>")) {
                m_pos += 2;
                return true;
            }
            if (m_pos < m_src.size() && m_src[m_pos] == '>') {
                ++m_pos;
                break;
            }
            const std::string attrName = parseName();
            if (attrName.empty()) {
                // Skip stray character to recover safely
                ++m_pos;
                continue;
            }
            skipWs();
            std::string attrVal;
            if (m_pos < m_src.size() && m_src[m_pos] == '=') {
                ++m_pos;
                skipWs();
                if (m_pos < m_src.size() && (m_src[m_pos] == '"' || m_src[m_pos] == '\'')) {
                    const char q = m_src[m_pos++];
                    const size_t start = m_pos;
                    while (m_pos < m_src.size() && m_src[m_pos] != q) ++m_pos;
                    attrVal = unescapeXmlEntities(m_src.substr(start, m_pos - start));
                    if (m_pos < m_src.size() && m_src[m_pos] == q) ++m_pos;
                } else {
                    const size_t start = m_pos;
                    while (m_pos < m_src.size() && !std::isspace(static_cast<unsigned char>(m_src[m_pos])) &&
                           m_src[m_pos] != '>' && m_src[m_pos] != '/') {
                        ++m_pos;
                    }
                    attrVal = std::string(m_src.substr(start, m_pos - start));
                }
            }
            out.attrs[ds::toLowerAscii(attrName)] = std::move(attrVal);
        }

        while (m_pos < m_src.size()) {
            skipWhitespaceAndMisc();
            if (m_pos >= m_src.size()) {
                errOut = "Unclosed tag <" + out.tag + ">";
                return false;
            }
            if (m_src[m_pos] != '<') {
                const size_t nextTag = m_src.find('<', m_pos);
                m_pos = (nextTag == std::string_view::npos) ? m_src.size() : nextTag;
                continue;
            }
            if (startsWith("</")) {
                m_pos += 2;
                (void)parseName();
                skipWs();
                if (m_pos < m_src.size() && m_src[m_pos] == '>') ++m_pos;
                return true;
            }
            XmlElem child;
            if (!parseElement(child, errOut)) return false;
            out.children.push_back(std::move(child));
        }

        errOut = "Unexpected EOF inside <" + out.tag + ">";
        return false;
    }
};

double parseAttrDouble(const XmlElem& el, std::string_view key, double def = 0.0) {
    if (!el.hasAttr(key)) return def;
    bool ok = false;
    const double v = ds::parseDouble(ds::trim(el.attr(key)), &ok);
    return ok ? v : def;
}

int parseAttrInt(const XmlElem& el, std::string_view key, int def = 0) {
    if (!el.hasAttr(key)) return def;
    bool ok = false;
    const int v = ds::parseInt(ds::trim(el.attr(key)), &ok);
    return ok ? v : def;
}

long long parseAttrInt64(const XmlElem& el, std::string_view key, long long def = 0) {
    if (!el.hasAttr(key)) return def;
    bool ok = false;
    const long long v = ds::parseInt64(ds::trim(el.attr(key)), &ok);
    return ok ? v : def;
}

bool parseAttrBool(const XmlElem& el, std::string_view key, bool def = false) {
    if (!el.hasAttr(key)) return def;
    const std::string v = ds::toLowerAscii(ds::trim(el.attr(key)));
    if (v == "true" || v == "1" || v == "yes") return true;
    if (v == "false" || v == "0" || v == "no") return false;
    return def;
}

double parseDbValue(std::string_view raw, double def = 0.0) {
    std::string s = ds::trim(raw);
    if (s.empty()) return def;
    if (ds::endsWithIgnoreCase(s, "db")) {
        s = ds::trim(s.substr(0, s.size() - 2));
        bool ok = false;
        const double db = ds::parseDouble(s, &ok);
        return ok ? db : def;
    }
    bool ok = false;
    const double num = ds::parseDouble(s, &ok);
    if (!ok) return def;
    if (num >= 0.0 && num <= 2.0) {
        return 20.0 * std::log10(std::max(1e-5, num));
    }
    return num;
}

double parseBusLinearToDb(std::string_view raw, double def = 0.0) {
    std::string s = ds::trim(raw);
    if (s.empty()) return def;
    if (ds::endsWithIgnoreCase(s, "db")) {
        return parseDbValue(s, def);
    }
    bool ok = false;
    const double lin = ds::parseDouble(s, &ok);
    if (!ok) return def;
    return 20.0 * std::log10(std::max(1e-5, lin));
}

int parseNoteOrMidi(std::string_view raw, int def = 60) {
    const std::string s = ds::trim(raw);
    if (s.empty()) return def;
    bool ok = false;
    const int n = ds::parseInt(s, &ok);
    if (ok) return std::clamp(n, 0, 127);

    // Parse note names like C3, F#4, Bb2
    static constexpr int kSemi[7] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
    const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    if (letter < 'A' || letter > 'G') return def;
    int semi = kSemi[letter - 'A'];
    size_t idx = 1;
    if (idx < s.size() && (s[idx] == '#' || s[idx] == 'b')) {
        semi += (s[idx] == '#') ? 1 : -1;
        ++idx;
    }
    bool octOk = false;
    const int oct = ds::parseInt(s.substr(idx), &octOk);
    if (!octOk) return def;
    return std::clamp((oct + 2) * 12 + semi, 0, 127);
}

std::string fromDsColorHex(std::string_view dsColor, std::string_view fallback = "#FFFFFFFF") {
    std::string c = ds::replaceAll(ds::trim(dsColor), "#", "");
    if (c.empty()) return std::string(fallback);
    if (c.size() == 8) return "#" + c.substr(2); // AARRGGBB -> #RRGGBB
    if (c.size() == 6) return "#" + c;
    return std::string(fallback);
}

std::string resolveAsset(std::string_view relPath, const std::string& baseDir) {
    if (relPath.empty()) return {};
    std::string clean = ds::fromNativeSeparators(ds::trim(relPath));
    if (clean.empty()) return {};
    const std::filesystem::path p = ds::pathFromUtf8(clean);
    if (p.is_absolute() && !baseDir.empty()) {
        std::string rel = ds::fromNativeSeparators(ds::relativePath(clean, baseDir));
        if (!rel.empty() && rel.rfind("..", 0) != 0) {
            return ds::cleanPath(rel);
        }
    }
    return ds::cleanPath(clean);
}

std::unique_ptr<Node> createEffectFromXml(const XmlElem& fxEl, const std::string& baseDir) {
    const std::string t = ds::toLowerAscii(fxEl.attr("type", "gain"));
    std::unique_ptr<Node> node;

    if (t == "delay") {
        auto d = std::make_unique<DelayNode>();
        d->name = "Delay";
        d->time = parseAttrDouble(fxEl, "delayTime", d->time);
        d->feedback = parseAttrDouble(fxEl, "feedback", d->feedback);
        d->wetLevel = parseAttrDouble(fxEl, "wetLevel", d->wetLevel);
        d->stereoOffset = parseAttrDouble(fxEl, "stereoOffset", d->stereoOffset);
        node = std::move(d);
    } else if (t == "reverb" || t == "convolution") {
        auto r = std::make_unique<ReverbNode>();
        r->name = (t == "convolution") ? "Convolution Reverb" : "Reverb";
        r->size = parseAttrDouble(fxEl, "roomSize", r->size);
        r->damp = parseAttrDouble(fxEl, "damping", r->damp);
        r->wetLevel = fxEl.hasAttr("mix")
            ? parseAttrDouble(fxEl, "mix", r->wetLevel)
            : parseAttrDouble(fxEl, "wetLevel", r->wetLevel);
        if (fxEl.hasAttr("irFile")) {
            r->irPath = resolveAsset(fxEl.attr("irFile"), baseDir);
        }
        node = std::move(r);
    } else if (t == "lowpass" || t == "highpass" || t == "bandpass" || t == "notch" ||
               t == "lowpass_4pl" || t == "lowpass_1pl" || t == "lowshelf" ||
               t == "highshelf" || t == "peak") {
        if (t == "lowshelf" || t == "highshelf" || t == "peak") {
            auto eq = std::make_unique<EqualizerNode>();
            eq->name = "Equalizer";
            eq->bands.clear();
            EqBand b;
            b.type = (t == "lowshelf") ? "LowShelf" : (t == "highshelf" ? "HighShelf" : "Peak");
            b.freq = parseAttrDouble(fxEl, "frequency", 1000.0);
            b.gain = parseAttrDouble(fxEl, "gain", 0.0);
            b.q = parseAttrDouble(fxEl, "resonance", 1.0);
            eq->bands.push_back(std::move(b));
            node = std::move(eq);
        } else {
            auto f = std::make_unique<FilterNode>();
            f->name = "Filter";
            if (t == "highpass") f->filterType = "HighPass";
            else if (t == "bandpass") f->filterType = "BandPass";
            else if (t == "notch") f->filterType = "Notch";
            else f->filterType = "LowPass";
            f->cutoff = parseAttrDouble(fxEl, "frequency", f->cutoff);
            f->resonance = parseAttrDouble(fxEl, "resonance", f->resonance);
            node = std::move(f);
        }
    } else if (t == "chorus") {
        auto c = std::make_unique<ChorusNode>();
        c->name = "Chorus";
        c->rate = parseAttrDouble(fxEl, "modRate", c->rate);
        c->depth = parseAttrDouble(fxEl, "modDepth", c->depth);
        c->mix = parseAttrDouble(fxEl, "mix", c->mix);
        node = std::move(c);
    } else if (t == "compressor") {
        auto cmp = std::make_unique<CompressorNode>();
        cmp->name = "Compressor";
        cmp->threshold = parseAttrDouble(fxEl, "threshold", cmp->threshold);
        cmp->ratio = parseAttrDouble(fxEl, "ratio", cmp->ratio);
        cmp->attack = parseAttrDouble(fxEl, "attack", cmp->attack);
        cmp->release = parseAttrDouble(fxEl, "release", cmp->release);
        cmp->inputGain = parseAttrDouble(fxEl, "inputGain", cmp->inputGain);
        cmp->outputGain = parseAttrDouble(fxEl, "outputGain", cmp->outputGain);
        cmp->autoBypass = parseAttrBool(fxEl, "autoBypass", cmp->autoBypass);
        node = std::move(cmp);
    } else if (t == "gain") {
        auto g = std::make_unique<GainNode>();
        g->name = "Gain";
        g->levelUnit = fxEl.attr("levelUnit", "decibels");
        g->level = parseAttrDouble(fxEl, "level", g->level);
        node = std::move(g);
    } else if (t == "phaser") {
        auto p = std::make_unique<PhaserNode>();
        p->name = "Phaser";
        p->mix = parseAttrDouble(fxEl, "mix", p->mix);
        p->modDepth = parseAttrDouble(fxEl, "modDepth", p->modDepth);
        p->modRate = parseAttrDouble(fxEl, "modRate", p->modRate);
        p->centerFrequency = parseAttrDouble(fxEl, "centerFrequency", p->centerFrequency);
        p->feedback = parseAttrDouble(fxEl, "feedback", p->feedback);
        node = std::move(p);
    } else if (t == "pitch_shift" || t == "pitchshifter") {
        auto ps = std::make_unique<PitchShifterNode>();
        ps->name = "Pitch Shifter";
        ps->pitchShift = parseAttrDouble(fxEl, "pitchShift", ps->pitchShift);
        ps->mix = parseAttrDouble(fxEl, "mix", ps->mix);
        node = std::move(ps);
    } else if (t == "wave_folder" || t == "wavefolder") {
        auto wf = std::make_unique<WaveFolderNode>();
        wf->name = "Wave Folder";
        wf->drive = parseAttrDouble(fxEl, "drive", wf->drive);
        wf->threshold = parseAttrDouble(fxEl, "threshold", wf->threshold);
        node = std::move(wf);
    } else if (t == "wave_shaper" || t == "waveshaper") {
        auto ws = std::make_unique<WaveShaperNode>();
        ws->name = "Wave Shaper";
        ws->drive = parseAttrDouble(fxEl, "drive", ws->drive);
        ws->driveBoost = parseAttrDouble(fxEl, "driveBoost", ws->driveBoost);
        ws->outputLevel = parseAttrDouble(fxEl, "outputLevel", ws->outputLevel);
        ws->highQuality = parseAttrBool(fxEl, "highQuality", ws->highQuality);
        node = std::move(ws);
    } else if (t == "stereo_simulator" || t == "stereosimulator") {
        auto ss = std::make_unique<StereoSimulatorNode>();
        ss->name = "Stereo Simulator";
        ss->algorithm = fxEl.attr("algorithm", ss->algorithm);
        ss->width = parseAttrDouble(fxEl, "width", ss->width);
        ss->delayTime = parseAttrDouble(fxEl, "delayTime", ss->delayTime);
        ss->modRate = parseAttrDouble(fxEl, "modRate", ss->modRate);
        ss->modDepth = parseAttrDouble(fxEl, "modDepth", ss->modDepth);
        node = std::move(ss);
    } else if (t == "bit_crusher" || t == "bitcrusher") {
        auto bc = std::make_unique<BitCrusherNode>();
        bc->name = "Bit Crusher";
        bc->bitDepth = parseAttrInt(fxEl, "bitDepth", bc->bitDepth);
        bc->sampleRateReduction = parseAttrInt(fxEl, "sampleRateReduction", bc->sampleRateReduction);
        bc->mix = parseAttrDouble(fxEl, "mix", bc->mix);
        node = std::move(bc);
    } else {
        auto g = std::make_unique<GainNode>();
        g->name = fxEl.attr("type", "Effect");
        node = std::move(g);
    }

    if (node) {
        node->tags = fxEl.attr("tags", "");
        node->bypassed = !parseAttrBool(fxEl, "enabled", true);
    }
    return node;
}

std::vector<UiBinding> parseBindings(const XmlElem& ctrlEl) {
    std::vector<UiBinding> out;
    for (const auto* bEl : ctrlEl.childrenNamed("binding")) {
        UiBinding b;
        b.type = bEl->attr("type", "amp");
        b.level = bEl->attr("level", "instrument");
        b.position = parseAttrInt(*bEl, "position", 0);
        b.groupIndex = parseAttrInt(*bEl, "groupIndex", 0);
        b.parameter = bEl->attr("parameter", "");
        b.translation = bEl->attr("translation", "linear");
        b.translationOutputMin = parseAttrDouble(*bEl, "translationOutputMin", 0.0);
        b.translationOutputMax = parseAttrDouble(*bEl, "translationOutputMax", 1.0);
        b.translationTable = bEl->attr("translationTable", "");
        b.translationValue = parseAttrDouble(*bEl, "translationValue", 1.0);
        b.modBehavior = bEl->attr("modBehavior", "set");
        out.push_back(std::move(b));
    }
    return out;
}

void parseUiElements(const XmlElem& parent, ProjectManager* pm, const std::string& baseDir,
                     DsImportResult& res, int& zOrder, const std::string& curTab = "main") {
    for (const auto& el : parent.children) {
        const std::string tag = ds::toLowerAscii(el.tag);
        if (tag == "tab") {
            const std::string nextTab = el.attr("name", curTab);
            parseUiElements(el, pm, baseDir, res, zOrder, nextTab);
            continue;
        }
        if (tag == "keyboard") continue;

        std::unique_ptr<UiComponent> comp;
        if (tag == "labeled-knob" || tag == "knob") {
            auto k = std::make_unique<UiKnob>();
            k->name = el.attr("label", el.attr("name", el.attr("parameterName", "")));
            k->currentValue = parseAttrDouble(el, "value", 0.0);
            k->minValue = parseAttrDouble(el, "minValue", 0.0);
            k->maxValue = parseAttrDouble(el, "maxValue", 1.0);
            k->filmstripPath = resolveAsset(el.attr("customSkinImage", ""), baseDir);
            k->frameCount = parseAttrInt(el, "customSkinNumFrames", 1);
            k->isVertical = (ds::toLowerAscii(el.attr("style", "")) != "custom_skin_rotary");
            k->filmstripHorizontal = (ds::toLowerAscii(el.attr("customSkinImageOrientation", "vertical")) == "horizontal");
            comp = std::move(k);
        } else if (tag == "slider") {
            auto s = std::make_unique<UiSlider>();
            s->name = el.attr("label", el.attr("name", el.attr("parameterName", "")));
            s->width = 120.0;
            s->height = 30.0;
            s->currentValue = parseAttrDouble(el, "value", 0.0);
            s->minValue = parseAttrDouble(el, "minValue", 0.0);
            s->maxValue = parseAttrDouble(el, "maxValue", 1.0);
            s->isVertical = (ds::toLowerAscii(el.attr("orientation", "horizontal")) == "vertical");
            s->filmstripPath = resolveAsset(el.attr("customSkinImage", ""), baseDir);
            s->frameCount = parseAttrInt(el, "customSkinNumFrames", 1);
            s->filmstripHorizontal = (ds::toLowerAscii(el.attr("customSkinImageOrientation", "vertical")) == "horizontal");
            comp = std::move(s);
        } else if (tag == "control") {
            const std::string style = ds::toLowerAscii(el.attr("style", ""));
            if (style.find("slider") != std::string::npos || style.find("vertical_drag") != std::string::npos) {
                auto s = std::make_unique<UiSlider>();
                s->name = el.attr("label", el.attr("name", ""));
                s->currentValue = parseAttrDouble(el, "value", 0.0);
                s->minValue = parseAttrDouble(el, "minValue", 0.0);
                s->maxValue = parseAttrDouble(el, "maxValue", 1.0);
                s->filmstripPath = resolveAsset(el.attr("customSkinImage", ""), baseDir);
                s->frameCount = parseAttrInt(el, "customSkinNumFrames", 1);
                s->isVertical = true;
                s->filmstripHorizontal = (ds::toLowerAscii(el.attr("customSkinImageOrientation", "vertical")) == "horizontal");
                comp = std::move(s);
            } else {
                auto k = std::make_unique<UiKnob>();
                k->name = el.attr("label", el.attr("name", ""));
                k->currentValue = parseAttrDouble(el, "value", 0.0);
                k->minValue = parseAttrDouble(el, "minValue", 0.0);
                k->maxValue = parseAttrDouble(el, "maxValue", 1.0);
                k->filmstripPath = resolveAsset(el.attr("customSkinImage", ""), baseDir);
                k->frameCount = parseAttrInt(el, "customSkinNumFrames", 1);
                k->isVertical = (style != "custom_skin_rotary");
                k->filmstripHorizontal = (ds::toLowerAscii(el.attr("customSkinImageOrientation", "vertical")) == "horizontal");
                comp = std::move(k);
            }
        } else if (tag == "button") {
            auto b = std::make_unique<UiButton>();
            b->name = el.attr("name", el.attr("text", ""));
            b->isPressed = (parseAttrDouble(el, "value", 0.0) >= 0.5);
            for (const auto* st : el.childrenNamed("state")) {
                const std::string stName = ds::toLowerAscii(st->attr("name", ""));
                const std::string img = resolveAsset(st->attr("mainImage", ""), baseDir);
                if (stName == "on" && b->imagePathOn.empty()) b->imagePathOn = img;
                else if (stName == "off" && b->imagePathOff.empty()) b->imagePathOff = img;
            }
            comp = std::move(b);
        } else if (tag == "label") {
            auto l = std::make_unique<UiLabel>();
            l->text = el.attr("text", "Label");
            l->name = el.attr("name", l->text);
            l->fontSize = parseAttrInt(el, "textSize", 14);
            l->colorHex = fromDsColorHex(el.attr("textColor", "FFFFFFFF"), "#FFFFFFFF");
            comp = std::move(l);
        } else if (tag == "menu") {
            auto m = std::make_unique<UiMenu>();
            m->name = el.attr("name", "Menu");
            for (const auto* opt : el.childrenNamed("option")) {
                m->options.push_back(opt->attr("name", "Option"));
            }
            comp = std::move(m);
        } else if (tag == "xy-pad") {
            auto xy = std::make_unique<UiXYPad>();
            xy->name = el.attr("name", "XY Pad");
            comp = std::move(xy);
        } else if (tag == "oscilloscope") {
            auto osc = std::make_unique<UiOscilloscope>();
            osc->name = el.attr("name", "Oscilloscope");
            comp = std::move(osc);
        } else if (tag == "image") {
            auto img = std::make_unique<UiImage>();
            img->name = el.attr("name", "Image");
            img->imagePath = resolveAsset(el.attr("path", ""), baseDir);
            comp = std::move(img);
        } else if (tag == "multiframeimage") {
            auto mf = std::make_unique<UiMultiFrameImage>();
            mf->name = el.attr("name", "MultiFrameImage");
            mf->imagePath = resolveAsset(el.attr("path", ""), baseDir);
            mf->numFrames = parseAttrInt(el, "numFrames", 1);
            mf->orientation = el.attr("orientation", "vertical");
            comp = std::move(mf);
        } else if (tag == "rectangle") {
            auto sh = std::make_unique<UiShape>();
            sh->name = el.attr("name", "Rectangle");
            sh->shapeType = "Rectangle";
            sh->fillColorHex = fromDsColorHex(el.attr("fillColor", "FF404040"), "#404040");
            comp = std::move(sh);
        } else if (tag == "line") {
            auto ln = std::make_unique<UiLine>();
            ln->name = el.attr("name", "Line");
            const double x1 = parseAttrDouble(el, "x1", 0.0);
            const double y1 = parseAttrDouble(el, "y1", 0.0);
            const double x2 = parseAttrDouble(el, "x2", x1 + 60.0);
            const double y2 = parseAttrDouble(el, "y2", y1);
            ln->x = x1;
            ln->y = y1;
            ln->width = std::max(1.0, x2 - x1);
            ln->height = std::max(1.0, y2 - y1);
            ln->color = fromDsColorHex(el.attr("lineColor", "FFFFFFFF"), "#FFFFFF");
            ln->thickness = parseAttrInt(el, "lineThickness", 1);
            comp = std::move(ln);
        }

        if (!comp) continue;
        if (tag != "line") {
            comp->x = parseAttrDouble(el, "x", 0.0);
            comp->y = parseAttrDouble(el, "y", 0.0);
            comp->width = parseAttrDouble(el, "width", comp->width);
            comp->height = parseAttrDouble(el, "height", comp->height);
        }
        comp->zIndex = zOrder++;
        comp->tabName = curTab;
        comp->tooltip = el.attr("tooltip", "");
        comp->bindings = parseBindings(el);
        if (!comp->bindings.empty()) {
            comp->targetProperty = comp->bindings.front().parameter;
        }
        pm->addUiComponent(std::move(comp));
        ++res.uiControlCount;
    }
}

ds::Uuid resolveAuxOutputNode(ProjectManager* pm, const std::string& targetName,
                              std::unordered_map<int, ds::Uuid>& auxByIdx,
                              const ds::Uuid& masterId) {
    if (ds::startsWithIgnoreCase(targetName, "AUX_STEREO_OUTPUT_")) {
        const std::string suffix = targetName.substr(18);
        bool ok = false;
        const int idx = std::clamp(ds::parseInt(suffix, &ok), 1, 8);
        if (ok) {
            if (const auto it = auxByIdx.find(idx); it != auxByIdx.end()) return it->second;
            auto aux = std::make_unique<AuxOutputNode>();
            aux->outputIndex = idx;
            aux->name = "Aux Out " + std::to_string(idx);
            const ds::Uuid auxId = aux->id;
            pm->addNode(std::move(aux));
            pm->setNodePosition(auxId, 980.0, 260.0 + idx * 80.0);
            auxByIdx[idx] = auxId;
            return auxId;
        }
    }
    return masterId;
}

ds::Uuid wireFxChain(ProjectManager* pm, const ds::Uuid& sourceId, const std::string& sourcePort,
                     const std::vector<const XmlElem*>& fxElems,
                     double startX, double rowY, const std::string& baseDir,
                     DsImportResult& res, std::vector<ds::Uuid>* createdFxIds = nullptr) {
    ds::Uuid tailId = sourceId;
    std::string tailPort = sourcePort;
    int col = 0;
    for (const auto* fxEl : fxElems) {
        auto fx = createEffectFromXml(*fxEl, baseDir);
        if (!fx) continue;
        const ds::Uuid fxId = fx->id;
        pm->addNode(std::move(fx));
        pm->setNodePosition(fxId, startX + col * 210.0, rowY);
        pm->addConnection({tailId, tailPort, fxId, "audio_in"});
        tailId = fxId;
        tailPort = "audio_out";
        if (createdFxIds) createdFxIds->push_back(fxId);
        ++res.effectCount;
        ++col;
    }
    return tailId;
}

DsImportResult populateFromXml(ProjectManager* pm, const std::string& xmlText,
                               const std::string& baseDir, const std::string& fallbackName) {
    DsImportResult res;
    if (!pm) {
        res.errorMsg = "Internal error: null ProjectManager";
        return res;
    }

    XmlElem root;
    std::string parseErr;
    XmlParser parser(xmlText);
    if (!parser.parse(root, parseErr)) {
        res.errorMsg = "XML parse error: " + parseErr;
        return res;
    }

    if (ds::toLowerAscii(root.tag) != "decentsampler") {
        res.errorMsg = "Not a Decent Sampler preset (root element is <" + root.tag + ">)";
        return res;
    }

    const bool prevBlocked = pm->signalsBlocked();
    pm->setSignalsBlocked(true);
    pm->clearProjectNodes();
    pm->setProjectBaseDir(baseDir);

    const ds::Uuid masterId = pm->ensureMasterNode();
    pm->setNodePosition(masterId, 980.0, 140.0);
    res.projectName = fallbackName.empty() ? "Imported Instrument" : fallbackName;
    pm->setCurrentProjectName(res.projectName);

    auto* uiState = pm->getUiState();
    auto* audioState = pm->getAudioState();

    // 1) <ui>
    if (const auto* uiEl = root.firstChild("ui")) {
        uiState->setWidth(parseAttrInt(*uiEl, "width", 812));
        uiState->setHeight(parseAttrInt(*uiEl, "height", 375));
        if (uiEl->hasAttr("bgImage")) {
            uiState->setBgImage(resolveAsset(uiEl->attr("bgImage"), baseDir));
        }
        if (uiEl->hasAttr("bgColor")) {
            uiState->setBgColorHex(fromDsColorHex(uiEl->attr("bgColor"), "#111216"));
        }
        std::vector<std::string> tabNames;
        for (const auto* tabEl : uiEl->childrenNamed("tab")) {
            const std::string tname = tabEl->attr("name", "main");
            if (std::find(tabNames.begin(), tabNames.end(), tname) == tabNames.end()) {
                tabNames.push_back(tname);
            }
        }
        if (!tabNames.empty()) {
            uiState->setTabNames(tabNames);
            uiState->setActiveTabName(tabNames.front());
        }
        const std::string bgMode = ds::toLowerAscii(uiEl->attr("bgMode", "stretch"));
        if (bgMode == "center") uiState->setBgMode(BgMode::Center);
        else if (bgMode == "top_left" || bgMode == "absolute") uiState->setBgMode(BgMode::Absolute);
        else uiState->setBgMode(BgMode::Stretch);

        if (const auto* kbEl = uiEl->firstChild("keyboard")) {
            std::vector<KeyboardColor> colors;
            for (const auto* colEl : kbEl->childrenNamed("color")) {
                KeyboardColor kc;
                kc.loNote = parseAttrInt(*colEl, "loNote", 0);
                kc.hiNote = parseAttrInt(*colEl, "hiNote", 127);
                kc.color = ds::replaceAll(colEl->attr("color", "FF000000"), "#", "");
                colors.push_back(std::move(kc));
            }
            audioState->setKeyboardColors(colors);
        }

        int zOrder = 1;
        parseUiElements(*uiEl, pm, baseDir, res, zOrder);
    }

    // 2) <tags>
    std::unordered_map<std::string, int> tagPolyphony;
    if (const auto* tagsEl = root.firstChild("tags")) {
        int tagIdx = 0;
        for (const auto* tEl : tagsEl->childrenNamed("tag")) {
            const std::string tagName = tEl->attr("name", "");
            if (tagName.empty()) continue;
            const int poly = parseAttrInt(*tEl, "polyphony", 0);
            if (poly > 0) tagPolyphony[tagName] = poly;

            auto tr = std::make_unique<TagRuleNode>();
            tr->name = "Tag: " + tagName;
            tr->tagName = tagName;
            tr->polyphony = poly;
            tr->silencedByTags = tEl->attr("silencedByTags", "");
            tr->silencingMode = tEl->attr("silencingMode", "fast");
            const ds::Uuid trId = tr->id;
            pm->addNode(std::move(tr));
            pm->setNodePosition(trId, 80.0, 40.0 + tagIdx * 100.0);
            ++tagIdx;
        }
        audioState->setTagPolyphony(tagPolyphony);
    }

    std::unordered_map<int, ds::Uuid> auxByIdx;

    // 3) <effects> (Instrument-level Master FX) -> placed directly upstream of MasterOutput
    std::vector<ds::Uuid> masterFxIds;
    ds::Uuid masterStageEntryId = masterId;
    if (const auto* fxRootEl = root.firstChild("effects")) {
        const auto fxChildren = fxRootEl->childrenNamed("effect");
        ds::Uuid prevFxId;
        const double baseX = 760.0 - static_cast<double>(std::max<size_t>(1, fxChildren.size())) * 180.0;
        for (size_t i = 0; i < fxChildren.size(); ++i) {
            auto fx = createEffectFromXml(*fxChildren[i], baseDir);
            if (!fx) continue;
            const ds::Uuid fxId = fx->id;
            pm->addNode(std::move(fx));
            pm->setNodePosition(fxId, baseX + static_cast<double>(i) * 190.0, 140.0);
            if (masterFxIds.empty()) {
                masterStageEntryId = fxId;
            } else {
                pm->addConnection({prevFxId, "audio_out", fxId, "audio_in"});
            }
            masterFxIds.push_back(fxId);
            prevFxId = fxId;
            ++res.effectCount;
        }
        if (!prevFxId.isNull()) {
            pm->addConnection({prevFxId, "audio_out", masterId, "audio_in"});
        }
        audioState->setMasterEffects(masterFxIds);
    }

    // 4) <buses>
    std::vector<ds::Uuid> busIds;
    if (const auto* busesEl = root.firstChild("buses")) {
        int busIdx = 0;
        for (const auto* busEl : busesEl->childrenNamed("bus")) {
            auto bus = std::make_unique<BusNode>();
            bus->busIndex = busIdx;
            bus->name = busEl->attr("busName", "Bus " + std::to_string(busIdx + 1));
            bus->volume = parseBusLinearToDb(
                busEl->hasAttr("busVolume") ? busEl->attr("busVolume") : busEl->attr("volume", "0dB"),
                0.0);

            std::string target = busEl->attr("output1Target", busEl->attr("outputTarget", "MAIN_OUTPUT"));
            if (ds::startsWithIgnoreCase(target, "AUX_STEREO_OUTPUT_")) {
                bus->auxOutputTarget = target;
            }
            const ds::Uuid busId = bus->id;
            const double busY = 260.0 + static_cast<double>(busIdx) * 140.0;
            pm->addNode(std::move(bus));
            pm->setNodePosition(busId, 540.0, busY);
            busIds.push_back(busId);

            std::vector<const XmlElem*> busFxElems;
            if (const auto* busFxRoot = busEl->firstChild("effects")) {
                busFxElems = busFxRoot->childrenNamed("effect");
            }
            const ds::Uuid tailId = wireFxChain(pm, busId, "audio_out", busFxElems, 710.0, busY, baseDir, res);
            const ds::Uuid destId = (target == "MAIN_OUTPUT" || target.empty())
                ? masterStageEntryId
                : resolveAuxOutputNode(pm, target, auxByIdx, masterStageEntryId);
            pm->addConnection({tailId, "audio_out", destId, "audio_in"});

            ++res.busCount;
            ++busIdx;
        }
    }

    // 5) <groups>
    if (const auto* groupsEl = root.firstChild("groups")) {
        audioState->setGlobalVolume(parseDbValue(groupsEl->attr("volume", "0dB"), 0.0));
        audioState->setGlobalPan(parseAttrDouble(*groupsEl, "pan", 0.0));
        audioState->setGlobalTuning(parseAttrDouble(*groupsEl, "globalTuning", 0.0));

        const auto resolveGroupTarget = [&](const std::string& tgtStr, ds::Uuid& outId) -> bool {
            if (tgtStr.empty() || tgtStr == "MAIN_OUTPUT") {
                outId = masterStageEntryId;
                return true;
            }
            if (ds::startsWithIgnoreCase(tgtStr, "BUS_")) {
                bool ok = false;
                const int slot = ds::parseInt(tgtStr.substr(4), &ok);
                if (ok && slot >= 1 && slot <= static_cast<int>(busIds.size())) {
                    outId = busIds[static_cast<size_t>(slot - 1)];
                    return true;
                }
            }
            if (ds::startsWithIgnoreCase(tgtStr, "AUX_STEREO_OUTPUT_")) {
                outId = resolveAuxOutputNode(pm, tgtStr, auxByIdx, masterStageEntryId);
                return true;
            }
            return false;
        };

        int groupIdx = 0;
        for (const auto* gEl : groupsEl->childrenNamed("group")) {
            auto sg = std::make_unique<SampleGroup>();
            sg->name = gEl->attr("name", "Group " + std::to_string(groupIdx + 1));
            sg->volume = parseDbValue(gEl->attr("volume", "0dB"), 0.0);
            sg->pan = parseAttrDouble(*gEl, "pan", 0.0);
            sg->tuning = parseAttrDouble(*gEl, "tuning", 0.0);
            sg->ampEnv.attack = parseAttrDouble(*gEl, "attack", 0.0);
            sg->ampEnv.decay = parseAttrDouble(*gEl, "decay", 0.0);
            sg->ampEnv.sustain = parseAttrDouble(*gEl, "sustain", 1.0);
            sg->ampEnv.release = parseAttrDouble(*gEl, "release", 0.1);
            sg->ampEnv.attackCurve = parseAttrDouble(*gEl, "attackCurve", 0.0);
            sg->ampEnv.decayCurve = parseAttrDouble(*gEl, "decayCurve", 0.0);
            sg->ampEnv.releaseCurve = parseAttrDouble(*gEl, "releaseCurve", 0.0);

            sg->trigger = gEl->attr("trigger", "attack");
            sg->seqMode = gEl->attr("seqMode", "normal");
            sg->tags = gEl->attr("tags", "");
            sg->customTags = sg->tags;
            sg->silencedByTags = gEl->attr("silencedByTags", "");
            sg->silencingMode = gEl->attr("silencingMode", "fast");
            sg->ampVelTrack = parseAttrDouble(*gEl, "ampVelTrack", 1.0);
            sg->pitchKeyTrack = parseAttrDouble(*gEl, "pitchKeyTrack", 1.0);
            if (gEl->hasAttr("glideTime") || gEl->hasAttr("glideMode")) {
                sg->glideTime = parseAttrDouble(*gEl, "glideTime", 0.05);
                sg->glideMode = gEl->attr("glideMode", "legato");
                sg->legatoEnabled = (sg->glideMode != "off");
            }

            if (const auto* oscEl = gEl->firstChild("oscillator")) {
                sg->isOscillator = true;
                sg->oscEnabled = true;
                sg->oscParams.waveform = oscEl->attr("waveform", "saw");
                sg->oscParams.wavetableFile = resolveAsset(oscEl->attr("wavetableFile", ""), baseDir);
                sg->oscParams.wavetablePosition = parseAttrDouble(*oscEl, "wavetablePosition", 0.0);
                sg->oscParams.wavetableFrameInterpolation =
                    parseAttrBool(*oscEl, "wavetableFrameInterpolation", true);
                sg->oscParams.pluckType = oscEl->attr("pluckType", "karplus_strong");
                sg->oscParams.damping = parseAttrDouble(*oscEl, "damping", 0.5);
                sg->oscParams.pulseWidth = parseAttrDouble(*oscEl, "pulseWidth", 0.5);
                sg->oscParams.unisonVoices = parseAttrInt(*oscEl, "unisonVoices", 1);
                sg->oscParams.detuneCents = parseAttrDouble(*oscEl, "detuneCents", 0.0);
                sg->oscParams.fmAlgorithm = parseAttrInt(*oscEl, "algorithm", 0);
            }

            if (const auto* filtEl = gEl->firstChild("filter")) {
                sg->filterEnabled = parseAttrBool(*filtEl, "enabled", true);
                sg->filterType = filtEl->attr("type", "LowPass");
                sg->filterCutoff = parseAttrDouble(*filtEl, "frequency", 1000.0);
                sg->filterResonance = parseAttrDouble(*filtEl, "resonance", 1.0);
            }

            for (const auto* sEl : gEl->childrenNamed("sample")) {
                Zone z;
                z.samplePath = resolveAsset(sEl->attr("path", ""), baseDir);
                z.loNote = parseNoteOrMidi(sEl->attr("loNote", "0"), 0);
                z.hiNote = parseNoteOrMidi(sEl->attr("hiNote", "127"), 127);
                z.rootNote = parseNoteOrMidi(sEl->attr("rootNote", "60"), 60);
                z.loVel = parseAttrInt(*sEl, "loVel", 1);
                z.hiVel = parseAttrInt(*sEl, "hiVel", 127);
                z.seqPosition = parseAttrInt(*sEl, "seqPosition", 1);
                z.tuning = parseAttrDouble(*sEl, "tuning", 0.0);
                z.volume = parseDbValue(sEl->attr("volume", "0dB"), 0.0);
                z.pan = parseAttrDouble(*sEl, "pan", 0.0);
                z.sampleStart = parseAttrInt64(*sEl, "start", 0);
                z.sampleEnd = parseAttrInt64(*sEl, "end", 0);
                z.loopEnabled = parseAttrBool(*sEl, "loopEnabled", false);
                z.loopStart = parseAttrInt64(*sEl, "loopStart", 0);
                z.loopEnd = parseAttrInt64(*sEl, "loopEnd", 0);
                z.loopCrossfade = parseAttrInt64(*sEl, "loopCrossfade", 0);
                if (sEl->hasAttr("attack") || sEl->hasAttr("release")) {
                    z.useLocalAmpEnv = true;
                    z.ampEnv.attack = parseAttrDouble(*sEl, "attack", 0.0);
                    z.ampEnv.decay = parseAttrDouble(*sEl, "decay", 0.0);
                    z.ampEnv.sustain = parseAttrDouble(*sEl, "sustain", 1.0);
                    z.ampEnv.release = parseAttrDouble(*sEl, "release", 0.1);
                }
                sg->zones.push_back(std::move(z));
                ++res.zoneCount;
            }

            const ds::Uuid sgId = sg->id;
            const double groupY = 60.0 + static_cast<double>(groupIdx) * 140.0;

            std::vector<const XmlElem*> grpFxElems;
            if (const auto* grpFxRoot = gEl->firstChild("effects")) {
                grpFxElems = grpFxRoot->childrenNamed("effect");
            }

            // Determine output sends (output1Target..output8Target, fallback outputTarget / MAIN_OUTPUT)
            struct OutSpec { ds::Uuid targetId; double gain; };
            std::vector<OutSpec> outputs;
            for (int k = 1; k <= 8; ++k) {
                const std::string key = "output" + std::to_string(k) + "target";
                if (!gEl->hasAttr(key)) continue;
                ds::Uuid tId;
                if (resolveGroupTarget(gEl->attr(key), tId)) {
                    const double vol = parseAttrDouble(*gEl, "output" + std::to_string(k) + "volume", 1.0);
                    outputs.push_back({tId, vol});
                    if (sg->outputBusId.isNull() &&
                        std::find(busIds.begin(), busIds.end(), tId) != busIds.end()) {
                        sg->outputBusId = tId;
                    }
                }
            }
            if (outputs.empty()) {
                ds::Uuid tId = masterStageEntryId;
                if (gEl->hasAttr("outputTarget")) resolveGroupTarget(gEl->attr("outputTarget"), tId);
                outputs.push_back({tId, 1.0});
            }

            pm->addNode(std::move(sg));
            pm->setNodePosition(sgId, 160.0, groupY);
            const ds::Uuid tailId = wireFxChain(pm, sgId, "audio_out", grpFxElems, 340.0, groupY, baseDir, res);
            for (const auto& out : outputs) {
                Connection c;
                c.sourceId = tailId;
                c.sourcePort = "audio_out";
                c.targetId = out.targetId;
                c.targetPort = "audio_in";
                c.params.sendGain = out.gain;
                pm->addConnection(c);
            }

            ++res.groupCount;
            ++groupIdx;
        }
    }

    // 6) <modulators>
    if (const auto* modsEl = root.firstChild("modulators")) {
        int modIdx = 0;
        for (const auto* mEl : modsEl->childrenNamed("lfo")) {
            auto lfoNode = std::make_unique<LfoNode>();
            lfoNode->name = mEl->attr("name", "LFO " + std::to_string(modIdx + 1));
            lfoNode->shape = mEl->attr("shape", "sine");
            lfoNode->frequency = parseAttrDouble(*mEl, "frequency", 1.0);
            lfoNode->modAmount = parseAttrDouble(*mEl, "modAmount", 1.0);
            lfoNode->scope = mEl->attr("scope", "global");
            lfoNode->delayTime = parseAttrDouble(*mEl, "delayTime", 0.0);
            lfoNode->phase = parseAttrDouble(*mEl, "phase", 0.0);
            const ds::Uuid lfoId = lfoNode->id;
            pm->addNode(std::move(lfoNode));
            pm->setNodePosition(lfoId, 80.0, 320.0 + static_cast<double>(modIdx) * 100.0);

            LFO lfoState;
            lfoState.name = mEl->attr("name", "LFO " + std::to_string(modIdx + 1));
            lfoState.shape = mEl->attr("shape", "sine");
            lfoState.frequency = parseAttrDouble(*mEl, "frequency", 1.0);
            lfoState.amount = parseAttrDouble(*mEl, "modAmount", 1.0);
            lfoState.scope = mEl->attr("scope", "global");
            lfoState.delayTime = parseAttrDouble(*mEl, "delayTime", 0.0);
            lfoState.phase = parseAttrDouble(*mEl, "phase", 0.0);
            audioState->addGlobalLfo(lfoState);

            // Parse <lfo><binding .../> into matching SampleGroup::routings (BUG-22)
            std::vector<SampleGroup*> groupsInOrder;
            for (const auto& [nid, nptr] : pm->getAllNodes()) {
                (void)nid;
                if (nptr && nptr->type == "SampleGroup" && !static_cast<const SampleGroup*>(nptr.get())->isSynthContainer) {
                    groupsInOrder.push_back(static_cast<SampleGroup*>(nptr.get()));
                }
            }
            std::sort(groupsInOrder.begin(), groupsInOrder.end(), [](const SampleGroup* a, const SampleGroup* b) {
                if (a->orderIndex != b->orderIndex) return a->orderIndex < b->orderIndex;
                return a->id.toString() < b->id.toString();
            });
            for (const auto* bEl : mEl->childrenNamed("binding")) {
                const std::string level = ds::toLowerAscii(bEl->attr("level", "instrument"));
                const int gIdx = parseAttrInt(*bEl, "groupIndex", -1);
                const std::string bTags = bEl->attr("tags", "");
                const std::string pUp = ds::toUpperAscii(bEl->attr("parameter", ""));
                std::string dest = "Pitch";
                if (pUp.find("PITCH") != std::string::npos || pUp.find("TUNING") != std::string::npos) dest = "Pitch";
                else if (pUp.find("VOLUME") != std::string::npos || pUp.find("GAIN") != std::string::npos) dest = "Volume";
                else if (pUp.find("PAN") != std::string::npos) dest = "Pan";
                else if (pUp.find("RESONANCE") != std::string::npos) dest = "Resonance";
                else if (pUp.find("FREQUENCY") != std::string::npos || pUp.find("CUTOFF") != std::string::npos) dest = "Cutoff";

                ModRouting r;
                r.source = lfoState.name;
                r.destination = dest;
                r.amount = parseAttrDouble(*bEl, "translationOutputMax", 0.5);
                r.translation = bEl->attr("translation", "linear");
                r.translationTable = bEl->attr("translationTable", "");
                r.translationValue = parseAttrDouble(*bEl, "translationValue", 1.0);
                r.modBehavior = bEl->attr("modBehavior", "add");

                if (gIdx >= 0 && gIdx < static_cast<int>(groupsInOrder.size())) {
                    groupsInOrder[static_cast<size_t>(gIdx)]->routings.push_back(r);
                } else if (!bTags.empty()) {
                    for (SampleGroup* sg : groupsInOrder) {
                        if (sg->tags.find(bTags) != std::string::npos || sg->customTags.find(bTags) != std::string::npos) {
                            sg->routings.push_back(r);
                        }
                    }
                } else if (!groupsInOrder.empty() && (level == "instrument" || level == "group")) {
                    groupsInOrder.front()->routings.push_back(r);
                }
            }

            ++res.modulatorCount;
            ++modIdx;
        }
        for (const auto* eEl : modsEl->childrenNamed("envelope")) {
            auto env = std::make_unique<EnvelopeModNode>();
            env->name = eEl->attr("name", "Env " + std::to_string(modIdx + 1));
            env->attack = parseAttrDouble(*eEl, "attack", 0.01);
            env->decay = parseAttrDouble(*eEl, "decay", 0.2);
            env->sustain = parseAttrDouble(*eEl, "sustain", 0.7);
            env->release = parseAttrDouble(*eEl, "release", 0.3);
            env->scope = eEl->attr("scope", "voice");
            const ds::Uuid envId = env->id;
            pm->addNode(std::move(env));
            pm->setNodePosition(envId, 80.0, 320.0 + static_cast<double>(modIdx) * 100.0);
            ++res.modulatorCount;
            ++modIdx;
        }
    }

    // 7) <noteSequences>
    if (const auto* seqRoot = root.firstChild("noteSequences")) {
        std::vector<NoteSequence> seqs;
        int seqIdx = 0;
        for (const auto* sEl : seqRoot->childrenNamed("noteSequence")) {
            NoteSequence ns;
            ns.name = sEl->attr("name", "Seq " + std::to_string(seqIdx + 1));
            ns.length = parseAttrInt(*sEl, "length", 4);
            ns.rate = parseAttrDouble(*sEl, "rate", 1.0);
            ns.timeSignatureNumerator = parseAttrInt(*sEl, "timeSignatureNumerator", 4);
            ns.timeSignatureDenominator = parseAttrInt(*sEl, "timeSignatureDenominator", 4);

            auto nodeSeq = std::make_unique<NoteSequenceNode>();
            nodeSeq->name = ns.name;
            nodeSeq->notes.clear();
            for (const auto* stEl : sEl->childrenNamed("note")) {
                SequenceStep step;
                step.position = parseAttrDouble(*stEl, "position", 0.0);
                step.velocity = parseAttrDouble(*stEl, "velocity", 1.0);
                step.note = parseNoteOrMidi(stEl->attr("note", "60"), 60);
                step.length = parseAttrDouble(*stEl, "length", 1.0);
                ns.steps.push_back(step);
                nodeSeq->notes.push_back(step.note);
            }
            if (nodeSeq->notes.empty()) nodeSeq->notes = {60};
            nodeSeq->numSteps = static_cast<int>(nodeSeq->notes.size());
            const ds::Uuid seqId = nodeSeq->id;
            pm->addNode(std::move(nodeSeq));
            pm->setNodePosition(seqId, 80.0, 520.0 + static_cast<double>(seqIdx) * 100.0);

            seqs.push_back(std::move(ns));
            ++seqIdx;
        }
        audioState->setNoteSequences(seqs);
    }

    pm->setSignalsBlocked(prevBlocked);
    res.success = true;
    res.presetCount = 1;
    return res;
}

std::string sanitizeFolderName(std::string_view name) {
    std::string out;
    out.reserve(name.size());
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '-' || c == '_') out.push_back(c);
        else out.push_back('_');
    }
    if (out.empty()) out = "imported";
    return out;
}

} // namespace

DsImportResult DsPresetImporter::importDsPresetXml(
    ProjectManager* pm,
    const std::string& xmlText,
    const std::string& baseDir,
    const std::string& fallbackName) {
    DsImportResult res = populateFromXml(pm, xmlText, baseDir, fallbackName);
    if (!res.success || !pm) return res;

    pm->getPresetManager()->clear();
    pm->getPresetManager()->renamePreset(0, res.projectName);
    pm->getPresetManager()->setActivePresetIndex(0);
    if (!pm->signalsBlocked()) {
        pm->onProjectLoaded.emit();
    }
    return res;
}

DsImportResult DsPresetImporter::importFromFile(ProjectManager* pm, const std::string& filePath) {
    DsImportResult res;
    if (!pm) {
        res.errorMsg = "Internal error: null ProjectManager";
        return res;
    }
    if (!ds::fileExists(filePath)) {
        res.errorMsg = "File does not exist: " + filePath;
        return res;
    }

    const std::string ext = ds::extensionLowerOf(filePath);
    const std::string baseName = ds::completeBaseNameOf(filePath);

    if (ext == "dspreset" || ext == "xml") {
        std::string xmlText;
        if (!ds::readFileText(filePath, xmlText)) {
            res.errorMsg = "Failed to read XML file: " + filePath;
            return res;
        }
        return importDsPresetXml(pm, xmlText, ds::parentDirOf(filePath), baseName);
    }

    if (ext == "dslibrary" || ext == "dsbundle" || ext == "zip") {
        mz_zip_archive zip{};
        if (!mz_zip_reader_init_file(&zip, ds::toNativeSeparators(filePath).c_str(), 0)) {
            res.errorMsg = "Failed to open archive: " + filePath;
            return res;
        }

        const std::string extractRoot = ds::joinPath(
            ds::joinPath(ds::appDataDir(), "imported"),
            sanitizeFolderName(baseName));
        ds::createDirectories(extractRoot);

        std::vector<std::string> presetFiles;
        const mz_uint numFiles = mz_zip_reader_get_num_files(&zip);
        for (mz_uint i = 0; i < numFiles; ++i) {
            mz_zip_archive_file_stat stat{};
            if (!mz_zip_reader_file_stat(&zip, i, &stat)) continue;
            if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;

            std::string entryRel = ds::fromNativeSeparators(stat.m_filename);
            if (entryRel.find("..") != std::string::npos) continue; // ZipSlip guard
            while (!entryRel.empty() && entryRel.front() == '/') entryRel.erase(entryRel.begin());

            const std::string destPath = ds::joinPath(extractRoot, entryRel);
            ds::createDirectories(ds::parentDirOf(destPath));
            if (mz_zip_reader_extract_to_file(&zip, i, ds::toNativeSeparators(destPath).c_str(), 0)) {
                if (ds::extensionLowerOf(destPath) == "dspreset") {
                    presetFiles.push_back(destPath);
                }
            }
        }
        mz_zip_reader_end(&zip);

        if (presetFiles.empty()) {
            res.errorMsg = "No .dspreset file found inside archive: " + filePath;
            return res;
        }

        std::sort(presetFiles.begin(), presetFiles.end());

        const bool prevBlocked = pm->signalsBlocked();
        pm->setSignalsBlocked(true);
        pm->clearProject();

        std::vector<PresetManager::Preset> importedPresets;
        for (size_t i = 0; i < presetFiles.size(); ++i) {
            std::string xmlText;
            if (!ds::readFileText(presetFiles[i], xmlText)) continue;

            ProjectManager pmTemp;
            pmTemp.setSignalsBlocked(true);
            const std::string pName = ds::completeBaseNameOf(presetFiles[i]);
            DsImportResult subRes = populateFromXml(&pmTemp, xmlText, ds::parentDirOf(presetFiles[i]), pName);
            if (!subRes.success) continue;

            PresetManager::Preset preset;
            preset.name = pName;
            preset.state = ProjectSerializer::serializeState(&pmTemp);
            importedPresets.push_back(std::move(preset));

            if (importedPresets.size() == 1) {
                res = subRes;
            }
        }

        if (importedPresets.empty()) {
            pm->setSignalsBlocked(prevBlocked);
            res.errorMsg = "Failed to parse any .dspreset inside archive: " + filePath;
            return res;
        }

        pm->getPresetManager()->getPresets() = std::move(importedPresets);
        pm->getPresetManager()->setActivePresetIndex(0);
        ProjectSerializer::deserializeState(pm, pm->getPresetManager()->getPresetState(0));
        pm->setProjectBaseDir(ds::parentDirOf(presetFiles.front()));
        pm->setCurrentProjectName(baseName);
        res.projectName = baseName;
        res.presetCount = static_cast<int>(pm->getPresetManager()->getPresets().size());
        res.success = true;

        pm->setSignalsBlocked(prevBlocked);
        if (!pm->signalsBlocked()) {
            pm->onProjectLoaded.emit();
        }
        return res;
    }

    res.errorMsg = "Unsupported import extension: ." + ext;
    return res;
}
