# run_pi_windows_acceptance.ps1 — Windows one-command Pi acceptance lane.
#
# One command on a Windows host:
#   1. prepare/verify the three pinned stages (python-runtime, pi-sdk,
#      pi-product) under -Root;
#   2. run scripts/pi_p5_release_probe.ps1 for the selected language;
#   3. write the acceptance matrix JSON through pi_p4_acceptance.py --preflight.
#
# The wrapper never prints credential values. It exits with the release probe's
# exit code when the probe ran (0 passed, 1 infrastructure error, 2 acceptance
# failure/partial); usage/stage/matrix driver failures exit 1 or 2 as noted.
# -SelfTest validates parameter parsing, dependency-step existence and the
# report/matrix schema anchors without executing a probe step.

[CmdletBinding()]
param(
  [string]$Root = 'build-managed',
  [switch]$SkipStage,
  [ValidateSet('en', 'zh_CN')]
  [string]$Language = 'en',
  [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$prepareScript = Join-Path $repoRoot 'scripts/ci/prepare_managed_env.ps1'
$probeScript = Join-Path $repoRoot 'scripts/pi_p5_release_probe.ps1'
$matrixDriver = Join-Path $repoRoot 'scripts/pi_p4_acceptance.py'
$stageNames = @('python-runtime', 'pi-sdk', 'pi-product')
$matrixSchema = 'sicnu.pi-acceptance/1'
$probeSchema = 'sicnu.pi-p5-report/1'

if ($SelfTest) {
  $failures = @()
  foreach ($path in @($prepareScript, $probeScript, $matrixDriver)) {
    if (-not (Test-Path -LiteralPath $path)) { $failures += "dependency step missing: $path" }
  }
  $selfText = Get-Content -LiteralPath $PSCommandPath -Raw
  foreach ($stage in $stageNames) {
    if (-not $selfText.Contains($stage)) { $failures += "stage preparation step missing from wrapper: $stage" }
  }
  if (-not $selfText.Contains('pi_p5_release_probe.ps1')) { $failures += 'release-probe invocation missing from wrapper' }
  if (-not $selfText.Contains('--preflight') -or -not $selfText.Contains('matrix.json')) {
    $failures += 'matrix JSON output step missing from wrapper'
  }
  if (-not $selfText.Contains($matrixSchema) -or -not $selfText.Contains($probeSchema)) {
    $failures += 'probe/matrix schema anchors missing from wrapper'
  }
  if ($PSVersionTable.PSVersion -lt [version]'7.4.0') {
    $failures += 'pwsh >= 7.4 is required (Start-Process -Environment in the release probe)'
  }
  if ($failures.Count -gt 0) {
    Write-Host 'Windows Pi acceptance self-test FAILED:'
    foreach ($failure in $failures) { Write-Host "  - $failure" }
    exit 1
  }
  Write-Host ("Windows Pi acceptance self-test passed (verified-on: static; platform {0}; no stage/probe step executed)." -f $PSVersionTable.Platform)
  exit 0
}

if ($PSVersionTable.PSVersion -lt [version]'7.4.0') {
  Write-Error 'run_pi_windows_acceptance.ps1 requires pwsh >= 7.4'
  exit 2
}
if (-not $IsWindows) {
  Write-Error 'run_pi_windows_acceptance.ps1 is the Windows-form acceptance lane; no step was executed on this host'
  exit 3
}

foreach ($path in @($prepareScript, $probeScript, $matrixDriver)) {
  if (-not (Test-Path -LiteralPath $path)) {
    Write-Error "dependency step missing: $path"
    exit 2
  }
}

$python = $null
foreach ($candidate in @('python3', 'python')) {
  $command = Get-Command $candidate -ErrorAction SilentlyContinue
  if ($command) { $python = $command.Source; break }
}
if (-not $python) {
  Write-Error 'python3/python not found on PATH'
  exit 2
}
$pwsh = (Get-Command pwsh -ErrorAction SilentlyContinue).Source
if (-not $pwsh) {
  Write-Error 'pwsh not found on PATH'
  exit 2
}

# Root may be relative to the repository or absolute, but it must resolve
# inside the repository: stage preparation is allowed to replace only stage
# directories below it.
if ([IO.Path]::IsPathRooted($Root)) {
  $rootPath = [IO.Path]::GetFullPath($Root)
}
else {
  $rootPath = [IO.Path]::GetFullPath((Join-Path $repoRoot $Root))
}
$repoFull = [IO.Path]::GetFullPath($repoRoot)
if (-not $rootPath.StartsWith($repoFull + [IO.Path]::DirectorySeparatorChar)) {
  Write-Error "Root must resolve inside the repository: $rootPath"
  exit 2
}

$rootArgument = [IO.Path]::GetRelativePath($repoFull, $rootPath)
$acceptanceOut = Join-Path $repoRoot 'build-logs/pi-windows-acceptance'
$probeOut = Join-Path $acceptanceOut 'probe'
New-Item -ItemType Directory -Force -Path $acceptanceOut | Out-Null

Write-Host 'Stage 1/3: preparing pinned python-runtime, pi-sdk and pi-product stages'
if (-not $SkipStage) {
  & $pwsh -NoProfile -File $prepareScript -Root $rootArgument
  if ($LASTEXITCODE -ne 0) {
    Write-Error "managed stage preparation failed with exit $LASTEXITCODE"
    exit 1
  }
}
else {
  Write-Host '  -SkipStage set: verifying existing stage receipts without preparing'
}

# Even with -SkipStage, prove the three stage payloads through their own
# freshness-aware receipts before spending a release build.
$stageSpecs = @(
  @{ Name = 'python-runtime'; Script = 'scripts/prepare_python_runtime.py'; Extra = @() },
  @{ Name = 'pi-sdk'; Script = 'scripts/prepare_pi_runtime.py'; Extra = @() },
  @{ Name = 'pi-product'; Script = 'scripts/prepare_pi_product.py'; Extra = @('--sdk-stage', (Join-Path $rootPath 'pi-sdk')) }
)
foreach ($stage in $stageSpecs) {
  $stageDir = Join-Path $rootPath $stage.Name
  $verifyArgs = @((Join-Path $repoRoot $stage.Script), '--verify-stage', $stageDir) + $stage.Extra
  & $python @verifyArgs 1>$null 2>$null
  if ($LASTEXITCODE -ne 0) {
    Write-Error "required stage $($stage.Name) is missing or stale at $stageDir (omit -SkipStage to prepare it)"
    exit 1
  }
  Write-Host "  verified: $($stage.Name)"
}

Write-Host "Stage 2/3: running the Windows P5 release probe ($Language)"
& $pwsh -NoProfile -File $probeScript -Language $Language -OutDir $probeOut
$probeExit = $LASTEXITCODE
Write-Host "  release probe exit: $probeExit"

Write-Host 'Stage 3/3: writing the acceptance matrix JSON'
$matrixPath = Join-Path $acceptanceOut 'matrix.json'
$testBuildDir = Join-Path $repoRoot 'build-dev'
$matrixArgs = @($matrixDriver, '--preflight', '--json', '--matrix-out', $matrixPath,
                '--managed-root', $rootPath, '--build-dir', $testBuildDir)
& $python @matrixArgs
if ($LASTEXITCODE -ne 0) {
  Write-Error "matrix driver failed with exit $LASTEXITCODE"
  exit 1
}
if (-not (Test-Path -LiteralPath $matrixPath)) {
  Write-Error "matrix JSON was not written at $matrixPath"
  exit 1
}
try {
  $matrix = Get-Content -LiteralPath $matrixPath -Raw | ConvertFrom-Json
  if ($matrix.schema -ne $matrixSchema) { throw "unexpected schema $($matrix.schema)" }
}
catch {
  Write-Error "matrix JSON does not satisfy $matrixSchema: $($_.Exception.Message)"
  exit 1
}
Write-Host "matrix JSON: $matrixPath"
exit $probeExit
