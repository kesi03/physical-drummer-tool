# deploy.ps1 - copy the freshly built plugin into the standard system
# plugin folders so Reason/a DAW picks it up without the installer.
#
# Usage:
#   pwsh scripts/deploy.ps1                  # build (if needed) + deploy
#   pwsh scripts/deploy.ps1 -NoBuild         # deploy existing build/dist
#   pwsh scripts/deploy.ps1 -Uninstall       # remove from system folders
#   pwsh scripts/deploy.ps1 -Config Release  # build config (default Release)
#
# Needs Administrator rights (writes to C:\Program Files\Common Files).
# Re-run after every build while developing; restart the DAW (or rescan
# plugins) afterwards.

param(
  [string]$DistDir = "build\dist",
  [string]$Config = "Release",
  [switch]$NoBuild,
  [switch]$Uninstall
)
$ErrorActionPreference = "Stop"

$repo = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
if (-not $NoBuild -and -not $Uninstall) {
  Write-Host "Building ($Config)..."
  cmake --build (Join-Path $repo "build") --config $Config -j
  if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

$isAdmin = ([Security.Principal.WindowsPrincipal] `
  [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
  Write-Warning "Not running as Administrator - copying to Program Files will fail."
  Write-Warning "Re-run from an elevated PowerShell."
}

$vst3Dest = Join-Path ${env:CommonProgramFiles} "VST3\PhysicalDrummer.vst3"
$clapDest = Join-Path ${env:CommonProgramFiles} "CLAP\PhysicalDrummer.clap"

if ($Uninstall) {
  if (Test-Path $vst3Dest) { Remove-Item -Recurse -Force $vst3Dest; Write-Host "removed $vst3Dest" }
  if (Test-Path $clapDest) { Remove-Item -Force $clapDest; Write-Host "removed $clapDest" }
  Write-Host "Uninstall complete. Restart your DAW."
  exit 0
}

$srcVst3 = Join-Path $repo "$DistDir\PhysicalDrummer.vst3"
$srcClap = Join-Path $repo "$DistDir\PhysicalDrummer.clap"
if (-not (Test-Path $srcVst3)) { throw "missing $srcVst3 - build first (without -NoBuild)" }
if (-not (Test-Path $srcClap)) { throw "missing $srcClap - build first (without -NoBuild)" }

# VST3 bundle (replace wholesale so stale files cannot linger)
if (Test-Path $vst3Dest) { Remove-Item -Recurse -Force $vst3Dest }
Copy-Item -Recurse $srcVst3 $vst3Dest
Write-Host "deployed VST3 -> $vst3Dest"

# CLAP single file
Copy-Item -Force $srcClap $clapDest
Write-Host "deployed CLAP -> $clapDest"

Write-Host ""
Write-Host "Done. Restart your DAW (Reason: close/reopen the plugin window,"
Write-Host "or rescan plugins) to load the new build."
