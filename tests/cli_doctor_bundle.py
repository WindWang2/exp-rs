#!/usr/bin/env python3
"""cli_doctor_bundle.py — GOAL 02 / WP-B.

Drives the REAL sicnu_geo_rs_cli binary over `doctor bundle --out` (ADR 0211
exit codes; the C++ test_diagnostics_bundle_redaction covers canary-level
redaction, this file pins the CLI contract end-to-end):

    usage: cli_doctor_bundle.py <cli-binary>

Checked families:
  usage errors  no subcommand / unknown subcommand / missing --out /
                --out without value → exit 6 with the four-tuple
  success       bundle.zip generated (exit 0 or 2 when receipts are absent
                in the build tree = honest partial); envelope carries
                sicnu.support-bundle/1 with files[]{name,bytes,sha256};
                Python zipfile unpacks it and verifies manifest↔archive
                consistency (names, byte counts, 64-hex sha256 keys)
  partial       exit 2 ⇔ envelope ok=false ⇔ data.missing[] non-empty
  text mode     stderr 'missing:' lines + stdout 'bundle:' summary
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile
import zipfile

EXIT_INVALID_INPUT = 6
EXIT_OK = 0
EXIT_PARTIAL = 2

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
    if len(sys.argv) < 2:
        print("usage: cli_doctor_bundle.py <cli-binary>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    tmp = tempfile.mkdtemp(prefix="cli-doctor-bundle-e2e-")
    try:
        # ---------- usage errors (exit 6) ----------
        code, env, _, _ = run_cli(cli, "doctor", "--json")
        check("doctor (no subcommand) exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(cli, "doctor", "frobnicate", "--json")
        check("doctor frobnicate exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(cli, "doctor", "bundle", "--json")
        check("doctor bundle without --out exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        if env is not None:
            check(
                "missing --out names the four-tuple",
                isinstance(env.get("error_details"), dict)
                and env["error_details"].get("code") == "E-6:INVALID_INPUT",
                json.dumps(env.get("error_details"))[:200],
            )
        code, env, _, _ = run_cli(cli, "doctor", "bundle", "--out", "--json")
        check("doctor bundle --out without value exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- success (or honest partial in a bare build tree) ----------
        zip_path = os.path.join(tmp, "bundle.zip")
        code, env, _, _ = run_cli(cli, "doctor", "bundle", "--out", zip_path, "--json")
        check("doctor bundle exit in {0, 2}", code in (EXIT_OK, EXIT_PARTIAL), f"exit={code}")
        check("zip file generated", os.path.isfile(zip_path) and os.path.getsize(zip_path) > 0)
        check("envelope present", env is not None)
        if env is not None:
            data = env.get("data") or {}
            check("envelope schema is sicnu.support-bundle/1",
                  data.get("schema") == "sicnu.support-bundle/1", str(data.get("schema")))
            files = data.get("files") or []
            check("manifest lists members", isinstance(files, list) and len(files) >= 3,
                  f"count={len(files) if isinstance(files, list) else 'not-a-list'}")
            check("exit 2 ⇔ missing[] non-empty ⇔ ok=false",
                  (code == EXIT_PARTIAL) == (len(data.get("missing") or []) > 0)
                  == (env.get("ok") is False),
                  f"exit={code} ok={env.get('ok')} missing={len(data.get('missing') or [])}")
            check("build identity present",
                  isinstance(data.get("build"), dict) and "platform" in data["build"],
                  json.dumps(data.get("build"))[:120])

            with zipfile.ZipFile(zip_path) as archive:
                names = set(archive.namelist())
                check("zip carries manifest.json", "manifest.json" in names, str(sorted(names))[:200])
                check("zip carries env-doctor.json", "env-doctor.json" in names)
                check("zip carries faults.json", "faults.json" in names)
                check("zip carries build.json", "build.json" in names)
                manifest = json.loads(archive.read("manifest.json"))
                for entry in manifest.get("files", []):
                    name = entry.get("name")
                    check(f"member {name} in archive", name in names, name)
                    if name in names:
                        actual = archive.read(name)
                        check(f"member {name} byte count matches",
                              len(actual) == entry.get("bytes"), f"{len(actual)} != {entry.get('bytes')}")
                        digest = hashlib.sha256(actual).hexdigest()
                        check(f"member {name} sha256 key present",
                              isinstance(entry.get("sha256"), str) and len(entry["sha256"]) == 64,
                              entry.get("sha256", "")[:16])
                        # TE-01-F04: comparing only len(digest)==64 was tautological —
                        # hashlib always produces 64 hex chars. Verify integrity
                        # against the manifest's declared digest.
                        check(f"member {name} sha256 matches manifest",
                              digest == entry.get("sha256"),
                              f"actual={digest[:16]} manifest={str(entry.get('sha256', ''))[:16]}")
                check("manifest redaction rules recorded",
                      isinstance(manifest.get("redaction"), list) and len(manifest["redaction"]) >= 1)

        # ---------- text mode ----------
        zip_path2 = os.path.join(tmp, "bundle-text.zip")
        code, _, stdout, stderr = run_cli(cli, "doctor", "bundle", "--out", zip_path2)
        check("text-mode bundle exit in {0, 2}", code in (EXIT_OK, EXIT_PARTIAL), f"exit={code}")
        check("text-mode stdout has bundle summary", "bundle:" in stdout, stdout[:120])
        if code == EXIT_PARTIAL:
            check("text-mode partial lists missing on stderr", "missing:" in stderr, stderr[:200])

        return 1 if failures else 0
    finally:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
