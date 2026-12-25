param(
    [string]$Preset = "windows-clang-release",
    [string]$GuikDir = "",
    [switch]$RunTests,
    [switch]$Install,
    [switch]$Clean,
    [switch]$NoBump,
    [switch]$Reconfigure
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot

# Auto-detect portable Gauderio toolchain if not already on PATH
$ToolchainRoot = Join-Path $env:USERPROFILE ".local\guik-toolchain"
if (Test-Path $ToolchainRoot) {
    $ExtraPaths = @()
    $LlvmDir = Get-ChildItem (Join-Path $ToolchainRoot "llvm-mingw") -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($LlvmDir) { $ExtraPaths += (Join-Path $LlvmDir.FullName "bin") }
    $CmakeDir = Get-ChildItem (Join-Path $ToolchainRoot "cmake") -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($CmakeDir) { $ExtraPaths += (Join-Path $CmakeDir.FullName "bin") }
    $NinjaDir = Join-Path $ToolchainRoot "ninja"
    if (Test-Path $NinjaDir) { $ExtraPaths += $NinjaDir }
    $GitDir = Join-Path $ToolchainRoot "git\cmd"
    if (Test-Path $GitDir) { $ExtraPaths += $GitDir }
    if ($ExtraPaths.Count -gt 0) {
        $env:PATH = ($ExtraPaths -join ";") + ";" + $env:PATH
    }
}

$BuildDir = Join-Path $RepoRoot "build\$Preset"
if ($Clean -and (Test-Path $BuildDir)) {
    Write-Host "[dse] Removing $BuildDir..."
    Remove-Item -Recurse -Force $BuildDir
}

$ConfigArgs = @("--preset", $Preset)

# Reuse pre-fetched guik-deps cache if present (saves ~30s and works offline!)
$WorkspaceDeps = Join-Path (Split-Path -Parent $RepoRoot) ".guik-deps"
$UserDeps = Join-Path $env:USERPROFILE ".local\guik-deps"
if (Test-Path (Join-Path $WorkspaceDeps "sdl3-src")) {
    $ConfigArgs += "-DGUIK_DEPS_DIR=$($WorkspaceDeps -replace '\\', '/')"
    $ConfigArgs += "-DFETCHCONTENT_BASE_DIR=$($WorkspaceDeps -replace '\\', '/')"
} elseif (Test-Path $UserDeps) {
    $DepsCacheFwd = $UserDeps -replace '\\', '/'
    $ConfigArgs += "-DGUIK_DEPS_DIR=$DepsCacheFwd"
    $ConfigArgs += "-DFETCHCONTENT_BASE_DIR=$DepsCacheFwd"
}

if (-not [string]::IsNullOrWhiteSpace($GuikDir)) {
    $GuikDirFwd = $GuikDir -replace '\\', '/'
    $ConfigArgs += "-DDSE_GUIK_DIR=$GuikDirFwd"
}

Push-Location $RepoRoot
try {
    $EffectiveGuikDir = if (-not [string]::IsNullOrWhiteSpace($GuikDir)) {
        $GuikDir
    } else {
        Join-Path (Split-Path -Parent $RepoRoot) "gauderio-ui-kit"
    }
    $BumpScript = Join-Path $EffectiveGuikDir "cmake\GuikBumpBuild.cmake"
    if (Test-Path $BumpScript) {
        $BumpFlag = if ($NoBump) { "ON" } else { "OFF" }
        & cmake "-DSRC_DIR=$($RepoRoot -replace '\\', '/')" "-DNO_BUMP=$BumpFlag" -P $BumpScript
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    $NeedsConfigure = $Clean -or $Reconfigure -or -not (Test-Path (Join-Path $BuildDir "build.ninja"))
    if ($NeedsConfigure) {
        Write-Host "[dse] Configuring preset: $Preset"
        & cmake @ConfigArgs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    Write-Host "[dse] Building preset: $Preset"
    & cmake --build --preset $Preset -j
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    if ($RunTests) {
        Write-Host "[dse] Running Catch2 test suite..."
        & ctest --preset $Preset --output-on-failure
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }

    if ($Install) {
        $DeployDir = Join-Path $RepoRoot "Deploy"
        if (Test-Path $DeployDir) {
            Write-Host "[dse] Cleaning legacy artifacts from $DeployDir..."
            Remove-Item -Recurse -Force $DeployDir
        }
        Write-Host "[dse] Installing release bundle to $DeployDir..."
        & cmake --install $BuildDir --prefix $DeployDir
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} finally {
    Pop-Location
}
