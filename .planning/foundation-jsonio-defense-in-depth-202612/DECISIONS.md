# DECISIONS — foundation-jsonio-defense-in-depth-202612

Log of decisions taken under `autonomy=full`. One entry per decision; options considered + taken default.

## D-001 · 2026-12-25 · `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` missing

- Phase 0 step 4 requires reading it. It does not exist in the main checkout, the worktree, or anywhere under the repo (`find -name FINAL_REPORT.md` → empty; same UNDETERMINED outcome was recorded by prior tracks `feature-session-resilience-202612` D-003 and `feature-run-history-center-202612` D-01).
- Options: (a) treat as blocker; (b) UNDETERMINED + adopt the GOAL-quoted conclusion as a binding constraint.
- **Taken: (b)** — the GOAL itself quotes the operative finding ("一个手改坏的 JSON 文件就能让桌面应用启动即崩" — P0s AG-05-F01/AG-09-F01 were startup crashes from corrupted JSON). Constraint adopted: no parse site touched by this track may crash the process on malformed/deeply nested input; every failure is a typed error. Recorded in BASELINE.md §6.

## D-002 · 2026-12-25 · Open-PR union grew 323 → 335 files

- Live `gh pr list` union = 335 files vs 323 in the GOAL baseline snapshot. The CharReaderBuilder split is unchanged (60 track / 33 PR-owned = 93). Live result wins (GOAL Phase 0 step 3); no Write-scope overlap introduced.

## D-003 · 2026-12-25 · `git check-ignore -v` semantics vs runbook step 2

- Runbook step 2 expects "无输出（exit 1）" from `git check-ignore -v <GOAL.md>`. With the three-line whitelist pattern, `check-ignore -v` prints the negation pattern line (exit 0); plain `git check-ignore` prints nothing with exit 1, and `git add --dry-run` succeeds. Interpretation adopted: the intent is "GOAL.md is committable, not ignored" — verified via `git check-ignore` (no output, exit 1) + `git add --dry-run` (exit 0). Whitelist pattern copied verbatim from the `.planning/lab-spec-data-driven/` entry.

## D-004 · 2026-12-25 · New helper not needed → `jsonio_depth.h` stays empty-plan

- `parseBounded`/`readFileBounded` cover every identified migration need (per-site byte caps are parameters, not new APIs). Decision: do not create `src/agent/harness/jsonio_depth.h`; revisit only if a site genuinely needs a helper that `jsonio.h` lacks (then Autonomy default #2 applies). This avoids any conflict surface with #2870's `jsonio.h` changes.

## D-005 · 2026-12-25 · Test file granularity

- Autonomy default #3 fixes the naming scheme `tests/test_<module>_jsonio_sites.cpp` with CTest target names identical to the file stem. `<module>` = top-level src module group (agent, agentbench, app, cli, contracts, explain, geospatial, grader, help, lab, operators, processing, recipes, scientific_state, sdk, teaching, verify, workflow, runtime, preflight, faultlab, lab_pack, agent_loop, agent cartography folded into agent). One Catch2 TU per module keeps `tests/CMakeLists.txt` additions minimal (GOAL allows only appending registration lines). Final set driven by which modules actually contain migrated sites; pinned sites with no migration still get the deep-nesting rejection test where a parse entry point is testable.

## D-006 · 2026-12-25 · Byte-cap defaults

- Default 256 KiB (parseBounded default) for state/journal/manifest/protocol files; 16 MiB for parameter-grade payloads where existing code demonstrably handles large documents (each such site's evidence recorded in EVIDENCE.md when migrated). Sites whose existing code reads whole files with an explicit cap keep their cap value if ≥ these defaults (cap reconciliation recorded per site).

## D-007 · 2026-12-25 · Baseline premise corrected: 13 unbounded, not 60

- Subagent #1 audit + fixed scanner independently agree: 61 real construction sites in the 60 track files; 48 already pin `stackLimit` (64/128/256/16/32/1000/1024); only 13 lack a pin (BASELINE §9). The GOAL's "60 unbounded" derived from grepping `CharReaderBuilder` presence, not pin absence.
- Options: (a) treat all 60 files as migration targets regardless of existing pins; (b) concentrate code changes on the 13 unbounded sites + parseBounded consolidation of untrusted/semi-trusted sites whose builder option set parseBounded replicates exactly (`collectComments:false` only); keep — with written justification — sites whose `failIfExtra`/`rejectDupKeys`/`allowComments=false`/locale pins parseBounded cannot replicate (migrating would weaken or change rejection semantics, violating the equivalence mandate).
- **Taken: (b)**. All 60 files still get a trust adjudication + disposition row + gate-2 entry; existing pins are verified, never churned (AGENTS.md surgical-changes). Effects on gates: gate 1 zero remains `unbounded_sites=0` (unaffected); gate 3's per-migrated-site tests apply to the migrate set (36 + finalizations); gate 2 `open` rows = 0 unchanged.

## D-008 · 2026-12-25 · Non-migration justifications (keep set)

Sites already bounded are kept when `parseBounded` cannot replicate their builder options without changing parse results, or when the site is already parseBounded-equivalent (migration would be pure churn):
- `failIfExtra`/`rejectDupKeys` (session_journal:394, fault_scenario:556, grader_json:240, lab_completion_ledger:253, lab_draft_store:50, lab_session_state:235, verdict_stamp:115, python_script_operator:163): migration would silently accept duplicate keys / trailing junk that is currently a typed rejection — a rejection-path regression, and parseBounded offers no equivalent knobs.
- Structural keep (guidance_store:59, plugin_manifest:976): master already pins 128 + catch; their `allowComments=true` is jsoncpp's own default, and parseBounded accepts comment-bearing documents identically (comments are merely not collected — no `getComment` users exist in src). Migration would be pure churn and would add a new, unevidenced byte cap. (R3-F02: corrects this decision's earlier, empirically wrong "comments would become typed failures" rationale — verified against linked jsoncpp 1.9.8.)
- `locale` pin (verify_pack:132, verify_types:762 — resolved keep: allowComments=false + ClassicNumericLocale pin + stackLimit 128 + catch; the locale discipline is not replicable by parseBounded).
- Structural equivalences kept verbatim: `verify_adapters/bounded_io.cpp:99` (local bounded parser, upstream readFileBounded caps — the repo's model site), `workflow/ir2_registry_node_executor.cpp:41` (pin 1024 documented as matching Qt's parse depth ceiling), `workflow/workflow_checkpoint.cpp:49` (pin+catch+cap complete), `agent/harness/capability_*.cpp` local `readJsonFileBounded` helpers (kept — already pin-128 + double-cap + catch; migration would reword load-problem text consumed by existing tests), `cli_agent_ops_commands.cpp` token-file site (kept — already 1 MiB + pin-128 + catch on master).

## D-009 · 2026-12-25 · capability_mirror tightening 1000 → 128

- `preflight/capability_mirror.cpp:24` pins 1000 (== jsoncpp default ⇒ effectively unbounded) and ignores the `parseFromStream` return value. Migration to `parseBounded(..., 128, 4 MiB)` tightens depth rejection for documents nested 129–1000 (previously parsed, now typed failure). This is a deliberate rejection-path tightening per GOAL default (128), not a success-path change; recorded here and tested (deep-nest case).

## D-010 · 2026-12-25 · CMake preset name

- GOAL says "development preset `build-dev`"; `CMakePresets.json` has no such preset — the development preset is `linux-dev` (AGENTS.md §2 agrees). Configure ran `cmake --preset linux-dev` → exit 0. GOAL's name treated as a slip; recorded once here.

## D-011 · 2026-12-25 · Byte-cap table (rewritten after the D-017 audit: master's bound vs the branch's)

The first version of this table recorded the caps as "kept" from an audit row without comparing them with master's code. This version lists, per site, master's effective pre-parse bound (read from `git show origin/master:<file>`), the bound this branch enforces, and the provenance. "kept" = identical to master; "parity" = master had none, branch has none; "new" = master had none, branch adds one (with the evidence that no legal input is refused).

| Site | Master's bound | Branch bound | Provenance |
| --- | --- | --- | --- |
| cartography/solution_registry, style_spec | 512 KiB size check + capped read | 512 KiB | kept |
| spatial_tools/temporal_workspace_tools (ingest) | 8 MiB file-size check | 8 MiB | kept |
| app/teaching/lab_cockpit_dock | 16 MiB size check + capped read | 16 MiB | kept |
| app/workflow/pipeline_editor_dock | 16 MiB `kMaxPipelineFileBytes` | 16 MiB | kept |
| recipes/lab_document | 16 MiB read (`kMaxLabDocumentBytes`) | 16 MiB parse = the read gate | kept (the branch briefly carried a 1 MiB parse — D-017) |
| recipes/lab_source (registry) | 16 MiB `kMaxRegistryBytes` | 16 MiB | kept |
| recipes/provider_interfaces (sidecars) | 16 MiB `kMaxSidecarBytes` | 16 MiB | kept |
| recipes/scientific_recipe | 16 MiB read (`recipe_registry.cpp` `kMaxRecipeBytes`) | 16 MiB parse = the read gate | kept (briefly 1 MiB — D-017) |
| operators/runtime/python_script_operator | 64 KiB read cap | 64 KiB (builder kept) | kept |
| preflight/capability_mirror | 4 MiB `file_size` check | 4 MiB | kept |
| sdk/exprs/plugin_discovery | 1 MiB read loop | 1 MiB | kept |
| sdk/exprs/plugin_package | 1 MiB `file_size` | 1 MiB | kept |
| sdk/exprs/ipc_envelope (decode) | none — the framing layer enforces the negotiated cap on both sides | none | parity |
| runtime/worker/worker_protocol (frames) | none (line reader uncapped, R1-F05) | 32 MiB `kMaxFrameBytes` | new — D-017 rule 6 (briefly 1 MiB) |
| lab_pack | file paths 1 MiB (`loadFromFile`) / 16 MiB (teaching_admin); the bytes overload was uncapped | 16 MiB | new on the bytes overload only; ≥ both file paths |
| contracts/graph_assembly | none (unbounded slurp) | 4 MiB | new — committed data ≤ 456 KB |
| contracts/tool/contract_inventory_main | none | 4 MiB (contract-data lane) | new — the snapshot grows with the contract surface (briefly 1 MiB) |
| processing/framework/output_catalog (index) | none | 16 MiB | new — process-written, grows with the record count |
| lab/session_store | none (unbounded slurp) | 16 MiB pre-slurp check | new |
| sdk/exprs/plugin_snapshot (marker) | none (unbounded slurp) | 64 KiB pre-slurp check | new — flat `{pluginId, files, bytes}` document |
| help/help_content_store, terminology_provider | none (`readAll`) | 1 MiB read cap | new — committed corpora 100 KB / 86 KB |
| agentbench case / script / suite | none | 16 MiB | new — committed corpus ≤ 3 KiB/file (briefly 256 KiB) |
| agentbench trace | none (100000-step budget, no per-step size bound) | 256 MiB | new — sized so the byte cap cannot pre-empt the step budget (D-013, revised by D-017) |
| app/stac_client (selectCogHref) | none | 16 MiB | new — in-memory catalog item (briefly 8 MiB) |
| app/workbench/temporal_workbench_panel (descriptor) | none | 16 MiB | new — a stored descriptor scales with the collection |
| app/teaching/lab_operator_launch ×2 | none | 16 MiB | new — user-pasted / prefilled operator params |
| scientific_state/asset_state_json | none (passport CLI `readAll`) | 16 MiB | new — scales with the asset count (briefly 1 MiB) |
| scientific_state/model_sidecar | none (4096-entry class budget) | 4 MiB | new — above what the entry budget can produce |
| spatial_tools/vector_inspect_tool | none | 16 MiB per geometry | new — an over-cap geometry degrades to the documented raw-`geometryJson` fallback; the tool still succeeds |
| agent/copilot_tool_gate | none | 1 MiB | new — the dispatcher rejects the same bytes upstream; no production caller today |
| contracts/contract_descriptor (default value) | none | 256 KiB | new — schema-small |
| cli/cli_agent_ops_commands (parseRefs) | none | 256 KiB | new — argv-bounded (128 KiB per argument on Linux, 32 767 chars on Windows) |
| geospatial/metadata/canonical_metadata | none | 1 MiB | new — no production caller |
| agent/autonomy/autonomy_policy | none | 1 MiB | new — committed policies are KB-scale; no production caller |

## D-012 · 2026-12-25 · python_script_operator verified by source contract, not behavioral test

- `readStatistics` lives in an anonymous namespace inside `sicnu::operators::python`; its caller chain runs `PythonScriptOperator::run`, which requires a full managed-Python environment probe (`PythonEnvironmentManager::probe`) — not available in linux-dev test binaries (`SICNU_EMBED_PYTHON=OFF`, CMakeCache :850). Compiling the .cpp into a test TU would duplicate the static `REGISTER_RS_OPERATOR` registration and crash at static init.
- Options: (a) move readStatistics out of the anonymous namespace for testability; (b) verify structurally.
- **Taken: (b)** — the site's disposition is stackLimit-pinned (+catch), not parseBounded-migrated, so gate 3's two behavioral cases do not apply to it; coverage is (i) the scanner (pin countable, gate 1) and (ii) a source-contract test (`tests/test_operators_jsonio_sites.cpp`, the repo's existing `sicnu_add_source_contract_test` lane) asserting the pin and the catch ordering inside `readStatistics`. Moving a function out of an anonymous namespace purely for tests was rejected as surface growth without behavioral need (AGENTS.md YAGNI).


## D-013 · 2026-12-25 · trace.cpp byte cap 64 MiB (not the 256 KiB default)

- The existing test "trace parser enforces the step-count budget (#1932)" builds a 100001-step trace (~tens of MB serialized) and requires the typed `agentbench.trace_invalid` budget refusal — a legitimate-shaped document. The R4 256 KiB default cap re-classed it as `trace_malformed` before the budget check (failure caught by the R4 regression run, per Autonomy default #2).
- **Taken: 64 MiB cap for `parseTrace`**, sized to admit any document within the parser's own 100000-entry step budget (trace.cpp:316). Depth pin 128 unchanged. The other three agentbench sites keep 256 KiB (corpus ≤3 KiB/file; suite/case/script docs have no equivalent large-budget envelope).
## D-014 · 2026-12-25 · Behavioral seams unreachable for 3 migrated sites → source-contract coverage

- `temporal_workbench_panel.cpp` parseDescriptor, `pipeline_editor_dock.cpp` pipeline load, and `plugin_package.cpp` verifyManifestTrust are file-local behind dialog-driven GUI flows (QFileDialog modal — blocks offscreen tests) or the install transaction; constructing the docks requires the full app shell.
- Options: (a) heavyweight GUI harness driving the dialogs; (b) flip to keep (they already have pin+catch+cap); (c) migrate + source-contract test pinning the structural migration (parseBounded present, unpinned builder absent in the site window).
- **Taken: (c)** — the mission requires migration for these untrusted/semi-trusted sites; the source-contract lane (the repo's own `sicnu_add_source_contract_test` pattern) guards the property that the depth pin + byte cap + in-band exception handling remain. Behavioral deep-rejection coverage for these three sites is delegated to the helper's own tests (`test_jsonio.cpp` parseBounded cases) plus the shared depth semantics exercised at every reachable seam.

## D-015 · 2026-12-25 · `readFileBounded` drops Windows UTF-8 path resolution → restore at the call sites (R2-F02)

- Finding: `jsonio::readFileBounded` opens `std::ifstream input( path )` on a narrow `std::string`. On Windows that is an ANSI-code-page open, so a non-ASCII profile path fails, whereas master's `session_store.cpp` / `plugin_snapshot.cpp` opened through `sicnu::portable::pathFromUtf8` (UTF-16 on Windows). The migration had silently regressed both.
- Options: (a) add an `std::filesystem::path` overload to `readFileBounded`; (b) open at the call site via `pathFromUtf8` with `ios::ate`, check the size against the cap, then slurp; (c) revert the sites to their master readers and keep only the parse migration.
- **Taken: (b)**. (a) edits `src/agent/harness/jsonio.h`, which belongs to PR #2870 and is outside this track's write scope (D-004). (c) gives up the bounded read. (b) keeps master's path semantics, bounds the slurp by construction (size checked before any read proportional to the file), and yields a typed oversize refusal. The other three `readFileBounded` sites (graph_assembly, contract_inventory_main, output_catalog) were narrow opens on master already — no regression, left as migrated.
- Follow-up for the #2870 owner: an `fs::path`-taking `readFileBounded` would remove the call-side ceremony; not requested here (out of scope).
- Rejection-path tightening (adversarial round 2, R2b-F02): after `seekg(0)` both sites now require a good stream. A path whose stream cannot report its size or rewind (a FIFO/socket with a held writer) made `tellg()` return −1 — the cap check passed vacuously and the slurp ran unbounded, exactly as on master; such a path is now a typed refusal (`cannot read file` / `snapshot marker is unreadable: cannot rewind`). Success paths are unaffected: session documents and markers are regular files written by this process. **Not behaviorally tested** — the only reachable setup is a platform-specific held-writer FIFO, and a writer-less FIFO blocks in `open()` on every version including master (pre-existing, unchanged). The guard is a one-condition stream-state check exercised on its good-branch by every existing round-trip case.

## D-016 · 2026-12-25 · Scanner hardening + oversize coverage after adversarial review (R2-F03, R2-F04, R2-F06)

- Pin detection tightened from "the word `stackLimit` appears in the site window" to "a `["stackLimit"]` subscript appears" — a bare identifier no longer false-bounds a site. `STALE-EXCLUDED` is printed for an `OPEN_PR_OWNED` entry whose file is gone or builder-free (exit code unchanged). Line-split tokens, aliases and raw strings stay documented limits: the scanner is a regex audit by design, and the repo never splits the token.
- Byte caps had behavioral coverage at only one site family (help ×2). Added both-sides oversize cases (just-under decodes, over-cap refuses) for IPC envelopes, worker frames, the snapshot marker and lab session documents — the same "shallow and byte-legal, the size is the offense" shape as the help cases — plus non-ASCII path round trips for the two D-015 sites.
- A PR *merging* while its file stays unbounded is not statically detectable by the scanner; the control is procedural (the post-merge recheck list in `docs/development/json-io-boundaries.md`, remove the entry as each PR lands).
- Adversarial round 2 follow-ups: a no-op `REQUIRE_NOTHROW` on a const getter removed from the SidecarOperatorCatalog case (the constructors are the throw boundary); temp-dir hygiene (`remove_all` before create) aligned across all new cases.

## D-017 · 2026-12-25 · A migrated byte cap is never stricter than the evidence allows

- Trigger: the supplementary consumer regression (502 tests outside the GOAL's gate-4 family that directly consume the changed code — not required, run because shared libraries changed) found `platform_tier_test_plugin_host_process` failing on this branch and passing on master's code. `decodeEnvelopePayload`'s new 1 MiB cap refused the ~1 MiB plugin response that `test_plugin_host_process` "protocol 1.2 directional caps" sends under a negotiated 4 MiB quota (`E6002 … JSON exceeds the 1048576-byte bound`).
- Root cause, systematic: the baseline audit's disposition rows said "keep 128, keep 1 MiB" and nobody compared them with master's code. Master had `stackLimit 128` + catch and **no** byte cap there. Reviewer #2 then audited every migrated site against `git show origin/master`: 39 sites — 12 identical to master, 26 stricter, 0 looser; 3 of the stricter ones refused inputs master demonstrably admitted (the envelope above; `lab_document.cpp` with a 1 MiB parse behind master's 16 MiB read gate `kMaxLabDocumentBytes`; `scientific_recipe.cpp` with a 1 MiB parse behind `recipe_registry`'s 16 MiB read gate `kMaxRecipeBytes` — a document admitted by the read gate and refused by the parse on the same branch).
- Rules adopted (in precedence order):
  1. An input the framing layer already admits against a negotiated cap carries **no** decoder byte cap — the negotiated cap is the bound, and a decoder cap below it refuses legal traffic.
  2. Where master enforced a cap, the branch keeps master's value exactly.
  3. Where master had no cap and the input is platform- or schema-bounded (argv strings; a parameter default value; a flat completion marker; UI-prefilled operator params ≤ 13 KB), a small cap sits above that bound and refuses nothing legal.
  4. Where master had no cap and the document scales with user data (stored collection descriptors, asset-state passports, inventory snapshots, user-pasted operator params, STAC items), the cap is the parameter-grade class — 16 MiB, 4 MiB inside the contract-data lane — never 256 KiB / 1 MiB: no measurement bounds those documents, and a too-small cap is a silent data-loading failure.
  5. Budgeted documents are sized so the byte cap cannot pre-empt the budget: `agentbench` traces 256 MiB (100000 steps, no per-step size bound — at ~670 B/step a budget-scale trace already crosses 64 MiB), the classifier sidecar 4 MiB (4096 class entries).
  6. A wire input with no framing bound of its own takes the repo's frame hard ceiling as its decoder cap: worker protocol frames 32 MiB (`kMaxFrameBytes` = `IpcFrameLimits::maxFrameBytes`).
- Caps changed: ipc_envelope none (was 1 MiB) · worker_protocol 32 MiB (1 MiB) · lab_document = `kMaxLabDocumentBytes` (1 MiB) · scientific_recipe 16 MiB (1 MiB) · asset_state_json 16 MiB (1 MiB) · temporal_workbench_panel 16 MiB (256 KiB) · lab_operator_launch ×2 16 MiB (256 KiB) · stac_client 16 MiB (8 MiB) · contract_inventory_main 4 MiB (1 MiB) · model_sidecar 4 MiB (1 MiB) · agentbench case/script/suite 16 MiB (256 KiB) · agentbench trace 256 MiB (64 MiB). D-013's "64 MiB" is superseded by rule 5.
- Kept, justified-stricter (reviewer P3): see the "new" rows of D-011.
- Regression locks added (each sends a document well above the cap the earlier revision carried): flood-size envelope decodes (1 MiB and the 4 MiB quota shape) · worker frame both sides of 32 MiB · lab document 2 MiB · recipe 2 MiB · asset state > 1 MiB · operator params and prefill 1 MiB · STAC item > 8 MiB.
- Process lesson (binding for later tracks): every "kept" claim in a disposition table is checked against master's code, never inherited from an audit row; and the required family regex is not sufficient evidence of no regression when shared libraries change — the consumer regression outside it is what surfaced this.
