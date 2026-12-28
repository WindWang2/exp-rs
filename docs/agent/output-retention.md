# Generated-output retention: state machine, rules and audit

Outputs management track (GOAL 05 / WP-E). Retention defines how generated
outputs age out — as an EXPLICIT evaluation, never an automatic startup
sweep: nothing is deleted on launch, and no timer runs. The surfaces expose
"evaluate now" and dry-run only (`outputs purge --temp [--dry-run]` in the
CLI; the preferences page supplies the rules).

## State machine

```
temp → committed → archived
                    ↘ orphaned (backing file vanished; the record stays)
```

- `temp` — pre-publish staging or task-scope temporary outputs
  (`PersistencePolicy::TaskTemporary`).
- `committed` — published, governed assets. **Never auto-deleted.**
- `archived` — moved into the retention scope by an explicit transition
  (`sicnu::outputs::applyRetentionTransition`, temp → archived only).
- `orphaned` — evaluation found the record's file missing. The record is
  kept and the finding is reported (`MarkOrphaned`); retention never
  silently deletes records.

Core: `src/processing/framework/output_retention.{h,cpp}` (Qt-free, pure
evaluation, bounded O(n log n) for ≤ 10,000 records).

## Rules (defaults from the Generated Outputs preferences page)

| Key | Default | Meaning |
| --- | --- | --- |
| `preferences/outputs/retentionDays` | 7 | temp/archived older than this become purge candidates; 0 = age purging off |
| `preferences/outputs/quotaMB` | 0 | combined budget over non-committed outputs; 0 = quota off; when exceeded, oldest temp/archived unreferenced records purge first |
| `preferences/outputs/defaultDownloadDir` | (empty) | prefill for export destinations |

Hard protections (enforced in `evaluateRetention`, not configurable):
committed records keep (`committed-protected`); lineage-referenced records
keep (`lineage-referenced`); orphaned records mark (`file-missing`). The
lineage fact is stamped from the workspace store before evaluation — it is
independent of file existence, so an orphaned-but-referenced record is
still protected.

## Evaluation surface (`outputs purge --temp`)

`outputs purge --temp [--dry-run]` is the production caller of
`evaluateRetention`: it reads the rules from the preferences above, stamps
lineage references, evaluates, and reports the plan (`rule`, candidates
with reasons, `kept`, `markedOrphaned`). `--temp` scopes the APPLIED sweep
to temp-state purge candidates — archived purge candidates are reported
(`archivedPurgeCandidates`) but never touched by `--temp`; sweeping them is
a future explicit scope. `--dry-run` prints the plan and audits nothing.
Cross-process note: leases are in-process, so an applied purge cannot see a
desktop session holding the project — run it while the project is closed
elsewhere.

## Audit trail

Every APPLIED retention run appends an audit record with schema
`sicnu.retention-record/1` to the workspace governance audit trail
(`WorkspaceService::audit` → `GovernanceStore::appendAudit`; actor
`retention`, action `outputs.retention`):

```json
{"schema":"sicnu.retention-record/1","evaluatedAt":1764723456789.0,
 "dryRun":false,"actor":"cli","kept":3,"archived":0,"purged":2,
 "markedOrphaned":1,"totalBytes":5242880.0,"failed":["asset-x: …"]}
```

`evaluatedAt` is epoch **milliseconds** written as a JSON double and read
back to `qint64` (`retention_records.h` documents the convention; the
round trip is precision-tested). `failed[]` lists files whose deletion
failed — the sweep continues, the failure is surfaced, and the catalog never
points at a deleted file. Dry-run evaluations are NOT audited (they are pure
plans).

## Reading records back

`RetentionRecord::tail(service, limit)` walks the newest audit entries and
returns the retention-shaped ones (newest first).

## Where retention runs

| Surface | Action |
| --- | --- |
| CLI | `outputs purge --temp [--dry-run]` (see `docs/cli/outputs.md`) |
| Preferences | the Generated Outputs page configures the rules only — configuration is never a schedule |
| Dock / tools | listing surfaces the state; discard stays user-confirmed and reference-guarded |
| Data Doctor | the examination summary carries a recoverable-temp-products hint line (Outputs phase-5, see below) |

## Structured evaluation output & the recoverable-space hint (Outputs phase-5, GOAL 05 五期 / WP-D)

`evaluateRetention` stays a pure plan; the surfaces read two numbers it does
not carry through pure helpers next to it:

- `retentionTempStats(plan)` — the temp-state breakdown (`tempCount` /
  `tempBytes`) plus the **recoverable** set (temp records the plan marks
  Purge, `recoverableCount` / `recoverableBytes`). This is what the Data
  Doctor's examination summary line reports:
  `Recoverable temp products: N item(s) / X MiB` (评估 ≤ 5 s；超时如实显示
  "evaluation timed out"；纯 dry-run，从不删除).
- `retentionEvalDelta(records, state)` + `load/saveRetentionEvalState` —
  "自上次评估以来新增的 temp 产物". The `sicnu.retention-eval-state/1`
  sidecar (`<storePath>.retention-eval-state.json`, the same store-adjacent
  convention as the archive ledger) carries only `lastEvaluatedAtMs`; a
  missing file means first evaluation (every temp record counts as new).
  The Data Doctor computes the delta with each examination and stamps the
  new timestamp afterwards; a malformed/foreign sidecar fails closed
  (delta skipped, nothing persisted).

## Tests

`ctest -R "test_output_retention|test_preferences_outputs"` — committed
protection, reference protection, quota order, orphan marking, the
temp→archived transition, the audit-record ms-precision round trip, and the
three preference keys' persistence. Startup non-automation is enforced by
`rg -n -i 'retention' src/app/main.cpp src/app/main_window.cpp` → 0 hits.
Phase-5 additions: temp stats + delta + sidecar round trip
(`test_output_retention`) and the Doctor summary hint
(`test_data_doctor_dialog`).
