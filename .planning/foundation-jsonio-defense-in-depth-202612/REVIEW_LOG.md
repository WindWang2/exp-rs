# REVIEW_LOG — foundation-jsonio-defense-in-depth-202612

Three independent reviews required (subagent #2 adversarial ×2 rounds, subagent #3 standards/spec). Findings table format:

| ID | Reviewer | Severity (P0–P3) | Finding | Status (open/fixed/justified) |
| --- | --- | --- | --- | --- |

Gate 7 check: `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0.

## Review 1 — subagent #1 baseline audit (Phase 0, completed 2026-12-25)

Scope: independent recount of CharReaderBuilder sites across the 60 track files, per-site shape/error-handling/input-source/trust classification, parseBounded exemplar collection, deprecated `Json::Reader` census.

### Findings

| ID | Severity | Finding | Status |
| --- | --- | --- | --- |
| R1-F01 | P1 (planning) | GOAL premise falsified: "60 个未设栈深上限的站点" is wrong. Of 61 real construction sites in the 60 files, only **13 lack `stackLimit`**; 48 already pin it (64/128/256/16/32/1000/1024), most also have catch + byte caps. The GOAL-derived count came from grepping `CharReaderBuilder`, not from checking pin absence. Confirmed independently by the (fixed) scanner: `unbounded_sites=13`. | fixed — baseline re-scoped (BASELINE §4/§9, DECISIONS D-007); gate 1 counts unbounded sites, not files |
| R1-F02 | P1 (code, in-scope) | `src/operators/runtime/python_script_operator.cpp:163` (`readStatistics`): UNTRUSTED input (result file written by external Python process), has a 64 KiB byte cap but NO stackLimit and NO catch — `Json::Exception` past the (absent) depth limit can escape the operator boundary despite a typed `RSOperatorError` path existing. Highest-priority fix in track scope. | fixed in migration rounds (pin 128 + catch → typed error, strictness options preserved) |
| R1-F03 | P2 (code, in-scope) | `src/preflight/capability_mirror.cpp:24`: pins `stackLimit=1000` (== jsoncpp default ⇒ no effective tightening) and does not check the `parseFromStream` return value. | fixed in migration rounds (parseBounded 128 + checked return) |
| R1-F04 | P2 (code, in-scope) | 7 SEMI_TRUSTED sites with no pin AND no catch — a jsoncpp throw past any depth escapes the function: `solution_registry.cpp:71`, `style_spec.cpp:75`, `contract_descriptor.cpp:104`, `graph_assembly.cpp:43`, `contract_inventory_main.cpp:64`, `canonical_metadata.cpp:478`, `output_catalog.cpp:361` (the last violates its own "must answer stale, never throw" contract comment). | fixed in migration rounds (parseBounded) |
| R1-F05 | P2 (code, out of scope) | `src/runtime/worker/worker_protocol.h:165` parses peer-controlled frames per line, but the line reader upstream (`worker_process_io.h`) has no explicit line-length cap. worker_process_io.h does not contain CharReaderBuilder → outside this track's Write scope. | open — recorded OUT_OF_SCOPE (EVIDENCE) + PR_BODY note |
| R1-F06 | P3 (info) | Unbounded file slurps feeding parse sites in track scope: `session_store.cpp:101`, `graph_assembly.cpp:29-36`, `help_content_store.cpp:324` (readAll), `terminology_provider.cpp:218` (readAll), `plugin_snapshot.cpp:488-490` (rdbuf), `lab_source.cpp:159`. Each gets a bounded read where its site is migrated. | fixed alongside migrations |
| R1-F07 | P3 (info) | Deprecated `Json::Reader`: 0 uses in the 60 track files; 3 uses exist in `src/processing/framework/run_record_store.cpp` (owned by open PR #2863). | recorded OUT_OF_SCOPE |
| R1-F08 | P2 (tooling, main-agent) | Scanner v1 masked string-literal bodies entirely, hiding the `builder["stackLimit"]` subscript token ⇒ every pinned site judged unbounded (baseline misreported as 61; would have blocked gate 1 forever and miscounted PR-owned sites as 41). Found by synthetic-file self-test; fixed by blanking only `/` inside literals. Repo verified clean of literal-embedded target tokens before the change. | fixed (scripts/dev/scan_json_reader_sites.py + self-test evidence in EVIDENCE) |
| R1-F10 | P2 (tooling, main-agent) | The R4 copilot-gate deep case carried a vexing parse: `Json::Value arguments( Json::Value( bomb ) )` declares a function; the function-pointer→bool conversion then feeds the gate `Json::Value(true)` instead of the blob, so the case was not exercising the intended path (it passed vacuously in R4–R6 and failed visibly after the R7 rebuild). Fixed with braced init. | fixed (test-side; production code unaffected) |
| R1-F09 | P3 (info) | `model_sidecar.h:11` is a comment-only mention (repo-convention doc block) — not a parse site; scanner strips comments so it never counts. | no change needed |

### Audit disposition table (adopted by main agent; trust levels adjudicated per GOAL Autonomy default #1)

| # | Site | Trust | Disposition |
| --- | --- | --- | --- |
| 1 | autonomy_policy.cpp:197 | SEMI | migrate-parseBounded (keep stackLimit 64) |
| 2 | cartography/solution_registry.cpp:71 | SEMI | migrate-parseBounded (128, keep 512 KiB cap) |
| 3 | cartography/style_spec.cpp:75 | SEMI | migrate-parseBounded (128, keep 512 KiB cap) |
| 4 | copilot_tool_gate.h:200 | UNTRUSTED | migrate-parseBounded (keep 64, 1 MiB — aligns dispatcher cap) |
| 5 | harness/capability_catalog.cpp:434 | SEMI | keep (local readJsonFileBounded already pin-128 + 4 MiB double-cap + catch = parseBounded-equivalent; migration would reword load-problem text consumed by existing tests) |
| 6 | harness/capability_knowledge.cpp:105 | SEMI | keep (same readJsonFileBounded helper shape as #5) |
| 7 | harness/capability_relations.cpp:117 | SEMI | keep (same readJsonFileBounded helper shape as #5) |
| 8 | spatial_tools/explain_step_tool.cpp:386 | TRUSTED | stackLimit-pinned (add 128) |
| 9 | spatial_tools/mission_tools.cpp:41 | TRUSTED | stackLimit-pinned (add 128) |
| 10 | spatial_tools/temporal_workspace_tools.cpp:602 | UNTRUSTED | migrate-parseBounded (keep 64, keep 8 MiB) |
| 11 | spatial_tools/vector_inspect_tool.cpp:208 | SEMI | migrate-parseBounded (128, 16 MiB — large legitimate geometries) |
| 12 | agent_loop/session_journal.cpp:394 | SEMI/UNTRUSTED | keep (failIfExtra+rejectDupKeys stronger than parseBounded; 64 MiB cap) |
| 13 | agentbench/case_schema.cpp:298 | SEMI | migrate-parseBounded (128, 256 KiB default — corpus ≤3 KiB/file) |
| 14 | agentbench/fake_agent.cpp:71 | SEMI | migrate-parseBounded (128, 256 KiB) |
| 15 | agentbench/suite.cpp:76 | SEMI | migrate-parseBounded (128, 256 KiB) |
| 16 | agentbench/trace.cpp:235 | SEMI | migrate-parseBounded (128, 64 MiB — D-013 flip: the parser's own 100000-step budget admits tens-of-MB docs; a 256 KiB cap re-classes budget-scale traces as malformed before the typed budget check) |
| 17 | app/main_window_workbench.cpp:749 | TRUSTED | stackLimit-pinned (add 128) |
| 18 | app/stac_client.cpp:167 | UNTRUSTED | migrate-parseBounded (keep 64, 8 MiB — aligns STAC result cap) |
| 19 | app/teaching/lab_cockpit_dock.cpp:353 | SEMI | migrate-parseBounded (keep 256, keep 16 MiB) — options check resolved (parseBounded-replicable) |
| 20 | app/teaching/lab_operator_launch.cpp:22 | UNTRUSTED | migrate-parseBounded (keep 256, 256 KiB) |
| 21 | app/teaching/lab_operator_launch.cpp:146 | UNTRUSTED | migrate-parseBounded (keep 256, 256 KiB) |
| 22 | app/workbench/temporal_workbench_panel.cpp:45 | SEMI | migrate-parseBounded (keep 64, 256 KiB) |
| 23 | app/workflow/pipeline_editor_dock.cpp:266 | UNTRUSTED | migrate-parseBounded (keep 256, keep 16 MiB) — options check resolved (parseBounded-replicable) |
| 24 | cli/cli_agent_ops_commands.cpp:48 | UNTRUSTED | migrate-parseBounded (128, 256 KiB) |
| 25 | cli/cli_agent_ops_commands.cpp:85 | SEMI/UNTRUSTED | keep (resolved: already fully bounded on master — 1 MiB read cap + collectComments=false + stackLimit 128 + catch; migration would be pure churn. The parseRefs site at :48 was migrated) |
| 26 | contracts/contract_descriptor.cpp:104 | SEMI | migrate-parseBounded (128, 256 KiB) |
| 27 | contracts/graph_assembly.cpp:43 | SEMI | migrate-parseBounded (128, 4 MiB — largest repo data file 456 KB) + bounded read |
| 28 | contracts/tool/contract_inventory_main.cpp:64 | SEMI | migrate-parseBounded (128, 1 MiB — snapshots) |
| 29 | explain/adapters/workflow_projection.cpp:32 | TRUSTED | stackLimit-pinned (add 128) |
| 30 | explain/guidance_store.cpp:59 | SEMI | keep (already pin-128 + catch on master; `allowComments=true` is jsoncpp's own default, so parseBounded is equivalent and migration is churn — rationale corrected per R3-F02) |
| 31 | faultlab/fault_scenario.cpp:556 | UNTRUSTED | keep (failIfExtra+noComments, 4 MiB) |
| 32 | geospatial/metadata/canonical_metadata.cpp:478 | SEMI | migrate-parseBounded (128, 1 MiB — metadata sidecars) |
| 33 | grader/grader_json.cpp:240 | UNTRUSTED | keep (failIfExtra+noComments strictness; input is Qt-reserialized bytes) |
| 34 | help/help_content_store.cpp:326 | SEMI | keep-builder (failIfExtra+rejectDupKeys not replicable; pin 64 stays) + add 1 MiB read cap (readAll unbounded; largest 100 KB) |
| 35 | help/terminology_provider.cpp:84 | SEMI | keep-builder (failIfExtra+rejectDupKeys) + add 1 MiB read cap |
| 36 | lab/session_store.cpp:87 | SEMI | migrate-parseBounded (keep 64, 16 MiB) + bounded read (slurp unbounded) |
| 37 | lab_pack/lab_pack.cpp:243 | UNTRUSTED | migrate-parseBounded (keep 128, 16 MiB explicit) |
| 38 | operators/runtime/python_script_operator.cpp:163 | UNTRUSTED | stackLimit-pinned + catch added (keep rejectDupKeys/failIfExtra/noComments + 64 KiB) |
| 39 | preflight/capability_mirror.cpp:24 | SEMI | migrate-parseBounded (tighten 1000→128, keep 4 MiB) + check return |
| 40 | processing/framework/output_catalog.cpp:361 | SEMI | migrate-parseBounded (128, 16 MiB index) — restores "never throw" contract |
| 41 | recipes/lab_document.cpp:338 | UNTRUSTED | migrate-parseBounded (keep 256, 1 MiB) |
| 42 | recipes/lab_source.cpp:163 | SEMI | migrate-parseBounded (keep 256, 1 MiB) + bounded read |
| 43 | recipes/provider_interfaces.cpp:109 | SEMI | migrate-parseBounded (keep 256, keep 16 MiB) — options check resolved (parseBounded-replicable) |
| 44 | recipes/scientific_recipe.cpp:40 | SEMI | migrate-parseBounded (keep 256, 1 MiB) |
| 45 | runtime/worker/worker_protocol.h:165 | UNTRUSTED | migrate-parseBounded (128, 1 MiB) — line-cap gap recorded out of scope |
| 46 | scientific_state/asset_state_json.cpp:1067 | UNTRUSTED | migrate-parseBounded (128, 1 MiB) |
| 47 | scientific_state/model_sidecar.cpp:49 | SEMI | migrate-parseBounded (128, 1 MiB) |
| 48 | scientific_state/model_sidecar.h:11 | — | no-change (comment-only) |
| 49 | sdk/exprs/ipc_envelope.cpp:292 | UNTRUSTED | migrate-parseBounded (keep 128, 1 MiB) |
| 50 | sdk/exprs/plugin_discovery.cpp:141 | UNTRUSTED | migrate-parseBounded (keep 128, keep 1 MiB) |
| 51 | sdk/exprs/plugin_manifest.cpp:976 | UNTRUSTED | keep (already pin-128 + catch on master; `allowComments=true` is jsoncpp's own default, so parseBounded is equivalent — rationale corrected per R3-F02) |
| 52 | sdk/exprs/plugin_package.cpp:527 | SEMI/UNTRUSTED | migrate-parseBounded (keep 16, keep 1 MiB) |
| 53 | sdk/exprs/plugin_snapshot.cpp:482 | SEMI | migrate-parseBounded (keep 32, 64 KiB) + bounded read (rdbuf unbounded) |
| 54 | teaching/lab_completion_ledger.cpp:253 | SEMI | keep (failIfExtra, 32 MiB sidecar cap) |
| 55 | teaching/lab_draft_store.cpp:50 | SEMI | keep (failIfExtra, caller cap) |
| 56 | teaching/lab_session_state.cpp:235 | SEMI | keep (failIfExtra) |
| 57 | teaching/verdict_stamp.cpp:115 | SEMI/UNTRUSTED | keep (failIfExtra) |
| 58 | verify/verify_pack.cpp:132 | SEMI/UNTRUSTED | keep (resolved locale check: allowComments=false + ClassicNumericLocale pin + stackLimit 128 + catch — the locale discipline is not replicable by parseBounded; already bounded on master) |
| 59 | verify/verify_types.cpp:762 | SEMI/UNTRUSTED | keep (same resolved locale check as #58) |
| 60 | verify_adapters/bounded_io.cpp:99 | SEMI | keep (exemplar local bounded parser; upstream readFileBounded caps) |
| 61 | workflow/ir2_registry_node_executor.cpp:41 | TRUSTED | keep (1024 justified: matches Qt parse depth ceiling; catch + fail-closed) |
| 62 | workflow/workflow_checkpoint.cpp:49 | UNTRUSTED | keep (pin 128 + catch + kMaxCheckpointDocumentBytes cap — fully defended) |

Counts (final, file-level, cross-checked against `git diff origin/master`): migrated-parseBounded 35 · stackLimit-pinned 4 · pin+catch 1 · keep+read-cap 2 · keep 17 · no-change 1 (comment-only) = 60 files.
Options-check flips recorded: help×2 → keep-builder+read-cap (failIfExtra/rejectDupKeys not replicable), capability×3 → keep (local readJsonFileBounded already parseBounded-equivalent), verify×2 (#58/#59) → keep (ClassicNumericLocale pin + allowComments=false not replicable), cli token-file site (#25) → keep (already pin+catch+1 MiB on master), agentbench trace cap 256 KiB → 64 MiB (D-013).

## Review 2 — subagent #2 adversarial (migrations), round 1 · 2026-12-25 · 625 s · 64 tool calls

Scope: all 42 changed src files diffed line-by-line against `origin/master`; every builder option set compared old vs `parseBounded`; byte caps checked against committed artifacts (largest `data/**` JSON = 456 KB, max nesting depth = 11, agentbench corpus ≤ 1.6 KB); all 16 new test TUs; scanner in both modes; `jsonio.h` call-site arg types/lifetimes.

| ID | Reviewer | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| R2-F01 | subagent #2 | P1 | `tests/test_recipes_jsonio_sites.cpp:133` did not compile — `SidecarOperatorCatalog catalog;` default-constructs a class with only explicit ctors (`provider_interfaces.h:51,55`). The `test_recipes_jsonio_sites` target failed on a fresh build, and the 2 R6 SidecarOperatorCatalog cases had never been compiled or run (binary mtime 02:41 < source mtime 02:48); EVIDENCE promised an R8 row that did not exist. Surfaced independently by the full build (`FAILED: test_recipes_jsonio_sites.cpp.o`). | fixed — stray declaration deleted (the case only needed `bombCatalog(dir)`); full rebuild + gate-3 rerun recorded in EVIDENCE R8/R10 |
| R2-F02 | subagent #2 | P1 | Windows UTF-8 path regression: on master `src/lab/session_store.cpp` and `src/sdk/exprs/plugin_snapshot.cpp` resolved their file path through `sicnu::portable::pathFromUtf8`; the migration routed both through `jsonio::readFileBounded`, which constructs `std::ifstream` on the narrow `std::string` path — a non-ASCII profile path (`C:\Users\王\…`) would fail every lab-session load and every snapshot verification on Windows. `jsonio.h` belongs to PR #2870 and is not modifiable here. Main-agent cross-check: `git diff origin/master -- src` removed exactly two UTF-8-aware file reads (these two); the other three `readFileBounded` sites were narrow on master already. | fixed at both call sites (D-015): `pathFromUtf8` + `ios::ate` size pre-check (16 MiB / 64 KiB) + bounded slurp → `parseBounded`, typed oversize refusals; 4 new cases (oversize ×2, non-ASCII root/dir ×2 — load-bearing on Windows) |
| R2-F03 | subagent #2 | P2 | Vacuous assertion: the SidecarOperatorCatalog bomb case checked `operatorIds().empty()`, which also holds when an array-of-arrays bomb parses (`collectDocIds` reads only top-level `id`). | fixed — mixed dir (committed sidecar + bomb) must still collect ids; bomb-only dir stays empty; both under `REQUIRE_NOTHROW` |
| R2-F04 | subagent #2 | P3 | New 1 MiB caps on `ipc_envelope` decode and `worker_protocol` frames sit below the transports' negotiated `maxFrameBytes` (32 MiB) and a decode failure is channel-fatal; no test exercised any new byte cap except help ×2. | fixed — protocol-facing cap paragraph in `docs/development/json-io-boundaries.md` + 7 D-011 rows; both-sides oversize cases added for envelope, frame, snapshot marker, session document |
| R2-F05 | subagent #2 | P3 | `pipeline_editor_dock.cpp` refusal message lost `tr("Refused to parse %1: %2")` and the file path vs master. | fixed — restored (same defect as R3-F04) |
| R2-F06 | subagent #2 | P3 | Scanner blind spots: (a) `OPEN_PR_OWNED` entries never go stale; (b) line-based token, aliases invisible; (c) any bare `stackLimit` token bounds a site; (d) raw strings unmasked. | (c) fixed — a pin must be a `["stackLimit"]` subscript; real-tree output byte-identical before/after, synthetic self-test extended (EVIDENCE). (a) partially fixed — `STALE-EXCLUDED` line when an entry's file is gone or builder-free; a PR merging while its file stays unbounded is not statically detectable, residual covered by the doc's post-merge recheck list (justified). (b)(d) documented as known limits in the docstring (justified: a regex audit by design) |
| R2-F07 | subagent #2 | P3 | Info: on 11 default-constructed sites `collectComments` flips true→false; value-equivalent (no `getComment` users in src). | no action — recorded: the equivalence claim is value-equivalence |
| R2-F08 | subagent #2 | P3 | Info: copilot gate 1 MiB cap vs master's uncapped decode — a refusal either way, only the error path differs. | no action |

Explicit non-findings (reviewer-verified): no success-path option dropped at any migrated site; every cap ≥ its largest committed consumer; no depth false positive (max committed depth 11 vs pins 64–256); `parseBounded` arg order/defaults/lifetimes correct at all 24 call sites; no new unchecked parse returns.

## Review 3 — subagent #3 standards/spec · 2026-12-25 · 565 s · 53 tool calls

Scope: AGENTS.md §1/§3 compliance, GOAL write scope, autonomy-default adherence, per-gate audit, doc placement.

| ID | Reviewer | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| R3-F01 | subagent #3 | P1 | Evidence claim ahead of the tree: EVIDENCE said "65 registered cases … verified in the R8 row below" with no R8 row present; `ctest -N` registered 63; PR_BODY stated 65. Same root cause as R2-F01. | fixed — compile error removed, full rebuild done, gate-3 rerun with real counts recorded in EVIDENCE R8/R10; PR_BODY count taken from that run |
| R3-F02 | subagent #3 | P2 | D-008's allowComments keep-rationale was empirically false (jsoncpp 1.9.8 defaults `allowComments=true`; a `collectComments=false`-only builder parses comment-bearing documents). Carried in DECISIONS D-008, REVIEW_LOG #30/#51, PR_BODY rows 28/49; the dispositions themselves were harmless. | fixed — rationale rewritten as a structural keep (already pin+catch; migration = churn + a new unevidenced cap) in all four places |
| R3-F03 | subagent #3 | P3 | PR_BODY row 12 path typo (`src/agent/agent_loop/…` → `src/agent_loop/…`). | fixed |
| R3-F04 | subagent #3 | P3 | `pipeline_editor_dock.cpp` diagnostic regression (lost `tr()` wrapper and file path). | fixed |
| R3-F05 | subagent #3 | P3 | D-011 lacked rows for several new non-default caps (autonomy, copilot gate, inventory snapshots, IPC envelopes, worker frames, session documents). | fixed — 7 rows added |
| R3-F06 | subagent #3 | P3 | PR_BODY asserted three reviews with P0/P1=0 while Reviews 2/3 had not landed yet. | fixed — Reviews 2/3 landed (this section); the statement holds at PR creation |
| R3-F07 | subagent #3 | P3 | EVIDENCE had no consolidated gate-4 family run; the literal regex can never be 100% green on this host (master-inherited `*_NOT_BUILT` placeholders + the annotated pre-existing failure). | fixed — consolidated run recorded in EVIDENCE R8 with the placeholder population annotated |

Reviewer-verified clean: write scope (42 src files all inside the 60-file set, `jsonio.h` untouched, `tests/CMakeLists.txt` append-only 0 deletions / 75 additions), build discipline (only `.build/linux-dev`), surgical changes (no unrelated churn across all 42 hunks), YAGNI (no new abstractions; `jsonio_depth.h` declined), doc placement (`docs/development/` convention; 33-file list ≡ BASELINE §3 ≡ scanner set; 60 rows ≡ 35+4+1+2+17+1).

## Review 2 — subagent #2 adversarial, round 2 (fix re-review) · 2026-12-25 · 243 s · 19 tool calls

Scope: the fix diff (working tree vs `578671e2c8`) — static analysis plus scanner runs only (a build was in progress). Reviewer re-verified: scanner output byte-identical in both modes and no real pin shape missed by `PIN_RE` (the only non-subscript `stackLimit` tokens in `src` are two comments and `jsonio.h`'s parameter default); error-text consumers; includes; size arithmetic of all six new cases against `parseBounded`'s `>` (exactly-at-cap accepted); the D-015 claim about the other three `readFileBounded` sites; gate-7 regex → 0.

| ID | Reviewer | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| R2b-F01 | subagent #2 | P2 | Evidence claim still ahead of the tree: R2-F01/R3-F01 statuses cite EVIDENCE R8/R10 rows that did not exist yet; source carries 71 `TEST_CASE`s vs the last recorded run of 65; no recorded run covered the fix tree. | fixed — R8/R10 rows recorded from the post-fix build and runs (EVIDENCE round table + gate table) |
| R2b-F02 | subagent #2 | P3 | "Bounded by construction" overclaimed: on an unseekable path `tellg()` returns −1, the cap check passes vacuously and the slurp ran unbounded (parity with master, but the comment and D-015 claimed more). | fixed — post-`seekg` stream-state guard at both sites turns a non-seekable path into a typed refusal; comments and D-015 corrected (tightening recorded, test exemption justified there) |
| R2b-F03 | subagent #2 | P3 | No-op `REQUIRE_NOTHROW` on a `const&` getter in the reworked SidecarOperatorCatalog case. | fixed — removed; the constructors are documented as the throw boundary |
| R2b-F04 | subagent #2 | P3 | New sdk/recipes cases created temp dirs without a prior `remove_all` (inconsistent with the lab helper; /tmp litter). | fixed — `remove_all` then create in every new case |

Per-finding verification (reviewer's words): R2-F01 fixed · R2-F02 fixed · R2-F03 fixed · R2-F04 fixed · R2-F05 / R3-F04 fixed · R2-F06 fixed where statically possible (residual declared procedural, D-016). Re-rating: none.

## Review 4 — byte-cap equivalence audit (subagent #2, third pass) · 2026-12-25 · 305 s · 25 tool calls

Trigger: the supplementary consumer regression run by the main agent (502 tests outside the GOAL's gate-4 family that directly consume the changed code) — `platform_tier_test_plugin_host_process` failed on the branch and passed on master's code. Reviewer #2 then audited every migrated site's byte bound against `git show origin/master`: 39 sites — 12 identical to master, 26 stricter, 0 looser. Rules adopted and per-site table: DECISIONS D-017 and D-011.

| ID | Reviewer | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| R4-F01 | main agent (reproduction) + subagent #2 (BC-1) | P1 | `src/sdk/exprs/ipc_envelope.cpp` `decodeEnvelopePayload`: branch 1 MiB, master none. It refused the ~1 MiB plugin response of `test_plugin_host_process` "protocol 1.2 directional caps" under a negotiated 4 MiB quota (`E6002 … JSON exceeds the 1048576-byte bound`). Confirmed regression introduced by this track. | fixed — the decoder carries no byte cap; the framing layer's negotiated cap is the bound. Regression locks: 1 MiB flood shape and the 4 MiB quota shape decode |
| R4-F02 | subagent #2 (BC-2) | P1 | `src/recipes/lab_document.cpp`: branch parse 1 MiB behind master's 16 MiB read gate `kMaxLabDocumentBytes` — every 1–16 MiB lab document master admitted was refused "invalid JSON". | fixed — parse cap = `kMaxLabDocumentBytes`; 2 MiB document case |
| R4-F03 | subagent #2 (BC-3) | P1 | `src/recipes/scientific_recipe.cpp`: branch parse 1 MiB behind `recipe_registry`'s 16 MiB read gate — the read gate and the parse gate contradicted each other on the branch itself. | fixed — 16 MiB; 2 MiB document case |
| R4-F04 | subagent #2 (BC-4) | P2 | `runtime/worker/worker_protocol.h` frames: branch 1 MiB, master none, upstream reader uncapped — a run request with large free-form params or a large result frame would fail the job. | fixed — 32 MiB `kMaxFrameBytes` (the repo's frame hard ceiling, D-017 rule 6); both-sides case |
| R4-F05 | subagent #2 (BC-5) | P2 | `app/stac_client.cpp` `selectCogHref`: branch 8 MiB, master none; the "aligns temporal_workspace_tools" rationale cited a different site's bytes. | fixed — 16 MiB parameter-grade with the real rationale; > 8 MiB item case |
| R4-F06 | subagent #2 (BC-6) | P2 | `app/teaching/lab_operator_launch.cpp` ×2: branch 256 KiB, master none — user-pasted operator params. | fixed — 16 MiB; 1 MiB params and prefill cases |
| R4-F07 | subagent #2 (BC-7) | P2 | `app/workbench/temporal_workbench_panel.cpp`: branch 256 KiB, master none — a stored descriptor scales with the collection and nothing upstream caps it. | fixed — 16 MiB (workspace lane) |
| R4-F08 | subagent #2 (BC-8) | P2 | `scientific_state/asset_state_json.cpp`: branch 1 MiB, master none; the passport CLI reads the file uncapped. | fixed — 16 MiB; > 1 MiB state case |
| R4-F09 | subagent #2 (BC-9) | P2 | `contracts/tool/contract_inventory_main.cpp`: branch 1 MiB, master none; the committed snapshot is 456 KB on a growth path. | fixed — 4 MiB (contract-data lane, as `graph_assembly`) |
| R4-F10 | subagent #2 (BC-10) | P2 | `agentbench` case / script / suite: branch 256 KiB, master none; "corpus ≤ 3 KiB" justified sufficiency, not equivalence. | fixed — 16 MiB parameter-grade |
| R4-F11 | subagent #2 (BC-11) | P3 | `agentbench/trace.cpp`: 64 MiB could pre-empt the 100000-step budget (no per-step size bound; ~670 B per step already crosses 64 MiB). | fixed — 256 MiB (D-017 rule 5) |
| R4-F12 | subagent #2 (BC-12, BC-13) | P3 | The "aligns the dispatcher" claim for the copilot gate is vacuous (no production caller; different bytes on a different path); `canonical_metadata`, `autonomy_policy`, `model_sidecar` have no production caller — their caps are latent policy. | fixed — relabelled "new" with the real reason in D-011; `model_sidecar` raised to 4 MiB for its 4096-entry budget |
| R4-F13 | subagent #2 (BC-14, BC-15) | P3 | `vector_inspect`: an over-cap geometry degrades to the documented raw-`geometryJson` fallback (shape change only); `cli` parseRefs is argv-bounded. | justified — recorded in D-011 |
| R4-F14 | subagent #2 (BC-16) | P3 | PR_BODY and D-011 described new caps as "保留" (kept) without a master-side comparison. | fixed — D-011 rewritten with master's bound per row; PR_BODY rows relabelled |

### Review 4 closing verification — subagent #2 · 2026-12-25 · 75 s · 9 tool calls

Scope: the D-017 diff (working tree vs `09004e1ecb`), item by item against the code, plus a final master-vs-branch pass on every changed site.

| ID | Reviewer | Severity | Finding | Status |
| --- | --- | --- | --- | --- |
| R5-N1 | subagent #2 | P3 | The worker-frame case derives both sides from `kMaxFrameBytes` itself, so a later re-tightened cap would move the case along and stay green. | fixed — `REQUIRE( cap == 32u * 1024u * 1024u )` pins the value |
| R5-N2 | subagent #2 | P3 | `kMaxFrameBytes` mirrors `IpcFrameLimits::maxFrameBytes` by value (runtime is sdk-free); a raised ceiling would leave the worker decoder behind. | fixed — recorded in `docs/development/json-io-boundaries.md` (raise both together) |

Reviewer's verdict for the D-017 diff: **P0 = 0, P1 = 0** — "No site is still stricter than an evidenced-legal input. No cap is looser than a cap master enforced. No new test is vacuous or asserts a wrong bound." The 32 MiB worker bound was explicitly concurred with over the earlier "none" recommendation.

## Consolidated status

| Review | P0 count | P1 count | P2 count | P3 count | Still unfixed |
| --- | --- | --- | --- | --- | --- |
| 1 — baseline audit (subagent #1) | 0 | 2 | 5 | 3 | R1-F05 only (out of this track's write scope — recorded OUT_OF_SCOPE in EVIDENCE) |
| 2 — adversarial, rounds 1+2 (subagent #2) | 0 | 2 | 2 | 8 | 0 |
| 3 — standards/spec (subagent #3) | 0 | 1 | 1 | 5 | 0 |
| 4 — byte-cap equivalence audit (subagent #2 + main-agent consumer regression) | 0 | 3 | 7 | 4 | 0 |

All P0 and P1 findings are fixed and verified by the post-fix build and test runs (EVIDENCE R8/R10). Review 4 is the reason the track runs a consumer regression outside the required family: review 2's "no P0/P1" verdict predated the byte-cap audit, and the confirmed regression was only reachable through tests the gate-4 regex does not select.
