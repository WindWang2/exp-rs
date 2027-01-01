#!/usr/bin/env python3
"""EN-24-F04 (ADR 0224) behavior check: the plugin execute boundary validates
params against the DECLARED schema BEFORE the operator function runs, and a
violation REJECTS (typed ValueError) instead of clamping.

Run with the repo root as the only argument. Exit 0 = contract holds;
exit 1 = violation; exit 2 = environment problem.
"""
import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: plugin_schema_first_check.py <repo-root>", file=sys.stderr)
        return 2
    sdk_root = pathlib.Path(sys.argv[1]) / "src" / "python" / "sdk"
    if not sdk_root.is_dir():
        print("PY_SCHEMA_GATE: sdk root missing: %s" % sdk_root, file=sys.stderr)
        return 2
    sys.path.insert(0, str(sdk_root))

    try:
        from exprs.plugin import OPERATORS, publish_to_iface  # noqa: E402
        from exprs.plugin import operator  # noqa: E402
    except Exception as error:  # noqa: BLE001
        print("PY_SCHEMA_GATE: import failed: %s" % error, file=sys.stderr)
        return 2

    MODULE = "contract_rulings_gate_module"

    @operator(
        id="gate:bounded",
        display_name="Gate",
        schema={
            "type": "object",
            "properties": {
                "n": {"type": "integer", "minimum": 0, "maximum": 32},
            },
        },
    )
    def run(ctx, params):  # noqa: ANN001 - test-only operator
        return {"echo": params.get("n")}

    OPERATORS["gate:bounded"]["module"] = MODULE

    class FakeIface:
        def __init__(self):
            self.algorithms = {}

        def registerProcessingAlgorithm(
            self, algo_id, name="", group="", description="", execute_fn=None
        ):
            self.algorithms[algo_id] = execute_fn

    iface = FakeIface()
    published = publish_to_iface(iface, module=MODULE)
    if published != 1:
        print("PY_SCHEMA_GATE: expected 1 published operator, got %r" % published)
        return 1

    execute = iface.algorithms["gate:bounded"]

    # In-range values still execute (the clamp stays defense-in-depth).
    ok = execute({"n": 5})
    if ok != {"echo": 5}:
        print("PY_SCHEMA_GATE: in-range execution broken: %r" % ok)
        return 1

    # Out-of-range value: REJECTED with a typed, actionable error — the
    # reading-(b) alternative (silently clamp to 32 and proceed) fails here.
    try:
        execute({"n": 1000000000})
    except ValueError as error:
        text = str(error)
        if "maximum" not in text or "32" not in text:
            print("PY_SCHEMA_GATE: rejection lacks the bound context: %s" % text)
            return 1
        print("PY_SCHEMA_GATE ok: out-of-range rejected typed: %s" % text)
        return 0
    except Exception as error:  # noqa: BLE001
        print("PY_SCHEMA_GATE: wrong exception type: %r" % error)
        return 1
    print("PY_SCHEMA_GATE VIOLATION: out-of-range parameter executed")
    return 1


if __name__ == "__main__":
    sys.exit(main())
