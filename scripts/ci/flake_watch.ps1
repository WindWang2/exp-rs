# flake_watch.ps1 — repeated-run flake monitor for historically unstable
# test families (GOAL-06 WP-D). Unlike scripts/ci/diagnose_flake.ps1 (static
# shape catalog), this driver actually hammers the families: N rounds of
# serial ctest, per-round wall time, peak RSS of the ctest process tree, and
# the verbatim first-failure output.
#
# Design notes:
#   * one ctest invocation per round (not --repeat until-fail) so every round
#     is an independent evidence row with its own log file;
#   * serial -j1 per the repo flake discipline (#1751/#2234) — never parallel
#     with compilation either (GOAL Build resources);
#   * round timeout defaults to 600 s and total budget to 5400 s (Autonomy
#     default 4); a round that hits the timeout counts as a failure round
#     with whatever partial output exists;
#   * RSS sampling walks the child tree of the ctest process every 2 s —
#     /proc on Linux, Win32_Process on Windows — no external modules.
#
# Usage:
#   pwsh scripts/ci/flake_watch.ps1 -Family 'test_workflow_crash_recovery_r4|Classification Task Center' -Rounds 10 -Out build-logs/flake-watch
# Exit codes: 0 = all rounds passed; 2 = a failure round was observed (first
# failure verbatim in <Out>/first-failure-round<k>.log); 3 = usage/build error.
param(
  [Parameter(Mandatory = $true)][string]$Family,
  [int]$Rounds = 10,
  [string]$Out = 'build-logs/flake-watch',
  [string]$BuildDir = '.build/linux-dev',
  [int]$RoundTimeoutSec = 600,
  [int]$TotalBudgetSec = 5400
)

$ErrorActionPreference = 'Stop'
$repoRoot = Resolve-Path (Join-Path $PSScriptRoot '../..')
Set-Location $repoRoot

if ($Rounds -lt 1) { Write-Error 'Rounds must be >= 1'; exit 3 }
if (-not (Test-Path $BuildDir)) { Write-Error "build dir not found: $BuildDir — configure and build the test targets first"; exit 3 }

# Multi-config generators need -C; detect once.
$configArgs = @()
$cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
if ((Test-Path $cacheFile) -and (Select-String -Path $cacheFile -Pattern 'CMAKE_CONFIGURATION_TYPES' -Quiet)) {
  $configArgs = @('-C', 'Release')
}

# Sanity: the regex must select at least one test, otherwise every round is a
# vacuous pass (the workflow_crash_helper-missing false-positive class in the
# foundation track — see .planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md).
$env:QT_QPA_PLATFORM = 'offscreen'
try {
  $listing = & ctest --test-dir $BuildDir -N -R $Family @configArgs 2>&1
} catch [System.Management.Automation.CommandNotFoundException] {
  [Console]::Error.WriteLine("ctest not found on PATH — configure/build first")
  exit 3
}
$matchCount = ([regex]::Matches(($listing | Out-String), 'Test\s+#\d+')).Count
if ($matchCount -eq 0) {
  [Console]::Error.WriteLine("regex '$Family' selects zero tests in $BuildDir — refusing vacuous run")
  exit 3
}
# An unbuilt binary registers a <name>_NOT_BUILT placeholder which the family
# regex can match — running those is the execve-failure false-positive class
# the foundation track documented. Refuse unless at least one real case matched.
$realCases = ([regex]::Matches(($listing | Out-String), 'Test\s+#\d+: (?!\S+_NOT_BUILT)')).Count
if ($realCases -eq 0) {
  [Console]::Error.WriteLine("regex '$Family' matches only _NOT_BUILT placeholders in $BuildDir — build the test targets first")
  exit 3
}
Write-Output "family '$Family' selects $matchCount test(s) in $BuildDir"

New-Item -ItemType Directory -Force -Path $Out | Out-Null
$outRoot = Resolve-Path $Out

function Get-TreeRss {
  param([int]$RootPid)
  # Sum RSS (KiB) of the process tree rooted at RootPid. Best-effort: a
  # re-parented or exited child simply drops out of the sample.
  try {
    if ($IsWindows) {
      $all = Get-CimInstance Win32_Process -ErrorAction Stop |
        Select-Object ProcessId, ParentProcessId, WorkingSetSize
      $byParent = @{}
      foreach ($p in $all) {
        if (-not $byParent.ContainsKey($p.ParentProcessId)) { $byParent[$p.ParentProcessId] = @() }
        $byParent[$p.ParentProcessId] += $p
      }
      $total = 0; $queue = @($RootPid)
      while ($queue.Count -gt 0) {
        $cur, $queue = $queue[0], @($queue | Select-Object -Skip 1)
        foreach ($child in @($byParent[$cur])) {
          if ($child) { $total += [int64]($child.WorkingSetSize / 1KB); $queue += $child.ProcessId }
        }
      }
      return $total
    } else {
      # Linux/other: parse /proc once.
      $procs = @{}
      foreach ($dir in Get-ChildItem /proc -Directory -ErrorAction SilentlyContinue) {
        $procId = 0
        if (-not [int]::TryParse($dir.Name, [ref]$procId)) { continue }
        $statFile = Join-Path $dir.FullName 'stat'
        try {
          $stat = Get-Content $statFile -ErrorAction Stop
          # comm may contain spaces/parens — split after the final ')'.
          $closeIdx = $stat.LastIndexOf(')')
          if ($closeIdx -lt 0) { continue }
          $rest = $stat.Substring($closeIdx + 2).Split(' ', [System.StringSplitOptions]::RemoveEmptyEntries)
          # fields after comm: state(3) ppid(4) ... rss is field 24 -> index 21 in $rest
          $ppid = [int]$rest[1]
          $rssPages = [int64]$rest[21]
          $procs[$procId] = @{ Ppid = $ppid; RssKb = $rssPages * 4 }
        } catch { }
      }
      $total = 0
      if ($procs.ContainsKey($RootPid)) { $total += [int64]$procs[$RootPid].RssKb }
      $queue = New-Object System.Collections.Generic.Queue[int]
      $queue.Enqueue($RootPid)
      $seen = @{}
      while ($queue.Count -gt 0) {
        $cur = $queue.Dequeue()
        if ($seen.ContainsKey($cur)) { continue }
        $seen[$cur] = $true
        foreach ($kv in $procs.GetEnumerator()) {
          if ($kv.Value.Ppid -eq $cur) {
            $total += [int64]$kv.Value.RssKb
            $queue.Enqueue([int]$kv.Key)
          }
        }
      }
      return $total
    }
  } catch {
    return 0
  }
}

$summary = [ordered]@{
  family = $Family; rounds_requested = $Rounds; build_dir = $BuildDir
  started_at = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
  rounds = @(); result = 'pass'; first_failure_round = 0
}
$stopwatch = [System.Diagnostics.Stopwatch]::StartNew()
$failedRound = 0

for ($round = 1; $round -le $Rounds; $round++) {
  if ($stopwatch.Elapsed.TotalSeconds -gt $TotalBudgetSec) {
    Write-Output "total budget $($TotalBudgetSec)s exceeded before round $round — stopping"
    break
  }
  $logFile = Join-Path $outRoot "round-$round.log"
  $ctestArgs = @('--test-dir', $BuildDir, '-R', $Family, '-j', '1', '--output-on-failure', '--timeout', "$RoundTimeoutSec") + $configArgs
  Write-Output ">> round $round/$Rounds ctest $($ctestArgs -join ' ')"
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  $proc = Start-Process -FilePath 'ctest' -ArgumentList $ctestArgs -NoNewWindow -PassThru `
    -RedirectStandardOutput "$logFile.out" -RedirectStandardError "$logFile.err"
  $peakKb = 0
  while (-not $proc.HasExited) {
    $rss = Get-TreeRss -RootPid $proc.Id
    if ($rss -gt $peakKb) { $peakKb = $rss }
    Start-Sleep -Seconds 2
    if ($sw.Elapsed.TotalSeconds -gt ($RoundTimeoutSec + 60)) {
      try { $proc.Kill() } catch { }
      break
    }
  }
  try { $proc.WaitForExit() } catch { }
  $rss = Get-TreeRss -RootPid $proc.Id
  if ($rss -gt $peakKb) { $peakKb = $rss }
  $exitCode = $proc.ExitCode
  $sw.Stop()
  if (Test-Path "$logFile.out") { Get-Content "$logFile.out" | Out-File -FilePath $logFile -Encoding utf8 }
  if (Test-Path "$logFile.err") { Get-Content "$logFile.err" | Out-File -FilePath $logFile -Append -Encoding utf8 }
  Remove-Item "$logFile.out", "$logFile.err" -ErrorAction SilentlyContinue
  $row = [ordered]@{ round = $round; exit_code = $exitCode; wall_seconds = [math]::Round($sw.Elapsed.TotalSeconds, 1); peak_rss_kb = $peakKb; log = (Split-Path $logFile -Leaf) }
  $summary.rounds += $row
  Write-Output ("round {0}: exit={1} wall={2}s peakRSS={3}MB" -f $round, $exitCode, $row.wall_seconds, [math]::Round($peakKb / 1024, 1))
  if ($exitCode -ne 0) {
    $failedRound = $round
    $firstLog = Join-Path $outRoot "first-failure-round$round.log"
    Copy-Item $logFile $firstLog
    Write-Output "first failure at round $round — verbatim log: $firstLog"
    break
  }
}

$summary.result = $(if ($failedRound -gt 0) { 'fail' } else { 'pass' })
$summary.first_failure_round = $failedRound
$summary.finished_at = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
$summaryPath = Join-Path $outRoot 'flake-watch-summary.json'
($summary | ConvertTo-Json -Depth 6) | Set-Content $summaryPath -Encoding utf8
Write-Output "summary: $summaryPath"

if ($failedRound -gt 0) { exit 2 }
exit 0
