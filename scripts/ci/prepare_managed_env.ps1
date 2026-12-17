# prepare_managed_env.ps1 — one-shot managed runtime env provisioning (GOAL-06 WP-C).
#
# Stages the three pinned, relocatable runtime payloads into a worktree-local
# root (default build-managed/) so packaged-runtime ctest lanes and track 04
# can consume them without re-downloading:
#   <Root>/python-runtime/   scripts/prepare_python_runtime.py --destination
#   <Root>/pi-sdk/           scripts/prepare_pi_runtime.py     --destination
#   <Root>/pi-product/       scripts/prepare_pi_product.py     --destination --sdk-stage <Root>/pi-sdk
#
# Idempotency: every stage is re-validated through its own --verify-stage,
# which compares the stage receipt against the CURRENT pinned locks (verified
# in the prepare scripts — python_runtime.py:215, prepare_pi_runtime.py:377,
# prepare_pi_product.py:85). A run where all three stages verify prints
# exactly "unchanged" and exits 0 without network or disk writes beyond the
# stamp. Otherwise only the stale/missing stages are rebuilt.
#
# Safety: Root must resolve inside the repository (Autonomy default 5 — never
# write user-level directories). Stage directories are the only payloads the
# script may delete, and only after the path is proven to sit under Root.
#
# Usage:
#   pwsh scripts/ci/prepare_managed_env.ps1 [-Root build-managed] [-Offline]
# Exit codes: 0 ok / unchanged; 1 prepare or verify failure; 2 usage error.
param(
  [string]$Root = 'build-managed',
  [switch]$Offline
)

$ErrorActionPreference = 'Stop'
$repoRoot = Resolve-Path (Join-Path $PSScriptRoot '../..')
Set-Location $repoRoot

# --- Resolve python once; prepare scripts are stdlib-only -------------------
$python = $null
foreach ($cand in @('python3', 'python')) {
  $exe = Get-Command $cand -ErrorAction SilentlyContinue
  if ($exe) { $python = $exe.Source; break }
}
if (-not $python) { Write-Error 'python3/python not found on PATH'; exit 2 }

# --- Root must stay inside the repository -----------------------------------
$rootPath = [System.IO.Path]::GetFullPath((Join-Path (Get-Location) $Root))
$repoFull = [System.IO.Path]::GetFullPath($repoRoot.Path)
if (-not ($rootPath.StartsWith($repoFull + [System.IO.Path]::DirectorySeparatorChar))) {
  Write-Error "Root must be inside the repository: $rootPath"
  exit 2
}

# The prefix check above is purely textual — a symlink/junction at Root or at
# a stage directory would write (and delete) through the link into a target
# outside the repository. Reject reparse points outright.
function Assert-NotReparsePoint([string]$Path, [string]$What) {
  $item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
  if ($null -ne $item -and $null -ne $item.LinkType) {
    [Console]::Error.WriteLine("$What must not be a $($item.LinkType): $Path -> $($item.Target -join ', ')")
    exit 2
  }
}
if (Test-Path $rootPath) { Assert-NotReparsePoint $rootPath 'Root' }

$stages = @(
  @{ Name = 'python-runtime'; Script = 'scripts/prepare_python_runtime.py'; Extra = @() },
  @{ Name = 'pi-sdk';         Script = 'scripts/prepare_pi_runtime.py';     Extra = @() },
  @{ Name = 'pi-product';     Script = 'scripts/prepare_pi_product.py';     Extra = @('--sdk-stage', (Join-Path $rootPath 'pi-sdk')) }
)

function Test-Stage($stageDir, $script, $extra) {
  if (-not (Test-Path $stageDir)) { return $false }
  $vargs = @($script, '--verify-stage', $stageDir) + $extra
  & $python @vargs 1>$null 2>$null
  return ($LASTEXITCODE -eq 0)
}

$cacheDir = Join-Path $rootPath 'cache'
$rebuilt = @()
$failed = @()
foreach ($s in $stages) {
  $stageDir = Join-Path $rootPath $s.Name
  if (Test-Stage $stageDir $s.Script $s.Extra) {
    Write-Output "verified: $($s.Name)"
    continue
  }
  # Rebuild: remove only the proven in-root stage directory first.
  if (Test-Path $stageDir) {
    $resolvedStage = [System.IO.Path]::GetFullPath($stageDir)
    if (-not $resolvedStage.StartsWith($rootPath + [System.IO.Path]::DirectorySeparatorChar)) {
      Write-Error "refusing to remove path outside Root: $resolvedStage"
      exit 2
    }
    Assert-NotReparsePoint $resolvedStage 'stage directory'
    Remove-Item -Recurse -Force $resolvedStage
  }
  New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
  # prepare_pi_product.py accepts neither --cache-dir nor --offline (it never
  # downloads — its inputs are the sdk stage and the in-repo product sources).
  if ($s.Script -like '*prepare_pi_product.py') {
    $pargs = @($s.Script, '--destination', $stageDir) + $s.Extra
  } else {
    $pargs = @($s.Script, '--destination', $stageDir, '--cache-dir', $cacheDir) + $s.Extra
    if ($Offline) { $pargs += '--offline' }
  }
  Write-Output ">> $python $($pargs -join ' ')"
  & $python @pargs
  if ($LASTEXITCODE -ne 0) {
    Write-Output "FAILED: $($s.Name) prepare exit $LASTEXITCODE"
    $failed += $s.Name
    continue
  }
  # Prepare claims success — demand verify before blessing the stamp.
  if (-not (Test-Stage $stageDir $s.Script $s.Extra)) {
    Write-Output "FAILED: $($s.Name) verify after prepare"
    $failed += $s.Name
    continue
  }
  $rebuilt += $s.Name
}

if ($failed.Count -gt 0) {
  Write-Output "managed env incomplete: $($failed -join ', ')"
  exit 1
}

if ($rebuilt.Count -eq 0) {
  Write-Output 'unchanged'
  exit 0
}

$stamp = [ordered]@{
  schema = 'sicnu.managed-env/1'
  prepared_at = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
  stages = $stages.Name
  offline = [bool]$Offline
}
New-Item -ItemType Directory -Force -Path $rootPath | Out-Null
$stamp | ConvertTo-Json | Set-Content -Path (Join-Path $rootPath 'managed-env.json') -Encoding utf8
Write-Output "prepared: $($rebuilt -join ', ')"
exit 0
