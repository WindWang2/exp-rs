#!/usr/bin/env python3
"""cli_history.py — Run history center track (GOAL 04 / WP-C).

Drives the REAL sicnu_geo_rs_cli binary over `history list` / `history show`
against a sicnu.run-record/1 store seeded by cli_history_fixture. Exit codes
follow the ADR 0211 stable contract:

    usage: cli_history.py <cli-binary> <fixture-db>

Checked families (gate: list/show × 成功 / 筛选 / 用法错误 / --json):
  list    usage error (missing target / unknown subcommand / missing store /
          unreadable store) + success (records + count), filters (status /
          surface / limit), --json envelope shape
  show    usage error (missing --execution / unknown execution) + success
          (full record), --json envelope shape
"""
import json
import os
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


def run_cli(cli, *args):
    # --json rides AFTER the command word (the command parsers own their
    # option positions) and drives the ADR 0211 envelope; exit codes are
    # envelope-independent.
    proc = subprocess.run(
        [cli, *args, "--json"], capture_output=True, text=True, timeout=240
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
        print("usage: cli_history.py <cli-binary> <fixture-db>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    db = os.path.abspath(sys.argv[2])

    # ── list: usage errors ────────────────────────────────────────────
    code, envelope, out, err = run_cli(cli, "history", "list")
    check("list without target exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")
    check("list without target names the E-6 code",
          envelope and envelope.get("error_details", {}).get("code", "").startswith("E-6"),
          f"details={envelope and envelope.get('error_details')}")
    check("list without target keeps the envelope contract",
          envelope is not None and envelope.get("ok") is False
          and envelope.get("command") == "history" and envelope.get("api_version") == "3.0",
          f"envelope={envelope}")

    code, envelope, out, err = run_cli(cli, "history", "frobnicate", db)
    check("unknown subcommand exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")

    code, envelope, out, err = run_cli(cli, "history", "list", "/no/such/db.sqlite")
    check("missing db exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")

    # The history family never creates: a nonexistent store for an existing
    # project document is a usage error naming the resolution, and a corrupt
    # store file is unreadable input — both E-6 (reviews 2-P1-3 / 3-P2-3).
    with tempfile.TemporaryDirectory() as scratch:
        missing_project = os.path.join(scratch, "project.qgz")
        open(missing_project, "wb").close()  # project doc without a store
        code, envelope, out, err = run_cli(cli, "history", "list", missing_project)
        check("project without a governance DB exits E-6", code == EXIT_INVALID_INPUT,
              f"exit={code}")
        check("missing store names the hint",
              envelope and "establish run history" in str(envelope.get("error_details", {})),
              f"details={envelope and envelope.get('error_details')}")
        corrupt_db = os.path.join(scratch, "corrupt.governance.db")
        with open(corrupt_db, "wb") as handle:
            handle.write(b"this is not a sqlite database\n" * 8)
        code, envelope, out, err = run_cli(cli, "history", "list", corrupt_db)
        check("corrupt db exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")
        empty_db = os.path.join(scratch, "empty.governance.db")
        open(empty_db, "wb").close()
        code, envelope, out, err = run_cli(cli, "history", "list", empty_db)
        check("db without run-history schema exits E-6", code == EXIT_INVALID_INPUT,
              f"exit={code}")
        check("read-only open leaves an empty db empty", os.path.getsize(empty_db) == 0,
              f"size={os.path.getsize(empty_db)}")

    # ── list: success ─────────────────────────────────────────────────
    code, envelope, out, err = run_cli(cli, "history", "list", db)
    check("list exits 0", code == EXIT_OK, f"exit={code} err={err[:200]}")
    data = envelope.get("data") or {} if envelope else {}
    check("list returns three seeded records", data.get("count") == 3, f"count={data.get('count')}")
    records = data.get("records") or []
    check("list records are newest-first",
          [r.get("executionId") for r in records] == ["task-30", "task-20", "task-10"],
          f"ids={[r.get('executionId') for r in records]}")

    # ── list: filters ─────────────────────────────────────────────────
    code, envelope, out, err = run_cli(cli, "history", "list", db, "--status=failed")
    data = envelope.get("data") or {} if envelope else {}
    check("status filter narrows to the failed run",
          code == EXIT_OK and data.get("count") == 1
          and (data.get("records") or [{}])[0].get("algorithmId") == "rs:pca",
          f"count={data.get('count')}")

    code, envelope, out, err = run_cli(cli, "history", "list", db, "--surface=mcp")
    data = envelope.get("data") or {} if envelope else {}
    check("surface filter narrows to the mcp run",
          code == EXIT_OK and data.get("count") == 1
          and (data.get("records") or [{}])[0].get("executionId") == "task-30",
          f"count={data.get('count')}")

    code, envelope, out, err = run_cli(cli, "history", "list", db, "--limit=1")
    data = envelope.get("data") or {} if envelope else {}
    check("limit clamps the listing",
          code == EXIT_OK and data.get("count") == 1
          and (data.get("records") or [{}])[0].get("executionId") == "task-30",
          f"count={data.get('count')}")

    # ── show: usage errors + success ──────────────────────────────────
    code, envelope, out, err = run_cli(cli, "history", "show", db)
    check("show without --execution exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")

    code, envelope, out, err = run_cli(cli, "history", "show", db, "--execution=task-404")
    check("show of an unknown execution exits E-6", code == EXIT_INVALID_INPUT, f"exit={code}")
    check("unknown execution names the miss",
          envelope and "task-404" in str(envelope.get("error", "")),
          f"error={envelope and envelope.get('error')}")

    code, envelope, out, err = run_cli(cli, "history", "show", db, "--execution=task-20")
    check("show exits 0", code == EXIT_OK, f"exit={code} err={err[:200]}")
    record = (envelope.get("data") or {}).get("record") or {} if envelope else {}
    check("show returns the full record",
          record.get("executionId") == "task-20" and record.get("algorithmId") == "rs:pca"
          and record.get("status") == "failed" and record.get("surface") == "cli",
          f"record={record}")
    check("show timestamps kept millisecond precision",
          record.get("finishedAtMs") == 1766220019787, f"finishedAtMs={record.get('finishedAtMs')}")
    summary = record.get("paramSummary") or []
    sanitized = [p for p in summary if p.get("name") == "api_key"]
    check("show keeps the sanitized credential redaction",
          sanitized and sanitized[0].get("value") == "[redacted]",
          f"summary={summary}")

    print()
    if failures:
        print(f"{len(failures)} FAILURES")
        for failure in failures:
            print(f"  - {failure}")
        return 1
    print("all cli_history checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
