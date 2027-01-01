# Desktop UI Architecture — SICNU GEO RS Workbench

Describes the desktop shell's information architecture, panel ownership, the
schema-driven form contract, the task/result UX contract, the design-token
rule, and the extension rules new features must follow. Living document —
update with the code that proves each claim.

## 1. Information architecture

```text
Top:    Ribbon (tabs: 工程 编辑 矢量编辑 地图 数据 预处理 增强 分析 分类 制图 任务 流程)
        Window title = "<project-file> — SICNU GEO RS 遥感分析平台" (dirty marker "*")
Left:   数据管理 (Data assets) | 工作区治理 (Results & governance) | 视图图层 | 文件浏览
Center: Map canvas / Layout studio / primary work areas (classification, OBIA, georeferencer)
Right:  one shared tab group: 处理工具箱, inspector docks (识别/光谱/拉伸),
        任务 panel, 流程 editor, AI Copilot (页签: 对话 / 产物 OutputsTab —
        生成产物按运行分组, 上图/打开文件夹/导出/复制路径/丢弃,
        右栏预览 (栅格缩略图 ≤512 px / JSON 只读文本框),
        行可拖出到资源管理器, 面板底部导出拖放区+进度列表+取消),
        时序/数据集/模型/实验/制图/视觉分析
Bottom: 任务中心 (RsJobPanel) | 系统日志
```

The visible surface is the **Ribbon**; the "menu bar" is a detached, hidden
QMenuBar used purely as the QAction/shortcut host. Capabilities with multiple
entry points (menu, ribbon tab, toolbar) share **one handler slot** — a single
code path per capability, never two divergent implementations. Professional
workbenches opened on the right join one tab group rather than stacking and
growing the window height; long schema forms, every Experiment Studio page
and provenance content scroll.

### Concept model

| Concept | Meaning | Backend owner | Surface |
|---|---|---|---|
| Data | registered inputs, reusable datasets/collections | `DataManager` (project) | 数据管理 panel |
| Results | governed outputs with state/quality/provenance | `WorkspaceService` / `GovernanceStore` | 工作区治理 panel |
| Layers | current map presentation (visibility/order/style) | QGIS layer tree via `ActiveViewHost` / `QgisDisplayManager` | 视图图层 dock |
| History | runs, experiments, audit | `WorkspaceService` | 工作区治理 panel + RsJobPanel detail |
| Tasks | execution lifecycle | `TaskCenter` (sole owner) | RsJobPanel + TaskPanelHost |

Users never need the dual-plane detail: *Data* answers "what can I feed a
tool", *Results* answers "what did I produce and can I trust it", *Layers*
answers "what is on the map right now".

## 2. Panel ownership rules

- Every dock has a stable `objectName` and 窗口-menu toggle; layout restores
  via `saveState`/`restoreState` gated by `mainwindow/shellLayoutVersion`;
  ribbon collapse state persists under `ribbon/collapsed`.
- A panel never reaches into another panel's widgets. Cross-panel actions go
  through the owning service or a shell slot (`loadRasterLayer`,
  `ActiveViewHost::*`, `TaskCenter::*`).
- The **sole product task list is `RsJobPanel`** (bottom dock). It is a
  read-only projection of `TaskCenter`: it never owns execution state, and
  cancel/pause/retry route through TaskCenter methods. Pipeline steps run
  through `TaskCenter::submitPipeline` appear grouped under their parent task
  row.
- The right-side `TaskPanelHost` is the single-tool run surface (schema form
  + run/stop + result); it also projects TaskCenter state via
  `WorkflowSessionController`.
- `QgsClassificationMainWindow`, the OBIA window and the georeferencer are
  interactive work areas; their final compute is TaskCenter-tracked (see §4).

## 3. Schema-driven Operator UI (form contract)

`SchemaFormBuilder` (src/app/shell/schema_form_builder.cpp) converts an
authoritative schema into a validated parameter form:

- **Input**: `RSOperator::schema()` JSON, or `AlgorithmDescriptor::toInputSchema()`
  (ports carry `x-ui-type` hints: raster/vector/table/crs/bbox).
- **Editor mapping**: `x-ui-type` / `x-ui-widget` / JSON-Schema type+enum →
  field kinds, including asset (governed-asset combo, stable ids),
  model (ModelCatalog names), CRS (shared `CrsSelector`), color, JSON, arrays.
- **Defaults**: schema `default` is the single source of truth. The form never
  invents defaults; dialogs must not hardcode values that exist in the schema
  (e.g. rs:pca's `numComponents` default 0 = all bands).
- **Validation**: `validate()` checks required fields, numeric ranges,
  `minItems`, color syntax and JSON syntax; errors mark fields inline
  (`errorState` property + QSS) and populate the `rsSchemaValidation` summary
  line. `validationChanged(bool)` lets hosts gate the Run button.
- **Advanced discipline**: `x-ui-advanced` fields land in a checkable
  (collapsed) 高级 section — reachable, never invisible.
- **Accessibility**: every control carries `accessibleName` from its schema
  label; tab order follows schema order (advanced last).

Hosts embed the builder (TaskPanelHost) or generate forms directly. A dialog
that hand-rolls a form must either (a) reuse the shared widgets
(`RasterLayerCombo`, `BandRoleCombo`, `CrsSelector`) with defaults pulled from
the operator schema, or (b) justify why no schema-driven form fits.

## 4. Execution seam & thin-client law

Authoritative path: `UI → TaskCenter → JobEngine → RSOperator → kernel`.

- Dialogs submit operators through `RasterProcessingDialogBase::runOperatorTask`.
  Inline raster kernels in dialogs are banned — every `*.cpp` under
  `src/app/dialogs/` is source-scanned by `tests/test_ui_task_center_contract.cpp`
  (no `runGdalTask(`, no pixel I/O; read-only `GDALOpen` metadata probes are
  allowed), so a new dialog file is covered the moment it lands; the positive
  submit-through-the-seam half keeps the audited computation-dialog list in
  the same test. The deprecated `runGdalTask` helper remains on the base class
  for legacy/test use only (ADR 0131), has zero production callers, and the
  scan bans re-introducing one.
- Layer-source entries and remote sources: constructing a `QgsRasterLayer`
  for a LOCAL file on the GUI thread is a sub-second accepted cost, but any
  NEW entry point that can receive a remote source (`/vsicurl/`, object
  storage, STAC asset URLs) must pre-open off the GUI thread following the
  STAC browser's worker pre-open pattern — a remote open on the GUI thread
  is a multi-second freeze (X-UI-03-P3-3).
- Kernel promotion pattern: file-level orchestration lives in
  `src/processing/algorithms/` (e.g. `band_tools.cpp`), wrapped by thin JSON
  operators in `src/operators/`. GUI keeps only parameter collection.
- Documented exceptions (TaskCenter-tracked, deliberate):
  - `processing:<algId>` — QGIS provider algorithms via the toolbox dialog.
  - `module:classify:*` — the classification lab's interactive
    train/preview/postprocess/CV flows around `RsClassificationPipeline`;
    headless parity exists via `rs:supervised_classification` /
    `rs:kmeans_classification` / `rs:post_classification_change`.
  - `module:georef:*` — session-owned interactive registration (SIFT match,
    template match, warp).
- Batch runs surface as one TaskCenter job with a custom executor; `rs:` ids
  inside batch resolve through `RSOperatorRegistry` (never the
  `AtomicAlgorithmRegistry` adapter directly).

## 5. Task / result UX contract

- Status vocabulary: the nine `TaskStatus` states render once, from
  `SicnuUi::Tokens::status*` colors (see §6), in RsJobPanel (and the
  georeferencer task list); TaskPanelHost delegates result status to
  `RsResultSummary`.
- Cancellation: Run morphs to Stop in TaskPanelHost; RsJobPanel offers
  Stop/取消 with confirmation and renders `Cancelling` truthfully.
- Results: one shared renderer `RsResultSummary`
  (src/app/widgets/rs_result_summary.cpp) shows status/context, key metrics,
  warnings, output artifacts (double-click = open on map) and collapsible raw
  JSON. It is embedded in TaskPanelHost and the RsJobPanel 结果 tab.
- Dialog result summaries: dialogs with domain-specific, localized summaries
  (QA-mask statistics, change metrics, transition matrix) keep rendering them
  from the ADR 0108 `onResult` seam — the shared view is for hosts that
  otherwise only show raw JSON. New dialogs should not hand-roll a generic
  "success" presentation when `RsResultSummary` fits.

### 5.1 Outputs panel preview / drag-drop (outputs phase 2, WP D)

The AI Copilot `产物 OutputsTab` (ResultsPanelWidget) adds, beside the five
phase-1 actions:

- **Preview pane** (`OutputPreviewWidget`, right side of the tree splitter):
  raster artifacts render a thumbnail ≤ 512 px generated OFF the GUI thread
  (GDAL downsampled read with contrast stretch, ≤ 2 s/file budget); JSON/
  report/text artifacts render a bounded (≤ 256 KiB) READ-ONLY **plain
  text** view — never rich text/HTML, so file content has no rendering or
  injection surface. Other kinds show a placeholder. Records are copied by
  value into the async thumbnail job (review rule: no bare pointers across
  async paths); a selection change bumps a generation counter and stale
  results are dropped.
- **Drag out**: artifact rows are draggable (`application/x-sicnu-output-
  records` JSON payload + `text/uri-list` of the governed paths), so any
  desktop file manager copies the files natively.
- **Drop-to-export**: dropping a FOLDER onto the panel's drop zone exports
  the current selection (or every listed output when nothing is selected)
  into it — the drop is the explicit user-given destination. The export
  core's governed-tree overlap refusal (D-017 — never re-implemented at the
  UI) rejects folders inside the asset tree and the refusal is surfaced in
  the status label. Progress: one row per artifact in the progress list
  (waiting → exported / cancelled / failed:reason), with a **Cancel**
  button driving the cooperative stop flag. Records ride the worker BY
  VALUE; results return through a queued connection.

### 5.2 Download center (outputs phase 3, WP-D)

The AI Copilot gains a third tab, `Downloads` (`DownloadCenterWidget`,
objectName `DownloadCenterTab`), beside Chat and Outputs:

- **History**: one row per completed export (newest first) with time /
  destination / file count / size / status (`ok` | `partial`). Recording is
  EVENT-driven: the results panel emits `exportRecorded` on the
  success/partial path (failed exports with no destination are never
  recorded) — never polled. The history persists as
  `sicnu.download-history/1` (schema + rolling ≤ 500 entries) in the
  user's app-data dir (`SICNU_DOWNLOAD_HISTORY` overrides the store path
  for tests).
- **Row actions**: open the destination folder (QDesktopServices),
  re-run the export, copy the manifest path (clipboard). Re-run RESOLVES
  the recorded asset ids against the live stores in the dock and drives
  the SAME async export path the panel owns (progress list, cooperative
  cancel) — there is no second export implementation; a selection that no
  longer exists refuses with a conversation notice.
- Destinations are user-given local paths, displayed middle-truncated in
  narrow columns; the clipboard action copies only the manifest path
  string. Widget tests: `ctest -R test_download_center` (offscreen).

### 5.3 Lineage graph (outputs phase 4, WP-D)

The AI Copilot gains a fourth tab, `Lineage` (`LineageGraphWidget`,
objectName `LineageTab`), beside Chat / Outputs / Downloads:

- **Model**: `buildLineageGraphData` (offscreen-testable, no widget) assembles
  输入 → 运行 → 产物 → 下游运行 for one run from the governance mirror +
  provenance — depth-1 upstream assets become `input` nodes, the run itself a
  `run` node, its outputs `output` nodes, and the owners of depth-1 downstream
  assets `downstream-run` nodes. Default selection = the most recent run;
  deduplicated and cycle-safe. The archive overlay joins here too, so
  archived outputs keep their place in the graph.
- **Node ceiling**: 2,000 nodes (GOAL phase-4 autonomy default 4). Beyond it,
  same-run outputs fold into one `+N more` summary node — the disclosure is a
  model `note` painted at the widget's bottom edge (inputs/downstream runs
  truncate with a note when they alone would exceed the ceiling).
- **Click-through**: `nodeActivated(kind, executionId, assetId)` — the dock
  refreshes the outputs panel through its existing seam and re-emits
  `lineageNodeActivated` (no second data path; run/asset navigation stays on
  the shared panel).
- **Refresh**: event-driven on `assetAdded`/`assetChanged` (the same signals
  the outputs panel uses) plus one bounded rebuild on project context set —
  never polled.
- **Paint**: palette-neutral (every pen/brush derives from the active theme
  palette; no `QColor` literals), so light and dark themes render correctly by
  construction. Tests: `ctest -R test_lineage_graph` (four node kinds, most
  recent default, folding, click-through, ≤ 1 s layout at the ceiling).

## 6. Design tokens

`src/app/design_tokens.h` (`SicnuUi::Tokens`) is the single C++ owner of
semantic colors (both themes), task-status colors, spacing scale, icon sizes
and type sizes. `themeIsDark()` is the single theme probe.

- The token values mirror the QSS header comments in `resources/styles.qss`
  and `resources/styles-dark.qss`; `tests/test_theme_selector_parity.cpp`
  fails when they drift.
- New `src/app` code must not introduce local `QColor` literals for these
  roles.
- Ribbon buttons use `ribbonCompact` or `ribbonLarge` in both themes. The
  controller owns their geometry so command IDs can stay stable and a font
  change updates both variants together. The compact row shares
  `toolbarRowHeight()` with the secondary toolbar. Dialog sections, forms
  and action rows use the same spacing scale.
- The map-navigation SVGs share a 24-unit grid and a slate outline that is
  legible on both light and dark surfaces.
- `widgets/control_chrome.h` supplies the shared tree, icon button, action
  button, and field-with-action row. Layers, Processing Toolbox and Task
  Center use the same tree and action sizing. Processing, batch import,
  batch processing and Preferences share action styling and spacing.
- **Exception**: the pipeline editor (`src/app/workflow/`) renders a
  deliberately dark slate graphics scene in both themes and keeps its own
  vibrant badge palette tuned for that canvas. Its colors must not leak into
  panel/table code.

## 7. Accessibility / keyboard

- Shortcuts live on QActions in the hidden action-host menubar; the same
  binding must not be claimed by two actions in overlapping scope
  (`tests/test_shortcut_conflicts.cpp` guards the menus file).
- Shared controls carry accessible names; schema-form fields take theirs from
  schema labels.
- High-DPI: PassThrough rounding policy is set in `main.cpp`; dialogs expose
  responsive `minimumSizeHint` (tested); icon sizes come from
  `SicnuUi::Tokens::kIcon*`. The Preferences dialog derives its initial size
  and minimum from the completed layout. Every settings page, including
  contributed pages, scrolls in a short window; at 200% text scale the CRS
  combo uses `QComboBox::AdjustToContents` to keep every option readable.
- Light and dark modes own their complete `QPalette` roles instead of relying
  on the OS standard palette. Data Manager metadata HTML is regenerated on a
  single `PaletteChange` event (one theme switch delivers both palette event
  types); that repaint is signal-free and never rewrites the remembered user
  selection. Text scaling (`preferences/uiScale`, 90–200%) applies to the
  application font, QSS font sizes, Ribbon and secondary toolbar metrics.
  Font-event bursts are coalesced into one metric recompute; the shared row
  height has one owner, `SicnuUi::Tokens::toolbarRowHeight()`.
- AI workspace context is opt-in (`agent/includeWorkspaceContext`, default
  false); the dock names the asset paths/CRS/extent sent when it is enabled.

## 8. Migration notes (4.0)

- Removed: `TaskCenterDock` and `MosaicPanel` panels (dead since the product
  shell converged on RsJobPanel and the mosaic dialog; capabilities live in
  任务中心 and 栅格 > 预处理/镶嵌). Their tests were removed with them.
- Removed: `BandCompositionRail` zombie chrome (height-0 since the ribbon's
  地图 tab absorbed band composition). The live band UI is the ribbon tab.
- Menu dedup: product-level preprocessing (辐射定标/QA 掩膜/应用掩膜/大气校正/
  正射纠正) is reachable once under 遥感 > 产品与预处理; 分析 keeps only its
  unique entries (时间序列分析, 分类). Ribbon remains the visible surface.
- `rs:band_ratio`, `rs:extract_bands`, `rs:contrast_stretch`,
  `rs:image_enhancement`, `otb:bundle_to_perfect_sensor`, `gdal:pansharpen`
  are new operators (kernels promoted from dialogs; numerics preserved — IHS
  additionally masks NoData to NaN, aligned with the enhancement panel's
  #380 semantics).
- Window title now tracks project identity/dirty state; ribbon collapse state
  persists across restarts.

## 9. Extension rules (adding a feature)

1. New capability → implement the kernel in `src/processing/algorithms/`,
   expose an `rs:` operator with schema + metadata + estimate, register it
   (`rs_operators_init.cpp`), then add UI. No processing loops in UI, ever.
2. New parameter surface → SchemaFormBuilder from the operator schema.
3. New panel → own a single backend service; objectName + persistence
   contract; no cross-panel widget reaches.
4. New status/color → add to `design_tokens.h` + both QSS files in one change.
5. New result shape → extend `RsResultSummary` (it degrades to raw JSON).
6. New preference key → the compensation contract (X-UI-06-F09): the
   application of the key belongs in `QgisDesktopWindow::options()` right
   beside the existing keys, in the same commit that introduces the key.
   There is deliberately no `settingsChanged` signal — no consumer needs one
   today, and a broadcast signal invites exactly the lazy re-reads the
   central compensation exists to prevent; add the signal the day a real
   second consumer appears, not before.

---

# Part II — Professional Workbench 5.0

*(5.0 additions on top of the 4.0 principles above; every claim mirrors code
landed in this track.)*

## 10. WorkbenchHost — one workspace lifecycle (ADR 0134)

`src/app/workbench/` introduces three shell-level authorities:

- **`WorkbenchHost` / `IWorkbench`** — every professional workspace (map,
  layout, classification, georef I2I/I2M, OBIA, workflow) registers as a
  *workbench*: stable id, title, activate/deactivate, dirty query, close
  semantics, optional save/restore. Interactive sessions keep their own
  windows (`WorkbenchFeature::ExternalWindow`); the shell never forces them
  into tabs. `map` is always registered; a checkable 工作区 section in the
  窗口 menu switches benches; `activeWorkbenchChanged` drives the rest.
- **`SelectionContext`** — the single projection of "what is the user
  operating on": active layer + layer-tree selection (QGIS authoritative),
  Data Manager asset selection, governance entity selection, active
  workbench id. Changes broadcast coalesced (≤150 ms). Pure availability
  rules (`ContextRules`) map snapshots to capability groups (raster/vector/
  SAR/edit/result/asset) and to human unavailability reasons — no panel
  reads another panel, ever.
- **`CommandRegistry`** — one `CommandDefinition` per capability: single
  handler (forwards to the existing window slot/service), one availability
  predicate, one canonical shortcut (duplicate id/shortcut registration is
  rejected — contract-tested). Surfaces *project* commands:
  `CommandRegistry::action(id)` for menu-host QActions, ribbon
  `addCommandButton(id)` and the layer-tree context menu produce enabled-
  and reason-following projections. Nothing executes outside a definition's
  handler. Migration is incremental: the ribbon 地图 tab, the layer-tree
  context menu and the palette (Ctrl+Shift+P host) are registry projections
  today; remaining menu rows and ribbon tabs keep direct slot wiring until
  their milestone lands (they call the same handlers, so nothing diverges).

## 11. Command palette (keyboard-first capability surface)

`workbench/command_palette.cpp` — frameless, keyboard-first popup projecting
the whole registry: fuzzy rank (title prefix > contains > keywords > id),
bounded to 60 rows, recent-commands boost (`workbench/palette/recent`),
unavailable entries stay visible with their reason and cannot run. The
palette never implements anything: activation goes through
`CommandRegistry::trigger(id)`. The shell registers it as the
`app.commandPalette` command (Ctrl+Shift+P owned by the hidden action-host
menubar).

## 12. InspectorHost — consolidated inspection

`workbench/inspector_host.h` replaces "one dock per feature" inspection
drift. Sections (`InspectorSection`) declare `supports(snapshot)` and
populate from authoritative sources only; expensive sections are lazy
(populate-on-show) and `cancelPending()` on selection change. The shell
ships 常规 / 元数据 layer sections in the 检查器 dock; identify/spectral
remain dedicated *tools*, not duplicate layer inspectors.

## 13. Layer tree context menu = registry projection

`LayerTreeMenuProvider` now projects registry commands (缩放到图层, 属性表,
属性, 移除) with the same availability + reasons as the ribbon, and keeps
QGIS default actions for tree-structural operations (rename, group,
feature-count, ordering). The menu text is uniformly Chinese.

## 14. Contracts under test

`test_workbench_host`, `test_selection_context`, `test_command_registry`,
`test_command_palette`, `test_inspector_host` pin the semantics above; the
4.0 guardrails (thin-client law, token parity, shortcut conflicts, schema
form) remain in force.

### 14.1 Feature paste (ADR 0224, UI3-02-F06)

Cross-CRS feature paste never writes coordinates it could not project: an
untransformable feature is SKIPPED — the pre-2024 #2316/UI-02-F01 idiom
(paste it as untransformed geometry and continue) is superseded because the
saved result would be silently misplaced. The rest of the paste proceeds,
the skip count is reported on the message bar AND the message log, and the
clipboard keeps the full source set so a later paste into a compatible
destination still sees every copied feature. Pinned by
`test_contract_rulings_w1_app` (behavior) and `test_a2_w2` (source
contract).

## 12. Workbench 6.0 additions

### 12.1 Layer lifetime & canvas rendering

- `QgsMapCanvas::stopRenderingAndSettle()` (vendored canvas): blocking cancel
  of any in-flight render job (the canvas-destructor idiom). Callers that are
  about to destroy `QgsMapLayer` objects the canvas may be drawing MUST call
  this first — `QgisDisplayManager::removeLayer/relocateLayer/removeView` and
  the legacy `ActiveViewHost::removeSelectedDisplayLayers` path all do.
- `SelectionContext` tracks its sources through `QPointer` guards, purges
  layers on `QgsProject::layerWillBeRemoved` (tombstones keep a doomed layer
  invisible to snapshots even while the canvas still reports it as the
  current layer), and re-validates cached layer pointers on every query.
- `QgisDisplayManager::viewLayerTree(viewId)` exposes each view's own layer
  tree; `ActiveViewHost::refreshCanvasLayers()` reads the ACTIVE view's tree
  (the main view's registered tree IS the project root, so its behavior is
  unchanged). Secondary views never consume the global checked-layer state.

### 12.2 Command & shortcut ownership

- `CommandRegistry` tracks installed canonical shortcuts as
  `QSet<QString> m_shortcutOwners` — exactly ONE projection per COMMAND may
  install its binding; different commands each own theirs. Installation
  never aborts the process (the pre-6.0 single-string assert is gone).
- `test_shortcut_conflicts` scans every command source (menus, command_defs,
  workbench wiring, ribbon, layer-tree menu) for internal duplicates; the
  registry enforces cross-command uniqueness at registration.
- The magic-wand canvas selection registers as `classification.magic_wand`
  (UI3-03-F04 productization): one definition, projected by both the
  Analysis → Classification menu and the View menu's map-tool group; the
  checkable state reads the canvas's active tool, and re-invoking it toggles
  the wand off (cancelling any in-flight background growth).

### 12.3 Availability & reasons (ContextRules 2.0)

- `ContextRules::prerequisiteFacts(snapshot)` is the structured fact
  projection (selection kind, raster/vector/SAR, editability, governance
  selection) that Help/Hint surfaces consume.
- `ContextRules::unavailabilityReason` covers every prefix family that
  declares an availability predicate (`layer.*`, `layer.edit.*`, `raster.*`,
  `rs.*`, `sar.*`, `result.*`, `asset.*`); an empty return means available.
  The palette renders the reason on disabled rows and refuses to run them.

### 12.4 Workbench lifecycle (#813)

- `IWorkbench` carries the full lifecycle contract: activate/deactivate,
  context augmentation, dirty state, `hasInFlightCompute()`,
  `requestCancel()` (TaskCenter seam) and `requestClose()`.
- External session benches wire `windowGetter` / `setDirtyFn` /
  `setInFlightFn` / `setCancelFn` / `setCloseFn` to the existing windows
  (classification lab, both georeferencer shells, OBIA). Layout remains
  plain lazy-open (per-invocation dialogs, nothing to track).

### 12.5 Inspector 2.0 & SchemaFormBuilder 3.0

- Inspector sections: General, Metadata, plus Milestone-G Vector (fields /
  counts / editability / selection, capped at 32 rows) and SAR (product
  hint + whitelisted provider-metadata facts, bounded page). Tab switches
  populate the newly shown section; sections survive unsupported
  re-selections (reparented, never destroyed by tab rebuilds).
- Schema hints honored by `SchemaFormBuilder`: `x-ui-unit` (label suffix),
  `x-ui-recommended` (tooltip + accessible description),
  `x-ui-visible-when` (conditional fields — hidden fields are excluded from
  `values()` and `validate()`), `x-ui-soft-min`/`x-ui-soft-max`
  (WARNING-level scientific-reasonability diagnostics that never block).

### 12.6 UI-side scans (#797)

- `RsScanPool` (app/widgets/rs_scan_pool.h) is the ONLY sanctioned pool for
  UI-triggered GDAL scans (ROI statistics, histograms): two workers max,
  generation tokens with `nextGeneration()`/`cancel()` cooperative
  cancellation. `QThreadPool::globalInstance()` is never used for scans.

# Part III — Professional Workbench 7.0

## 15. Shell shutdown/switch policy (goal §A)

`workbench/shutdown_policy.h` is the pure decision layer:
`collectWorkbenchShutdownFacts(WorkbenchHost*)` reads every registered bench
through the IWorkbench lifecycle contract; `planWorkbenchShutdown(facts,
runningTaskCount)` projects dirty benches, in-flight benches and TaskCenter
non-terminal tasks into a `ShutdownPlan`. The shell applies it in
`QgisDesktopWindow::confirmWorkbenchShutdown(actionTitle)`:

1. Dirty benches first — `requestCloseDirtyBenches()` delegates to each
   bench's own `requestClose()` (external session windows run their
   save/discard confirmation); a refusal aborts the operation. Dirty comes
   first because a refusal must not leave already-cancelled compute behind
   (the cancel below is irreversible, the close confirmations are not).
2. In-flight work — one dialog; "取消任务并继续" fires
   `cancelInFlightBenches()` (each bench's own `requestCancel()`) plus
   `TaskCenter::cancelTask` for every non-terminal task, and proceeds. Bounded:
   nothing waits for terminal states.

Wired into `closeEvent` (退出), `newProject` and `openProject`. Nothing is
silently dropped; there is exactly one confirmation pass, never a loop.

## 16. Provenance inspector section (goal §B)

`ProvenanceSection` (inspector tab 溯源, order 40) resolves the selection
through authoritative services only — DataManager providers injected by the
shell (never a copied store): Data-Manager asset ids → governance entity ids
(WorkspaceService `assetById`) → layer source paths (`findByPath`). Per target
it renders: identity/state/revision, the `DerivationRecord` (operator, version,
workflow/run/step or task reference, parameter snapshot capped at 1200 chars,
completion time, execution fingerprint, cache truth), source assets with
revisions, a bounded ancestor chain (depth 6 + visited set), derived outputs,
and governance verification (availability, content fingerprint, verification
stamp). Quality warnings (missing/unavailable assets, unresolved input paths,
stale/unverified governance rows) are listed, never suppressed; unknown fields
render as unknown. Population is synchronous (indexed lookups only).

## 17. Unified processing history (goal §C)

`ProcessingHistoryModel` + `ProcessingHistoryPanel` project TaskCenter tasks
(source-tagged gui/agent/mcp/cli/workflow) and WorkflowRunCoordinator runs —
including Interrupted resumables — into ONE queryable view. Bounded by
contract: newest-first, hard cap `kMaxRows` (5000) with a truthful
`droppedCount` surfaced in the UI; filtering and incremental search run over
the capped set; a QTableView renders it (no widget per row). Actions route
through the same seams as the original submissions: cancel →
`TaskCenter::cancelTask`; rerun → `TaskCenter::enqueueTask` with the stored
algorithmId + parameter snapshot; resume → `WorkflowRunCoordinator::resumeRun`;
open/compare/inspect emit signals the shell routes through the Data/Display
and comparison surfaces. The panel keeps no second task store — every refresh
re-queries the services (coalesced at 250 ms).

## 18. Temporal workbench (goal §D)

`TemporalWorkbenchPanel` lists the project's DataManager temporal collections,
parses the stored descriptor through the authoritative `sicnu::temporal` typed
layer, and renders: a clickable/keyboard-navigable timeline strip, a PAGED
scene browser (`TemporalSceneModel`, 200 rows/page over the date-filtered set
— large collections never render unbounded), QA/cloud-cover summary, current
timestep preview and two-date comparison. Preview/compare route through the
shell's existing raster-load and comparison seams; the UI does no raster I/O.

## 19. Dataset/experiment + model benches (goal §E/§F)

`DatasetExperimentPanel` is a thin client over `sicnu::dataset::DatasetStore`
and `sicnu::experiment::ExperimentStore` — the same stores the CLI/agent
write. The user opens the DB files; the panel only projects: dataset list
(store-paged), versions with status/quality/fingerprint, sample counts with a
bounded first-page preview, label-schema version counts, experiment runs
(status/algorithm/dataset pin) and a JSON metric diff over two selected runs.
`ModelWorkbenchPanel` projects the ModelCatalog: task/framework/device/weights
columns, readiness evaluated ONLY by the runtime layer
(`evaluateRuntimeReadiness`, with its reason verbatim), catalog load issues
verbatim, manifest inspection via `inspect()`, and test inference submitted as
a normal `rs:infer` TaskCenter task (failures surface in the processing
history, not in a bespoke dialog). Neither panel persists anything.

## 20. Command surface (goal §I)

The four benches are CommandRegistry commands (`workbench.processingHistory`,
`workbench.temporal`, `workbench.datasetExperiment`, `workbench.model` —
Ctrl+Shift+H/T/E/M; D is taken by map.measureDistance). The registry owns the shortcuts; the 窗口 menu projects
`registry->action(id, true)` instead of defining competing sequences.

## Contracts under test (7.0)

`test_workbench_shutdown_policy`, `test_provenance_section`,
`test_processing_history_model`, `test_temporal_scene_model` — see
`.planning/professional-workbench-7/TEST_MATRIX.md`.

# Part IV — Professional Workbench 8.0

## 21. SchemaForm 4.0 (goal §B — schema-driven form contract)

`SchemaFormBuilder` (`src/app/shell/schema_form_builder.cpp`) stays the single
schema→form seam. 4.0 additions are schema-driven only — no per-operator
logic anywhere:

- **Nested objects**: a property with `type:"object"` AND `properties` (and
  nesting depth < `kMaxObjectDepth` = 4) renders as a recursive sub-group;
  `values()` nests under the key; `validate()` honors the nested `required`
  list. A non-required group whose fields are all empty counts as ABSENT:
  `values()` omits the key entirely and `validate()` skips the group — the
  two agree by construction. Deeper objects degrade to the 3.0 JSON text
  editor. Nested layer/asset/model combos receive the same pushed choice
  sets as top-level fields.
- **Object arrays**: `type:"array"` whose `items` declare an object schema
  render as repeatable item editors (添加/移除; `minItems` seeds rows and
  gates removal, `maxItems` gates the add button). Import via `setValues` is
  bounded by `kMaxObjectArrayItems` = 256 with a visible honest-truncation
  hint naming both totals. Validation issues carry positional dotted paths
  (`points.0.lat`).
- **Dynamic enum sources**: `x-ui-enum-source` resolves through an injected
  `SchemaEnumProvider` (the shell binds authoritative services; the form
  never invents choices). `refreshChoices()` re-queries the provider with the
  current `values()` snapshot, so long-lived forms go stale never. A missing
  provider / unknown / empty source degrades to editable free text with a
  visible tooltip hint — never a silent dead list.
- **Async value checks**: `x-ui-check: "path_exists"` (string or array) runs
  on the bounded `RsScanPool`, debounced 350 ms after edits and forced by
  `runAsyncChecksNow()` after programmatic `setValues` (TaskPanelHost calls
  this on restore). Results are generation-gated widget marks delivered
  through QPointer-guarded queued calls — a newer rebuild/edit supersedes
  older results, a destroyed form or editor drops them, and a cleared value
  resets the mark. Failures append a 路径不存在 tooltip hint that survives
  validation-mark refreshes; checks never block Run — they inform.
  Any host MAY install a `SchemaEnumProvider` / check pool; without one,
  enum sources degrade to free text and checks default to the shared pool.
- **Accessibility**: every editor at every nesting level carries
  `accessibleName` (schema label) and `accessibleDescription` (canonical
  tooltip), labels keep `setBuddy`, and conditional visibility toggles the
  row label together with the editor.

Scalar arrays (comma/semicolon/newline line edits) behave exactly as 3.0 —
backward compatibility is pinned by `test_schema_form_builder_v2`.

## 22. AssetPreviewService (goal §E — lazy previews)

`src/app/preview/asset_preview_service.{h,cpp}` is the single owner of
catalog-scale previews:

- Jobs run on the bounded `RsScanPool` (the #797 two-worker UI-scan pool).
  Never `QThreadPool::globalInstance()`, never the GUI thread.
- Raster pixels flow through `sicnu::geo::RasterReader::readWindowResampled`
  with `OverviewPolicy::Nearest` — the seam the geospatial contract documents
  for preview surfaces. RGB from bands 1-3 (grayscale otherwise), per-band
  min/max stretch over **finite** samples only: NoData, NaN and ±Inf are
  display misses (black) and never widen the range, flat data → gray.
- Vector previews render through `QgsMapRendererCustomPainterJob` (QGIS stays
  the only render engine), on the worker thread with a thread-local layer.
  Layers above `kMaxVectorFeatures` (200k) refuse with `Unsupported` naming
  the count — an honest refusal instead of an unbounded render.
- `requestPreview(request, receiver, callback)` delivers at most once on the
  service's thread. A newer request for the same receiver supersedes older
  ones **and aborts the queued worker** (shared abort flag) instead of letting
  every click read pixels; canceled tokens and dead receivers drop silently.
  No UAF after teardown (QPointer + hadReceiver guard + queued invoke).
  `pendingRequests()` reports the registered-not-yet-delivered count.
- Cache is LRU bounded by entries (64) and bytes (32 MiB), keyed by
  kind|path|size|mtime|target size. The key is captured **once, at request
  time**; a render is only cached while that identity still describes the
  file, so generation A's pixels are never answered from the cache for
  generation B. `Result::identityChanged` reports the case where the file moved
  mid-render (size+mtime identity: a rewrite that preserves both is
  indistinguishable, by design — no content hashing for previews).
- The Data Manager detail pane consumes the service lazily on selection;
  remote maps / virtual rasters / missing sources honestly show no preview,
  and an `identityChanged` result triggers exactly one automatic re-read (the
  panel's `beginAssetPreview(..., retried)` flag bounds it) instead of keeping
  a stale image without saying so.

## 23. Data Manager catalog scaling (goal §D — large metadata UI)

`src/app/panels/asset_catalog_index.{h,cpp}` + the reworked
`DataManagerPanel::refresh`:

- `AssetCatalogIndex` is a light, incrementally-maintained projection of the
  catalog (one entry per asset: id/name/source/kind/state/persistence).
  DataManager stays the only catalog authority; the index is a disposable
  projection healed by `rebuild()` and maintained from the per-asset
  signals. Refresh no longer re-fetches every full snapshot. Collection
  MEMBERSHIP is deliberately not mirrored (addChildToCollection emits no
  per-asset signal): children always render from the authoritative
  collection snapshot's `childAssetIds`, so membership can never drift out
  of view.
- Incremental **filter box** (`dataManagerFilter`): case-insensitive
  substring over display name / source / id, coalesced 250 ms, single
  filter+group pass per refresh (O(assets) light comparisons).
- **Lazy collection children**: collections above `kLazyChildThreshold` (50)
  children defer population to first expand (`kLazyPopulateRole`); smaller
  collections render eagerly so the default-expanded layout is unchanged.
- **Bounded truthful rendering**: standalone assets (and per-collection
  children) render up to `m_standaloneRowCap` (default 20 000, host-lowerable
  via `setStandaloneRowCap`); past the cap a non-selectable sentinel row
  names the exact totals — truncation is never silent.
- Selection preservation and the panel's test API (`rowText`,
  `selectedAssetId`, …) are unchanged; `test_data_manager_panel` stays the
  parity suite. Note `rowCount()` counts RENDERED top-level rows — it
  includes the truncation sentinel and is capped by the standalone row cap;
  it is never a catalog total.

## 24. Context facts + suggested next action (goal §C)

`SelectionContextSnapshot` gains `hasInFlightTask` (injected predicate — the
shell binds TaskCenter; the pure layer never touches processing types) and
`ContextFacts` exposes `hasBrokenLayer` + `hasInFlightTask`.
`ContextRules::suggestedNextAction` is a deterministic projection
(editing → raster → vector-editable → temporal → in-flight → empty
workspace) returning a **registered** command id plus human text; the
palette/tests pin that a suggestion can always execute. Broken-layer and
governance-selection facts stay in `ContextFacts` — the registry has no
relocate/open-result commands yet, and a suggestion that cannot execute
would be noise.

## Contracts under test (8.0)

`test_schema_form_4`, `test_asset_preview_service`,
`test_asset_catalog_index` (index + panel + 200k-record scale evidence),
`test_context_facts_8` — see
`.planning/professional-workbench-8/TEST_MATRIX.md`.

# Part V — Professional Workbench 9.0

## 25. Workbench state model (M1)

`src/app/workbench/workbench_state.h` defines `WorkbenchStateModel` — a
projection aggregator, not a second authority. Inputs: the map canvas
(layers, active tool), `SelectionContext` (broken-layer fact) and an
injected TaskCenter in-flight predicate (the same seam
`SelectionContext::setInFlightTaskPredicate` uses). Outputs: coalesced
`factsChanged` (at most one per event-loop turn), `phaseChanged`,
`toolModeChanged`. Consumers (empty-state switches, enable/disable rules)
derive from `WorkbenchRules` pure projections — never from raw layer probes
scattered at call sites. Contract tests: `test_workbench_state_model`.

## 26. Command & shortcut authority (M2)

CommandRegistry is the single owner of canonical shortcuts. Menu items whose
command exists in the registry MUST be the registry projection
(`addCmd(menu, "id")` in `main_window_menus.cpp`); raw `addAction` with a
`QKeySequence` is reserved for commands the registry does not (yet) declare.
Two mechanical gates in `test_shortcut_conflicts`:
(1) the union of QKeySequence claims over all command sources must be
duplicate-free across files;
(2) a `setToolTip` statement claiming a parenthesized `(Ctrl+…)` must be
backed by a binding in the same/adjacent statement or by a `setShortcut`
statement naming the same modifiers and key token anywhere in the file.
Workflow commands (`workflow.new/open/save/run/stop`) are registered without
default shortcuts — canonical Ctrl+N/O/S stay with `project.*`.

## 27. Completion delivery, pagination, enum sources, plugin UI (M0/M6/M7/M8)

- `marshal_ui.h`: worker→UI completion via `ui_callback::marshalTo(receiver, fn)`
  — queued to the receiver; Qt discards it if the receiver dies. Worker-side
  request epochs must be `std::atomic` (read from pool threads).
- Catalog pagination (M7): page size is the standalone row cap; the pager
  names exact slices and totals; a new filter restarts at page 0;
  out-of-range pages clamp; selection identity persists across flips
  (`m_lastSelectedAssetId`).
- `WorkbenchEnumProvider` (M6): production `x-ui-enum-source` resolution —
  `layers:raster|vector`, `assets` (DataManager snapshot), `models`
  (ModelCatalog). Every source caps at 200 with a truthful truncation label;
  unknown sources stay empty and the form degrades to free text (8.0
  contract). Model/asset combo kinds with an enum-source resolve live.
- Plugin declarative UI (M8): the shell installs `ExprsPluginShellUi` as the
  sink of `PluginUiSchemaRenderer`, describes each loaded host-process
  plugin's schema, renders host-owned widgets and routes events through
  `PluginUiInvokeDelegate` → `PluginRuntimeHost::invokePluginUi`. Each
  rendered menu contribution becomes a registry command
  (`plugin.<pluginId>.<n>`) whose availability follows the rendered action —
  unload/crash disables the command.

## Contracts under test (9.0)

`test_workbench_state_model` · `test_shortcut_conflicts` (two M2 gates) ·
`test_marshal_ui` · `test_scan_pool` (per-owner generations) ·
`test_histogram_widget` (failure marshal) · `test_workbench_enum_provider` ·
`test_catalog_pagination` · `test_project_lifecycle_stress`.

# Part VI — Workbench 10.0 (unified objects / VA / cartography bridge)

## 28. Unified object identity (goal §B)

`src/app/workbench/object_identity.h` mints ONE typed reference —
`WorkbenchObjectRef{ObjectKind, id}` — over the owning stores' EXISTING ids
(AssetId, `QgsMapLayer::id()`, governance entity id, DatasetStore id,
ExperimentStore run id, ModelCatalog name, WorkflowRunCoordinator run id); no
second id space. `SelectionContextSnapshot` carries dataset/experiment/model/
workflow-run selection lists (same push-style `notify*Selection` seams as the
wb5 layer/asset/result lists — panels emit, the shell connects, the context
subscribes). `ContextRules::primaryObject` is the deterministic primary-selection
rule (WorkflowRun > ExperimentRun > Dataset > Model > Result > Asset > Layer,
documented in the header and pinned by `test_object_identity`); ContextFacts
gains hasExperiment/hasDataset/hasModel/hasWorkflowRun, and the
`experiment.`/`dataset.`/`model.`/`workflowrun.` command-prefix families have
unavailability reason cases reserved (the rule layer answers as soon as a
family registers commands; none ship in this track). The provenance target resolution (asset selection →
governance entity → layer source) collapsed into ONE resolver
(`resolveSelectionAssetTargets`) shared by the provenance inspector, the agent
context tool and future brushing consumers.

## 29. UI→agent context projection (goal §H)

`workbench:context` is a read-only SpatialTool (`agent_context_tool.h`)
registered by the shell at assembly: active workbench id, typed primary object,
every selection list, ContextFacts and the registry command ids the agent may
run (`workbenchContextToJson`). The MCP server routes the `workbench:` prefix
through the spatial-tool path; headless processes without a shell never
register the tool, so `tools/list` hides it there (WORKBENCH_UNAVAILABLE if
called anyway). Writes keep flowing through the existing command/tool
authority — the projection widens nothing.

## 30. Cartography bridge (goal §G, C-1)

`src/agent/cartography/cartography_operators.cpp` wraps the SAME engine the
agent tools use (composition solver, preflight, MapSpecCompiler, governed
export) into five `cartography:*` RSOperators — compose/preflight/validate/
repair/export — registered by `initCartographyOperators()` (app main + CLI
main; idempotent). A workflow step, a CLI pipeline step, the MCP surface and
the GUI dispatch the identical engine through the identical registry. Layout-
bound operators refuse with NotInitialized on hosts without an initialized
QgsApplication (workers) — an honest typed refusal, never a silent no-op.
`CartographyDock` (src/app/cartography/) is the desktop surface: template
drafts seed from the unified selection's map layers via the SAME
TemplateRegistry the agent tools read; every action button dispatches the
operator family; preview renders the compiled QgsPrintLayout through the
vendored QgsLayoutExporter at a bounded DPI (a projection, not a second
renderer); export shows the sha256 evidence. The cartography workflow preset
(compose → preflight → export) chains an upstream raster into a MapSpec map
frame through the placeholder grammar — the "analysis result as MapSpec input"
path, workflow-native.

## 31. Visual Analytics platform (goal §D)

`src/app/visualanalytics/` — typed value payloads (`va_data.h`: histogram/
series/scatter/boxplot/matrix/areas; all pre-bounded and truncation-labeled),
one async source (`va_source.h`: compute on the sanctioned RsScanPool,
generation-token cancellation, marshal_ui delivery, honest empty/loading/error
states), one QPainter chart host (`va_chart_widget.h`; token colors in both
themes, painter-side draw caps, brushing signals, CSV/JSON export of the
current payload) and the first full consumer (`VaWorkbenchPanel`: raster band
histogram + two-band scatter + per-band mean curve over Nearest-overview
thumbnails — sampled estimates LABELED as estimates — with real linked
filtering: a histogram brush filters the scatter client-side over the bounded
payload). New chart consumers should build on these pieces instead of
scanning rasters ad hoc; existing widgets stay until a milestone migrates
them.

## 32. Workflow editor 2.0 additions (goal §E)

Node selection drives the step parameter form through
`WorkflowSessionController::selectStep` — the TaskPanelHost stays the single
schema-form surface (no second form framework). The editor's 检查 action runs
the SAME `workflow:preflight` engine agents use and projects error-severity
findings onto node failure badges with the repairable hint; no second
validator exists.

## 33. N-view link (goal §C; extended 11.0)

`ViewLinkController` (src/app/shell/) links registered Display Views
(QgisDisplayManager authority): named link groups (group-scoped, throttled
extent fan-out with fail-closed CRS transforms), bounded per-view viewport
history with step-back undo, cross-CRS cursor crosshair link
(`cursorMoved`/`cursorLeft` for charts) and viewAboutToBeRemoved detach.
The dual 1x2 split-canvas sync keeps its dedicated controller — a different
surface. Layer visibility/opacity sync across views is
`VaLayerLinkController`, keyed by catalog AssetId (never names); hover
sampling is `VaCursorProbe` (async, stale-generation drops). The full
contract lives in docs/workbench/visual-analytics-linking.md; the
process-level selection bus is `VaSelectionHub` (typed events, origin +
generation, echo suppression).

## 34. rs: operator catalog (goal §F)

`RsOperatorCatalogPanel` lists every registered rs: operator (registry +
capability-knowledge sidecars) with search, modality filter, recent
(settings-backed, capped) and favorites. Opening an entry synthesizes a
one-step workflow definition and rides `openTool` — TaskCenter remains the
only executor; the QGIS Processing Toolbox keeps covering gdal:/otb:/native:
with its own recent/favorites.

## Contracts under test (10.0)

`test_object_identity` · `test_agent_workbench_context` ·
`test_cartography_operators_10` (inside the test_mapspec harness) ·
`test_visual_analytics` · `test_view_link` · `test_processing_catalog_ux` ·
plus the 11.0 linked-visual gates inside `test_view_link` (groups, undo,
cross-CRS cursor known answer, layer visibility link, probe) and
`test_visual_analytics` (hub echo/generation/bounds, brushing filter) ·
plus the wb5–9 regression suites this track extends
(`test_selection_context`, `test_provenance_section`,
`test_command_registry`, `test_mapspec`, `test_pipeline_scene`,
`test_qgis_display_manager`).

# Part VII — Platform capability panels (track 02)

## 35. Data Doctor panel (goal WP A)

`DataDoctorDialog` (src/app/dialogs/data_doctor_dialog.{h,cpp}) is the
desktop face of the Qt-free doctor kernel (`src/geospatial/doctor/`); the
kernel gained `runBatch()` (`data_doctor_batch.*`) — sequential, ordered,
read-only batch diagnosis with a path-aware cancel predicate and a per-file
phase-boundary budget (30 s in the UI) that yields partial-but-well-formed
reports. The dock (`DataDoctorDock`, hidden by default, Window-menu toggle)
keeps the thin-client law: the batch runs on the sanctioned `RsScanPool`
(generation-stamped, `marshalTo` delivery — the va_source form), the input
surface is a plain path list, and the findings table is a projection
(check/severity/message rows with `SicnuUi::Tokens` severity colors). The
only repair path is an explicit 修复-via-Task-Center button, enabled solely
when the selected finding's remediation advice names an operator id this
build actually registered (`RSOperatorRegistry::hasOperator`) — the kernel's
`auto_fixable=false` advice-only contract stays intact; anything else renders
as advice text with the repair button disabled and its reason in the tooltip.
The dialog is on the thin-client scan list (`test_ui_task_center_contract`).

Phase 2 (feature-platform-capabilities-phase2) extends the same shape: the
panel runs the batch through the concurrent kernel entry
`runBatchConcurrent` (bounded at 2 workers, results in input order,
identical per-file semantics; the sequential `runBatch` remains for
phase-1 parity — the CLI's `data-doctor run` uses the same concurrent
entry). Report export writes the panel's landed result as a
`sicnu.doctor-report/1` document (`inputs[] / findings[] / summary /
generatedAt` epoch ms) or its escaped HTML rendering — both rendered by the
Qt-free `data_doctor_report_render.*` so the CLI `data-doctor report`
subcommand shares one rendering authority; every dynamic string passes the
same HTML escape, so finding text can never inject markup. Repair
submissions now append one JSON line each (`sicnu.doctor-audit/1`) to the
panel's audit trail under AppLocalDataLocation — the audited action is the
submission, never an outcome, and the kernel contract stays read-only.

## 36. Runtime observability panel (goal WP C)

`RuntimeObservabilityDialog` (`RuntimeObservabilityDock`) is a strictly
read-only projection over four kernels: GPU inventory
(`NvidiaInventory::probe()`), model session pool
(`ModelRuntimeRegistry::poolStats()`), `agent.run.metrics`
(`RingTraceSink` snapshot filtered on the `sicnu.agent-metrics/1` events, or
the file sink's active path + dropped count) and the fault registry
(`armedFaultCount()` + the new `armedFaults()` read-only snapshot in
`fault_registry.h` — the panel never arms). Polling is 1000 ms and stops on
hide/teardown; an absent kernel surface renders 不可用 with the kernel's own
reason (e.g. tracing disabled, NVML unavailable) instead of inventing data.
A source-scan gate in `test_runtime_observability_dialog` keeps the dialog
source free of destructive widget/kernel calls.

Phase 2 adds two still-read-only capabilities: metrics export writes the
most recent N `agent.run.metrics` records (panel default 1000, kernel cap
10,000) as CSV or an `observability-metrics/1` JSON document through the
Qt-free `observability_export.*` kernel; and per-poll threshold evaluation
(pure function in the same kernel — GOAL defaults: pool usage ≥ 90%, fault
registry additions ≥ 5 within 60 s, keys under `preferences/observability/*`)
surfaces alerts through the `observabilityAlertRaised` signal and the host
window's status bar. The panel still never writes kernel state: the only
writes are the operator-chosen export file and the status-bar line.

## 37. STAC browser COG badges (goal WP D)

The STAC browser results table gains a COG badge column driven by the new
bounded range-validation entry `validateCogRemote`
(`src/geospatial/cog/cog_remote.*`, ADR 0139 network contract: probe via
`probe_remote`, structural validation through `/vsicurl/` so every read is a
range request, no second network stack). Badge states are the kernel's
honest taxonomy: `pass / fail(reason) / checking / not-applicable /
unreachable`. Validation runs per row on the bounded `RsScanPool`
(≤ pool workers, per-asset probe budget 20 s), generation-stamped so a newer
page or a hidden dialog drops stale landings; items without a COG-like asset
badge `not-applicable` synchronously with no network work. The existing
Load flow is unchanged (it already pre-opens off the GUI thread).

Phase 2 adds explicit batch validation over the add-only kernel entry
`validateCogBatch` (`cog_batch.*`): whole-page (every row's COG asset) or
whole-item (every COG-like asset of the selected row) at ≤ 4 concurrent
validations with a per-asset wall-clock budget (20 s, enforced at the
kernel's phase boundaries — an exhausted budget reports `unreachable` with a
distinguishing reason and never blocks the remaining assets). Progress and
cancel are generation-stamped like the per-row path (`Cancel COG Batch` /
dialog hide both stop the batch at the next boundary); the landing updates
the same badge column and exports one JSON document (kind `cog_batch`) with
honest per-asset states and counters.

## 38. Notification center (GOAL 02 WP A)

`NotificationCenterDialog` (dock objectName `NotificationCenterDock`, hidden
by default, Window-menu toggle) is the cross-source alert history. The
Qt-free `NotificationStore` (`src/app/notification_store.{h,cpp}`,
`sicnu.notification/1`: id, source, severity, title, detail, createdAtMs,
acknowledgedAtMs) persists rows into the **workspace governance DB** through
a dedicated second SQLite connection and an additive `sicnu_notification`
table — the shared GovernanceStore schema is untouched (its append-only
audit trail has no delete API, so the rolling cap is not expressible there).
With no governance store open the history degrades to a session-local
bounded buffer, same honesty rule as the governance memory-only mode.

The panel is a thin projection: newest-first list (source · severity ·
title · detail · time), source/severity/unacknowledged filters,
acknowledge-selected / acknowledge-all / clear-acknowledged, and a 1 s poll
while visible (same cadence as the observability panel — the Qt-free store
carries no signals). Colors come from `SicnuUi::Tokens::status*`; the panel
never touches another panel's widgets.

Four sources append through one seam (`NotificationStore::append`, merged
within 250 ms, history capped at 1,000 rows dropping oldest-acknowledged
first): runtime observability threshold alerts (the `observabilityAlertRaised`
emitters append alongside the existing status-bar notice), Data Doctor batch
verdicts (one aggregated row per batch, worst severity wins), retention
dry-run plans (an injectable sink in `output_retention.cpp` that the shell
registers — the CLI process registers nothing, so CLI dry-runs produce no
notification row), and Task Center failed terminal states (the panel
connects `TaskCenter::taskUpdated` queued, so failures land while the dock
is hidden; Canceled is not an alert).

The dock also carries WP-B's one-shot support bundle button: it stages the
bundle through the Qt-free `DiagnosticsBundle` core (see
`docs/cli/doctor-bundle.md` for the member list, redaction rules and
budgets) and writes the zip only to the operator-chosen path. The read-only
agent surface `spatial:notifications` (taxonomy domain `context`, action
`read`, admitted via the host's read-discovery set) lists the same history
for agent-side diagnosis.

---

# Part VIII — Run history center (GOAL 04)

## 38. Run History panel (`RunHistoryDock`)

`RunHistoryDialog` (`src/app/dialogs/run_history_dialog.{h,cpp}`, thin shell
over the Qt-free `RunRecordStore`, schema `sicnu.run-record/1`, ADR 0213)
projects the persisted cross-session run history: newest-first
`QTableView` bounded by the store's 10,000-row cap (no widget per row),
incremental search plus the four filters (status / algorithm / time
window / surface), a details pane with the sanitized parameter summary,
the ≤200-line log tail and the captured metrics — read-only plain text
only, no rich-text injection surface (§5.1 rule). Pin/unpin survives the
rolling cap; the output link emits `showOutputsRequested(executionId)`,
which the dock creator routes through `showAgentCopilot()` +
`AgentCopilotDockWidget::focusOutputsTab(executionId)` — the 产物 Outputs
tab's own text filter is the landing surface (§5.1), never a duplicated
list. The 1-second polling refresh shares the active search/filter path,
so a filtered view never reverts to the full list. Rerun reconstructs
parameters from the sanitized summary, compares them against the CURRENT
descriptor input ports (schema-drift list: unregistered algorithm / missing
required input / drifted port types) and adds every non-reproducible value
(basename-reduced paths, null/array/object placeholders, redacted entries —
the latter three are omitted from the resubmission). The confirmation
dialog defaults to cancel; submission goes through
`TaskCenter::enqueueTask` — the original seam, approval gates unchanged,
no new execution path. Dock registration
follows the no-main-window-member pattern (§GOAL-02 D-010 precedent):
objectName `RunHistoryDock`, Window-menu toggle via `findChild`, hidden by
default, store-path provider follows the open workspace's governance DB,
and the terminal-hook warning sink lands in the notification center.

The "All projects" toggle (GOAL 05 WP A) swaps the table to the aggregate
projection (`RunHistoryAggregateModel`, the seven columns plus a trailing
Project column; the shared delegate keeps painting by column index). The
aggregate is read-only by construction: volumes come from the session's
recent projects plus the open workspace (deduped, ≤30, newest 1,000 rows
per volume), each opened `SQLITE_OPEN_READONLY` + `query_only`; an
unreadable volume (corruption / missing table / newer schema) is skipped
and counted on the count label ("%n project(s) unreadable"), never fatal.
Aggregated rows are a view-layer projection, never persisted; pin/rerun/
outputs/cleanup stay disabled on them, export (a read) stays available, and
the "Go to project" link emits `jumpToProjectRequested(projectPath)` which
the dock creator routes through the regular `openProjectFrom` path.
Polling pauses while the aggregate view is up — it is a snapshot, filters
and the toggle re-run it. Export writes the projected records (both modes)
to an operator-chosen path only (`sicnu.run-history-export/1`, CSV/JSON
same-source, the record's own redaction). Cleanup plans the prune
(`sicnu.run-history-prune-plan/1`, 90-day default, pinned exempt), shows it
with cancel-as-default, and applies it transactionally; the aggregate view
never offers cross-project deletion.
Terminal records themselves are written once at
`TaskCenter::fireTaskCompletionCallbacks` (ADR 0213) — the panel only
reads.

## 39. Copilot session workbench (conversation list / branch / export)

The AI Copilot Chat page gains a **Sessions** toggle revealing
`ConversationListWidget` (hidden by default — hidden panels cost nothing):
one row per stored conversation of the current project (envelope facts
from `ConversationCheckpointStore`, no SDK semantics), with restore (the
dock adopts the conversation identity and runs its existing restore flow —
no prompt sent, no approval restored, no task replayed), branch (a message
selector lists the checkpoint leaf chain; the fork retains only the selected
message's ancestors under a NEW conversation id, source bytes never rewritten;
invalid anchors and interrupted/unacknowledged checkpoints refuse and the
notice points at the most recent valid checkpoint) and export
(`sicnu.conversation-export/1`, Markdown and
JSON from one redacted document; credential-like keys masked, absolute
paths reduced to basenames, URLs preserved whole with their nested paths).
The export payload
reaches only the operator-chosen file (§5.1 drop-to-export rule).
## 39. Session resilience panels (session-resilience track)

The session-resilience surfaces follow the same kernel/adapter split as
§35–§38: the Qt-free cores (`Sicnu::session_core` — `session/autosave_store`,
`session/crash_record`, `session/safe_mode`, `session/recent_projects`)
own every byte of state; the dialogs in `sicnu_geo_rs_shell`
(`session/recovery_dialog`, `session/start_page_dialog`,
`session/shortcut_editor_dialog`) are thin projections. The full behavioral
contract lives in `docs/development/session-resilience.md` and ADR 0219.

- **RecoveryDialog** (startup, after an unclean exit): three choices —
  recover the autosave copy, discard, view diagnostics (read-only crash
  record view). The crash record additionally lands in the doctor bundle as
  the `crash-record.json` / `crash-record-last.json` members.
- **StartPageDialog** (startup chooser, `preferences/session/showStartPage`):
  新建工程 / 打开工程 / 最近工程 / 快速体检 entries emit signals the shell
  routes through its own slots — the page implements nothing. Recent rows
  project `RecentProjects` with read-time missing marks (disabled rows,
  explicit "(missing)" suffix, `statusError` foreground via `SicnuUi::Tokens`)
  and pinned-first ordering.
- **ShortcutEditorDialog** (Settings menu): the persistence/application layer
  for the menu/toolbar QAction population (`preferences/shortcuts/<objectName>`).
  CommandRegistry keeps owning the CANONICAL (default) command shortcuts and
  its declaration-time duplicate gate (`test_shortcut_conflicts`) is
  untouched; a persisted user override applies at runtime ON TOP of the
  canonical value, outside that gate — the editor's conflict highlighting
  covers its own population, which includes registry-projected actions.
- **Preferences 会话 page**: registered through the existing
  `PreferencesDialog::registerExternalPage` contract from
  `main_window_misc.cpp` (extension rule: the page writes through
  immediately — external pages have no OK/commit hook). Keys:
  `preferences/session/autosaveIntervalSec` (30–600, 0 = off),
  `preferences/session/reopenLastProject` (default false),
  `preferences/session/showStartPage` (default true).
- Session resilience notifications (safe-mode engaged, recovery outcomes,
  autosave failures) append through the same `NotificationStore::append`
  seam as §38.
