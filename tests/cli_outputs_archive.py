#!/usr/bin/env python3
"""cli_outputs_archive.py — Outputs management phase-3 (GOAL 05 三期 / WP-C).

Drives the REAL sicnu_geo_rs_cli binary over `outputs archive` and
`outputs restore` against the governed-project fixture built by
cli_outputs_fixture (shared CTest fixture, same pattern as cli_outputs /
cli_outputs_split). Exit codes follow the ADR 0211 stable contract.

Checked families:
  archive  usage error (no --dest / no selection / bad --older-than) +
           cold-dir-inside-asset-root refusal (exit 2) + dry-run (exit 0,
           nothing moved) + applied success (exit 0, files moved, ledger +
           manifest written) + `outputs list --state=archived` shows the
           overlay + `outputs verify <cold-dir>` passes
  restore  usage error (no --asset) + unknown asset (exit 6) + success
           (exit 0, file back at the original path, ledger row gone,
           list --state=archived no longer shows it)

    usage: cli_outputs_archive.py <cli-binary> <fixture-dir>
"""
import json
import os
import shutil
import subprocess
import sys

EXIT_OK = 0
EXIT_VALIDATION_FAILURE = 2
EXIT_EXECUTION_FAILURE = 3
EXIT_INVALID_INPUT = 6

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_cli(cli, *args):
    proc = subprocess.run([cli, *args], capture_output=True, text=True, timeout=240)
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
        print("usage: cli_outputs_archive.py <cli-binary> <fixture-dir>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    fixture_dir = os.path.abspath(sys.argv[2])
    project = os.path.join(fixture_dir, "outputs_fixture.qgs")
    if not os.path.exists(project):
        check("fixture exists", False, project)
        return 1

    # The cold dir must share a filesystem with the fixture: `outputs
    # archive` moves files with per-file atomic renames, and a cross-volume
    # rename is the documented failure case (GOAL default 2) — /tmp is a
    # different filesystem from the build tree, so the same-fs parent of
    # the fixture dir is used (still outside the governed store root).
    cold = os.path.join(os.path.dirname(fixture_dir), "cli-outputs-archive-cold")
    ledger = project + ".output-archive.json"
    # Test hygiene: the cold dir is THIS driver's scratch (re-created below);
    # a cold dir left over from a previous battery run would refuse the
    # applied archive as an "existing cold target" (E-6) and poison the run.
    shutil.rmtree(cold, ignore_errors=True)
    try:

        # ---------- usage errors ----------
        code, env, _, _ = run_cli(cli, "outputs", "archive", project, "--json")
        check("archive without --dest exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(cli, "outputs", "archive", project, "--dest=" + cold, "--json")
        check("archive without selection exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(
            cli, "outputs", "archive", project, "--dest=" + cold, "--older-than=-3", "--json"
        )
        check("archive with bad --older-than exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(cli, "outputs", "restore", project, "--json")
        check("restore without --asset exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(
            cli, "outputs", "restore", project, "--asset=ghost-asset", "--json"
        )
        check("restore unknown asset exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- selection via --execution ----------
        code, env, _, _ = run_cli(cli, "outputs", "list", project, "--json")
        check("list works", code == EXIT_OK and env, f"exit={code}")
        outputs = (env or {}).get("data", {}).get("outputs", [])
        check("fixture has outputs", len(outputs) > 0, f"outputs={len(outputs)}")
        if not outputs:
            return 1
        execution = outputs[0]["executionId"]
        target = next(
            (o for o in outputs
             if o["executionId"] == execution and o["state"] == "committed"
             and os.path.exists(o["path"])),
            None,
        )
        if target is None:
            # Fall back to the first live output of any execution.
            target = next((o for o in outputs if o["state"] == "committed"
                           and os.path.exists(o["path"])), None)
        check("found a committed live output", target is not None)
        if target is None:
            return 1
        asset_id = target["assetId"]
        original_path = target["path"]
        # Order-independent (same contract as cli_outputs_publish): archive
        # the execution that OWNS the live target. outputs[0] can belong to
        # an orphan whose file the cli_outputs family already deleted —
        # archiving outputs[0]'s execution would then be "no archivable
        # outputs" (E-6) purely on fixture record ordering.
        execution = target["executionId"]

        # ---------- containment refusal ----------
        inside_dest = os.path.join(fixture_dir, "inside-cold")
        code, env, _, _ = run_cli(
            cli, "outputs", "archive", project,
            "--execution=" + execution, "--dest=" + inside_dest, "--json",
        )
        check("cold dir inside asset root exits 2", code == EXIT_VALIDATION_FAILURE,
              f"exit={code} error={(env or {}).get('error', '')}")

        # ---------- dry-run ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "archive", project,
            "--execution=" + execution, "--dest=" + cold, "--dry-run", "--json",
        )
        check("dry-run exits 0", code == EXIT_OK,
              f"exit={code} error={(env or {}).get('error', '')}")
        check("dry-run reports dryRun", (env or {}).get("data", {}).get("dryRun") is True)
        check("dry-run moves nothing", os.path.exists(original_path), "original moved by dry-run")

        # ---------- applied archive ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "archive", project,
            "--execution=" + execution, "--dest=" + cold, "--json",
        )
        check("archive exits 0", code == EXIT_OK, f"exit={code}")
        data = (env or {}).get("data", {})
        check("archive moved files", data.get("archived"), f"archived={data.get('archived')}")
        check("original gone", not os.path.exists(original_path), "original still present")
        check("ledger written", os.path.exists(ledger), ledger)
        manifest = data.get("manifest", "")
        check("manifest reported", manifest and os.path.exists(manifest), manifest)

        # `outputs verify` accepts the cold dir (export-manifest vocabulary).
        code, env, _, _ = run_cli(cli, "outputs", "verify", cold, "--json")
        check("verify cold dir exits 0", code == EXIT_OK, f"exit={code}")

        # ---------- archived projection ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "list", project, "--state=archived", "--json"
        )
        check("list --state=archived works", code == EXIT_OK, f"exit={code}")
        archived_list = (env or {}).get("data", {}).get("outputs", [])
        archived_ids = [o.get("assetId") for o in archived_list]
        check("archived asset projected", asset_id in archived_ids, f"ids={archived_ids}")

        # ---------- restore ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "restore", project, "--asset=" + asset_id, "--json"
        )
        check("restore exits 0", code == EXIT_OK, f"exit={code}")
        check("file restored at original path", os.path.exists(original_path))
        check("ledger intact", os.path.exists(ledger))

        code, env, _, _ = run_cli(
            cli, "outputs", "list", project, "--state=archived", "--json"
        )
        archived_list = (env or {}).get("data", {}).get("outputs", [])
        archived_ids = [o.get("assetId") for o in archived_list]
        check("restored asset no longer projected", asset_id not in archived_ids,
              f"ids={archived_ids}")
    finally:
        shutil.rmtree(cold, ignore_errors=True)
        try:
            os.remove(ledger)
        except OSError:
            pass

    print()
    if failures:
        print(f"FAILED: {len(failures)}")
        for f in failures:
            print(f"  - {f}")
        return 1
    print("ALL PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
