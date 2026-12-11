#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <guik/guik.hpp>

#include "common/I18n.h"
#include "common/Utf8.h"
#include "core/AppSettings.h"
#include "core/ApplicationController.h"
#include "core/InitWorker.h"
#include "export/BundleExporter.h"
#include "ui/GuikUiDispatcher.h"
#include "ui/MainWindow.h"
#include "ui/views/UiDesignerWorkspaceView.h"

#ifndef DSE_APP_VERSION
#define DSE_APP_VERSION "2.0.0"
#endif

int main(int argc, char** argv) {
    std::string startupFile;
    for (int i = 1; i < argc; ++i) {
        if (!argv[i]) continue;
        std::string arg = ds::trim(argv[i]);
        if (arg.size() >= 2 && arg.front() == '"' && arg.back() == '"') {
            arg = arg.substr(1, arg.size() - 2);
        }
        if (arg.empty() || arg.front() == '-') continue;
        if (ds::fileExists(arg)) {
            startupFile = arg;
            break;
        }
    }
    // 1. Load user locale & preferences
    auto& settings = AppSettings::instance();
    ds::I18n::instance().setLanguage(settings.language());

    const std::string savedTheme = settings.theme();
    const bool startDark = (savedTheme == "dark") ||
                           (savedTheme == "system" && guik::Win32WindowChrome::systemPrefersDark());

    // 2. Single Accent Color Point: #FF6600 (Gauderio UI Kit derives all OKLCH shades,
    //    WCAG 2.1 pairs, music curves, borders, and procedural Splash/About shaders automatically).
    guik::ApplicationContext app({
        .initial_theme = startDark ? guik::ThemePreset::DarkStudio
                                   : guik::ThemePreset::LightDaylight,
        .accent_color = guik::Color::fromHex("#FF6600"),
        .locale = settings.language() == "pt-BR" ? "pt-BR" : "en-US",
        .headless = false,
    });
    app.setRenderer(guik::createDefaultRenderer(false));

    // 3. Register thread-safe offscreen SDF background PNG rasterizer for .dslibrary/.dsbundle exports
    guik::ThemeTokens exportThemeSnapshot = app.tokens();
    std::mutex exportThemeMutex;
    auto themeConn = app.theme().onThemeChanged.connect([&](const guik::ThemeTokens& t) {
        std::lock_guard lock(exportThemeMutex);
        exportThemeSnapshot = t;
    });
    (void)themeConn;

    BundleExporter::setRasterizer([&](const ProjectManager* pm) {
        guik::ThemeTokens tokensCopy;
        {
            std::lock_guard lock(exportThemeMutex);
            tokensCopy = exportThemeSnapshot;
        }
        return ds::ui::UiDesignerWorkspaceView::renderProjectBackgroundPng(pm, tokensCopy);
    });

    // 4. Boot subsystems asynchronously with SplashWindow and open MainWindow when ready
    ds::GuikUiDispatcher dispatcher(app);
    ApplicationController controller(&dispatcher);
    std::unique_ptr<ds::ui::MainWindow> mainWindow;

    guik::AsyncBootDesc bootDesc;
    bootDesc.splash.app_name = "decent sampler editor";
    bootDesc.splash.subtitle = "instrument authoring & dsp studio";
    bootDesc.splash.version_text = std::string("v") + DSE_APP_VERSION;
    bootDesc.splash.engine_tag = "gauderio ui kit • C++20";
    bootDesc.splash.initial_status = "Initializing studio subsystems...";

    bootDesc.background_init = [&controller](
        const guik::CancellationToken& cancel,
        std::function<void(float, std::string, std::string)> report) -> std::optional<std::string> {
        InitWorker worker(&controller);
        const bool ok = worker.run(
            [&report](int pct, const std::string& msg) {
                report(static_cast<float>(pct) / 100.0f, msg, "dse_core");
            },
            [&cancel]() { return cancel.isCancelled(); });
        if (!ok) {
            return std::string("Failed to initialize Decent Sampler Editor subsystems.");
        }
        return std::nullopt;
    };

    bootDesc.on_ready = [&]() {
        mainWindow = std::make_unique<ds::ui::MainWindow>(app, controller, false);
        if (!startupFile.empty()) {
            mainWindow->openStartupFile(startupFile);
        }
    };

    auto bootHandle = guik::AppWindowShell::bootAsync(app, std::move(bootDesc));
    (void)bootHandle;

    return app.run();
}
