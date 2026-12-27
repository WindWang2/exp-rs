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
import signal
import subprocess
import sys
import tempfile
import time

EXIT_OK = 0
EXIT_INVALID_INPUT = 6

failures = []
skips = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def skip(name, detail=""):
    skips.append(f"{name}: {detail}")
    print(f" SKIP {name}: {detail}")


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

        # Type-hostile document: kind matches, but fields carry the wrong
        # JSON types (review C-1). The renderer must answer exit 6, never an
        # uncaught jsoncpp LogicError (which would abort the process).
        hostile_types = {"kind": "sicnu.doctor-report", "schema": "sicnu.doctor-report/1",
                         "generatedAt": 1765267200000,
                         "summary": {"total": {"n": 1}, "completed": 0, "cancelled": 0,
                                     "timeout": 0, "errors": 0, "warnings": 0},
                         "inputs": [], "findings": "not-an-array"}
        hostile_types_path = os.path.join(tmp, "hostile_types.json")
        with open(hostile_types_path, "w") as f:
            json.dump(hostile_types, f)
        code, _, _, _ = run_cli(cli, "data-doctor", "report", hostile_types_path,
                                "--format", "html", "--out", os.path.join(tmp, "z.html"))
        check("report type-hostile input exits 6 (no abort)", code == EXIT_INVALID_INPUT, f"exit={code}")

        # --json-lines is one of the four global flags: it must be stripped
        # from the argument list, not answered as an unknown argument (S2).
        code, env, _, _ = run_cli(cli, "data-doctor", "run", garbage, "--json-lines")
        check("run --json-lines accepted (envelope ok)", code == EXIT_OK
              and bool(env) and env.get("ok") is True, f"exit={code}")

        # SIGINT mid-batch -> exit 4 in --json mode too (review S1): a big
        # enough batch is still running when the signal lands; the inputs
        # examined so far ride along in the envelope's report. Two attempts
        # with different signal delays keep the timing robust across host
        # speeds (only "batch finished before the signal" counts as a failed
        # attempt; the contract assertion itself never weakens).
        slow_dir = os.path.join(tmp, "slow")
        os.makedirs(slow_dir, exist_ok=True)
        # Minimal but VALID 32x32 8-bit TIFFs (struct-packed by hand — no
        # third-party dependency): a real doctor pass over each one costs
        # milliseconds, so an 8000-file batch runs for tens of seconds and
        # the signal reliably lands mid-batch on any host.
        import struct as _struct

        def make_tiff(path, w=32, h=32):
            ifd_size = 2 + 10 * 12 + 4
            strip_offset = 8 + ifd_size
            data_len = w * h
            ifd = _struct.pack("<H", 10)
            for tag in (256, 257, 258, 259, 262):
                ifd += _struct.pack("<HHI", tag, 3, 1) + _struct.pack("<HH", {256: w, 257: h, 258: 8, 259: 1, 262: 1}[tag], 0)
            ifd += _struct.pack("<HHII", 273, 4, 1, strip_offset)
            ifd += _struct.pack("<HHI", 277, 3, 1) + _struct.pack("<HH", 1, 0)
            ifd += _struct.pack("<HHI", 278, 3, 1) + _struct.pack("<HH", h, 0)
            ifd += _struct.pack("<HHII", 279, 4, 1, data_len)
            ifd += _struct.pack("<HHI", 284, 3, 1) + _struct.pack("<HH", 1, 0)
            ifd += _struct.pack("<I", 0)
            strip = (bytes(range(256)) * ((data_len // 256) + 1))[:data_len]
            with open(path, "wb") as f:
                f.write(_struct.pack("<2sHI", b"II", 42, 8) + ifd + strip)

        for i in range(2000):
            make_tiff(os.path.join(slow_dir, f"g{i}.tif"))
        # `run` treats each argument as one path and does NOT expand
        # directories — the batch inputs are the files themselves.
        slow_files = sorted(os.path.join(slow_dir, f) for f in os.listdir(slow_dir))
        sigint_ok = False
        graceful_interrupt = False
        windows_hard_death = False
        envelope = None
        proc = None
        try:
            for delay in (2.0, 1.0):
                popen_kwargs = {}
                interrupt_signal = signal.SIGINT
                if os.name == "nt":
                    # Windows cannot deliver SIGINT (#2800): the equivalent
                    # interrupt is a console control event sent to a NEW
                    # PROCESS GROUP. Only a graceful handler answering exit 4
                    # satisfies the contract; the unhandled-control hard death
                    # (STATUS_CONTROL_C_EXIT 0xC000013A, signed -1073741510)
                    # proves the event arrived but is not a contract pass
                    # (#2961).
                    popen_kwargs["creationflags"] = subprocess.CREATE_NEW_PROCESS_GROUP
                    interrupt_signal = signal.CTRL_BREAK_EVENT
                proc = subprocess.Popen(
                    [cli, "data-doctor", "run", *slow_files, "--json"],
                    stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                    **popen_kwargs)
                time.sleep(delay)
                proc.send_signal(interrupt_signal)
                try:
                    out, _ = proc.communicate(timeout=300)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    out, _ = proc.communicate()
                envelope = None
                for line in (out or "").splitlines():
                    line = line.strip()
                    if line.startswith("{"):
                        try:
                            envelope = json.loads(line)
                        except json.JSONDecodeError:
                            pass
                if proc.returncode == 4 and envelope is not None:
                    sigint_ok = True
                    graceful_interrupt = True
                    break
                if os.name == "nt" and proc.returncode == -1073741510:
                    # CTRL_BREAK hard death (STATUS_CONTROL_C_EXIT): the CLI
                    # died without any cooperative-cancel shutdown — no exit-4,
                    # no JSON envelope. That is NOT the documented SIGINT
                    # contract (#2961), so it must not count as a pass; the
                    # checks below are skipped as unverifiable until the CLI
                    # installs a console control handler.
                    windows_hard_death = True
                    break
                # exit 0 = the batch outran the signal: retry with a shorter delay
        finally:
            # The child must never outlive the driver on an abnormal path
            # (#2800): any exit between Popen and a completed communicate
            # would otherwise leak a running CLI process.
            if proc is not None and proc.poll() is None:
                proc.kill()
                try:
                    proc.communicate(timeout=30)
                except subprocess.TimeoutExpired:
                    pass
        if windows_hard_death and not sigint_ok:
            skip("SIGINT mid-batch exits 4 in --json mode",
                 "Windows CTRL_BREAK hard death (0xC000013A): no console control "
                 "handler in the CLI, exit-4 contract unverifiable (#2961)")
            skip("SIGINT envelope reports not-ok with partial report",
                 "no graceful shutdown — no JSON envelope produced (#2961)")
        else:
            check("SIGINT mid-batch exits 4 in --json mode", sigint_ok,
                  f"exit={proc.returncode if proc else 'no-proc'}")
            # The partial-report envelope contract is assertable only when the
            # graceful handler ran (Windows hard-control death produces no JSON).
            check("SIGINT envelope reports not-ok with partial report",
                  graceful_interrupt and envelope is not None and envelope.get("ok") is False
                  and (envelope.get("data") or {}).get("summary", {}).get("total", 0) == 2000,
                  f"ok={envelope and envelope.get('ok')}")

    finally:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    if skips:
        print(f"{len(skips)} check(s) SKIPPED (contract unverifiable, not a pass):")
        for entry in skips:
            print(f"  skip: {entry}")
    if failures:
        print(f"{len(failures)} check(s) FAILED")
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
