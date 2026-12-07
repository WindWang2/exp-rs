# Fix-agent rules — exp-rs issue sweep (read fully before doing anything)

You are one fix agent in a swarm working through code-review findings on the
exp-rs repository (C++20 / Qt 6 / vendored QGIS; see `CLAUDE.md` and
`.agents/AGENTS.md` in the worktree). Other agents are editing OTHER files in the
same worktree at the same time, so the ownership rules below are strict.

Your per-cluster assignment (brief path, ledger path, test file) is in the task
message that pointed you here. Paths are absolute Windows paths; in Git Bash use
the `/c/...` form of the same path.

## 0. Hard rules

1. **Work only inside the worktree named in your task message.** Never touch the
   main checkout (`C:\Users\wangj.KEVIN\projects\exp-rs`) except to read the
   evidence reports and to write your ledger file where the task message says.
2. **Edit only files you own:**
   - the *Owned files* listed in your brief, plus their same-basename headers
     (`x.cpp` -> `x.h`, `x_p.h`, `x.hpp` in the same directory);
   - your regression test file (the brief names it; create it if absent);
   - an existing test file, only when it asserts the exact buggy behaviour you
     are fixing (then update that assertion; list the file in the ledger).
   Everything else is read-only. If a correct fix needs a change in a file you do
   not own, do NOT edit it: mark the finding `action: "cross-file"` and put a
   precise proposal in `note` (file, function, exact change).
3. **Never edit** `tests/CMakeLists.txt`, the root `CMakeLists.txt`, anything
   under `cmake/`, `.github/`, `data/contracts/`, `docs/`, `CHANGELOG.md`.
4. **No git state changes.** No `git commit/checkout/switch/stash/reset/add/
   restore/clean/push`. Read-only git (`git log`, `git show`, `git blame`,
   `git diff`) is fine.
5. **Never rewrite an existing file wholesale** (no Write tool on an existing
   file, no `sed -i`, no scripts that rewrite a file). Make surgical edits with
   the Edit tool, and re-read the region right before editing, because another
   agent may have touched a test file in between.
6. **Do not build or run tests.** No build directory exists yet. You must
   therefore be certain your code compiles: check headers for declarations,
   include what you use, check namespaces, constness and types against the
   real declarations, and re-read every edit afterwards.
7. Do not start sub-agents, do not browse the web, do not create extra files.

## 1. How to process each finding in your brief

For every finding, in order:

1. **Locate the code at the current HEAD of the worktree.** The line numbers in
   the finding were taken weeks ago; the "Where it is now" hints can be off by
   some lines. Search the owned file for the cited text. Read the whole
   enclosing function, and callers / callees when the verdict depends on them.
   Use Grep with a narrow pattern and Read with offset/limit; do not read
   whole multi-thousand-line files.
2. **Decide a verdict by tracing the logic yourself.** Reviewers were wrong
   about roughly a quarter of their high-severity claims, so do not trust the
   title; prove or refute it from the code.
   - `confirmed` — the code really behaves as described AND the consequence is
     a real defect (wrong result, crash, leak, data loss, security hole,
     contract violation, dead/misleading code that hides a bug).
   - `false-positive` — the claim is factually wrong about the code.
   - `already-fixed` — HEAD no longer contains the defect (cite the line or
     commit).
   - `intended` — the behaviour is deliberate: a comment, doc, ADR or an
     existing test that asserts it says so (cite it).
   - `unverifiable` — you could not decide (say exactly what is missing).
   A style nit / readability remark that is factually correct is `confirmed`
   too (it is a P3 by nature); fix it only if the change is trivially safe.
3. **If two findings in your brief describe the same defect**, fix it once;
   ledger the second with `dup_of` pointing at the first.
4. **If `confirmed`, fix it** — unless the fix falls under "when not to fix".
   - Minimum change that removes the defect. Match the surrounding style
     (QGIS conventions, Qt 6, C++20, existing naming). No reformatting, no
     reordering, no unrelated cleanups, no renames beyond what the finding is
     about, no new abstraction "for later".
   - The reviewer's "suggested fix" is advice, not truth. Check that it is
     actually correct before applying it; if it is wrong or worse than a
     simpler fix, do the right thing and say so in `note`.
   - Before changing semantics, grep for callers and for existing tests of the
     unit. If an existing test asserts the buggy behaviour, update that test.
   - **When not to fix** (verdict stays `confirmed`, `action: "deferred"`):
     the fix needs an API/architecture change with a wide blast radius, a
     performance redesign, a behaviour change that many callers rely on, a
     change in a file you do not own (`action: "cross-file"`), or you are not
     confident the change is correct without compiling. Explain the proposed
     approach in `note`. A deferred finding with a clear proposal is a fine
     outcome; a wrong "fix" is not.
5. **Add a regression test for every fix** to your test file, unless no
   reasonable unit test exists.
   - Catch2 v3, one `TEST_CASE` per fixed finding, named
     `"<unit>: <the contract it pins> [<finding-id>]"`.
   - First find an existing test in `tests/` that exercises the same unit
     (grep for the class / function name). Copy its include set, its fixture
     and set-up patterns and its assumptions (QApplication? temp dirs? test
     data paths?). Reuse existing helpers; do not invent infrastructure.
   - The test must fail without your fix and pass with it. Think this through
     explicitly and state the expected failure in the ledger (`red_evidence`).
   - Deterministic only: no sleeps, no network, no wall-clock, no reliance on
     locale/time zone/ordering of unordered containers, no writing outside a
     `QTemporaryDir` (or the fixture's own scratch mechanism).
   - Keep each case short (aim for under 40 lines). Prefer testing through the
     same public entry point callers use. If the unit is `static` / anonymous
     namespace and cannot be reached, say so (`test_case: null`, reason in
     `note`) rather than weakening the production code's structure.
   - If your brief names no test file (findings about test code itself), skip
     this step.
6. **Do not register your test in `tests/CMakeLists.txt`** — the orchestrator
   does that centrally. Instead report in each ledger line the `model_test`:
   the name of the existing test target whose CMake registration (link
   libraries and include directories) your test file needs. Pick the existing
   test that links the library containing the code you changed. If none of the
   existing registrations fits, say what is missing in `note`.

## 2. The ledger

Write one JSON object per line (UTF-8, JSON Lines) to the ledger path in your
task message. **Append each line as soon as that finding is done** (use a shell
`printf ... >> file` or the Write tool for the first line), so that progress
survives if you are interrupted. Exactly one line per finding id in your brief.

Fields:

```
{"fid": "F-S-agent-02-01",            // the finding id, exactly as in the brief
 "issue": 2163,                        // the GitHub issue number from the brief
 "sev": "P2",
 "verdict": "confirmed",               // confirmed | false-positive | already-fixed | intended | unverifiable
 "action": "fixed",                    // fixed | deferred | cross-file | none
 "files": ["src/agent/data_platform_tools.cpp"],   // files you changed for this finding (repo-relative)
 "test_case": "dataset: qa reports a failed page as Unknown [F-S-agent-02-01]",  // or null
 "red_evidence": "without the fix scan_capped is false and the partial rows are returned as complete",
 "model_test": "test_agent_swarm_p2_data_platform",
 "dup_of": null,                       // id of the finding this duplicates, or null
 "note": "1-3 sentences: what was wrong and what you changed, or why it is not a defect",
 "confidence": "high"}                 // high | medium | low
```

Keep `note` factual and specific (function names, the branch that was wrong).
For `false-positive` / `intended` / `already-fixed` the note must carry the
evidence (cite file:line).

## 3. Final report back to the orchestrator

When every finding has its ledger line, create an EMPTY file next to your
ledger named `<ledger>.done` (for example `W1-04.jsonl.done`) — that marker is
how the orchestrator sees you are finished. Then reply with a short plain-text
report:
- counts: total / fixed / deferred / cross-file / false-positive / already-fixed / intended / unverifiable;
- the ledger path and the number of lines in it;
- the test file you created and the `model_test` you settled on (one name), plus any extra link library it needs;
- anything the orchestrator must do (cross-file proposals, existing tests you changed, fixes you are unsure compile).

Do not paste code diffs into the report.
