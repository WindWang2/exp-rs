#!/usr/bin/env python3
"""cli_outputs_publish.py — Outputs management phase-4 (GOAL 05 四期 / WP-C).

Drives the REAL sicnu_geo_rs_cli binary over `outputs publish` against the
governed-project fixture built by cli_outputs_fixture (shared CTest
fixture, same pattern as cli_outputs / cli_outputs_archive). Exit codes
follow the ADR 0211 stable contract.

Checked families:
  publish  usage errors (no --dest / no --execution / unknown execution —
           exit 6) + governed-tree overlap refusal (exit 3) + success
           (exit 0: catalog.json + items/<id>.json + assets/<file> all
           relative, publish manifest sicnu.stac-publish/1) + existing
           destination refusal (exit 3)

    usage: cli_outputs_publish.py <cli-binary> <fixture-dir>
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile

EXIT_OK = 0
EXIT_VALIDATION_FAILURE = 2
EXIT_EXECUTION_FAILURE = 3
EXIT_INVALID_INPUT = 6

failures = []


def check(name, condition, detail=""):
    if condition:
        print(f"  ok  {name}")
    else:
        failures.append(f"{name}: {detail}")
        print(f" FAIL {name}: {detail}")


def run_cli(cli, *args):
    proc = subprocess.run([cli, *args], capture_output=True, text=True, timeout=240)
    envelope = None
    for line in proc.stdout.splitlines():
        line = line.strip()
        if line.startswith("{"):
            try:
                envelope = json.loads(line)
            except json.JSONDecodeError:
                pass
    return proc.returncode, envelope, proc.stdout, proc.stderr


def main():
    if len(sys.argv) < 3:
        print("usage: cli_outputs_publish.py <cli-binary> <fixture-dir>")
        return 2
    cli = os.path.abspath(sys.argv[1])
    fixture_dir = os.path.abspath(sys.argv[2])
    project = os.path.join(fixture_dir, "outputs_fixture.qgs")
    if not os.path.exists(project):
        check("fixture exists", False, project)
        return 1

    # TE-01-F07: private per-run directory — an interrupted previous run can
    # no longer leave a stale publish-ok target behind that trips the
    # existing-destination refusal branch.
    tmp = tempfile.mkdtemp(prefix="cli-outputs-publish-")
    try:

        # ---------- usage errors (E-6 = ADR 0211 usage code) ----------
        code, env, _, _ = run_cli(cli, "outputs", "publish", project, "--json")
        check("publish without --dest exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(
            cli, "outputs", "publish", project, f"--dest={os.path.join(tmp, 'p1')}", "--json"
        )
        check("publish without --execution exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")
        code, env, _, _ = run_cli(
            cli, "outputs", "publish", project, "--execution=task-999999",
            f"--dest={os.path.join(tmp, 'p2')}", "--json",
        )
        check("publish unknown execution exits 6", code == EXIT_INVALID_INPUT, f"exit={code}")

        # ---------- governed-tree overlap refusal (E-3) ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "publish", project, "--execution=task-101",
            f"--dest={fixture_dir}", "--json",
        )
        # R3-4/R3-10 (phase-7): the destination contract now mirrors the
        # archive surface — inside the workspace asset root is a typed
        # ValidationFailure (E-2), not the per-record overlap E-3.
        check("publish into governed tree exits 2", code == EXIT_VALIDATION_FAILURE,
              f"exit={code} error={(env or {}).get('error', '')}")
        check("refusal names the asset-root containment",
              "PUBLISH_DEST_INSIDE_ASSET_ROOT" in str((env or {}).get("error", "")),
              str(env)[:160])

        # ---------- success ----------
        # Pick an execution whose committed asset is ON DISK right now.
        # Earlier family members legitimately mutate the fixture
        # (cli_outputs' partial scenario deletes committed.tif; the archive
        # family archives/restores its own pick) — the publish surface is
        # order-independent, so the driver selects by live state instead of
        # a hard-coded task id.
        code, env, _, _ = run_cli(cli, "outputs", "list", project, "--json")
        check("list exits 0 for publish selection", code == EXIT_OK, f"exit={code}")
        usable = [
            o for o in (env or {}).get("data", {}).get("outputs", [])
            if o.get("state") in ("committed", "temp") and os.path.exists(o.get("path", ""))
        ]
        check("fixture offers a publishable committed asset", len(usable) >= 1, str(env)[:200])
        target_execution = usable[0]["executionId"]

        dest = os.path.join(tmp, "publish-ok")
        code, env, out, err = run_cli(
            cli, "outputs", "publish", project, f"--execution={target_execution}",
            f"--dest={dest}", "--json"
        )
        check("publish exits 0", code == EXIT_OK, f"exit={code} err={err[:200]} env={env}")
        catalog = os.path.join(dest, "catalog.json")
        check("catalog.json written", os.path.exists(catalog), catalog)
        if os.path.exists(catalog):
            with open(catalog, encoding="utf-8") as fh:
                doc = json.load(fh)
            check("catalog is a STAC 1.0.0 Catalog", doc.get("type") == "Catalog"
                  and doc.get("stac_version") == "1.0.0", str(doc.get("type")))
            item_links = [l for l in doc.get("links", []) if l.get("rel") == "item"]
            check("catalog links one item", len(item_links) == 1, str(doc.get("links"))[:200])
            for link in item_links:
                href = link.get("href", "")
                check("item link href is relative", href.startswith("./") and ".." not in href, href)
            if item_links:
                item_path = os.path.join(dest, item_links[0]["href"])
                if os.path.exists(item_path):
                    with open(item_path, encoding="utf-8") as fh:
                        item = json.load(fh)
                    check("item is a STAC Feature", item.get("type") == "Feature", str(item.get("type")))
                    check("item carries stac_version", item.get("stac_version") == "1.0.0",
                          str(item.get("stac_version")))
                    check("item carries datetime", bool(item.get("properties", {}).get("datetime")),
                          str(item.get("properties"))[:120])
                    check("item carries bbox", isinstance(item.get("bbox"), list)
                          and len(item.get("bbox")) == 4, str(item.get("bbox"))[:120])
                    assets = item.get("assets", {})
                    data = assets.get("data", {})
                    asset_href = data.get("href", "")
                    check("asset href item-relative and traversal-free",
                          asset_href.startswith("../assets/") and "../.." not in asset_href,
                          asset_href)
                    # STAC relative resolution: hrefs resolve against the
                    # DOCUMENT carrying them (items/<id>.json), so the
                    # on-disk check joins the item's directory.
                    check("asset href resolves on disk",
                          os.path.exists(os.path.normpath(
                              os.path.join(os.path.dirname(item_path), asset_href))), asset_href)
                    check("COG verdict rides the asset property",
                          "sicnu:cog" in data and isinstance(data["sicnu:cog"], dict)
                          and "is_cog" in data["sicnu:cog"], str(data)[:160])
                else:
                    check("item document exists", False, item_path)

        manifest = dest + ".stac-publish.json"
        check("publish manifest written", os.path.exists(manifest), manifest)
        if os.path.exists(manifest):
            with open(manifest, encoding="utf-8") as fh:
                pub = json.load(fh)
            check("manifest schema is sicnu.stac-publish/1",
                  pub.get("schema") == "sicnu.stac-publish/1", str(pub.get("schema")))
            check("manifest reports published>=1", pub.get("summary", {}).get("published", 0) >= 1,
                  str(pub.get("summary")))

        # ---------- existing destination refusal (E-3) ----------
        code, env, _, _ = run_cli(
            cli, "outputs", "publish", project, f"--execution={target_execution}",
            f"--dest={dest}", "--json"
        )
        check("publish onto existing destination exits 3", code == EXIT_EXECUTION_FAILURE,
              f"exit={code}")

    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    if failures:
        print(f"{len(failures)} check(s) FAILED")
        return 1
    print("all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
