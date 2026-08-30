<#
.SYNOPSIS
    Package Cotangent2 into a single-file Windows installer.

.DESCRIPTION
    Two stages:
      1. UnrealBuildTool/UAT BuildCookRun -> a staged folder under Build/Archive/Windows
      2. Inno Setup                       -> Build/Installer/Cotangent2-Setup-<version>.exe

    Used both by .github/workflows/release.yml and by hand on a dev machine.
    Requires UE 5.5 and (unless -SkipInstaller) Inno Setup 6.

.EXAMPLE
    ./Installer/build-release.ps1
    ./Installer/build-release.ps1 -Configuration Development -Version 0.1.0
#>
[CmdletBinding()]
param(
    # Shipping is the release default. Development keeps asserts/logging and builds faster.
    [ValidateSet('Development', 'Shipping', 'Test')]
    [string] $Configuration = 'Shipping',

    # Defaults to the current git tag, else 0.0.0-dev.
    [string] $Version = '',

    # UE 5.5 root (the folder containing Engine\). Defaults to $env:UE_ROOT, then registry.
    [string] $EngineRoot = $env:UE_ROOT,

    # Stage/cook only - skip Inno Setup. Useful when iterating on the build itself.
    [switch] $SkipInstaller,

    # Reuse existing cooked/staged output and only rebuild the installer.
    [switch] $InstallerOnly
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$RepoRoot    = Split-Path -Parent $PSScriptRoot
$UProject    = Join-Path $RepoRoot 'Cotangent2.uproject'
$ArchiveDir  = Join-Path $RepoRoot 'Build\Archive'
$StageDir    = Join-Path $ArchiveDir 'Windows'
$OutputDir   = Join-Path $RepoRoot 'Build\Installer'
$IssPath     = Join-Path $PSScriptRoot 'Cotangent2.iss'

function Write-Step($Message) { Write-Host "`n==> $Message" -ForegroundColor Cyan }

if (-not (Test-Path $UProject)) { throw "Cotangent2.uproject not found at $UProject" }

# --- Resolve engine root -----------------------------------------------------
function Resolve-EngineRoot {
    param([string] $Explicit)

    if ($Explicit) {
        if (Test-Path (Join-Path $Explicit 'Engine\Build\BatchFiles\RunUAT.bat')) { return $Explicit }
        throw "EngineRoot '$Explicit' does not contain Engine\Build\BatchFiles\RunUAT.bat"
    }

    # Launcher-installed engines register here.
    $key = 'HKLM:\SOFTWARE\EpicGames\Unreal Engine\5.5'
    if (Test-Path $key) {
        $dir = (Get-ItemProperty $key -ErrorAction SilentlyContinue).InstalledDirectory
        if ($dir -and (Test-Path (Join-Path $dir 'Engine\Build\BatchFiles\RunUAT.bat'))) { return $dir }
    }

    # Source builds register themselves under HKCU as {GUID}/name -> path.
    $builds = 'HKCU:\Software\Epic Games\Unreal Engine\Builds'
    if (Test-Path $builds) {
        $props = Get-ItemProperty $builds
        foreach ($p in $props.PSObject.Properties) {
            if ($p.Name -like 'PS*') { continue }
            $dir = $p.Value
            if ($dir -is [string] -and (Test-Path (Join-Path $dir 'Engine\Build\BatchFiles\RunUAT.bat'))) { return $dir }
        }
    }

    throw @'
Could not locate Unreal Engine 5.5.
Set the UE_ROOT environment variable (or pass -EngineRoot) to the folder containing Engine\,
e.g. C:\Program Files\Epic Games\UE_5.5
'@
}

# --- Resolve version ---------------------------------------------------------
function Resolve-Version {
    param([string] $Explicit)
    if ($Explicit) { return ($Explicit -replace '^v', '') }
    try {
        $tag = & git -C $RepoRoot describe --tags --abbrev=0 2>$null
        if ($LASTEXITCODE -eq 0 -and $tag) { return ($tag.Trim() -replace '^v', '') }
    } catch { }
    return '0.0.0-dev'
}

$Version = Resolve-Version $Version
# Inno's AppVersion tolerates anything, but VersionInfoVersion needs pure numeric x.y.z[.w].
$NumericVersion = if ($Version -match '^(\d+(?:\.\d+){0,3})') { $Matches[1] } else { '0.0.0' }

Write-Host "Cotangent2 release build"
Write-Host "  Version       : $Version (numeric: $NumericVersion)"
Write-Host "  Configuration : $Configuration"

# --- Stage 1: cook + stage ---------------------------------------------------
if (-not $InstallerOnly) {
    $EngineRoot = Resolve-EngineRoot $EngineRoot
    $RunUAT = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
    Write-Host "  Engine        : $EngineRoot"

    Write-Step "BuildCookRun ($Configuration)"
    if (Test-Path $ArchiveDir) { Remove-Item $ArchiveDir -Recurse -Force }

    $uatArgs = @(
        'BuildCookRun'
        "-project=$UProject"
        '-noP4'
        '-platform=Win64'
        "-clientconfig=$Configuration"
        '-target=Cotangent2'
        '-build'
        '-cook'
        '-stage'
        '-pak'
        '-archive'
        "-archivedirectory=$ArchiveDir"
        # No -nocompileeditor: cooking a *code* project runs that project's own editor
        # binary as a commandlet, so UAT needs Binaries\Win64\Cotangent2Editor.target to
        # exist. Skipping the editor build fails the cook with
        # "Could not find file ...\Cotangent2Editor.target". The editor target is only
        # built once and then incrementally reused.
        '-nodebuginfo'
        '-utf8output'
    )

    & $RunUAT @uatArgs
    if ($LASTEXITCODE -ne 0) { throw "RunUAT BuildCookRun failed with exit code $LASTEXITCODE" }
}

if (-not (Test-Path $StageDir)) { throw "Staged build not found at $StageDir" }
$exe = Join-Path $StageDir 'Cotangent2.exe'
if (-not (Test-Path $exe)) { throw "Cotangent2.exe not found in staged output ($StageDir)" }

$stagedMB = [math]::Round(((Get-ChildItem $StageDir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB), 1)
Write-Host "Staged build OK: $StageDir ($stagedMB MB)"

if ($SkipInstaller) { Write-Host "`n-SkipInstaller set; stopping after stage."; return }

# --- Stage 2: installer ------------------------------------------------------
function Resolve-ISCC {
    $cmd = Get-Command iscc.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    # winget installs per-user by default, so check LOCALAPPDATA before Program Files.
    foreach ($p in @(
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
        "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
    )) { if (Test-Path $p) { return $p } }
    throw @'
Inno Setup 6 not found (ISCC.exe).
Install it with:  winget install -e --id JRSoftware.InnoSetup
or re-run with -SkipInstaller to stop after staging.
'@
}

$ISCC = Resolve-ISCC
Write-Step 'Inno Setup'
New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null

& $ISCC `
    "/DAppVersion=$Version" `
    "/DNumericVersion=$NumericVersion" `
    "/DStageDir=$StageDir" `
    "/DOutputDir=$OutputDir" `
    $IssPath
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }

$installer = Get-ChildItem $OutputDir -Filter 'Cotangent2-Setup-*.exe' |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (-not $installer) { throw "Inno Setup reported success but no installer was produced in $OutputDir" }

$sizeMB = [math]::Round($installer.Length / 1MB, 1)
Write-Host "`nInstaller: $($installer.FullName) ($sizeMB MB)" -ForegroundColor Green

# Surface the path for CI to pick up.
if ($env:GITHUB_OUTPUT) {
    "installer=$($installer.FullName)" | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
    "version=$Version"                 | Out-File -FilePath $env:GITHUB_OUTPUT -Append -Encoding utf8
}
