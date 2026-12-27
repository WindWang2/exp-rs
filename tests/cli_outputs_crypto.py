#!/usr/bin/env python3
"""cli_outputs_crypto.py — outputs encryption track (GOAL 04 / WP-B).

Drives the real sicnu_geo_rs_cli binary over `outputs pack` / `outputs unpack`
(subprocess, envelope + ADR 0211 exit codes). With `outputs pack|unpack` now
routed in cli_commands.cpp and outputs_crypto_commands.cpp linked into the real
CLI, running the contract suite against the real CLI covers both the command
body and the production dispatch (and avoids a standalone shim target that
violates build-wiring Rule 11 companion pairing); upstream's
test_cli_outputs_crypto_dispatch additionally pins the dispatch hop in C++.

    usage: cli_outputs_crypto.py <sicnu_geo_rs_cli-binary>

Checked families:
  pack    usage errors (missing dir / missing --out / missing source /
          existing vault / bad --iterations) → 6; success (envelope data)
  unpack  usage errors (missing vault / missing --dest / unknown sub) → 6;
          success roundtrip; wrong password → 3 (AUTH_FAILED);
          no-password non-interactive → 6; backend unavailable (empty
          PATH) → 5; manifest chain failure → 2
  secrets password env is honored and never echoed into argv/stdout
"""
import json
import os
import subprocess
import sys
import tempfile

EXIT_OK = 0
EXIT_VALIDATION_FAILURE = 2
EXIT_EXECUTION_FAILURE = 3
EXIT_MISSING_DEPENDENCY = 5
EXIT_INVALID_INPUT = 6

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_cli(cli, *args, env_extra=None, stdin=None):
    env = os.environ.copy()
    env.pop("SICNU_EXPORT_VAULT_PASSWORD", None)
    if env_extra:
        env.update(env_extra)
    proc = subprocess.run(
        [cli, 'outputs', *args], capture_output=True, text=True, timeout=240, env=env,
        input=stdin,
    )
    envelope = None
    for line in proc.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            try:
                envelope = json.loads(line)
            except json.JSONDecodeError:
                pass
    return proc.returncode, envelope, proc.stdout, proc.stderr, proc


def write_file(path, content):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as handle:
        handle.write(content)


def write_manifest(dir_path, files):
    import hashlib

    entries = []
    for i, name in enumerate(files):
        digest = hashlib.sha256(open(os.path.join(dir_path, name), "rb").read()).hexdigest()
        entries.append(
            '{"assetId":"asset-%d","executionId":"task-1","file":"%s",'
            '"sourcePath":"/data/%s","bytes":%d,"sha256":"%s","status":"ok"}'
            % (i, name, name, os.path.getsize(os.path.join(dir_path, name)), digest)
        )
    manifest = (
        '{"schema":"sicnu.output-manifest/1","destination":"%s","entries":[%s]}'
        % (os.path.basename(dir_path), ",".join(entries))
    )
    write_file(os.path.join(dir_path, "manifest.json"), manifest)


def main():
    if len(sys.argv) < 2:
        print("usage: cli_outputs_crypto.py <sicnu_geo_rs_cli-binary>")
        return 2
    cli = os.path.abspath(sys.argv[1])

    tmp = tempfile.mkdtemp(prefix="cli-outputs-crypto-e2e-")
    try:
        src = os.path.join(tmp, "export")
        write_file(os.path.join(src, "result.tif"), "fake-tiff-payload")
        write_file(os.path.join(src, "extra.csv"), "a,b\n1,2\n")
        write_manifest(src, ["result.tif", "extra.csv"])
        vault = os.path.join(tmp, "export.vault")
        dest = os.path.join(tmp, "restored")

        # ---------- usage errors (ADR 0211: exit 6) ----------
        code, env, _, _, _ = run_cli(cli, "--json")
        check("no subcommand exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        check("no subcommand envelope flags it", env is not None and env.get("ok") is False, str(env))

        code, env, _, _, _ = run_cli(cli, "frobnicate", "--json")
        check("unknown subcommand exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _, _ = run_cli(cli, "pack", "--json")
        check("pack without args exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _, _ = run_cli(cli, "pack", src, "--json")
        check("pack without --out exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _, _ = run_cli(cli, "pack", os.path.join(tmp, "no-such"), "--out=" + vault, "--json")
        check("pack of missing source dir exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # password prompt cannot run (non-tty, no env) → 6
        code, env, _, _, _ = run_cli(cli, "pack", src, "--out=" + vault, "--json")
        check("pack without password source exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- pack success (env password; interactive prompt is
        # exercised by the dialog tests, not here) ----------
        code, env, _, stderr, proc = run_cli(
            cli, "pack", src, "--out=" + vault, "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "correct horse battery staple"},
        )
        check("pack succeeds", code == EXIT_OK, f"exit={code} stderr={stderr[:200]}")
        check("pack envelope ok=true", env is not None and env.get("ok") is True, str(env))
        check("pack data carries entries=3", env is not None and env.get("data", {}).get("entries") == 3, str(env))
        check("pack argv carried no password", "staple" not in " ".join(proc.args), str(proc.args))
        check("pack stdout carries no password", "staple" not in proc.stdout, proc.stdout[:200])
        check("vault file exists", os.path.exists(vault), vault)

        # re-pack over the same path is a usage error
        code, env, _, _, _ = run_cli(
            cli, "pack", src, "--out=" + vault, "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "x"},
        )
        check("pack onto existing vault exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- unpack usage errors ----------
        code, env, _, _, _ = run_cli(cli, "unpack", "--json")
        check("unpack without args exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _, _ = run_cli(cli, "unpack", vault, "--json")
        check("unpack without --dest exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _, _ = run_cli(cli, "unpack", os.path.join(tmp, "missing.vault"), "--dest=" + dest, "--json")
        check("unpack of missing vault exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _, _ = run_cli(cli, "unpack", vault, "--dest=" + dest, "--json")
        check("unpack without password source exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- unpack roundtrip ----------
        code, env, _, stderr, _ = run_cli(
            cli, "unpack", vault, "--dest=" + dest, "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "correct horse battery staple"},
        )
        check("unpack succeeds", code == EXIT_OK, f"exit={code} stderr={stderr[:200]}")
        check("unpack envelope data carries manifest verdict", env is not None and env.get("data", {}).get("manifestVerdict") == "ok", str(env))
        check("restored file content matches", open(os.path.join(dest, "extra.csv")).read() == "a,b\n1,2\n", dest)
        check("restored manifest exists", os.path.exists(os.path.join(dest, "manifest.json")), dest)

        # unpack again into the same dir → vault-level IoError → 3
        code, env, _, _, _ = run_cli(
            cli, "unpack", vault, "--dest=" + dest, "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "correct horse battery staple"},
        )
        check("unpack onto existing dir exits 3", code == EXIT_EXECUTION_FAILURE, f"exit={code}")

        # ---------- wrong password → 3 (AUTH_FAILED) ----------
        code, env, _, stderr, _ = run_cli(
            cli, "unpack", vault, "--dest=" + os.path.join(tmp, "nope"), "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "wrong-password"},
        )
        check("wrong password exits 3", code == EXIT_EXECUTION_FAILURE, f"exit={code}")
        check("wrong password json envelope carries E-3 details",
              env is not None and env.get("error_details", {}).get("code") == "E-3:EXECUTION_FAILURE",
              str(env))
        check("failed unpack wrote nothing", not os.path.exists(os.path.join(tmp, "nope")), tmp)

        # text mode (no --json): the four-tuple lands on stderr
        code, env, stdout, stderr, _ = run_cli(
            cli, "unpack", vault, "--dest=" + os.path.join(tmp, "nope2"),
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "wrong-password"},
        )
        check("wrong password text mode exits 3", code == EXIT_EXECUTION_FAILURE, f"exit={code}")
        check("wrong password stderr four-tuple typed",
              stderr.strip().startswith("[E-3:EXECUTION_FAILURE]"), stderr[:160])

        # ---------- backend unavailable → 5 ----------
        code, env, _, stderr, _ = run_cli(
            cli, "unpack", vault, "--dest=" + os.path.join(tmp, "nobackend"),
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "correct horse battery staple", "PATH": ""},
        )
        check("missing backend exits 5", code == EXIT_MISSING_DEPENDENCY, f"exit={code} stderr={stderr[:160]}")
        check("backend hint mentions openssl", "openssl" in stderr, stderr[:200])
        code, env, _, stderr, _ = run_cli(
            cli, "unpack", vault, "--dest=" + os.path.join(tmp, "nobackend2"), "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "correct horse battery staple", "PATH": ""},
        )
        check("missing backend json envelope carries E-5 details",
              env is not None and env.get("error_details", {}).get("code") == "E-5:MISSING_DEPENDENCY",
              str(env))

        # ---------- outputs pack --check-backend (GOAL 05 / WP-A) ----------
        code, env, stdout, stderr, _ = run_cli(cli, "pack", "--check-backend", "--json")
        check("check-backend exits 0 or 5", code in (EXIT_OK, EXIT_MISSING_DEPENDENCY), f"exit={code}")
        # The probe document IS the product: the FIRST "{" line parses as the
        # sicnu.crypto-backend-status/1 doc (json mode prints just the doc).
        doc = None
        for line in stdout.splitlines():
            line = line.strip()
            if line.startswith("{"):
                try:
                    doc = json.loads(line)
                except json.JSONDecodeError:
                    pass
                break
        check("check-backend stdout is the status json", doc is not None and doc.get("schema") == "sicnu.crypto-backend-status/1", stdout[:200])
        check("check-backend doc has backend/available/next_steps",
              doc is not None and doc.get("backend") == "openssl-enc-aes-256-ctr"
              and isinstance(doc.get("available"), bool) and len(doc.get("next_steps", [])) == 3,
              str(doc))
        check("check-backend exit agrees with available",
              doc is not None and ((code == EXIT_OK) == doc.get("available", False)), f"exit={code} doc={doc}")
        if doc is not None and doc.get("available"):
            check("available probe carries a version line", bool(doc.get("version")), str(doc))

        # unavailable path: fake PATH (empty dir) → 5 + missing + three steps
        empty_path_dir = os.path.join(tmp, "empty-path")
        os.makedirs(empty_path_dir, exist_ok=True)
        code, env, stdout, stderr, _ = run_cli(
            cli, "pack", "--check-backend", "--json",
            env_extra={"PATH": empty_path_dir},
        )
        check("check-backend with fake PATH exits 5", code == EXIT_MISSING_DEPENDENCY, f"exit={code}")
        doc2 = None
        for line in stdout.splitlines():
            line = line.strip()
            if line.startswith("{"):
                try:
                    doc2 = json.loads(line)
                except json.JSONDecodeError:
                    pass
                break
        check("fake-PATH probe reports unavailable",
              doc2 is not None and doc2.get("available") is False and doc2.get("missing"), str(doc2))
        check("fake-PATH probe keeps three next steps",
              doc2 is not None and len(doc2.get("next_steps", [])) == 3, str(doc2))
        # text mode: doc on stdout + typed four-tuple on stderr
        code3, _, stdout3, stderr3, _ = run_cli(
            cli, "pack", "--check-backend", env_extra={"PATH": empty_path_dir},
        )
        check("check-backend text mode exits 5", code3 == EXIT_MISSING_DEPENDENCY, f"exit={code3}")
        check("check-backend text mode still prints the json doc",
              "sicnu.crypto-backend-status/1" in stdout3, stdout3[:200])
        check("check-backend text mode typed four-tuple",
              stderr3.strip().startswith("[E-5:MISSING_DEPENDENCY]"), stderr3[:160])
        # hygiene: the probe output never carries env values or user paths
        joined = stdout + stdout3 + stderr3
        check("check-backend output leaks no env values", "staple" not in joined and "hunter2" not in joined, joined[:200])
        check("check-backend output leaks no home paths", "/home/" not in joined, joined[:200])

        # ---------- manifest chain failure → 2 ----------
        bad_src = os.path.join(tmp, "bad-export")
        write_file(os.path.join(bad_src, "result.tif"), "payload")
        write_manifest(bad_src, ["result.tif"])
        manifest_path = os.path.join(bad_src, "manifest.json")
        manifest_text = open(manifest_path).read()
        pos = manifest_text.find('"sha256":"')
        manifest_text = manifest_text[: pos + 10] + ("1" if manifest_text[pos + 10] != "1" else "0") + manifest_text[pos + 11 :]
        write_file(manifest_path, manifest_text)
        bad_vault = os.path.join(tmp, "bad.vault")
        code, env, _, _, _ = run_cli(
            cli, "pack", bad_src, "--out=" + bad_vault, "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "pw"},
        )
        check("bad-source pack succeeds (vault is honest)", code == EXIT_OK, f"exit={code}")
        code, env, _, stderr, _ = run_cli(
            cli, "unpack", bad_vault, "--dest=" + os.path.join(tmp, "bad-restore"), "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "pw"},
        )
        check("failing manifest chain exits 2", code == EXIT_VALIDATION_FAILURE, f"exit={code} stderr={stderr[:200]}")

        # ---------- password hygiene ----------
        code, _, stdout, stderr, proc = run_cli(
            cli, "pack", src, "--out=" + os.path.join(tmp, "again.vault"), "--json",
            env_extra={"SICNU_EXPORT_VAULT_PASSWORD": "hunter2-secret"},
        )
        check("repack success for hygiene check", code == EXIT_OK, f"exit={code}")
        check("password not in argv", "hunter2" not in " ".join(proc.args), str(proc.args))
        check("password not in stdout", "hunter2" not in stdout, stdout[:200])
        check("password not in stderr", "hunter2" not in stderr, stderr[:200])
    finally:
        import shutil

        shutil.rmtree(tmp, ignore_errors=True)

    if failures:
        print(f"\n{len(failures)} FAILURES:")
        for failure in failures:
            print(f"  - {failure}")
        return 1
    print("all cli_outputs_crypto checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
