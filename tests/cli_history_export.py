#!/usr/bin/env python3
"""cli_history_export.py — GOAL 05 WP B: `history export` / `history prune`
e2e over the REAL command functions + the REAL ADR 0211 envelope writer
(via cli_history_export_fixture; the argv dispatch branch landed in the
GOAL 01 wiring follow-up and is pinned over the real sicnu_geo_rs_cli by
tests/test_cli_history_dispatch.cpp — the fixture continues to substitute
only the argv dispatch for this command-body contract).

    usage: cli_history_export.py <fixture-binary> <fixture-db>

Checked families (gate: export × 成功/格式/用法错误/筛选/脱敏 · prune ×
dry-run 不删/--apply 执行/--older-than/--apply+dry-run 冲突/固定豁免):
  export  usage errors (missing --format / unknown format / missing --out /
          missing target / nonexistent target / missing store) + success
          (json + csv files on disk, rows count), list-filter subset
          (--status), path redaction (no absolute paths in either format)
  prune   dry-run default (candidates listed, store unchanged), explicit
          --dry-run, --older-than parsing, --apply executes (deleted count,
          rows gone from the store), pinned rows survive --apply
"""
import csv
import json
import os
import sqlite3
import subprocess
import sys
import tempfile

EXIT_OK = 0
EXIT_INVALID_INPUT = 6

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_fixture(binary, *args):
    proc = subprocess.run(
        [binary, *args, "--json"], capture_output=True, text=True, timeout=240
    )
    envelope = None
    for line in proc.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            try:
                envelope = json.loads(line)
            except json.JSONDecodeError:
                pass
    return proc.returncode, envelope, proc.stdout, proc.stderr


def main():
    if len(sys.argv) < 3:
        print("usage: cli_history_export.py <fixture-binary> <fixture-db>")
        return 2
    fixture = os.path.abspath(sys.argv[1])
    db = os.path.abspath(sys.argv[2])
    if not os.path.exists(fixture):
        print(f" FAIL fixture binary missing: {fixture}")
        return 1
    if not os.path.exists(db):
        # Self-contained local runs: the ctest fixture normally seeds this.
        seed = subprocess.run([fixture, "seed", db], capture_output=True,
                              text=True, timeout=120)
        if seed.returncode != 0 or not os.path.exists(db):
            print(f" FAIL seeding fixture db failed: {seed.stderr}")
            return 1

    workdir = tempfile.mkdtemp(prefix="cli-history-export-")
    out_json = os.path.join(workdir, "export.json")
    out_csv = os.path.join(workdir, "export.csv")

    # ── export: usage errors ────────────────────────────────────────────
    code, env, _, _ = run_fixture(fixture, "export", db, "--out=" + out_json)
    check("export missing --format exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(fixture, "export", db, "--format=xml", "--out=" + out_json)
    check("export unknown format exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(fixture, "export", db, "--format=json")
    check("export missing --out exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(fixture, "export", "--format=json", "--out=" + out_json)
    check("export missing target exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(
        fixture, "export", db + ".ghost", "--format=json", "--out=" + out_json
    )
    check("export nonexistent target exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(fixture, "export", "--format=json", "--out=" + out_json)
    check("export envelope names the family", (env or {}).get("command") == "history", str(env))

    # ── export: success, both formats ───────────────────────────────────
    code, env, _, _ = run_fixture(fixture, "export", db, "--format=json", "--out=" + out_json)
    check("export json exits 0", code == EXIT_OK, f"exit={code}")
    check("export json envelope ok", (env or {}).get("ok") is True, str(env))
    rows = (env or {}).get("data", {}).get("rows", -1)
    check("export json reports rows", isinstance(rows, int) and rows > 0, str(env))
    check("export json file exists", os.path.exists(out_json))
    document = json.load(open(out_json)) if os.path.exists(out_json) else {}
    check("export json schema", document.get("schema") == "sicnu.run-history-export/1",
          str(document.get("schema")))
    record_ids = [r.get("executionId") for r in document.get("records", [])]
    check("export json carries records", len(record_ids) == rows, str(record_ids))
    serialized = json.dumps(document)
    check("export json paths are basename-reduced", "/data/fixtures" not in serialized)
    check("export json keeps credentials redacted", "hunter2" not in serialized)

    code, env, _, _ = run_fixture(fixture, "export", db, "--format=csv", "--out=" + out_csv)
    check("export csv exits 0", code == EXIT_OK, f"exit={code}")
    csv_text = open(out_csv).read() if os.path.exists(out_csv) else ""
    check("export csv has a header row", csv_text.startswith("executionId,algorithmId"),
          csv_text[:80])
    # csv.reader is quote-aware: logTail cells may embed newlines, so a
    # raw newline count would misreport (review 2-P3).
    csv_rows = list(csv.reader(csv_text.splitlines()))
    check("export csv rows match json", len(csv_rows) - 1 == rows,
          f"csv={len(csv_rows) - 1} json={rows}")
    check("export csv ids match json",
          all(rid in csv_text for rid in record_ids if rid), str(record_ids))
    check("export csv paths are basename-reduced", "/data/fixtures" not in csv_text)

    # ── export: filter subset ───────────────────────────────────────────
    out_filtered = os.path.join(workdir, "filtered.json")
    code, env, _, _ = run_fixture(
        fixture, "export", db, "--format=json", "--out=" + out_filtered, "--status=completed"
    )
    check("export with filter exits 0", code == EXIT_OK, f"exit={code}")
    filtered = json.load(open(out_filtered)) if os.path.exists(out_filtered) else {}
    statuses = {r.get("status") for r in filtered.get("records", [])}
    check("export filter narrows", statuses == {"completed"}, str(statuses))

    # ── prune: dry-run default ──────────────────────────────────────────
    before = sqlite3.connect(db).execute(
        "SELECT COUNT(*) FROM sicnu_run_record").fetchone()[0]
    code, env, _, _ = run_fixture(fixture, "prune", db)
    check("prune dry-run exits 0", code == EXIT_OK, f"exit={code}")
    data = (env or {}).get("data", {})
    check("prune dry-run mode", data.get("mode") == "dry-run", str(data.get("mode")))
    check("prune plan schema", data.get("schema") == "sicnu.run-history-prune-plan/1",
          str(data.get("schema")))
    candidates = data.get("candidates", [])
    check("prune dry-run lists candidates", isinstance(candidates, list), str(data))
    after = sqlite3.connect(db).execute(
        "SELECT COUNT(*) FROM sicnu_run_record").fetchone()[0]
    check("prune dry-run deletes nothing", after == before, f"{before} -> {after}")
    check("prune dry-run never emits deleted", "deleted" not in data, str(data.get("deleted")))

    code, env, _, _ = run_fixture(fixture, "prune", db, "--dry-run")
    check("prune explicit dry-run exits 0", code == EXIT_OK, f"exit={code}")
    check("prune explicit dry-run deletes nothing",
          sqlite3.connect(db).execute("SELECT COUNT(*) FROM sicnu_run_record").fetchone()[0]
          == before)

    code, env, _, _ = run_fixture(fixture, "prune", db, "--older-than=abc", "--apply")
    check("prune bad --older-than exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
    code, env, _, _ = run_fixture(fixture, "prune", db, "--dry-run", "--apply")
    check("prune --apply --dry-run conflict exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

    # ── prune: --apply honours the plan and the pin exemption ───────────
    # The fixture seeds exactly one old unpinned row (task-old-completed),
    # one old pinned row and two recent rows. Leave that candidate unpinned
    # here: pinning it before --apply would make the destructive path a no-op
    # and turn this end-to-end test vacuous.
    code, env, _, _ = run_fixture(fixture, "prune", db, "--older-than=90", "--apply")
    check("prune apply exits 0", code == EXIT_OK, f"exit={code}")
    deleted = (env or {}).get("data", {}).get("deleted")
    check("prune apply deletes the old unpinned candidate", isinstance(deleted, int) and deleted >= 1,
          str(env))
    conn = sqlite3.connect(db)
    remaining_count = conn.execute("SELECT COUNT(*) FROM sicnu_run_record").fetchone()[0]
    old_candidate_left = conn.execute(
        "SELECT COUNT(*) FROM sicnu_run_record WHERE execution_id = 'task-old-completed'"
    ).fetchone()[0]
    old_unpinned_left = conn.execute(
        "SELECT COUNT(*) FROM sicnu_run_record WHERE pinned_at_ms <= 0 "
        "AND finished_at_ms < (strftime('%s','now') * 1000 - 90 * 86400000)"
    ).fetchone()[0]
    pinned_left = conn.execute(
        "SELECT COUNT(*) FROM sicnu_run_record WHERE pinned_at_ms > 0").fetchone()[0]
    conn.close()
    check("prune apply removed exactly the candidates",
          isinstance(deleted, int) and remaining_count == before - deleted,
          f"remaining={remaining_count} before={before} deleted={deleted}")
    check("prune apply removed the seeded candidate row", old_candidate_left == 0,
          str(old_candidate_left))
    check("prune apply leaves no old unpinned row", old_unpinned_left == 0,
          str(old_unpinned_left))
    check("prune apply keeps pinned rows", pinned_left >= 1, str(pinned_left))

    print()
    if failures:
        print(f"FAILED {len(failures)} checks:")
        for failure in failures:
            print(f"  - {failure}")
        return 1
    print("cli_history_export: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
