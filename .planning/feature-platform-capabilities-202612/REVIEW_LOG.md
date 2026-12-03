# REVIEW_LOG — feature-platform-capabilities-202612

Populated in Phase 7. Three independent reviews: subagent #2 (adversarial), subagent #3 (standards/spec), plus main-agent inline fallback if either fails. Findings table format:

| ID | Reviewer | Severity (P0–P3) | Area | Finding | Status (open/fixed/justified) | Resolution |
| --- | --- | --- | --- | --- | --- | --- |
Reviewer #3 — standards/spec review (read-only subagent; AGENTS.md four principles, ui-architecture contracts, write scope, completion gates, test quality, naming, i18n). Verdict: P0=0 P1=1 P2=3 P3=5.

| ID | Reviewer | Severity | Area | Finding | Status | Resolution |
| --- | --- | --- | --- | --- | --- | --- |
| R3-1 | #3 | P1 | gates | PR_BODY claims reviews recorded in REVIEW_LOG while the log was still template-only (timing: reviews not yet done at review time) | fixed | REVIEW_LOG populated with #3 + #2 rows and the inline review; gate grep now meaningful |
| R3-2 | #3 | P2 | scope | cog_validator env seam exceeds WP D letter ("仅新增 range 校验入口") — flagged for explicit sign-off | justified | D-010 records the seam (STAC precedent); #3 signed it off as additive/behavior-preserving; D-015 records the sign-off |
| R3-3 | #3 | P2 | scope | main_window.h (+2 dock pointers) and src/geospatial/CMakeLists.txt (+5 registrations) outside enumerated lists, unrecorded | justified | mechanically required, purely additive; recorded as D-015 |
| R3-4 | #3 | P2 | YAGNI | runtime dialog rendered a permanently empty "First delta" column (TraceEvent has no such field) | fixed | column dropped (D-016); obs suite re-run 4/4 |
| R3-5 | #3 | P3 | tests | test_mcp_prompts required-slot refusal could pass vacuously if the picked descriptor had only optional slots | fixed | firstDescriptorWithRequiredSlot + unconditional -32602 + message assert; prompts suite re-run 5/5 |
| R3-6 | #3 | P3 | tests | OneShotJsonServer accept() has no timeout; pi spawn canary skips functional tests on hostile hosts | justified | loopback accept cannot block indefinitely in practice (probe always connects; bounded by kernel timeouts upstream); the canary is deliberate portability discipline from the shared fake-server precedent — recorded |
| R3-7 | #3 | P3 | scope | in-scope support hunks (initialize broadcast, constants, claimedPiNames, DOCTOR_CHECKPOINT hooks) not recorded as scope notes | justified | recorded as D-015 |
| R3-8 | #3 | P3 | i18n | "Data Doctor" translated 数据体检 (new dock) vs 数据诊断 (pre-existing RsJobPanel) — two names for one feature | fixed | unified to the pre-existing 数据诊断; freshness gate re-run PASS |

Gate: after Phase 8, `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` = 0.

Reviewer #2 — adversarial review (read-only subagent; thread lifecycle, QObject cross-thread, dock destruction, prompts injection/pagination/redaction, STAC network thread, sidecar fabrication, runBatch). Verdict: P0=0 P1=2 P2=3 P3=7. Area verdicts: pool semantics otherwise correct (ownerKey capture, tombstone, generation-equality landing), cross-thread clean, docks clean, prompts otherwise clean (pagination edges, redaction coverage, no path leakage by construction), SSRF default-blocked, sidecar bijection 50/50 verified, runBatch cancellation honesty verified.

| ID | Reviewer | Severity | Area | Finding | Status | Resolution |
| --- | --- | --- | --- | --- | --- | --- |
| R2-1 | #2 | P1 | STAC network | hide() did not stop in-flight COG work — cancel() only killed the landing; comment/claims said "stops workers" | fixed | `CogRemoteOptions::cancelled` hook: validateCogRemote polls at entry/post-probe/pre-structural (state "cancelled", never a badge); dialog wires isStale via GUI-thread ownerKey; comments state the truth (in-flight reads bounded by per-request timeouts) |
| R2-2 | #2 | P1 | STAC badge | superseded/canceled generations left rows at "checking" forever (stale landing dropped silently) | fixed | stale landing now writes the terminal "—" badge ("no verdict for this row"); hide test updated and re-run green |
| R2-3 | #2 | P2 | STAC budget | "one asset ≤ 20 s" enforced on the probe only; structural phase is N × per-request-bounded reads, no per-asset wall clock | justified | kernel validateCog has no internal cancel/deadline seam (out of write scope); per-request timeouts bound reads in the default guarded process; comments + EVIDENCE state exactly that (D-017) |
| R2-4 | #2 | P2 | doctor budget | 30 s budget and cancel are phase-boundary-only; the inspect phase sits between checkpoints; "m_busy never clears" scenario | justified | boundary semantics disclosed in data_doctor_batch.h; dialog comment reworded; the m_busy lockout path is unreachable (a new examination cannot start while busy, and every started batch lands — canceled landings are accepted per D-011) |
| R2-5 | #2 | P2 | sidecar | raster_statistics notes claimed "per-zone" + tag "zonal" — implementation loops bands only | fixed | notes → per-band statistics report; zonal tag dropped; provider source verified |
| R2-6 | #2 | P3 | threading | marshalTo(self.data(), …) reads a QPointer on the pool thread — narrow TOCTOU vs GUI-thread destruction | justified | matches the reviewed form as practiced (va_source.cpp, histogram_widget.cpp precedent); recorded as accepted-risk note (S3 ownerKey discipline used for all isStale reads) |
| R2-7 | #2 | P3 | prompts | multi-line recipe fields could forge "Steps:"-style sections in the render | fixed | singleLine() collapses newlines in title/description/intent; argument echoes stay verbatim (D-007 client-owned content) |
| R2-8 | #2 | P3 | sidecar | otb_segmentation named modes that do not exist ("edm") | fixed | corrected to the real enum meanshift/watershed/mprofiles/cc |
| R2-9 | #2 | P3 | sidecar | gdalwarp claimed cutline-clip/resample beyond the TARGET_CRS/EXTENT/EXTRA surface | fixed | notes corrected; EXTRA passthrough named |
| R2-10 | #2 | P3 | doctor UI | timeout items were labeled severity "cancelled" | fixed | severity column shows the item's real state; "timeout" translated (lupdate + freshness PASS) |
| R2-11 | #2 | P3 | prompts | prompts/list lacked the typed exception mapping prompts/get has (jsoncpp LogicError on hostile recipe fields) | fixed | same try/catch mapping added to the list branch |
| R2-12 | #2 | P3 | STAC cap | "≤4 outstanding" not implemented (pool's 2 workers met it incidentally); test assertion vacuous | fixed | honest bound stated in the comment (pool workers 2 ≤ GOAL cap 4); test asserts the deterministic schedule count (in-flight == 3) instead |

Inline review (main agent) — verified R2-1/R2-2 fix semantics line-by-line (boundary cancel cannot fire between phases; stale-badge write is bounded by the table's row-count guard), confirmed OneShotJsonServer RAII closes listener+client and joins the thread (no fd leak), and re-ran every affected gate after the fixes (29/29 + i18n/theme 5/5 + pi 93/0 + sidecar gates green).
