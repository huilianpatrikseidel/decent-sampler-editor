#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <guik/guik.hpp>
#include <guik/realtime_sync/latest_frame_mailbox.hpp>
#include <guik/render/offscreen_renderer.hpp>

#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "core/models/ProjectStates.h"
#include "core/models/UiComponents.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

class LivePreviewEngine;

namespace ds::ui {

/// Authentic 1:1 Decent Sampler player surface canvas and visual Edit / Live Preview designer.
class APPUILIB_EXPORT DsNativeCanvas final : public guik::Control {
public:
    DsNativeCanvas(guik::ApplicationContext& app,
                   ApplicationController& ctrl,
                   SelectionState& selection);
    ~DsNativeCanvas() override;

    static constexpr float kTopBarLogicalH = 50.0f;
    static constexpr float kKeyboardLogicalH = 100.0f;
    static constexpr float kFooterLogicalH = 10.0f;
    static constexpr int kDefaultVisibleWhiteKeys = 46; // 46 white keys at 16px/key = 736px
    static constexpr int kDefaultVisibleKeysCount = 78;  // C-2 .. F4 (46 white keys)

    /// Computes DS default keyboard start note from mapped sample/keyboard note ranges.
    [[nodiscard]] static int computeDefaultKeyboardBaseNote(const ProjectManager* pm) noexcept;

    struct CachedTexture {
        guik::TextureHandle handle{0};
        int width{0};
        int height{0};
        bool attempted{false};
    };

    void setLiveMode(bool live) noexcept;
    [[nodiscard]] bool liveMode() const noexcept { return m_liveMode; }

    void setShowGrid(bool show) noexcept { m_showGrid = show; markVisualDirty(); }
    [[nodiscard]] bool showGrid() const noexcept { return m_showGrid; }

    void setSnapToGrid(bool snap) noexcept { m_snapToGrid = snap; }
    [[nodiscard]] bool snapToGrid() const noexcept { return m_snapToGrid; }

    void setZoom(float zoom) noexcept;
    [[nodiscard]] float zoom() const noexcept { return m_zoom; }

    [[nodiscard]] float fitZoom() const noexcept;
    void fitToViewport() noexcept;
    void resetView() noexcept;
    void setPan(float panX, float panY) noexcept;
    [[nodiscard]] guik::Vec2F pan() const noexcept { return {m_panX, m_panY}; }
    void setOnZoomChanged(std::function<void(float)> cb) { m_onZoomChanged = std::move(cb); }

    [[nodiscard]] std::vector<const UiComponent*> sortedComponents(const ProjectManager* pm);

    [[nodiscard]] static std::vector<uint8_t> renderBackgroundPng(const ProjectManager* pm,
                                                                  const guik::ThemeTokens& theme);

    /// Renders the complete 1:1 Decent Sampler player surface (chrome + top bar + components + keyboard) to PNG.
    [[nodiscard]] static std::vector<uint8_t> renderFullPlayerPng(const ProjectManager* pm,
                                                                  const guik::ThemeTokens& theme,
                                                                  const LivePreviewEngine* live = nullptr);

    static void renderComponentVisual(
        guik::DrawList& dl,
        const UiComponent& comp,
        const guik::RectF& screenR,
        float scale,
        const guik::ThemeTokens& theme,
        bool isSelected,
        bool editMode,
        const std::function<const CachedTexture*(const std::string&)>& texLookup = {},
        const LivePreviewEngine* live = nullptr,
        double animTimeSec = 0.0,
        const guik::ScopeFrame<>* scopeFrame = nullptr,
        bool isHovered = false,
        bool isPressed = false,
        const std::function<const CachedTexture*(const std::string&, float, guik::Color, const std::string&)>&
            rotatedLabelLookup = {});

    static void renderDecentSamplerTopBar(guik::DrawList& dl,
                                          const guik::RectF& topBar,
                                          float scale,
                                          const std::string& presetTitle,
                                          double globalVolDb,
                                          const guik::ThemeTokens& theme,
                                          double tuningSt = 0.0,
                                          bool hasMultiplePresets = false);

    static void renderDecentSamplerKeyboard(guik::DrawList& dl,
                                            const guik::RectF& kbRect,
                                            float scale,
                                            const std::vector<KeyboardColor>& keyColors,
                                            const guik::ThemeTokens& theme,
                                            int baseMidiNote = 0,
                                            double pitchBend = 0.0,
                                            double modWheel = 0.0,
                                            const guik::AtomicNoteActivity* noteActivity = nullptr,
                                            int pressedMouseNote = -1);

protected:
    void onPointerEvent(guik::PointerEvent& ev) override;
    void onWheelEvent(guik::WheelEvent& ev) override;
    void onKeyEvent(guik::KeyEvent& ev) override;
    void onRender(guik::DrawList& dl, const guik::ThemeTokens& theme) override;

private:
    enum class DragKind {
        None,
        MoveComp,
        ResizeBR,
        ControlValue,
        XyPad,
        TopVolume,
        TopTuning,
        PitchWheel,
        ModWheel,
        PianoKey,
        PanCanvas
    };

    struct LayoutMetrics {
        float scale{1.0f};
        guik::RectF frameRect;
        guik::RectF topBarRect;
        guik::RectF surfaceRect; // y = topBar.bottom() .. frameRect.bottom()
        guik::RectF keyboardRect;
        guik::RectF footerRect;
    };

    [[nodiscard]] LayoutMetrics computeMetrics() const noexcept;
    [[nodiscard]] guik::Vec2F clampedPanFor(float px, float py, const guik::RectF& r,
                                            float frameW, float frameH) const noexcept;
    void clampPan() noexcept;
    void panBy(float dx, float dy) noexcept;
    void zoomAroundPoint(guik::Vec2F screenPos, float nextZoom) noexcept;
    [[nodiscard]] guik::Vec2F screenToSurface(guik::Vec2F pt, const LayoutMetrics& m) const noexcept;
    [[nodiscard]] guik::RectF componentScreenRect(const UiComponent& c, const LayoutMetrics& m) const noexcept;
    [[nodiscard]] bool hitResizeBR(const guik::RectF& screenR, guik::Vec2F pt) const noexcept;
    [[nodiscard]] std::vector<UiComponent*> sortedMutableComponents() const;

    const CachedTexture* getOrLoadTexture(const std::string& assetPath);
    const CachedTexture* getOrCreateRotatedLabelTexture(const std::string& text,
                                                        float fontSize,
                                                        guik::Color col,
                                                        const std::string& orientation);

    [[nodiscard]] guik::RectF menuPopupRect(const UiMenu& menu, const guik::RectF& menuScreenR,
                                            const LayoutMetrics& m) const noexcept;
    [[nodiscard]] int hitTestPianoNote(guik::Vec2F pt, const LayoutMetrics& m) const noexcept;
    [[nodiscard]] bool hasLiveAnimationNeeds() const noexcept;

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    bool m_liveMode{false};
    bool m_showGrid{true};
    bool m_snapToGrid{true};
    float m_zoom{1.0f};
    float m_panX{0.0f};
    float m_panY{0.0f};
    guik::Vec2F m_panStart{0.0f, 0.0f};
    bool m_spaceHeld{false};
    std::function<void(float)> m_onZoomChanged;

    DragKind m_dragKind{DragKind::None};
    ds::Uuid m_dragCompId{};
    guik::Vec2F m_dragStartLogical{};
    guik::Vec2F m_dragStartScreen{};
    double m_startX{0.0};
    double m_startY{0.0};
    double m_startW{0.0};
    double m_startH{0.0};
    double m_startVal{0.0};

    ds::Uuid m_hoveredCompId{};
    ds::Uuid m_pressedCompId{};
    ds::Uuid m_openMenuId{};
    int m_openMenuHoverIdx{-1};

    int m_kbBaseMidiNote{0}; // Auto-synced per preset (C-2 default, Yamaha C3 = 60)
    std::string m_lastKbPresetKey;
    int m_pressedKeyboardNote{-1};

    std::chrono::steady_clock::time_point m_liveStartTime{std::chrono::steady_clock::now()};
    guik::ScopeFrame<> m_lastScopeFrame{};
    uint64_t m_realtimeWatchId{0};

    std::unique_ptr<guik::OffscreenSdfRenderer> m_vtextRaster;
    std::unordered_map<std::string, CachedTexture> m_texCache;
};

} // namespace ds::ui
