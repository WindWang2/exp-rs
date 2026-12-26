#!/usr/bin/env python3
"""cli_outputs.py — Outputs management track (GOAL 05 / WP-D).

Drives the REAL sicnu_geo_rs_cli binary over the four `outputs` subcommands
against a governed project fixture built by cli_outputs_fixture (CTest
fixture). Exit codes follow the ADR 0211 stable contract:

    usage: cli_outputs.py <cli-binary> <fixture-dir>

Checked families (gate: 四命令 × 成功 / 用法错误 / 部分成功):
  list    usage error (no project / unknown state) + success (json envelope)
  export  usage error (no dest / unbounded) + success (dir+manifest, sha256)
          + partial (deleted source → exit 3, EXPORT_PARTIAL)
  verify  usage error + success (fresh export) + tampered (exit 2)
  purge   usage error (no --temp) + dry-run success (exit 0, either
          flag order) + clean applied success (exit 0)
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

EXIT_INVALID_INPUT = 6
EXIT_EXECUTION_FAILURE = 3
EXIT_VALIDATION_FAILURE = 2
EXIT_OK = 0

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_cli(cli, *args):
    proc = subprocess.run(
        [cli, *args], capture_output=True, text=True, timeout=240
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
        print("usage: cli_outputs.py <cli-binary> <fixture-dir>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    fixture_dir = os.path.abspath(sys.argv[2])
    project = os.path.join(fixture_dir, "outputs_fixture.qgs")
    if not os.path.exists(project):
        check("fixture exists", False, project)
        return 1

    tmp = tempfile.mkdtemp(prefix="cli-outputs-e2e-")
    try:
        # ---------- usage errors ----------
        code, env, _, _ = run_cli(cli, "outputs", "--json")
        check("outputs (no subcommand) exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(cli, "outputs", "frobnicate", "--json")
        check("outputs frobnicate exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "outputs", "list", "--json")
        check("outputs list without project exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "outputs", "list", project, "--state=bogus", "--json")
        check("outputs list bogus state exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "outputs", "export", project, "--json")
        check("outputs export without --dest exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        dest = os.path.join(tmp, "export-no-selection")
        code, env, _, _ = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest, "--json"
        )
        check("outputs export unbounded exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        check("unbounded export created nothing", not os.path.exists(dest))

        code, env, _, _ = run_cli(cli, "outputs", "verify", os.path.join(tmp, "nowhere"), "--json")
        check("outputs verify missing manifest exits 2", code == EXIT_VALIDATION_FAILURE, f"exit={code}")

        code, env, _, _ = run_cli(cli, "outputs", "purge", project, "--json")
        check("outputs purge without --temp exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- list success ----------
        code, env, _, _ = run_cli(cli, "outputs", "list", project, "--json")
        check("outputs list exits 0", code == EXIT_OK, f"exit={code}")
        outputs = (env or {}).get("data", {}).get("outputs", [])
        check("outputs list is json envelope ok=true", (env or {}).get("ok") is True)
        committed = [o for o in outputs if o.get("executionId") == "task-101"]
        check("outputs list contains task-101 committed", len(committed) == 1, str(outputs)[:200])
        if committed:
            check(
                "task-101 is committed with a path",
                committed[0].get("state") == "committed" and committed[0].get("path"),
                str(committed[0]),
            )

        code, env, _, _ = run_cli(
            cli, "outputs", "list", project, "--execution=task-101", "--json"
        )
        filtered = (env or {}).get("data", {}).get("outputs", [])
        check(
            "outputs list --execution filters",
            code == EXIT_OK and len(filtered) == 1,
            f"exit={code} n={len(filtered)}",
        )

        # ---------- export success ----------
        # Governed-tree overlap refusal (core seam): a destination inside the
        # fixture asset tree is refused before anything is written.
        dest_inside = os.path.join(fixture_dir, "export-inside")
        code, env, _, _ = run_cli(
            cli, "outputs", "export", project, f"--dest={dest_inside}",
            "--execution=task-101", "--json",
        )
        check("export into governed tree exits 3", code == EXIT_EXECUTION_FAILURE, f"exit={code}")
        check(
            "overlap refusal names the governed tree",
            "overlaps" in str((env or {}).get("error", "")),
            str(env)[:200],
        )
        check("overlap refusal created nothing", not os.path.exists(dest_inside))

        dest_ok = os.path.join(tmp, "export-ok")
        code, env, _, _ = run_cli(
            cli,
            "outputs",
            "export",
            project,
            f"--dest={dest_ok}",
            "--execution=task-101",
            "--json",
        )
        check("outputs export exits 0", code == EXIT_OK, f"exit={code}")
        manifest = os.path.join(dest_ok, "manifest.json")
        check("export wrote manifest.json", os.path.exists(manifest))
        if os.path.exists(manifest):
            with open(manifest, encoding="utf-8") as fh:
                manifest_doc = json.load(fh)
            check(
                "manifest schema is sicnu.output-manifest/1",
                manifest_doc.get("schema") == "sicnu.output-manifest/1",
                str(manifest_doc.get("schema")),
            )
            entries = manifest_doc.get("entries", [])
            check("manifest has one ok entry", len(entries) == 1 and entries[0].get("status") == "ok", str(entries)[:200])
            if entries:
                digest = entries[0].get("sha256", "")
                # Independent implementation (hashlib) over the copied bytes.
                import hashlib

                with open(os.path.join(dest_ok, entries[0]["file"]), "rb") as fh:
                    actual = hashlib.sha256(fh.read()).hexdigest()
                check("manifest sha256 matches hashlib digest", digest == actual, f"{digest} != {actual}")

        # ---------- export --format usage (phase-4 WP B) ----------
        # Unknown delivery format is a usage error (E-6); a known format
        # with a driver the LINKED GDAL lacks is refused upfront (E-2,
        # driver-missing — this host has all three drivers, so only the
        # usage case is asserted here deterministically).
        code, env, _, _ = run_cli(
            cli,
            "outputs",
            "export",
            project,
            f"--dest={os.path.join(tmp, 'export-fmt-bad')}",
            "--execution=task-101",
            "--format=exe",
            "--json",
        )
        check("export unknown --format exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        check(
            "unknown --format is a usage error",
            "--format must be" in str((env or {}).get("error", "")),
            str(env)[:200],
        )
        check("unknown --format created nothing", not os.path.exists(os.path.join(tmp, "export-fmt-bad")))

        # ---------- export partial ----------
        # The governance row's canonical_source is the ABSOLUTE fixture path,
        # so the missing-source scenario removes the REAL committed file (the
        # export-success and verify assertions above already ran).
        committed_real = os.path.join(fixture_dir, "committed.tif")
        # TE-01-F06: back up the shared committed artifact before removing it
        # and restore it in `finally` (plus CTest RESOURCE_LOCK on all four
        # fixture consumers) so a later test or parallel run never sees it gone.
        committed_backup = os.path.join(tmp, "committed-backup.tif")
        if os.path.exists(committed_real):
            shutil.copy2(committed_real, committed_backup)
        if os.path.exists(committed_real):
            os.remove(committed_real)
        partial_project_dir = fixture_dir
        dest_partial = os.path.join(tmp, "export-partial")
        code, env, _, _ = run_cli(
            cli,
            "outputs",
            "export",
            os.path.join(partial_project_dir, "outputs_fixture.qgs"),
            f"--dest={dest_partial}",
            "--execution=task-101",
            "--json",
        )
        check("outputs export with missing source exits 3", code == EXIT_EXECUTION_FAILURE, f"exit={code}")
        check("partial export reports EXPORT_PARTIAL", "EXPORT_PARTIAL" in str((env or {}).get("error", "")), str(env)[:200])
        if os.path.exists(os.path.join(dest_partial, "manifest.json")):
            with open(os.path.join(dest_partial, "manifest.json"), encoding="utf-8") as fh:
                partial_doc = json.load(fh)
            missing = [e for e in partial_doc.get("entries", []) if e.get("status") == "missing"]
            check("partial manifest records the missing entry", len(missing) == 1, str(partial_doc)[:200])
        else:
            check("partial export still wrote a manifest", False, "no manifest")

        # ---------- verify success + tamper ----------
        code, env, _, _ = run_cli(cli, "outputs", "verify", dest_ok, "--json")
        check("outputs verify (fresh export) exits 0", code == EXIT_OK, f"exit={code}")

        # A type-mismatched manifest is untrusted input: verify must answer
        # the documented exit-2 path, never crash the CLI.
        bad_dir = os.path.join(tmp, "bad-manifest")
        os.makedirs(bad_dir, exist_ok=True)
        with open(os.path.join(bad_dir, "manifest.json"), "w", encoding="utf-8") as fh:
            json.dump({"schema": [], "entries": []}, fh)
        code, env, _, _ = run_cli(cli, "outputs", "verify", bad_dir, "--json")
        check("outputs verify (type-mismatched manifest) exits 2", code == EXIT_VALIDATION_FAILURE, f"exit={code}")
        check(
            "type-mismatched manifest answers malformed",
            "malformed" in str((env or {}).get("error", "")),
            str(env)[:200],
        )

        if os.path.exists(dest_ok):
            # Tamper one exported byte.
            tampered = [f for f in os.listdir(dest_ok) if f != "manifest.json"]
            if tampered:
                with open(os.path.join(dest_ok, tampered[0]), "ab") as fh:
                    fh.write(b"X")
                code, env, _, _ = run_cli(cli, "outputs", "verify", dest_ok, "--json")
                check("outputs verify (tampered byte) exits 2", code == EXIT_VALIDATION_FAILURE, f"exit={code}")

        # ---------- purge ----------
        # The reload sees committed assets only (TaskTemporary assets are
        # session-scoped by serializer contract), so the plan here is a
        # shape check: rules echoed, no temp candidates, orphan accounting.
        # Dry-run stays exit 0 (either flag order). An applied purge whose
        # reaps unload with an empty diagnostic list stays exit 0. This
        # fixture has no temp candidate, so the applied path is that clean
        # exit. An unparseable asset id, unloaded=false, or an unload that
        # still reports diagnostics exits 3 (same as EXPORT_PARTIAL).
        code, env, _, _ = run_cli(cli, "outputs", "purge", "--temp", project, "--dry-run", "--json")
        check("outputs purge --dry-run exits 0", code == EXIT_OK, f"exit={code}")
        check("dry-run envelope ok", (env or {}).get("ok") is True, str(env)[:200])
        data = (env or {}).get("data") or {}
        check("dry run is a plan (dryRun true)", data.get("dryRun") is True, str(data)[:200])
        check("dry run echoes the retention rule", isinstance(data.get("rule"), dict), str(data)[:200])
        check("dry run counts candidates", isinstance(data.get("candidateCount"), int), str(data)[:200])

        code, env, _, _ = run_cli(cli, "outputs", "purge", project, "--dry-run", "--temp", "--json")
        check("outputs purge --dry-run (reversed flags) exits 0", code == EXIT_OK, f"exit={code}")
        check("reversed dry-run envelope ok", (env or {}).get("ok") is True, str(env)[:200])

        code, env, _, _ = run_cli(cli, "outputs", "purge", "--temp", project, "--json")
        check("outputs purge --temp exits 0", code == EXIT_OK, f"exit={code}")
        check("applied purge envelope ok", (env or {}).get("ok") is True, str(env)[:200])
        data = (env or {}).get("data") or {}
        check("applied purge is not a dry run", data.get("dryRun") is False, str(data)[:200])
        check(
            "applied purge reports counts",
            data.get("discardedCount") == 0 and "kept" in data,
            str(data)[:200],
        )
    finally:
        if os.path.exists(os.path.join(tmp, "committed-backup.tif")):
            shutil.copy2(os.path.join(tmp, "committed-backup.tif"),
                         os.path.join(fixture_dir, "committed.tif"))
        shutil.rmtree(tmp, ignore_errors=True)

    if failures:
        print(f"cli_outputs: {len(failures)} FAILED")
        for f in failures:
            print(f"  - {f}")
        return 1
    print("cli_outputs: all checks passed")
    return 0




if __name__ == "__main__":
    sys.exit(main())
