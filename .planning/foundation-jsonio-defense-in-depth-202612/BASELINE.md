# BASELINE — foundation-jsonio-defense-in-depth-202612

Captured: 2026-12-25 · worktree `../exp-rs-foundation-jsonio-defense-in-depth-202612` · branch `zcode/foundation-jsonio-defense-in-depth-202612`

## 1. Phase 0 remote state

| Item | Result | Evidence |
| --- | --- | --- |
| `git fetch origin --prune` | exit 0 | shell output, 2026-12-25 |
| `origin/master` SHA | `8de0c23f442541b1599363d40c254c8ed5978e65` | `git rev-parse origin/master` |
| New commits since baseline `8de0c23f4` | **none** — `git log --oneline 8de0c23f4..origin/master` → empty output | shell output |
| `gh auth status` | logged in as `WindWang2` (Linux host, direct; no APPDATA workaround needed) | shell output |
| Open PRs | 8 (live) | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` |
| Open-PR file union | **335 files** (GOAL baseline snapshot recorded 323 — live result wins; the delta does not change the CharReaderBuilder split, see §2) | computed from the same JSON |
| `git grep -l 'CharReaderBuilder' origin/master -- src` | **93 files** | shell output |
| Track files (93 − PR-owned) | **60 files / 61 construction sites** — identical to the GOAL Write-scope snapshot, zero drift (62nd grep hit is the comment-only mention in `model_sidecar.h:11`; 2 files carry 2 sites each: `cli_agent_ops_commands.cpp`, `lab_operator_launch.cpp`) | `comm` diff, C locale; scanner diff vs grep |

## 2. Open PR inventory (live)

| PR | head → base | files | title (truncated) |
| --- | --- | --- | --- |
| #2871 | zcode/security-output-transactions-and-contracts-202612 → master | 62 | fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条） |
| #2870 | zcode/p1-batch4-202612 → zcode/p1-batch3-202612 | 100 | P1 批次 4 首批：资源上限/数据诚实 5 项 + #2773 误报甄别 |
| #2869 | zcode/p1-batch3-202612 → zcode/p1-batch2-202612 | 34 | P1 批次 3：engine 数值/契约/数据丢失簇 18 issue |
| #2868 | zcode/pi-sdk-1-11-and-probe-readiness-202612 → master | 46 | feat(pi): SDK 1.10.0 → 1.11.0、Windows 发布探针脚本修复、原生运行时响应上限 |
| #2867 | zcode/foundation-test-portability-and-provenance-202612 → master | 55 | test: 测试可移植层与 Windows 构建解锁、测试诚实性修复、运行历史 provenance |
| #2866 | zcode/security-network-and-credentials-202612 → master | 35 | fix(security): 网络边界与凭据收口 —— SSRF 信任边界、响应接收上限、URL 脱敏 |
| #2864 | zcode/p1-batch2-202612 → zcode/p0-batch-202612 | 15 | fix: P1 批次 2 — 数据丢失事务化 + SSRF/凭据脱敏 |
| #2863 | zcode/p0-batch-202612 → master | 56 | fix: OCR 深审 P0 全部 14 项 + P1 首批 17 项 |

No open PR covers ≥ 50% of this track's Mission (the 8 PRs' CharReaderBuilder-related files are the 33 below; this track owns the remaining 60 — no stop condition triggered).

## 3. OWNED_BY_OPEN_PR — CharReaderBuilder files held by open PRs (33, deferred)

| File | Owned by |
| --- | --- |
| src/agent/data_platform_tools.cpp | #2869, #2871 |
| src/agent/harness/jsonio.h | #2863, #2870 |
| src/agent/spatial_tools/governance_tools.cpp | #2870 |
| src/app/diagnostics_bundle.cpp | #2870 |
| src/app/session/autosave_store.cpp | #2863, #2870 |
| src/app/session/crash_record.cpp | #2870 |
| src/app/session/recent_projects.cpp | #2870 |
| src/app/session/safe_mode.cpp | #2870 |
| src/app/shell/rs_job_panel.cpp | #2863 |
| src/app/shell/schema_form_builder.cpp | #2863 |
| src/cli/cli_batch_runner.cpp | #2870 |
| src/cli/cli_commands.cpp | #2863 |
| src/cli/cli_project_ops.cpp | #2863 |
| src/geospatial/fabric/catalog_service.cpp | #2863, #2869 |
| src/geospatial/fabric/mirror.cpp | #2863, #2870 |
| src/geospatial/io/finalize_manifest.cpp | #2863 |
| src/geospatial/io/stage_ledger.cpp | #2863 |
| src/geospatial/products/sensor_profile.cpp | #2863 |
| src/geospatial/remote/http_fetch.cpp | #2866, #2870 |
| src/geospatial/stac/stac_mapper.cpp | #2863, #2870 |
| src/geospatial/util/atomic_fs.cpp | #2863, #2871 |
| src/operators/rs/rs_obia_common.cpp | #2863 |
| src/operators/rs/rs_recode_operator.cpp | #2863, #2870, #2871 |
| src/operators/rs/rs_temporal_extract_regions_operator.cpp | #2863, #2870 |
| src/operators/rs/rs_temporal_region_features_operator.cpp | #2863 |
| src/operators/runtime/provenance_verify.cpp | #2863 |
| src/operators/runtime/python_environment.cpp | #2863 |
| src/processing/algorithms/temporal/temporal_collection.cpp | #2863 |
| src/processing/algorithms/temporal/temporal_workspace.cpp | #2863 |
| src/processing/features/feature_cube.cpp | #2863, #2871 |
| src/processing/framework/task_center.cpp | #2867 |
| src/sdk/exprs/plugin_registry.cpp | #2869, #2871 |
| src/workflow/workflow_run_coordinator.cpp | #2867 |

Post-merge recheck list for these 33 files: see `docs/development/json-io-boundaries.md` (R9–R10 deliverable) and PR_BODY.md.

## 4. Track site table (60 files / 61 construction sites, line numbers at `8de0c23f4`)

**Authoritative trust + disposition table: REVIEW_LOG.md "Review 1" (subagent #1 audit, main-agent adjudication).** Summary: 36 migrate-parseBounded · 4 stackLimit-pinned · 1 pin+catch · 16 keep (justified: failIfExtra/allowComments/locale/stronger-than-parseBounded) · 1 no-change (comment-only `model_sidecar.h:11`) · 3 rows finalize options at migration time. Per-round status lives in EVIDENCE.md; the final per-file table lives in PR_BODY.md.

| # | File | Line | Trust (initial) | Disposition |
| --- | --- | --- | --- | --- |
| 1 | src/agent/autonomy/autonomy_policy.cpp | 197 | pending | pending |
| 2 | src/agent/cartography/solution_registry.cpp | 71 | pending | pending |
| 3 | src/agent/cartography/style_spec.cpp | 75 | pending | pending |
| 4 | src/agent/copilot_tool_gate.h | 200 | pending | pending |
| 5 | src/agent/harness/capability_catalog.cpp | 434 | pending | pending |
| 6 | src/agent/harness/capability_knowledge.cpp | 105 | pending | pending |
| 7 | src/agent/harness/capability_relations.cpp | 117 | pending | pending |
| 8 | src/agent/spatial_tools/explain_step_tool.cpp | 386 | pending | pending |
| 9 | src/agent/spatial_tools/mission_tools.cpp | 41 | pending | pending |
| 10 | src/agent/spatial_tools/temporal_workspace_tools.cpp | 602 | pending | pending |
| 11 | src/agent/spatial_tools/vector_inspect_tool.cpp | 208 | pending | pending |
| 12 | src/agent_loop/session_journal.cpp | 394 | pending | pending |
| 13 | src/agentbench/case_schema.cpp | 298 | pending | pending |
| 14 | src/agentbench/fake_agent.cpp | 71 | pending | pending |
| 15 | src/agentbench/suite.cpp | 76 | pending | pending |
| 16 | src/agentbench/trace.cpp | 235 | pending | pending |
| 17 | src/app/main_window_workbench.cpp | 749 | pending | pending |
| 18 | src/app/stac_client.cpp | 167 | pending | pending |
| 19 | src/app/teaching/lab_cockpit_dock.cpp | 353 | pending | pending |
| 20 | src/app/teaching/lab_operator_launch.cpp | 22 | pending | pending |
| 21 | src/app/teaching/lab_operator_launch.cpp | 146 | pending | pending |
| 22 | src/app/workbench/temporal_workbench_panel.cpp | 45 | pending | pending |
| 23 | src/app/workflow/pipeline_editor_dock.cpp | 266 | pending | pending |
| 24 | src/cli/cli_agent_ops_commands.cpp | 48 | pending | pending |
| 25 | src/cli/cli_agent_ops_commands.cpp | 85 | pending | pending |
| 26 | src/contracts/contract_descriptor.cpp | 104 | pending | pending |
| 27 | src/contracts/graph_assembly.cpp | 43 | pending | pending |
| 28 | src/contracts/tool/contract_inventory_main.cpp | 64 | pending | pending |
| 29 | src/explain/adapters/workflow_projection.cpp | 32 | pending | pending |
| 30 | src/explain/guidance_store.cpp | 59 | pending | pending |
| 31 | src/faultlab/fault_scenario.cpp | 556 | pending | pending |
| 32 | src/geospatial/metadata/canonical_metadata.cpp | 478 | pending | pending |
| 33 | src/grader/grader_json.cpp | 240 | pending | pending |
| 34 | src/help/help_content_store.cpp | 326 | pending | pending |
| 35 | src/help/terminology_provider.cpp | 84 | pending | pending |
| 36 | src/lab/session_store.cpp | 87 | pending | pending |
| 37 | src/lab_pack/lab_pack.cpp | 243 | pending | pending |
| 38 | src/operators/runtime/python_script_operator.cpp | 163 | pending | pending |
| 39 | src/preflight/capability_mirror.cpp | 24 | pending | pending |
| 40 | src/processing/framework/output_catalog.cpp | 361 | pending | pending |
| 41 | src/recipes/lab_document.cpp | 338 | pending | pending |
| 42 | src/recipes/lab_source.cpp | 163 | pending | pending |
| 43 | src/recipes/provider_interfaces.cpp | 109 | pending | pending |
| 44 | src/recipes/scientific_recipe.cpp | 40 | pending | pending |
| 45 | src/runtime/worker/worker_protocol.h | 165 | pending | pending |
| 46 | src/scientific_state/asset_state_json.cpp | 1067 | pending | pending |
| 47 | src/scientific_state/model_sidecar.cpp | 49 | pending | pending |
| 48 | src/scientific_state/model_sidecar.h | 11 (comment-only) | pending | pending |
| 49 | src/sdk/exprs/ipc_envelope.cpp | 292 | pending | pending |
| 50 | src/sdk/exprs/plugin_discovery.cpp | 141 | pending | pending |
| 51 | src/sdk/exprs/plugin_manifest.cpp | 976 | pending | pending |
| 52 | src/sdk/exprs/plugin_package.cpp | 527 | pending | pending |
| 53 | src/sdk/exprs/plugin_snapshot.cpp | 482 | pending | pending |
| 54 | src/teaching/lab_completion_ledger.cpp | 253 | pending | pending |
| 55 | src/teaching/lab_draft_store.cpp | 50 | pending | pending |
| 56 | src/teaching/lab_session_state.cpp | 235 | pending | pending |
| 57 | src/teaching/verdict_stamp.cpp | 115 | pending | pending |
| 58 | src/verify/verify_pack.cpp | 132 | pending | pending |
| 59 | src/verify/verify_types.cpp | 762 | pending | pending |
| 60 | src/verify_adapters/bounded_io.cpp | 99 | pending | pending |
| 61 | src/workflow/ir2_registry_node_executor.cpp | 41 | pending | pending |
| 62 | src/workflow/workflow_checkpoint.cpp | 49 | pending | pending |

Note on #48: `src/scientific_state/model_sidecar.h:11` is a comment-only mention (header doc block describing the repo convention "CharReaderBuilder with stackLimit 128"); the actual parse site is `model_sidecar.cpp:49`. The scanner must strip comments before matching so this header is not a false positive.

## 5. `sicnu::jsonio` interface inventory (src/agent/harness/jsonio.h @ 8de0c23f4, header-only, no Qt)

| Symbol | Signature | Notes |
| --- | --- | --- |
| `bytesOf` | `std::string_view bytesOf( const char *data, long long size )` | null/<=0 → empty view |
| `parseBounded` | `bool parseBounded( std::string_view bytes, Json::Value &out, std::string *error, int stackLimit = 128, std::size_t maxBytes = 256 * 1024 )` | byte-bound first; `collectComments=false`, `stackLimit` pinned; parse + std::exception both caught → typed false |
| `readFileBounded` | `bool readFileBounded( const std::string &path, std::string &out, std::string *error, std::size_t maxBytes = 256 * 1024 )` | missing/unreadable/oversized = typed failures |
| `copyString/copyInt/copyBool/copyDouble` | `bool copyX( const Json::Value&, T& )` | typed extraction, no throws |
| `stringOr/intOr/boolOr/doubleOr` | `T xOr( const Json::Value&, const char* key, T fallback )` | missing key AND wrong type → fallback |

Header is owned by open PR #2870 (+ #2863) → this track must NOT modify it; if a new helper is needed it goes into a new header `src/agent/harness/jsonio_depth.h` (Autonomy default #2). Current plan needs no new helper.

## 6. Issue / review reading

| Source | Key content |
| --- | --- |
| `gh issue view 2862` (OPEN, severity:P2) | "23 个文件仍使用未 pin stackLimit 的 Json::CharReaderBuilder…深度嵌套或畸形文件仍可在解析阶段耗尽线程栈。jsoncpp 的栈溢出不是可捕获异常，会直接终止进程"；建议 ①不可信/半可信迁移 `parseBounded` ②纯内部可信路径至少统一 pin `stackLimit` ③参数级 payload 用 16 MiB 先例；文件清单标注"迁移时的快照，需重新核对" |
| `gh issue view 2759` (P0 来源) | X-IO-01-F01：catalog_service.cpp `readJsonFile` 深嵌套 SIGSEGV；19 个同类站点清单（今均被 #2863/#2870 等持有）；建议统一迁移 `parseBounded` 或等价 pin+catch 并把 parse 异常转成模块 typed error |
| `review/PROMPT_DEFECTS.md` Part II | 事实标准约定表（L1: 一次性 epic/终态 PR 不合并、master 只读+worktree 先行、无 CI 本地证据、子代理只读对抗审查） |
| `docs/agents/goal-template.md` §存在性断言 | 两条 for-loop 断言命令，输出空 = 通过；`tr -d '\r'` 必须保留 |
| `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | **不存在**（main checkout + worktree + `find` 全仓均无；先前 track `feature-session-resilience-202612`、`feature-run-history-center-202612` 均记录 UNDETERMINED 并采用 GOAL 引用结论作为约束）→ 处置：UNDETERMINED，采用 GOAL 引用的结论"一个手改坏的 JSON 文件就能让桌面应用启动即崩"作为约束（损坏 JSON 不得使进程崩溃，必须类型化拒绝） |

## 7. Scanner design inputs (from site table)

- Comment-only mentions exist (`model_sidecar.h:11`) → scanner strips `//` and block comments before matching `Json::CharReaderBuilder`.
- Actual construction variants observed: `Json::CharReaderBuilder builder;`, `const Json::CharReaderBuilder readerBuilder;`, `Json::CharReaderBuilder b;`, `Json::CharReaderBuilder reader;`, `Json::CharReaderBuilder{}.newCharReader()` (inline temp, vector_inspect_tool.cpp:208), tab-indented (agentbench uses tabs).
- Unbounded = a construction site with no `stackLimit` assignment in the region from this construction up to the next construction (capped at 60 lines). Scanner operates per-construction-site region, not per-file.
- No `using namespace Json` in the 60 track files → qualified `Json::CharReaderBuilder` matching is sufficient.

## 8. Scanner baseline (scripts/dev/scan_json_reader_sites.py, run at 8de0c23f4 + planning commit)

```
python3 scripts/dev/scan_json_reader_sites.py --root src --exclude-owned-by-open-prs
→ exit=1, unbounded_sites=61, excluded_files=33, excluded_unbounded_sites=41,
  legacy_JsonReader_sites=3, files_scanned=6882
```

- 61 = all real construction sites in track scope (grep's 62 minus the comment-only `model_sidecar.h:11` hit).
- 41 = unbounded sites in the 33 PR-owned files (incl. multi-site files); `jsonio.h` itself is correctly judged bounded (pins `stackLimit` inside `parseBounded`).
- `legacy_JsonReader_sites=3` → all in `src/processing/framework/run_record_store.cpp` (lines 73/98/126), owned by open PR #2863 → OUT_OF_SCOPE for this track (Autonomy default #6).

## 9. Premise correction (Phase 0 audit, R1-F01)

The GOAL baseline premise "60 个未设栈深上限的 `CharReaderBuilder` 站点" is **falsified** by the independent audit + fixed scanner: of 61 real construction sites in the 60 track files, only **13 lack `stackLimit`**; 48 already pin it (64/128/256/16/32/1000/1024), most with catch and byte caps. The 13 unbounded sites:

| Site | Trust | Fix |
| --- | --- | --- |
| cartography/solution_registry.cpp:71 | SEMI | migrate |
| cartography/style_spec.cpp:75 | SEMI | migrate |
| contracts/contract_descriptor.cpp:104 | SEMI | migrate |
| contracts/graph_assembly.cpp:43 | SEMI | migrate |
| contracts/tool/contract_inventory_main.cpp:64 | SEMI | migrate |
| geospatial/metadata/canonical_metadata.cpp:478 | SEMI | migrate |
| operators/runtime/python_script_operator.cpp:163 | UNTRUSTED | pin + catch |
| processing/framework/output_catalog.cpp:361 | SEMI | migrate |
| spatial_tools/explain_step_tool.cpp:386 | TRUSTED | pin |
| spatial_tools/mission_tools.cpp:41 | TRUSTED | pin |
| spatial_tools/vector_inspect_tool.cpp:208 | SEMI | migrate |
| app/main_window_workbench.cpp:749 | TRUSTED | pin |
| explain/adapters/workflow_projection.cpp:32 | TRUSTED | pin |

Scope consequence (DECISIONS D-007): the track still processes **all 60 files** (per-file trust adjudication + disposition row + gate-2 table), but code changes concentrate on the 13 unbounded sites plus parseBounded consolidation of untrusted/semi-trusted sites whose builder options parseBounded can replicate exactly. Byte-cap evidence (repo measurements, 2026-12-25): agentbench corpus ≤3 KiB/file (32 KiB total) → 256 KiB default; `data/contracts/contract_graph.snap.json` 456 KB → 4 MiB for graph_assembly; `data/help/diagnostics.json` 100 KB + `data/terms/rs_glossary.json` 86 KB → 1 MiB for help/terminology/metadata sidecars.
