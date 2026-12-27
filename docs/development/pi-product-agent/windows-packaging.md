# Windows application packaging

The Pi backend uses the packaged Node and SDK. `SICNU_BUNDLE_PI` defaults to OFF
during migration; enabling packaging does not select the conversation backend.
Preparation is explicit and application startup never runs npm or downloads a
runtime. A build-time Python interpreter is required; the installed application
uses its bundled Python 3.12.16 for managed scripts.

Prepare the immutable SDK with `scripts/prepare_pi_runtime.py --destination
<sdk-prefix> --cache-dir <cache> --node-archive <verified-official-zip>`.
Use `--offline` after populating the cache. The Node lock, production package
lock and AuthContext patch are verified before publishing the stage.

Prepare the small first-party wrapper separately with
`scripts/prepare_pi_product.py --destination <product-prefix> --sdk-stage
<sdk-prefix>`. A wrapper edit needs a new product stage, while the SDK remains
unchanged. The product receipt binds the complete SDK receipt and its vendor
recipe. Install both `PiRuntime` and `PiProduct` components together; a wrapper
component without its verified SDK fails.

Configure a native Windows x64 Release build with:

```text
-DSICNU_EMBED_PYTHON=OFF
-DSICNU_LAB_SKIP_PYTHON_BINDINGS=ON
-DSICNU_BUNDLE_PYTHON=ON -DSICNU_PYTHON_RUNTIME_STAGE=<python-prefix>
-DSICNU_BUNDLE_PI=ON -DSICNU_PI_RUNTIME_STAGE=<sdk-prefix>
-DSICNU_PI_PRODUCT_STAGE=<product-prefix>
```

Configure and install verify the selected stages. SDK verification may take
several minutes on a machine scanning many small files; it has a separate
15-minute budget from the model handshake. No stage is prepared implicitly.

After building the application, translations, CLI and worker, run
`scripts/stage_windows_application.ps1 -BuildDir <release-build> -RuntimeStage
<python-prefix> -PackageRoot <fresh-repository-dist-child> -Cmake <cmake.exe>`.
Qt, QCA and QtKeychain default to the paths recorded in the CMake cache and may
be supplied explicitly. The script requires dumpbin beside the configured
compiler, app-local release CRT files and a complete configured dependency set.
It refuses Debug CRT, host Python imports, unresolved non-system PE imports
and output reparse points. Only the actual Windows x64 Node prebuild is checked
as a PE; upstream resources for other platforms remain in the SDK receipt.

The script preserves the Python/SDK/product receipts, deploys both Chinese
translation catalogs, writes the complete application manifest and creates a
ZIP using bundled Python's standard library. Each receipted file, including
hidden and long-path resources, is hashed while archiving. It never overwrites
an existing release ZIP. The ZIP's SHA-256 is written beside it.

Extract the ZIP into a fresh path outside the repository, with spaces and
Chinese characters. Validate the extracted receipts and run the packaged
private protocol with a local model fixture and no system Node/npm/Python in
PATH. These packaging checks are separate from the Qt approval, Python NDVI,
real model and visible bilingual delivery acceptance in the implementation
ledger. StepFun inference still requires access to the configured model API.

## Release probe

`scripts/pi_p5_release_probe.ps1` automates the P5 acceptance evidence chain
in one tracked entry point: reuse or run the single full Release build of the
track (`release-package` preset, `ENABLE_TESTS=OFF`), stage the application
with `stage_windows_application.ps1`, expand the ZIP into an out-of-repo path
containing spaces and Chinese characters, verify — by asking `cmd.exe` with
the crafted environment itself — a minimal child PATH in which system
Node/npm/Python cannot be resolved, cold start the packaged
`bin\sicnu_geo_rs.exe` offscreen, then run the four-way acceptance harness
(en/zh × Native/Pi, in-test loopback model fixture) with the relocated
install as the Pi product prefix and the packaged bundled Python as the
managed bootstrap, so the Pi sections drive the packaged Node/Pi runtime and
the Python sections drive the packaged CPython. The harness binary comes
from `-TestBuildDir` (a tests-enabled build; the Release tree is
`ENABLE_TESTS=OFF` by the ledger constraint and carries no test binaries).
Screenshots are captured by the test driver's `QWidget::grab()` hook; raw
console output stays in a temp directory and only a scrubbed tail enters the
evidence tree. Every step lands in `probe-report.json` with its exit code,
the isolation probe results (`path_isolated`, `system_node_found`,
`system_npm_found`, `system_python_found`) and the acceptance-row verdicts.

```powershell
pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-<sha> -TestBuildDir build-dev [-SkipBuild]
```

The release-build step no longer uses a fixed 90-minute wall. Both probe forms
compute a host-adaptive budget before the build: 90 minutes plus the dominant
load/free-memory extension, hard-capped at 150 minutes. The build step records
`budget_minutes`, `budget_base_minutes`, `budget_extension_minutes`,
`host_load1`, `host_cpu_count` and `host_mem_available_mb` in both reused and
full-build report payloads, so the chosen budget and the host readings are
auditable. The cap is enforced while the build is running: the Linux form
terminates the cmake/ninja process group at the deadline (direct watchdog
mutation: fake hanging build -> exit 124), and the Windows form terminates the
build process tree with `taskkill /T /F`. The schema test statically locks
both enforcement paths; the adaptive calculation cannot become an unbounded
wait. ZIP, screenshot and visible-evidence path fields in the report pass
through the same `<repo>`/`<home>` deidentification rule as the build path.

Host requirement, confirmed by re-review on 2026-12-09: the probe needs a
Windows host with pwsh >= 7.4 and the MSVC toolchain. On a Linux host the
interpreter is absent (probe not executed at all) and the non-Windows guard
would exit 3 with `executed: false`. The three preparation inputs can be
staged in their platform-native form on Linux (the locks carry both
node/CPython archives), but the Windows package path remains Windows-only.

Requires pwsh >= 7.4 (`Start-Process -Environment`). Exit codes: `0` all four
acceptance rows passed, `2` an acceptance item failed or is partial (the report
is still complete), `1` probe infrastructure error, `3` the host cannot run the probe
(non-Windows or unsupported interpreter; the report records
`executed: false` and nothing is executed). The probe never fabricates
evidence: a not-executed step stays not-executed in the report.

### Linux form and shared report contract

`scripts/pi_p5_release_probe.sh` is the Linux x86-64 form of the same evidence
chain. It reuses or creates the `release-package` build, installs the tree,
writes a ZIP that preserves Unix executable bits and symlinks, extracts it
outside the repository into a path containing spaces and Chinese characters,
probes a minimal child PATH, cold-starts the packaged application offscreen,
prepares the relocated managed Python environment, and runs the en/zh ×
Native/Pi harness with screenshots and `probe-report.json`.

The Linux package deliberately does not bundle Node/Pi: `cmake/PiRuntime.cmake`
refuses `SICNU_BUNDLE_PI` on non-Windows hosts. The Linux probe therefore drives
the Pi sections with the real staged Pi 1.12.0 product prefix prepared by
`scripts/ci/prepare_managed_env.sh`; the report states this boundary instead of
claiming the ZIP carries Node. The packaged CPython 3.12.16 runtime and offline
wheelhouse do come from the ZIP.

```bash
bash scripts/pi_p5_release_probe.sh --language en \
  --out-dir build-logs/pi-p5-<sha> [--skip-build]
```

Both probe forms emit schema `sicnu.pi-p5-report/1` with the same top-level
field set, six lifecycle step keys (`build`, `staging`, `relocation`, `isolation`,
`cold_start`, `delivery`) plus a shared `error` key, identical lifecycle
payload field sets, four acceptance-row keys and exit-code semantics.
`tests/test_pi_p5_probe_schema.cpp` locks that contract.

### Windows one-command acceptance lane

`scripts/dev/run_pi_windows_acceptance.ps1` is the operator entry point for a
fresh Windows machine. One command prepares or verifies the three pinned
stages (`python-runtime`, `pi-sdk`, `pi-product`), runs the release probe, and
then writes the machine-readable acceptance matrix through
`pi_p4_acceptance.py --preflight --json`:

```powershell
pwsh scripts/dev/run_pi_windows_acceptance.ps1 [-Root build-managed] [-SkipStage] [-Language en|zh_CN]
```

The wrapper keeps the probe's exit code when the probe ran (so acceptance
failure/partial remains exit 2 rather than being hidden by a later successful
matrix write). `-SelfTest` validates parameter parsing, dependency-step
existence, schema anchors and fail-closed ordering without executing host
steps; on a non-Windows host the real lane exits 3 before preparing anything.
The Linux verification of the wrapper is static/self-test only and is recorded
as `verified-on: static`, never as Windows evidence.

### Windows evidence channel

`.github/workflows/platform-tests-optin.yml` contains the dispatch-only
`pi-p5-release-probe` job. It prepares the pinned Python/Pi stages and the
tests-enabled harness, builds the Release package tree, runs the PowerShell
probe, uploads `probe-report.json` and response-redacted screenshots as
artifacts, and writes the verdict to the job summary. The redaction step
requires the exact four-way screenshot inventory and masks the synthetic model
label plus the Native/Pi response rows before publishing a sanitized tree.
Raw build/stage/console logs are not uploaded. The probe script itself is
pass-ready since the empty-pass defects were fixed
(pi-sdk-1-11-and-probe-readiness-202612): the delivery prepares the relocated
managed-environment root via the `test_python_agent_mvp` harness before the
four-way run, uses the comma-free wildcard Catch2 filter, forces
`SICNU_TEST_REQUIRE_PI=1`, fails closed on the exact four-way screenshot
inventory, and reports a host-derived `platform` field. The invariants are
checked by the probe's `-SelfTest` entry and locked statically by
`tests/test_pi_p5_probe_schema.cpp`. This track did not trigger the dispatch
job; a Windows run remains `not-executed` until a human dispatches it and
produces evidence, and only Windows evidence plus an `accepted` P4 can flip
the default conversation backend.

### Visible-row close-out (pi-sdk-1-12-and-acceptance-closure-202612)

The probe now also drives `tests/test_pi_p5_visible_rows` — one extra harness
per language (en, zh_CN), each as TWO processes: `deliver` (model-driven Pi
delivery, localized Python task titles, result-card `agentShowResult` click
through the shell's display seam, the localized display-failure dialog, then a
project save) and `reopen` (a fresh process that reads the saved project,
re-checks the delivered asset is registered and GDAL-readable, and displays it
again). This closes the last "result_ui partial — show-on-map click is not
covered" gap: a passing probe now records the result_ui and bilingual rows as
`passed` with the sub-items named, and a failing visible-row sub-step records
`failed` listing exactly which sub-items were not proven. The report gains a
`visible_rows` lifecycle step and the enforced screenshot inventory grows to
twelve PNGs (four-way four plus `visible-{en,zh_CN}-{job-titles,show-on-map,
error-dialog,reopened}`); the job-titles shot captures the Task Center task table
only, so no published screenshot contains model text or paths. The shell form
masks the whole model combobox of the four-way shots, requires the Pi combo
to run (`SICNU_TEST_REQUIRE_PI=1`, the contract this form already locks) and
writes `<repo>`/`<home>` placeholders instead of user-directory paths into its
logs and report; this form de-identifies `build_dir` the same way. The shared contract is
locked by `tests/test_pi_p5_probe_schema` (step name, payload field set,
per-form phase anchors, fail-closed inventory) and the per-row rerun commands
live in `docs/development/pi-product-agent/acceptance-runbook.md`.
