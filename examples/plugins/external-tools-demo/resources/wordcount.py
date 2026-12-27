#!/usr/bin/env python3
"""Demo external tool: wc-style counter (example plugin payload)."""
import json
import sys

# EN-41-F10: stream in bounded chunks instead of read()-ing the whole file,
# so a file larger than available memory produces a count, not an OOM kill.
CHUNK_SIZE = 1024 * 1024


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: wordcount.py <file>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    total_bytes = 0
    lines = 0
    words = 0
    # wc semantics across chunk boundaries: a word split between two chunks
    # must count once, so track whether the tail of the previous chunk was
    # still inside a word.
    in_word = False
    try:
        with open(path, "rb") as handle:
            while True:
                chunk = handle.read(CHUNK_SIZE)
                if not chunk:
                    break
                total_bytes += len(chunk)
                lines += chunk.count(b"\n")
                parts = chunk.split()
                if parts:
                    words += len(parts)
                    if in_word and not chunk[:1].isspace():
                        words -= 1  # continuation of the previous chunk's word
                # Refreshed on every chunk, whitespace-only ones included: a
                # word ending exactly on a chunk boundary is closed by the
                # blank chunk that follows, not carried into the next word.
                in_word = not chunk[-1:].isspace()
    except OSError as exc:
        print(f"cannot read {path}: {exc}", file=sys.stderr)
        return 1
    result = {
        "success": True,
        "output": path,
        "bytes": total_bytes,
        "lines": lines,
        "words": words,
    }
    print(json.dumps(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
