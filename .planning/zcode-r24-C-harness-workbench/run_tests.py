#!/usr/bin/env python3
"""r24c test driver — runs each test binary with the canonical DLL env and
reports REAL exit codes (cmd.exe for-loop %ERRORLEVEL% block-expansion once
produced false "exit 0" lines; this driver exists so that cannot recur)."""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(os.environ.get("R24C_ROOT", Path(__file__).resolve().parents[2]))
BUILD = Path(os.environ.get("R24C_BUILD", ROOT / "build-r24_c"))
TIMEOUT_S = 1200
ENV = dict(os.environ)
ENV["PATH"] = os.pathsep.join([
    str(BUILD),
    r"C:\deps\Qt\6.8.0\msvc2022_64\bin",
    str(BUILD / "vcpkg_installed" / "x64-windows" / "bin"),
    r"C:\deps\qca-install\bin",
    r"C:\deps\kc-install\bin",
    ENV["PATH"],
])
ENV["QT_QPA_PLATFORM"] = "offscreen"
ENV.setdefault("PROJ_DATA", str(BUILD / "vcpkg_installed" / "x64-windows" / "share" / "proj"))

def run(exe, args=()):
    path = BUILD / (exe + ".exe")
    if not path.exists():
        return 9009, "<missing>"
    try:
        p = subprocess.run(
            [path, *args], cwd=BUILD, env=ENV,
            capture_output=True, text=True, timeout=TIMEOUT_S, errors="replace",
        )
    except subprocess.TimeoutExpired:
        return 124, f"timeout after {TIMEOUT_S} s"
    tail = (p.stdout or "").strip().splitlines()[-1:] or (p.stderr or "").strip().splitlines()[-1:]
    return p.returncode, tail[0] if tail and tail[0] else ""

if __name__ == "__main__":
    binaries = sys.argv[1:]
    failures = 0
    for b in binaries:
        rc, last = run(b)
        status = "PASS" if rc == 0 else f"FAIL({rc})"
        print(f"{b}: {status} {last}")
        if rc != 0:
            failures += 1
    sys.exit(1 if failures else 0)
