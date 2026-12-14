#include "ui/ds_designer/DsNativeCanvas.h"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#define STB_IMAGE_IMPLEMENTATION
#include "thirdparty/stb/stb_image.h"

#include "commands/UiCommands.h"
#include "common/DsColor.h"
#include "common/Utf8.h"
#include "core/LivePreviewEngine.h"

namespace ds::ui {

namespace {

constexpr float kPi = 3.14159265358979323846f;

guik::Color parseDsColor(std::string_view hex, guik::Color fallback) noexcept {
    if (const auto rgba = ds::parseDsColorRgba8(hex)) {
        return guik::Color::fromRgba8(rgba->r, rgba->g, rgba->b, rgba->a);
    }
    return fallback;
}

std::string resolveButtonImage(const UiButton& b, int stateIdx, bool hovered, bool pressed) {
    if (!b.states.empty()) {
        const int idx = std::clamp(stateIdx, 0, static_cast<int>(b.states.size()) - 1);
        const UiControlState& st = b.states[static_cast<size_t>(idx)];
        if (pressed && !st.clickImage.empty()) return st.clickImage;
        if (hovered && !st.hoverImage.empty()) return st.hoverImage;
        if (!st.mainImage.empty()) return st.mainImage;
    }
    if (pressed && !b.clickImage.empty()) return b.clickImage;
    if (hovered && !b.hoverImage.empty()) return b.hoverImage;
    return b.mainImage;
}

guik::TextAlignH parseHAlign(std::string_view v) noexcept {
    const std::string low = ds::toLowerAscii(ds::trim(v));
    if (low == "left") return guik::TextAlignH::Left;
    if (low == "right") return guik::TextAlignH::Right;
    return guik::TextAlignH::Center;
}

guik::TextAlignV parseVAlign(std::string_view v) noexcept {
    const std::string low = ds::toLowerAscii(ds::trim(v));
    if (low == "top") return guik::TextAlignV::Top;
    if (low == "bottom") return guik::TextAlignV::Bottom;
    return guik::TextAlignV::Middle;
}

void drawArcWithRoundedCaps(guik::DrawList& dl, guik::Vec2F center, float radius, float thickness,
                            float startDeg, float sweepDeg, guik::Color col) {
    if (sweepDeg <= 0.1f || col.a <= 0.002f) return;
    dl.drawArc(center, radius, thickness, startDeg, sweepDeg, col);
    const float rCap = std::max(0.5f, thickness * 0.5f);
    const float rad0 = startDeg * (kPi / 180.0f);
    const float rad1 = (startDeg + sweepDeg) * (kPi / 180.0f);
    dl.drawCircle({center.x + std::cos(rad0) * radius, center.y + std::sin(rad0) * radius}, rCap, col);
    dl.drawCircle({center.x + std::cos(rad1) * radius, center.y + std::sin(rad1) * radius}, rCap, col);
}

guik::RectF computeBgDestRect(const guik::RectF& frameRect, float texW, float texH, float scale, BgMode mode) noexcept {
    const float natW = std::max(1.0f, texW) * scale;
    const float natH = std::max(1.0f, texH) * scale;
    switch (mode) {
        case BgMode::Center:
            return {frameRect.center().x - natW * 0.5f, frameRect.center().y - natH * 0.5f, natW, natH};
        case BgMode::TopLeft: {
            // JUCE top_left placement (xLeft | yTop | onlyReduceInSize): shrink proportionally to fit canvas if larger
            const float fit = std::min(1.0f, std::min(frameRect.w / natW, frameRect.h / natH));
            return {frameRect.x, frameRect.y, natW * fit, natH * fit};
        }
        case BgMode::Absolute:
            return {frameRect.x, frameRect.y, natW, natH};
        case BgMode::Stretch:
        default:
            return frameRect;
    }
}

void renderDsChromeBackground(guik::DrawList& dl,
                              const guik::RectF& frameRect,
                              float scale,
                              const ProjectManager* pm,
                              const std::function<const DsNativeCanvas::CachedTexture*(const std::string&)>& texLookup) {
    const auto* ui = pm ? pm->getUiState() : nullptr;
    const std::string bgHex = (ui && !ui->getBgColorHex().empty()) ? ui->getBgColorHex() : "#FF181A1D";
    const guik::Color bgCol = parseDsColor(bgHex, guik::Color::fromRgba8(24, 26, 29, 255));
    dl.drawRoundedRect(frameRect, 0.0f, bgCol);

    if (ui && !ui->getBgImage().empty() && texLookup) {
        if (const auto* bgTex = texLookup(ui->getBgImage())) {
            const guik::RectF dst = computeBgDestRect(
                frameRect, static_cast<float>(bgTex->width), static_cast<float>(bgTex->height),
                scale, ui->getBgMode());
            dl.pushClip(frameRect);
            dl.drawImage(dst, bgTex->handle);
            dl.popClip();
        }
    }
}

bool isBlackKeyNote(int midiNote) noexcept {
    const int pc = ((midiNote % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

std::string midiOctaveName(int midiNote) {
    // Decent Sampler follows Yamaha convention where MIDI 60 == C3.
    const int oct = (midiNote / 12) - 2;
    return "C" + std::to_string(oct);
}

struct KeyboardZonesLayout {
    guik::RectF pitchWheel;
    guik::RectF modWheel;
    guik::RectF octDown;
    guik::RectF keysArea;
    guik::RectF octUp;
    int loNote{0};
    int hiNote{79};
    int whiteCount{47};
    float whiteW{15.0f};
};

KeyboardZonesLayout computeKeyboardLayout(const guik::RectF& kbRect, float scale, int baseMidiNote) noexcept {
    KeyboardZonesLayout L;
    const float padY = 1.0f * scale;
    const float kh = std::max(10.0f, kbRect.h - padY * 2.0f);
    const float ky = kbRect.y + padY;

    // 1:1 DS 812px keyboard geometry: 18px wheels, 60px keys start, 736px / 46 white keys = 16px/key
    L.pitchWheel = {kbRect.x + 10.0f * scale, ky, 18.0f * scale, kh};
    L.modWheel   = {kbRect.x + 35.0f * scale, ky, 18.0f * scale, kh};
    L.octDown    = {kbRect.x + 53.0f * scale, ky, 7.0f * scale, kh};
    L.octUp      = {kbRect.right() - 16.0f * scale, ky, 16.0f * scale, kh};
    const float keysX = kbRect.x + 60.0f * scale;
    const float keysW = std::max(40.0f, kbRect.w - 76.0f * scale);
    L.keysArea = {keysX, ky, keysW, kh};

    L.loNote = std::clamp(baseMidiNote, 0, 52);
    if (isBlackKeyNote(L.loNote) && L.loNote > 0) --L.loNote;

    int whites = 0;
    int hi = L.loNote;
    for (int n = L.loNote; n <= 127; ++n) {
        hi = n;
        if (!isBlackKeyNote(n)) {
            ++whites;
            if (whites >= DsNativeCanvas::kDefaultVisibleWhiteKeys) break;
        }
    }
    L.hiNote = hi;
    L.whiteCount = std::max(1, whites);
    L.whiteW = L.keysArea.w / static_cast<float>(L.whiteCount);
    return L;
}

std::string buildKeyboardSyncKey(const ProjectManager* pm) {
    if (!pm) return {};
    std::string key = pm->getCurrentProjectName();
    if (const auto* pr = pm->getPresetManager()) {
        key += "#" + std::to_string(pr->getActivePresetIndex()) + ":" + pr->getPresetName(pr->getActivePresetIndex());
    }
    key += "|k" + std::to_string(pm->getAudioState()->getKeyboardColors().size());
    key += "|n" + std::to_string(pm->getAllNodes().size());
    return key;
}

guik::Color lerpColorSrgb(guik::Color a, guik::Color b, float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

int computeMultiFrameIndex(const UiMultiFrameImage& mf, double elapsedSec, bool liveMode) noexcept {
    const int n = std::max(1, mf.numFrames);
    if (n == 1 || !liveMode) return 0;
    const std::string mode = ds::toLowerAscii(ds::trim(mf.playbackMode));
    if (mode == "stopped") return 0;

    const int fps = std::clamp(mf.frameRate, 1, 24);
    const int tick = static_cast<int>(std::floor(std::max(0.0, elapsedSec) * static_cast<double>(fps)));
    if (mode == "forward_once") {
        return std::min(tick, n - 1);
    }
    if (mode == "reverse_once") {
        return std::max(0, (n - 1) - tick);
    }
    if (mode == "reverse_loop") {
        return (n - 1) - (tick % n);
    }
    if (mode == "ping_pong_loop" && n > 1) {
        const int period = (n - 1) * 2;
        const int phase = tick % period;
        return (phase < n) ? phase : (period - phase);
    }
    return tick % n; // forward_loop default
}

void drawVectorStar(guik::DrawList& dl, guik::Vec2F center, float outerR, float thickness, guik::Color col) {
    const float innerR = outerR * 0.42f;
    std::array<guik::Vec2F, 10> pts{};
    for (int i = 0; i < 10; ++i) {
        const float r = (i % 2 == 0) ? outerR : innerR;
        const float ang = (-90.0f + static_cast<float>(i) * 36.0f) * (kPi / 180.0f);
        pts[static_cast<size_t>(i)] = {center.x + std::cos(ang) * r, center.y + std::sin(ang) * r};
    }
    for (int i = 0; i < 10; ++i) {
        dl.drawLine(pts[static_cast<size_t>(i)], pts[static_cast<size_t>((i + 1) % 10)], thickness, col);
    }
}

void drawFilledTriangle(guik::DrawList& dl, guik::Vec2F center, float w, float h, int dir, guik::Color col) {
    const int steps = std::clamp(static_cast<int>(std::ceil(w)), 4, 14);
    const float stroke = std::max(1.1f, w / static_cast<float>(steps) + 0.35f);
    for (int i = 0; i < steps; ++i) {
        const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps);
        const float halfY = t * (h * 0.5f);
        const float x = (dir < 0) ? (center.x - w * 0.5f + t * w) : (center.x + w * 0.5f - t * w);
        dl.drawLine({x, center.y - halfY}, {x, center.y + halfY}, stroke, col);
    }
}

void drawChevronArrow(guik::DrawList& dl, guik::Vec2F center, float size, int dir, float thickness, guik::Color col) {
    // dir: 0=down, -1=left, +1=right
    const float h = size * 0.45f;
    if (dir == 0) {
        dl.drawLine({center.x - size * 0.55f, center.y - h * 0.55f},
                    {center.x, center.y + h * 0.65f}, thickness, col);
        dl.drawLine({center.x, center.y + h * 0.65f},
                    {center.x + size * 0.55f, center.y - h * 0.55f}, thickness, col);
    } else if (dir < 0) {
        dl.drawLine({center.x + h * 0.55f, center.y - size * 0.55f},
                    {center.x - h * 0.65f, center.y}, thickness, col);
        dl.drawLine({center.x - h * 0.65f, center.y},
                    {center.x + h * 0.55f, center.y + size * 0.55f}, thickness, col);
    } else {
        dl.drawLine({center.x - h * 0.55f, center.y - size * 0.55f},
                    {center.x + h * 0.65f, center.y}, thickness, col);
        dl.drawLine({center.x + h * 0.65f, center.y},
                    {center.x - h * 0.55f, center.y + size * 0.55f}, thickness, col);
    }
}

void renderDecentSamplerFooter(guik::DrawList& dl, const guik::RectF& footRect, float scale) {
    // Transparent bottom 10px margin letting <ui> background show through, with bottom-right resize grip ///
    const float rx = footRect.right();
    const float ry = footRect.bottom();
    for (int i = 0; i < 3; ++i) {
        const float d = (3.5f + static_cast<float>(i) * 3.0f) * scale;
        dl.drawLine({rx - d, ry - 0.5f * scale}, {rx - 0.5f * scale, ry - d},
                    1.0f, guik::Color::fromRgba8(150, 156, 166, 210));
    }
}

void drawOutlinedText(guik::DrawList& dl, const guik::RectF& bounds, const std::string& text,
                      guik::Color col, float fontPx, int weight,
                      guik::TextAlignH ah, guik::TextAlignV av) {
    dl.drawText(bounds, text, col, fontPx, guik::FontFamilyKind::UiSans, weight, ah, av);
}

} // namespace

DsNativeCanvas::DsNativeCanvas(guik::ApplicationContext& app,
                               ApplicationController& ctrl,
                               SelectionState& selection)
    : guik::Control(&app), m_app(app), m_ctrl(ctrl), m_selection(selection) {
    style().flex_grow = 1.0f;
    setFocusable(true);
    setAccessibleLabel("Decent Sampler Native UI Designer Canvas");

    m_realtimeWatchId = m_app.registerRealtimeWatch([this]() -> bool {
        if (!m_liveMode) return false;
        if (hasLiveAnimationNeeds()) {
            markVisualDirty();
            return true;
        }
        return false;
    });
}

DsNativeCanvas::~DsNativeCanvas() {
    if (m_realtimeWatchId != 0) {
        m_app.unregisterRealtimeWatch(m_realtimeWatchId);
    }
    if (auto* r = m_app.renderer()) {
        for (const auto& [k, entry] : m_texCache) {
            (void)k;
            if (entry.handle != 0) r->destroyTexture(entry.handle);
        }
    }
    m_texCache.clear();
}

bool DsNativeCanvas::hasLiveAnimationNeeds() const noexcept {
    if (!m_liveMode) return false;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return false;

    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        if (!comp) continue;
        if (comp->type == "UiOscilloscope") {
            return true;
        }
        if (comp->type == "UiMultiFrameImage") {
            const auto* mf = static_cast<const UiMultiFrameImage*>(comp.get());
            if (mf->numFrames > 1 && ds::toLowerAscii(mf->playbackMode) != "stopped") {
                return true;
            }
        }
    }
    if (auto* ae = m_ctrl.getAudioEngine()) {
        if (const auto notes = ae->noteActivity()) {
            if (notes->low_bits.load(std::memory_order_relaxed) != 0 ||
                notes->high_bits.load(std::memory_order_relaxed) != 0) {
                return true;
            }
        }
    }
    return false;
}

const DsNativeCanvas::CachedTexture* loadCachedTextureHelper(
    guik::IRenderer* renderer,
    const ProjectManager* pm,
    std::unordered_map<std::string, DsNativeCanvas::CachedTexture>& cache,
    const std::string& assetPath) {
    if (assetPath.empty()) return nullptr;
    const std::string resolved = pm ? pm->resolveAssetPath(assetPath) : assetPath;
    if (resolved.empty()) return nullptr;

    if (const auto it = cache.find(resolved); it != cache.end()) {
        return it->second.handle != 0 ? &it->second : nullptr;
    }

    DsNativeCanvas::CachedTexture entry;
    entry.attempted = true;
    std::vector<uint8_t> bytes;
    if (renderer && ds::readFileBytes(resolved, bytes) && !bytes.empty()) {
        int w = 0, h = 0, ch = 0;
        stbi_uc* pixels = stbi_load_from_memory(
            bytes.data(), static_cast<int>(bytes.size()), &w, &h, &ch, 4);
        if (pixels && w > 0 && h > 0) {
            const size_t byteLen = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
            entry.handle = renderer->createTextureRgba8(w, h, std::span<const uint8_t>(pixels, byteLen));
            entry.width = w;
            entry.height = h;
        }
        if (pixels) stbi_image_free(pixels);
    }
    auto [insIt, ok] = cache.emplace(resolved, entry);
    (void)ok;
    return insIt->second.handle != 0 ? &insIt->second : nullptr;
}

const DsNativeCanvas::CachedTexture* DsNativeCanvas::getOrLoadTexture(const std::string& assetPath) {
    return loadCachedTextureHelper(m_app.renderer(), m_ctrl.getProjectManager(), m_texCache, assetPath);
}

const DsNativeCanvas::CachedTexture* rasterizeRotatedLabelHelper(
    guik::IRenderer* targetRenderer,
    guik::OffscreenSdfRenderer& rasterizer,
    std::unordered_map<std::string, DsNativeCanvas::CachedTexture>& cache,
    const std::string& text,
    float fontSize,
    guik::Color col,
    const std::string& orientation) {
    if (text.empty() || !targetRenderer) return nullptr;
    const int qSize = std::max(6, static_cast<int>(std::round(fontSize)));
    const std::string key = "vlabel|" + orientation + "|" + std::to_string(qSize) + "|" +
                            col.toHex(true) + "|" + text;
    if (const auto it = cache.find(key); it != cache.end()) {
        return it->second.handle != 0 ? &it->second : nullptr;
    }

    const guik::Vec2F measured = rasterizer.measureText(
        text, guik::FontFamilyKind::UiSans, static_cast<float>(qSize), 500);
    const int32_t srcW = std::max(8, static_cast<int32_t>(std::ceil(measured.x)) + 4);
    const int32_t srcH = std::max(8, static_cast<int32_t>(std::ceil(measured.y)) + 4);

    DsNativeCanvas::CachedTexture entry;
    entry.attempted = true;
    const auto surf = rasterizer.createSurface(nullptr, srcW, srcH, true);
    if (surf != 0) {
        guik::DrawList tmp;
        tmp.drawText({2.0f, 2.0f, static_cast<float>(srcW - 4), static_cast<float>(srcH - 4)},
                     text, col, static_cast<float>(qSize),
                     guik::FontFamilyKind::UiSans, 500,
                     guik::TextAlignH::Center, guik::TextAlignV::Middle);
        rasterizer.renderFrame(surf, tmp, guik::Color::transparent(), 1.0f);

        int32_t rw = 0, rh = 0;
        if (const auto* px = rasterizer.surfacePixels(surf, rw, rh); px && rw > 0 && rh > 0) {
            const int32_t dstW = rh;
            const int32_t dstH = rw;
            std::vector<uint8_t> rot(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u, 0);
            const bool ccw = (ds::toLowerAscii(orientation) != "vertical_down");
            for (int32_t sy = 0; sy < rh; ++sy) {
                for (int32_t sx = 0; sx < rw; ++sx) {
                    const int32_t dx = ccw ? sy : (rh - 1 - sy);
                    const int32_t dy = ccw ? (rw - 1 - sx) : sx;
                    const size_t sIdx = (static_cast<size_t>(sy) * rw + sx) * 4u;
                    const size_t dIdx = (static_cast<size_t>(dy) * dstW + dx) * 4u;
                    rot[dIdx + 0] = (*px)[sIdx + 0];
                    rot[dIdx + 1] = (*px)[sIdx + 1];
                    rot[dIdx + 2] = (*px)[sIdx + 2];
                    rot[dIdx + 3] = (*px)[sIdx + 3];
                }
            }
            entry.handle = targetRenderer->createTextureRgba8(dstW, dstH, rot);
            entry.width = dstW;
            entry.height = dstH;
        }
        rasterizer.destroySurface(surf);
    }

    auto [insIt, ok] = cache.emplace(key, entry);
    (void)ok;
    return insIt->second.handle != 0 ? &insIt->second : nullptr;
}

std::vector<uint8_t> renderOffscreenPlayerPngInternal(
    const ProjectManager* pm,
    const guik::ThemeTokens& theme,
    const LivePreviewEngine* live,
    bool includePlayerChrome) {
    const int w = (pm && pm->getUiState()) ? std::max(120, pm->getUiState()->getWidth()) : 812;
    const int h = (pm && pm->getUiState()) ? std::max(180, pm->getUiState()->getHeight()) : 375;

    guik::OffscreenSdfRenderer offscreen;
    offscreen.initialize();
    const auto surf = offscreen.createSurface(nullptr, w, h, false);
    if (surf == 0) return {};

    std::unordered_map<std::string, DsNativeCanvas::CachedTexture> tempTex;
    auto texLookup = [&](const std::string& p) -> const DsNativeCanvas::CachedTexture* {
        return loadCachedTextureHelper(&offscreen, pm, tempTex, p);
    };
    auto vlblLookup = [&](const std::string& txt, float sz, guik::Color c, const std::string& ori) {
        return rasterizeRotatedLabelHelper(&offscreen, offscreen, tempTex, txt, sz, c, ori);
    };

    guik::DrawList dl;
    const guik::RectF frameR{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
    renderDsChromeBackground(dl, frameR, 1.0f, pm, texLookup);

    const guik::RectF tabClipR = includePlayerChrome
        ? guik::RectF{frameR.x,
                      DsNativeCanvas::kTopBarLogicalH,
                      frameR.w,
                      std::max(20.0f, frameR.h - DsNativeCanvas::kTopBarLogicalH - DsNativeCanvas::kFooterLogicalH)}
        : frameR;
    dl.pushClip(tabClipR);
    if (pm) {
        std::vector<const UiComponent*> comps;
        const auto* ui = pm->getUiState();
        const std::string activeTab = (ui && ui->getTabNames().size() > 1) ? ui->getActiveTabName() : std::string{};
        for (const auto& [id, comp] : pm->getAllUiComponents()) {
            (void)id;
            if (!comp) continue;
            if (!activeTab.empty() && !comp->tabName.empty() && comp->tabName != activeTab) continue;
            comps.push_back(comp.get());
        }
        std::sort(comps.begin(), comps.end(), [](const UiComponent* a, const UiComponent* b) {
            if (a->zIndex != b->zIndex) return a->zIndex < b->zIndex;
            return a->id.toString() < b->id.toString();
        });
        const guik::ScopeFrame<> emptyScope{};
        for (const UiComponent* c : comps) {
            if (!c) continue;
            const guik::RectF r{static_cast<float>(c->x),
                                DsNativeCanvas::kTopBarLogicalH + static_cast<float>(c->y),
                                static_cast<float>(c->width),
                                static_cast<float>(c->height)};
            DsNativeCanvas::renderComponentVisual(
                dl, *c, r, 1.0f, theme, false, false,
                texLookup, live, 0.0, &emptyScope, false, false, vlblLookup);
        }
    }
    dl.popClip();

    if (includePlayerChrome) {
        std::string title = pm ? pm->getCurrentProjectName() : "Untitled";
        if (pm && pm->getPresetManager()) {
            const auto* prMgr = pm->getPresetManager();
            const std::string pn = prMgr->getPresetName(prMgr->getActivePresetIndex());
            if (!pn.empty() && (pn != "Init" || title.empty())) title = pn;
        }
        const double vol = live ? live->liveMasterVolumeDb() : 0.0;
        const double tune = live ? live->effectiveGlobalTuning() : (pm ? pm->getAudioState()->getGlobalTuning() : 0.0);
        const guik::RectF topR{0.0f, 0.0f, static_cast<float>(w), DsNativeCanvas::kTopBarLogicalH};
        DsNativeCanvas::renderDecentSamplerTopBar(dl, topR, 1.0f, title, vol, theme, tune, false);

        const float kbY = static_cast<float>(h) - DsNativeCanvas::kFooterLogicalH - DsNativeCanvas::kKeyboardLogicalH;
        const guik::RectF kbR{0.0f, kbY, static_cast<float>(w), DsNativeCanvas::kKeyboardLogicalH};
        const std::vector<KeyboardColor> kcols = pm ? pm->getAudioState()->getKeyboardColors() : std::vector<KeyboardColor>{};
        const int kbBase = DsNativeCanvas::computeDefaultKeyboardBaseNote(pm);
        DsNativeCanvas::renderDecentSamplerKeyboard(dl, kbR, 1.0f, kcols, theme, kbBase);

        const guik::RectF footR{0.0f, static_cast<float>(h) - DsNativeCanvas::kFooterLogicalH,
                                static_cast<float>(w), DsNativeCanvas::kFooterLogicalH};
        renderDecentSamplerFooter(dl, footR, 1.0f);
    }

    offscreen.renderFrame(surf, dl, theme.color.bg.canvas, 1.0f);
    std::vector<uint8_t> png = offscreen.encodeSurfacePng(surf);
    offscreen.destroySurface(surf);
    return png;
}

const DsNativeCanvas::CachedTexture* DsNativeCanvas::getOrCreateRotatedLabelTexture(
    const std::string& text,
    float fontSize,
    guik::Color col,
    const std::string& orientation) {
    if (!m_vtextRaster) {
        m_vtextRaster = std::make_unique<guik::OffscreenSdfRenderer>();
        m_vtextRaster->initialize();
    }
    return rasterizeRotatedLabelHelper(
        m_app.renderer(), *m_vtextRaster, m_texCache, text, fontSize, col, orientation);
}

int DsNativeCanvas::computeDefaultKeyboardBaseNote(const ProjectManager* pm) noexcept {
    if (!pm) return 0;
    int minNote = 128;
    int maxNote = -1;
    for (const auto& [id, node] : pm->getAllNodes()) {
        (void)id;
        if (!node || node->type != "SampleGroup") continue;
        const auto* sg = static_cast<const SampleGroup*>(node.get());
        if (sg->isSynthContainer || sg->isOscillator) {
            minNote = std::min(minNote, 0);
            maxNote = std::max(maxNote, 127);
        }
        for (const auto& z : sg->zones) {
            minNote = std::min(minNote, std::clamp(z.loNote, 0, 127));
            maxNote = std::max(maxNote, std::clamp(z.hiNote, 0, 127));
        }
    }
    for (const auto& kc : pm->getAudioState()->getKeyboardColors()) {
        minNote = std::min(minNote, std::clamp(kc.loNote, 0, 127));
        maxNote = std::max(maxNote, std::clamp(kc.hiNote, 0, 127));
    }
    if (maxNote < minNote) return 0;
    if (minNote < 21 || (maxNote - minNote) >= 110) return 0; // C-2 for wide/synth instruments

    // Center visible 46-white-key (~79-note) span on mapped range, starting >= A-1 (21) on a white key
    const int centerBase = (minNote + maxNote) / 2 - 39;
    int target = std::clamp(centerBase, 21, minNote);
    while (target > 21 && isBlackKeyNote(target)) --target;
    return target;
}

void DsNativeCanvas::setLiveMode(bool live) noexcept {
    if (m_liveMode == live) return;
    m_liveMode = live;
    m_dragKind = DragKind::None;
    m_openMenuId = {};
    m_pressedCompId = {};
    m_pressedKeyboardNote = -1;
    if (live) {
        m_liveStartTime = std::chrono::steady_clock::now();
    }
    m_app.setRealtimeWatchArmed(m_realtimeWatchId, live && hasLiveAnimationNeeds());
    markVisualDirty();
}

void DsNativeCanvas::setZoom(float zoom) noexcept {
    const float clamped = std::clamp(zoom, 0.25f, 2.5f);
    if (std::abs(m_zoom - clamped) > 1e-4f) {
        m_zoom = clamped;
        clampPan();
        markVisualDirty();
        if (m_onZoomChanged) m_onZoomChanged(m_zoom);
    }
}

float DsNativeCanvas::fitZoom() const noexcept {
    const auto r = bounds();
    auto* pm = m_ctrl.getProjectManager();
    const float logicalW = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getWidth() : 812);
    const float logicalH = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getHeight() : 375);
    const float totalLogicalW = std::max(120.0f, logicalW);
    const float totalLogicalH = std::max(180.0f, logicalH);
    const float availW = std::max(80.0f, r.w - 32.0f);
    const float availH = std::max(80.0f, r.h - 32.0f);
    return std::clamp(std::min(availW / totalLogicalW, availH / totalLogicalH), 0.25f, 2.5f);
}

void DsNativeCanvas::fitToViewport() noexcept {
    m_panX = 0.0f;
    m_panY = 0.0f;
    const float target = fitZoom();
    const bool changed = (std::abs(m_zoom - target) > 1e-4f);
    m_zoom = target;
    markVisualDirty();
    if (changed && m_onZoomChanged) m_onZoomChanged(m_zoom);
}

void DsNativeCanvas::resetView() noexcept {
    const bool zoomChanged = (std::abs(m_zoom - 1.0f) > 1e-4f);
    m_zoom = 1.0f;
    m_panX = 0.0f;
    m_panY = 0.0f;
    markVisualDirty();
    if (zoomChanged && m_onZoomChanged) m_onZoomChanged(m_zoom);
}

guik::Vec2F DsNativeCanvas::clampedPanFor(float px, float py, const guik::RectF& r,
                                          float frameW, float frameH) const noexcept {
    const float margin = 24.0f;
    const float maxX = (frameW + margin * 2.0f > r.w)
        ? ((frameW - r.w) * 0.5f + margin)
        : std::max(0.0f, (r.w - frameW) * 0.45f);
    const float maxY = (frameH + margin * 2.0f > r.h)
        ? ((frameH - r.h) * 0.5f + margin)
        : std::max(0.0f, (r.h - frameH) * 0.45f);
    return {std::clamp(px, -maxX, maxX), std::clamp(py, -maxY, maxY)};
}

void DsNativeCanvas::clampPan() noexcept {
    const auto r = bounds();
    auto* pm = m_ctrl.getProjectManager();
    const float logicalW = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getWidth() : 812);
    const float logicalH = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getHeight() : 375);
    const float scale = std::max(0.25f, m_zoom);
    const guik::Vec2F c = clampedPanFor(m_panX, m_panY, r,
                                        std::max(120.0f, logicalW) * scale,
                                        std::max(180.0f, logicalH) * scale);
    m_panX = c.x;
    m_panY = c.y;
}

void DsNativeCanvas::setPan(float panX, float panY) noexcept {
    m_panX = panX;
    m_panY = panY;
    clampPan();
    markVisualDirty();
}

void DsNativeCanvas::panBy(float dx, float dy) noexcept {
    setPan(m_panX + dx, m_panY + dy);
}

void DsNativeCanvas::zoomAroundPoint(guik::Vec2F screenPos, float nextZoom) noexcept {
    const auto r = bounds();
    const float oldScale = std::max(0.25f, m_zoom);
    const float clamped = std::clamp(nextZoom, 0.25f, 2.5f);
    if (std::abs(clamped - m_zoom) <= 1e-4f) return;

    const guik::Vec2F rc = r.center();
    const float relX = (screenPos.x - (rc.x + m_panX)) / oldScale;
    const float relY = (screenPos.y - (rc.y + m_panY)) / oldScale;
    m_zoom = clamped;
    const float newScale = std::max(0.25f, m_zoom);
    m_panX = screenPos.x - rc.x - relX * newScale;
    m_panY = screenPos.y - rc.y - relY * newScale;
    clampPan();
    markVisualDirty();
    if (m_onZoomChanged) m_onZoomChanged(m_zoom);
}

std::vector<const UiComponent*> DsNativeCanvas::sortedComponents(const ProjectManager* pm) {
    std::vector<const UiComponent*> list;
    if (!pm) return list;
    const auto* ui = pm->getUiState();
    const std::string activeTab = (ui && ui->getTabNames().size() > 1) ? ui->getActiveTabName() : std::string{};
    list.reserve(pm->getAllUiComponents().size());
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        if (!comp) continue;
        if (!activeTab.empty() && !comp->tabName.empty() && comp->tabName != activeTab) continue;
        list.push_back(comp.get());
    }
    std::sort(list.begin(), list.end(), [](const UiComponent* a, const UiComponent* b) {
        if (a->zIndex != b->zIndex) return a->zIndex < b->zIndex;
        return a->id.toString() < b->id.toString();
    });
    return list;
}

std::vector<UiComponent*> DsNativeCanvas::sortedMutableComponents() const {
    std::vector<UiComponent*> list;
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return list;
    const auto* ui = pm->getUiState();
    const std::string activeTab = (ui && ui->getTabNames().size() > 1) ? ui->getActiveTabName() : std::string{};
    list.reserve(pm->getAllUiComponents().size());
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
        (void)id;
        if (!comp) continue;
        if (!activeTab.empty() && !comp->tabName.empty() && comp->tabName != activeTab) continue;
        list.push_back(comp.get());
    }
    std::sort(list.begin(), list.end(), [](const UiComponent* a, const UiComponent* b) {
        if (a->zIndex != b->zIndex) return a->zIndex < b->zIndex;
        return a->id.toString() < b->id.toString();
    });
    return list;
}

DsNativeCanvas::LayoutMetrics DsNativeCanvas::computeMetrics() const noexcept {
    LayoutMetrics m;
    const auto r = bounds();
    auto* pm = m_ctrl.getProjectManager();
    const float logicalW = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getWidth() : 812);
    const float logicalH = static_cast<float>(pm && pm->getUiState() ? pm->getUiState()->getHeight() : 375);

    // Authentic strict 1:1 Decent Sampler scale: 100% (m_zoom == 1.0f) renders exact logical pixels
    // (812 x 375 by default, or user-customized Width x Height), centered + user pan offset.
    const float totalLogicalW = std::max(120.0f, logicalW);
    const float totalLogicalH = std::max(180.0f, logicalH);

    m.scale = std::max(0.25f, m_zoom);

    const float frameW = totalLogicalW * m.scale;
    const float frameH = totalLogicalH * m.scale;
    const guik::Vec2F pan = clampedPanFor(m_panX, m_panY, r, frameW, frameH);
    const float fx = r.x + (r.w - frameW) * 0.5f + pan.x;
    const float fy = r.y + (r.h - frameH) * 0.5f + pan.y;

    const float topH = kTopBarLogicalH * m.scale;
    const float kbH = kKeyboardLogicalH * m.scale;
    const float footH = kFooterLogicalH * m.scale;

    m.frameRect = {fx, fy, frameW, frameH};
    m.topBarRect = {fx, fy, frameW, topH};
    m.surfaceRect = {fx, fy + topH, frameW, std::max(20.0f, frameH - topH)};
    m.keyboardRect = {fx, fy + frameH - footH - kbH, frameW, kbH};
    m.footerRect = {fx, fy + frameH - footH, frameW, footH};
    return m;
}

guik::Vec2F DsNativeCanvas::screenToSurface(guik::Vec2F pt, const LayoutMetrics& m) const noexcept {
    return {(pt.x - m.surfaceRect.x) / m.scale, (pt.y - m.surfaceRect.y) / m.scale};
}

guik::RectF DsNativeCanvas::componentScreenRect(const UiComponent& c, const LayoutMetrics& m) const noexcept {
    return {
        m.surfaceRect.x + static_cast<float>(c.x) * m.scale,
        m.surfaceRect.y + static_cast<float>(c.y) * m.scale,
        std::max(4.0f, static_cast<float>(c.width) * m.scale),
        std::max(4.0f, static_cast<float>(c.height) * m.scale)
    };
}

bool DsNativeCanvas::hitResizeBR(const guik::RectF& screenR, guik::Vec2F pt) const noexcept {
    const float hs = 10.0f;
    const guik::RectF br{screenR.x + screenR.w - hs, screenR.y + screenR.h - hs, hs + 2.0f, hs + 2.0f};
    return br.contains(pt);
}

guik::RectF DsNativeCanvas::menuPopupRect(const UiMenu& menu, const guik::RectF& menuScreenR,
                                          const LayoutMetrics& m) const noexcept {
    const float itemH = std::max(20.0f, std::min(28.0f * m.scale, menuScreenR.h));
    const float popH = static_cast<float>(menu.optionItems.size()) * itemH;
    float py = menuScreenR.bottom() + 1.0f;
    if (py + popH > m.frameRect.bottom() - 4.0f) {
        py = std::max(m.frameRect.y + 4.0f, menuScreenR.y - popH - 1.0f);
    }
    return {menuScreenR.x, py, menuScreenR.w, std::max(itemH, popH)};
}

int DsNativeCanvas::hitTestPianoNote(guik::Vec2F pt, const LayoutMetrics& m) const noexcept {
    const auto L = computeKeyboardLayout(m.keyboardRect, m.scale, m_kbBaseMidiNote);
    if (!L.keysArea.contains(pt)) return -1;

    // 1. Check black keys first (higher z-order)
    const float bh = L.keysArea.h * 0.58f;
    if (pt.y <= L.keysArea.y + bh) {
        const float bw = L.whiteW * 0.62f;
        int wi = 0;
        for (int n = L.loNote; n <= L.hiNote; ++n) {
            if (!isBlackKeyNote(n)) {
                ++wi;
                continue;
            }
            const float bx = L.keysArea.x + static_cast<float>(wi) * L.whiteW - bw * 0.5f;
            const guik::RectF br{bx, L.keysArea.y, bw, bh};
            if (br.contains(pt)) return n;
        }
    }

    // 2. Fall back to white keys
    int wi = 0;
    for (int n = L.loNote; n <= L.hiNote; ++n) {
        if (isBlackKeyNote(n)) continue;
        const guik::RectF wr{L.keysArea.x + static_cast<float>(wi) * L.whiteW, L.keysArea.y, L.whiteW, L.keysArea.h};
        if (wr.contains(pt)) return n;
        ++wi;
    }
    return -1;
}

void DsNativeCanvas::onPointerEvent(guik::PointerEvent& ev) {
    auto* pm = m_ctrl.getProjectManager();
    auto* live = m_ctrl.livePreviewEngine();
    if (!pm) return;

    const auto m = computeMetrics();
    const auto surfPt = screenToSurface(ev.pos, m);

    auto releaseHeldPianoNote = [&]() {
        if (m_pressedKeyboardNote >= 0) {
            m_ctrl.stopNote(m_pressedKeyboardNote);
            m_pressedKeyboardNote = -1;
            markVisualDirty();
        }
    };

    if (ev.kind == guik::PointerEventKind::Leave) {
        m_spaceHeld = false;
        bool changed = false;
        if (!m_hoveredCompId.isNull()) {
            m_hoveredCompId = {};
            changed = true;
        }
        if (m_dragKind == DragKind::PanCanvas) {
            m_dragKind = DragKind::None;
            changed = true;
        }
        if (changed) markVisualDirty();
        return;
    }

    if (ev.kind == guik::PointerEventKind::Move) {
        if (m_dragKind == DragKind::PanCanvas) {
            setPan(m_panStart.x + (ev.pos.x - m_dragStartScreen.x),
                   m_panStart.y + (ev.pos.y - m_dragStartScreen.y));
            ev.consume();
            return;
        }
        if (m_liveMode) {
            // Update popup menu hover highlight if open
            if (!m_openMenuId.isNull()) {
                if (const auto* menuComp = pm->getUiComponent(m_openMenuId);
                    menuComp && menuComp->type == "UiMenu") {
                    const auto* menu = static_cast<const UiMenu*>(menuComp);
                    const guik::RectF mr = componentScreenRect(*menu, m);
                    const guik::RectF pr = menuPopupRect(*menu, mr, m);
                    int nextHover = -1;
                    if (pr.contains(ev.pos) && !menu->optionItems.empty()) {
                        const float itemH = pr.h / static_cast<float>(menu->optionItems.size());
                        nextHover = std::clamp(static_cast<int>((ev.pos.y - pr.y) / itemH), 0,
                                               static_cast<int>(menu->optionItems.size()) - 1);
                    }
                    if (nextHover != m_openMenuHoverIdx) {
                        m_openMenuHoverIdx = nextHover;
                        markVisualDirty();
                    }
                }
            }

            // Track component hover for button hoverImage
            if (m_dragKind == DragKind::None) {
                const auto comps = sortedComponents(pm);
                ds::Uuid nextHoverId{};
                if (m.frameRect.contains(ev.pos) && !m.topBarRect.contains(ev.pos) && !m.keyboardRect.contains(ev.pos)) {
                    for (int i = static_cast<int>(comps.size()) - 1; i >= 0; --i) {
                        const UiComponent* c = comps[static_cast<size_t>(i)];
                        if (!c) continue;
                        if (live && (!live->isUiVisible(*c) || !live->isUiEnabled(*c))) continue;
                        if (componentScreenRect(*c, m).contains(ev.pos)) {
                            nextHoverId = c->id;
                            break;
                        }
                    }
                }
                if (nextHoverId != m_hoveredCompId) {
                    m_hoveredCompId = nextHoverId;
                    markVisualDirty();
                }
            }
        }

        if (m_dragKind == DragKind::None) return;

        if (m_dragKind == DragKind::TopVolume && live) {
            const double dy = static_cast<double>(ev.pos.y - m_dragStartScreen.y);
            live->setLiveMasterVolumeDb(m_startVal - dy * 0.25);
            markVisualDirty();
            ev.consume();
            return;
        }
        if (m_dragKind == DragKind::TopTuning && live) {
            const double dy = static_cast<double>(ev.pos.y - m_dragStartScreen.y);
            live->setLiveGlobalTuning(m_startVal - dy * 0.15);
            markVisualDirty();
            ev.consume();
            return;
        }
        if (m_dragKind == DragKind::PitchWheel && live) {
            const auto L = computeKeyboardLayout(m.keyboardRect, m.scale, m_kbBaseMidiNote);
            const double center = L.pitchWheel.center().y;
            const double half = std::max(8.0f, L.pitchWheel.h * 0.44f);
            live->setPitchBend(-(static_cast<double>(ev.pos.y) - center) / half);
            markVisualDirty();
            ev.consume();
            return;
        }
        if (m_dragKind == DragKind::ModWheel && live) {
            const auto L = computeKeyboardLayout(m.keyboardRect, m.scale, m_kbBaseMidiNote);
            const double norm = 1.0 - (static_cast<double>(ev.pos.y) - L.modWheel.y) / std::max(8.0f, L.modWheel.h);
            live->setModWheel(norm);
            markVisualDirty();
            ev.consume();
            return;
        }
        if (m_dragKind == DragKind::PianoKey) {
            const int note = hitTestPianoNote(ev.pos, m);
            if (note != m_pressedKeyboardNote) {
                if (m_pressedKeyboardNote >= 0) m_ctrl.stopNote(m_pressedKeyboardNote);
                m_pressedKeyboardNote = note;
                if (note >= 0) m_ctrl.playNote(note, 100);
                markVisualDirty();
            }
            ev.consume();
            return;
        }

        if (auto* comp = pm->getUiComponent(m_dragCompId)) {
            if (m_dragKind == DragKind::ControlValue && live) {
                if (comp->type == "UiKnob" || comp->type == "UiSlider") {
                    const auto* ctrl = static_cast<const UiControlBase*>(comp);
                    const double dx = static_cast<double>(ev.pos.x - m_dragStartScreen.x);
                    const double dy = static_cast<double>(ev.pos.y - m_dragStartScreen.y);
                    const double sens = std::max(10.0, ctrl->mouseDragSensitivity) * m.scale;
                    double fracDelta = 0.0;
                    if (ctrl->usesBothDragAxes()) {
                        fracDelta = (dx - dy) / sens;
                    } else if (ctrl->usesHorizontalDrag()) {
                        fracDelta = dx / sens;
                    } else {
                        fracDelta = -dy / sens;
                    }
                    const double span = ctrl->maxValue - ctrl->minValue;
                    const double rawVal = m_startVal + fracDelta * span;
                    const bool shiftHeld = guik::hasMod(ev.mods, guik::KeyMod::Shift);
                    live->setControlValue(comp->id, LivePreviewEngine::applyControlSnap(rawVal, *ctrl, shiftHeld));
                }
            } else if (m_dragKind == DragKind::XyPad && live) {
                const guik::RectF r = componentScreenRect(*comp, m);
                const double nx = (static_cast<double>(ev.pos.x) - r.x) / std::max(1.0f, r.w);
                const double ny = 1.0 - (static_cast<double>(ev.pos.y) - r.y) / std::max(1.0f, r.h);
                live->setXyPadValue(comp->id, nx, ny);
            } else if (!m_liveMode && m_dragKind == DragKind::MoveComp) {
                double nx = m_startX + (surfPt.x - m_dragStartLogical.x);
                double ny = m_startY + (surfPt.y - m_dragStartLogical.y);
                if (m_snapToGrid) {
                    nx = std::round(nx / 4.0) * 4.0;
                    ny = std::round(ny / 4.0) * 4.0;
                }
                if (comp->x != nx || comp->y != ny) {
                    const Point2D oldPos{comp->x, comp->y};
                    comp->setPosition(nx, ny);
                    pm->getUndoStack()->push(
                        std::make_unique<MoveUiComponentCommand>(pm, comp->id, oldPos, Point2D{comp->x, comp->y}));
                    pm->setUiComponentModified(comp->id, "position");
                }
            } else if (!m_liveMode && m_dragKind == DragKind::ResizeBR) {
                double nw = std::max(12.0, m_startW + (surfPt.x - m_dragStartLogical.x));
                double nh = std::max(12.0, m_startH + (surfPt.y - m_dragStartLogical.y));
                if (m_snapToGrid) {
                    nw = std::max(12.0, std::round(nw / 4.0) * 4.0);
                    nh = std::max(12.0, std::round(nh / 4.0) * 4.0);
                }
                if (comp->width != nw || comp->height != nh) {
                    const double ox = comp->x, oy = comp->y, ow = comp->width, oh = comp->height;
                    comp->setFrame(comp->x, comp->y, nw, nh);
                    pm->getUndoStack()->push(std::make_unique<ResizeUiComponentCommand>(
                        pm, comp->id, ox, oy, ow, oh, comp->x, comp->y, comp->width, comp->height));
                    pm->setUiComponentModified(comp->id, "size");
                }
            }
            markVisualDirty();
        }
        ev.consume();
        return;
    }

    if (ev.kind == guik::PointerEventKind::Down &&
        (ev.button == guik::PointerButton::Middle ||
         (ev.button == guik::PointerButton::Left &&
          (m_spaceHeld || guik::hasMod(ev.mods, guik::KeyMod::Alt))))) {
        Control::onPointerEvent(ev);
        m_dragKind = DragKind::PanCanvas;
        m_dragStartScreen = ev.pos;
        m_panStart = {m_panX, m_panY};
        markVisualDirty();
        ev.consume();
        return;
    }

    if (ev.kind == guik::PointerEventKind::Down && ev.button == guik::PointerButton::Left) {
        Control::onPointerEvent(ev);

        if (m_liveMode) {
            // 1. Open popup dropdown intercepts clicks first
            if (!m_openMenuId.isNull()) {
                if (const auto* menuComp = pm->getUiComponent(m_openMenuId);
                    menuComp && menuComp->type == "UiMenu") {
                    const auto* menu = static_cast<const UiMenu*>(menuComp);
                    const guik::RectF mr = componentScreenRect(*menu, m);
                    const guik::RectF pr = menuPopupRect(*menu, mr, m);
                    if (pr.contains(ev.pos) && !menu->optionItems.empty()) {
                        const float itemH = pr.h / static_cast<float>(menu->optionItems.size());
                        const int optZero = std::clamp(static_cast<int>((ev.pos.y - pr.y) / itemH), 0,
                                                       static_cast<int>(menu->optionItems.size()) - 1);
                        if (live) live->selectMenuOption(menu->id, optZero + 1);
                        m_openMenuId = {};
                        m_openMenuHoverIdx = -1;
                        markVisualDirty();
                        ev.consume();
                        return;
                    }
                }
                m_openMenuId = {};
                m_openMenuHoverIdx = -1;
                markVisualDirty();
            }

            // 2. DS Top Bar interactive regions
            if (m.topBarRect.contains(ev.pos)) {
                const float xNorm = (ev.pos.x - m.topBarRect.x) / std::max(1.0f, m.topBarRect.w);
                if (xNorm >= 0.258f && xNorm <= 0.659f) {
                    auto* presetMgr = pm->getPresetManager();
                    if (presetMgr && presetMgr->getPresetCount() > 1) {
                        const int count = presetMgr->getPresetCount();
                        const int cur = presetMgr->getActivePresetIndex();
                        if (xNorm < 0.30f) {
                            presetMgr->switchPreset((cur - 1 + count) % count);
                        } else if (xNorm > 0.61f) {
                            presetMgr->switchPreset((cur + 1) % count);
                        }
                        markVisualDirty();
                    }
                    ev.consume();
                    return;
                }
                if (xNorm >= 0.659f && xNorm < 0.757f && live) {
                    if (ev.click_count >= 2) {
                        live->setLiveMasterVolumeDb(0.0);
                    } else {
                        m_dragKind = DragKind::TopVolume;
                        m_dragStartScreen = ev.pos;
                        m_startVal = live->liveMasterVolumeDb();
                    }
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                if (xNorm >= 0.778f && xNorm < 0.876f && live) {
                    if (ev.click_count >= 2) {
                        live->setLiveGlobalTuning(0.0);
                    } else {
                        m_dragKind = DragKind::TopTuning;
                        m_dragStartScreen = ev.pos;
                        m_startVal = live->effectiveGlobalTuning();
                    }
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                ev.consume();
                return;
            }

            // 3. Bottom Keyboard & Pitch/Mod wheels
            if (m.keyboardRect.contains(ev.pos)) {
                const auto L = computeKeyboardLayout(m.keyboardRect, m.scale, m_kbBaseMidiNote);
                if (L.pitchWheel.contains(ev.pos) && live) {
                    m_dragKind = DragKind::PitchWheel;
                    const double center = L.pitchWheel.center().y;
                    const double half = std::max(8.0f, L.pitchWheel.h * 0.44f);
                    live->setPitchBend(-(static_cast<double>(ev.pos.y) - center) / half);
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                if (L.modWheel.contains(ev.pos) && live) {
                    m_dragKind = DragKind::ModWheel;
                    const double norm = 1.0 - (static_cast<double>(ev.pos.y) - L.modWheel.y) / std::max(8.0f, L.modWheel.h);
                    live->setModWheel(norm);
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                if (L.octDown.contains(ev.pos)) {
                    m_kbBaseMidiNote = std::max(0, m_kbBaseMidiNote - 12);
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                if (L.octUp.contains(ev.pos)) {
                    m_kbBaseMidiNote = std::min(48, m_kbBaseMidiNote + 12);
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                const int note = hitTestPianoNote(ev.pos, m);
                if (note >= 0) {
                    m_dragKind = DragKind::PianoKey;
                    m_pressedKeyboardNote = note;
                    m_ctrl.playNote(note, 100);
                    markVisualDirty();
                    ev.consume();
                    return;
                }
            }
        }

        // 4. Components on <tab> surface (topmost-first by reverse z-order)
        const auto comps = sortedComponents(pm);
        UiComponent* hitComp = nullptr;
        for (int i = static_cast<int>(comps.size()) - 1; i >= 0; --i) {
            const UiComponent* c = comps[static_cast<size_t>(i)];
            if (!c) continue;
            if (m_liveMode && live && (!live->isUiVisible(*c) || !live->isUiEnabled(*c))) continue;
            if (componentScreenRect(*c, m).contains(ev.pos)) {
                hitComp = pm->getUiComponent(c->id);
                break;
            }
        }

        if (!m_liveMode) {
            if (hitComp) {
                m_selection.selectUiComponent(hitComp->id);
                const guik::RectF screenR = componentScreenRect(*hitComp, m);
                m_dragCompId = hitComp->id;
                m_dragStartLogical = surfPt;
                m_startX = hitComp->x;
                m_startY = hitComp->y;
                m_startW = hitComp->width;
                m_startH = hitComp->height;
                m_dragKind = hitResizeBR(screenR, ev.pos) ? DragKind::ResizeBR : DragKind::MoveComp;
            } else {
                m_selection.selectUiComponent({});
                if (!m.frameRect.contains(ev.pos)) {
                    m_dragKind = DragKind::PanCanvas;
                    m_dragStartScreen = ev.pos;
                    m_panStart = {m_panX, m_panY};
                }
            }
            markVisualDirty();
            ev.consume();
            return;
        }

        // Live Mode component activation
        if (hitComp && live) {
            m_dragCompId = hitComp->id;
            m_dragStartScreen = ev.pos;

            if (hitComp->type == "UiKnob" || hitComp->type == "UiSlider") {
                const auto* ctrl = static_cast<const UiControlBase*>(hitComp);
                if (ev.click_count >= 2) {
                    const double defVal = ctrl->hasDefaultValue ? ctrl->defaultValue : ctrl->currentValue;
                    live->setControlValue(hitComp->id, defVal);
                    m_dragKind = DragKind::None;
                } else {
                    m_startVal = live->controlValue(*ctrl);
                    m_dragKind = DragKind::ControlValue;
                }
            } else if (hitComp->type == "UiButton") {
                m_pressedCompId = hitComp->id;
            } else if (hitComp->type == "UiMenu") {
                const auto* menu = static_cast<const UiMenu*>(hitComp);
                if (!menu->optionItems.empty()) {
                    m_openMenuId = hitComp->id;
                    m_openMenuHoverIdx = std::clamp(live->menuSelectedIndex(*menu) - 1, 0,
                                                    static_cast<int>(menu->optionItems.size()) - 1);
                }
            } else if (hitComp->type == "UiXYPad") {
                const guik::RectF r = componentScreenRect(*hitComp, m);
                const double nx = (static_cast<double>(ev.pos.x) - r.x) / std::max(1.0f, r.w);
                const double ny = 1.0 - (static_cast<double>(ev.pos.y) - r.y) / std::max(1.0f, r.h);
                live->setXyPadValue(hitComp->id, nx, ny);
                m_dragKind = DragKind::XyPad;
            }
            markVisualDirty();
            ev.consume();
        } else if (!m.frameRect.contains(ev.pos)) {
            m_dragKind = DragKind::PanCanvas;
            m_dragStartScreen = ev.pos;
            m_panStart = {m_panX, m_panY};
            markVisualDirty();
            ev.consume();
        }
        return;
    }

    if (ev.kind == guik::PointerEventKind::Up &&
        (ev.button == guik::PointerButton::Left || ev.button == guik::PointerButton::Middle)) {
        if (ev.button == guik::PointerButton::Left) {
            Control::onPointerEvent(ev);
        }
        if (m_liveMode) {
            if (!m_pressedCompId.isNull()) {
                if (const auto* comp = pm->getUiComponent(m_pressedCompId);
                    comp && comp->type == "UiButton" && live) {
                    if (componentScreenRect(*comp, m).contains(ev.pos)) {
                        live->triggerButton(comp->id);
                    }
                }
                m_pressedCompId = {};
            }
            if (m_dragKind == DragKind::PitchWheel && live) {
                live->setPitchBend(0.0); // Authentic DS spring return to center
            }
            if (m_dragKind == DragKind::PianoKey) {
                releaseHeldPianoNote();
            }
        }
        if (m_dragKind != DragKind::None) {
            m_dragKind = DragKind::None;
            markVisualDirty();
            ev.consume();
        }
    }
}

void DsNativeCanvas::onWheelEvent(guik::WheelEvent& ev) {
    if (m_liveMode) {
        auto* pm = m_ctrl.getProjectManager();
        auto* live = m_ctrl.livePreviewEngine();
        if (pm && live) {
            const auto m = computeMetrics();
            const auto comps = sortedComponents(pm);
            for (int i = static_cast<int>(comps.size()) - 1; i >= 0; --i) {
                const UiComponent* c = comps[static_cast<size_t>(i)];
                if (!c || !live->isUiVisible(*c) || !live->isUiEnabled(*c)) continue;
                if ((c->type == "UiKnob" || c->type == "UiSlider") && componentScreenRect(*c, m).contains(ev.pos)) {
                    const auto* ctrl = static_cast<const UiControlBase*>(c);
                    const double cur = live->controlValue(*ctrl);
                    const double span = ctrl->maxValue - ctrl->minValue;
                    const double step = (ctrl->valueType == "integer" || ctrl->snapMode == "whole_numbers")
                        ? (ev.scroll_delta.y >= 0.0f ? 1.0 : -1.0)
                        : (ev.scroll_delta.y * 0.05 * span);
                    const bool shiftHeld = guik::hasMod(ev.mods, guik::KeyMod::Shift);
                    live->setControlValue(c->id, LivePreviewEngine::applyControlSnap(cur + step, *ctrl, shiftHeld));
                    markVisualDirty();
                    ev.consume();
                    return;
                }
            }
        }
    }

    if (guik::hasMod(ev.mods, guik::KeyMod::Ctrl)) {
        if (std::abs(ev.scroll_delta.y) > 0.001f) {
            zoomAroundPoint(ev.pos, m_zoom + ev.scroll_delta.y * 0.12f);
            ev.consume();
        }
        return;
    }

    const auto m = computeMetrics();
    const auto r = bounds();
    const bool overX = m.frameRect.w > r.w - 8.0f;
    const bool overY = m.frameRect.h > r.h - 8.0f;

    if (std::abs(ev.scroll_delta.x) > 0.001f) {
        panBy(-ev.scroll_delta.x * 38.0f, 0.0f);
        ev.consume();
        return;
    }

    if (std::abs(ev.scroll_delta.y) > 0.001f) {
        if (guik::hasMod(ev.mods, guik::KeyMod::Shift)) {
            panBy(ev.scroll_delta.y * 38.0f, 0.0f);
        } else if (overY) {
            panBy(0.0f, ev.scroll_delta.y * 38.0f);
        } else if (overX) {
            panBy(ev.scroll_delta.y * 38.0f, 0.0f);
        } else {
            zoomAroundPoint(ev.pos, m_zoom + ev.scroll_delta.y * 0.10f);
        }
        ev.consume();
    }
}

void DsNativeCanvas::onKeyEvent(guik::KeyEvent& ev) {
    if (ev.scancode == SDL_SCANCODE_SPACE || ev.keycode == 32) {
        m_spaceHeld = ev.pressed;
        ev.consume();
        return;
    }
    if (!ev.pressed || m_liveMode) return;
    if (ev.keycode == 127 || ev.keycode == 8) {
        const auto selId = m_selection.selectedUiComponentId();
        if (!selId.isNull()) {
            auto* pm = m_ctrl.getProjectManager();
            if (pm && pm->getUiComponent(selId)) {
                pm->getUndoStack()->push(std::make_unique<RemoveUiComponentCommand>(pm, selId));
                m_selection.selectUiComponent({});
                markVisualDirty();
                ev.consume();
            }
        }
    }
}

void DsNativeCanvas::renderDecentSamplerTopBar(guik::DrawList& dl,
                                               const guik::RectF& topBar,
                                               float scale,
                                               const std::string& presetTitle,
                                               double globalVolDb,
                                               const guik::ThemeTokens& /*theme*/,
                                               double tuningSt,
                                               bool hasMultiplePresets) {
    // Semi-transparent dark player chrome matching Decent Sampler 1.47.1
    dl.drawRoundedRect(topBar, 0.0f, guik::Color::fromRgba8(10, 12, 16, 178));
    dl.drawLine({topBar.x, topBar.bottom()}, {topBar.right(), topBar.bottom()},
                std::max(1.0f, 1.0f * scale), guik::Color::white(0.18f));

    const float xDs     = topBar.x + topBar.w * (50.0f / 812.0f);
    const float xBrowse = topBar.x + topBar.w * (210.0f / 812.0f);
    const float xVol    = topBar.x + topBar.w * (535.0f / 812.0f);
    const float xGripL  = topBar.x + topBar.w * (615.0f / 812.0f);
    const float xGripR  = topBar.x + topBar.w * (632.0f / 812.0f);
    const float xTune   = topBar.x + topBar.w * (712.0f / 812.0f);

    const guik::Color sepCol = guik::Color::white(0.16f);
    const float divW = std::max(1.0f, 1.0f * scale);
    dl.drawLine({xDs, topBar.y + 6.0f * scale}, {xDs, topBar.bottom() - 6.0f * scale}, divW, sepCol);
    dl.drawLine({xBrowse, topBar.y + 6.0f * scale}, {xBrowse, topBar.bottom() - 6.0f * scale}, divW, sepCol);
    dl.drawLine({xVol, topBar.y + 6.0f * scale}, {xVol, topBar.bottom() - 6.0f * scale}, divW, sepCol);
    dl.drawLine({xTune, topBar.y + 6.0f * scale}, {xTune, topBar.bottom() - 6.0f * scale}, divW, sepCol);

    const guik::Color txtHi = guik::Color::fromRgba8(242, 244, 248, 245);
    const guik::Color txtMuted = guik::Color::fromRgba8(190, 196, 206, 210);

    // dS monogram
    dl.drawText({topBar.x + 8.0f * scale, topBar.y + 4.0f * scale, 22.0f * scale, topBar.h - 14.0f * scale},
                "d", txtHi, 22.0f * scale, guik::FontFamilyKind::UiSans, 400,
                guik::TextAlignH::Right, guik::TextAlignV::Middle);
    dl.drawText({topBar.x + 25.0f * scale, topBar.y + 16.0f * scale, 18.0f * scale, topBar.h - 18.0f * scale},
                "S", txtHi, 14.0f * scale, guik::FontFamilyKind::UiSans, 500,
                guik::TextAlignH::Left, guik::TextAlignV::Middle);

    // BROWSE
    dl.drawText({xDs, topBar.y, xBrowse - xDs, topBar.h}, "BROWSE", txtHi, 12.5f * scale,
                guik::FontFamilyKind::UiSans, 700, guik::TextAlignH::Center, guik::TextAlignV::Middle);

    // Preset center selector: [ < ]  ☆  PresetName  [ > ]
    const guik::RectF presetBox{xBrowse + 14.0f * scale, topBar.y, xVol - xBrowse - 28.0f * scale, topBar.h};
    if (hasMultiplePresets) {
        drawChevronArrow(dl, {presetBox.x + 8.0f * scale, topBar.center().y}, 8.0f * scale, -1, 1.3f * scale, txtMuted);
        drawChevronArrow(dl, {presetBox.right() - 8.0f * scale, topBar.center().y}, 8.0f * scale, +1, 1.3f * scale, txtMuted);
    }
    const std::string title = presetTitle.empty() ? "Untitled" : presetTitle;
    drawVectorStar(dl, {presetBox.x + 56.0f * scale, topBar.center().y}, 6.2f * scale,
                   std::max(1.0f, 1.1f * scale), txtMuted);
    dl.drawText({presetBox.x + 74.0f * scale, topBar.y, std::max(40.0f, presetBox.w - 92.0f * scale), topBar.h},
                title, txtHi, 12.5f * scale,
                guik::FontFamilyKind::UiSans, 500, guik::TextAlignH::Center, guik::TextAlignV::Middle);

    // VOLUME
    const float halfH = topBar.h * 0.5f;
    dl.drawText({xVol + 4.0f * scale, topBar.y + 7.0f * scale, xGripL - xVol - 8.0f * scale, halfH - 5.0f * scale},
                "VOLUME", txtHi, 9.5f * scale, guik::FontFamilyKind::UiSans, 700,
                guik::TextAlignH::Center, guik::TextAlignV::Middle);
    dl.drawText({xVol + 4.0f * scale, topBar.y + halfH - 2.0f * scale, xGripL - xVol - 8.0f * scale, halfH - 4.0f * scale},
                ds::formatDouble(globalVolDb, 2) + " dB", txtMuted, 11.0f * scale,
                guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Middle);

    // Center meter / handle glyph between VOLUME and TUNE
    const guik::RectF gripRect{xGripL, topBar.y + 8.0f * scale, xGripR - xGripL, topBar.h - 16.0f * scale};
    dl.drawRoundedRect(gripRect, 1.0f, guik::Color::fromRgba8(18, 20, 24, 210), sepCol, 0.8f);
    const float barW = std::max(2.0f, (gripRect.w - 6.0f * scale) * 0.45f);
    dl.drawRoundedRect({gripRect.x + 2.0f * scale, gripRect.y + 3.0f * scale, barW, gripRect.h - 6.0f * scale},
                       0.5f, guik::Color::fromRgba8(170, 175, 185, 220));
    dl.drawRoundedRect({gripRect.right() - 2.0f * scale - barW, gripRect.y + 3.0f * scale, barW, gripRect.h - 6.0f * scale},
                       0.5f, guik::Color::fromRgba8(170, 175, 185, 220));

    // TUNE
    dl.drawText({xGripR + 4.0f * scale, topBar.y + 7.0f * scale, xTune - xGripR - 8.0f * scale, halfH - 5.0f * scale},
                "TUNE", txtHi, 9.5f * scale, guik::FontFamilyKind::UiSans, 700,
                guik::TextAlignH::Center, guik::TextAlignV::Middle);
    dl.drawText({xGripR + 4.0f * scale, topBar.y + halfH - 2.0f * scale, xTune - xGripR - 8.0f * scale, halfH - 4.0f * scale},
                ds::formatDouble(tuningSt, 2) + " st", txtMuted, 11.0f * scale,
                guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Middle);

    // FILE...
    dl.drawText({xTune, topBar.y, topBar.right() - xTune, topBar.h}, "FILE...", txtHi, 12.5f * scale,
                guik::FontFamilyKind::UiSans, 700, guik::TextAlignH::Center, guik::TextAlignV::Middle);
}

void DsNativeCanvas::renderDecentSamplerKeyboard(guik::DrawList& dl,
                                                 const guik::RectF& kbRect,
                                                 float scale,
                                                 const std::vector<KeyboardColor>& keyColors,
                                                 const guik::ThemeTokens& theme,
                                                 int baseMidiNote,
                                                 double pitchBend,
                                                 double modWheel,
                                                 const guik::AtomicNoteActivity* noteActivity,
                                                 int pressedMouseNote) {
    const auto L = computeKeyboardLayout(kbRect, scale, baseMidiNote);

    // Semi-transparent chrome behind left pitch/mod wheels + scroll arrows (white keys draw cleanly over canvas bg)
    const guik::Color sideChrome = guik::Color::fromRgba8(14, 16, 20, 165);
    dl.drawRoundedRect({kbRect.x, kbRect.y, L.keysArea.x - kbRect.x, kbRect.h}, 0.0f, sideChrome);
    dl.drawRoundedRect({L.keysArea.right(), kbRect.y, kbRect.right() - L.keysArea.right(), kbRect.h}, 0.0f, sideChrome);

    // 1. Pitch Bend Wheel (centered horizontally line, spring-returns to 0)
    const guik::Color wheelFill = guik::Color::fromRgba8(217, 217, 217, 232);
    const guik::Color wheelBorder = guik::Color::fromRgba8(130, 130, 130, 235);
    const guik::Color wheelLine = guik::Color::fromRgba8(48, 52, 60, 240);
    dl.drawRoundedRect(L.pitchWheel, 0.5f, wheelFill, wheelBorder, std::max(0.8f, 1.0f * scale));
    const float pbY = L.pitchWheel.center().y - static_cast<float>(std::clamp(pitchBend, -1.0, 1.0)) * (L.pitchWheel.h * 0.44f);
    dl.drawLine({L.pitchWheel.x + 2.0f * scale, pbY}, {L.pitchWheel.right() - 2.0f * scale, pbY},
                std::max(1.2f, 1.4f * scale), wheelLine);

    // 2. Mod Wheel (0 at bottom .. 1 at top)
    dl.drawRoundedRect(L.modWheel, 0.5f, wheelFill, wheelBorder, std::max(0.8f, 1.0f * scale));
    const float mwY = L.modWheel.y + L.modWheel.h * (1.0f - static_cast<float>(std::clamp(modWheel, 0.0, 1.0)) * 0.92f - 0.04f);
    dl.drawLine({L.modWheel.x + 2.0f * scale, mwY}, {L.modWheel.right() - 2.0f * scale, mwY},
                std::max(1.2f, 1.4f * scale), wheelLine);

    // 3. Solid filled octave shift triangles (< and >)
    const guik::Color arrowCol = guik::Color::fromRgba8(168, 173, 182, 235);
    drawFilledTriangle(dl, L.octDown.center(), 5.5f * scale, 9.5f * scale, -1, arrowCol);
    drawFilledTriangle(dl, L.octUp.center(), 5.5f * scale, 9.5f * scale, +1, arrowCol);

    auto lookupNoteColor = [&](int note) -> std::optional<guik::Color> {
        for (auto it = keyColors.rbegin(); it != keyColors.rend(); ++it) {
            if (note >= it->loNote && note <= it->hiNote) {
                return parseDsColor(it->color, guik::Color::fromRgba8(44, 94, 138, 255));
            }
        }
        return std::nullopt;
    };

    auto isActiveNote = [&](int n) -> bool {
        if (n == pressedMouseNote) return true;
        return noteActivity && n >= 0 && n < 128 && noteActivity->isNoteActive(static_cast<uint8_t>(n));
    };

    const guik::Color whiteBase = guik::Color::fromRgba8(252, 252, 253, 240);
    const guik::Color blackBase = guik::Color::fromRgba8(116, 120, 126, 240);
    const guik::Color blackLip  = guik::Color::fromRgba8(44, 46, 50, 248);
    const guik::Color keySeam   = guik::Color::fromRgba8(48, 52, 58, 215);
    const guik::Color octText   = guik::Color::fromRgba8(22, 24, 28, 235);

    // 4. White keys + C-octave labels
    int wi = 0;
    for (int n = L.loNote; n <= L.hiNote; ++n) {
        if (isBlackKeyNote(n)) continue;
        const guik::RectF kr{L.keysArea.x + static_cast<float>(wi) * L.whiteW, L.keysArea.y, L.whiteW, L.keysArea.h};
        guik::Color fill = whiteBase;
        if (isActiveNote(n)) {
            fill = lerpColorSrgb(whiteBase, theme.color.accent.primary, 0.78f);
        } else if (const auto tint = lookupNoteColor(n)) {
            const float blend = std::clamp(tint->a * 0.72f, 0.25f, 0.78f);
            fill = lerpColorSrgb(whiteBase, *tint, blend).withAlpha(whiteBase.a);
        }
        dl.drawRoundedRect(kr, {0.0f, 0.0f, 1.5f * scale, 1.5f * scale}, fill, keySeam, std::max(0.5f, 0.8f * scale));

        if (((n % 12) + 12) % 12 == 0) {
            dl.drawText({kr.x + 1.5f * scale, kr.bottom() - 14.0f * scale, std::max(L.whiteW, 24.0f * scale), 13.0f * scale},
                        midiOctaveName(n), octText, 8.5f * scale, guik::FontFamilyKind::UiSans, 500,
                        guik::TextAlignH::Left, guik::TextAlignV::Bottom);
        }
        ++wi;
    }

    // Subtle top recess drop-shadow along keys
    dl.drawRoundedRect({L.keysArea.x, L.keysArea.y, L.keysArea.w, 2.5f * scale}, 0.0f, guik::Color::black(0.28f));

    // 5. Black keys over seams with two-tone bottom bevel
    wi = 0;
    const float bw = L.whiteW * 0.62f;
    const float bh = L.keysArea.h * 0.60f;
    const float lipH = bh * 0.18f;
    for (int n = L.loNote; n <= L.hiNote; ++n) {
        if (!isBlackKeyNote(n)) {
            ++wi;
            continue;
        }
        const float bx = L.keysArea.x + static_cast<float>(wi) * L.whiteW - bw * 0.5f;
        const guik::RectF kr{bx, L.keysArea.y, bw, bh};
        guik::Color topFill = blackBase;
        guik::Color botFill = blackLip;
        if (isActiveNote(n)) {
            topFill = lerpColorSrgb(blackBase, theme.color.accent.primary, 0.85f);
            botFill = lerpColorSrgb(blackLip, theme.color.accent.primary, 0.55f);
        } else if (const auto tint = lookupNoteColor(n)) {
            const float blend = std::clamp(tint->a * 0.45f, 0.10f, 0.50f);
            topFill = lerpColorSrgb(blackBase, *tint, blend).withAlpha(blackBase.a);
            botFill = lerpColorSrgb(blackLip, *tint, blend * 0.7f).withAlpha(blackLip.a);
        }
        dl.drawRoundedRect(kr, {0.0f, 0.0f, 1.5f * scale, 1.5f * scale}, topFill, guik::Color::black(0.85f), 0.6f);
        dl.drawRoundedRect({kr.x + 0.5f, kr.bottom() - lipH, std::max(1.0f, kr.w - 1.0f), lipH},
                           {0.0f, 0.0f, 1.2f * scale, 1.2f * scale}, botFill);
    }
}

void DsNativeCanvas::renderComponentVisual(
    guik::DrawList& dl,
    const UiComponent& comp,
    const guik::RectF& screenR,
    float scale,
    const guik::ThemeTokens& theme,
    bool isSelected,
    bool editMode,
    const std::function<const CachedTexture*(const std::string&)>& texLookup,
    const LivePreviewEngine* live,
    double animTimeSec,
    const guik::ScopeFrame<>* scopeFrame,
    bool isHovered,
    bool isPressed,
    const std::function<const CachedTexture*(const std::string&, float, guik::Color, const std::string&)>&
        rotatedLabelLookup) {
    const bool visibleNow = editMode || !live || live->isUiVisible(comp);
    if (!visibleNow) return;

    const bool enabledNow = !live || live->isUiEnabled(comp);
    const float visAlphaMul = (!comp.visible && editMode) ? 0.42f : (enabledNow ? 1.0f : 0.5f);

    if (comp.type == "UiShape") {
        const auto& sh = static_cast<const UiShape&>(comp);
        const guik::Color fill = parseDsColor(sh.fillColorHex, guik::Color::fromRgba8(128, 128, 128, 255));
        const guik::Color stroke = parseDsColor(sh.strokeColorHex, guik::Color::transparent());
        dl.drawRoundedRect(screenR, 0.0f, fill.withAlpha(fill.a * visAlphaMul),
                           stroke.withAlpha(stroke.a * visAlphaMul),
                           static_cast<float>(sh.strokeWidth) * scale);
    } else if (comp.type == "UiLine") {
        const auto& ln = static_cast<const UiLine&>(comp);
        // Compute screen endpoints cleanly relative to screenR's origin = (min(x1,x2), min(y1,y2))
        const float originX = static_cast<float>(std::min(ln.x1, ln.x2));
        const float originY = static_cast<float>(std::min(ln.y1, ln.y2));
        const guik::Vec2F p0{screenR.x + static_cast<float>(ln.x1 - originX) * scale,
                             screenR.y + static_cast<float>(ln.y1 - originY) * scale};
        const guik::Vec2F p1{screenR.x + static_cast<float>(ln.x2 - originX) * scale,
                             screenR.y + static_cast<float>(ln.y2 - originY) * scale};
        const guik::Color c = parseDsColor(ln.color, guik::Color::white());
        dl.drawLine(p0, p1, std::max(1.0f, static_cast<float>(ln.thickness) * scale),
                    c.withAlpha(c.a * visAlphaMul));
    } else if (comp.type == "UiImage") {
        const auto& img = static_cast<const UiImage&>(comp);
        const float imgAlpha = static_cast<float>(std::clamp(img.opacity, 0.0, 1.0)) * visAlphaMul;
        const CachedTexture* tex = texLookup ? texLookup(img.imagePath) : nullptr;
        if (tex && tex->handle != 0) {
            guik::RectF dst = screenR;
            if (ds::toLowerAscii(img.aspectRatioMode) != "stretch" && tex->width > 0 && tex->height > 0) {
                const float imgRatio = static_cast<float>(tex->width) / static_cast<float>(tex->height);
                const float boxRatio = screenR.w / std::max(1.0f, screenR.h);
                if (imgRatio > boxRatio) {
                    const float h = screenR.w / imgRatio;
                    dst = {screenR.x, screenR.y + (screenR.h - h) * 0.5f, screenR.w, h};
                } else {
                    const float w = screenR.h * imgRatio;
                    dst = {screenR.x + (screenR.w - w) * 0.5f, screenR.y, w, screenR.h};
                }
            }
            dl.drawImage(dst, tex->handle, 0.0f, {0.0f, 0.0f, 1.0f, 1.0f}, guik::Color::white(imgAlpha));
        } else {
            dl.drawRoundedRect(screenR, 2.0f, guik::Color::fromRgba8(36, 40, 48, 220),
                               theme.color.border.subtle, 1.0f);
            dl.drawText(screenR, "[Image]", theme.color.text.muted, 10.5f * scale,
                        guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Middle);
        }
    } else if (comp.type == "UiMultiFrameImage") {
        const auto& mf = static_cast<const UiMultiFrameImage&>(comp);
        const float imgAlpha = static_cast<float>(std::clamp(mf.opacity, 0.0, 1.0)) * visAlphaMul;
        const CachedTexture* tex = texLookup ? texLookup(mf.imagePath) : nullptr;
        if (tex && tex->handle != 0) {
            const int n = std::max(1, mf.numFrames);
            const int frame = computeMultiFrameIndex(mf, animTimeSec, !editMode);
            const bool horiz = ds::toLowerAscii(mf.orientation) == "horizontal";
            const guik::RectF uv = horiz
                ? guik::RectF{static_cast<float>(frame) / static_cast<float>(n), 0.0f, 1.0f / static_cast<float>(n), 1.0f}
                : guik::RectF{0.0f, static_cast<float>(frame) / static_cast<float>(n), 1.0f, 1.0f / static_cast<float>(n)};
            dl.drawImage(screenR, tex->handle, 0.0f, uv, guik::Color::white(imgAlpha));
        } else {
            dl.drawRoundedRect(screenR, 2.0f, guik::Color::fromRgba8(36, 40, 48, 220),
                               theme.color.border.subtle, 1.0f);
            dl.drawText(screenR, "[Anim]", theme.color.text.muted, 10.5f * scale,
                        guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Middle);
        }
    } else if (comp.type == "UiLabel") {
        const auto& lbl = static_cast<const UiLabel&>(comp);
        const std::string displayText = live ? live->uiLabelText(lbl) : lbl.text;
        const guik::Color col = parseDsColor(lbl.colorHex, guik::Color::white());
        const guik::Color cFinal = col.withAlpha(col.a * visAlphaMul);
        const std::string ori = ds::toLowerAscii(ds::trim(lbl.orientation));

        if ((ori == "vertical_up" || ori == "vertical_down") && rotatedLabelLookup) {
            if (const auto* rtex = rotatedLabelLookup(displayText, static_cast<float>(lbl.fontSize) * scale, cFinal, ori)) {
                const float tw = static_cast<float>(rtex->width);
                const float th = static_cast<float>(rtex->height);
                const auto ah = parseHAlign(lbl.hAlign);
                const auto av = parseVAlign(lbl.vAlign);
                float dx = screenR.center().x - tw * 0.5f;
                if (ah == guik::TextAlignH::Left) dx = screenR.x;
                else if (ah == guik::TextAlignH::Right) dx = screenR.right() - tw;
                float dy = screenR.center().y - th * 0.5f;
                if (av == guik::TextAlignV::Top) dy = screenR.y;
                else if (av == guik::TextAlignV::Bottom) dy = screenR.bottom() - th;
                dl.drawImage({dx, dy, tw, th}, rtex->handle);
            }
        } else {
            drawOutlinedText(dl, screenR, displayText, cFinal,
                             static_cast<float>(lbl.fontSize) * scale, 500,
                             parseHAlign(lbl.hAlign), parseVAlign(lbl.vAlign));
        }
    } else if (comp.type == "UiKnob" || comp.type == "UiSlider") {
        const auto& ctrl = static_cast<const UiControlBase&>(comp);
        const double val = live ? live->controlValue(ctrl) : ctrl.currentValue;
        const double span = std::max(1e-9, ctrl.maxValue - ctrl.minValue);
        const float norm = static_cast<float>(std::clamp((val - ctrl.minValue) / span, 0.0, 1.0));

        const guik::Color txtCol = parseDsColor(ctrl.textColorHex, guik::Color::white()).withAlpha(visAlphaMul);
        const guik::Color fgCol = parseDsColor(ctrl.trackForegroundColorHex, theme.color.accent.primary);
        const guik::Color bgCol = parseDsColor(ctrl.trackBackgroundColorHex, guik::Color::fromRgba8(58, 63, 75, 255));
        const guik::Color fgF = fgCol.withAlpha(fgCol.a * visAlphaMul);
        const guik::Color bgF = bgCol.withAlpha(bgCol.a * visAlphaMul);

        const CachedTexture* stripTex = (!ctrl.filmstripPath.empty() && texLookup)
            ? texLookup(ctrl.filmstripPath)
            : nullptr;

        if (stripTex && stripTex->handle != 0) {
            const int n = std::max(1, ctrl.frameCount);
            const int idx = std::clamp(static_cast<int>(std::llround(norm * static_cast<float>(n - 1))), 0, n - 1);
            const guik::RectF uv = ctrl.filmstripHorizontal
                ? guik::RectF{static_cast<float>(idx) / static_cast<float>(n), 0.0f, 1.0f / static_cast<float>(n), 1.0f}
                : guik::RectF{0.0f, static_cast<float>(idx) / static_cast<float>(n), 1.0f, 1.0f / static_cast<float>(n)};
            dl.drawImage(screenR, stripTex->handle, 0.0f, uv, guik::Color::white(visAlphaMul));
        } else if (ctrl.isVerticalLinearStyle()) {
            const bool hasTextLabel = ctrl.showLabel && !ctrl.name.empty();
            const float labelH = hasTextLabel
                ? std::clamp(static_cast<float>(ctrl.textSize) * scale * 1.15f, 10.0f * scale, screenR.h * 0.25f)
                : 0.0f;
            if (labelH > 0.0f) {
                dl.drawText({screenR.x - 16.0f * scale, screenR.y, screenR.w + 32.0f * scale, labelH},
                            ctrl.name, txtCol, static_cast<float>(ctrl.textSize) * scale * 0.85f,
                            guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Top);
            }
            const guik::RectF tr{screenR.x, screenR.y + labelH, screenR.w, std::max(8.0f, screenR.h - labelH)};
            if (ctrl.isLinearBarStyle()) {
                // JUCE LinearBarVertical: transparent interior (ignores trackBackgroundColor), 0xFF8E989B 1px outline
                const guik::Color barOutline = guik::Color::fromRgba8(142, 152, 155, 255).withAlpha(visAlphaMul);
                dl.drawRoundedRect(tr, 0.0f, guik::Color::transparent(), barOutline, std::max(0.8f, 1.0f * scale));
                const float fillH = norm * std::max(0.0f, tr.h - 2.0f * scale);
                if (fillH > 0.5f) {
                    dl.drawRoundedRect({tr.x + 1.0f * scale, tr.bottom() - 1.0f * scale - fillH,
                                        std::max(1.0f, tr.w - 2.0f * scale), fillH}, 0.0f, fgF);
                }
            } else {
                const float indent = std::min(9.5f * scale, tr.h * 0.15f);
                const float trackH = std::max(4.0f, tr.h - 2.0f * indent);
                const float trackY = tr.y + indent;
                const float tw = std::clamp(tr.w * 0.15f, 3.5f * scale, 6.0f * scale);
                const float tx = tr.center().x - tw * 0.5f;
                dl.drawRoundedRect({tx, trackY, tw, trackH}, tw * 0.5f, bgF);
                const float fillH = norm * trackH;
                if (norm > 0.002f && fillH > 0.5f) {
                    dl.drawRoundedRect({tx, trackY + trackH - fillH, tw, fillH}, tw * 0.5f, fgF);
                }
            }
        } else if (ctrl.isHorizontalLinearStyle() || ds::startsWithIgnoreCase(ctrl.style, "custom_skin_")) {
            const bool hasTextLabel = ctrl.showLabel && !ctrl.name.empty();
            const float labelH = hasTextLabel
                ? std::clamp(static_cast<float>(ctrl.textSize) * scale * 1.1f, 10.0f * scale, screenR.h * 0.48f)
                : 0.0f;
            if (labelH > 0.0f) {
                dl.drawText({screenR.x, screenR.y, screenR.w, labelH}, ctrl.name, txtCol,
                            static_cast<float>(ctrl.textSize) * scale * 0.9f,
                            guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Top);
            }
            const guik::RectF area{screenR.x, screenR.y + labelH, screenR.w, std::max(6.0f, screenR.h - labelH)};
            if (ctrl.isLinearBarStyle()) {
                // JUCE LinearBar: transparent interior (ignores trackBackgroundColor), 0xFF8E989B 1px outline
                const guik::Color barOutline = guik::Color::fromRgba8(142, 152, 155, 255).withAlpha(visAlphaMul);
                guik::RectF barR = area;
                if (hasTextLabel) {
                    const float indent = std::min(10.0f * scale, area.w * 0.12f);
                    const float bh = std::clamp(7.0f * scale, 5.0f * scale, area.h * 0.55f);
                    barR = {area.x + indent, area.center().y - bh * 0.5f, std::max(6.0f, area.w - 2.0f * indent), bh};
                }
                dl.drawRoundedRect(barR, 0.0f, guik::Color::transparent(), barOutline, std::max(0.8f, 1.0f * scale));
                const float fillW = norm * std::max(0.0f, barR.w - 2.0f * scale);
                if (fillW > 0.5f) {
                    dl.drawRoundedRect({barR.x + 1.0f * scale, barR.y + 1.0f * scale,
                                        fillW, std::max(1.0f, barR.h - 2.0f * scale)}, 0.0f, fgF);
                }
            } else {
                // LinearHorizontal & unskinned custom_skin_* share JUCE rounded horizontal slider track
                const float indent = std::min(9.5f * scale, area.w * 0.15f);
                const float trackW = std::max(4.0f, area.w - 2.0f * indent);
                const float th = std::clamp(screenR.h * 0.12f, 3.0f * scale, 6.0f * scale);
                const guik::RectF tr{area.x + indent, area.center().y - th * 0.5f, trackW, th};
                dl.drawRoundedRect(tr, th * 0.5f, bgF);
                const float fillW = norm * tr.w;
                if (norm > 0.002f && fillW > 0.5f) {
                    dl.drawRoundedRect({tr.x, tr.y, fillW, th}, th * 0.5f, fgF);
                }
            }
        } else {
            // Authentic Decent Sampler rotary knob:
            // <labeled-knob> / showLabel=true reserves top label space even when text is empty;
            // dial area is capped vertically to square below label with ~0.78..0.85 fill matching JUCE LookAndFeel.
            const bool reserveLabelSpace = ctrl.showLabel;
            const bool hasTextLabel = reserveLabelSpace && !ctrl.name.empty();
            float dia = 12.0f;
            guik::Vec2F ctr = screenR.center();
            if (reserveLabelSpace) {
                const float labelH = std::clamp(static_cast<float>(ctrl.textSize) * scale * 1.25f,
                                                12.0f * scale, screenR.h * 0.33f);
                if (hasTextLabel) {
                    dl.drawText({screenR.x - 10.0f * scale, screenR.y, screenR.w + 20.0f * scale, labelH},
                                ctrl.name, txtCol, static_cast<float>(ctrl.textSize) * scale * 0.85f,
                                guik::FontFamilyKind::UiSans, 400, guik::TextAlignH::Center, guik::TextAlignV::Top);
                }
                const float dialH = std::min(screenR.w * 0.85f, std::max(12.0f, screenR.h - labelH));
                const guik::RectF dialR{screenR.x, screenR.y + labelH, screenR.w, dialH};
                dia = std::max(8.0f * scale, std::min(dialR.w, dialR.h) * 0.84f);
                ctr = dialR.center();
            } else {
                const float minDim = std::min(screenR.w, screenR.h);
                const float inset = std::min(20.0f * scale, minDim * 0.35f);
                dia = std::max(8.0f * scale, minDim - inset);
            }
            const float thick = std::clamp(dia * 0.112f, 2.5f * scale, 7.2f * scale);
            const float rad = std::max(4.0f, (dia - thick) * 0.5f);

            drawArcWithRoundedCaps(dl, ctr, rad, thick, 135.0f, 270.0f, bgF);
            if (norm > 0.002f) {
                drawArcWithRoundedCaps(dl, ctr, rad, thick, 135.0f, 270.0f * norm, fgF);
            }
        }
    } else if (comp.type == "UiButton") {
        const auto& btn = static_cast<const UiButton&>(comp);
        const int stIdx = live ? live->buttonStateIndex(btn) : btn.stateIndex;
        const std::string imgPath = (ds::toLowerAscii(btn.style) == "image")
            ? resolveButtonImage(btn, stIdx, isHovered && !editMode, isPressed && !editMode)
            : std::string{};
        const CachedTexture* tex = (!imgPath.empty() && texLookup) ? texLookup(imgPath) : nullptr;
        if (tex && tex->handle != 0) {
            dl.drawImage(screenR, tex->handle, 0.0f, {0.0f, 0.0f, 1.0f, 1.0f},
                         guik::Color::white(visAlphaMul));
        } else {
            const guik::Color baseBg = (isPressed && !editMode)
                ? guik::Color::fromRgba8(36, 40, 48, 245)
                : ((isHovered && !editMode)
                    ? guik::Color::fromRgba8(28, 32, 38, 245)
                    : guik::Color::fromRgba8(20, 22, 26, 245));
            const guik::Color border = guik::Color::fromRgba8(82, 90, 102, 220);
            dl.drawRoundedRect(screenR, 3.0f * scale, baseBg.withAlpha(baseBg.a * visAlphaMul),
                               border.withAlpha(border.a * visAlphaMul), std::max(0.8f, 1.0f * scale));
            std::string caption = btn.name;
            if (!btn.states.empty()) {
                const int idx = std::clamp(stIdx, 0, static_cast<int>(btn.states.size()) - 1);
                if (!btn.states[static_cast<size_t>(idx)].name.empty()) {
                    caption = btn.states[static_cast<size_t>(idx)].name;
                }
            }
            dl.drawText(screenR, caption, guik::Color::white(0.96f * visAlphaMul), 12.5f * scale,
                        guik::FontFamilyKind::UiSans, 700, guik::TextAlignH::Center, guik::TextAlignV::Middle);
        }
    } else if (comp.type == "UiMenu") {
        const auto& menu = static_cast<const UiMenu&>(comp);
        const guik::Color bgCol = parseDsColor(menu.bgColorHex, guik::Color::fromRgba8(20, 22, 27, 240));
        const guik::Color txtCol = parseDsColor(menu.textColorHex, guik::Color::white());
        dl.drawRoundedRect(screenR, 2.0f * scale, bgCol.withAlpha(bgCol.a * visAlphaMul),
                           guik::Color::fromRgba8(82, 90, 102, 210).withAlpha(visAlphaMul),
                           std::max(0.8f, 1.0f * scale));

        const int sel = live ? live->menuSelectedIndex(menu) : menu.selectedIndex;
        std::string caption = menu.placeholderText;
        if (sel >= 1 && sel <= static_cast<int>(menu.optionItems.size())) {
            caption = menu.optionItems[static_cast<size_t>(sel - 1)].name;
        }
        const float padX = 8.0f * scale;
        dl.drawText({screenR.x + padX, screenR.y, std::max(8.0f, screenR.w - padX - 20.0f * scale), screenR.h},
                    caption, txtCol.withAlpha(txtCol.a * visAlphaMul),
                    static_cast<float>(menu.fontSize) * scale,
                    guik::FontFamilyKind::UiSans, 600, parseHAlign(menu.hAlign), parseVAlign(menu.vAlign));
        drawChevronArrow(dl, {screenR.right() - 12.0f * scale, screenR.center().y},
                         7.5f * scale, 0, std::max(1.2f, 1.5f * scale),
                         txtCol.withAlpha(txtCol.a * visAlphaMul));
    } else if (comp.type == "UiXYPad") {
        const auto& xy = static_cast<const UiXYPad&>(comp);
        double curX = xy.currentX;
        double curY = xy.currentY;
        if (live) live->xyPadValues(xy, curX, curY);
        const float nx = static_cast<float>(std::clamp(curX, 0.0, 1.0));
        const float ny = static_cast<float>(std::clamp(curY, 0.0, 1.0));

        const guik::Color fillCol = parseDsColor(xy.fillColorHex, guik::Color::fromRgba8(18, 20, 24, 255));
        const guik::Color outCol = parseDsColor(xy.outlineColorHex, guik::Color::fromRgba8(69, 75, 88, 255));
        const guik::Color indCol = parseDsColor(xy.indicatorColorHex, theme.color.accent.primary);
        const guik::Color mOutCol = parseDsColor(xy.markerOutlineColorHex, guik::Color::white());

        dl.drawRoundedRect(screenR, 0.0f, fillCol.withAlpha(fillCol.a * visAlphaMul),
                           outCol.withAlpha(outCol.a * visAlphaMul), std::max(0.8f, 1.0f * scale));

        const float pad = 4.0f * scale;
        const float mx = screenR.x + pad + nx * std::max(1.0f, screenR.w - pad * 2.0f);
        // Bottom-to-top Y axis in DS: y=0 at bottom, y=1 at top
        const float my = screenR.y + pad + (1.0f - ny) * std::max(1.0f, screenR.h - pad * 2.0f);
        const float mRad = std::max(3.0f, static_cast<float>(xy.markerDiameter) * 0.5f * scale);
        dl.drawCircle({mx, my}, mRad, indCol.withAlpha(indCol.a * visAlphaMul),
                      mOutCol.withAlpha(mOutCol.a * visAlphaMul), std::max(0.8f, 1.2f * scale));
    } else if (comp.type == "UiOscilloscope") {
        const auto& osc = static_cast<const UiOscilloscope&>(comp);
        const guik::Color bg = parseDsColor(osc.bgColorHex, guik::Color::fromRgba8(16, 16, 16, 255));
        const guik::Color waveCol = parseDsColor(osc.lineColorHex, guik::Color::fromRgba8(0, 255, 136, 255));
        dl.drawRoundedRect(screenR, 0.0f, bg.withAlpha(bg.a * visAlphaMul));
        const float cy = screenR.center().y;
        const float thick = std::max(1.0f, static_cast<float>(osc.lineThickness) * scale);

        if (osc.showCenterLine) {
            dl.drawLine({screenR.x, cy}, {screenR.right(), cy}, std::max(0.8f, 0.8f * scale),
                        waveCol.withAlpha(0.25f * visAlphaMul));
        }

        const bool hasAudio = scopeFrame && scopeFrame->sample_count >= 2 && !editMode;
        if (hasAudio) {
            const uint32_t count = scopeFrame->sample_count;
            const uint32_t segs = std::min<uint32_t>(96u, count - 1u);
            const float stepX = screenR.w / static_cast<float>(segs);
            const float ampH = screenR.h * 0.44f;
            guik::Vec2F prev{screenR.x, cy - 0.5f * (scopeFrame->left[0] + scopeFrame->right[0]) * ampH};
            for (uint32_t i = 1; i <= segs; ++i) {
                const uint32_t srcIdx = (i * (count - 1u)) / segs;
                const float s = std::clamp(0.5f * (scopeFrame->left[srcIdx] + scopeFrame->right[srcIdx]), -1.0f, 1.0f);
                const guik::Vec2F next{screenR.x + static_cast<float>(i) * stepX, cy - s * ampH};
                dl.drawLine(prev, next, thick, waveCol.withAlpha(waveCol.a * visAlphaMul));
                prev = next;
            }
        } else if (osc.showCenterLine) {
            dl.drawLine({screenR.x, cy}, {screenR.right(), cy}, thick, waveCol.withAlpha(waveCol.a * visAlphaMul));
        }
    }

    // Selection gizmo in Edit Mode
    if (editMode && isSelected) {
        dl.drawRoundedRect(screenR.expanded(1.5f), 2.0f, guik::Color::transparent(), theme.color.accent.primary, 1.5f);
        const float hs = 7.0f;
        dl.drawRoundedRect({screenR.right() - hs * 0.5f, screenR.bottom() - hs * 0.5f, hs, hs},
                           1.5f, theme.color.accent.primary, theme.color.bg.canvas, 1.0f);
    } else if (editMode && !comp.visible) {
        dl.drawRoundedRect(screenR, 1.0f, guik::Color::transparent(), theme.color.text.muted.withAlpha(0.6f), 1.0f);
    }
}

void DsNativeCanvas::onRender(guik::DrawList& dl, const guik::ThemeTokens& theme) {
    const auto m = computeMetrics();
    auto* pm = m_ctrl.getProjectManager();
    const auto* live = m_ctrl.livePreviewEngine();

    if (m_liveMode && m_ctrl.getAudioEngine() && m_ctrl.getAudioEngine()->scopeMailbox()) {
        auto mb = m_ctrl.getAudioEngine()->scopeMailbox();
        if (mb->acquireLatest()) {
            m_lastScopeFrame = mb->readBuffer();
        }
    }

    // Designer workspace surround + viewport clip so zoomed/oversized 1:1 canvases pan cleanly inside bounds
    dl.drawRoundedRect(bounds(), 0.0f, theme.color.bg.canvas);
    dl.pushClip(bounds());
    dl.drawShadow(m.frameRect, guik::CornerRadii::all(4.0f), 18.0f, {0.0f, 4.0f}, guik::Color::black(0.45f));

    auto texLookup = [this](const std::string& p) -> const CachedTexture* { return getOrLoadTexture(p); };
    auto vlblLookup = [this](const std::string& txt, float sz, guik::Color c, const std::string& ori)
        -> const CachedTexture* { return getOrCreateRotatedLabelTexture(txt, sz, c, ori); };

    // 1. Instrument <ui> bgColor + bgImage spanning full frameRect (y=0..H)
    renderDsChromeBackground(dl, m.frameRect, m.scale, pm, texLookup);

    // 2. Edit Mode subtle 16px grid across canvas
    if (!m_liveMode && m_showGrid) {
        const float step = 16.0f * m.scale;
        const guik::Color gCol = guik::Color::white(0.055f);
        for (float gx = m.surfaceRect.x + step; gx < m.frameRect.right(); gx += step) {
            dl.drawLine({gx, m.surfaceRect.y}, {gx, m.keyboardRect.y}, 1.0f, gCol);
        }
        for (float gy = m.surfaceRect.y + step; gy < m.keyboardRect.y; gy += step) {
            dl.drawLine({m.surfaceRect.x, gy}, {m.frameRect.right(), gy}, 1.0f, gCol);
        }
    }

    // 3. Render <tab> components clipped cleanly to frameRect (y >= 0 relative to surfaceRect; negative y rises seamlessly)
    const double animSec = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - m_liveStartTime).count();
    const guik::RectF tabClipR = m_liveMode
        ? guik::RectF{m.frameRect.x,
                      m.topBarRect.bottom(),
                      m.frameRect.w,
                      std::max(20.0f, m.keyboardRect.bottom() - m.topBarRect.bottom())}
        : m.frameRect;
    dl.pushClip(tabClipR);
    if (pm) {
        const auto comps = sortedComponents(pm);
        const ds::Uuid selId = m_selection.selectedUiComponentId();
        for (const UiComponent* c : comps) {
            if (!c) continue;
            const guik::RectF r = componentScreenRect(*c, m);
            const bool isHov = (c->id == m_hoveredCompId);
            const bool isPrs = (c->id == m_pressedCompId);
            renderComponentVisual(dl, *c, r, m.scale, theme,
                                  c->id == selId, !m_liveMode,
                                  texLookup, (m_liveMode ? live : nullptr),
                                  animSec, &m_lastScopeFrame, isHov, isPrs, vlblLookup);
        }
    }
    dl.popClip();

    // 4. Decent Sampler 50px translucent header bar (rendered over frame top)
    std::string activePreset = "Untitled";
    bool multiPresets = false;
    if (pm && pm->getPresetManager()) {
        const auto* prMgr = pm->getPresetManager();
        multiPresets = prMgr->getPresetCount() > 1;
        const std::string pName = prMgr->getPresetName(prMgr->getActivePresetIndex());
        if (!pName.empty() && (pName != "Init" || pm->getCurrentProjectName().empty())) {
            activePreset = pName;
        } else if (!pm->getCurrentProjectName().empty()) {
            activePreset = pm->getCurrentProjectName();
        }
    }
    const double dispVol = live ? live->liveMasterVolumeDb() : 0.0;
    const double dispTune = live ? live->effectiveGlobalTuning()
                                 : (pm ? pm->getAudioState()->getGlobalTuning() : 0.0);
    renderDecentSamplerTopBar(dl, m.topBarRect, m.scale, activePreset, dispVol, theme, dispTune, multiPresets);

    // 5. Decent Sampler 100px interactive keyboard strip + 10px resize footer
    const std::string kbKey = buildKeyboardSyncKey(pm);
    if (kbKey != m_lastKbPresetKey) {
        m_lastKbPresetKey = kbKey;
        m_kbBaseMidiNote = computeDefaultKeyboardBaseNote(pm);
    }
    const std::vector<KeyboardColor> keyColors = pm ? pm->getAudioState()->getKeyboardColors()
                                                    : std::vector<KeyboardColor>{};
    const auto* noteAct = (m_ctrl.getAudioEngine() && m_liveMode) ? m_ctrl.getAudioEngine()->noteActivity().get() : nullptr;
    renderDecentSamplerKeyboard(dl, m.keyboardRect, m.scale, keyColors, theme,
                                m_kbBaseMidiNote,
                                (live && m_liveMode) ? live->pitchBend() : 0.0,
                                (live && m_liveMode) ? live->modWheel() : 0.0,
                                noteAct, m_pressedKeyboardNote);

    renderDecentSamplerFooter(dl, m.footerRect, m.scale);
    dl.drawRoundedRect(m.frameRect, 2.0f, guik::Color::transparent(), theme.color.border.subtle, 1.0f);

    // Subtle pan/scrollbars when zoomed or customized canvas exceeds viewport
    const auto vp = bounds();
    if (m.frameRect.w > vp.w - 8.0f) {
        const float margin = 24.0f;
        const float spanW = std::max(1.0f, m.frameRect.w + margin * 2.0f);
        const float trackX = vp.x + 6.0f;
        const float trackW = std::max(24.0f, vp.w - 18.0f);
        const float visFrac = std::clamp(vp.w / spanW, 0.08f, 1.0f);
        const float thumbW = std::max(20.0f, trackW * visFrac);
        const float maxPan = (m.frameRect.w - vp.w) * 0.5f + margin;
        const float curPan = m.frameRect.center().x - vp.center().x;
        const float norm = (maxPan > 1e-3f) ? std::clamp((-curPan + maxPan) / (2.0f * maxPan), 0.0f, 1.0f) : 0.5f;
        const float thumbX = trackX + (trackW - thumbW) * norm;
        dl.drawRoundedRect({trackX, vp.bottom() - 8.0f, trackW, 4.0f}, 2.0f, guik::Color::white(0.08f));
        dl.drawRoundedRect({thumbX, vp.bottom() - 8.0f, thumbW, 4.0f}, 2.0f, guik::Color::white(0.32f));
    }
    if (m.frameRect.h > vp.h - 8.0f) {
        const float margin = 24.0f;
        const float spanH = std::max(1.0f, m.frameRect.h + margin * 2.0f);
        const float trackY = vp.y + 6.0f;
        const float trackH = std::max(24.0f, vp.h - 18.0f);
        const float visFrac = std::clamp(vp.h / spanH, 0.08f, 1.0f);
        const float thumbH = std::max(20.0f, trackH * visFrac);
        const float maxPan = (m.frameRect.h - vp.h) * 0.5f + margin;
        const float curPan = m.frameRect.center().y - vp.center().y;
        const float norm = (maxPan > 1e-3f) ? std::clamp((-curPan + maxPan) / (2.0f * maxPan), 0.0f, 1.0f) : 0.5f;
        const float thumbY = trackY + (trackH - thumbH) * norm;
        dl.drawRoundedRect({vp.right() - 8.0f, trackY, 4.0f, trackH}, 2.0f, guik::Color::white(0.08f));
        dl.drawRoundedRect({vp.right() - 8.0f, thumbY, 4.0f, thumbH}, 2.0f, guik::Color::white(0.32f));
    }
    dl.popClip();

    // 6. Floating Live Preview <menu> dropdown overlay + control value readout
    if (m_liveMode && pm) {
        if (!m_openMenuId.isNull()) {
            if (const auto* mc = pm->getUiComponent(m_openMenuId); mc && mc->type == "UiMenu") {
                const auto* menu = static_cast<const UiMenu*>(mc);
                if (!menu->optionItems.empty()) {
                    const guik::RectF mr = componentScreenRect(*menu, m);
                    const guik::RectF pr = menuPopupRect(*menu, mr, m);
                    const float itemH = pr.h / static_cast<float>(menu->optionItems.size());
                    const guik::Color popBg = parseDsColor(menu->bgColorHex, guik::Color::fromRgba8(24, 26, 30, 250));
                    const guik::Color popTxt = parseDsColor(menu->textColorHex, guik::Color::white());
                    const guik::Color hiBg = parseDsColor(menu->highlightedBgColorHex, theme.color.accent.primary);
                    const guik::Color hiTxt = parseDsColor(menu->highlightedTextColorHex, guik::Color::black());

                    dl.beginOverlay();
                    dl.drawShadow(pr, guik::CornerRadii::all(2.0f), 10.0f, {0.0f, 3.0f}, guik::Color::black(0.55f));
                    dl.drawRoundedRect(pr, 2.0f * m.scale, popBg,
                                       guik::Color::fromRgba8(100, 108, 120, 220), 1.0f);
                    for (size_t idx = 0; idx < menu->optionItems.size(); ++idx) {
                        const guik::RectF rowR{pr.x, pr.y + static_cast<float>(idx) * itemH, pr.w, itemH};
                        const bool isRowHi = (static_cast<int>(idx) == m_openMenuHoverIdx);
                        if (isRowHi) {
                            dl.drawRoundedRect(rowR, 0.0f, hiBg);
                        }
                        dl.drawText({rowR.x + 8.0f * m.scale, rowR.y, std::max(8.0f, rowR.w - 16.0f * m.scale), rowR.h},
                                    menu->optionItems[idx].name, isRowHi ? hiTxt : popTxt,
                                    static_cast<float>(menu->fontSize) * m.scale,
                                    guik::FontFamilyKind::UiSans, 500, parseHAlign(menu->hAlign), parseVAlign(menu->vAlign));
                    }
                    dl.endOverlay();
                }
            }
        }

        if (m_dragKind == DragKind::ControlValue && !m_dragCompId.isNull() && live) {
            if (const auto* c = pm->getUiComponent(m_dragCompId);
                c && (c->type == "UiKnob" || c->type == "UiSlider")) {
                const auto* ctrl = static_cast<const UiControlBase*>(c);
                const guik::RectF cr = componentScreenRect(*ctrl, m);
                const std::string valStr = LivePreviewEngine::formatControlValue(live->controlValue(*ctrl), *ctrl);
                const guik::RectF tipR{cr.center().x - 36.0f * m.scale, cr.y - 22.0f * m.scale,
                                       72.0f * m.scale, 18.0f * m.scale};
                dl.beginOverlay();
                dl.drawRoundedRect(tipR, 3.0f * m.scale, guik::Color::fromRgba8(14, 16, 20, 235),
                                   theme.color.accent.primary, 1.0f);
                dl.drawText(tipR, valStr, guik::Color::white(), 11.0f * m.scale,
                            guik::FontFamilyKind::DisplayMono, 500,
                            guik::TextAlignH::Center, guik::TextAlignV::Middle);
                dl.endOverlay();
            }
        }
    }
}

std::vector<uint8_t> DsNativeCanvas::renderBackgroundPng(const ProjectManager* pm,
                                                         const guik::ThemeTokens& theme) {
    return renderOffscreenPlayerPngInternal(pm, theme, nullptr, false);
}

std::vector<uint8_t> DsNativeCanvas::renderFullPlayerPng(const ProjectManager* pm,
                                                         const guik::ThemeTokens& theme,
                                                         const LivePreviewEngine* live) {
    return renderOffscreenPlayerPngInternal(pm, theme, live, true);
}

} // namespace ds::ui
