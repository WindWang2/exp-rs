#!/usr/bin/env python3
"""test_include_root_policy.py — ctest gate for the header-privacy policy
(ADR 0218).

Two jobs:

  1. unit-test the pure rules of scripts/dev/check_includes.py (glob
     semantics, default vs explicit publicity, private-by-name, waivers);
  2. run the gate over the repository: every cross-module `#include` in
     src/** must name a header the target module declared public in
     cmake/modules.json, with zero active sites and zero stale waivers.

Fast and build-independent (pure stdlib; a text scan + one CMake text parse).
Exit 0 on pass, 1 on any failure.
"""

import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts" / "dev"))

import check_includes as ci  # noqa: E402
import dev_common as dc  # noqa: E402

CHECKER = REPO / "scripts" / "dev" / "check_includes.py"


def matches(directory: str, pattern: str, header: str) -> bool:
    return ci.glob_matches(directory, pattern, header)


class GlobSemantics(unittest.TestCase):
    def test_star_stays_inside_one_path_segment(self):
        self.assertTrue(matches("src/m", "*.h", "src/m/a.h"))
        self.assertTrue(matches("src/m", "sub/*.h", "src/m/sub/a.h"))
        self.assertFalse(matches("src/m", "*.h", "src/m/sub/a.h"))
        self.assertFalse(matches("src/m", "sub/*.h", "src/m/sub/deep/a.h"))

    def test_double_star_crosses_separators(self):
        self.assertTrue(matches("src/m", "**", "src/m/sub/deep/a.h"))
        self.assertTrue(matches("src/m", "sub/**", "src/m/sub/deep/a.h"))
        self.assertTrue(matches("src/m", "sub/**", "src/m/sub/a.h"))

    def test_double_star_slash_matches_zero_segments(self):
        self.assertTrue(matches("src/m", "**/*.h", "src/m/a.h"))
        self.assertTrue(matches("src/m", "**/*.h", "src/m/sub/deep/a.h"))
        self.assertFalse(matches("src/m", "**/*.h", "src/m/sub/deep/a.cpp"))

    def test_question_matches_exactly_one_character(self):
        self.assertTrue(matches("src/m", "a?c.h", "src/m/abc.h"))
        self.assertFalse(matches("src/m", "a?c.h", "src/m/ab/c.h"))
        self.assertFalse(matches("src/m", "a?c.h", "src/m/ac.h"))

    def test_pattern_outside_module_directory_does_not_match(self):
        self.assertFalse(matches("src/m", "*.h", "src/other/a.h"))
        self.assertFalse(matches("src/m", "sub/*.h", "src/m/a.h"))

    def test_src_anchored_pattern_ignores_module_directory(self):
        # A module whose targets compile code stored outside its declared
        # directory anchors the pattern at the repository root.
        self.assertTrue(matches("src/verify", "src/verification/x.h", "src/verification/x.h"))
        self.assertFalse(matches("src/verify", "src/verification/x.h", "src/other/x.h"))


class PublicityRules(unittest.TestCase):
    def module(self, name="m", directory="src/m", public=None):
        mod = {"name": name, "directory": directory}
        if public is not None:
            mod["public_headers"] = public
        return mod

    def test_undeclared_module_exposes_top_level_headers_only(self):
        mod = self.module()
        self.assertTrue(ci.header_is_public("src/m/a.h", mod, [mod]))
        self.assertFalse(ci.header_is_public("src/m/sub/a.h", mod, [mod]))
        self.assertFalse(ci.header_is_public("src/other/a.h", mod, [mod]))

    def test_declared_module_exposes_what_it_lists(self):
        mod = self.module(public=["*.h", "sub/api.h"])
        self.assertTrue(ci.header_is_public("src/m/a.h", mod, [mod]))
        self.assertTrue(ci.header_is_public("src/m/sub/api.h", mod, [mod]))
        self.assertFalse(ci.header_is_public("src/m/sub/helper.h", mod, [mod]))

    def test_upstream_modules_are_all_public(self):
        mod = self.module(name="qgis_core", directory="src/core")
        self.assertTrue(ci.header_is_public("src/core/deep/nested/a.h", mod, [mod]))
        self.assertEqual(ci.public_globs(mod), ["**"])

    def test_private_by_name_is_private_by_default(self):
        mod = self.module()
        for header in ("src/m/internal/x.h", "src/m/sub/detail/y.h", "src/m/z_impl.h",
                       "src/m/z_internal.h", "src/m/z_p.h", "src/m/private/w.h"):
            with self.subTest(header=header):
                self.assertFalse(ci.header_is_public(header, mod, [mod]))

    def test_private_by_name_needs_an_explicit_line(self):
        mod = self.module(public=["*.h"])
        self.assertFalse(ci.header_is_public("src/m/internal/x.h", mod, [mod]))
        explicit = self.module(public=["*.h", "internal/x.h"])
        self.assertTrue(ci.header_is_public("src/m/internal/x.h", explicit, [explicit]))
        # …and the exception does not leak to its siblings.
        self.assertFalse(ci.header_is_public("src/m/internal/y.h", explicit, [explicit]))

    def test_malformed_declaration_is_refused(self):
        for bad in ("*.h", [], [""], [" *.h"], ["/src/m/a.h"], ["../x.h"], ["sub\\x.h"], [3]):
            with self.subTest(declared=bad):
                registry = {"modules": [dict(self.module(public=bad))]}
                with self.assertRaises(dc.ToolError) as ctx:
                    ci.validate_public_headers(registry)
                self.assertEqual(ctx.exception.exit_code, dc.EXIT_REFUSED)
        ci.validate_public_headers({"modules": [self.module(public=["*.h", "sub/**/x.hpp"])]})
        ci.validate_public_headers({"modules": [self.module()]})  # undeclared is the default

    def test_unknown_owner_is_public_only_when_some_module_covers_it(self):
        shell = self.module(name="app_shell", directory="src/app")
        processing = self.module(name="processing", directory="src/processing",
                                 public=["*.h"])
        mods = [shell, processing]
        # top-level header of a declared directory: covered by the default rule
        self.assertTrue(ci.header_is_public("src/app/icons.h", None, mods))
        # nested header nobody declared: not covered
        self.assertFalse(ci.header_is_public("src/processing/framework/util.h", None, mods))
        declared = self.module(name="processing", directory="src/processing",
                               public=["*.h", "framework/util.h"])
        self.assertTrue(ci.header_is_public("src/processing/framework/util.h", None, [declared]))


class Waivers(unittest.TestCase):
    def test_no_file_means_no_waivers(self):
        self.assertEqual(ci.load_waivers(None), [])

    def test_unreadable_or_malformed_file_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            missing = Path(tmp) / "none.json"
            with self.assertRaises(dc.ToolError) as ctx:
                ci.load_waivers(missing)
            self.assertEqual(ctx.exception.exit_code, dc.EXIT_FAILURE)

            bad = Path(tmp) / "bad.json"
            bad.write_text("{not json", encoding="utf-8")
            with self.assertRaises(dc.ToolError):
                ci.load_waivers(bad)

            wrong_shape = Path(tmp) / "shape.json"
            wrong_shape.write_text('{"site": "a"}', encoding="utf-8")
            with self.assertRaises(dc.ToolError):
                ci.load_waivers(wrong_shape)

    def test_valid_waiver_file_is_loaded(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "deferred.json"
            path.write_text(json.dumps([{"site": "a.cpp", "header": "src/x/y.h",
                                         "reason": "cycle"}]), encoding="utf-8")
            self.assertEqual(ci.load_waivers(path)[0]["reason"], "cycle")


class _ScanCase(unittest.TestCase):
    """Shared miniature tree: two declared-directory families (src/app with
    app_shell + display, src/processing with task_center) and bare headers."""

    REGISTRY = {"modules": [
        {"name": "app_shell", "directory": "src/app", "public_headers": ["*.h"]},
        {"name": "display", "directory": "src/app", "public_headers": ["*.h"]},
        {"name": "task_center", "directory": "src/processing", "public_headers": ["*.h"]},
    ]}
    # only the includers need an owner for these cases; the header is unowned
    FILE_MOD = {"src/app/shell/a.cpp": "app_shell", "src/processing/tc/x.cpp": "task_center",
                "src/app/display/d.cpp": "display"}

    def tree(self, files: dict) -> Path:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        for rel, text in files.items():
            path = root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        return root

    def header(self, extra: dict) -> dict:
        registry = json.loads(json.dumps(self.REGISTRY))
        for mod in registry["modules"]:
            mod["public_headers"] += extra.get(mod["name"], [])
        return registry


class UnownedHeaders(_ScanCase):
    """A header with no derivable owner is judged, never waved through."""

    def test_family_is_the_nearest_declared_directory(self):
        mods = {"src/app": {"app_shell", "display"}, "src/app/help": {"app_help"},
                "src/processing": {"task_center"}}
        self.assertEqual(ci.declared_family("src/app/dialogs", mods), {"app_shell", "display"})
        self.assertEqual(ci.declared_family("src/app/help/x", mods), {"app_help"})
        self.assertEqual(ci.declared_family("src/nowhere", mods), None)

    def test_unowned_header_in_the_includers_own_directory_family_is_internal(self):
        root = self.tree({"src/app/dialogs/help_catalog.h": "#pragma once\n",
                          "src/app/shell/a.cpp": '#include "app/dialogs/help_catalog.h"\n',
                          "src/app/display/d.cpp": '#include "app/dialogs/help_catalog.h"\n'})
        res = ci.scan(root, self.header({}), self.FILE_MOD)
        self.assertEqual(res["sites"], [])
        self.assertEqual(res["unowned_family_internal"], 2)

    def test_unowned_header_from_outside_the_family_needs_a_claim(self):
        files = {"src/app/dialogs/help_catalog.h": "#pragma once\n",
                 "src/processing/tc/x.cpp": '#include "app/dialogs/help_catalog.h"\n'}
        res = ci.scan(self.tree(files), self.header({}), self.FILE_MOD)
        self.assertEqual(len(res["sites"]), 1)
        self.assertEqual(res["sites"][0]["to_module"], "unowned")
        self.assertEqual(res["sites"][0]["from_module"], "task_center")
        self.assertEqual(res["unmapped_target_headers"], ["src/app/dialogs/help_catalog.h"])

    def test_an_explicit_claim_covers_an_unowned_header(self):
        files = {"src/app/dialogs/help_catalog.h": "#pragma once\n",
                 "src/processing/tc/x.cpp": '#include "app/dialogs/help_catalog.h"\n'}
        registry = self.header({"app_shell": ["dialogs/help_catalog.h"]})
        res = ci.scan(self.tree(files), registry, self.FILE_MOD)
        self.assertEqual(res["sites"], [])
        self.assertEqual(res["unmapped_target_includes"], 0)

    def test_top_level_header_of_a_declared_directory_is_covered_by_the_default(self):
        files = {"src/app/icons.h": "#pragma once\n",
                 "src/processing/tc/x.cpp": '#include "app/icons.h"\n'}
        res = ci.scan(self.tree(files), self.header({}), self.FILE_MOD)
        self.assertEqual(res["sites"], [])
        self.assertEqual(res["unmapped_target_public"], 1)


class SameDirectoryIncludes(_ScanCase):
    """A same-directory include is exempt only when ownership is the same;
    directory adjacency must not erase a cross-module privacy boundary."""

    def test_same_directory_cross_module_private_header_is_judged(self):
        files = {"src/app/shell/a.cpp": '#include "private_header.h"\n',
                 "src/app/shell/private_header.h": "#pragma once\n"}
        file_mod = dict(self.FILE_MOD)
        file_mod["src/app/shell/private_header.h"] = "display"
        res = ci.scan(self.tree(files), self.header({}), file_mod)
        self.assertEqual(len(res["sites"]), 1)
        self.assertEqual(res["sites"][0]["header"], "src/app/shell/private_header.h")
        self.assertEqual(res["sites"][0]["from_module"], "app_shell")
        self.assertEqual(res["sites"][0]["to_module"], "display")

    def test_same_directory_same_owner_stays_internal(self):
        files = {"src/app/shell/a.cpp": '#include "private_header.h"\n',
                 "src/app/shell/private_header.h": "#pragma once\n"}
        file_mod = dict(self.FILE_MOD)
        file_mod["src/app/shell/private_header.h"] = "app_shell"
        res = ci.scan(self.tree(files), self.header({}), file_mod)
        self.assertEqual(res["sites"], [])


class ClaimedHeadersWithoutOwner(_ScanCase):
    """A header that no target compiles but exactly one module claims is that
    module's header for the direction check (arch-debt-layer2 review F-1: a
    same-layer pair formed through such headers was invisible before)."""

    REGISTRY = {"modules": [
        {"name": "analysis", "directory": "src/analysis", "layer": 2,
         "public_headers": ["*.h", "classification/a.h"]},
        {"name": "operators", "directory": "src/operators", "layer": 2,
         "public_headers": ["*.h", "algorithms/*.h"]},
    ]}
    FILE_MOD = {"src/analysis/classification/a.cpp": "analysis",
                "src/analysis/classification/a.h": "analysis",
                "src/operators/rs/o.cpp": "operators"}
    FILES = {"src/operators/algorithms/math_utils.h": "#pragma once\n",
             "src/analysis/classification/a.h": "#pragma once\n",
             "src/analysis/classification/a.cpp":
                 '#include "operators/algorithms/math_utils.h"\n',
             "src/operators/rs/o.cpp": '#include "analysis/classification/a.h"\n'}

    def test_a_single_claimant_is_attributed(self):
        res = ci.scan(self.tree(self.FILES), self.header({}), self.FILE_MOD)
        self.assertEqual(res["sites"], [])
        self.assertEqual(res["claimed_target_includes"], 1)
        self.assertIn(("analysis", "operators"), res["pair_counts"])
        self.assertIn(("operators", "analysis"), res["pair_counts"])

    def test_the_pair_through_a_claimed_header_is_bidirectional(self):
        res = ci.scan(self.tree(self.FILES), self.header({}), self.FILE_MOD)
        records = [dict(r, reverse_exists=(r["to_module"], r["from_module"]) in res["pair_counts"])
                   for r in res["cross_records"]]
        direction = ci.direction_check(self.REGISTRY, records)
        self.assertFalse(direction["ok"])
        self.assertEqual(
            sorted((d["from_module"], d["header"]) for d in direction["bidirectional"]),
            [("analysis", "src/operators/algorithms/math_utils.h"),
             ("operators", "src/analysis/classification/a.h")])

    def test_two_claimants_stay_unattributed(self):
        registry = self.header({"analysis": ["src/operators/algorithms/*.h"]})
        res = ci.scan(self.tree(self.FILES), registry, self.FILE_MOD)
        self.assertEqual(res["claimed_target_includes"], 0)
        self.assertNotIn(("analysis", "operators"), res["pair_counts"])


class ObjectSubTargetComposition(unittest.TestCase):
    """A registered aggregate owns the sources of the OBJECT sub-targets it
    composes (`$<TARGET_OBJECTS:…>`, inline or through a set/list(APPEND)
    variable): since the domain splits an aggregate lists no .cpp itself, and
    ownership by source list would otherwise be lost for the whole library."""

    SCRIPT = (
        "set(_LIBS $<TARGET_OBJECTS:m_core>)\n"
        "list(APPEND _LIBS $<TARGET_OBJECTS:m_extra>)\n"
        "add_library(m_core OBJECT ../shared/a.cpp)\n"
        "add_library(m_extra OBJECT b.cpp)\n"
        "add_library(m_aggregate STATIC ${_LIBS} logo.qrc)\n"
    )

    def tree(self, modules: list[dict]) -> tuple[Path, SimpleNamespace]:
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        (root / "src" / "m").mkdir(parents=True)
        (root / "src" / "shared").mkdir()
        script = root / "src" / "m" / "CMakeLists.txt"
        script.write_text(self.SCRIPT, encoding="utf-8")
        for name, source in (("m_core", "src/shared/a.cpp"), ("m_extra", "src/m/b.cpp"),
                             ("m_aggregate", None)):
            if name == "m_aggregate":
                (root / "src" / "m" / "logo.qrc").write_text("", encoding="utf-8")
            else:
                (root / source).write_text("", encoding="utf-8")
                (root / source.replace(".cpp", ".h")).write_text("", encoding="utf-8")
        wiring = SimpleNamespace(targets={
            "m_core": {"script": script, "sources": ["src/shared/a.cpp"]},
            "m_extra": {"script": script, "sources": ["src/m/b.cpp"]},
            "m_aggregate": {"script": script, "sources": ["src/m/logo.qrc"]},
        })
        registry = {"modules": modules}
        return root, SimpleNamespace(wiring=wiring, registry=registry)

    def test_composition_is_read_from_the_command_text(self):
        root, env = self.tree([{"name": "m", "directory": "src/m", "targets": ["m_aggregate"]}])
        self.assertEqual(ci.composed_objects(env.wiring, "m_aggregate"), {"m_core", "m_extra"})
        self.assertEqual(ci.composed_objects(env.wiring, "m_core"), set())

    def test_aggregate_owns_the_composed_sources(self):
        root, env = self.tree([{"name": "m", "directory": "src/m", "targets": ["m_aggregate"]}])
        file_mod, unmapped = ci.build_file_module_map(root, env.registry, env.wiring)
        self.assertEqual(file_mod.get("src/shared/a.cpp"), "m")
        self.assertEqual(file_mod.get("src/shared/a.h"), "m")  # paired with a.cpp
        self.assertEqual(file_mod.get("src/m/b.h"), "m")
        self.assertEqual(unmapped, 0)

    def test_a_file_two_modules_compose_stays_unmapped(self):
        root, env = self.tree([
            {"name": "m", "directory": "src/m", "targets": ["m_aggregate"]},
            {"name": "n", "directory": "src/n", "targets": ["m_core"]},
        ])
        file_mod, unmapped = ci.build_file_module_map(root, env.registry, env.wiring)
        # compiled by both m and n: not guessed, not paired
        self.assertNotIn("src/shared/a.cpp", file_mod)
        self.assertNotIn("src/shared/a.h", file_mod)
        self.assertEqual(unmapped, 2)
        self.assertEqual(file_mod.get("src/m/b.cpp"), "m")


class AngleIncludes(_ScanCase):
    """`#include <x.h>` is judged like a quoted one, through the src/ root."""

    def test_angle_include_is_judged(self):
        files = {"src/app/icons.h": "#pragma once\n",                  # a declared directory's default surface
                 "src/app/dialogs/help_catalog.h": "#pragma once\n",   # nested, on nobody's surface
                 "src/processing/tc/x.cpp":
                     '#include <app/icons.h>\n#include <app/dialogs/help_catalog.h>\n'}
        res = ci.scan(self.tree(files), self.header({}), self.FILE_MOD)
        self.assertEqual([s["header"] for s in res["sites"]], ["src/app/dialogs/help_catalog.h"])
        self.assertEqual(res["unmapped_target_public"], 1)

    def test_angle_include_never_resolves_relative_to_the_includer(self):
        files = {"src/processing/tc/app/dialogs/help_catalog.h": "#pragma once\n",
                 "src/processing/tc/x.cpp": '#include <app/dialogs/help_catalog.h>\n'}
        res = ci.scan(self.tree(files), self.header({}), self.FILE_MOD)
        self.assertEqual(res["sites"], [])
        self.assertEqual(res["unmapped_target_includes"], 0)

    def test_system_and_third_party_angle_includes_are_out_of_scope(self):
        files = {"src/processing/tc/x.cpp":
                 "#include <string>\n#include <nlohmann/json.hpp>\n#include <qgsapplication.h>\n"}
        res = ci.scan(self.tree(files), self.header({}), self.FILE_MOD)
        self.assertEqual(res["sites"], [])


DEFERRED = REPO / "cmake" / "include-deferred.json"


def run_repository_gate() -> int:
    cmd = [sys.executable, str(CHECKER), "--json"]
    if DEFERRED.is_file():
        cmd += ["--deferred", str(DEFERRED)]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError:
        print("FAIL: checker did not emit JSON")
        print(proc.stdout[-2000:], proc.stderr[-2000:])
        return 1
    if proc.returncode != 0 or data.get("cross_module_private_includes") != 0 \
            or data.get("unmapped_target_includes") != 0:
        print(f"FAIL: cross-module private includes remain "
              f"(exit {proc.returncode}, sites {data.get('cross_module_private_includes')}, "
              f"unowned {data.get('unmapped_target_includes')})")
        for site in data.get("sites", [])[:25]:
            print(f"  {site['file']}:{site['line']} -> {site['header']} ({site['to_module']})")
        return 1
    if data.get("stale_waivers"):
        print(f"FAIL: {data['stale_waivers']} stale waiver(s): {data.get('stale')}")
        return 1
    direction = data.get("direction") or {}
    if not direction.get("ok", True):
        print(f"FAIL: include-direction violations remain "
              f"(upward {direction.get('upward_includes')}, "
              f"bidirectional {direction.get('bidirectional_includes')})")
        for site in (direction.get("upward") or []) + (direction.get("bidirectional") or [])[:25]:
            print(f"  {site['file']}:{site['line']} {site['from_module']} -> "
                  f"{site['to_module']} via {site['header']}")
        return 1
    print(f"OK: cross_module_private_includes=0 waived={data.get('waived_sites')} "
          f"(cross_module_includes={data.get('cross_module_includes')}, "
          f"unowned_family_internal={data.get('unowned_family_internal')}, "
          f"unmapped_target_public={data.get('unmapped_target_public')}, "
          f"unmapped_files={data.get('unmapped_files')}, "
          f"unmapped_includer_directives={data.get('unmapped_includer_directives')})")
    return 0


def main() -> int:
    suite = unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__])
    unit = unittest.TextTestRunner(verbosity=1).run(suite)
    if not unit.wasSuccessful():
        return 1
    return run_repository_gate()


if __name__ == "__main__":
    sys.exit(main())
