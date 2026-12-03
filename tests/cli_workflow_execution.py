"""Exercise workflow ordering, checkpoint recovery, and batch output via the CLI."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


RASTER = Path(__file__).resolve().parent / "fixtures/lab/landcover_truth.tif"


class CliWorkflowExecution(unittest.TestCase):
    def setUp(self):
        workspace = tempfile.TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.workspace = Path(workspace.name)
        self.checkpoints = self.workspace / "checkpoints"
        shutil.copyfile(RASTER, self.workspace / "input.tif")
        self.env = dict(os.environ, SICNU_CHECKPOINT_DIR=str(self.checkpoints),
                        SICNU_PIPELINE_WORKSPACE=str(self.workspace),
                        QGIS_CUSTOM_CONFIG_PATH=str(self.workspace / "profile"),
                        QT_QPA_PLATFORM="offscreen")

    def invoke(self, *args, expected_code=0):
        result = subprocess.run([str(self.cli), *args, "--json", "--offline"], cwd=self.workspace,
                                env=self.env, capture_output=True, timeout=75)
        self.assertEqual(result.returncode, expected_code,
                         result.stdout.decode(errors="replace") + result.stderr.decode(errors="replace"))
        envelope = json.loads(result.stdout)
        self.assertEqual(envelope["ok"], expected_code == 0)
        return envelope

    def write_json(self, name, document):
        (self.workspace / name).write_text(json.dumps(document), encoding="utf-8")

    def completed_checkpoint(self):
        paths = list((self.checkpoints / "history").glob("checkpoint_*.json"))
        self.assertEqual(len(paths), 1)
        return json.loads(paths[0].read_text(encoding="utf-8"))

    def test_workflow_executes_only_declared_dependencies(self):
        producer = {"id": "producer", "operator": "gdal:reproject",
                    "params": {"input": "input.tif", "output": "output.tif", "reference": "input.tif"}}
        consumer = {"id": "consumer", "operator": "io:inspect",
                    "inputs": [{"fromStepId": "producer", "fromPort": "output", "toPort": "input"}]}
        independent = {"id": "independent", "operator": "io:inspect", "params": {"input": "input.tif"}}
        after = {"id": "after", "operator": "io:inspect", "params": {"input": "input.tif"},
                 "inputs": [{"fromStepId": "consumer"}]}
        self.write_json("workflow.json", {"id": "out-of-order", "steps": [after, consumer, independent, producer]})
        self.invoke("workflow", "validate", "workflow.json")
        self.assertEqual(self.invoke("workflow", "run", "workflow.json")["data"]["steps"], 4)
        steps = self.completed_checkpoint()["definition"]["steps"]
        parents = {step["id"]: [edge["fromStepId"] for edge in step["inputs"]] for step in steps}
        self.assertEqual(parents, {"producer": [], "consumer": ["producer"], "independent": [],
                                   "after": ["consumer"]})

    def test_pipeline_order_and_resume_by_id(self):
        steps = [{"id": name, "operator": "io:inspect", "params": {"input": "input.tif"}}
                 for name in ("first", "second")]
        self.write_json("pipeline.json", {"steps": steps})
        self.invoke("pipeline", "run", "pipeline.json")
        checkpoint = self.completed_checkpoint()
        second = checkpoint["definition"]["steps"][1]
        self.assertEqual([edge["fromStepId"] for edge in second["inputs"]], ["first"])
        run_id = checkpoint["runId"]
        checkpoint["state"] = "Interrupted"
        self.write_json(self.checkpoints / f"checkpoint_{run_id}.json", checkpoint)
        self.invoke("pipeline", "resume", run_id)
        missing = self.invoke("pipeline", "resume", "absent-run", expected_code=6)
        self.assertIn("Cannot resume run absent-run", missing["error"])

    def test_batch_reports_unwritable_index_and_retains_records(self):
        manifest = {"tasks": [{"id": "inspect", "operator": "io:inspect", "params": {"input": "input.tif"}}]}
        self.write_json("batch.json", manifest)
        (self.workspace / "occupied").mkdir()
        envelope = self.invoke("batch", "run", "batch.json", "--result-index", "occupied", expected_code=3)
        self.assertEqual(envelope["data"]["records"][0]["status"], "ok")
        self.assertIn("cannot publish result index", envelope["error"])
        self.assertEqual(envelope["error_details"]["code"], "E-3:EXECUTION_FAILURE")
        self.invoke("batch", "run", "batch.json", "--result-index", "result.ndjson")
        index = json.loads((self.workspace / "result.ndjson").read_text(encoding="utf-8"))
        self.assertEqual((index["id"], index["status"]), ("inspect", "ok"))

        manifest["tasks"][0]["operator"] = "test:missing_operator"
        self.write_json("batch.json", manifest)
        failed = self.invoke("batch", "run", "batch.json", "--result-index", "occupied", expected_code=5)
        self.assertEqual(failed["data"]["records"][0]["exit_code"], 5)
        self.assertIn("cannot publish result index", failed["error"])


if __name__ == "__main__":
    CliWorkflowExecution.cli = Path(sys.argv.pop(1)).resolve()
    unittest.main()
