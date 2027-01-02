# 0224 — Product contract rulings: the 13 pending-product-ruling ledger entries

Deep-review tracks marked 13 ledger entries (`docs/development/master-residuals.md`) as
`needs-product-track` / `needs-domain-ruling`: both readings of each are defensible and
implementing either changes an external contract, so every track left them untouched.
This track pre-selects one default reading per entry (provisional rulings drafted by the
2026-12 analysis run), implements it with a behavior test that FAILS under the other
reading, and hands the maintainer a confirmable-or-vetoable list (PR body "产品裁决清单").
Vetoing one entry means implementing the other reading recorded here — the tests pin the
difference either way.

Status: accepted as *provisional product rulings* for unattended execution; each row
remains individually reversible by the maintainer.

## The rulings

Format per row: 编号 · 取哪种读法 · 依据 · 对外可见的变化 · 回退方式.

### 1 · EN-29-F09 (workspace save vs a store that cannot be snapshotted) — reading (a)

- **读法**: (a) 保存失败并返回类型化错误（附"重建索引"的恢复提示），不向可能已损坏的存储继续写入。
- **依据**: #746/#752 already refuse to let governed state be silently lost; writing a
  partial or unverifiable document as "the saved state" is the same class of loss with a
  worse failure mode (a plausible-looking file). Reading (b) keeps writing and only marks
  the payload degraded — a degraded mark on data the user believes is complete is weaker
  than a refusal.
- **对外可见**: `WorkspaceService::saveStoreAs` on a failed live snapshot (or an
  incomplete governed-state scan mid-save) returns false, CLOSES the store, and reports a
  typed failure via `lastSaveFailure()` naming the rebuild-index recovery; `toProjectJson`
  classifies scan-incomplete documents via `lastSerializationComplete()` and never
  promotes a partial document to the downgrade-guard cache.
- **回退**: reading (b) = keep the snapshot attempt, write whatever the scan produced, and
  mark the payload degraded instead of closing. Tests: `test_contract_rulings_w1_data`
  ("EN-29-F09: …").
- **边界**: the mid-save refusal inside `DataProjectSerializer::write` (out of this
  track's write scope) still routes through the documented #746 cached-document path;
  the in-scope contract above covers the save path this layer owns. Recorded as
  out-of-scope follow-up in the PR body.

### 2 · X-EN-06-F15 (SourceKey identity) — conditional (a)

- **读法**: 仅当 `authConfigId` 非空时把它纳入 SourceKey：无认证的描述符身份不变（旧工程连续），有认证的按认证身份拆分。
- **依据**: two different credentials on one URL are two different data planes (correctness);
  the empty-auth identity is unchanged byte-for-byte, so already-persisted auth-less
  projects keep their dedup identity (no migration). Unconditional (b) keeps the
  wrong-credential reuse bug.
- **对外可见**: descriptors differing only in a non-empty auth binding no longer dedup
  into one asset; descriptors without an auth binding dedup exactly as before. The
  persisted identity string (`CatalogRecordStore::sourceKeyOf`) mirrors the same rule.
- **回退**: reading (b) = revert `SourceKey`/`sourceKeyOf` to the auth-less composition
  (the old assertions are recorded in the PR body's assertion table). Tests:
  `test_contract_rulings_w1_data` + the flipped `test_data_manager` /
  `test_data_source_providers` cases.

### 3 · EN-20-F11 (WMS response-body caps) — GetMap (b), FeatureInfo (a), GetLegend (a), GetTile documented

- **读法**: GetMap / GetTile 取 (b)（按 w×h×4×slack 推导上限并带 abort）；GetLegend / FeatureInfo 取 (a)（固定字节帽）。
- **依据**: the ledger row is stale for three of four surfaces — #2845/#2779 already
  shipped fixed caps with abort (GetMap 256 MiB, GetLegend 16 MiB, GetTile 64 MiB in the
  shared tile manager, capabilities 8 MiB); GetFeatureInfo was the genuinely uncapped
  surface. A derived cap only makes sense where a target image geometry exists (GetMap);
  a FeatureInfo answer has none, so its cap is fixed.
- **对外可见**: GetMap answers above the derived `w×h×4×2` bound (floor 256 MiB) abort at
  the receive stage; GetFeatureInfo answers abort above a fixed 64 MiB receive cap (typed
  log names the cap; the abort covers redirect hops). GetLegend/GetTile keep their
  existing fixed caps.
- **回退**: revert to fixed-only caps: delete the derived branch in
  `cacheReplyProgress` and the `enforceFeatureInfoReceiveCap` helper. GetTile's derived
  rework lives in `src/core/qgstiledownloadmanager.cpp` (out of this track's scope) and is
  recorded as follow-up. Tests: `test_contract_rulings_w1_wms`.

### 4 · EN-23-F07 (worker start wait) — reading (a)

- **读法**: (a) 保持同步；把 500 ms 的有界等待写成类型化结果，并用用例钉住超时路径。
- **依据**: every caller is synchronous today (initial spawn + crash restart); an async
  API would rewrite the crash-recovery contract for zero observed need. The bare bool hid
  refused-spawn vs timed-out-bound — the typed outcome keeps the sync contract and adds
  the diagnosability.
- **对外可见**: `PythonWorkerProcess::kStartWaitMs` names the bound;
  `lastStartOutcome()`/`lastStartError()` report {NotAttempted, Started, SpawnFailed,
  Timeout} after every attempt; the bool contract of `startWorker` is unchanged.
- **回退**: reading (b) = async start API (signature change + all callers + crash
  recovery) — a separate track. Tests: `test_contract_rulings_w1_python`
  (SpawnFailed and Started pinned; the Timeout arm shares the same typed-outcome
  code path and is not deterministically failable within a bounded wait —
  recorded as a coverage note, review #3 F3).

### 5 · EN-23-F10 (embed-Python lane) — reading (a) as explicit whitelist

- **读法**: (a) 保留 opt-in 通道并在契约文档中列为显式白名单例外；加符号门禁。
- **依据**: the lane is build-opt-in (`SICNU_EMBED_PYTHON`, OFF by default), used by the
  embed-lane test targets and documented in ADR 0219; removing it would delete working
  functionality on a guess. The hard contract "the GUI does not embed Python" is enforced
  mechanically: the default-build host executable carries no `Py_Initialize` symbol.
- **对外可见**: unchanged build; a scripted ctest gate
  (`test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate`) fails any default build that
  links CPython into the host; the embed lane stays a DOCUMENTED whitelist exception.
- **回退**: reading (b) = delete the embed lane (src/python/qgis_python.cpp + the lane
  wiring) — a functionality removal the maintainer can order separately. Gate test:
  `tests/support/py_embed_symbol_gate.py`.

### 6 · EN-24-F04 (parameter bounds) — descriptor-first validation at the plugin boundary

- **读法**: host 侧契约优先（描述符的 `maximum` 为准并先校验）；插件侧 clamp 作为纵深保留。
- **依据**: the host-side operator framework already REJECTS out-of-declared-range
  parameters (`rs_param_validation`); the plugin boundary silently accepted them because
  the declared schema never reached the wire contract. Until the IPC carries schemas
  (out of scope), the declared descriptor is still the authority — enforced BEFORE the
  operator function runs, at the boundary plugin.py owns.
- **对外可见**: `py:` operators declared with schema bounds reject out-of-range numeric
  parameters with a typed ValueError naming the bound; in-range behavior (and the
  plugin's own clamps) unchanged.
- **回退**: the other reading (plugin clamp wins) = drop the pre-run validation from
  plugin.py's execute wrapper. Tests: `test_contract_rulings_w1_python`
  (EN-24-F04 case) + `tests/support/plugin_schema_first_check.py`.

### 7 · EN-16-P3-10 (open-phase error taxonomy) — expand taxonomy

- **读法**: 扩 taxonomy：open 阶段的传输类失败按**类型化重探测**归为 unreachable，其余保持 OpenFailed。
- **依据**: "fail" (structurally not a COG) and "unreachable" (could not reach) are
  different badge states with different user actions; an open-phase connection reset
  reporting "fail" lied about the cause. GDAL has no structured network category on every
  supported version, and its error TEXT is not evidence: the open runs inside
  `validateCog`'s quiet handler (the stream is swallowed, the last-error slot is
  overwritten by the driver probes), and a `/vsicurl/` open path made a text matcher read
  the path scheme itself as transport (the first test-wave implementation matched
  `"curl"` inside `"vsicurl"` — a merely-unopenable origin would have been badged
  unreachable). The only trustworthy evidence is asking the origin again: a bounded
  64 KiB ranged GET through `probeRemote` on the same budgets and policy as the first
  probe. Typed transport failure (NetworkError/Timeout/NotFound) or an HTTP error status
  → unreachable; a complete answer → the origin is healthy and the failure is structural
  → fail.
- **对外可见**: `validateCogRemote` reports `unreachable` (reason names the structural
  open and the re-probe's typed cause) when the open fails on a transport-class error;
  structural failures on a reachable origin stay `fail`. The re-probe costs one bounded
  request on the open-failure path only.
- **回退**: 维持现状 = collapse the catch back to a single `fail` mapping. Tests:
  `test_contract_rulings_w1_geo` (EN-16-P3-10 transport case + the reachable-origin
  negative case).

### 8 · EN-17-F07 (authority-less WKT) — reading (a)

- **读法**: (a) 保留 CrsInfo 并做语义比较，不丢弃合法的无权威 WKT。
- **依据**: an authority-labeled CRS is a labeling convenience, not the CRS itself;
  dropping legitimate WKT made every authority-less asset set unbuildable. Semantic
  identity: labeled CRSs compare by authid; an unlabeled WKT's identity is its own text;
  labeled-vs-unlabeled mixes refuse typed (equivalence without an authority is a guess —
  the layer's own never-guess rule).
- **对外可见**: authority-less WKT assets negotiate valid cubes (grid.crs.valid=true,
  authid empty, WKT retained in CrsInfo); the CRS guards compare semantic identities, so
  a labeled asset no longer slips past an unlabeled grid CRS.
- **回退**: reading (b) = restore `crs.valid = !negotiatedAuthid.empty()` and the authid
  string guards. Tests: `test_contract_rulings_w1_geo` (EN-17-F07 case).
- **后续**: a true OSRIsSame-based equivalence (labeled ↔ unlabeled) needs a Crs API
  addition (out of scope) and would relax the mixed-set refusal — recorded as follow-up.

### 9 · EN-17-F08 (descriptor JSON) — round-trip fidelity + explicit export variant

- **读法**: 持久化用例保持原样 path（往返保真）；对外导出走显式的脱敏变体。
- **依据**: the header declares toJson/fromJson as the workspace/temporal-seam contract
  (exact round trip); redacting inside toJson would corrupt persistence. Export surfaces
  get a named variant instead.
- **对外可见**: `MultidimCubeDescriptor::toExportJson()` — the toJson document with the
  path replaced by the credential-masked display form; toJson unchanged.
- **回退**: the other reading (redact in toJson) breaks the round-trip contract and its
  tests. Tests: `test_contract_rulings_w1_geo` (EN-17-F08 case).
- **后续**: rewire the export surfaces (query_planner describe staging) to toExportJson —
  out of this track's write scope.

### 10 · EN-18-F04 (stale handle across generations) — reading (a), scoped to the latched-size hazard

- **读法**: (a) 跨 generation 的旧句柄返回类型化失败。
- **依据**: bounds computed from a superseded generation's size silently clip or extend
  reads — wrong bytes, not an error. The mid-read restart (bounded, re-anchored to the
  new generation) stays: it never serves blended content and is the tested adoption path.
- **对外可见**: a handle whose LATCHED size belongs to a superseded generation fails
  Read/Seek_END with `CPLError(CPLE_FileIO)` / typed `GeoError(NetworkError)` naming
  "superseded content generation"; handles without a latched size keep the bounded
  adoption semantics.
- **回退**: reading (b) = drop the latched-size generation check (keep serving with the
  warning). Tests: `test_contract_rulings_w1_geo` (EN-18-F04 case).

### 11 · UI3-02-F06 (clipboard paste vs untransformable features) — reading (b)

- **读法**: (b) 跳过该要素，并在粘贴结果中明确告知跳过了几条——绝不静默写入错误坐标系；同步更新 #2316 所述契约的文档。
- **依据**: pasting source-CRS coordinates into a destination layer is a silent spatial
  misplacement (worse than losing one feature); the post-hoc count warning fixed the
  silence but not the misplacement. The clipboard keeps the full source set, so a later
  paste into a compatible destination still sees every copied feature.
- **对外可见**: `transformedCopyOf` erases untransformable features (never returns
  untransformed geometry) and reports the skip count via the message bar AND the message
  log (the paste surface stays observable offscreen).
- **回退**: reading (a) = restore the degrade-and-continue loop (the old source markers
  are recorded in the PR body's assertion table). Tests:
  `test_contract_rulings_w1_app` (UI3-02-F06 case) + the updated `test_a2_w2` pins.

### 12 · UI3-02-F13 (autosave cadence) — reading (b), bounded

- **读法**: (b) 自适应退避：写耗时超预算时拉长有效间隔并设上限，偏离用户配置值时通知用户；(c) 后台快照写记为后续 track。(c) 已由 ADR 0226 落地（track autosave-background-write-202701，2027-01）：界面线程只承担序列化，落盘在 `AutosaveWriter` 工作线程完成。
- **依据**: a >2 s GUI-thread freeze every interval on large projects is a product
  defect the post-hoc notification only documents; stretching the interval trades
  cadence for responsiveness, with a hard cap (≤ 8 × configured, never below it) and a
  two-in-budget-writes return so the deviation is temporary and announced. Reading (c)
  needs a thread-safe project snapshot design — a separate track.
- **对外可见**: the effective autosave interval = configured × backoff factor after
  over-budget writes (factor 1→2→4→8, capped); every stretch/return notifies the user;
  the configured `preferences/session/autosaveIntervalSec` contract is unchanged on disk.
- **回退**: reading (a) = delete the backoff application (the machine + wiring tests
  fail); reading (c) = the follow-up track. Tests:
  `test_contract_rulings_w1_app` (UI3-02-F13 case).

### 13 · cn_products band alias layer (needs-domain-ruling) — implement with revisable table

- **读法**: 实现别名解析层：已知别名映射到官方波段，未知编号降级 `unknown`；不对官方编号形态作任何断言，文档写明"别名表可随官方文档修订"。
- **依据**: the CBERS-4 divergence (INPE sidecars number bands 1..N locally; the
  registry inventory is official B5–B8 / B13–B16) is recorded fact; local ids that map
  onto an official band resolve; anything else degrades to the reported unknown note.
  The mapping is positional and provenance-annotated — no official numbering form is
  asserted anywhere else.
- **对外可见**: `cnBandRoleTable` carries alias rows (role + roleReason naming the alias
  and its revisability); the import path resolves local-numbered sidecars to official
  roles; sensors without alias rules keep the 1:1 registry projection.
- **回退**: remove `kCnBandAliasRules` + the projection block — the registry-only
  behavior returns. Tests: `test_contract_rulings_w1_geo` (cn-band-aliases case).

## Consequences

- Each entry's other reading is named above with its revert surface — a maintainer veto
  is a code change scoped to one entry, not a redesign.
- Follow-ups recorded: #1 serializer-side mid-save refusal (out of scope),
  #3 GetTile derived cap (src/core), #8 OSRIsSame equivalence API + the
  offline mirror index carrying WKT (mirror records `epsg` only, so the
  semantic ruling applies to the probed path — review F10), #9 export-surface
  rewiring, #12 (c) background snapshot write.
- Review #2 (adversarial) dispositions: F1/F2 (P0, test build/assertion) fixed;
  F3 (P1, alias rows leaking into the registry-fallback band inventory)
  fixed via `CnBandSpec::isAliasRow` + a skip in satellite_products' fallback;
  F4–F9/F11–F13 fixed; F10/F14 recorded as notes above and in the evidence.
