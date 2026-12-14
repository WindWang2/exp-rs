#Requires -Version 5.1
<#
.SYNOPSIS
  Windows build entry point for sicnu_geo_rs (exp-rs).

.DESCRIPTION
  Idempotent developer build script. Locates the newest Visual Studio /
  BuildTools installation via vswhere when cl.exe is not already on PATH,
  imports the MSVC x64 environment into the current process, then runs the
  CMake preset pipeline. All build output stays inside the worktree under
  .build/<preset> so parallel worktrees share ccache hits instead of
  duplicating artifacts.

.PARAMETER Preset
  Configure/build/test preset to use. Default: win-dev.

.PARAMETER Test
  Run ctest --preset <Preset> after a successful build.

.PARAMETER Clean
  Remove the entire .build directory before configuring.

.EXAMPLE
  pwsh -File scripts/build.ps1 -Test
#>
[CmdletBinding()]
param(
  [string]$Preset = 'win-dev',
  [switch]$Test,
  [switch]$Clean
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repoRoot = Split-Path -Parent (Split-Path -Parent $PSCommandPath)
Push-Location $repoRoot
try {

  # --- -Clean: wipe the unified build tree --------------------------------
  if ($Clean) {
    $buildRoot = Join-Path $repoRoot '.build'
    if (Test-Path $buildRoot) {
      Write-Host "Removing $buildRoot"
      Remove-Item -LiteralPath $buildRoot -Recurse -Force
    }
  }

  # --- MSVC environment ---------------------------------------------------
  $clInPath = Get-Command cl.exe -ErrorAction SilentlyContinue
  if (-not $clInPath) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
      Write-Error "cl.exe not on PATH and vswhere.exe not found at '$vswhere'. Install Visual Studio 2022 (or Build Tools) with the C++ workload."
    }
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vsPath) {
      Write-Error 'vswhere found no Visual Studio / Build Tools installation with the C++ x64 toolchain.'
    }
    $vsDevCmd = Join-Path $vsPath 'Common7\Tools\VsDevCmd.bat'
    if (-not (Test-Path $vsDevCmd)) {
      Write-Error "VsDevCmd.bat not found at '$vsDevCmd'."
    }
    Write-Host "Importing MSVC environment from $vsDevCmd"
    $envLines = cmd.exe /c "`"$vsDevCmd`" -arch=amd64 -host_arch=amd64 && set" 2>&1
    if ($LASTEXITCODE -ne 0) {
      Write-Error "VsDevCmd.bat failed: $envLines"
    }
    foreach ($line in $envLines) {
      if ($line -match '^([^=]+)=(.*)$') {
        [System.Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
      }
    }
  }

  # --- Configure / build / test pipeline ----------------------------------
  Write-Host "cmake --preset $Preset"
  & cmake --preset $Preset
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

  Write-Host "cmake --build --preset $Preset"
  & cmake --build --preset $Preset
  if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

  if ($Test) {
    Write-Host "ctest --preset $Preset"
    & ctest --preset $Preset
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
  }

  exit 0
}
finally {
  Pop-Location
}
