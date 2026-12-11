#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <guik/guik.hpp>

#include "common/Uuid.h"
#include "core/ApplicationController.h"
#include "core/models/UiComponents.h"
#include "ui/AppUiLibExport.h"
#include "ui/SelectionState.h"

namespace ds::ui {

/// Native Decent Sampler UI Designer & Player Preview canvas (custom guik::Control, NOT guik::DesignerCanvas).
/// Renders the authentic Decent Sampler player chrome (top preset bar, instrument faceplate,
/// native DS controls, and bottom piano keyboard) with Edit Mode (select/drag/resize/snap)
/// and Live Preview Mode (interactive knob/slider/button/XY testing).
class APPUILIB_EXPORT DsNativeCanvas final : public guik::Control {
public:
    DsNativeCanvas(guik::ApplicationContext& app,
                   ApplicationController& ctrl,
                   SelectionState& selection);
    ~DsNativeCanvas() override;

    void setLiveMode(bool live) noexcept;
    [[nodiscard]] bool isLiveMode() const noexcept { return m_liveMode; }

    void setShowGrid(bool show) noexcept { m_showGrid = show; markVisualDirty(); }
    [[nodiscard]] bool showGrid() const noexcept { return m_showGrid; }

    void setSnapToGrid(bool snap) noexcept { m_snapToGrid = snap; }
    [[nodiscard]] bool snapToGrid() const noexcept { return m_snapToGrid; }

    void setZoom(float zoom) noexcept;
    [[nodiscard]] float zoom() const noexcept { return m_zoom; }

    /// Renders only static faceplate & visual background elements into a PNG byte buffer for bundle export.
    [[nodiscard]] static std::vector<uint8_t> renderBackgroundPng(
        const ProjectManager* pm,
        const guik::ThemeTokens& theme);

    void onPointerEvent(guik::PointerEvent& ev) override;
    void onWheelEvent(guik::WheelEvent& ev) override;
    void onKeyEvent(guik::KeyEvent& ev) override;
    void onRender(guik::DrawList& dl, const guik::ThemeTokens& theme) override;

private:
    enum class DragKind : uint8_t {
        None = 0,
        MoveComponent,
        ResizeBR,
        LiveKnob,
        LiveSlider,
        LiveXYPad
    };

    struct LayoutMetrics {
        guik::RectF frameRect{};    // Complete Decent Sampler player chrome (top bar + surface + keyboard)
        guik::RectF topBarRect{};   // 52px scaled DS top header bar
        guik::RectF surfaceRect{};  // Logical W x H instrument faceplate
        guik::RectF keyboardRect{}; // 64px scaled bottom piano bar
        float scale{1.0f};
    };

    [[nodiscard]] LayoutMetrics computeMetrics() const noexcept;
    [[nodiscard]] guik::Vec2F screenToSurface(guik::Vec2F pt, const LayoutMetrics& m) const noexcept;
    [[nodiscard]] std::vector<UiComponent*> sortedMutableComponents() const;
    [[nodiscard]] static std::vector<const UiComponent*> sortedComponents(const ProjectManager* pm);
    [[nodiscard]] guik::RectF componentScreenRect(const UiComponent& c, const LayoutMetrics& m) const noexcept;
    [[nodiscard]] bool hitResizeBR(const guik::RectF& screenR, guik::Vec2F pt) const noexcept;

    struct CachedTexture {
        guik::TextureHandle handle{0};
        int width{0};
        int height{0};
        bool attempted{false};
    };

    using TexResolverFn = guik::TextureHandle (*)(void* userData, const std::string& path, int& outW, int& outH);

    [[nodiscard]] const CachedTexture* getOrLoadTexture(const std::string& assetPath);

    static void renderComponentVisual(guik::DrawList& dl,
                                      const UiComponent& c,
                                      const guik::RectF& r,
                                      float scale,
                                      const guik::ThemeTokens& theme,
                                      bool selected,
                                      bool showEditChrome,
                                      const std::function<const CachedTexture*(const std::string&)>& texLookup = {});

    static void renderDecentSamplerTopBar(guik::DrawList& dl,
                                          const guik::RectF& topBar,
                                          float scale,
                                          const std::string& presetTitle,
                                          double globalVolDb,
                                          const guik::ThemeTokens& theme);

    static void renderDecentSamplerKeyboard(guik::DrawList& dl,
                                            const guik::RectF& kbRect,
                                            float scale,
                                            const std::vector<KeyboardColor>& keyColors,
                                            const guik::ThemeTokens& theme);

    guik::ApplicationContext& m_app;
    ApplicationController& m_ctrl;
    SelectionState& m_selection;

    bool m_liveMode{false};
    bool m_showGrid{true};
    bool m_snapToGrid{true};
    float m_zoom{1.0f};

    DragKind m_dragKind{DragKind::None};
    ds::Uuid m_dragCompId{};
    guik::Vec2F m_dragStartLogical{};
    double m_startX{0.0};
    double m_startY{0.0};
    double m_startW{0.0};
    double m_startH{0.0};
    double m_startVal{0.0};
    guik::Vec2F m_dragStartScreen{};
    std::unordered_map<std::string, CachedTexture> m_texCache;
};

} // namespace ds::ui
