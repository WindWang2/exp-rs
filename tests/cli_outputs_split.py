#!/usr/bin/env python3
"""cli_outputs_split.py — Outputs management phase-2 (GOAL 05 二期 / WP C).

Drives the REAL sicnu_geo_rs_cli over `outputs export --split-size/--resume`
against the cli_outputs_fixture project (which carries a ~4 MiB committed
artifact under task-105). Checked families:

  usage     --resume without --split-size → exit 6; non-numeric split → exit 6
  split     --split-size=1 → <name>.partNN volumes ≤ 1 MiB + volume manifest
            with per-volume sha256; `outputs verify` walks the volumes (exit 0);
            reassembly is bit-identical to a plain (unsplit) export
  resume    a manually interrupted staging directory (2 of N volumes present)
            completes via --resume and publishes bit-identical reassembly
  reject    a corrupted retained volume restarts (notes carry
            "resume-rejected") and the final reassembly is still correct
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

EXIT_INVALID_INPUT = 6
EXIT_OK = 0

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_cli(cli, *args):
    proc = subprocess.run([cli, *args], capture_output=True, text=True, timeout=300)
    envelope = None
    for line in proc.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            try:
                envelope = json.loads(line)
            except json.JSONDecodeError:
                pass
    return proc.returncode, envelope, proc.stdout, proc.stderr


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def find_exported_name(dest):
    """The single plain exported artifact (unsplit run)."""
    for entry in os.listdir(dest):
        if entry.endswith(".tif"):
            return entry
    return None


def reassemble(dest, name):
    """Concatenates <name>.partNN in volume order into one bytes object."""
    manifest_path = os.path.join(dest, name + ".manifest.json")
    with open(manifest_path, "r", encoding="utf-8") as handle:
        manifest = json.load(handle)
    parts = sorted(manifest["parts"], key=lambda part: part["index"])
    assembled = b""
    for part in parts:
        with open(os.path.join(dest, part["file"]), "rb") as handle:
            assembled += handle.read()
    return assembled, manifest


def main():
    if len(sys.argv) < 3:
        print("usage: cli_outputs_split.py <cli-binary> <fixture-dir>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    fixture_dir = os.path.abspath(sys.argv[2])
    project = os.path.join(fixture_dir, "outputs_fixture.qgs")
    if not os.path.exists(project):
        check("fixture exists", False, project)
        return 1

    tmp = tempfile.mkdtemp(prefix="cli-outputs-split-")
    try:
        # ---------- usage ----------
        dest_usage = os.path.join(tmp, "usage")
        code, _, _, _ = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_usage,
            "--execution=task-105", "--resume", "--json",
        )
        check("--resume without --split-size exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, _, _, _ = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_usage,
            "--execution=task-105", "--split-size=abc", "--json",
        )
        check("non-numeric --split-size exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        check("usage refusals created nothing", not os.path.exists(dest_usage))

        # ---------- baseline plain export (digest source of truth) ----------
        dest_plain = os.path.join(tmp, "plain")
        code, env, _, stderr = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_plain,
            "--execution=task-105", "--json",
        )
        check("plain export exits 0", code == EXIT_OK, f"exit={code} {stderr[:200]}")
        plain_name = find_exported_name(dest_plain) if os.path.isdir(dest_plain) else None
        check("plain export has the artifact", plain_name is not None)
        plain_digest = sha256_file(os.path.join(dest_plain, plain_name)) if plain_name else ""
        check("baseline artifact is multi-volumable (>1 MiB)",
              os.path.getsize(os.path.join(dest_plain, plain_name)) > 1024 * 1024
              if plain_name else False)

        # ---------- split export ----------
        dest_split = os.path.join(tmp, "split")
        code, env, _, stderr = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_split,
            "--execution=task-105", "--split-size=1", "--json",
        )
        check("split export exits 0", code == EXIT_OK, f"exit={code} {stderr[:300]}")
        report = (env or {}).get("data", {}) if env else {}
        check("split report carries splitSizeBytes",
              report.get("splitSizeBytes") == 1024 * 1024, str(report)[:200])
        base = plain_name if plain_name else "big.tif"
        parts = [entry for entry in os.listdir(dest_split)
                 if entry.startswith(base + ".part")] if os.path.isdir(dest_split) else []
        check("split wrote multiple volumes", len(parts) >= 2, str(parts))
        big_parts = [entry for entry in parts
                     if os.path.getsize(os.path.join(dest_split, entry)) > 1024 * 1024]
        check("no volume exceeds the split size", not big_parts, str(big_parts))
        check("volume manifest exists",
              os.path.exists(os.path.join(dest_split, base + ".manifest.json")))
        assembled, manifest = reassemble(dest_split, base)
        check("volume manifest schema", manifest.get("schema") == "sicnu.output-split-manifest/1")
        check("per-volume sha256 matches the bytes",
              all(hashlib.sha256(open(os.path.join(dest_split, part["file"]), "rb").read()).hexdigest()
                  == part["sha256"] for part in manifest["parts"]))
        check("reassembled digest equals the plain export",
              hashlib.sha256(assembled).hexdigest() == plain_digest)
        code, _, _, _ = run_cli(cli, "outputs", "verify", dest_split, "--json")
        check("outputs verify walks the volumes", code == EXIT_OK, f"exit={code}")

        # ---------- resume from a manually interrupted staging tree ----------
        dest_resume = os.path.join(tmp, "resumed")
        staging = os.path.join(tmp, ".exp-rs-export-resumed")
        os.makedirs(staging)
        # Simulate the interruption: the first two volumes were written before
        # the cancel; the rest never started.
        for part in sorted(manifest["parts"], key=lambda item: item["index"])[:2]:
            shutil.copyfile(os.path.join(dest_split, part["file"]),
                            os.path.join(staging, part["file"]))
        code, env, _, stderr = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_resume,
            "--execution=task-105", "--split-size=1", "--resume", "--json",
        )
        check("resume export exits 0", code == EXIT_OK, f"exit={code} {stderr[:300]}")
        report = (env or {}).get("data", {}) if env else {}
        check("resume reuses the interrupted volumes",
              int(report.get("resumedParts", 0)) >= 2, str(report)[:200])
        assembled, _ = reassemble(dest_resume, base)
        check("resumed reassembly equals the plain export",
              hashlib.sha256(assembled).hexdigest() == plain_digest)

        # ---------- corrupted retained volume → resume-rejected ----------
        dest_reject = os.path.join(tmp, "rejected")
        staging2 = os.path.join(tmp, ".exp-rs-export-rejected")
        os.makedirs(staging2)
        first = sorted(manifest["parts"], key=lambda item: item["index"])[0]
        corrupted = os.path.join(staging2, first["file"])
        shutil.copyfile(os.path.join(dest_split, first["file"]), corrupted)
        with open(corrupted, "rb+") as handle:
            byte = handle.read(1)
            handle.seek(0)
            handle.write(bytes([byte[0] ^ 0xFF]))
        code, env, _, stderr = run_cli(
            cli, "outputs", "export", project, "--dest=" + dest_reject,
            "--execution=task-105", "--split-size=1", "--resume", "--json",
        )
        check("rejected-part resume still exits 0", code == EXIT_OK, f"exit={code} {stderr[:300]}")
        report = (env or {}).get("data", {}) if env else {}
        notes = " ".join(report.get("notes", [])) if isinstance(report.get("notes"), list) else ""
        check("resume-rejected is reported",
              int(report.get("rejectedParts", 0)) >= 1 and "resume-rejected" in notes,
              str(report.get("notes"))[:200])
        assembled, _ = reassemble(dest_reject, base)
        check("rejected-part reassembly is still correct",
              hashlib.sha256(assembled).hexdigest() == plain_digest)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    if failures:
        print(f"{len(failures)} check(s) FAILED")
        for failure in failures:
            print(" - " + failure)
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
