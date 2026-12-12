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

Host requirement, confirmed by re-review on 2026-12-09: the probe needs a
Windows host with pwsh >= 7.4 and the MSVC toolchain. On a Linux host the
interpreter is absent (probe not executed at all) and the non-Windows guard
would exit 3 with `executed: false`. The three preparation inputs can be
staged in their platform-native form on Linux (the locks carry both
node/CPython archives), but the Windows package path remains Windows-only.

Requires pwsh >= 7.4 (`Start-Process -Environment`). Exit codes: `0` all four
acceptance rows passed, `2` an acceptance item failed (the report is still
complete), `1` probe infrastructure error, `3` the host cannot run the probe
(non-Windows or unsupported interpreter; the report records
`executed: false` and nothing is executed). The probe never fabricates
evidence: a not-executed step stays not-executed in the report.
