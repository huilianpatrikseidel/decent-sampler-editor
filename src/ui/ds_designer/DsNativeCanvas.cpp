#include "ui/ds_designer/DsNativeCanvas.h"

#include <SDL3/SDL_scancode.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string_view>

#include <guik/render/offscreen_renderer.hpp>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "thirdparty/stb/stb_image.h"

#include "commands/UiCommands.h"
#include "common/Utf8.h"
#include "core/PresetManager.h"
#include "core/ProjectManager.h"

namespace ds::ui {

namespace {

constexpr float kTopBarLogicalH = 44.0f;
constexpr float kKeyboardLogicalH = 58.0f;
constexpr float kGridMinor = 4.0f;
constexpr float kGridMajor = 16.0f;
constexpr float kPi = 3.14159265358979323846f;

std::optional<guik::Color> parseDsColor(std::string_view hex) {
    if (hex.empty()) return std::nullopt;
    if (hex.front() == '#') hex.remove_prefix(1);
    if (hex.size() != 6 && hex.size() != 8) return std::nullopt;

    auto byteAt = [&](size_t pos) -> float {
        char buf[3] = {hex[pos], hex[pos + 1], '\0'};
        char* end = nullptr;
        const unsigned long v = std::strtoul(buf, &end, 16);
        return static_cast<float>(v & 0xFFUL) / 255.0f;
    };

    if (hex.size() == 6) {
        return guik::Color{byteAt(0), byteAt(2), byteAt(4), 1.0f};
    }
    return guik::Color{byteAt(2), byteAt(4), byteAt(6), byteAt(0)};
}

double snapCoord(double val, bool enabled) noexcept {
    if (!enabled) return std::round(val);
    return std::round(val / static_cast<double>(kGridMinor)) * static_cast<double>(kGridMinor);
}

void drawPianoOctaves(guik::DrawList& dl,
                      const guik::RectF& rect,
                      int loNote,
                      int hiNote,
                      const std::vector<KeyboardColor>& keyColors,
                      const guik::ThemeTokens& theme) {
    loNote = std::clamp(loNote, 0, 127);
    hiNote = std::clamp(std::max(loNote + 11, hiNote), loNote + 11, 127);

    auto isBlack = [](int midi) noexcept {
        const int pc = midi % 12;
        return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    };

    int whiteCount = 0;
    for (int n = loNote; n <= hiNote; ++n) {
        if (!isBlack(n)) ++whiteCount;
    }
    if (whiteCount <= 0) return;

    const float whiteW = rect.w / static_cast<float>(whiteCount);
    const guik::Color whiteBase{0.93f, 0.93f, 0.92f, 1.0f};
    const guik::Color blackBase{0.10f, 0.11f, 0.13f, 1.0f};

    auto lookupNoteHighlight = [&](int midi) -> std::optional<guik::Color> {
        for (const auto& kc : keyColors) {
            if (midi >= kc.loNote && midi <= kc.hiNote) {
                return parseDsColor(kc.color);
            }
        }
        return std::nullopt;
    };

    // Draw white keys first
    int wi = 0;
    for (int n = loNote; n <= hiNote; ++n) {
        if (isBlack(n)) continue;
        const guik::RectF kr{
            rect.x + static_cast<float>(wi) * whiteW,
            rect.y,
            std::max(1.0f, whiteW - 0.8f),
            rect.h
        };
        guik::Color fill = whiteBase;
        if (auto hl = lookupNoteHighlight(n)) {
            fill = guik::Color::compositeOver(hl->withAlpha(0.65f), whiteBase);
        }
        dl.drawRoundedRect(kr, {0.0f, 0.0f, 2.0f, 2.0f}, fill, theme.color.bg.canvas, 0.6f);
        ++wi;
    }

    // Draw black keys over white key seams
    wi = 0;
    for (int n = loNote; n <= hiNote; ++n) {
        if (!isBlack(n)) {
            ++wi;
            continue;
        }
        const float bw = whiteW * 0.62f;
        const float bx = rect.x + static_cast<float>(wi) * whiteW - bw * 0.5f;
        const guik::RectF kr{bx, rect.y, bw, rect.h * 0.62f};
        guik::Color fill = blackBase;
        if (auto hl = lookupNoteHighlight(n)) {
            fill = guik::Color::compositeOver(hl->withAlpha(0.75f), blackBase);
        }
        dl.drawRoundedRect(kr, {0.0f, 0.0f, 2.0f, 2.0f}, fill, guik::Color::black(), 0.5f);
    }
}

} // namespace

DsNativeCanvas::DsNativeCanvas(guik::ApplicationContext& app,
                               ApplicationController& ctrl,
                               SelectionState& selection)
    : guik::Control(&app), m_app(app), m_ctrl(ctrl), m_selection(selection) {
    style().flex_grow = 1.0f;
    setAccessibleLabel("Decent Sampler Native UI Designer Canvas");
}

DsNativeCanvas::~DsNativeCanvas() {
    if (auto* r = m_app.renderer()) {
        for (const auto& [k, entry] : m_texCache) {
            if (entry.handle != 0) r->destroyTexture(entry.handle);
        }
    }
    m_texCache.clear();
}

const DsNativeCanvas::CachedTexture* DsNativeCanvas::getOrLoadTexture(const std::string& assetPath) {
    if (assetPath.empty()) return nullptr;
    auto* pm = m_ctrl.getProjectManager();
    const std::string resolved = pm ? pm->resolveAssetPath(assetPath) : assetPath;
    if (resolved.empty()) return nullptr;

    auto it = m_texCache.find(resolved);
    if (it != m_texCache.end()) {
        return it->second.handle != 0 ? &it->second : nullptr;
    }

    CachedTexture entry;
    entry.attempted = true;
    std::vector<uint8_t> bytes;
    auto* r = m_app.renderer();
    if (r && ds::readFileBytes(resolved, bytes) && !bytes.empty()) {
        int w = 0, h = 0, ch = 0;
        stbi_uc* pixels = stbi_load_from_memory(
            bytes.data(), static_cast<int>(bytes.size()), &w, &h, &ch, 4);
        if (pixels && w > 0 && h > 0) {
            const size_t byteLen = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
            entry.handle = r->createTextureRgba8(w, h, std::span<const uint8_t>(pixels, byteLen));
            entry.width = w;
            entry.height = h;
        }
        if (pixels) stbi_image_free(pixels);
    }
    auto [insIt, ok] = m_texCache.emplace(resolved, entry);
    (void)ok;
    return insIt->second.handle != 0 ? &insIt->second : nullptr;
}

void DsNativeCanvas::setLiveMode(bool live) noexcept {
    if (m_liveMode == live) return;
    m_liveMode = live;
    m_dragKind = DragKind::None;
    markVisualDirty();
}

void DsNativeCanvas::setZoom(float zoom) noexcept {
    const float clamped = std::clamp(zoom, 0.4f, 2.5f);
    if (std::abs(m_zoom - clamped) > 1e-4f) {
        m_zoom = clamped;
        markVisualDirty();
    }
}

std::vector<const UiComponent*> DsNativeCanvas::sortedComponents(const ProjectManager* pm) {
    std::vector<const UiComponent*> list;
    if (!pm) return list;
    const auto* ui = pm->getUiState();
    const std::string activeTab = (ui && ui->getTabNames().size() > 1) ? ui->getActiveTabName() : std::string{};
    list.reserve(pm->getAllUiComponents().size());
    for (const auto& [id, comp] : pm->getAllUiComponents()) {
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

    const float totalLogicalW = std::max(120.0f, logicalW);
    const float totalLogicalH = std::max(120.0f, logicalH + kTopBarLogicalH + kKeyboardLogicalH);

    const float availW = std::max(120.0f, r.w - 32.0f);
    const float availH = std::max(120.0f, r.h - 32.0f);
    const float fitScale = std::min(availW / totalLogicalW, availH / totalLogicalH);
    m.scale = std::max(0.25f, fitScale * m_zoom);

    const float frameW = totalLogicalW * m.scale;
    const float frameH = totalLogicalH * m.scale;
    const float fx = r.x + (r.w - frameW) * 0.5f;
    const float fy = r.y + (r.h - frameH) * 0.5f;

    m.frameRect = {fx, fy, frameW, frameH};
    m.topBarRect = {fx, fy, frameW, kTopBarLogicalH * m.scale};
    m.surfaceRect = {fx, m.topBarRect.y + m.topBarRect.h, frameW, logicalH * m.scale};
    m.keyboardRect = {fx, m.surfaceRect.y + m.surfaceRect.h, frameW, kKeyboardLogicalH * m.scale};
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

void DsNativeCanvas::onPointerEvent(guik::PointerEvent& ev) {
    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;
    const LayoutMetrics m = computeMetrics();
    const auto comps = sortedMutableComponents();

    if (ev.kind == guik::PointerEventKind::Down && ev.button == guik::PointerButton::Left) {
        if (m_liveMode) {
            // Reverse iterate so topmost Z receives interactive input
            for (auto it = comps.rbegin(); it != comps.rend(); ++it) {
                UiComponent* c = *it;
                const guik::RectF sr = componentScreenRect(*c, m);
                if (!sr.contains(ev.pos)) continue;

                m_selection.selectUiComponent(c->id);
                if (c->type == "UiKnob") {
                    m_dragKind = DragKind::LiveKnob;
                    m_dragCompId = c->id;
                    m_dragStartScreen = ev.pos;
                    m_startVal = static_cast<UiKnob*>(c)->currentValue;
                    ev.consume();
                    return;
                }
                if (c->type == "UiSlider") {
                    m_dragKind = DragKind::LiveSlider;
                    m_dragCompId = c->id;
                    m_dragStartScreen = ev.pos;
                    m_startVal = static_cast<UiSlider*>(c)->currentValue;
                    ev.consume();
                    return;
                }
                if (c->type == "UiButton") {
                    auto* b = static_cast<UiButton*>(c);
                    b->isPressed = !b->isPressed;
                    pm->setUiComponentModified(c->id, "isPressed");
                    markVisualDirty();
                    ev.consume();
                    return;
                }
                if (c->type == "UiXYPad") {
                    m_dragKind = DragKind::LiveXYPad;
                    m_dragCompId = c->id;
                    auto* xy = static_cast<UiXYPad*>(c);
                    xy->currentX = std::clamp(static_cast<double>((ev.pos.x - sr.x) / std::max(1.0f, sr.w)), 0.0, 1.0);
                    xy->currentY = std::clamp(static_cast<double>(1.0f - (ev.pos.y - sr.y) / std::max(1.0f, sr.h)), 0.0, 1.0);
                    pm->setUiComponentModified(c->id, "xy");
                    markVisualDirty();
                    ev.consume();
                    return;
                }
            }
            return;
        }

        // Edit Mode: check selected resize handle first
        if (!m_selection.selectedUiComponentId().isNull()) {
            if (UiComponent* sel = pm->getUiComponent(m_selection.selectedUiComponentId())) {
                const guik::RectF selRect = componentScreenRect(*sel, m);
                if (hitResizeBR(selRect, ev.pos)) {
                    m_dragKind = DragKind::ResizeBR;
                    m_dragCompId = sel->id;
                    m_dragStartLogical = screenToSurface(ev.pos, m);
                    m_startX = sel->x;
                    m_startY = sel->y;
                    m_startW = sel->width;
                    m_startH = sel->height;
                    ev.consume();
                    return;
                }
            }
        }

        // Hit test components from front to back
        for (auto it = comps.rbegin(); it != comps.rend(); ++it) {
            UiComponent* c = *it;
            const guik::RectF sr = componentScreenRect(*c, m);
            if (!sr.contains(ev.pos)) continue;

            m_selection.selectUiComponent(c->id);
            m_dragKind = DragKind::MoveComponent;
            m_dragCompId = c->id;
            m_dragStartLogical = screenToSurface(ev.pos, m);
            m_startX = c->x;
            m_startY = c->y;
            m_startW = c->width;
            m_startH = c->height;
            markVisualDirty();
            ev.consume();
            return;
        }

        // Empty canvas click clears UI component selection
        if (!m_selection.selectedUiComponentId().isNull()) {
            m_selection.selectUiComponent({});
            markVisualDirty();
        }
        ev.consume();
        return;
    }

    if (ev.kind == guik::PointerEventKind::Move && m_dragKind != DragKind::None) {
        UiComponent* c = pm->getUiComponent(m_dragCompId);
        if (!c) return;

        if (m_dragKind == DragKind::MoveComponent) {
            const guik::Vec2F curL = screenToSurface(ev.pos, m);
            const double dx = static_cast<double>(curL.x - m_dragStartLogical.x);
            const double dy = static_cast<double>(curL.y - m_dragStartLogical.y);
            c->x = snapCoord(m_startX + dx, m_snapToGrid);
            c->y = snapCoord(m_startY + dy, m_snapToGrid);
            markVisualDirty();
            ev.consume();
        } else if (m_dragKind == DragKind::ResizeBR) {
            const guik::Vec2F curL = screenToSurface(ev.pos, m);
            const double dx = static_cast<double>(curL.x - m_dragStartLogical.x);
            const double dy = static_cast<double>(curL.y - m_dragStartLogical.y);
            c->width = std::max(12.0, snapCoord(m_startW + dx, m_snapToGrid));
            c->height = std::max(12.0, snapCoord(m_startH + dy, m_snapToGrid));
            markVisualDirty();
            ev.consume();
        } else if (m_dragKind == DragKind::LiveKnob && c->type == "UiKnob") {
            const double dy = static_cast<double>(m_dragStartScreen.y - ev.pos.y) / 140.0;
            static_cast<UiKnob*>(c)->currentValue = std::clamp(m_startVal + dy, 0.0, 1.0);
            pm->setUiComponentModified(c->id, "currentValue");
            markVisualDirty();
            ev.consume();
        } else if (m_dragKind == DragKind::LiveSlider && c->type == "UiSlider") {
            auto* s = static_cast<UiSlider*>(c);
            const guik::RectF sr = componentScreenRect(*s, m);
            if (s->isVertical) {
                s->currentValue = std::clamp(static_cast<double>(1.0f - (ev.pos.y - sr.y) / std::max(1.0f, sr.h)), 0.0, 1.0);
            } else {
                s->currentValue = std::clamp(static_cast<double>((ev.pos.x - sr.x) / std::max(1.0f, sr.w)), 0.0, 1.0);
            }
            pm->setUiComponentModified(c->id, "currentValue");
            markVisualDirty();
            ev.consume();
        } else if (m_dragKind == DragKind::LiveXYPad && c->type == "UiXYPad") {
            auto* xy = static_cast<UiXYPad*>(c);
            const guik::RectF sr = componentScreenRect(*xy, m);
            xy->currentX = std::clamp(static_cast<double>((ev.pos.x - sr.x) / std::max(1.0f, sr.w)), 0.0, 1.0);
            xy->currentY = std::clamp(static_cast<double>(1.0f - (ev.pos.y - sr.y) / std::max(1.0f, sr.h)), 0.0, 1.0);
            pm->setUiComponentModified(c->id, "xy");
            markVisualDirty();
            ev.consume();
        }
        return;
    }

    if (ev.kind == guik::PointerEventKind::Up && m_dragKind != DragKind::None) {
        UiComponent* c = pm->getUiComponent(m_dragCompId);
        if (c) {
            if (m_dragKind == DragKind::MoveComponent &&
                (std::abs(c->x - m_startX) > 0.25 || std::abs(c->y - m_startY) > 0.25)) {
                const Point2D finalPos{c->x, c->y};
                c->x = m_startX;
                c->y = m_startY;
                pm->getUndoStack()->push(std::make_unique<MoveUiComponentCommand>(
                    pm, m_dragCompId, Point2D{m_startX, m_startY}, finalPos));
            } else if (m_dragKind == DragKind::ResizeBR &&
                       (std::abs(c->width - m_startW) > 0.25 || std::abs(c->height - m_startH) > 0.25)) {
                const double finalW = c->width;
                const double finalH = c->height;
                c->width = m_startW;
                c->height = m_startH;
                pm->getUndoStack()->push(std::make_unique<ResizeUiComponentCommand>(
                    pm, m_dragCompId, m_startX, m_startY, m_startW, m_startH,
                    m_startX, m_startY, finalW, finalH));
            }
        }
        m_dragKind = DragKind::None;
        m_dragCompId = {};
        markVisualDirty();
        ev.consume();
    }
}

void DsNativeCanvas::onWheelEvent(guik::WheelEvent& ev) {
    if ((static_cast<uint32_t>(ev.mods) & static_cast<uint32_t>(guik::KeyMod::Ctrl)) != 0u) {
        setZoom(m_zoom + ev.scroll_delta.y * 0.1f);
        ev.consume();
    }
}

void DsNativeCanvas::onKeyEvent(guik::KeyEvent& ev) {
    if (!ev.pressed || m_liveMode) return;
    if (ev.scancode == SDL_SCANCODE_DELETE || ev.scancode == SDL_SCANCODE_BACKSPACE) {
        auto* pm = m_ctrl.getProjectManager();
        const ds::Uuid selId = m_selection.selectedUiComponentId();
        if (pm && !selId.isNull() && pm->getUiComponent(selId)) {
            pm->getUndoStack()->push(std::make_unique<RemoveUiComponentCommand>(pm, selId));
            m_selection.selectUiComponent({});
            markVisualDirty();
            ev.consume();
        }
    }
}

void DsNativeCanvas::renderDecentSamplerTopBar(guik::DrawList& dl,
                                               const guik::RectF& topBar,
                                               float scale,
                                               const std::string& presetTitle,
                                               double globalVolDb,
                                               const guik::ThemeTokens& theme) {
    const guik::Color barBg{0.11f, 0.12f, 0.14f, 1.0f};
    dl.drawRoundedRect(topBar, {6.0f * scale, 6.0f * scale, 0.0f, 0.0f}, barBg, theme.color.border.subtle, 1.0f);

    const float pad = 10.0f * scale;
    const float h = topBar.h;

    // Left DS wordmark pill + preset selector (< Preset ▾ >)
    const guik::RectF logoR{topBar.x + pad, topBar.y + h * 0.22f, 118.0f * scale, h * 0.56f};
    dl.drawText(logoR, "DECENT SAMPLER", guik::Color{0.78f, 0.80f, 0.84f, 0.90f},
                std::max(8.0f, 10.0f * scale), guik::FontFamilyKind::UiSans, 700,
                guik::TextAlignH::Left, guik::TextAlignV::Middle);

    const float pillW = std::min(260.0f * scale, topBar.w * 0.38f);
    const guik::RectF pillR{topBar.center().x - pillW * 0.5f, topBar.y + h * 0.18f, pillW, h * 0.64f};
    dl.drawRoundedRect(pillR, 4.0f * scale, guik::Color{0.07f, 0.08f, 0.09f, 1.0f}, theme.color.border.strong, 1.0f);
    dl.drawText({pillR.x + 8.0f * scale, pillR.y, 16.0f * scale, pillR.h}, "<",
                guik::Color{0.70f, 0.72f, 0.76f, 1.0f}, std::max(8.0f, 11.0f * scale),
                guik::FontFamilyKind::UiSans, 600, guik::TextAlignH::Center, guik::TextAlignV::Middle);
    dl.drawText({pillR.x + 24.0f * scale, pillR.y, pillR.w - 48.0f * scale, pillR.h},
                presetTitle.empty() ? "Init" : presetTitle,
                guik::Color{0.94f, 0.94f, 0.95f, 1.0f}, std::max(9.0f, 11.5f * scale),
                guik::FontFamilyKind::UiSans, 500, guik::TextAlignH::Center, guik::TextAlignV::Middle);
    dl.drawText({pillR.x + pillR.w - 24.0f * scale, pillR.y, 16.0f * scale, pillR.h}, ">",
                guik::Color{0.70f, 0.72f, 0.76f, 1.0f}, std::max(8.0f, 11.0f * scale),
                guik::FontFamilyKind::UiSans, 600, guik::TextAlignH::Center, guik::TextAlignV::Middle);

    // Right status: Global Vol + FILE / TOOLS badge
    const std::string volStr = "VOL " + ds::formatNumberCompact(globalVolDb, 1) + "dB";
    dl.drawText({topBar.x + topBar.w - 135.0f * scale, topBar.y, 124.0f * scale, h},
                volStr, guik::Color{0.65f, 0.68f, 0.72f, 1.0f},
                std::max(8.0f, 9.5f * scale), guik::FontFamilyKind::DisplayMono, 500,
                guik::TextAlignH::Right, guik::TextAlignV::Middle);
}

void DsNativeCanvas::renderDecentSamplerKeyboard(guik::DrawList& dl,
                                                 const guik::RectF& kbRect,
                                                 float scale,
                                                 const std::vector<KeyboardColor>& keyColors,
                                                 const guik::ThemeTokens& theme) {
    const guik::Color trayBg{0.08f, 0.085f, 0.10f, 1.0f};
    dl.drawRoundedRect(kbRect, {0.0f, 0.0f, 6.0f * scale, 6.0f * scale}, trayBg, theme.color.border.subtle, 1.0f);
    const guik::RectF inner{
        kbRect.x + 6.0f * scale,
        kbRect.y + 4.0f * scale,
        std::max(16.0f, kbRect.w - 12.0f * scale),
        std::max(12.0f, kbRect.h - 8.0f * scale)
    };
    drawPianoOctaves(dl, inner, 36, 96, keyColors, theme);
}

void DsNativeCanvas::renderComponentVisual(guik::DrawList& dl,
                                           const UiComponent& c,
                                           const guik::RectF& r,
                                           float scale,
                                           const guik::ThemeTokens& theme,
                                           bool selected,
                                           bool showEditChrome,
                                           const std::function<const CachedTexture*(const std::string&)>& texLookup) {
    const float fs = std::max(8.0f, 11.0f * scale);
    const guik::Color accent = theme.color.accent.primary;
    auto drawFilmstripFrame = [&](const std::string& imgPath, int totalFrames, double norm01, bool horizontal) -> bool {
        if (!texLookup || imgPath.empty()) return false;
        const CachedTexture* tex = texLookup(imgPath);
        if (!tex || tex->handle == 0) return false;
        const int frames = std::max(1, totalFrames);
        const int idx = std::clamp(
            static_cast<int>(std::floor(std::clamp(norm01, 0.0, 1.0) * static_cast<double>(frames - 1) + 0.5)),
            0, frames - 1);
        guik::RectF uv{0.0f, 0.0f, 1.0f, 1.0f};
        if (frames > 1) {
            if (horizontal) {
                const float uw = 1.0f / static_cast<float>(frames);
                uv = {static_cast<float>(idx) * uw, 0.0f, uw, 1.0f};
            } else {
                const float vh = 1.0f / static_cast<float>(frames);
                uv = {0.0f, static_cast<float>(idx) * vh, 1.0f, vh};
            }
        }
        dl.drawImage(r, tex->handle, 0.0f, uv);
        return true;
    };

    if (c.type == "UiShape") {
        const auto& sh = static_cast<const UiShape&>(c);
        const guik::Color fill = parseDsColor(sh.fillColorHex).value_or(guik::Color{0.25f, 0.25f, 0.28f, 0.9f});
        const guik::Color stroke = parseDsColor(sh.strokeColorHex).value_or(theme.color.border.strong);
        dl.drawRoundedRect(r, 3.0f * scale, fill, stroke, static_cast<float>(sh.strokeWidth) * scale);
    } else if (c.type == "UiLine") {
        const auto& ln = static_cast<const UiLine&>(c);
        const guik::Color col = parseDsColor(ln.color).value_or(guik::Color::white());
        dl.drawLine({r.x, r.y}, {r.x + r.w, r.y + r.h}, std::max(1.0f, static_cast<float>(ln.thickness) * scale), col);
    } else if (c.type == "UiImage" || c.type == "UiMultiFrameImage") {
        const std::string path = (c.type == "UiImage")
            ? static_cast<const UiImage&>(c).imagePath
            : static_cast<const UiMultiFrameImage&>(c).imagePath;
        const int frames = (c.type == "UiMultiFrameImage")
            ? std::max(1, static_cast<const UiMultiFrameImage&>(c).numFrames)
            : 1;
        const bool isHoriz = (c.type == "UiMultiFrameImage") &&
            (static_cast<const UiMultiFrameImage&>(c).orientation == "horizontal");
        const double norm = 0.0;
        if (!drawFilmstripFrame(path, frames, norm, isHoriz)) {
            dl.drawRoundedRect(r, 4.0f * scale, guik::Color{0.15f, 0.16f, 0.19f, 0.92f}, theme.color.border.subtle, 1.0f);
            const std::string lbl = path.empty() ? c.type : ds::fileNameOf(path);
            dl.pushClip(r);
            dl.drawText(r, lbl, theme.color.text.secondary, fs, guik::FontFamilyKind::UiSans, 500,
                        guik::TextAlignH::Center, guik::TextAlignV::Middle);
            dl.popClip();
        }
    } else if (c.type == "UiLabel") {
        const auto& l = static_cast<const UiLabel&>(c);
        const guik::Color col = parseDsColor(l.colorHex).value_or(guik::Color{0.92f, 0.93f, 0.95f, 1.0f});
        const std::string& txt = l.text;
        if (!txt.empty()) {
            dl.pushClip(r);
            dl.drawText(r, txt, col, std::max(8.0f, static_cast<float>(l.fontSize) * scale),
                        guik::FontFamilyKind::UiSans, 600, guik::TextAlignH::Center, guik::TextAlignV::Middle);
            dl.popClip();
        }
    } else if (c.type == "UiKnob") {
        const auto& k = static_cast<const UiKnob&>(c);
        const double span = (k.maxValue > k.minValue) ? (k.maxValue - k.minValue) : 1.0;
        const double normD = std::clamp((k.currentValue - k.minValue) / span, 0.0, 1.0);
        if (!drawFilmstripFrame(k.filmstripPath, std::max(1, k.frameCount), normD, k.filmstripHorizontal)) {
            const float norm = static_cast<float>(normD);
            const bool hasName = !k.name.empty();
            const float labelH = hasName ? (14.0f * scale) : 0.0f;
            const float dialBox = std::max(14.0f, std::min(r.w, r.h - labelH * 0.8f));
            const float radius = dialBox * 0.44f;
            const guik::Vec2F center{r.center().x, r.y + dialBox * 0.5f};

            dl.drawCircle(center, radius, guik::Color{0.13f, 0.14f, 0.16f, 1.0f}, guik::Color{0.28f, 0.30f, 0.34f, 1.0f}, 1.5f);
            dl.drawArc(center, radius + 2.5f * scale, std::max(1.5f, 2.5f * scale), 135.0f, 270.0f,
                       guik::Color{0.22f, 0.23f, 0.27f, 1.0f});
            if (norm > 0.005f) {
                dl.drawArc(center, radius + 2.5f * scale, std::max(1.5f, 2.5f * scale), 135.0f, norm * 270.0f, accent);
            }
            const float deg = 135.0f + norm * 270.0f;
            const float rad = deg * (kPi / 180.0f);
            const guik::Vec2F tip{center.x + std::cos(rad) * (radius * 0.72f),
                                  center.y + std::sin(rad) * (radius * 0.72f)};
            dl.drawLine(center, tip, std::max(1.5f, 2.0f * scale), guik::Color{0.94f, 0.95f, 0.96f, 1.0f});

            if (hasName) {
                dl.pushClip(r);
                dl.drawText({r.x, r.y + r.h - labelH, r.w, labelH}, ds::toUpperAscii(k.name),
                            guik::Color{0.82f, 0.84f, 0.88f, 1.0f}, std::max(7.5f, 9.5f * scale),
                            guik::FontFamilyKind::UiSans, 600, guik::TextAlignH::Center, guik::TextAlignV::Middle);
                dl.popClip();
            }
        }
    } else if (c.type == "UiSlider") {
        const auto& s = static_cast<const UiSlider&>(c);
        const double span = (s.maxValue > s.minValue) ? (s.maxValue - s.minValue) : 1.0;
        const double normD = std::clamp((s.currentValue - s.minValue) / span, 0.0, 1.0);
        if (!drawFilmstripFrame(s.filmstripPath, std::max(1, s.frameCount), normD, s.filmstripHorizontal)) {
            const float norm = static_cast<float>(normD);
            if (s.isVertical) {
                const float trackW = std::max(4.0f, 6.0f * scale);
                const guik::RectF tr{r.center().x - trackW * 0.5f, r.y + 4.0f * scale, trackW, std::max(8.0f, r.h - 8.0f * scale)};
                dl.drawRoundedRect(tr, trackW * 0.5f, guik::Color{0.08f, 0.09f, 0.11f, 1.0f});
                const float thumbY = tr.y + (1.0f - norm) * (tr.h - 10.0f * scale);
                dl.drawRoundedRect({tr.x - 4.0f * scale, thumbY, tr.w + 8.0f * scale, 10.0f * scale},
                                   3.0f * scale, accent);
            } else {
                const float trackH = std::max(4.0f, 6.0f * scale);
                const guik::RectF tr{r.x + 4.0f * scale, r.center().y - trackH * 0.5f, std::max(8.0f, r.w - 8.0f * scale), trackH};
                dl.drawRoundedRect(tr, trackH * 0.5f, guik::Color{0.08f, 0.09f, 0.11f, 1.0f});
                const float thumbX = tr.x + norm * (tr.w - 10.0f * scale);
                dl.drawRoundedRect({thumbX, tr.y - 4.0f * scale, 10.0f * scale, tr.h + 8.0f * scale},
                                   3.0f * scale, accent);
            }
        }
    } else if (c.type == "UiButton") {
        const auto& b = static_cast<const UiButton&>(c);
        const std::string& imgP = (b.isPressed && !b.imagePathOn.empty())
            ? b.imagePathOn
            : (!b.imagePathOff.empty() ? b.imagePathOff : b.imagePathOn);
        const bool drewArt = drawFilmstripFrame(imgP, 1, 0.0, false);
        if (!drewArt) {
            const guik::Color fill = b.isPressed ? accent.withAlpha(0.32f) : guik::Color{0.16f, 0.17f, 0.20f, 1.0f};
            const guik::Color border = b.isPressed ? accent : theme.color.border.strong;
            dl.drawRoundedRect(r, 4.0f * scale, fill, border, 1.2f);
        }
        if (!b.name.empty() && !drewArt) {
            dl.pushClip(r);
            dl.drawText(r, ds::toUpperAscii(b.name),
                        b.isPressed ? guik::Color::white() : guik::Color{0.84f, 0.86f, 0.90f, 1.0f},
                        std::max(8.0f, 10.0f * scale), guik::FontFamilyKind::UiSans, 600,
                        guik::TextAlignH::Center, guik::TextAlignV::Middle);
            dl.popClip();
        }
    } else if (c.type == "UiMenu") {
        const auto& menu = static_cast<const UiMenu&>(c);
        const guik::Color bg = parseDsColor(menu.bgColorHex).value_or(guik::Color{0.13f, 0.14f, 0.17f, 1.0f});
        const guik::Color fg = parseDsColor(menu.textColorHex).value_or(guik::Color{0.92f, 0.93f, 0.95f, 1.0f});
        dl.drawRoundedRect(r, 4.0f * scale, bg, theme.color.border.strong, 1.0f);
        const std::string lbl = menu.options.empty() ? (menu.name.empty() ? "Menu" : menu.name) : menu.options.front();
        dl.drawText({r.x + 8.0f * scale, r.y, std::max(8.0f, r.w - 24.0f * scale), r.h}, lbl, fg,
                    fs, guik::FontFamilyKind::UiSans, 500, guik::TextAlignH::Left, guik::TextAlignV::Middle);
        dl.drawText({r.x + r.w - 18.0f * scale, r.y, 14.0f * scale, r.h}, "v", fg,
                    fs * 0.85f, guik::FontFamilyKind::UiSans, 700, guik::TextAlignH::Center, guik::TextAlignV::Middle);
    } else if (c.type == "UiXYPad") {
        const auto& xy = static_cast<const UiXYPad&>(c);
        const guik::Color bg = parseDsColor(xy.fillColorHex).value_or(guik::Color{0.08f, 0.09f, 0.11f, 1.0f});
        const guik::Color ind = parseDsColor(xy.indicatorColorHex).value_or(accent);
        dl.drawRoundedRect(r, 4.0f * scale, bg, theme.color.border.strong, 1.0f);
        const float px = r.x + static_cast<float>(std::clamp(xy.currentX, 0.0, 1.0)) * r.w;
        const float py = r.y + (1.0f - static_cast<float>(std::clamp(xy.currentY, 0.0, 1.0))) * r.h;
        dl.drawLine({px, r.y}, {px, r.y + r.h}, 1.0f, ind.withAlpha(0.35f));
        dl.drawLine({r.x, py}, {r.x + r.w, py}, 1.0f, ind.withAlpha(0.35f));
        dl.drawCircle({px, py}, std::max(3.5f, 5.5f * scale), ind, guik::Color::white(), 1.0f);
    } else if (c.type == "UiOscilloscope") {
        const auto& osc = static_cast<const UiOscilloscope&>(c);
        const guik::Color bg = parseDsColor(osc.bgColorHex).value_or(guik::Color{0.05f, 0.07f, 0.06f, 1.0f});
        const guik::Color lineCol = parseDsColor(osc.lineColorHex).value_or(guik::Color{0.25f, 0.88f, 0.48f, 1.0f});
        dl.drawRoundedRect(r, 4.0f * scale, bg, theme.color.border.subtle, 1.0f);
        const int segs = 24;
        guik::Vec2F prev{};
        for (int i = 0; i <= segs; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(segs);
            const float x = r.x + 6.0f * scale + t * std::max(4.0f, r.w - 12.0f * scale);
            const float y = r.center().y + std::sin(t * kPi * 4.0f) * (r.h * 0.30f);
            if (i > 0) dl.drawLine(prev, {x, y}, 1.5f, lineCol);
            prev = {x, y};
        }
    } else if (c.type == "UiKeyboard") {
        const auto& kb = static_cast<const UiKeyboard&>(c);
        drawPianoOctaves(dl, r, kb.loNote, kb.hiNote, {}, theme);
    } else {
        dl.drawRoundedRect(r, 4.0f * scale, theme.color.bg.surface_elevated, theme.color.border.strong, 1.0f);
        dl.drawText(r, c.name.empty() ? c.type : c.name, theme.color.text.primary, fs,
                    guik::FontFamilyKind::UiSans, 500, guik::TextAlignH::Center, guik::TextAlignV::Middle);
    }

    if (showEditChrome && selected) {
        dl.drawRoundedRect(r, 2.0f, guik::Color::transparent(), accent, 2.0f);
        const float hs = 7.0f;
        dl.drawRoundedRect({r.x + r.w - hs * 0.5f, r.y + r.h - hs * 0.5f, hs, hs}, 1.0f, accent,
                           guik::Color::white(), 1.0f);
    }
}

void DsNativeCanvas::onRender(guik::DrawList& dl, const guik::ThemeTokens& theme) {
    const auto boundsR = bounds();
    if (boundsR.w <= 8.0f || boundsR.h <= 8.0f) return;

    // Workspace mat behind the player chrome
    dl.drawRoundedRect(boundsR, 6.0f, theme.color.bg.canvas, theme.color.border.subtle, 1.0f);

    auto* pm = m_ctrl.getProjectManager();
    if (!pm) return;

    const LayoutMetrics m = computeMetrics();
    dl.pushClip(boundsR);

    // Subtle drop shadow + complete Decent Sampler player frame
    dl.drawShadow(m.frameRect, guik::CornerRadii::all(8.0f * m.scale), 14.0f * m.scale, {0.0f, 4.0f * m.scale},
                  guik::Color{0.0f, 0.0f, 0.0f, 0.45f});

    // 1) Top Decent Sampler Preset Header Bar
    std::string activePreset = pm->getCurrentProjectName();
    if (auto* prm = pm->getPresetManager(); prm && prm->getPresetCount() > 0) {
        activePreset = prm->getPresetName(prm->getActivePresetIndex());
    }
    renderDecentSamplerTopBar(dl, m.topBarRect, m.scale, activePreset,
                              pm->getAudioState()->getGlobalVolume(), theme);

    // 2) Instrument Surface (logical width x height) + bgColor + bgImage (BUG-04)
    const auto* uiState = pm->getUiState();
    const guik::Color surfaceBg = (uiState && !uiState->getBgColorHex().empty())
        ? parseDsColor(uiState->getBgColorHex()).value_or(guik::Color{0.095f, 0.10f, 0.115f, 1.0f})
        : guik::Color{0.095f, 0.10f, 0.115f, 1.0f};
    dl.drawRoundedRect(m.surfaceRect, 0.0f, surfaceBg, theme.color.border.subtle, 1.0f);

    if (uiState && !uiState->getBgImage().empty()) {
        if (const CachedTexture* bgTex = getOrLoadTexture(uiState->getBgImage()); bgTex && bgTex->handle != 0) {
            dl.pushClip(m.surfaceRect);
            if (uiState->getBgMode() == BgMode::Absolute) {
                const guik::RectF dst{
                    m.surfaceRect.x,
                    m.surfaceRect.y,
                    static_cast<float>(bgTex->width) * m.scale,
                    static_cast<float>(bgTex->height) * m.scale
                };
                dl.drawImage(dst, bgTex->handle, 0.0f);
            } else {
                dl.drawImage(m.surfaceRect, bgTex->handle, 0.0f);
            }
            dl.popClip();
        }
    }

    if (!m_liveMode && m_showGrid) {
        const float stepPx = kGridMajor * m.scale;
        if (stepPx >= 6.0f) {
            const guik::Color gridCol = guik::Color{1.0f, 1.0f, 1.0f, 0.045f};
            for (float gx = m.surfaceRect.x + stepPx; gx < m.surfaceRect.x + m.surfaceRect.w; gx += stepPx) {
                dl.drawLine({gx, m.surfaceRect.y}, {gx, m.surfaceRect.y + m.surfaceRect.h}, 1.0f, gridCol);
            }
            for (float gy = m.surfaceRect.y + stepPx; gy < m.surfaceRect.y + m.surfaceRect.h; gy += stepPx) {
                dl.drawLine({m.surfaceRect.x, gy}, {m.surfaceRect.x + m.surfaceRect.w, gy}, 1.0f, gridCol);
            }
        }
    }

    dl.pushClip(m.surfaceRect);
    const ds::Uuid selId = m_selection.selectedUiComponentId();
    auto texLookup = [this](const std::string& path) -> const CachedTexture* {
        return getOrLoadTexture(path);
    };
    for (const UiComponent* c : sortedComponents(pm)) {
        const guik::RectF r = componentScreenRect(*c, m);
        renderComponentVisual(dl, *c, r, m.scale, theme, c->id == selId, !m_liveMode, texLookup);
    }
    dl.popClip();

    // 3) Bottom Decent Sampler Keyboard Strip
    renderDecentSamplerKeyboard(dl, m.keyboardRect, m.scale,
                                pm->getAudioState()->getKeyboardColors(), theme);

    dl.popClip();
}

std::vector<uint8_t> DsNativeCanvas::renderBackgroundPng(const ProjectManager* pm,
                                                         const guik::ThemeTokens& theme) {
    if (!pm) return {};
    const auto* uiState = pm->getUiState();
    const int w = std::clamp(uiState ? uiState->getWidth() : 812, 64, 4096);
    const int h = std::clamp(uiState ? uiState->getHeight() : 375, 64, 4096);

    if (uiState && !uiState->getBgImage().empty()) {
        const std::string bgAbs = pm->resolveAssetPath(uiState->getBgImage());
        if (!bgAbs.empty() && ds::fileExists(bgAbs)) {
            std::vector<uint8_t> customBytes;
            if (ds::readFileBytes(bgAbs, customBytes) && !customBytes.empty()) {
                return customBytes;
            }
        }
    }

    guik::OffscreenSdfRenderer renderer;
    if (!renderer.initialize()) return {};
    const guik::SurfaceHandle surf = renderer.createSurface(nullptr, w, h, true);
    if (!surf) {
        renderer.shutdown();
        return {};
    }

    guik::DrawList dl;
    const guik::RectF full{0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)};
    dl.drawRoundedRect(full, 0.0f, guik::Color{0.095f, 0.10f, 0.115f, 1.0f});

    // Render non-interactive background elements (shapes, lines, images, labels) onto faceplate
    for (const UiComponent* c : sortedComponents(pm)) {
        if (c->type == "UiShape" || c->type == "UiLine" || c->type == "UiImage" || c->type == "UiLabel") {
            const guik::RectF r{
                static_cast<float>(c->x),
                static_cast<float>(c->y),
                std::max(1.0f, static_cast<float>(c->width)),
                std::max(1.0f, static_cast<float>(c->height))
            };
            renderComponentVisual(dl, *c, r, 1.0f, theme, false, false);
        }
    }

    renderer.renderFrame(surf, dl, guik::Color{0.095f, 0.10f, 0.115f, 1.0f}, 1.0f);
    std::vector<uint8_t> png = renderer.encodeSurfacePng(surf);
    renderer.destroySurface(surf);
    renderer.shutdown();
    return png;
}

} // namespace ds::ui
