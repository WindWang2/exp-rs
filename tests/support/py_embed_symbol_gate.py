#!/usr/bin/env python3
"""EN-23-F10 (ADR 0224) symbol gate: the DEFAULT-build host executable must
not embed the CPython runtime.

Usage: py_embed_symbol_gate.py <host-binary>

Runs `nm` (fallback `nm -D`) over the binary and fails when the symbol
`Py_Initialize` (or any `Py_Initialize`-prefixed variant) is present. Exit 0
= gate holds; exit 1 = violation; exit 2 = tooling unavailable (nm missing).
"""
import subprocess
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: py_embed_symbol_gate.py <host-binary>", file=sys.stderr)
        return 2
    binary = sys.argv[1]

    nm = None
    for candidate in ("nm", "/usr/bin/nm", "/usr/bin/llvm-nm"):
        try:
            subprocess.run([candidate, "--version"], capture_output=True, check=True)
            nm = candidate
            break
        except (OSError, subprocess.CalledProcessError):
            continue
    if nm is None:
        print("PY_EMBED_GATE: nm unavailable — cannot verify", file=sys.stderr)
        return 2

    last_error = None
    for flags in (["-D"], [], ["-a"]):
        proc = subprocess.run([nm, *flags, binary], capture_output=True)
        if proc.returncode != 0 and not proc.stdout:
            last_error = proc.stderr.decode(errors="replace")[:400]
            continue
        symbols = proc.stdout.decode(errors="replace")
        hits = [
            line
            for line in symbols.splitlines()
            if "Py_Initialize" in line
        ]
        if hits:
            print("PY_EMBED_GATE VIOLATION: host binary embeds Py_Initialize:")
            for line in hits[:10]:
                print("  " + line)
            return 1
        print(
            "PY_EMBED_GATE ok: no Py_Initialize symbol in %s (nm %s)"
            % (binary, " ".join(flags) or "(default)")
        )
        return 0
    print(
        "PY_EMBED_GATE: nm could not read %s: %s" % (binary, last_error),
        file=sys.stderr,
    )
    return 2


if __name__ == "__main__":
    sys.exit(main())
