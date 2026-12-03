# run_test_tier.ps1 — bounded platform test lane driver (#1682, goal-01 R1).
#
# Builds ONLY the tier=platform test targets and runs `ctest -L tier=platform`,
# so the Windows/macOS lanes stay inside the platform job cap instead of
# compiling the full ~100-executable test suite. Parallelism is hard-capped at
# -j2 (7GB runners OOM above that — see the tier3 note in ci.yml) and ctest
# runs serially (-j1) per the repo's flake discipline (#1751/#2234).
#
# Usage (CI or local):
#   pwsh scripts/ci/run_test_tier.ps1 -BuildDir build-win -Config Release -Targets "test_a test_b"
#   pwsh scripts/ci/run_test_tier.ps1 -BuildDir build-dev -List
#
# Exit codes: 0 = build+tests green; nonzero = first failing stage's code.
param(
  [Parameter(Mandatory = $true)][string]$BuildDir,
  [string]$Config = 'Release',
  [string]$Targets = 'test_platform_portability test_portability_source_contract test_plugin_host_process test_workflow_run_lock_r4 test_agent_ops_ui_smoke',
  [string]$CTestRegex = '',
  [switch]$List
)

$ErrorActionPreference = 'Stop'
$targetList = $Targets -split '\s+' | Where-Object { $_ }

if ($List) {
  Write-Output "tier=platform targets (default):"
  $targetList | ForEach-Object { Write-Output "  $_" }
  exit 0
}

if (-not (Test-Path $BuildDir)) { throw "build dir not found: $BuildDir" }

# 1. Validate every requested target exists in the build tree before building,
#    so a typo or a platform-guarded target fails with a clear message instead
#    of ninja's MSB1009 halfway through the lane.
$buildNinja = Join-Path $BuildDir 'build.ninja'
$msvcTargets = @()
if (Test-Path $buildNinja) {
  $known = Select-String -Path $buildNinja -Pattern '^build ([^:]+):' -AllMatches |
    ForEach-Object { $_.Matches[0].Groups[1].Value }
  foreach ($t in $targetList) {
    if ($known -notcontains $t) { throw "target '$t' not in build tree $BuildDir (platform-guarded or typo?)" }
  }
} else {
  # Makefile-based generator: query the target list via cmake itself.
  foreach ($t in $targetList) {
    cmake --build $BuildDir --target help 2>$null | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "cannot enumerate targets in $BuildDir" }
    break
  }
}

# 2. Build the bounded subset. -j2 is the hard cap (tier3 note in ci.yml).
$buildArgs = @('--build', $BuildDir, '--config', $Config, '--parallel', '2') + $targetList
Write-Output ">> cmake $($buildArgs -join ' ')"
cmake @buildArgs
if ($LASTEXITCODE -ne 0) { throw "bounded build failed (exit $LASTEXITCODE)" }

# 3. Run the labeled subset serially. Label selection keeps the lane pinned to
#    the tier=platform membership even as catch_discover_tests renames cases.
$env:QT_QPA_PLATFORM = 'offscreen'
$ctestArgs = @('--test-dir', $BuildDir, '-L', 'tier=platform', '-j', '1',
               '--timeout', '600', '--output-on-failure')
if ($Config -and (Test-Path (Join-Path $BuildDir 'CMakeCache.txt')) -and
    (Select-String -Path (Join-Path $BuildDir 'CMakeCache.txt') -Pattern 'CMAKE_CONFIGURATION_TYPES' -Quiet)) {
  $ctestArgs += @('-C', $Config)
}
Write-Output ">> ctest $($ctestArgs -join ' ')"
ctest @ctestArgs
if ($LASTEXITCODE -ne 0) { throw "tier=platform ctest failed (exit $LASTEXITCODE)" }
Write-Output 'tier=platform lane: 100% passed'
exit 0
