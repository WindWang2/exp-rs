#!/usr/bin/env python3
"""cli_data_doctor.py — phase-2 WP B: drives the REAL sicnu_geo_rs_cli binary
over the two `data-doctor` subcommands against scratch inputs. Exit codes and
the error envelope follow the ADR 0211 stable contract:

    usage: cli_data_doctor.py <cli-binary>

Checked families (gate: run --json 非空 / 缺参 = E-6 / report 双向 / 转义):
  run      usage errors (no subcommand, unknown sub, no paths, bad --timeout)
           + success (--json envelope carries sicnu.doctor-report/1, honest
           counts for garbage + missing inputs; exit 0 — data quality lives
           in the report, not the exit code)
  report   json re-render, html re-render (finding text escaped), usage
           errors (missing input / bad format / no --out / non-report input)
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
    if len(sys.argv) < 2:
        print("usage: cli_data_doctor.py <cli-binary>")
        return 2
    cli = os.path.abspath(sys.argv[1])

    tmp = tempfile.mkdtemp(prefix="cli-data-doctor-e2e-")
    garbage = os.path.join(tmp, "garbage.tif")
    with open(garbage, "w") as f:
        f.write("this is not a tiff")
    missing = os.path.join(tmp, "absent.tif")

    try:
        # ---------- usage errors (ADR 0211: exit 6 + E-6:INVALID_INPUT) ----------
        code, env, _, _ = run_cli(cli, "data-doctor")
        check("no subcommand exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        # error_details lives in the --json envelope; text mode answers with
        # the [E-6:SYMBOL] stderr four-tuple instead.
        code, env, _, _ = run_cli(cli, "data-doctor", "--json")
        check("no subcommand names E-6", env and env.get("error_details", {}).get("code") == "E-6:INVALID_INPUT",
              f"details={env and env.get('error_details')}")
        check("no subcommand offers vocabulary", env and "run|report" in env.get("error_details", {}).get("expected", ""),
              f"details={env and env.get('error_details')}")

        code, env, _, _ = run_cli(cli, "data-doctor", "frobnicate", "--json")
        check("unknown subcommand exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "data-doctor", "run", "--json")
        check("run without paths exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "data-doctor", "run", "--timeout", "500", garbage)
        check("run --timeout out of range exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "data-doctor", "report")
        check("report without input exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- run: completed batch, quality verdict lives in the report ----------
        code, env, _, _ = run_cli(cli, "data-doctor", "run", garbage, "--json")
        check("run garbage exits 0", code == EXIT_OK, f"exit={code}")
        check("run --json envelope ok", bool(env) and env.get("ok") is True, f"env={env}")
        data = (env or {}).get("data") or {}
        check("run --json data is sicnu.doctor-report/1", data.get("kind") == "sicnu.doctor-report"
              and data.get("schema") == "sicnu.doctor-report/1", f"kind={data.get('kind')}")
        check("run --json generatedAt is epoch ms", isinstance(data.get("generatedAt"), (int, float))
              and data["generatedAt"] > 1700000000000, f"generatedAt={data.get('generatedAt')}")
        check("run --json findings non-empty", len(data.get("findings") or []) > 0,
              f"findings={len(data.get('findings') or [])}")
        check("run --json errors counted", (data.get("summary") or {}).get("errors", 0) >= 1,
              f"summary={data.get('summary')}")

        code, env, _, _ = run_cli(cli, "data-doctor", "run", garbage, missing, "--json")
        check("run garbage+missing exits 0 (one bad input never fails the command)", code == EXIT_OK,
              f"exit={code}")
        summary = ((env or {}).get("data") or {}).get("summary") or {}
        check("run counts every input", summary.get("total") == 2 and summary.get("completed") == 2,
              f"summary={summary}")

        # ---------- report: re-render the doctor-report document ----------
        report_path = os.path.join(tmp, "report.json")
        with open(report_path, "w") as f:
            json.dump((env or {}).get("data"), f)

        out_json = os.path.join(tmp, "out.json")
        code, env2, _, _ = run_cli(cli, "data-doctor", "report", report_path,
                                   "--format", "json", "--out", out_json)
        check("report --format json exits 0", code == EXIT_OK, f"exit={code}")
        with open(out_json) as f:
            normalized = json.load(f)
        check("report json preserves schema", normalized.get("schema") == "sicnu.doctor-report/1",
              f"schema={normalized.get('schema')}")

        out_html = os.path.join(tmp, "out.html")
        code, _, _, _ = run_cli(cli, "data-doctor", "report", report_path,
                                "--format", "html", "--out", out_html)
        check("report --format html exits 0", code == EXIT_OK, f"exit={code}")
        with open(out_html) as f:
            html = f.read()
        check("report html is a standalone document", html.startswith("<!DOCTYPE html>"),
              f"head={html[:40]!r}")
        check("report html has the findings table", "<table>" in html and "garbage.tif" in html,
              "missing table or dataset")

        # Crafted injection: the report input may carry hostile text; the html
        # renderer must escape it (defense in depth at the CLI boundary too).
        hostile = {"kind": "sicnu.doctor-report", "schema": "sicnu.doctor-report/1",
                   "generatedAt": 1765267200000,
                   "inputs": [], "summary": {"total": 1, "completed": 1, "cancelled": 0,
                                             "timeout": 0, "errors": 1, "warnings": 0},
                   "findings": [{"path": "/tmp/x.tif", "state": "completed",
                                 "check": "readability", "severity": "error",
                                 "message": "<img src=x onerror=alert(1)>"}]}
        hostile_path = os.path.join(tmp, "hostile.json")
        with open(hostile_path, "w") as f:
            json.dump(hostile, f)
        hostile_html = os.path.join(tmp, "hostile.html")
        code, _, _, _ = run_cli(cli, "data-doctor", "report", hostile_path,
                                "--format", "html", "--out", hostile_html)
        check("report hostile exits 0", code == EXIT_OK, f"exit={code}")
        with open(hostile_html) as f:
            hostile_out = f.read()
        check("report html escapes injected markup", "<img" not in hostile_out
              and "&lt;img src=x" in hostile_out, "raw markup survived")

        # ---------- report usage errors ----------
        code, _, _, _ = run_cli(cli, "data-doctor", "report", os.path.join(tmp, "nope.json"),
                                "--format", "html", "--out", os.path.join(tmp, "x.html"))
        check("report missing input exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        code, env, _, _ = run_cli(cli, "data-doctor", "report", report_path,
                                  "--format", "xml", "--out", os.path.join(tmp, "x.xml"),
                                  "--json")
        check("report bad format exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        check("report bad format names vocabulary", env and "html|json" in env.get("error_details", {}).get("expected", ""),
              f"details={env and env.get('error_details')}")

        code, _, _, _ = run_cli(cli, "data-doctor", "report", report_path, "--format", "html")
        check("report without --out exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        text_report = os.path.join(tmp, "text.txt")
        with open(text_report, "w") as f:
            f.write("not json at all")
        code, _, _, _ = run_cli(cli, "data-doctor", "report", text_report,
                                "--format", "json", "--out", os.path.join(tmp, "y.json"))
        check("report non-JSON input exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

    finally:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    if failures:
        print(f"{len(failures)} check(s) FAILED")
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
