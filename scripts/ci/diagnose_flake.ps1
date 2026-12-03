# diagnose_flake.ps1 — CI flake catalog diagnostics (#2234, goal-01 R1).
#
# The catalog (#2234 comment, expanded) tracks four root-cause families:
#   A - detached threads outliving static destruction (4 symptom spellings,
#       root #2233: job_engine watchdog detach, studio reaper detach, local
#       static lookup tables dying at exit while workers still run)
#   B - plugin-host crash-code bucket flapping (4002 vs 4100 at
#       tests/test_plugin_host_process.cpp, signal/exit-code race)
#   C - pi-bridge timeout-vs-abort message race (wait_semantics test expects
#       /timed out/i but 'Aborted during exp-rs tool call' wins under load)
#   D - sleep-then-assert timing races (#1751, see scan_sleep_assert.py)
#
# Modes:
#   .\scripts\ci\diagnose_flake.ps1                     # scan the tree, report suspect sites per shape
#   .\scripts\ci\diagnose_flake.ps1 -FailLog out.log    # classify a failing ctest log into a shape
#
# Diagnostic only: exit 0 whenever it runs to completion; findings are a
# triage input, not a gate.
param(
  [string]$Root = '.',
  [string]$FailLog = '',
  [switch]$Json
)

$ErrorActionPreference = 'Stop'
Set-Location $Root
$report = [ordered]@{}

# ---------------------------------------------------------------- Shape D
Write-Output '=== Shape D — sleep-then-assert (#1751) ==='
$scan = & python3 scripts/test_hygiene/scan_sleep_assert.py --root tests 2>$null
if (-not $scan) { $scan = & python scripts/test_hygiene/scan_sleep_assert.py --root tests 2>$null }
$pairLine = ($scan | Select-String '^sleep_assert_sites=').Line
Write-Output $pairLine
$report['shapeD'] = $pairLine
$scan | Select-String '^\* ' | Select-Object -First 10 | ForEach-Object { Write-Output "  $($_.Line)" }

# ---------------------------------------------------------------- Shape A
Write-Output '=== Shape A — detached threads vs static destruction (#2233) ==='
$aSites = @()
foreach ($f in (Get-ChildItem src -Recurse -Include *.cpp, *.h)) {
  $lines = Get-Content $f.FullName
  for ($i = 0; $i -lt $lines.Count; $i++) {
    if ($lines[$i] -match '\.detach\(\)') {
      $aSites += [pscustomobject]@{ file = $f.FullName.Replace((Get-Location).Path + '/', '').Replace((Get-Location).Path + '\', '');
                                   line = $i + 1; text = $lines[$i].Trim() }
    }
  }
}
Write-Output ("detach() call sites in src/: {0}" -f $aSites.Count)
$aSites | Select-Object -First 12 | ForEach-Object { Write-Output ("  {0}:{1}  {2}" -f $_.file, $_.line, $_.text) }
$known = @('src/jobs/job_engine.cpp', 'src/app/experiment_studio/experiment_studio_dock.cpp')
foreach ($k in $known) {
  if (Test-Path $k) { Write-Output "  known #2233-linked site present: $k" }
}
$report['shapeA_detach_sites'] = $aSites.Count

# ---------------------------------------------------------------- Shape B
Write-Output '=== Shape B — plugin-host crash-code mapping (#2234) ==='
$bPaths = @('src/plugins', 'src/plugin_host', 'src/sdk', 'tests/test_plugin_host_process.cpp',
            'tests/fixtures/isolation_plugin')
foreach ($p in $bPaths) {
  if (-not (Test-Path $p)) { continue }
  $hits = Get-ChildItem $p -Recurse -Include *.cpp, *.h |
    Select-String -Pattern '\b(4002|4100)\b' -List
  foreach ($h in $hits) {
    Write-Output ("  {0}:{1}  {2}" -f $h.Path.Replace((Get-Location).Path + '\', '').Replace((Get-Location).Path + '/', ''), $h.LineNumber, $h.Line.Trim())
  }
}
Write-Output '  interpretation: 4002 = deliberate-crash exit code bucket, 4100 = abnormal-termination bucket.'
Write-Output '  flake = child death observed as signal instead of exit code (or vice versa) under load.'

# ---------------------------------------------------------------- Shape C
Write-Output '=== Shape C — timeout vs abort message race (pi bridge) ==='
$cPaths = @('pi/test', 'tests')
foreach ($p in $cPaths) {
  if (-not (Test-Path $p)) { continue }
  Get-ChildItem $p -Recurse -Include *.mjs, *.js, *.cpp, *.h |
    Select-String -Pattern 'timed out|Aborted during' |
    ForEach-Object {
      Write-Output ("  {0}:{1}  {2}" -f $_.Path.Replace((Get-Location).Path + '\', '').Replace((Get-Location).Path + '/', ''), $_.LineNumber, ($_.Line.Trim() -replace '\s+', ' '))
    }
}
Write-Output '  fix pattern: the assertion must accept both legal terminal messages (or pin one path).'

# ------------------------------------------------------- Failure-log mode
if ($FailLog) {
  Write-Output ("=== Classifying failure log: {0} ===" -f $FailLog)
  $log = Get-Content $FailLog -Raw
  $verdicts = @(
    @{ shape = 'A'; pattern = 'Subprocess aborted|SEGFAULT.*(TaskCenter|dispatcher|OBIA)' },
    @{ shape = 'B'; pattern = 'crash\["code"\].*== ?"4002"|"code".*4100' },
    @{ shape = 'C'; pattern = "Aborted during exp-rs tool call|timed out" },
    @{ shape = 'D'; pattern = 'test_plugin_host_process|QTest::qWait|msleep' }
  )
  foreach ($v in $verdicts) {
    if ($log -match $v.pattern) { Write-Output ("  likely shape {0}: matched /{1}/" -f $v.shape, $v.pattern) }
  }
}

if ($Json) {
  $report | ConvertTo-Json -Depth 3
}
Write-Output 'diagnose_flake: complete (diagnostic only, not a gate)'
exit 0
