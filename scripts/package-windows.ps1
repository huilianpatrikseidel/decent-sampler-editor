param(
    [string]$Preset = "windows-clang-release",
    [string]$GuikDir = "",
    [switch]$SkipBuild,
    [switch]$RunTests,
    [switch]$Sign,
    [string]$CertPfxPath = "",
    [string]$CertPassword = "",
    [string]$CertThumbprint = "",
    [switch]$UseSelfSignedDevCert,
    [switch]$NoTimestamp
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
$ParentRoot = Split-Path -Parent $RepoRoot

if ([string]::IsNullOrWhiteSpace($GuikDir)) {
    $GuikDir = Join-Path $ParentRoot "gauderio-ui-kit"
}

$BuildDir = Join-Path $RepoRoot "build\$Preset"
$DeployDir = Join-Path $RepoRoot "Deploy"
$InstallerDir = Join-Path $RepoRoot "installer"
$AssetsDir = Join-Path $InstallerDir "assets"

if (-not $SkipBuild) {
    $BuildArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", (Join-Path $PSScriptRoot "build.ps1"),
                   "-Preset", $Preset, "-GuikDir", $GuikDir, "-Install")
    if ($RunTests) { $BuildArgs += "-RunTests" }
    & powershell @BuildArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} else {
    Write-Host "[dse-pkg] Skipping compile (-SkipBuild); installing current build into Deploy\..."
    & cmake --install $BuildDir --prefix $DeployDir
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

if (Test-Path (Join-Path $RepoRoot "LICENSE")) {
    Copy-Item (Join-Path $RepoRoot "LICENSE") (Join-Path $DeployDir "LICENSE") -Force
}

$GuikInnoBin = $null
foreach ($Cand in @(
    (Join-Path $BuildDir "_deps\guik"),
    (Join-Path $GuikDir "build\$Preset")
)) {
    if ((Test-Path (Join-Path $Cand "guik_inno_tokens.exe")) -and
        (Test-Path (Join-Path $Cand "guik_inno_splash.dll"))) {
        $GuikInnoBin = $Cand
        break
    }
}

if (-not $GuikInnoBin) {
    $GuikBuildDir = Join-Path $GuikDir "build\$Preset"
    if (-not (Test-Path (Join-Path $GuikBuildDir "CMakeCache.txt"))) {
        Push-Location $GuikDir
        try {
            & cmake --preset $Preset
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        } finally { Pop-Location }
    }
    & cmake --build $GuikBuildDir --target guik_inno_tokens guik_inno_splash
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    $GuikInnoBin = $GuikBuildDir
}

& (Join-Path $GuikInnoBin "guik_inno_tokens.exe") --accent "#FF6600" --out (Join-Path $InstallerDir "installer_guik_tokens.iss")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Copy-Item (Join-Path $GuikInnoBin "guik_inno_splash.dll") (Join-Path $AssetsDir "guik_inno_splash.dll") -Force

$CmakeText = Get-Content (Join-Path $RepoRoot "CMakeLists.txt") -Raw
if ($CmakeText -match 'project\s*\(\s*DecentSamplerEditor\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
    $BaseVersion = $Matches[1]
} else {
    $BaseVersion = "1.0.0"
}
$BuildNum = (Get-Content (Join-Path $RepoRoot "build_number.txt") -Raw).Trim()
$FullVersion = "$BaseVersion.$BuildNum"
Write-Host "[dse-pkg] Packaging Decent Sampler Editor v$FullVersion (Windows x64)..."

$IsccPath = $null
foreach ($Candidate in @(
    "C:\Program Files\Inno Setup 7\ISCC.exe",
    "C:\Program Files (x86)\Inno Setup 7\ISCC.exe"
)) {
    if (Test-Path $Candidate) { $IsccPath = $Candidate; break }
}
if (-not $IsccPath) {
    $Cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($Cmd) { $IsccPath = $Cmd.Source }
}
if (-not $IsccPath) { throw "Inno Setup 7 compiler (ISCC.exe) not found." }

$IssPath = Join-Path $InstallerDir "installer.iss"
$IsccArgs = [System.Collections.Generic.List[string]]::new()
$IsccArgs.Add("/DMyAppVersion=$FullVersion")

$ShouldSign = $Sign -or $UseSelfSignedDevCert -or
              (-not [string]::IsNullOrWhiteSpace($CertPfxPath)) -or
              (-not [string]::IsNullOrWhiteSpace($CertThumbprint))

$PrevPfxEnv = $env:WINDOWS_CERT_PFX_PATH
$PrevPwdEnv = $env:WINDOWS_CERT_PASSWORD
$PrevTpEnv  = $env:WINDOWS_CERT_THUMBPRINT
try {
    if ($ShouldSign) {
        $SignScript = Join-Path $PSScriptRoot "sign-windows.ps1"
        if (-not [string]::IsNullOrWhiteSpace($CertPfxPath)) { $env:WINDOWS_CERT_PFX_PATH = (Resolve-Path $CertPfxPath).Path }
        if (-not [string]::IsNullOrEmpty($CertPassword)) { $env:WINDOWS_CERT_PASSWORD = $CertPassword }
        if (-not [string]::IsNullOrWhiteSpace($CertThumbprint)) { $env:WINDOWS_CERT_THUMBPRINT = $CertThumbprint }

        $SignInvokeArgs = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $SignScript)
        if ($UseSelfSignedDevCert) { $SignInvokeArgs += "-CreateSelfSignedDevCert" }
        if ($NoTimestamp -or $UseSelfSignedDevCert) { $SignInvokeArgs += "-NoTimestamp" }

        Write-Host "[dse-pkg] Signing Deploy\ executables/DLLs/VST3s and guik_inno_splash.dll before packaging..."
        & powershell @SignInvokeArgs -Directory $DeployDir -Path (Join-Path $AssetsDir "guik_inno_splash.dll")
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        $SignToolExtra = ""
        if ($UseSelfSignedDevCert) { $SignToolExtra += " -CreateSelfSignedDevCert" }
        if ($NoTimestamp -or $UseSelfSignedDevCert) { $SignToolExtra += " -NoTimestamp" }
        $IsccArgs.Add("/DEnableSignTool=1")
        $IsccArgs.Add("/Sguik=powershell.exe -NoProfile -ExecutionPolicy Bypass -File `$q$SignScript`$q$SignToolExtra -Path `$f")
    }

    $IsccArgs.Add($IssPath)
    & $IsccPath @IsccArgs
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
finally {
    $env:WINDOWS_CERT_PFX_PATH = $PrevPfxEnv
    $env:WINDOWS_CERT_PASSWORD = $PrevPwdEnv
    $env:WINDOWS_CERT_THUMBPRINT = $PrevTpEnv
}

$SetupExe = Join-Path $RepoRoot "dist\DecentSamplerEditor_Setup.exe"
if (-not (Test-Path $SetupExe)) { throw "Expected installer output not found: $SetupExe" }

$SyncChangelog = Join-Path $PSScriptRoot "sync-changelog.ps1"
if (Test-Path $SyncChangelog) {
    & $SyncChangelog `
        -Version $FullVersion `
        -SyncMetainfoPath (Join-Path $RepoRoot "packaging\flatpak\io.github.huilianpatrikseidel.DecentSamplerEditor.metainfo.xml") `
        -OutReleaseNotesPath (Join-Path $RepoRoot "dist\release-notes.md") | Out-Null
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

& (Join-Path $PSScriptRoot "generate-latest-json.ps1") `
    -Version $FullVersion `
    -WindowsInstallerPath $SetupExe `
    -OutPath (Join-Path $RepoRoot "dist\latest.json")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "[dse-pkg] Windows x64 package ready: $SetupExe"
