"""tests/test_source_pin_impact.py — unit tests for the GOAL-02 D pin-impact
derivation: literal scanning, pin map, CMake target attribution, registry
parsing (ctest --show-only=json-v1), name resolution, regex escaping and the
cache round trip, plus the CLI (temp git repo + cached registry: no build tree, no ctest).

Run: python3 -B -m unittest tests/test_source_pin_impact.py -v
"""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

# Importing the checker must not leave scripts/dev/__pycache__/ in the source
# tree (the I2 pollution shape) when run without -B, e.g. as the completion
# gate's literal `python3 -m unittest` command (review 3-11).
sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "scripts" / "dev"))
import check_source_pin_impact as cpi  # noqa: E402


def registry_doc():
    """Shapes taken from the real registry: a prefixed Catch2 binary, two
    static-lane binaries registered WITHOUT a prefix, a direct add_test, and
    NOT_BUILT placeholders (empty command)."""
    return {"tests": [
        {"name": "test_wave5_pins::wave5 #2725: data doctor export warns on failure",
         "command": ["/b/tests/test_wave5_pins", "wave5 #2725: data doctor export warns on failure"]},
        {"name": "perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]",
         "command": ["/b/tests/test_static_a", "perf observatory verify: O6 baselines before all runs \\[F-O-scripts-02-03\\]"]},
        {"name": "static A second case",
         "command": ["/b/tests/test_static_a", "static A second case"]},
        {"name": "static B only case",
         "command": ["/b/tests/test_static_b", "static B only case"]},
        {"name": "test_helpers_host::uses helpers",
         "command": ["/b/tests/test_helpers_host", "uses helpers"]},
        {"name": "test_i18n_string_audit",
         "command": ["python3.12", "audit_i18n_strings.py", "--files"]},
        {"name": "test_never_built_NOT_BUILT", "command": []},
        {"name": "test_unrelated::case", "command": ["/b/tests/test_unrelated", "case"]},
    ]}


class LiteralScanTest(unittest.TestCase):
    def test_source_contract_shapes_are_pinned(self):
        src = r'''
        const QString text = readSource( QStringLiteral( "src/app/dialogs/data_doctor_dialog.cpp" ) );
        requireSourceContract( "src/processing/algorithms/geometric_transform.cpp",
          { "needle one", "needle two" } );
        '''
        hits = cpi.pinned_paths_in(src)
        self.assertEqual(hits, {"src/app/dialogs/data_doctor_dialog.cpp",
                                "src/processing/algorithms/geometric_transform.cpp"})

    def test_script_cmake_and_leading_slash_paths_are_pinned(self):
        src = r'''
        const QString script = readText( QStringLiteral( "scripts/bench/perf_observatory_verify.py" ) );
        FILE *f = std::fopen( SICNU_SOURCE_DIR "/src/app/main.cpp", "rb" );
        CHECK( script.contains( QStringLiteral( "file(WRITE \"${_ctest_file}\"" ) ) ); // cmake/SicnuCatchAddTests.cmake
        '''
        self.assertEqual(cpi.pinned_paths_in(src),
                         {"scripts/bench/perf_observatory_verify.py", "src/app/main.cpp"})

    def test_comments_are_stripped_before_scanning(self):
        src = r'''
        // pins "src/not/a/real/file.cpp" in a comment
        /* and "scripts/also/not/real.py" in a block comment */
        CHECK( text.contains( QStringLiteral( "some needle string" ) ) );
        '''
        self.assertEqual(cpi.pinned_paths_in(src), set())

    def test_include_lines_are_not_pins(self):
        # adversarial review #1: an #include names what the test compiles
        # against, not a contract pinned as text; counting it produced a
        # 144 KB fragment for one widely included header.
        src = r'''
        #include "data/raster/gdal_dataset_wrapper.h"
        #  include <QString>
        #include "src/app/obia/rs_obia_main_window.h"
        void f();
        '''
        self.assertEqual(cpi.pinned_paths_in(src), set())

    def test_unknown_root_and_extension_are_ignored(self):
        src = r'''
        x("refs/qgis/some/file.cpp");
        y("src/thing.txt.tmp");
        z("src/dir/no_extension");
        w("https://example.com/src/remote/file.cpp");
        '''
        self.assertEqual(cpi.pinned_paths_in(src), set())


class PinMapTest(unittest.TestCase):
    def test_map_is_derived_from_tree(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tests" / "sub").mkdir(parents=True)
            (root / "tests" / "test_a.cpp").write_text('x( "src/app/dialogs/data_doctor_dialog.cpp" );')
            (root / "tests" / "sub" / "test_b.cpp").write_text(
                'x( "src/app/dialogs/data_doctor_dialog.cpp" );\ny( "scripts/bench/perf_observatory_verify.py" );')
            (root / "tests" / "test_c.cpp").write_text('nothing pinned here')
            pin_map, files = cpi.derive_pin_map(root)
            self.assertEqual(files, ["tests/sub/test_b.cpp", "tests/test_a.cpp", "tests/test_c.cpp"])
            self.assertEqual(pin_map, {
                "src/app/dialogs/data_doctor_dialog.cpp": {"tests/sub/test_b.cpp", "tests/test_a.cpp"},
                "scripts/bench/perf_observatory_verify.py": {"tests/sub/test_b.cpp"},
            })


class ChangedFilesTest(unittest.TestCase):
    def test_porcelain_renames_point_at_the_destination(self):
        captured = {}

        def fake_git(*args, cwd):
            captured["args"] = args
            return ' M src/a.cpp\n?? "docs/new file.md"\nR  "old/name.cpp" -> "src/new_name.cpp"\n'

        orig = cpi.git
        cpi.git = fake_git
        try:
            files = cpi.changed_files(Path("."), None)
        finally:
            cpi.git = orig
        self.assertEqual(captured["args"], ("status", "--porcelain"))
        self.assertEqual(files, {"src/a.cpp", "docs/new file.md", "src/new_name.cpp"})

    def test_diff_ref_is_unioned_with_the_working_tree(self):
        # adversarial review #2: a committed change is still a change — the
        # gate runs after the commit, so status-only would switch the check off.
        calls = []

        def fake_git(*args, cwd):
            calls.append(args)
            if args[:2] == ("diff", "--name-only"):
                return "cmake/SicnuCatchAddTests.cmake\n"
            return ' M src/a.cpp\n?? src/new.cpp\n'

        orig = cpi.git
        cpi.git = fake_git
        try:
            files = cpi.changed_files(Path("."), "merge-base-sha")
        finally:
            cpi.git = orig
        self.assertEqual(files, {"cmake/SicnuCatchAddTests.cmake", "src/a.cpp", "src/new.cpp"})
        self.assertEqual(calls, [("status", "--porcelain"), ("diff", "--name-only", "merge-base-sha")])


class CMakeTargetMapTest(unittest.TestCase):
    def _tree(self, tmp: str, cmake_text: str, stems: list[str]) -> Path:
        root = Path(tmp)
        (root / "tests" / "support").mkdir(parents=True)
        for stem in stems:
            d = root / "tests" / ("support" if stem.startswith("helper") else "")
            d.mkdir(parents=True, exist_ok=True)
            (d / f"{stem}.cpp").write_text("")
        (root / "tests" / "CMakeLists.txt").write_text(cmake_text)
        return root

    def test_secondary_tu_is_attributed_to_its_targets(self):
        cmake = (
            "add_executable(test_host test_host.cpp support/helper_parsers.cpp)\n"
            "qt_add_executable(test_gui test_gui.cpp ${CMAKE_SOURCE_DIR}/tests/support/helper_parsers.cpp)\n"
            "add_executable(test_alone test_alone.cpp)\n"
        )
        stems = ["test_host", "test_gui", "test_alone", "helper_parsers"]
        with tempfile.TemporaryDirectory() as tmp:
            m = cpi.cmake_target_map(self._tree(tmp, cmake, stems).resolve() / "tests", set(stems))
        self.assertEqual(m, {"helper_parsers": {"test_gui", "test_host"}})

    def test_function_bodies_with_variable_targets_are_skipped(self):
        cmake = (
            "function(sicnu_add NAME)\n"
            "  add_executable(${NAME} ${NAME}.cpp support/helper_shared.cpp)\n"
            "endfunction()\n"
        )
        stems = ["helper_shared"]
        with tempfile.TemporaryDirectory() as tmp:
            m = cpi.cmake_target_map(self._tree(tmp, cmake, stems).resolve() / "tests", set(stems))
        self.assertEqual(m, {})

    def test_production_sources_listed_in_a_test_are_not_attributed(self):
        # src/ files compiled into a test are not tests/**/*.cpp: ignored.
        cmake = "add_executable(test_x test_x.cpp ${CMAKE_SOURCE_DIR}/src/processing/algorithms/a.cpp)\n"
        with tempfile.TemporaryDirectory() as tmp:
            m = cpi.cmake_target_map(self._tree(tmp, cmake, ["test_x"]).resolve() / "tests", {"test_x"})
        self.assertEqual(m, {})


class RegistryTest(unittest.TestCase):
    def test_names_group_by_owning_executable_regardless_of_prefix(self):
        reg = cpi.parse_registry(registry_doc())
        self.assertEqual(reg.by_exe["test_static_a"],
                         ["perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]",
                          "static A second case"])
        self.assertIn("test_wave5_pins::wave5 #2725: data doctor export warns on failure",
                      reg.by_exe["test_wave5_pins"])
        # direct add_test: command[0] is the interpreter, not a path under tests
        self.assertNotIn("python3.12", reg.by_exe)
        self.assertIn("test_i18n_string_audit", reg.names)

    def test_not_built_placeholders_are_collected(self):
        reg = cpi.parse_registry(registry_doc())
        self.assertEqual(reg.not_built, {"test_never_built"})

    def test_cache_round_trip(self):
        reg = cpi.parse_registry(registry_doc())
        again = cpi.parse_registry(cpi.registry_to_doc(reg))
        self.assertEqual(again.by_exe, reg.by_exe)
        self.assertEqual(again.not_built, reg.not_built)
        # regrouped by executable on the way back: same names, any order
        self.assertEqual(sorted(again.names), sorted(reg.names))


class ResolveTest(unittest.TestCase):
    REG = cpi.parse_registry(registry_doc())

    def test_prefixed_binary_resolves_by_target(self):
        names, unbuilt, mapped = cpi.resolve("tests/test_wave5_pins.cpp", {}, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(unbuilt, [])
        self.assertEqual(names, ["test_wave5_pins::wave5 #2725: data doctor export warns on failure"])

    def test_static_lane_without_prefix_resolves_through_command(self):
        # The name carries no binary prefix — a stem-prefix matcher would
        # MISS this (the false negative this resolver exists to prevent).
        names, unbuilt, mapped = cpi.resolve("tests/test_static_a.cpp", {}, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(names, ["perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]",
                                 "static A second case"])

    def test_secondary_tu_resolves_through_the_cmake_map(self):
        stem_targets = {"helper_parsers": {"test_host", "test_helpers_host"}}
        names, _, mapped = cpi.resolve("tests/support/helper_parsers.cpp", stem_targets, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(names, ["test_helpers_host::uses helpers"])

    def test_source_that_is_its_own_target_and_a_secondary_tu_resolves_both(self):
        # adversarial review #7
        stem_targets = {"test_helpers_host": {"test_host"}}
        names, _, mapped = cpi.resolve("tests/test_helpers_host.cpp", stem_targets, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(names, ["test_helpers_host::uses helpers"])

    def test_not_built_target_is_reported_not_dropped(self):
        names, unbuilt, mapped = cpi.resolve("tests/test_never_built.cpp", {}, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(names, [])
        self.assertEqual(unbuilt, ["test_never_built"])

    def test_unknown_source_is_unmapped(self):
        names, unbuilt, mapped = cpi.resolve("tests/test_dead_file.cpp", {}, self.REG)
        self.assertEqual((names, unbuilt, mapped), ([], [], False))

    def test_direct_add_test_named_like_the_target_resolves(self):
        names, _, mapped = cpi.resolve("tests/test_i18n_string_audit.cpp", {}, self.REG)
        self.assertTrue(mapped)
        self.assertEqual(names, ["test_i18n_string_audit"])


class RegexEscapeTest(unittest.TestCase):
    def test_only_regex_specials_are_escaped(self):
        name = "perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]"
        self.assertEqual(
            cpi.regex_escape(name),
            r"perf observatory verify: O6 baselines before all runs \[F-O-scripts-02-03\]")
        self.assertEqual(cpi.regex_escape("a::b (c) d.e"), r"a::b \(c\) d\.e")
        # no Python-style escapes CMake's engine may not understand
        for ch in " -#&~":
            self.assertNotIn("\\" + ch, cpi.regex_escape(f"x{ch}y"))


class CliTest(unittest.TestCase):
    """End to end through main(): temp git repo + cached registry (no ctest)."""

    SCRIPT = Path(cpi.__file__)

    def _repo(self, tmp: str, registry: dict) -> Path:
        root = Path(tmp)
        (root / "src").mkdir()
        (root / "tests").mkdir()
        (root / "src" / "a.cpp").write_text("int a;\n")
        (root / "src" / "b.cpp").write_text("int b;\n")
        (root / "src" / "untouched.cpp").write_text("int u;\n")
        (root / "tests" / "test_multi.cpp").write_text(
            'x("src/a.cpp"); y("src/b.cpp");\n')
        (root / "tests" / "test_nb.cpp").write_text('x("src/a.cpp");\n')
        (root / "tests" / "test_clean.cpp").write_text('x("src/untouched.cpp");\n')
        (root / "tests" / "CMakeLists.txt").write_text("")
        git = ["git", "-C", str(root), "-c", "user.email=t@example.invalid", "-c", "user.name=t",
               "-c", "commit.gpgsign=false"]
        for args in (["init", "-q"], ["add", "-A"], ["commit", "-qm", "base"]):
            subprocess.run(git + args, check=True, capture_output=True)
        (root / "registry.json").write_text(json.dumps(registry))
        return root

    def _run(self, root: Path, *extra: str):
        env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
        return subprocess.run(
            [sys.executable, "-B", str(self.SCRIPT), "--root", str(root),
             "--registry", str(root / "registry.json"), *extra],
            capture_output=True, text=True, env=env)

    REGISTRY = {"tests": [
        {"name": "test_multi::case one", "command": ["/b/tests/test_multi", "case one"]},
        {"name": "test_multi::case two", "command": ["/b/tests/test_multi", "case two"]},
        {"name": "test_nb_NOT_BUILT", "command": []},
        {"name": "test_clean::case", "command": ["/b/tests/test_clean", "case"]},
    ]}

    def test_multi_pin_source_is_selected_once(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._repo(tmp, self.REGISTRY)
            (root / "src" / "a.cpp").write_text("int a2;\n")
            (root / "src" / "b.cpp").write_text("int b2;\n")
            out = self._run(root, "--tests")
            self.assertEqual(out.returncode, 0, out.stderr)
            self.assertEqual(out.stdout.strip(), "test_multi::case one|test_multi::case two|test_nb_NOT_BUILT")
            self.assertIn("2 changed pinned file(s); 3 test(s) selected (2 resolved, 1 not-built placeholder(s)); 0 unmapped", out.stderr)
            # report mode: same content, exit 1 because impact exists
            rep = self._run(root)
            self.assertEqual(rep.returncode, 1)
            self.assertEqual(rep.stdout.count("RESOLVED   tests/test_multi.cpp"), 2)  # listed under each pinned file
            self.assertIn("NOT_BUILT tests/test_nb.cpp (target test_nb)", rep.stdout)

    def test_no_pinned_change_exits_0_with_empty_fragment(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._repo(tmp, self.REGISTRY)
            (root / "src" / "untouched.cpp").write_text("int u2;\n")
            (root / "src" / "new_file.cpp").write_text("int n;\n")   # pinned by nobody
            out = self._run(root, "--tests")
            self.assertEqual(out.returncode, 0, out.stderr)
            # test_clean's pin changed: selected; the untracked file is pinned by nobody
            self.assertEqual(out.stdout.strip(), "test_clean::case")
            self.assertIn("1 changed pinned file(s)", out.stderr)
            rep = self._run(root)
            self.assertEqual(rep.returncode, 1)
            (root / "src" / "untouched.cpp").write_text("int u;\n")
            (root / "src" / "new_file.cpp").unlink()
            clean = self._run(root)
            self.assertEqual(clean.returncode, 0, clean.stdout + clean.stderr)
            self.assertIn("no changed file is pinned", clean.stdout)
            clean_tests = self._run(root, "--tests")
            self.assertEqual(clean_tests.returncode, 0, clean_tests.stderr)
            # review #3: stdout carries the fragment only — the gate merges it verbatim
            self.assertEqual(clean_tests.stdout, "")
            self.assertIn("no changed file is pinned", clean_tests.stderr)

    def test_oversized_selection_is_refused_with_targets_named(self):
        # adversarial review #1: one argv cannot exceed MAX_ARG_STRLEN; refuse
        # loudly instead of letting ctest die with E2BIG.
        big = {"tests": [
            {"name": f"test_big::case {i} " + "x" * 90, "command": ["/b/tests/test_big", f"case {i}"]}
            for i in range(1200)
        ]}
        with tempfile.TemporaryDirectory() as tmp:
            root = self._repo(tmp, big)
            (root / "src" / "b.cpp").write_text("int b2;\n")
            (root / "tests" / "test_big.cpp").write_text('x("src/b.cpp");\n')
            # every pinning source resolvable: only test_big pins b.cpp
            (root / "tests" / "test_nb.cpp").write_text('x("src/untouched.cpp");\n')
            (root / "tests" / "test_multi.cpp").write_text('x("src/untouched.cpp");\n')
            subprocess.run(["git", "-C", str(root), "add", "-A"], check=True, capture_output=True)
            out = self._run(root, "--diff", "HEAD", "--tests")
            self.assertEqual(out.returncode, 4, out.stderr)
            self.assertEqual(out.stdout, "")
            self.assertIn("SELECTION TOO LARGE", out.stderr)
            self.assertIn("--target test_big", out.stderr)

    def test_diff_ref_mode_and_unmapped(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._repo(tmp, {"tests": [{"name": "other::x", "command": ["/b/tests/other", "x"]}]})
            (root / "src" / "a.cpp").write_text("int a2;\n")
            out = self._run(root, "--diff", "HEAD", "--tests")
            self.assertEqual(out.returncode, 3, out.stderr)   # review #4: a pin that cannot run fails the run
            self.assertEqual(out.stdout.strip(), "")   # never a fragment with a non-zero exit
            self.assertIn("2 unmapped source(s)", out.stderr)
            self.assertIn("UNMAPPED   tests/test_nb.cpp", out.stderr)


class GateMergeTest(unittest.TestCase):
    """The ctest-step merge in scripts/local-gate.sh (work package D): a
    sandboxed copy of the gate, a fake checker under scripts/dev/ and a fake
    ctest first on PATH — no build tree, no real ctest. Each case asserts the
    -R selection the gate hands to ctest and the exit code it reports."""

    GATE = Path(cpi.__file__).resolve().parent.parent / "local-gate.sh"
    SKIP = "configure,build,node,translations,words,github"
    DEFAULT = ("test_run_record|test_run_record_store|test_run_history|test_run_rerun|"
               "test_run_history_cross_project|test_run_record_export|cli_history_export|"
               "cli_history|test_theme_selector_parity")
    FAKE_CHECKER = (
        "import os, sys\n"
        "with open(os.path.join(os.environ['SBX'], 'checker-args.txt'), 'a') as fh:\n"
        "    fh.write(' '.join(sys.argv[1:]) + '\\n')\n"
        "sys.stdout.write(os.environ.get('FAKE_PIN_STDOUT', ''))\n"
        "sys.stderr.write(os.environ.get('FAKE_PIN_STDERR', ''))\n"
        "sys.exit(int(os.environ.get('FAKE_PIN_RC', '0')))\n")
    FAKE_CTEST = "#!/bin/sh\nprintf '%s\\n' \"$*\" >> \"$SBX/ctest-args.txt\"\necho 'Test #1: fake'\n"
    REPORT = ("pin-impact: 1 changed pinned file(s); 2 test(s) selected "
              "(2 resolved, 0 not-built placeholder(s)); 0 unmapped source(s)\n")

    def _sandbox(self, tmp: str) -> Path:
        root = Path(tmp)
        (root / "scripts" / "dev").mkdir(parents=True)
        (root / "bin").mkdir()
        (root / "no-hooks").mkdir()
        shutil.copy(self.GATE, root / "scripts" / "local-gate.sh")
        (root / "scripts" / "dev" / "check_source_pin_impact.py").write_text(self.FAKE_CHECKER)
        ctest = root / "bin" / "ctest"
        ctest.write_text(self.FAKE_CTEST)
        ctest.chmod(0o755)
        git = ["git", "-C", str(root), "-c", "user.email=t@example.invalid", "-c", "user.name=t",
               "-c", "commit.gpgsign=false", "-c", f"core.hooksPath={root / 'no-hooks'}"]
        for args in (["init", "-q"], ["add", "-A"], ["commit", "-qm", "base"],
                     ["update-ref", "refs/remotes/origin/master", "HEAD"]):
            subprocess.run(git + args, check=True, capture_output=True)
        return root

    def _gate(self, root: Path, *extra: str, **fake: str):
        env = {k: v for k, v in os.environ.items() if k not in ("PYTHONHOME", "PYTHONPATH")}
        env.update(PATH=f"{root / 'bin'}:/usr/bin:/bin", SBX=str(root), **fake)
        return subprocess.run(
            ["bash", str(root / "scripts" / "local-gate.sh"), "--fast", "--skip", self.SKIP, *extra],
            capture_output=True, text=True, env=env, cwd=root)

    @staticmethod
    def _selections(root: Path) -> list:
        """The -R value of every ctest invocation, in order."""
        lines = (root / "ctest-args.txt").read_text().splitlines()
        # the run invocation appends --output-on-failure after the regex
        return [line.split(" -R ", 1)[1].split(" --output-on-failure", 1)[0] for line in lines]

    def test_fragment_is_merged_after_the_default_families(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._sandbox(tmp)
            out = self._gate(root, FAKE_PIN_STDOUT="test_pins::a|test_pins::b", FAKE_PIN_STDERR=self.REPORT)
            self.assertEqual(out.returncode, 0, out.stderr + out.stdout)
            self.assertEqual(self._selections(root), [f"{self.DEFAULT}|test_pins::a|test_pins::b"] * 2)
            self.assertIn(self.REPORT.strip(), out.stdout)   # summary line echoed
            self.assertRegex(out.stdout, r"(?m)^\[gate\] ctest\s+PASS$")

    def test_checker_receives_the_merge_base_as_diff_ref(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._sandbox(tmp)
            self._gate(root, FAKE_PIN_STDOUT="test_pins::a", FAKE_PIN_STDERR=self.REPORT)
            head = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"],
                                  check=True, capture_output=True, text=True).stdout.strip()
            self.assertEqual(
                (root / "checker-args.txt").read_text().splitlines(),
                [f"--root {root} --build-dir {root}/.build/linux-dev --diff {head} --tests"])

    def test_nonzero_checker_exit_revokes_the_ctest_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._sandbox(tmp)
            for rc in (3, 4, 2):
                (root / "ctest-args.txt").unlink(missing_ok=True)
                out = self._gate(root, FAKE_PIN_RC=str(rc), FAKE_PIN_STDERR="UNMAPPED   tests/x.cpp (target t)\n")
                self.assertNotEqual(out.returncode, 0, f"rc={rc}: gate must fail")
                self.assertEqual(self._selections(root), [self.DEFAULT] * 2, f"rc={rc}: no fragment may ride along")
                self.assertIn(f"pin-impact: checker exit {rc}", out.stdout)
                self.assertIn("ctest PASS revoked", out.stdout)
                self.assertRegex(out.stdout, r"(?m)^\[gate\] ctest\s+FAIL$")

    def test_empty_fragment_leaves_the_selection_untouched(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._sandbox(tmp)
            out = self._gate(root, FAKE_PIN_STDOUT="")
            self.assertEqual(out.returncode, 0, out.stderr + out.stdout)
            self.assertEqual(self._selections(root), [self.DEFAULT] * 2)

    def test_explicit_tests_bypasses_the_checker(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = self._sandbox(tmp)
            out = self._gate(root, "--tests", "test_only::case")
            self.assertEqual(out.returncode, 0, out.stderr + out.stdout)
            self.assertFalse((root / "checker-args.txt").exists())
            self.assertEqual(self._selections(root), ["test_only::case"] * 2)


if __name__ == "__main__":
    unittest.main()
