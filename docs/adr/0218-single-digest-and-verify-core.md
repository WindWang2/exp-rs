# ADR 0218 — Single digest implementation, single verification core, declared header privacy

- Status: Accepted (2026-12-26)
- Track: `zcode/arch-debt-layer1-digest-verify-include-202612`
- Supersedes: the "verifier authority is `src/verify`" split notice (#1601) in `src/verify/CMakeLists.txt` and the parallel-core notice in `src/verification/CMakeLists.txt`; the "local implementation, no external dependency" rationales of the retired SHA-256 carriers.
- Registry impact: 51 modules / 6 layers / 223 cross-module link edges unchanged. Two registry edits: `sicnu_verifier` moves from the `verification` module's `targets` to `excluded_targets` (it is an INTERFACE alias), and every module gains a `public_headers` list.

## Context

PR #2876 landed the 51-module registry, validated link edges at configure time and cleared include-direction violations. Its REVIEW.md §6 recorded three debts it left open:

1. **Many SHA-256 carriers.** Eleven copies of the FIPS 180-4 compression function: seven module translation units (geospatial, faultlab, grader, lab, planner, preflight, repair_planner) and four in-file cores (the export vault's HMAC/PBKDF2, the export archive, the plugin packager, the repair-approval MAC), plus a Qt-backed artifact digest and one thin wrapper. A defect or a performance fix had to be found and repeated in each; only four of them were cross-checked (the `test_verify_chain_locale_matrix` parity gate).
2. **Two verification cores.** `src/verify` (ADR 0172 experiment verifier: spec → engine → evidence → report) and `src/verification` (three-valued scientific checks + the shared verdict algebra `result_lattice`, #2319) sat in one registry module as two compiled cores with two type systems. Both roll-ups already delegated to `latticeCombine`.
3. **No header privacy.** `${CMAKE_SOURCE_DIR}/src` is every target's include root. #2876 validated include *direction*; nothing said which of a module's headers were anyone else's business.

## Decision

### D1 — One digest: `sicnu::digest` in `src/platform/digest.{h,cpp}`

- Qt-free, std-only. Surface: a copyable streaming `Sha256` (`update(const void*, size_t)`, `update(const std::string&)`, `finalize(unsigned char*)`, `finalize()` → 32 raw bytes, `finalizeHex()` → 64 lowercase hex; every `finalize` resets), one-shots `sha256Bytes(void*, len)`, `sha256Hex(void*, len)`, `sha256Hex(std::string_view)` and `toHex`.
- One string overload on purpose (`std::string_view`): pairing it with a `const std::string&` overload makes character-literal calls ambiguous.
- The constants, state layout, `processBlock` and `update` are the former `src/geospatial/util/sha256.cpp` verbatim (the copy pinned by known-answer vectors). `finalize` is the one deliberate difference: it pads in a single `update` and can write into caller memory. The byte-at-a-time, heap-returning form cost +52% on PBKDF2-HMAC-SHA256 and left derived key material on the heap; the new form measures within ±2% of the retired fast cores at `-O2` and allocates nothing on the HMAC paths.
- **Distribution: compiled in, not linked.** `digest.cpp` is in the source list of each consuming target, as the per-module copies were before. The leaf libraries' recorded guards ("links jsoncpp only") survive and no `depends_on` edge changes.
- Former carriers: seven module headers stay as header-only inline wrappers over `platform/digest.h` where a function API is still used (`faultlab/util/sha256.h`, `grader/grader_sha256.h`, `lab/sha256.h`, `planner/sha256_util.h`, `preflight/sha256.h`, `repair_planner/repair_sha256.h`, `verify/verify_sha256.h`); the rest call `sicnu::digest` directly and their translation units are deleted. HMAC/PBKDF2 (`output_crypto.cpp`) are rebuilt on copied midstates with unchanged public signatures.
- Semantic deltas, recorded: `grader::Sha256` and `lab::LabSha256` were classes with no remaining class users — their headers now expose the function those callers used. `grader::Sha256` silently ignored `update` after a digest; the single implementation resets instead, and `test_grader_schema` pins that contract.
- Out of scope (unchanged): Qt-side callers of `QCryptographicHash` — 68 non-upstream files at the base commit, 57 of them SHA-256, among them nine repo-defined helper functions (`teaching_admin/json_util.h`, `agent/cartography/*`, `agent/harness/workflow_ir.cpp`, `experiment/*`) — plus `tools/sha256.{h,cpp}` in the sample foundry and upstream `src/core` crypto. They call a library rather than implement the algorithm; this decision unifies repo-owned implementations. Qt therefore remains a second provider of SHA-256 in the codebase — a recorded, not a hidden, cost.
- Pinned by `tests/test_digest_unification.cpp`: FIPS 180-4 vectors (including the 10^6-'a' vector), block boundaries 55/56/57/63/64/65 with chunked == one-shot, copyable midstate, every legacy entry byte-equal on the same inputs, file digests, RFC 4231 / RFC 7914 HMAC and PBKDF2 vectors. Every literal in the file is generated from OpenSSL's `hashlib`/`hmac`, never typed from memory. File digests cross the path boundary through `sicnu::portable::pathFromUtf8`, like every other `std::string` path in the repo.

### D2 — One verification core: `src/verification` compiles it; `src/verify` forwards

- Nine translation units and eleven headers move from `src/verify/` to `src/verification/` unchanged and compile into `sicnu_verification`. `src/verify/` keeps eleven one-line forwarding headers and `sicnu_verifier`, now `add_library(... INTERFACE)` linking `sicnu_verification`.
- CMake's Ninja generator emits no build-system target for a source-less INTERFACE library, so `sicnu_verifier` is listed in `excluded_targets` (as `exprs_sdk` is) and `build_module.py verification` builds the three real targets.
- `sicnu_verification` sets `POSITION_INDEPENDENT_CODE ON`: the moved objects reach `libsicnu_agent.so` through `sicnu_verify_adapters(_gdal)`. The old leaf was PIC; the authority library was not.
- The old leaf's layer tripwire moved with the code: `sicnu_verification` fails configure unless its links are jsoncpp and `sicnu_contracts` and nothing else.
- Production includers name the authority (`src/verify_adapters` includes `verification/<name>.h`); test code keeps the forwarding paths, which is what the forwarding layer is for. Link lines are not rewritten: the compat target keeps `sicnu_verify_adapters` and `explain` resolving, and `sicnu_verify_adapters`' link guard ("jsoncpp + `sicnu_verifier` only") still reads true.
- Each side keeps its namespace and wire formats (`sicnu::verify` vs `sicnu::verification`); what they share is the verdict algebra and the digest. The merge ends the state where the ADR 0172 engine compiled twice under two names.
- `result_lattice` touchpoints are not reduced: the three production users (agent harness ×2, agent_loop), `status_lattice.cpp`, `verify_status.cpp` (now inside `src/verification`) and the lattice test all remain, plus the new pin.
- Pinned by `tests/test_verify_core_unification.cpp`, exercised through the forwarding headers: empty evidence → `Indeterminate`; `aggregateStatus`, `combineAll` and `latticeCombine` agree over every multiset of a verdict alphabet and pairwise over the full status × status space; wire spellings and look-alike refusal; engine verdicts (interlock, unknown kind, missing provider, `artifact.exists` Pass/Fail/Indeterminate with the typed codes, invalid/unsealable/empty spec → `spec.valid` Fail); pack rules (duplicate spec id, `composePacks` conflict and order-independence, `packFromJson(packToJson(...))` digest round-trip); digest seams (`digestSha256Hex("abc")`, canonical order-insensitivity, non-finite refusal).

### D3 — Header privacy is declared in the registry and gated

- Every module declares `public_headers` in `cmake/modules.json`. A pattern starting with `src/` is matched against the repository path; any other against the path relative to the module's `directory`. `*` stays inside one segment, `**` crosses, `?` is one character. 378 lines across 51 modules: 24 list nested headers (one exact line each — the headers other modules already include), 24 declare only `*.h`, the three vendored upstream modules declare `**`.
- A module that declares nothing keeps the default: the top-level `*.h` of its directory.
- A header whose path says private (`internal/`, `detail/`, `private/`, `_impl.h`, `_internal.h`, `_p.h`) is private regardless of globs **unless a module lists it by name** — which makes granting it a visible, reviewable line.
- File ownership is derived from facts in a fixed order: target source lists, stem pairing, exact-directory consensus, then an unambiguous declared directory. Nothing is guessed. Headers in a directory several modules share (`src/app`, `src/operators`, `src/processing`, `src/workflow`) have no owner, and are still judged: an include from a module declaring that directory is in-family; any other include of an unowned header is a violation unless a declared surface covers it.
- Five explicit lines that are not de-facto surface but decisions: `data: internal/network_probe.h` (a documented seam — data owns the probe interface, the host supplies the Qt-Network implementation); `operators: framework/chunk_error_bridge.h`; `processing: framework/execution_id.h`, `framework/resource_estimation.h`, `framework/runtime_paths.h` (headers in directories two modules compile into, consumed across modules).
- `scripts/dev/check_includes.py` is the gate. It reads both `#include "x.h"` and `#include <x.h>` (a quoted include resolves against the including file and then `src/`; an angled one against `src/` only). `--json`, exit 1 while sites remain, `--deferred FILE` for waived sites (each needs a reason; a waiver whose site disappeared fails the gate). It runs as ctest `include_root_policy` together with `tests/test_include_root_policy.py`. It does not extend `SicnuModules.cmake`, whose configure-time scope stays link edges.
- A malformed declaration (absolute path, `..`, empty entry) is refused rather than read as a pattern that matches nothing.

## Consequences

- A SHA-256 defect or optimization lands in one file, and one test proves every entry point agrees.
- A second verifier cannot fork silently: there is one compiled engine, and roll-ups go through `result_lattice`.
- Including another module's undeclared header fails a local gate. Opening a header is an explicit registry line that a reviewer sees.
- The registry now carries a second kind of truth (visibility) next to link edges; `docs/architecture/module-map.md` documents the module graph, `docs/repo-layout.md` the visibility rule.
- Deliberately left: `internal/network_probe.h` still sits under `internal/` and should move to a public name; shared declared directories leave ownership undefined for unpaired headers; `processing` lists 146 nested headers, which says more about its width than about the gate.

## Verification anchors

- `ctest -R test_digest_unification -j1`, `ctest -R test_verify_core_unification -j1`, `ctest -R '^include_root_policy$' -j1`, `ctest -R '^module_registry$' -j1`.
- `python3 scripts/dev/check_includes.py --json` → exit 0, `cross_module_private_includes=0`, `unmapped_target_includes=0`.
- `python3 scripts/dev/modules.py check` → exit 0 (51 modules, 223 cross-module link edges).
- `git grep -l -E '(class|struct|namespace) [A-Za-z_]*(Sha256|SHA256)' -- src` → `src/platform/digest.h` only.

## 后续：中间层移除（arch-debt-layer2，2026-12-27）

The compatibility intermediate layers this ADR left in place are gone:

- The three digest wrappers kept by D1 (`faultlab/util/sha256.h`, `grader/grader_sha256.h`, `lab/sha256.h`) are deleted; their 17 callers name `sicnu::digest` directly. The planner/preflight/repair_planner wrappers remain (still-used function surfaces, out of that track's write scope).
- The D2 forwarding layer is deleted: `src/verify/` (eleven one-line headers and the `sicnu_verifier` INTERFACE alias) no longer exists. `sicnu_verification` is the only verification target; `sicnu_verify_adapters`, the test lanes, and the registry point at it directly. `tests/test_verify_forwarding_removed.cpp` pins the old paths shut.
- D3's direction follow-up: `check_includes.py` now also judges include direction from the registry's `layers` (upward = violation; same-layer bidirectional pair = violation), with site waivers shared with the privacy gate (none remain: the two sites this track first waived — the embedded-python app interface and the mission runtime store — were resolved upstream by #2993 before this landed). The `operators → processing` include direction is eliminated: the algorithm-contract declarations moved to `src/operators/algorithms/**` and `src/data/raster/**`, the output-commit seam (`src/data/output_commit_seam.h`) and the atomic-algorithm provider seam (`src/operators/framework/rs_atomic_provider.h`) were extracted, and the implementations stay in processing behind the unchanged link edges. Four headers that `analysis` consumes as well sit lower still (`src/data/raster/math_utils.h`, `src/data/raster/nodata_utils.h`, `src/data/tool_path_manager.h`, `src/platform/portable_random.h`), so `analysis` never includes `operators`, which includes `analysis`. `contract_inventory` moved to the cli module. The other upward sites this track first fixed itself (`radiometric_state.h`, `design_tokens.h`, the sdk plugin interface, the STAC publish path) were resolved upstream in #2993 by other means (`platform/radiometric_vocabulary.h`, local palettes, a forward declaration, the `ArchiveColdCopyVerifier` hook); the upstream fixes stand. The gate's ownership rule follows `$<TARGET_OBJECTS:…>` composition, so it still sees which module compiles a source after #2993–#3001 split the libraries into OBJECT sub-targets. Path mentions in historical records (CHANGELOG, earlier ADRs, `docs/superpowers/`) are left as written; `git log --follow` resolves them. The "deliberately left" seam above moved too: `src/data/internal/network_probe.h` is now `src/data/providers/data_source_probe.h` (renamed so it no longer shares a basename with the host implementation `src/app/display/network_probe.h`); the registry line and every include follow the file.

## 后续：sicnu_digest 单目标与包装头清零（standing-gates-green-202612，2026-12-29）

`digest.cpp` 不再被九个已登记目标重复编译：`src/platform` 新增 STATIC 目标 `sicnu_digest`（仅 `digest.{h,cpp}`，零 Qt、PIC、随 sdk 组件导出），`sicnu_platform` 与 faultlab / grader / planner / preflight / processing / repair_planner / science_context / verification 的聚合库一律改为 PRIVATE 链接它。最后三份摘要包装头（planner / preflight / repair_planner）删除，全部调用方直接命名 `sicnu::digest`（16 字符指纹形态 = `sha256Hex(x).substr(0, 16)`，与原 `fingerprint16` / `shortDigest` 逐字节等价）；`tests/test_digest_wrappers_removed.cpp` 钉住三个旧路径不再存在。
