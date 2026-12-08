# BASELINE — outputs-management-phase2-202612

Captured: 2026-12-09 (Linux environment; GOAL written for Windows — platform adaptations recorded in DECISIONS.md D-P0-0).

## 1. Git baseline

- `git fetch origin --prune` → clean.
- `origin/master` = `2ce21996d416994d94479ea8ad93ab0e94719a1a` (unchanged from GOAL capture).
- `git log --oneline 2ce21996..origin/master` → **0 commits** (empty output).

## 2. gh authentication

- Linux env: the GOAL's `$env:APPDATA` step is Windows PowerShell-only; not applicable. `gh auth status` run directly →
  `✓ Logged in to github.com account WindWang2 (keyring)` · token scopes incl. `repo`, `workflow`. → authenticated path usable; REST fallback not needed.

## 3. Open PRs & file-level overlap with this track's write scope

Six open PRs at capture time (#2262–#2267; GOAL recorded 3 — three new since baseline text was written):

| PR | Branch | Overlapping files (vs write scope) | Assessment |
| --- | --- | --- | --- |
| #2262 | track/issues-all-20261207 | `resources/translations/sicnu_zh_CN.ts` | Translation merge churn only; rebase-managed. `pi/mcp_bridge.ts` untouched by my track (read-only per GOAL). |
| #2263 | track/issues-w1-16-20261207 | `pi/mcp_bridge.ts` | Out of my write scope. No action. |
| #2264 | track/issues-w1-18-20261207 | (none) | No overlap. |
| #2265 | fix/ocr-delegate-egress-20261208 | (none) | No overlap. |
| #2266 | foundation-ci-green-and-new-code-review-202612 | `src/agent/mcp_resources.cpp` (R2-06 symlink recheck + R2-07 fresh size in `readOutputResource`), `src/agent/widgets/results_panel_widget.cpp` (R2-01 hold record by value across modal dialogs), `src/processing/framework/output_export.cpp` (portable-path conversions + R2-13 staging create_directory hardening) | Localized review fixes; zero of my five work packages covered. My WP A/B/C/D changes are additive in different regions. Kept in write scope; textual conflicts handled at per-phase rebase. **Phase-2 must not regress these fixes** (they extend phase-1 P1 guard semantics). |
| #2267 | feature-platform-capabilities-phase2-202612 | `src/agent/mcp_server.cpp` (prompts schema — my READ-ONLY zone), `pi/exp-rs-spatial.ts` (exprs_list_prompts/exprs_get_prompt description strings — prompts zone, not the subscription mapping segment), `docs/ui-architecture.md`, `resources/translations/sicnu_zh_CN.ts` | My mcp_server.cpp writes are confined to `resources/subscribe|unsubscribe` branches + `notifications/resources/*` — different regions. exp-rs-spatial.ts writes confined to subscription mapping segment. Kept in scope. |

**Mission-coverage verdict:** no open PR covers ≥ 50% of this GOAL's Mission (none implements subscription, index, split/resume, or preview) → proceed per GOAL Phase 0 step 3.

## 4. Review-findings rules (operative substitute — see D-P0-1)

`review/swarm-full-2026-11-10/FINAL_REPORT.md` **does not exist** in the repo (verified by subagent #1: `review/` contains only COVERAGE_LEDGER.csv, DEDUPE.md, DEEP_REVIEW_R2.md, GOAL_MATRIX.csv, PROMPT_DEFECTS.md, SKILL_*, findings/, issues/, r6/, tests/). Phase-1 BASELINE.md already recorded this as UNDETERMINED and its DECISIONS.md D-001 distilled the four operative hard rules, which this track adopts verbatim:

- (a) **异步路径不捕获裸指针** — discard/export async lambdas hold records BY VALUE (never `&m_lastRecords[i]`); phase-2's drag-drop export worker and progress callbacks follow the same rule.
- (b) **CLI 参数解析禁止对空列表 takeFirst()** — phase-2's `--split-size`/`--resume` parsing obeys.
- (c) **治理记录跨线程访问加锁** — the subscription table and index are mutex-guarded.
- (d) **epoch 毫秒一律 toLongLong/toDouble，禁 toInt** — `builtAtMs`, `mtimeMs`, merge-window timestamps use toLongLong/toDouble only.

## 5. MCP resources subscription schema (canonical, pasted per GOAL step 4)

No local MCP spec copy exists in-repo (subagent #1 verified). The wire shapes below are the MCP spec's resources-subscription methods, which this track implements:

```jsonc
// client → server: subscribe to one resource
{ "jsonrpc": "2.0", "id": 1, "method": "resources/subscribe", "params": { "uri": "exp-rs://outputs/task-7/asset-3" } }
// → server responds with empty result: {} ; unknown/malformed uri → JSON-RPC error (typed -32602 here)
// client → server: unsubscribe
{ "jsonrpc": "2.0", "id": 2, "method": "resources/unsubscribe", "params": { "uri": "exp-rs://outputs/task-7/asset-3" } }
// server → client: a subscribed resource changed
{ "jsonrpc": "2.0", "method": "notifications/resources/updated",
  "params": { "uri": "…", "title": "…" } }   // title optional per spec; this track adds kind/executionId/assetId per GOAL default 1
// server → client: the resource LIST changed (no params per spec)
{ "jsonrpc": "2.0", "method": "notifications/resources/list_changed" }
```

Error-code conventions inherited from phase-1 (`docs/agent/mcp-resources.md`, `mcp_resources.h`): `-32602` invalid/unknown URI & malformed params; `-32001` resource missing / non-regular file; `-32603` wrapped internal exceptions; `-32002` reserved (not initialized). GOAL default 2 adds: `-32602 too many subscriptions` on per-session cap breach.

## 6. Phase-1 asset extraction (subagent #1 audited)

### OUT_OF_SCOPE carried into this track

1. `resources/subscribe`（MCP 资源变更通知） → **WP A (+E)**.
2. 治理库反向 task→assets 索引（collector 快照 + 分页，索引化为后续优化项） → **WP B**（catalog 级反向索引；GOAL 未要求 SQL 化，见 D-P2-1）.
3. 导出 zip 加密/分卷 → **分卷部分 = WP C**；**加密不做**（repo 无加密原语；GOAL default 6 pre-lists it as后续项）.

### Phase-1 decisions D-016…D-020 (one line each)

- D-016 purge --temp rewired to `evaluateRetention` as the explicit "evaluate now" surface (rules from preferences, lineage stamping first, dry-run plan honest).
- D-017 overlap rejection sunk into Qt-free `exportOutputsToDirectory` core (weakly-canonical deepest-existing-ancestor + dangling-symlink refusal); CLI and agent faces inherit.
- D-018 asset:discard stays confirm-gated only (local stdio same-user process; session-level enable switch = named follow-up, folded into WP A review-scope if trivial — otherwise stays follow-up).
- D-019 cross-process lease invisibility accepted; single-writer constraint documented (stays documented).
- D-020 panel refresh coalescing `scheduleRefresh()` 250 ms one-shot QTimer, event-source-only; Refresh button direct-wired.

### Phase-1 P1 fixes (phase-2 must NOT regress)

| ID | Where |
| --- | --- |
| S2-P1-1 symlink-immune overlap rejection | `output_export.cpp` core + `governance_tools.cpp pathsOverlap`; tests in test_output_catalog |
| S2-P1-2 resources/read non-regular-file guard (-32001), cap+1 read, try/catch wrap | `mcp_resources.cpp` + `mcp_server.cpp`; test "refuses a non-regular file" |
| S2-P1-3 purge wired to retention evaluator | `outputs_commands.cpp` + output_retention.cpp in sicnu_processing lib |

### Justified P2/P3 folded into phase-2 scope

- S2-P3-21 (manifest absolute paths = by design) — no action; split manifests follow the same convention.
- S3-P3-4 (-32602 unknown pair / -32001 missing file) — conventions reused by WP A subscribe validation.
- S2-P2-11 discard approval hardening / S2-P2-12 cross-process lease — stay documented follow-ups (not in this GOAL's mission text).

## 7. Interface inventory (GOAL step 6)

### output_catalog.h (117 lines, Qt-free)

- `OutputRecord{executionId, assetId, path, displayName, kind, format, state, sizeBytes, mtimeMs, completedAtMs, lineageReferenced}`; `OutputState{Temp,Committed,Archived,Orphaned}`; `OutputQuery{executionId, fromMs, toMs, state, kind}`; `OutputPage{records,total,nextCursor}`; `kMaxPageSize=200`.
- `OutputCatalog::replaceRecords / addRecords / records() / query(limit,cursor) / find(executionId,assetId)` — **linear scan today**; WP B adds reverse index + persistence + invalidation. Ordering: completedAtMs desc, assetId asc.

### output_export.h (147 lines, Qt-free)

- `ExportStatus{Success,Partial,TooLarge,InvalidDestination,IoError}`; `ExportOptions{maxTotalBytes≤2GiB, maxFiles≤500, stagingRoot, shouldStop}`; `ExportEntry{…, sha256, ok, status, error}`; `ExportResult{status, manifestPath, entries, copied, missing, totalBytes, error}`.
- `exportOutputsToDirectory(records,destDir,options)` — staging dir + atomic rename; manifest `sicnu.output-manifest/1`; overlap rejection against governed tree (S2-P1-1). `parseManifestJson`, `verifyExportedTree`, `sha256HexBytes/File`. WP C adds split volumes + resume beside this path.

### output_committer.{h,cpp} (+_task_center)

- `AlgorithmOutputRequest{kind, tempPath, stablePath, persistence, autoLoad, derivation}`; `commit()` transactional (validate → atomic publish → register → attach derivation); `reconcilePublished()`; `discardTemporary(tempPath)`; signal `displayRequested(AssetId)`.
- Commit success → DataManager emits `assetAdded(id)`; discard/reap → `assetRemoved(id)`; content update → `assetChanged(id)` (`src/data/data_manager.h:315-324`). WP A hooks onto these signals at the McpServer; WP B hooks index invalidation in output_committer (allowed write scope).

### mcp_resources.h (110 lines, Qt Core only)

- `kOutputUriScheme="exp-rs://outputs"`, `kMaxResourceBlobBytes=8MiB`, `kMaxResourcesPage=100`; `parseOutputResourceUri`; `listOutputResources(records,limit,cursor)`; `outputResourceUriFor`; `outputResourceTemplates()`; `readOutputResource(records,uri)` (blob ≤8MiB else manifest+hint; symlink/non-regular → -32001); `outputResourceMimeType`. WP A adds subscription-table + notification-projection core here.

### mcp_server.{h,cpp} structure

- Dispatch: `handleRequest` → method ladder at lines ~819-881 (`resources/list|read|templates/list` each in try/catch → -32603). `sendResourceList`/`sendResourceRead` at ~1859-1930 collect records via `outputRecordsForResources()` → `AgentServices::instance()` → `spatial_tools::collectOutputRecords(dataManager, workspaceService)`.
- `sendNotification(method, params)` virtual at ~1546 (used for `notifications/progress`); `sendResponse`/`sendError` virtual. `insertBoundedKeepingNewest` template (header-inline) available for bounded maps.
- Test pattern: `class TestMcpServer : public McpServer` overriding sendResponse/sendError (tests/test_mcp_server.cpp:73); same pattern in 4 more test files. New `test_mcp_resources_subscribe` follows it.

### results_panel_widget.{h,cpp} (Dock outputs tab)

- Signals: `showOnMapRequested(assetId)`, `exportFinished(destDir,partial,error)`; slots onSelectionChanged/onShowOnMap/onOpenFolder/onExport/onExportFinished/onCopyPath/onDiscard; `setRecordsForTest` seam; `scheduleRefresh()` debounce (D-020); export worker = one-at-a-time `std::shared_ptr<std::atomic_bool> m_exportCancel` + queued-connection result return. Discard → `DataManager::reap(ReapRequest)`.
- Dock wiring: `agent_copilot_dock_widget.cpp:191-227` creates tab "Outputs"; :395-402 connects `dataManager.assetAdded/assetChanged → scheduleRefresh` (UniqueConnection). WP D adds preview pane + drag-drop + progress list alongside.

### output_retention.h (Qt-free evaluation)

- `evaluateRetention(records,rule,nowMs,dryRun)` → `RetentionPlan`; `applyRetentionTransition(record)` temp→archived (no production caller yet — only CLI purge calls evaluateRetention). WP A archive-push is core-supported (kind=archived event in the projection); production trigger documented (D-P1-2).

### CLI outputs_commands.{h,cpp} (24/592 lines)

- `commandOutputs(sub,args,io)`; subcommands list/export/verify/purge; ADR 0211 exit codes; fixture-based e2e tests (`cli_outputs.py` + `cli_outputs_fixture`). WP C adds `--split-size=<MiB>` / `--resume` to export only.

### Pi side (subagent #1)

- Shell-owned tools: `pi.registerTool({name,label,description,parameters,async execute(_toolCallId,params,signal)})`; resources tools ride protocol methods (`resources/list→exprs_list_output_resources`, `resources/read→exprs_read_output_resource`) registered unconditionally in `registerResourcesTools()`; names pre-claimed in `claimedPiNames`.
- No server→client notification dispatch exists in the shell; only `pi.on("session_shutdown")`. Inbound-notification mechanism design deferred to WP E exploration of `McpBridge` public API (mcp_bridge.ts itself read-only → 03/#2262/#2263).
- Test styles: (a) source-level assertions reading exp-rs-spatial.ts (`resources_bridge.test.mjs`); (b) real bridge + `fake_mcp_server.mjs` with modes (`mcp_bridge.test.mjs`). WP E test `resources_subscribe_bridge.test.mjs` uses style (a) + fake-server where possible.

## 8. CMake test registration pattern (verified verbatim in tests/CMakeLists.txt)

Pattern: `add_executable(<t> <t>.cpp <compiled TUs…>)` / `qt_add_executable` → `target_link_libraries(<t> PRIVATE Catch2::Catch2WithMain [Qt6::Core|Gui|Widgets|Test] [qgis_core qgis_gui] [sicnu_*] jsoncpp)` → `target_include_directories(<t> PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})` → `sicnu_discover_tests(<t> TEST_PREFIX "<t>::" [TIMEOUT 300])`. **TEST_PREFIX mandatory** (phase-1 EVIDENCE warns: three registrations once missed it). cli_outputs uses fixture setup + Python driver. New tests register identically after the phase-1 outputs block.

## 9. Symbol existence (all greenfield except noted)

`pi/test/resources_subscribe_bridge.test.mjs` — absent. `OutputPreviewWidget` — absent. `resources/subscribe` — docs follow-up mentions only. `resources/unsubscribe` / `notifications/resources` / `sicnu.output-index` / `split-size` — zero hits. `--resume` — pre-existing unrelated CLI run-resume (`main_cli.cpp:485` `--resume <run_id>`); outputs-export resume is a distinct flag parsed only inside `outputs_commands.cpp` export subcommand.
