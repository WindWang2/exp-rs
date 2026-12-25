"""Tests for modules.py and build_module.py: the module registry contract.

cmake/modules.json is the single source of truth for the module partition;
these tests cover the pure validation/closure logic on synthetic registries,
the real repository registry, and the two CLIs' exit-code contracts.
"""

from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(_HERE.parent))
sys.path.insert(0, str(_HERE))

import build_module as bm  # noqa: E402
import dev_common as dc  # noqa: E402
import modules  # noqa: E402
from _fixtures import TempRepo, run_tool  # noqa: E402


def minimal_registry() -> dict:
    return {
        "schema": "sicnu.modules/1",
        "layers": [
            {"rank": 0, "name": "base", "description": "base"},
            {"rank": 1, "name": "top", "description": "top"},
        ],
        "modules": [
            {"name": "base", "layer": 0, "directory": "src/base",
             "targets": ["t_base"], "depends_on": [], "description": "base"},
            {"name": "top", "layer": 1, "directory": "src/top",
             "targets": ["t_top"], "depends_on": ["base"], "description": "top"},
        ],
        "excluded_targets": [],
    }


def write_fixture_registry(repo: Path, data: dict) -> None:
    (repo / "cmake").mkdir(parents=True, exist_ok=True)
    (repo / "cmake" / "modules.json").write_text(
        json.dumps(data, indent=2) + "\n", encoding="utf-8")
    for mod in data["modules"]:
        (repo / mod["directory"]).mkdir(parents=True, exist_ok=True)


class ValidateManifestTest(unittest.TestCase):
    def test_minimal_registry_is_valid(self) -> None:
        self.assertEqual(modules.validate_manifest(minimal_registry()), [])

    def test_bad_schema(self) -> None:
        data = minimal_registry()
        data["schema"] = "sicnu.modules/2"
        problems = modules.validate_manifest(data)
        self.assertTrue(any("schema" in p for p in problems), problems)

    def test_duplicate_target_ownership(self) -> None:
        data = minimal_registry()
        data["modules"][1]["targets"] = ["t_base"]
        problems = modules.validate_manifest(data)
        self.assertTrue(any("owned by both" in p for p in problems), problems)

    def test_unknown_dependency(self) -> None:
        data = minimal_registry()
        data["modules"][1]["depends_on"] = ["ghost"]
        problems = modules.validate_manifest(data)
        self.assertTrue(any("unknown module 'ghost'" in p for p in problems), problems)

    def test_self_dependency(self) -> None:
        data = minimal_registry()
        data["modules"][0]["depends_on"] = ["base"]
        problems = modules.validate_manifest(data)
        self.assertTrue(any("depends on itself" in p for p in problems), problems)

    def test_layer_order_violation(self) -> None:
        data = minimal_registry()
        data["modules"][0]["depends_on"] = ["top"]
        problems = modules.validate_manifest(data)
        self.assertTrue(any("lower layer" in p for p in problems), problems)

    def test_cycle_detected(self) -> None:
        data = minimal_registry()
        data["modules"][0]["depends_on"] = ["top"]
        data["modules"][1]["depends_on"] = ["base"]
        problems = modules.validate_manifest(data)
        self.assertTrue(any("dependency cycle" in p for p in problems), problems)

    def test_real_repository_registry_is_valid(self) -> None:
        repo = _HERE.parents[2]
        data = modules.load_registry(repo)
        self.assertEqual(modules.validate_manifest(data), [])


class ClosureTest(unittest.TestCase):
    def test_dependencies_come_first(self) -> None:
        data = minimal_registry()
        self.assertEqual(modules.closure(data, "top"), ["base", "top"])
        self.assertEqual(bm.closure(data, "top"), ["base", "top"])

    def test_unknown_module_refused(self) -> None:
        data = minimal_registry()
        with self.assertRaises(dc.ToolError) as ctx:
            modules.closure(data, "nope")
        self.assertEqual(ctx.exception.exit_code, dc.EXIT_REFUSED)

    def test_targets_with_and_without_deps(self) -> None:
        data = minimal_registry()
        self.assertEqual(bm.targets_for(data, "top", with_deps=False), ["t_top"])
        self.assertEqual(bm.targets_for(data, "top", with_deps=True), ["t_base", "t_top"])


class BuildDirTest(unittest.TestCase):
    def test_reads_preset_binary_dir(self) -> None:
        with TempRepo(with_remote=False) as fx:
            (fx.repo / "CMakePresets.json").write_text(json.dumps({
                "configurePresets": [{
                    "name": "linux-dev",
                    "binaryDir": "${sourceDir}/.build/${presetName}",
                }],
            }), encoding="utf-8")
            self.assertEqual(bm.build_dir_for(fx.repo, "linux-dev"),
                             fx.repo / ".build" / "linux-dev")

    def test_falls_back_to_build_preset_dir(self) -> None:
        with TempRepo(with_remote=False) as fx:
            self.assertEqual(bm.build_dir_for(fx.repo, "linux-dev"),
                             fx.repo / ".build" / "linux-dev")


class CliTest(unittest.TestCase):
    def test_list_show_closure_graph(self) -> None:
        with TempRepo(with_remote=False) as fx:
            write_fixture_registry(fx.repo, minimal_registry())
            proc = run_tool("modules.py", ["list", "--json"], fx.repo)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual([m["name"] for m in json.loads(proc.stdout)["modules"]],
                             ["base", "top"])

            proc = run_tool("modules.py", ["show", "base", "--json"], fx.repo)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(json.loads(proc.stdout)["targets"], ["t_base"])

            proc = run_tool("modules.py", ["closure", "top", "--json"], fx.repo)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertEqual(json.loads(proc.stdout)["closure"], ["base", "top"])

            proc = run_tool("modules.py", ["graph", "--format", "markdown"], fx.repo)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            self.assertIn("# Module map", proc.stdout)
            self.assertIn("top --> base", proc.stdout)

            proc = run_tool("modules.py", ["show", "ghost"], fx.repo)
            self.assertEqual(proc.returncode, dc.EXIT_REFUSED)

    def test_build_module_dry_run_and_refusal(self) -> None:
        with TempRepo(with_remote=False) as fx:
            write_fixture_registry(fx.repo, minimal_registry())
            proc = run_tool("build_module.py",
                            ["top", "--with-deps", "--dry-run", "--json"], fx.repo)
            self.assertEqual(proc.returncode, 0, proc.stderr)
            payload = json.loads(proc.stdout)
            self.assertEqual(payload["targets"], ["t_base", "t_top"])
            self.assertTrue(payload["dry_run"])

            proc = run_tool("build_module.py", ["ghost"], fx.repo)
            self.assertEqual(proc.returncode, dc.EXIT_REFUSED)


if __name__ == "__main__":
    unittest.main()
