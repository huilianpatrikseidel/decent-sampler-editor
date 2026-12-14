# Decent Sampler Editor — Windows Installer & Packaging Guide

The Windows installer for **Decent Sampler Editor** shares the exact same **Gauderio UI Kit (GUIK)** design pipeline used by **EXIF GUI Editor** (`SetupArchitecture=x64` in Inno Setup 7), with no static raster banner or third-party wrapper kit.

## GUIK Integration Tokens & Live Shader Sidebar

1. **Generate Design Tokens (`installer_guik_tokens.iss`)**
   Run `guik_inno_tokens` from `gauderio-ui-kit` with Decent Sampler Editor's brand orange accent (`#FF6600`):
   ```powershell
   guik_inno_tokens.exe --accent #FF6600 --out installer\installer_guik_tokens.iss
   ```
   - `COLOR_PRIMARY_ACCENT`, `COLOR_PRIMARY_HOVER`, `COLOR_CANVAS_BG`, `COLOR_CARD_SURFACE`, `FONT_FAMILY` (`Jost`), and `FONT_MONO` (`Space Mono`) are derived directly from `ThemeManager::buildPreset(ThemePreset::DarkStudio)` + OKLCH accent harmonization.
   - `GUIK_SPLASH_BG_RGB = $101116` and `GUIK_SPLASH_ACCENT_RGB = $FF6600` match the desktop SplashWindow and AboutDialog hero gradient.

2. **Real-Time Procedural Sidebar Shader (`guik_inno_splash.dll`)**
   - Bundle `guik_inno_splash.dll` (built alongside `guik_inno_tokens` in `gauderio-ui-kit`) under `[Files]` with `Flags: dontcopy`.
   - Attach to the installer's left `SidebarPanel` (`DoubleBuffered := True`) via `GuikSplashAttach(SidebarPanel.Handle, GUIK_SPLASH_BG_RGB, GUIK_SPLASH_ACCENT_RGB, 0, 30)`. Passing `patternId = 0` (`AutoByAccentHue`) with `#FF6600` automatically selects Pattern 0 (`SilkRibbons`).

3. **Typography**
   - Bundle `Jost-{Regular,Medium,SemiBold,Bold}.ttf` and `SpaceMono-Regular.ttf` from `gauderio-ui-kit/assets/fonts/` and register them privately during setup via `AddFontResourceExW(..., FR_PRIVATE, 0)`.

## Auto-Updater Manifest (`latest.json`)

Decent Sampler Editor reads:
```
https://github.com/huilianpatrikseidel/decent-sampler-editor/releases/latest/download/latest.json
```
App ID (`EGE` parity): `io.github.huilianpatrikseidel.DecentSamplerEditor`.

Each release publishes `latest.json` containing `version`, `release_date`, `release_notes_url`, localized `changelog` (`en-US`, `pt-BR`), and `assets`:
- `windows_x64`: `.exe` installer URL, `sha256`, `size_bytes`, `installer_args: "/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS"`
- `macos_universal`: `.dmg` / `.zip` URL, `sha256`, `size_bytes`
- `linux_flatpak`: `flathub_id: "io.github.huilianpatrikseidel.DecentSamplerEditor"`
