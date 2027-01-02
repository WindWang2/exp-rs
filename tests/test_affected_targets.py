#!/usr/bin/env python3
"""tests/test_affected_targets.py — unit tests for scripts/dev/affected_targets.py
(GOAL landing-verify-uncompiled-merges-202701 L3).

Hermetic: every test builds a throwaway git repo + build-tree fixture; the
ninja dependency view comes from a fake `ninja` on PATH so no real build
tree is touched. The fail-closed contract is pinned here: a derivation error
must be a non-zero exit with a reason on stderr — never a silent fallback to
the default consumer list.

Run: python3 -m unittest tests/test_affected_targets.py -v
"""

from __future__ import annotations

import importlib.util
import json
import os
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT = REPO_ROOT / "scripts" / "dev" / "affected_targets.py"

_SPEC = importlib.util.spec_from_file_location("affected_targets", SCRIPT)
at = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(at)

DEFAULT_CONSUMERS = "gate_consumer_a gate_consumer_b"

GATE_FIXTURE = f'''#!/usr/bin/env bash
DEFAULT_CONSUMERS="{DEFAULT_CONSUMERS}"
'''


class Fixture:
    """A throwaway repo: root (git) + build dir (compile_commands + fake ninja)."""

    def __init__(self, tmp: Path):
        self.root = tmp / "repo"
        self.build = tmp / "build"
        (self.root / "src").mkdir(parents=True)
        (self.root / "scripts" / "dev").mkdir(parents=True)
        self.build.mkdir(parents=True)
        (self.root / "scripts" / "local-gate.sh").write_text(GATE_FIXTURE)
        subprocess.run(["git", "init", "-q", "-b", "master"], cwd=self.root, check=True)
        subprocess.run(["git", "config", "user.email", "t@example.invalid"],
                       cwd=self.root, check=True)
        subprocess.run(["git", "config", "user.name", "t"], cwd=self.root, check=True)

    def compile_commands(self, entries):
        (self.build / "compile_commands.json").write_text(json.dumps(entries))

    def fake_ninja(self, deps_output: str):
        bindir = self.build / "fakebin"
        bindir.mkdir(exist_ok=True)
        ninja = bindir / "ninja"
        ninja.write_text(f'#!/bin/sh\ncat <<\'NINJA_DEPS\'\n{deps_output}NINJA_DEPS\n')
        ninja.chmod(ninja.stat().st_mode | stat.S_IEXEC)
        return bindir

    def commit_all(self):
        subprocess.run(["git", "add", "-A"], cwd=self.root, check=True)
        subprocess.run(["git", "-c", "commit.gpgsign=false", "commit", "-qm", "fixture"],
                       cwd=self.root, check=True)

    def run(self, env_path=None, extra_args=()):
        env = dict(os.environ)
        if env_path is not None:
            env["PATH"] = f"{env_path}:{env.get('PATH', '')}"
        return subprocess.run(
            [sys.executable, "-I", str(SCRIPT), "--root", str(self.root),
             "--build", str(self.build), "--gate-script",
             str(self.root / "scripts" / "local-gate.sh"), *extra_args],
            capture_output=True, text=True, env=env, timeout=60)


class AffectedTargetsTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="afft-")
        self.fx = Fixture(Path(self._tmp.name))

    def tearDown(self):
        self._tmp.cleanup()

    def test_source_file_maps_via_compile_commands(self):
        src = self.fx.root / "src" / "widget.cpp"
        self.fx.commit_all()
        # the change: an untracked new source the build tree already compiles
        src.write_text("int main(){}\n")
        self.fx.compile_commands([
            {"file": str(src), "output": str(self.fx.build / "src/CMakeFiles/tgt_a.dir/widget.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tgt_a", r.stdout.split())
        self.assertIn("gate_consumer_a", r.stdout.split())

    def test_clean_tree_outputs_exactly_default_consumers(self):
        (self.fx.root / "src" / "a.cpp").write_text("int x;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"),
             "command": "c++"}])
        self.fx.commit_all()
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.split(), sorted(DEFAULT_CONSUMERS.split()))

    def test_header_maps_via_ninja_deps(self):
        self.fx.commit_all()
        (self.fx.root / "src" / "foo.h").write_text("#pragma once\n")
        (self.fx.root / "src" / "y.cpp").write_text('#include "foo.h"\n')
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/y.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/tgt_b.dir/y.cpp.o"),
             "command": "c++"}])
        # real ninja prints outputs relative to the build dir; deps absolute
        fake = self.fx.fake_ninja(
            f"src/CMakeFiles/tgt_b.dir/y.cpp.o: #deps 2, deps mtime 1\n"
            f"    {self.fx.root}/src/y.cpp\n"
            f"    {self.fx.root}/src/foo.h\n\n")
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run(env_path=fake)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tgt_b", r.stdout.split())

    def test_header_missing_from_deps_falls_back_and_reports_unresolved(self):
        self.fx.commit_all()
        (self.fx.root / "src" / "lonely.h").write_text("#pragma once\n")
        (self.fx.root / "src" / "lonely.cpp").write_text("int y;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/lonely.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/tgt_c.dir/lonely.cpp.o"),
             "command": "c++"}])
        fake = self.fx.fake_ninja("")  # empty deps view
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run(env_path=fake)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tgt_c", r.stdout.split())
        # the deps lookup failure must be LISTED even though the same-name
        # .cpp fallback covered the target (autonomy default 2: unresolved
        # headers are reported, not silently absorbed)
        self.assertIn("headers not in ninja deps", r.stderr)
        self.assertIn("src/lonely.h", r.stderr)

    def test_missing_compile_commands_fails_closed(self):
        (self.fx.root / "src" / "a.cpp").write_text("int x;\n")
        self.fx.commit_all()
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("compile_commands.json", r.stderr)
        self.assertEqual(r.stdout.strip(), "")

    def test_unknown_output_shape_fails_closed(self):
        (self.fx.root / "src" / "a.cpp").write_text("int x;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"), "output": "weird.o", "command": "c++"}])
        self.fx.commit_all()
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("CMakeFiles", r.stderr)

    def test_gate_constant_missing_fails_closed(self):
        (self.fx.root / "src" / "a.cpp").write_text("int x;\n")
        (self.fx.root / "scripts" / "local-gate.sh").write_text("#!/bin/sh\n# no constant\n")
        self.fx.compile_commands([])
        r = self.fx.run()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("DEFAULT_CONSUMERS", r.stderr)

    def test_multi_target_source_yields_both_targets(self):
        src = self.fx.root / "src" / "shared.cpp"
        self.fx.commit_all()
        src.write_text("int s;\n")
        self.fx.compile_commands([
            {"file": str(src), "output": str(self.fx.build / "a/CMakeFiles/lib_a.dir/shared.cpp.o"), "command": "c++"},
            {"file": str(src), "output": str(self.fx.build / "b/CMakeFiles/tst_b.dir/shared.cpp.o"), "command": "c++"},
        ])
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        names = r.stdout.split()
        self.assertIn("lib_a", names)
        self.assertIn("tst_b", names)

    def test_non_compiled_file_is_excluded_and_explained(self):
        self.fx.commit_all()
        (self.fx.root / "docs").mkdir(exist_ok=True)
        (self.fx.root / "docs" / "note.md").write_text("note\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"), "command": "c++"}])
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run(extra_args=("--explain", "-"))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("non-compiled", r.stdout)
        names = r.stdout.strip().splitlines()[-1].split()
        self.assertNotIn("note.md", names)

    def test_changed_files_view_matches_pin_impact_semantics(self):
        # rename judged by destination; quoted paths unquoted
        old = self.fx.root / "src" / "old.cpp"
        new = self.fx.root / "src" / "renamed.cpp"
        old.write_text("int o;\n")
        self.fx.compile_commands([
            {"file": str(new), "output": str(self.fx.build / "s/CMakeFiles/tgt_d.dir/renamed.cpp.o"), "command": "c++"}])
        self.fx.commit_all()
        subprocess.run(["git", "mv", "src/old.cpp", "src/renamed.cpp"], cwd=self.fx.root, check=True)
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tgt_d", r.stdout.split())

    def test_diff_base_is_unioned_with_status(self):
        # b.cpp stays a working-tree change (status view); c.cpp lands in the
        # second commit (diff-vs-base view). --base must UNION both — the
        # gate runs after commits, and a diff-only view would switch off
        # exactly then (check_source_pin_impact.changed_files contract).
        self.fx.commit_all()
        src = self.fx.root / "src" / "b.cpp"
        src.write_text("int b;\n")
        self.fx.compile_commands([
            {"file": str(src), "output": str(self.fx.build / "s/CMakeFiles/tgt_e.dir/b.cpp.o"), "command": "c++"}])
        committed = self.fx.root / "src" / "c.cpp"
        committed.write_text("int c;\n")
        # c.cpp is configured too (it is a live source; R2-02 makes unknown
        # live sources fail-closed); b.cpp stays a working-tree change for
        # the status half of the union
        self.fx.compile_commands([
            {"file": str(src), "output": str(self.fx.build / "s/CMakeFiles/tgt_e.dir/b.cpp.o"), "command": "c++"},
            {"file": str(committed), "output": str(self.fx.build / "s/CMakeFiles/tgt_f.dir/c.cpp.o"), "command": "c++"}])
        subprocess.run(["git", "add", "src/c.cpp"], cwd=self.fx.root, check=True)
        subprocess.run(["git", "-c", "commit.gpgsign=false", "commit", "-qm", "second"],
                       cwd=self.fx.root, check=True)
        r = self.fx.run(extra_args=("--base", "HEAD~1"))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("tgt_e", r.stdout.split())  # status half
        self.assertIn("tgt_f", r.stdout.split())  # diff half

    def test_new_unregistered_shape_new_target_maps_from_cmake_text(self):
        # The #3025/#3050 incident shape: a test target registered since the
        # last configure — compile_commands.json is stale and does not know
        # the source. The registration text must supply the target.
        self.fx.commit_all()
        (self.fx.root / "tests").mkdir(exist_ok=True)
        (self.fx.root / "tests" / "test_brand_new.cpp").write_text("int t;\n")
        (self.fx.root / "tests" / "CMakeLists.txt").write_text(
            "sicnu_add_test(test_brand_new TIMEOUT 300)\n")
        # a stale-but-configured tree: knows other sources, not the new one
        (self.fx.root / "src" / "a.cpp").write_text("int a;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"),
             "command": "c++"}])
        r = self.fx.run(env_path=self.fx.build / "fakebin")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("test_brand_new", r.stdout.split())

    def test_unregistered_test_source_fails_closed(self):
        # a changed tests/*.cpp compiled by NO target is the #3025 incident —
        # the derivation must fail loudly, never silently skip it
        self.fx.commit_all()
        (self.fx.root / "tests").mkdir(exist_ok=True)
        (self.fx.root / "tests" / "orphan_test.cpp").write_text("int o;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("orphan_test.cpp", r.stderr)
        self.assertIn("compiled by NO target", r.stderr)

    def test_deps_block_with_windows_drive_letter_parses(self):
        # review #1 P2-2: ninja -t deps prints C:\\...\\x.obj: #deps N on
        # Windows; the block rule must not truncate at the drive colon.
        (self.fx.root / "src" / "win.h").write_text("#pragma once\n")
        self.fx.commit_all()
        (self.fx.root / "src" / "win.h").write_text("#pragma once\n// change\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/tgt_w.dir/a.cpp.o"),
             "command": "c++"}])
        fake = self.fx.fake_ninja(
            "C:\\b\\CMakeFiles\\tgt_w.dir\\a.cpp.obj: #deps 2, deps mtime 1\n"
            "    C:\\src\\a.cpp\n"
            "    C:\\src\\win.h\n\n")
        r = self.fx.run(env_path=fake)
        self.assertEqual(r.returncode, 0, r.stderr)
        # the drive-letter block parses (no crash); its targets are not in
        # compile_commands of this Linux-path fixture, so the same-name
        # fallback (none) leaves it unresolved-but-reported rather than
        # silently dropped: the header is listed on stderr.
        self.assertIn("win.h", r.stderr)

    def test_cmake_stem_map_skips_function_definitions(self):
        # review #1 P3-1: function(sicnu_add_test NAME) must not register a
        # phantom NAME -> NAME mapping.
        self.fx.commit_all()
        (self.fx.root / "tests").mkdir(exist_ok=True)
        (self.fx.root / "tests" / "CMakeLists.txt").write_text(
            "function(sicnu_add_test NAME)\n  add_executable(${NAME} ${NAME}.cpp)\nendfunction()\n")
        (self.fx.root / "tests" / "NAME.cpp").write_text("int n;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        # tests/NAME.cpp is compiled by no real target -> fail-closed, not
        # mapped to a phantom NAME target
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("NAME.cpp", r.stderr)

    def test_live_src_source_unknown_to_stale_compile_commands_fails_closed(self):
        # review #2 R2-02: a live src/ file absent from a stale
        # compile_commands.json (new file / rename since configure) must
        # FAIL the derivation, not vanish.
        self.fx.commit_all()
        (self.fx.root / "src" / "brand_new_algo.cpp").write_text("int a;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/other.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/other.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("brand_new_algo.cpp", r.stderr)
        self.assertIn("compiled by NO configured target", r.stderr)

    def test_deleted_src_source_is_skipped_not_failed(self):
        # a deleted .cpp that a stale compile_commands still knows maps to its
        # old target (harmless); one it never knew is skipped with a trace.
        self.fx.commit_all()
        (self.fx.root / "src" / "gone.cpp").write_text("int g;\n")
        subprocess.run(["git", "add", "-A"], cwd=self.fx.root, check=True)
        subprocess.run(["git", "-c", "commit.gpgsign=false", "commit", "-qm", "add"],
                       cwd=self.fx.root, check=True)
        (self.fx.root / "src" / "gone.cpp").unlink()
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/other.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/other.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.split(), sorted(DEFAULT_CONSUMERS.split()))

    def test_wrapper_registered_new_test_maps_via_cmake_text(self):
        # review #2 R2-11d: sicnu_add_io_test(NAME …) and friends take NAME
        # first and compile NAME.cpp — the stem map must know them.
        self.fx.commit_all()
        (self.fx.root / "tests").mkdir(exist_ok=True)
        (self.fx.root / "tests" / "test_io_brand_new.cpp").write_text("int t;\n")
        (self.fx.root / "tests" / "CMakeLists.txt").write_text(
            "sicnu_add_io_test(test_io_brand_new TIMEOUT 120)\n")
        (self.fx.root / "src" / "a.cpp").write_text("int a;\n")
        self.fx.compile_commands([
            {"file": str(self.fx.root / "src/a.cpp"),
             "output": str(self.fx.build / "src/CMakeFiles/libx.dir/a.cpp.o"),
             "command": "c++"}])
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("test_io_brand_new", r.stdout.split())

    def test_large_derivation_prints_hint_but_stays_zero(self):
        src = self.fx.root / "src" / "big.cpp"
        self.fx.commit_all()
        src.write_text("int b;\n")
        entries = [{"file": str(src),
                    "output": str(self.fx.build / f"s/CMakeFiles/t{i}.dir/big.cpp.o"),
                    "command": "c++"} for i in range(70)]
        self.fx.compile_commands(entries)
        subprocess.run(["git", "status", "--porcelain"], cwd=self.fx.root, check=True)
        r = self.fx.run()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertGreaterEqual(len(r.stdout.split()), 70)
        self.assertIn("exceed 60", r.stderr)


if __name__ == "__main__":
    unittest.main()
