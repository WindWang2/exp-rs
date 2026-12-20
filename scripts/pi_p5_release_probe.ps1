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
     configure+build the release-package preset once (<= 90 min budget).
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

.EXAMPLE
pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-c728cf9a -SkipBuild

Exit codes: 0 all acceptance rows passed; 1 probe infrastructure error;
2 acceptance item failed (report still complete); 3 host does not support the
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
  [string]$Prefix
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

if ($PSVersionTable.PSVersion -lt [version]'7.4.0') {
  Write-Host 'P5 probe requires pwsh >= 7.4 (Start-Process -Environment); nothing was executed.'
  exit 3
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
    platform        = 'windows'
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

$report = New-Report -Status 'running' -Executed $true -Reason ''
try {
  # ----------------------------------------------------------------- build --
  if (-not $BuildDir) { $BuildDir = Join-Path $repoRoot 'build-release' }
  if (-not $TestBuildDir) { $TestBuildDir = Join-Path $repoRoot 'build-dev' }
  $cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
  $buildStarted = Get-Date
  if ($SkipBuild -and (Test-Path $cacheFile)) {
    Set-Step $Report 'build' @{ mode = 'reused'; build_dir = $BuildDir; exit_code = 0 }
  }
  else {
    Write-Host 'Configuring release-package preset (single full Release build of this track)...'
    $cmake = 'cmake'
    Push-Location $repoRoot
    try {
      & $cmake --preset release-package 2>&1 | Tee-Object -FilePath (Join-Path $OutDir 'probe-build-configure.log')
    } finally { Pop-Location }
    if ($LASTEXITCODE -ne 0) { throw "release-package configure failed with $LASTEXITCODE" }
    & $cmake --build $BuildDir --target package -j 2 2>&1 | Tee-Object -FilePath (Join-Path $OutDir 'probe-build.log')
    if ($LASTEXITCODE -ne 0) { throw "release-package build failed with $LASTEXITCODE" }
    Assert-Budget $buildStarted 90 'Release build'
    Set-Step $Report 'build' @{ mode = 'full'; build_dir = $BuildDir; exit_code = 0 }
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
    zip = $zipPath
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
    where_hits = $hits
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
  $packagePython = Get-ChildItem (Join-Path $installed 'libexec/sicnu-geo-rs/python') -Recurse -Filter 'python.exe' |
    Select-Object -First 1
  if (-not $packagePython) { throw 'packaged bundled python.exe not found under libexec/sicnu-geo-rs/python' }
  $deliveryStarted = Get-Date
  $langOut = Join-Path $OutDir 'delivery-fourway'
  New-Item -ItemType Directory -Force -Path $langOut | Out-Null
  New-Item -ItemType Directory -Force -Path (Join-Path $relocRoot 'managed-env') | Out-Null
  $rawConsole = Join-Path $env:TEMP "pi5-delivery-raw-$probeTag.log"
  $driverEnv = $isolatedEnv.Clone()
  foreach ($key in @('NODE_OPTIONS', 'NODE_PATH', 'PYTHONPATH', 'PYTHONHOME', 'SICNU_PI_P4_REAL')) {
    if ($driverEnv.Contains($key)) { $driverEnv.Remove($key) }
  }
  $driverEnv['QT_QPA_PLATFORM'] = 'offscreen'
  $driverEnv['SICNU_TEST_PI_PRODUCT_PREFIX'] = $installed
  $driverEnv['SICNU_TEST_PYTHON_ENV_ROOT'] = Join-Path $relocRoot 'managed-env'
  $driverEnv['SICNU_PYTHON_EXECUTABLE'] = $packagePython.FullName
  $driverEnv['SICNU_PI_P4_SCREENSHOT_DIR'] = $langOut
  $delivery = Start-Process -FilePath $harnessExe `
    -ArgumentList 'Approved Python GUI calls deliver the raster, lineage and terminal task row' `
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
  $deliveryRow = [ordered]@{
    harness = 'Approved Python GUI calls deliver the raster, lineage and terminal task row'
    exit_code = $delivery.ExitCode
    packaged_pi_prefix = $installed
    packaged_python = $packagePython.FullName
  }
  Set-Step $Report 'delivery' @{ rows = @($deliveryRow); exit_code = $(if ($deliveryOk) { 0 } else { 2 }) }
  $Report.screenshots = @(Get-ChildItem $langOut -Filter '*.png' | ForEach-Object { $_.FullName })

  # --------------------------------------------------------- acceptance rows --
  $Report.acceptance_rows.sdk_model_compatible =
    $(if ($deliveryOk) { 'passed (packaged Pi runtime + real sicnu.pi/1 protocol + loopback model fixture + usage/metrics; real StepFun tracked separately as P4-REAL)' } else { 'failed' })
  $Report.acceptance_rows.offline_relocation =
    $(if ($Report.path_isolated -and $deliveryOk) { 'passed (relocated ZIP, minimal child PATH with no system node/npm/python, packaged runtimes)' } else { 'failed' })
  $Report.acceptance_rows.result_ui =
    $(if ($deliveryOk) { 'passed (result card assetId, show-on-map action, GDAL 4x3 mask oracle 9 valid/4 changed/NoData 255)' } else { 'failed' })
  $Report.acceptance_rows.bilingual =
    $(if ($deliveryOk) { 'passed (en + zh_CN within the four-way harness, applied-language checks)' } else { 'failed' })

  $failed = $false
  foreach ($row in $Report.acceptance_rows.Values) { if ($row -eq 'failed') { $failed = $true } }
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
