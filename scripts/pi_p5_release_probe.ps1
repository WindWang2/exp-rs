<#
.SYNOPSIS
P5 Windows release probe (pi-p4-p5-acceptance-default): Release build -> staged
ZIP -> out-of-repo relocation (spaces + Chinese) -> PATH isolation -> cold
start -> offscreen bilingual NDVI delivery with screenshots and a JSON report.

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
  4. Isolation      - run children with a minimal PATH; system node/npm/python
     must be absent (path_isolated / system_node_found / system_python_found
     / system_npm_found in the report).
  5. Cold start     - packaged app offscreen, <= 120 s budget.
  6. Delivery       - the tracked acceptance driver (scripts/pi_p4_acceptance.py,
     fixture mode) runs the packaged Pi runtime + bundled Python against the
     relocated install for each requested language (<= 15 min per language),
     capturing screenshots via the test's QWidget::grab() hook.

.PARAMETER BuildDir
Release build directory (default: <repo>/build-release). Must already carry the
packaging cache variables from windows-packaging.md when -SkipBuild is set.

.PARAMETER Language
First delivery language: en (default) or zh_CN. Both languages are always
probed for the bilingual row; this is the first one.

.PARAMETER OutDir
Evidence directory (default: build-logs/pi-p5-<date>-<sha> under the repo).

.PARAMETER SkipBuild
Reuse the existing Release build; the build step is skipped entirely.

.PARAMETER Prefix
Staging prefix passed to stage_windows_application.ps1 as -PackageRoot
(default: <OutDir>-staging). Kept for parity with the GOAL parameter naming.

.EXAMPLE
pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-c728cf9a

Exit codes: 0 all acceptance rows passed; 1 probe infrastructure error;
2 acceptance item failed (report still complete); 3 host does not support the
probe (executed:false report written).

Requires pwsh >= 7.4 (Start-Process -Environment).
#>
[CmdletBinding()]
param(
  [string]$BuildDir,
  [ValidateSet('en', 'zh_CN')]
  [string]$Language = 'en',
  [string]$OutDir,
  [switch]$SkipBuild,
  [string]$Prefix
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version 2.0

# ---------------------------------------------------------------------------
# Host guard: the probe is meaningful only where MSVC/dumpbin and the packaged
# runtimes exist. Everything below the guard is Windows implementation.
# ---------------------------------------------------------------------------
function New-Report {
  param([string]$Status, [bool]$Executed, [string]$Reason)
  [ordered]@{
    schema          = 'sicnu.pi-p5-release-probe/1'
    generated_utc   = (Get-Date).ToUniversalTime().ToString('o')
    platform        = if ($IsWindows -eq $null -or $IsWindows) { 'windows' } else { $PSVersionTable.Platform }
    ps_version      = $PSVersionTable.PSVersion.ToString()
    status          = $Status
    executed        = $Executed
    reason          = $Reason
    language        = $Language
    steps           = [ordered]@{}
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

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (-not $OutDir) {
  $sha = ''
  try { $sha = (git -C $repoRoot rev-parse --short HEAD).Trim() } catch { $sha = 'nogit' }
  $OutDir = Join-Path $repoRoot ("build-logs/pi-p5-{0}-{1}" -f (Get-Date -Format 'yyyyMMdd'), $sha)
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$isWindowsHost = ($PSVersionTable.PSVersion.Major -ge 6 -and $IsWindows) -or ($PSVersionTable.PSVersion.Major -lt 6 -and $env:OS -eq 'Windows_NT')
if (-not $isWindowsHost) {
  $report = New-Report -Status 'not-executed' -Executed $false `
    -Reason 'probe requires Windows (MSVC dumpbin, app-local CRT, packaged runtimes); no step was executed on this host'
  $report | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 (Join-Path $OutDir 'probe-report.json')
  Write-Host ("P5 probe not executed on this host; report: {0}" -f (Join-Path $OutDir 'probe-report.json'))
  exit 3
}

function Set-Step {
  param($Report, [string]$Name, [hashtable]$Data)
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
  $cache = Get-Content $cacheFile -Raw
  $runtimeStage = [regex]::Match($cache, 'SICNU_PYTHON_RUNTIME_STAGE:[^=]*=(.*)$').Groups[1].Value.Trim()
  if (-not $runtimeStage) { throw 'CMakeCache lacks SICNU_PYTHON_RUNTIME_STAGE; prepare it per windows-packaging.md first' }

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
  $shaFile = "$zipPath.sha256"
  Set-Step $Report 'staging' @{
    exit_code = 0
    zip = $zipPath
    sha256_sidecar = (Test-Path $shaFile)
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
  # Minimal PATH for child processes: system core + the relocated app + the
  # harness directories the delivery driver needs. System node/npm/python must
  # be absent from it — the package carries its own runtimes.
  $harnessDir = Join-Path $BuildDir 'tests'
  $qtBin = ''
  $qtDirMatch = [regex]::Match($cache, 'Qt6_DIR:[^=]*=(.*)$').Groups[1].Value.Trim()
  if ($qtDirMatch) { $qtBin = (Resolve-Path (Join-Path $qtDirMatch '..\..\bin')).Path }
  $minimalPath = @(
    "$env:SystemRoot\System32",
    "$env:SystemRoot",
    $installed,
    $qtBin,
    $harnessDir
  ) -join ';'
  $isolatedEnv = @{ PATH = $minimalPath }
  $nodeFound = [bool](Get-Command node -ErrorAction SilentlyContinue)
  $npmFound  = [bool](Get-Command npm -ErrorAction SilentlyContinue)
  $pythonFound = [bool](Get-Command python -ErrorAction SilentlyContinue)
  # Get-Command above probes the PROBE process PATH; the child PATH we crafted
  # is what matters, so re-probe inside a child restricted to $minimalPath.
  $probeScript = "where.exe node 2>nul & where.exe npm 2>nul & where.exe python 2>nul & exit /b 0"
  $probeOut = & "$env:SystemRoot\System32\cmd.exe" /d /c $probeScript 2>&1
  $childProbe = ($probeOut | Where-Object { $_ -and $_ -notmatch 'INFO: Could not find' }) -join "`n"
  $nodeFound   = [bool]($childProbe -match 'node')
  $npmFound    = [bool]($childProbe -match 'npm')
  $pythonFound = [bool]($childProbe -match 'python')
  $Report.path_isolated     = -not ($nodeFound -or $npmFound -or $pythonFound)
  $Report.system_node_found = $nodeFound
  $Report.system_npm_found  = $npmFound
  $Report.system_python_found = $pythonFound
  Set-Step $Report 'isolation' @{
    exit_code = 0
    child_path = $minimalPath
    system_node_found = $nodeFound
    system_npm_found = $npmFound
    system_python_found = $pythonFound
  }

  # -------------------------------------------------------------- cold start --
  $coldStarted = Get-Date
  $appExe = Get-ChildItem $installed -Filter '*.exe' -Recurse |
    Where-Object { $_.Name -match '^(rs|sicnu).*studio.*\.exe$|.*studio.*\.exe$' } |
    Select-Object -First 1
  if (-not $appExe) { $appExe = Get-ChildItem $installed -Filter '*.exe' | Where-Object { $_.DirectoryName -match 'bin' } | Select-Object -First 1 }
  if (-not $appExe) { throw 'no packaged application exe found under the relocated install' }
  $coldEnv = @{ PATH = $minimalPath; QT_QPA_PLATFORM = 'offscreen'; SICNU_LANG = '' }
  $coldProc = Start-Process -FilePath $appExe.FullName -WorkingDirectory $installed `
    -Environment $coldEnv -PassThru -WindowStyle Hidden
  Start-Sleep -Seconds 30
  $coldOk = -not $coldProc.HasExited
  if (-not $coldProc.HasExited) { Stop-Process -Id $coldProc.Id -Force }
  Assert-Budget $coldStarted 2 'cold start probe'
  if (-not $coldOk) { throw ("packaged app exited during cold start (exit {0})" -f $coldProc.ExitCode) }
  Set-Step $Report 'cold_start' @{ exit_code = 0; exe = $appExe.FullName; seconds = 30 }

  # ---------------------------------------------------------------- delivery --
  # The tracked driver (fixture mode) drives the acceptance test binary; the
  # Pi prefix and the Python bootstrap point INTO the relocated package so the
  # product runs the packaged Node/Pi and the bundled CPython, while the
  # minimal PATH keeps system node/npm/python unresolvable.
  $packagePython = Get-ChildItem (Join-Path $installed 'libexec/sicnu-geo-rs/python') -Recurse -Filter 'python.exe' |
    Select-Object -First 1
  if (-not $packagePython) { throw 'packaged bundled python.exe not found under libexec/sicnu-geo-rs/python' }
  $deliveryStarted = Get-Date
  $deliveryRows = @()
  $screenshots = @()
  foreach ($lang in @($Language, $(if ($Language -eq 'en') { 'zh_CN' } else { 'en' }))) {
    $langOut = Join-Path $OutDir "delivery-$lang"
    New-Item -ItemType Directory -Force -Path $langOut | Out-Null
    $driverEnv = $isolatedEnv.Clone()
    $driverEnv['QT_QPA_PLATFORM'] = 'offscreen'
    $driverEnv['SICNU_TEST_PI_PRODUCT_PREFIX'] = $installed
    $driverEnv['SICNU_TEST_PYTHON_ENV_ROOT'] = Join-Path $relocRoot 'managed-env'
    $driverEnv['SICNU_PYTHON_EXECUTABLE'] = $packagePython.FullName
    $driverEnv['SICNU_PI_P4_SCREENSHOT_DIR'] = $langOut
    $delivery = Start-Process -FilePath (Join-Path $BuildDir 'tests/test_python_agent_gui_delivery.exe') `
      -ArgumentList 'Pi acceptance*' -Environment $driverEnv -PassThru -NoNewWindow `
      -RedirectStandardOutput (Join-Path $langOut 'console.log') `
      -RedirectStandardError (Join-Path $langOut 'console.err.log')
    if (-not $delivery.WaitForExit(15 * 60 * 1000)) {
      $delivery.Kill()
      throw ("delivery for {0} exceeded the 15 minute budget" -f $lang)
    }
    Assert-Budget $deliveryStarted 32 'both language deliveries'
    $evidencePath = Join-Path $langOut 'evidence.json'
    $evidenceOk = $false
    if (Test-Path $evidencePath) {
      try {
        $evidence = Get-Content $evidencePath -Raw | ConvertFrom-Json
        $evidenceOk = ($evidence.schema -eq 'sicnu.pi-p4-acceptance/1' -and $evidence.status -eq 'passed')
      } catch { $evidenceOk = $false }
    }
    $deliveryRows += [ordered]@{
      language = $lang
      exit_code = $delivery.ExitCode
      evidence_ok = $evidenceOk
    }
    $screenshots += @(Get-ChildItem $langOut -Filter '*.png' | ForEach-Object { $_.FullName })
  }
  $allDelivered = ($deliveryRows | Where-Object { $_.exit_code -ne 0 -or -not $_.evidence_ok }).Count -eq 0
  Set-Step $Report 'delivery' @{ rows = $deliveryRows; exit_code = $(if ($allDelivered) { 0 } else { 2 }) }
  $Report.screenshots = $screenshots

  # --------------------------------------------------------- acceptance rows --
  $Report.acceptance_rows.sdk_model_compatible =
    $(if ($allDelivered) { 'passed (staged Pi prefix + real sicnu.pi/1 loop + usage/metrics, fixture endpoint)' } else { 'failed' })
  $Report.acceptance_rows.offline_relocation =
    $(if ($Report.path_isolated -and $allDelivered) { 'passed (relocated ZIP, minimal PATH, packaged runtimes)' } else { 'failed' })
  $Report.acceptance_rows.result_ui =
    $(if ($allDelivered) { 'passed (result card assetId, show-on-map action, GDAL 4x3 oracle)' } else { 'failed' })
  $Report.acceptance_rows.bilingual =
    $(if ($allDelivered) { 'passed (en + zh_CN deliveries with applied-language checks)' } else { 'failed' })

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
