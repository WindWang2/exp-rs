#!/usr/bin/env python3
"""EN-41-F10 regression: the demo wordcount payload must stream, not slurp.

The external-tools-demo payload used to `handle.read()` the whole file, so a
file larger than available memory OOM-killed the tool process instead of
producing a count. The payload now streams in fixed chunks; this test pins
the wc-compatible output (bytes/lines/words, including words straddling the
1 MiB chunk boundary) so the streaming rewrite cannot silently drift.
"""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
SCRIPT = (REPO / "examples/plugins/external-tools-demo/resources/wordcount.py")


def run_wordcount(path):
    proc = subprocess.run(
        [sys.executable, "-I", str(SCRIPT), str(path)],
        capture_output=True, text=True, timeout=120,
    )
    return proc


class WordcountStreamingTest(unittest.TestCase):
    def test_counts_match_whole_file_semantics(self):
        # ~2.5 MiB of tokens so several chunk boundaries land inside words;
        # expected values computed by an independent whole-file read in this
        # test process (safe: the fixture is a few MiB).
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "mix.bin"
            tokens = [b"alpha", b"b", b"gam ma", b"delta42", b"\xc3\xa4x"]
            seps = [b" ", b"\n", b"\t", b"  \n"]
            blob = bytearray()
            i = 0
            while len(blob) < 2 * 1024 * 1024 + 37:
                blob += seps[i % len(seps)]
                blob += tokens[i % len(tokens)]
                i += 1
            path.write_bytes(bytes(blob))

            proc = run_wordcount(path)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            result = json.loads(proc.stdout)

            data = path.read_bytes()
            self.assertEqual(result["bytes"], len(data))
            self.assertEqual(result["lines"], data.count(b"\n"))
            self.assertEqual(result["words"], len(data.split()))
            self.assertTrue(result["success"])

    def test_edge_case_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, blob, expected in [
                ("empty.bin", b"", (0, 0, 0)),
                ("space.bin", b"   \n\n \t  \n", (10, 3, 0)),
                ("one.bin", b"word", (4, 0, 1)),
                ("noeol.bin", b"a b  c\nd ", (9, 1, 4)),  # trailing space, no final newline
            ]:
                path = Path(tmp) / name
                path.write_bytes(blob)
                proc = run_wordcount(path)
                self.assertEqual(proc.returncode, 0, proc.stderr)
                result = json.loads(proc.stdout)
                self.assertEqual(
                    (result["bytes"], result["lines"], result["words"]),
                    expected,
                    name,
                )

    def test_word_ending_on_chunk_boundary_then_blank_run(self):
        # A token that ends exactly on the 1 MiB chunk boundary followed by a
        # whole-chunk run of whitespace: the in-word flag must reset on the
        # whitespace-only chunk, or the next chunk's first word is discounted
        # as a continuation of a word that already ended.
        mib = 1024 * 1024
        with tempfile.TemporaryDirectory() as tmp:
            for name, blob in [
                ("blank-nl.bin", b"x" * mib + b"\n" * mib + b"y"),
                ("blank-sp.bin", b"x" * mib + b" " * mib + b"y z"),
                ("blank-nl2.bin", b"x" * mib + b"\n" * (2 * mib) + b"y"),
            ]:
                path = Path(tmp) / name
                path.write_bytes(blob)
                proc = run_wordcount(path)
                self.assertEqual(proc.returncode, 0, proc.stderr)
                result = json.loads(proc.stdout)
                self.assertEqual(result["bytes"], len(blob), name)
                self.assertEqual(result["words"], len(blob.split()), name)

    def test_missing_file_fails_closed(self):
        proc = run_wordcount("/nonexistent/wordcount-probe.bin")
        self.assertEqual(proc.returncode, 1)
        self.assertIn("cannot read", proc.stderr)


if __name__ == "__main__":
    unittest.main()
