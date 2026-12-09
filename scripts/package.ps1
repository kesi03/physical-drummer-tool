# package.ps1 - build the Windows installer (or a zip fallback).
# Usage: pwsh scripts/package.ps1 [-DistDir build\dist] [-OutDir out] [-Version X]
# Version defaults to the CMake project version (single source of truth).
param(
  [string]$DistDir = "build\dist",
  [string]$OutDir = "out",
  [string]$Version = ""
)
$ErrorActionPreference = "Stop"

if (-not $Version) {
  $cmake = Get-Content CMakeLists.txt -Raw
  if ($cmake -match 'project\(PhysicalDrummer VERSION ([0-9][0-9.]*)') {
    $Version = $Matches[1]
  }
}
$Version = $Version.TrimStart('v')
if (-not $Version) { $Version = "1.0.0" }
Write-Host "packaging version $Version"
New-Item -ItemType Directory -Force $OutDir | Out-Null

# Always produce a plain zip of the staged plugins.
$zip = Join-Path $OutDir "PhysicalDrummer-$Version-win64.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$DistDir\PhysicalDrummer.clap", "$DistDir\PhysicalDrummer.vst3" -DestinationPath $zip
Write-Host "wrote $zip"

# Installer via Inno Setup when available (preinstalled on GitHub windows runners).
$iscc = $null
foreach ($cand in @(
  "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
  "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
  "C:\Program Files\Inno Setup 6\ISCC.exe")) {
  if (Test-Path $cand) { $iscc = $cand; break }
}
if (-not $iscc) {
  $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
  if ($cmd) { $iscc = $cmd.Source }
}
if ($iscc) {
  $stage = (Resolve-Path $DistDir).Path
  $repo = (Resolve-Path .).Path
  & $iscc "/DMyAppVersion=$Version" "/O$OutDir" "/DStageDir=$stage" "/DRepoDir=$repo" "packaging\windows\physical-drummer.iss"
  if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE" }
  Write-Host "installer built in $OutDir"
} else {
  Write-Warning "Inno Setup (ISCC.exe) not found - installer skipped, zip only."
}
