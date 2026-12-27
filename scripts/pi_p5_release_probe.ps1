<#
.SYNOPSIS
P5 Windows release probe (pi-p4-p5-acceptance-default): Release build -> staged
ZIP -> out-of-repo relocation (spaces + Chinese) -> child PATH isolation ->
cold start -> offscreen four-way NDVI delivery on the packaged runtimes with
screenshots and a JSON report.

.DESCRIPTION
Windows-only by design (dumpbin / MSVC CRT / packaged runtimes). On any other
host the probe writes a complete report with executed:false and exits 3; it
never fabricates acceptance evidence. On Windows it follows the existing
process from docs/development/pi-product-agent/windows-packaging.md:

  1. Release build  — reuse -BuildDir when it already carries the packaging
     cache (Release / ENABLE_TESTS=OFF, per implementation-ledger); otherwise
     configure+build the release-package preset once (host-adaptive 90-150 min budget).
  2. Staging        - scripts/stage_windows_application.ps1 -> PackageRoot + ZIP.
  3. Relocation     - copy ZIP to an out-of-repo path containing spaces and
     Chinese characters, expand it (<= 15 min budget).
  4. Isolation      - run the delivery child with a minimal PATH in which
     system node/npm/python cannot be resolved; the probe asks cmd.exe with
     the crafted environment (Start-Process -Environment) where.exe about the
     three runtimes and records path_isolated / system_node_found /
     system_npm_found / system_python_found.
  5. Cold start     - packaged bin\sicnu_geo_rs.exe offscreen, <= 120 s budget.
  6. Delivery       - the track's four-way acceptance test binary (en/zh x
     Native/Pi with the in-test loopback model fixture) runs with the
     RELOCATED INSTALL as its Pi product prefix and the packaged bundled
     Python as SICNU_PYTHON_EXECUTABLE, so the Pi sections drive the
     packaged Node/Pi runtime and the packaged CPython (one binary run covers
     four deliveries; budget 30 min). Harness notes: the test binary itself
     comes from -TestBuildDir (a tests-enabled build — the Release tree is
     ENABLE_TESTS=OFF by ledger constraint), so the harness is dev-side
     tooling while the runtimes under test are the package's own.

.PARAMETER BuildDir
Release build directory (default: <repo>/build-release). Must already carry the
packaging cache variables from windows-packaging.md when -SkipBuild is set.

.PARAMETER TestBuildDir
Tests-enabled build directory supplying the four-way acceptance harness
(default: <repo>/build-dev). The Release tree does not contain test binaries.

.PARAMETER Language
First delivery language: en (default) or zh_CN. The four-way harness always
covers both languages in one run.

.PARAMETER OutDir
Evidence directory (default: build-logs/pi-p5-<date>-<sha> under the repo).
Raw console output stays in a temp directory outside build-logs; only a
scrubbed tail is copied into OutDir.

.PARAMETER SkipBuild
Reuse the existing Release build; the build step is skipped entirely.

.PARAMETER Prefix
Staging prefix passed to stage_windows_application.ps1 as -PackageRoot
(default: <OutDir>-staging). Kept for parity with the GOAL parameter naming.

.PARAMETER SelfTest
Verify the probe's own fail-closed invariants (delivery filter, four-way
screenshot inventory, host-derived platform, managed-env prepare, required-Pi
enforcement) and exit 0/1 without executing any probe step.

.EXAMPLE
pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-c728cf9a -SkipBuild

Exit codes: 0 all acceptance rows passed; 1 probe infrastructure error;
2 acceptance item failed or partial (report still complete); 3 host does not support the
probe (executed:false report written).
#>
[CmdletBinding()]
param(
  [string]$BuildDir,
  [string]$TestBuildDir,
  [ValidateSet('en', 'zh_CN')]
  [string]$Language = 'en',
  [string]$OutDir,
  [switch]$SkipBuild,
  [string]$Prefix,
  [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

# Probe invariants, single definitions the delivery path and -SelfTest share.
# O2: Catch2 splits a comma-separated -ArgumentList filter into multiple
# filters and "No tests ran"; the delivery must use the unique comma-free
# wildcard prefix (same contract as pi_p5_release_probe.sh).
$script:DeliveryHarnessFilter = 'Approved Python GUI calls deliver*'
$script:DeliveryHarnessFullName = 'Approved Python GUI calls deliver the raster, lineage and terminal task row'
# O4: fail closed unless exactly this four-way screenshot inventory exists —
# a delivery that skipped its Pi (or native) combos must not produce evidence.
$script:RequiredScreenshotNames = @('fourway-en-native.png', 'fourway-en-pi.png', 'fourway-zh_CN-native.png', 'fourway-zh_CN-pi.png')
# pi-sdk-1-12-and-acceptance-closure-202612: the visible-row close-out
# (result-card show-on-map click, cross-process exit/reopen, localized error
# dialog and Python task titles) runs per language with its own exact
# inventory (shared contract with pi_p5_release_probe.sh).
$script:VisibleHarnessFilter = 'Visible P5 rows deliver*'
$script:VisibleHarnessFullName = 'Visible P5 rows deliver, display and reopen through the product Pi backend'
$script:VisibleLanguages = @('en', 'zh_CN')
$script:VisibleScreenshotNames = @('visible-en-job-titles.png', 'visible-en-show-on-map.png', 'visible-en-error-dialog.png', 'visible-en-reopened.png',
                                   'visible-zh_CN-job-titles.png', 'visible-zh_CN-show-on-map.png', 'visible-zh_CN-error-dialog.png', 'visible-zh_CN-reopened.png')
# O4: Pi combos must run; the harness skips them when this is unset.
$script:RequirePiVariable = 'SICNU_TEST_REQUIRE_PI'

if ($PSVersionTable.PSVersion -lt [version]'7.4.0') {
  Write-Host 'P5 probe requires pwsh >= 7.4 (Start-Process -Environment); nothing was executed.'
  exit 3
}

function Get-HostPlatform {
  if ($IsWindows) { return 'windows' }
  if ($IsLinux) { return 'linux' }
  if ($IsMacOS) { return 'macos' }
  return 'unknown'
}

if ($SelfTest) {
  $failures = @()
  if ($script:DeliveryHarnessFilter -match ',' -or -not $script:DeliveryHarnessFilter.EndsWith('*')) {
    $failures += "delivery filter must be a comma-free wildcard prefix, got: $($script:DeliveryHarnessFilter)"
  }
  if ($script:RequiredScreenshotNames.Count -ne 4) {
    $failures += "four-way screenshot inventory must list exactly four names, got: $($script:RequiredScreenshotNames.Count)"
  }
  foreach ($expected in @('fourway-en-native.png', 'fourway-en-pi.png', 'fourway-zh_CN-native.png', 'fourway-zh_CN-pi.png')) {
    if ($script:RequiredScreenshotNames -notcontains $expected) { $failures += "missing inventory name: $expected" }
  }
  # pi-sdk-1-12-and-acceptance-closure-202612: visible-row close-out invariants.
  if ($script:VisibleHarnessFilter -match ',' -or -not $script:VisibleHarnessFilter.EndsWith('*')) {
    $failures += "visible filter must be a comma-free wildcard prefix, got: $($script:VisibleHarnessFilter)"
  }
  if ($script:VisibleScreenshotNames.Count -ne 8) {
    $failures += "visible screenshot inventory must list exactly eight names, got: $($script:VisibleScreenshotNames.Count)"
  }
  foreach ($visibleLang in @('en', 'zh_CN')) {
    foreach ($shot in @('job-titles', 'show-on-map', 'error-dialog', 'reopened')) {
      $expected = "visible-$visibleLang-$shot.png"
      if ($script:VisibleScreenshotNames -notcontains $expected) { $failures += "missing visible inventory name: $expected" }
    }
  }
  $probeTextSelfTest = (Get-Content -LiteralPath $PSCommandPath -Raw)
  if (-not $probeTextSelfTest.Contains('SICNU_PI_P5_VISIBLE_REQUIRE')) {
    $failures += 'the visible-row runs must set SICNU_PI_P5_VISIBLE_REQUIRE=1 (missing prerequisites must FAIL, not SKIP)'
  }
  foreach ($phase in @('deliver', 'reopen')) {
    if (-not $probeTextSelfTest.Contains("SICNU_PI_P5_VISIBLE_PHASE'] = '$phase'")) {
      $failures += "the visible-row close-out must run the $phase phase process"
    }
  }
  $probeText = (Get-Content -LiteralPath $PSCommandPath -Raw)
  if (-not $probeText.Contains('$driverEnv[''SICNU_TEST_REQUIRE_PI'']')) {
    $failures += "delivery env must set $($script:RequirePiVariable)=1 (empty-pass guard)"
  }
  if (-not $probeText.Contains('test_python_agent_mvp')) {
    $failures += 'delivery must prepare the managed env via the test_python_agent_mvp harness before running the four-way suite'
  }
  if (-not $probeText.Contains('isolation probe produced no recognizable output')) {
    $failures += 'the isolation measurement must fail closed on empty/unrecognizable where output'
  }
  # O3: the report platform must come from Get-HostPlatform, never a literal.
  foreach ($line in ($probeText -split "`n")) {
    if ($line -match "platform\s*=\s*'" -and $line -notmatch 'Get-HostPlatform') {
      $failures += "platform field must be host-derived, found hardcoded: $($line.Trim())"
    }
  }
  if (-not $probeText.Contains('$script:RequiredScreenshotNames')) {
    $failures += 'delivery must enforce the exact four-way screenshot inventory'
  }
  if (-not $probeText.Contains('function Get-BuildBudget') -or -not $probeText.Contains('BudgetMinutes = [Math]::Min(150, 90 + $extension)')) {
    $failures += 'release build budget must be host-adaptive and hard-capped at 150 minutes'
  }
  if (-not $probeText.Contains('function Invoke-BudgetedBuild') -or -not $probeText.Contains('taskkill.exe /PID')) {
    $failures += 'release build budget must be enforced by terminating the build process tree'
  }
  foreach ($field in @('budget_minutes', 'budget_extension_minutes', 'host_load1', 'host_mem_available_mb')) {
    if (-not $probeText.Contains($field)) { $failures += "build budget report field missing: $field" }
  }
  if ($failures.Count -gt 0) {
    Write-Host "P5 probe self-test FAILED:"
    foreach ($failure in $failures) { Write-Host ("  - {0}" -f $failure) }
    exit 1
  }
  Write-Host ("P5 probe self-test passed on platform '{0}' (pwsh {1}; no probe step executed)." -f (Get-HostPlatform), $PSVersionTable.PSVersion.ToString())
  exit 0
}

# ---------------------------------------------------------------------------
# Host guard: the probe is meaningful only where MSVC/dumpbin and the packaged
# runtimes exist. Everything below the guard is Windows implementation.
# ---------------------------------------------------------------------------
function New-Report {
  param([string]$Status, [bool]$Executed, [string]$Reason)
  [ordered]@{
    schema          = 'sicnu.pi-p5-report/1'
    generated_utc   = (Get-Date).ToUniversalTime().ToString('o')
    platform        = Get-HostPlatform
    tool_version    = $PSVersionTable.PSVersion.ToString()
    status          = $Status
    executed        = $Executed
    reason          = $Reason
    language        = $Language
    # All six lifecycle keys exist from the start so every report (including
    # not-executed ones) carries the same schema as the Linux form's template
    # (locked by tests/test_pi_p5_probe_schema).
    steps           = [ordered]@{
      build        = $null
      staging      = $null
      relocation   = $null
      isolation    = $null
      cold_start   = $null
      delivery     = $null
      visible_rows = $null
      error        = $null
    }
    path_isolated   = $false
    system_node_found = $true
    system_npm_found  = $true
    system_python_found = $true
    screenshots     = @()
    acceptance_rows = [ordered]@{
      sdk_model_compatible = 'pending'
      offline_relocation   = 'pending'
      result_ui            = 'pending'
      bilingual            = 'pending'
    }
  }
}

function Write-ScrubbedConsole {
  param([string]$RawPath, [string]$ScrubbedPath, [string[]]$ExtraValues)
  # De-identification before anything lands in the scanned build-logs tree:
  # credential-like tokens, credential variable names and the exact env values
  # seen at probe start are replaced.
  $patterns = @('sk-[A-Za-z0-9_\-]+', '[A-Za-z0-9_]*_API_?KEY', '[A-Za-z0-9_]*_BASE_?URL', '[A-Za-z0-9_]*_PI_P4_[A-Z_]*')
  foreach ($value in $ExtraValues) { if ($value) { $patterns += [regex]::Escape($value) } }
  $text = Get-Content $RawPath -Raw -ErrorAction SilentlyContinue
  if (-not $text) { $text = '' }
  foreach ($pattern in $patterns) { $text = $text -replace $pattern, '[redacted]' }
  $text | Set-Content -Encoding utf8 $ScrubbedPath
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $OutDir) {
  $sha = ''
  try { $sha = (git -C $repoRoot rev-parse --short HEAD).Trim() } catch { $sha = 'nogit' }
  $OutDir = Join-Path $repoRoot ("build-logs/pi-p5-{0}-{1}" -f (Get-Date -Format 'yyyyMMdd'), $sha)
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

if (-not $IsWindows) {
  $report = New-Report -Status 'not-executed' -Executed $false `
    -Reason 'probe requires Windows (MSVC dumpbin, app-local CRT, packaged runtimes); no step was executed on this host'
  $report | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $OutDir 'probe-report.json')
  Write-Host ("P5 probe not executed on this host; report: {0}" -f (Join-Path $OutDir 'probe-report.json'))
  exit 3
}

function Set-Step {
  param($Report, [string]$Name, [object]$Data)
  $Report.steps[$Name] = $Data
  $Report | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $OutDir 'probe-report.json')
}

function Assert-Budget {
  param([datetime]$Started, [int]$BudgetMinutes, [string]$What)
  $elapsed = ((Get-Date) - $Started).TotalMinutes
  if ($elapsed -gt $BudgetMinutes) {
    throw ("{0} exceeded its {1} minute budget (took {2:N1} min)" -f $What, $BudgetMinutes, $elapsed)
  }
}

function ConvertTo-ReportPath {
  param([string]$Path, [string]$RepoRoot)
  $result = $Path -replace [regex]::Escape($RepoRoot), '<repo>'
  if ($env:USERPROFILE) { $result = $result -replace [regex]::Escape($env:USERPROFILE), '<home>' }
  return $result
}

function Invoke-BudgetedBuild {
  param(
    [string]$Cmake,
    [string]$BuildDir,
    [int]$BudgetMinutes,
    [string]$LogPath,
    [string]$RepoRoot
  )
  # Enforcement, not only reporting: cmake/msbuild run as a redirected child;
  # at the deadline taskkill /T /F removes the process tree. Raw output stays
  # in temporary files and only the deidentified union enters build-logs.
  $token = [guid]::NewGuid().ToString('N')
  $rawOut = Join-Path ([IO.Path]::GetTempPath()) ("pi-p5-build-out-{0}.log" -f $token)
  $rawErr = Join-Path ([IO.Path]::GetTempPath()) ("pi-p5-build-err-{0}.log" -f $token)
  $process = $null
  try {
    $argumentList = '--build "{0}" --target package -j 2' -f $BuildDir
    $process = Start-Process -FilePath $Cmake -ArgumentList $argumentList -WorkingDirectory $RepoRoot `
      -NoNewWindow -RedirectStandardOutput $rawOut -RedirectStandardError $rawErr -PassThru
    $timeoutMs = [int]($BudgetMinutes * 60 * 1000)
    $timedOut = -not $process.WaitForExit($timeoutMs)
    if ($timedOut) {
      & taskkill.exe /PID $process.Id /T /F 2>$null | Out-Null
      $process.WaitForExit()
    }
    $exitCode = $process.ExitCode
    $text = ''
    foreach ($rawPath in @($rawOut, $rawErr)) {
      if (Test-Path -LiteralPath $rawPath) { $text += (Get-Content -LiteralPath $rawPath -Raw) }
    }
    $text = $text -replace [regex]::Escape($RepoRoot), '<repo>'
    if ($env:USERPROFILE) { $text = $text -replace [regex]::Escape($env:USERPROFILE), '<home>' }
    if ($timedOut) {
      $text += ("`n[probe] release build exceeded its {0} minute budget; process tree terminated`n" -f $BudgetMinutes)
    }
    $text | Set-Content -Encoding utf8 $LogPath
    return [pscustomobject]@{ ExitCode = $exitCode; TimedOut = $timedOut }
  }
  finally {
    foreach ($rawPath in @($rawOut, $rawErr)) { Remove-Item -LiteralPath $rawPath -Force -ErrorAction SilentlyContinue }
    if ($process) { $process.Dispose() }
  }
}

function Get-BuildBudget {
  # Host-adaptive release-build budget shared in shape with the .sh form.
  # Windows has no one-minute load-average counter, so measure total processor
  # utilization across twelve five-second samples and express it as a load-1
  # equivalent (cpuCount * usedFraction). The dominant constraint extends the
  # 90-minute base budget; the result is hard-capped at 150 minutes.
  $cpuCount = [Math]::Max(1, [Environment]::ProcessorCount)
  $os = Get-CimInstance Win32_OperatingSystem
  $memAvailableMb = [int][Math]::Floor($os.FreePhysicalMemory / 1024.0)
  if ($IsWindows) {
    $totalProcessorTime = 0.0
    for ($sampleIndex = 0; $sampleIndex -lt 12; $sampleIndex++) {
      $sample = Get-CimInstance Win32_PerfFormattedData_PerfOS_Processor -Filter "Name='_Total'"
      $totalProcessorTime += [double]$sample.PercentProcessorTime
      if ($sampleIndex -lt 11) { Start-Sleep -Seconds 5 }
    }
    $load1 = [math]::Round($cpuCount * ($totalProcessorTime / 12.0) / 100.0, 2)
  }
  elseif (Test-Path '/proc/loadavg') {
    $load1 = [double]((Get-Content '/proc/loadavg' -TotalCount 1).Split(' ')[0])
  }
  else {
    $load1 = 0.0
  }
  $loadExtension = [int][Math]::Min(60, [Math]::Ceiling([Math]::Max(0.0, $load1 / $cpuCount - 1.0) * 60.0))
  $memoryExtension = [int][Math]::Min(60, [Math]::Ceiling([Math]::Max(0, 16384 - $memAvailableMb) / 1024.0 * 4.0))
  $extension = [Math]::Max($loadExtension, $memoryExtension)
  [pscustomobject]@{
    BudgetMinutes = [Math]::Min(150, 90 + $extension)
    BudgetBaseMinutes = 90
    BudgetExtensionMinutes = $extension
    HostLoad1 = $load1
    HostCpuCount = $cpuCount
    HostMemAvailableMb = $memAvailableMb
  }
}

$report = New-Report -Status 'running' -Executed $true -Reason ''
try {
  # ----------------------------------------------------------------- build --
  if (-not $BuildDir) { $BuildDir = Join-Path $repoRoot 'build-release' }
  if (-not $TestBuildDir) { $TestBuildDir = Join-Path $repoRoot 'build-dev' }
  # The report carries no user-directory paths (same policy as the .sh form).
  $buildDirReport = $BuildDir -replace [regex]::Escape($repoRoot), '<repo>'
  $cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
  $buildStarted = Get-Date
  $buildBudget = Get-BuildBudget
  if ($SkipBuild -and (Test-Path $cacheFile)) {
    Set-Step $Report 'build' @{ mode = 'reused'; build_dir = $buildDirReport; budget_minutes = $buildBudget.BudgetMinutes; budget_base_minutes = $buildBudget.BudgetBaseMinutes; budget_extension_minutes = $buildBudget.BudgetExtensionMinutes; host_load1 = $buildBudget.HostLoad1; host_cpu_count = $buildBudget.HostCpuCount; host_mem_available_mb = $buildBudget.HostMemAvailableMb; exit_code = 0 }
  }
  else {
    Write-Host 'Configuring release-package preset (single full Release build of this track)...'
    $cmake = 'cmake'
    Push-Location $repoRoot
    try {
      & $cmake --preset release-package 2>&1 | Tee-Object -FilePath (Join-Path $OutDir 'probe-build-configure.log')
    } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { throw "release-package configure failed with $LASTEXITCODE" }
    $buildResult = Invoke-BudgetedBuild -Cmake $cmake -BuildDir $BuildDir -BudgetMinutes ([int]$buildBudget.BudgetMinutes) `
      -LogPath (Join-Path $OutDir 'probe-build.log') -RepoRoot $repoRoot
    if ($buildResult.TimedOut) { throw "Release build exceeded its host-adaptive $($buildBudget.BudgetMinutes) minute budget; see probe-build.log" }
    if ($buildResult.ExitCode -ne 0) { throw "release-package build failed with $($buildResult.ExitCode)" }
    Assert-Budget $buildStarted ([int]$buildBudget.BudgetMinutes) 'Release build'
    Set-Step $Report 'build' @{ mode = 'full'; build_dir = $buildDirReport; budget_minutes = $buildBudget.BudgetMinutes; budget_base_minutes = $buildBudget.BudgetBaseMinutes; budget_extension_minutes = $buildBudget.BudgetExtensionMinutes; host_load1 = $buildBudget.HostLoad1; host_cpu_count = $buildBudget.HostCpuCount; host_mem_available_mb = $buildBudget.HostMemAvailableMb; exit_code = 0 }
  }
  if (-not (Test-Path $cacheFile)) { throw "no CMakeCache.txt under $BuildDir; nothing to probe" }
  $cache = Get-Content $cacheFile -Raw
  $runtimeStage = [regex]::Match($cache, 'SICNU_PYTHON_RUNTIME_STAGE:[^=]*=(.*)$').Groups[1].Value.Trim()
  if (-not $runtimeStage) { throw 'CMakeCache lacks SICNU_PYTHON_RUNTIME_STAGE; prepare it per windows-packaging.md first' }
  $harnessExe = Join-Path $TestBuildDir 'tests/test_python_agent_gui_delivery.exe'
  if (-not (Test-Path $harnessExe)) {
    throw "four-way harness binary not found at $harnessExe; build -TestBuildDir (tests-enabled) first — the Release tree is ENABLE_TESTS=OFF"
  }

  # ---------------------------------------------------------------- staging --
  if (-not $Prefix) { $Prefix = "$OutDir-staging" }
  if (Test-Path $Prefix) { throw "staging prefix $Prefix already exists; the staging script refuses overwrites" }
  $stageStarted = Get-Date
  & (Join-Path $repoRoot 'scripts/stage_windows_application.ps1') `
      -BuildDir $BuildDir -RuntimeStage $runtimeStage -PackageRoot $Prefix 2>&1 |
    Tee-Object -FilePath (Join-Path $OutDir 'probe-stage.log')
  if ($LASTEXITCODE -ne 0) { throw "stage_windows_application.ps1 failed with $LASTEXITCODE" }
  Assert-Budget $stageStarted 60 'staging'
  $zipPath = "$Prefix.zip"
  if (-not (Test-Path $zipPath)) { throw "expected release ZIP was not created at $zipPath" }
  Set-Step $Report 'staging' @{
    exit_code = 0
    zip = (ConvertTo-ReportPath $zipPath $repoRoot)
    sha256_sidecar = (Test-Path "$zipPath.sha256")
    zip_bytes = (Get-Item $zipPath).Length
  }

  # -------------------------------------------------------------- relocation --
  $relocStarted = Get-Date
  $relocRoot = Join-Path ([IO.Path]::GetTempPath()) 'pi p5 验收 迁移'
  if (Test-Path $relocRoot) { Remove-Item -Recurse -Force $relocRoot }
  New-Item -ItemType Directory -Force -Path $relocRoot | Out-Null
  $installed = Join-Path $relocRoot 'app'
  Expand-Archive -LiteralPath $zipPath -DestinationPath $installed
  Assert-Budget $relocStarted 15 'relocation'
  if ($relocRoot -notmatch ' ' -or $relocRoot -notmatch '[\u4e00-\u9fff]') {
    throw "relocation path lost its space/Chinese probe property: $relocRoot"
  }
  Set-Step $Report 'relocation' @{ exit_code = 0; path = $relocRoot; space_and_cjk = $true }

  # ---------------------------------------------------------------- isolation --
  # Minimal child PATH: system core + the relocated install + the harness
  # directories. System node/npm/python must be unresolvable inside it — the
  # package carries its own runtimes. The probe asks cmd.exe *with this exact
  # environment* (Start-Process -Environment, pwsh >= 7.4) so the measurement
  # covers the child, not the probe's own PATH.
  $qtBin = ''
  $qtDirMatch = [regex]::Match($cache, 'Qt6_DIR:[^=]*=(.*)$').Groups[1].Value.Trim()
  if ($qtDirMatch) { $qtBin = (Resolve-Path (Join-Path $qtDirMatch '..\..\bin')).Path }
  $minimalPath = @("$env:SystemRoot\System32", "$env:SystemRoot", $installed, $qtBin,
                   (Join-Path $TestBuildDir 'tests'), (Join-Path $TestBuildDir 'bin')) -join ';'
  $probeTag = [guid]::NewGuid().ToString('N')
  $probeOutFile = Join-Path $env:TEMP "pi5-probe-out-$probeTag.txt"
  $whereScript = 'where.exe node & where.exe npm & where.exe python & exit /b 0'
  $isolatedEnv = @{ PATH = $minimalPath }
  $probeProc = Start-Process -FilePath "$env:SystemRoot\System32\cmd.exe" `
    -ArgumentList '/d', '/c', $whereScript -Environment $isolatedEnv -Wait -PassThru -NoNewWindow `
    -WindowStyle Hidden -RedirectStandardOutput $probeOutFile
  $probeText = (Get-Content $probeOutFile -Raw -ErrorAction SilentlyContinue)
  Remove-Item $probeOutFile -Force -ErrorAction SilentlyContinue
  # Fail closed (adversarial review P2): empty or unrecognizable where output is
  # no evidence of isolation — never claim path_isolated without a measurement.
  if ($probeProc.ExitCode -ne 0) { throw "isolation probe cmd exited with $($probeProc.ExitCode); the measurement is not usable" }
  if (-not $probeText -or -not ($probeText -match 'INFO: Could not find|\\node|\\npm|\\python')) {
    throw 'isolation probe produced no recognizable output; refusing to claim path isolation without evidence'
  }
  $hits = @($probeText -split "`r?`n" | Where-Object { $_ -and $_ -notmatch 'INFO: Could not find' })
  $nodeFound   = [bool]($hits | Where-Object { $_ -match '\\node(\.exe)?\s*$' })
  $npmFound    = [bool]($hits | Where-Object { $_ -match '\\npm(\.cmd)?\s*$' })
  $pythonFound = [bool]($hits | Where-Object { $_ -match '\\python(\.exe)?\s*$' })
  $Report.path_isolated       = -not ($nodeFound -or $npmFound -or $pythonFound)
  $Report.system_node_found   = $nodeFound
  $Report.system_npm_found    = $npmFound
  $Report.system_python_found = $pythonFound
  Set-Step $Report 'isolation' @{
    exit_code = $probeProc.ExitCode
    child_path = $minimalPath
    system_node_found = $nodeFound
    system_npm_found = $npmFound
    system_python_found = $pythonFound
  }

  # -------------------------------------------------------------- cold start --
  # The staging contract (stage_windows_application.ps1) requires exactly the
  # four application exes under bin\, the app being bin\sicnu_geo_rs.exe.
  $coldStarted = Get-Date
  $appExe = Join-Path $installed 'bin\sicnu_geo_rs.exe'
  if (-not (Test-Path $appExe)) { throw "packaged app exe not found at $appExe (staging contract)" }
  $coldEnv = @{ PATH = $minimalPath; QT_QPA_PLATFORM = 'offscreen'; SICNU_LANG = '' }
  $coldProc = Start-Process -FilePath $appExe -WorkingDirectory (Join-Path $installed 'bin') `
    -Environment $coldEnv -PassThru -WindowStyle Hidden
  Start-Sleep -Seconds 30
  $coldOk = -not $coldProc.HasExited
  if (-not $coldProc.HasExited) { Stop-Process -Id $coldProc.Id -Force }
  Assert-Budget $coldStarted 2 'cold start probe'
  if (-not $coldOk) { throw ("packaged app exited during cold start (exit {0})" -f $coldProc.ExitCode) }
  Set-Step $Report 'cold_start' @{ exit_code = 0; exe = $appExe; seconds = 30 }

  # ---------------------------------------------------------------- delivery --
  # Four-way harness (en/zh x Native/Pi) with the relocated install as the Pi
  # product prefix and the packaged bundled Python as the managed bootstrap:
  # the Pi sections speak to the packaged Node/Pi runtime over the real
  # product protocol with the in-test loopback model fixture, and the Python
  # sections run the packaged CPython. The harness binary itself is dev-side
  # tooling from -TestBuildDir. One binary run covers all four deliveries.
  # O1 fix: the managed-env root is PREPARED first (python:environment
  # action=prepare via the test_python_agent_mvp harness) exactly as an
  # installed app would on first run — an empty root makes every delivery
  # fail at probe-ready, so preparing is a prerequisite, not a courtesy.
  $packagePython = Get-ChildItem (Join-Path $installed 'libexec/sicnu-geo-rs/python') -Recurse -Filter 'python.exe' |
    Select-Object -First 1
  if (-not $packagePython) { throw 'packaged bundled python.exe not found under libexec/sicnu-geo-rs/python' }
  $deliveryStarted = Get-Date
  $langOut = Join-Path $OutDir 'delivery-fourway'
  New-Item -ItemType Directory -Force -Path $langOut | Out-Null
  $managedEnv = Join-Path $relocRoot 'managed-env'
  New-Item -ItemType Directory -Force -Path (Join-Path $relocRoot 'home') | Out-Null
  $prepareExe = Join-Path $TestBuildDir 'test_python_agent_mvp.exe'
  if (-not (Test-Path $prepareExe)) { throw "managed-environment prepare harness not found at $prepareExe (build -TestBuildDir first)" }
  $prepareEnv = $isolatedEnv.Clone()
  $prepareEnv['QT_QPA_PLATFORM'] = 'offscreen'
  $prepareEnv['HOME'] = Join-Path $relocRoot 'home'
  $prepareEnv['USERPROFILE'] = Join-Path $relocRoot 'home'
  $prepareEnv['SICNU_TEST_PYTHON_ENV_ROOT'] = $managedEnv
  $prepareEnv['SICNU_PYTHON_EXECUTABLE'] = $packagePython.FullName
  $prepareEnv['SICNU_PYTHON_EXECUTION'] = 'trusted_local'
  $rawPrepare = Join-Path $env:TEMP "pi5-prepare-raw-$probeTag.log"
  $prepare = Start-Process -FilePath $prepareExe `
    -ArgumentList 'Python agent prepares an environment and delivers a verified NDVI change mask' `
    -Environment $prepareEnv -PassThru -NoNewWindow -WindowStyle Hidden `
    -RedirectStandardOutput $rawPrepare
  if (-not $prepare.WaitForExit(15 * 60 * 1000)) {
    $prepare.Kill()
    throw 'managed-env prepare exceeded its 15 minute budget'
  }
  Write-ScrubbedConsole -RawPath $rawPrepare -ScrubbedPath (Join-Path $OutDir 'delivery-prepare-console-scrubbed.log') `
    -ExtraValues @($prepareEnv['SICNU_PYTHON_EXECUTABLE'])
  Remove-Item $rawPrepare -Force -ErrorAction SilentlyContinue
  if ($prepare.ExitCode -ne 0) { throw "managed-env prepare failed with exit $($prepare.ExitCode)" }
  $rawConsole = Join-Path $env:TEMP "pi5-delivery-raw-$probeTag.log"
  $driverEnv = $isolatedEnv.Clone()
  foreach ($key in @('NODE_OPTIONS', 'NODE_PATH', 'PYTHONPATH', 'PYTHONHOME', 'SICNU_PI_P4_REAL')) {
    if ($driverEnv.Contains($key)) { $driverEnv.Remove($key) }
  }
  $driverEnv['QT_QPA_PLATFORM'] = 'offscreen'
  $driverEnv['HOME'] = Join-Path $relocRoot 'home'
  $driverEnv['USERPROFILE'] = Join-Path $relocRoot 'home'
  $driverEnv['SICNU_TEST_PI_PRODUCT_PREFIX'] = $installed
  $driverEnv['SICNU_TEST_PYTHON_ENV_ROOT'] = $managedEnv
  $driverEnv['SICNU_PYTHON_EXECUTABLE'] = $packagePython.FullName
  $driverEnv['SICNU_PYTHON_EXECUTION'] = 'trusted_local'
  # O4 fix: an empty-pass guard — the harness skips its Pi combos unless this
  # is set, so a "passed" delivery without it is not Windows Pi evidence.
  $driverEnv['SICNU_TEST_REQUIRE_PI'] = '1'
  $driverEnv['SICNU_PI_P4_SCREENSHOT_DIR'] = $langOut
  $delivery = Start-Process -FilePath $harnessExe `
    -ArgumentList $script:DeliveryHarnessFilter `
    -Environment $driverEnv -PassThru -NoNewWindow `
    -RedirectStandardOutput $rawConsole
  if (-not $delivery.WaitForExit(30 * 60 * 1000)) {
    $delivery.Kill()
    throw 'four-way delivery exceeded its 30 minute budget (four deliveries in one run)'
  }
  Assert-Budget $deliveryStarted 32 'four-way delivery'
  Write-ScrubbedConsole -RawPath $rawConsole -ScrubbedPath (Join-Path $langOut 'console-scrubbed.log') `
    -ExtraValues @($driverEnv['SICNU_PYTHON_EXECUTABLE'])
  Remove-Item $rawConsole -Force -ErrorAction SilentlyContinue
  $deliveryOk = ($delivery.ExitCode -eq 0)
  Set-Step $Report 'delivery' @{
    harness = $script:DeliveryHarnessFullName
    exit_code = $delivery.ExitCode
    packaged_python = $packagePython.FullName
    pi_prefix = $installed
  }
  # O4 fix: fail closed on the exact four-way screenshot inventory (the
  # wildcard filter can pass while a skipped combo leaves a missing image).
  $produced = @(Get-ChildItem $langOut -Filter '*.png' | ForEach-Object { $_.Name })
  foreach ($expected in $script:RequiredScreenshotNames) {
    if ($produced -notcontains $expected) { throw "delivery did not produce the exact four-way screenshot inventory; missing: $expected" }
  }
  if ($produced.Count -ne $script:RequiredScreenshotNames.Count) {
    throw "delivery produced unexpected screenshots beyond the four-way inventory: $($produced -join ', ')"
  }
  $Report.screenshots = @($script:RequiredScreenshotNames | ForEach-Object { ConvertTo-ReportPath (Join-Path $langOut $_) $repoRoot })

  # ------------------------------------------------------------ visible rows --
  # The four-way harness proves result card + asset + mask oracle and the
  # applied-language labels. The visible-rows harness adds the "结果界面"
  # show-on-map click and the cross-process exit/reopen plus the "双语"
  # localized failure dialog and Python task titles, per language; the reopen
  # leg is a second process reading the saved project. Same driver env as the
  # four-way delivery, plus the SICNU_PI_P5_VISIBLE_* phase contract.
  $visibleStarted = Get-Date
  $visibleHarnessExe = Join-Path $TestBuildDir 'tests\test_pi_p5_visible_rows.exe'
  if (-not (Test-Path $visibleHarnessExe)) { throw "visible-row harness binary not found at $visibleHarnessExe (build -TestBuildDir first)" }
  $visibleProjRoot = Join-Path $relocRoot 'visible project 验收'
  New-Item -ItemType Directory -Force -Path $visibleProjRoot | Out-Null
  $visibleProjFile = Join-Path $visibleProjRoot 'visible-delivery.qgs'
  $visibleOut = Join-Path $OutDir 'delivery-visible'
  New-Item -ItemType Directory -Force -Path $visibleOut | Out-Null
  $visibleExit = 0
  $visibleReason = ''
  foreach ($visibleLang in $script:VisibleLanguages) {
    $visibleEvidence = Join-Path $relocRoot "visible-evidence-$visibleLang"
    foreach ($phase in @('deliver', 'reopen')) {
      $rawVisible = Join-Path $env:TEMP "pi5-visible-$phase-$visibleLang-raw-$probeTag.log"
      $visibleEnv = $driverEnv.Clone()
      $visibleEnv['SICNU_PI_P5_VISIBLE_PHASE'] = $phase
      $visibleEnv['SICNU_PI_P5_VISIBLE_PROJECT'] = $visibleProjFile
      $visibleEnv['SICNU_PI_P5_VISIBLE_EVIDENCE'] = $visibleEvidence
      $visibleEnv['SICNU_PI_P5_VISIBLE_LANG'] = $visibleLang
      $visibleEnv['SICNU_PI_P5_VISIBLE_REQUIRE'] = '1'
      $visibleRun = Start-Process -FilePath $visibleHarnessExe `
        -ArgumentList $script:VisibleHarnessFilter `
        -Environment $visibleEnv -PassThru -NoNewWindow `
        -RedirectStandardOutput $rawVisible
      if (-not $visibleRun.WaitForExit(15 * 60 * 1000)) {
        $visibleRun.Kill()
        throw "visible-row $phase ($visibleLang) exceeded its 15 minute budget"
      }
      Write-ScrubbedConsole -RawPath $rawVisible -ScrubbedPath (Join-Path $visibleOut "$phase-$visibleLang-scrubbed.log") `
        -ExtraValues @($visibleEnv['SICNU_PYTHON_EXECUTABLE'])
      Remove-Item $rawVisible -Force -ErrorAction SilentlyContinue
      $visibleExit = $visibleRun.ExitCode
      if ($visibleExit -ne 0) {
        $visibleReason = "visible-row $phase ($visibleLang) failed with exit $visibleExit"
        break
      }
    }
    if ($visibleExit -ne 0) { break }
    New-Item -ItemType Directory -Force -Path $visibleOut | Out-Null
    Copy-Item (Join-Path $visibleEvidence '*.png') $visibleOut -Force
  }
  Assert-Budget $visibleStarted 15 'visible-row delivery'
  if ($visibleExit -eq 0) {
    # O4 analogue: fail closed on the exact visible screenshot inventory.
    $producedVisible = @(Get-ChildItem $visibleOut -Filter '*.png' | ForEach-Object { $_.Name })
    foreach ($expected in $script:VisibleScreenshotNames) {
      if ($producedVisible -notcontains $expected) { throw "visible rows did not produce the exact screenshot inventory; missing: $expected" }
    }
    if ($producedVisible.Count -ne $script:VisibleScreenshotNames.Count) {
      throw "visible rows produced unexpected screenshots beyond the inventory: $($producedVisible -join ', ')"
    }
    $Report.screenshots = @($Report.screenshots) + @($script:VisibleScreenshotNames | ForEach-Object { ConvertTo-ReportPath (Join-Path $visibleOut $_) $repoRoot })
  }
  Set-Step $Report 'visible_rows' @{
    harness = $script:VisibleHarnessFullName
    exit_code = $visibleExit
    languages = @('en', 'zh_CN')
    evidence_dir = (ConvertTo-ReportPath $visibleOut $repoRoot)
  }

  # --------------------------------------------------------- acceptance rows --
  $Report.acceptance_rows.sdk_model_compatible =
    $(if ($deliveryOk) { 'passed (packaged Pi runtime + real sicnu.pi/1 protocol + loopback model fixture + usage/metrics; real StepFun tracked separately as P4-REAL)' } else { 'failed' })
  $Report.acceptance_rows.offline_relocation =
    $(if ($Report.path_isolated -and $deliveryOk) { 'passed (relocated ZIP, minimal child PATH with no system node/npm/python, packaged runtimes)' } else { 'failed' })
  if ($deliveryOk -and $visibleExit -eq 0) {
    $Report.acceptance_rows.result_ui =
      'passed (four-way: result card assetId + GDAL 4x3 mask oracle 9 valid/4 changed/NoData 255 + result written to the project; visible-rows: show-on-map click loads the main canvas and a second process reads the saved project and re-displays the delivered asset)'
    $Report.acceptance_rows.bilingual =
      'passed (four-way: en + zh_CN applied-language checks; visible-rows: localized Python task titles and the localized display-failure dialog in en and zh_CN)'
  } elseif ($deliveryOk) {
    $Report.acceptance_rows.result_ui =
      "failed (four-way delivery passed; visible-rows sub-step failed — show-on-map click / project exit-reopen / task titles not proven: $visibleReason)"
    $Report.acceptance_rows.bilingual =
      'failed (four-way labels passed; visible-rows bilingual sub-step failed — error dialog / task titles not proven)'
  } else {
    $Report.acceptance_rows.result_ui = 'failed'
    $Report.acceptance_rows.bilingual = 'failed'
  }

  $failed = $false
  foreach ($row in $Report.acceptance_rows.Values) { if ($row -eq 'failed' -or $row.StartsWith('partial')) { $failed = $true } }
  $Report.status = $(if ($failed) { 'failed' } else { 'passed' })
  $Report | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $OutDir 'probe-report.json')
  Write-Host ("P5 probe finished: {0} (report: {1})" -f $Report.status, (Join-Path $OutDir 'probe-report.json'))
  exit $(if ($failed) { 2 } else { 0 })
}
catch {
  Set-Step $Report 'error' @{ message = $_.Exception.Message; exit_code = 1 }
  $Report.status = 'failed'
  $Report | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $OutDir 'probe-report.json')
  Write-Host ("P5 probe infrastructure error: {0}" -f $_.Exception.Message)
  exit 1
}
