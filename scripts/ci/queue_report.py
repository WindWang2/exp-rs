#!/usr/bin/env python3
"""queue_report.py — read-only CI queue statistics from the GitHub Actions API.

Reports, for a trailing window (default 7 days):
  * run-level status counts per workflow (queued / cancelled / completed / in_progress)
  * run duration distribution (wall clock, created -> updated)
  * job-level queue-wait distribution for a bounded deep sample
    (first job started_at - run created_at); run-level run_started_at is
    created_at on this account (measured 2026-12-16), so run-level fields
    cannot express executor starvation — see docs/ci/queue-governance.md
  * superseded-count heuristic: a cancelled run counts as superseded when a
    newer run exists for the same workflow+branch+event

Read-only by design: every network call is a `gh api` GET. No workflow is
ever triggered, no run is cancelled, and no token is read or printed — the
gh CLI owns authentication.

Usage:
  python scripts/ci/queue_report.py [--days 7] [--json] [--deep 25]
                                    [--repo owner/name] [--pages 5]
Exit codes: 0 success; 1 usage/runtime error; 3 gh/API unavailable.
"""

import argparse
import datetime as dt
import json
import subprocess
import sys
import time

MAX_RETRIES = 3
REQUEST_TIMEOUT = 30


def parse_ts(value):
    if not value:
        return None
    return dt.datetime.fromisoformat(value.replace("Z", "+00:00"))


def gh_api(path, jq=None):
    """Run a single gh api GET with retry on transient failure. Returns parsed JSON."""
    cmd = ["gh", "api", path]
    if jq:
        cmd += ["--jq", jq]
    last_err = ""
    for attempt in range(MAX_RETRIES):
        try:
            out = subprocess.run(cmd, capture_output=True, text=True, timeout=REQUEST_TIMEOUT)
        except subprocess.TimeoutExpired:
            last_err = "timeout"
            continue
        if out.returncode == 0:
            try:
                return json.loads(out.stdout)
            except json.JSONDecodeError:
                # --jq line-oriented output is not used for json-mode callers;
                # treat unparseable stdout as a transient error and retry.
                last_err = "unparseable response"
                continue
        last_err = (out.stderr or out.stdout or "unknown error").strip().splitlines()
        last_err = last_err[0][:200] if last_err else "unknown error"
        if "EOF" in str(last_err) or "rate limit" in str(last_err).lower() or "502" in str(last_err) or "503" in str(last_err):
            time.sleep(1 + attempt)
            continue
        # Non-transient error: still retry per GOAL (2 retries) but bail after.
        time.sleep(1)
    raise RuntimeError(f"gh api failed after {MAX_RETRIES} attempts: {last_err}")


def detect_repo(cli_repo):
    if cli_repo:
        return cli_repo
    out = subprocess.run(["git", "remote", "get-url", "origin"], capture_output=True, text=True)
    if out.returncode != 0:
        raise RuntimeError("no --repo given and `git remote get-url origin` failed")
    url = out.stdout.strip()
    for sep in ("github.com/", "github.com:"):
        if sep in url:
            tail = url.split(sep, 1)[1]
            return tail.removesuffix(".git").strip("/")
    raise RuntimeError(f"cannot parse owner/repo from origin url: {url}")


def percentile(sorted_vals, p):
    if not sorted_vals:
        return None
    idx = min(len(sorted_vals) - 1, int(len(sorted_vals) * p))
    return sorted_vals[idx]


def dist(seconds_list):
    vals = sorted(seconds_list)
    if not vals:
        return {"n": 0, "p50": None, "p90": None, "max": None}
    return {"n": len(vals), "p50": percentile(vals, 0.5),
            "p90": percentile(vals, 0.9), "max": vals[-1]}


def fetch_runs(repo, days, pages):
    since = (dt.datetime.now(dt.timezone.utc) - dt.timedelta(days=days)).strftime("%Y-%m-%dT%H:%M:%SZ")
    runs = []
    truncated = False
    for page in range(1, pages + 1):
        path = f"repos/{repo}/actions/runs?per_page=100&page={page}&created=%3E%3D{since}"
        data = gh_api(path)
        batch = data.get("workflow_runs", [])
        runs.extend(batch)
        if len(batch) < 100:
            break
    else:
        truncated = True
    if len(runs) == pages * 100:
        truncated = True
    return runs, truncated


def fetch_job_queue_wait(repo, run_id):
    """Earliest job start minus nothing — caller computes the delta.
    Returns (earliest_started_at, job_count) or (None, 0)."""
    data = gh_api(f"repos/{repo}/actions/runs/{run_id}/jobs?per_page=100")
    jobs = data.get("jobs", [])
    starts = [parse_ts(j.get("started_at")) for j in jobs if j.get("started_at")]
    starts = [s for s in starts if s]
    return (min(starts) if starts else None), len(jobs)


def main():
    ap = argparse.ArgumentParser(description="Read-only GitHub Actions queue report")
    ap.add_argument("--days", type=int, default=7)
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--deep", type=int, default=25,
                    help="job-level queue-wait sample size (most recent non-queued runs); 0 disables")
    ap.add_argument("--repo", default=None)
    ap.add_argument("--pages", type=int, default=5, help="max run-list pages of 100 (default 5)")
    args = ap.parse_args()

    try:
        repo = detect_repo(args.repo)
    except RuntimeError as e:
        print(f"error: {e}", file=sys.stderr)
        return 1

    try:
        runs, truncated = fetch_runs(repo, args.days, args.pages)
    except RuntimeError as e:
        print(f"error: {e}", file=sys.stderr)
        return 3

    now = dt.datetime.now(dt.timezone.utc)
    workflows = {}
    totals = {"runs": 0, "queued": 0, "cancelled": 0, "completed": 0,
              "in_progress": 0, "waiting": 0, "other": 0}

    def bucket(name):
        if name not in workflows:
            workflows[name] = {
                "runs": 0, "queued": 0, "cancelled": 0, "completed": 0,
                "in_progress": 0, "other": 0, "success": 0, "failure": 0,
                "superseded": 0, "branches": {},
                "_queue_waits": [], "_durations": [], "_run_rows": [],
            }
        return workflows[name]

    # index for superseded heuristic: newest created per (workflow, branch, event)
    newest = {}
    for r in runs:
        key = (r.get("name"), r.get("head_branch"), r.get("event"))
        created = parse_ts(r.get("created_at"))
        if created and (key not in newest or created > newest[key]):
            newest[key] = created

    deep_candidates = []
    for r in runs:
        name = r.get("name") or "?"
        w = bucket(name)
        w["runs"] += 1
        totals["runs"] += 1
        status = r.get("status") or ""
        conclusion = r.get("conclusion") or ""
        if status == "queued":
            w["queued"] += 1; totals["queued"] += 1
        elif status == "in_progress":
            w["in_progress"] += 1; totals["in_progress"] += 1
        elif status == "completed":
            w["completed"] += 1; totals["completed"] += 1
            if conclusion == "cancelled":
                w["cancelled"] += 1; totals["cancelled"] += 1
                key = (r.get("name"), r.get("head_branch"), r.get("event"))
                created = parse_ts(r.get("created_at"))
                if created and newest.get(key) and newest[key] > created:
                    w["superseded"] += 1
            elif conclusion == "success":
                w["success"] += 1
            elif conclusion == "failure":
                w["failure"] += 1
        else:
            w["other"] += 1; totals["other"] += 1

        branch = r.get("head_branch") or "?"
        w["branches"][branch] = w["branches"].get(branch, 0) + 1

        created = parse_ts(r.get("created_at"))
        updated = parse_ts(r.get("updated_at"))
        if created and updated and status == "completed":
            w["_durations"].append((updated - created).total_seconds())
        if status in ("completed", "in_progress"):
            deep_candidates.append((created or now, r))

        w["_run_rows"].append({
            "id": r.get("id"), "branch": branch, "event": r.get("event"),
            "status": status, "conclusion": conclusion,
            "created_at": r.get("created_at"), "updated_at": r.get("updated_at"),
        })

    # job-level queue waits for the newest --deep non-queued runs
    deep_candidates.sort(key=lambda t: t[0], reverse=True)
    deep_errors = 0
    sampled = deep_candidates[: max(0, args.deep)]
    for _, r in sampled:
        created = parse_ts(r.get("created_at"))
        try:
            first_start, _njobs = fetch_job_queue_wait(repo, r.get("id"))
        except RuntimeError:
            deep_errors += 1
            continue
        if created and first_start and first_start >= created:
            wname = r.get("name") or "?"
            workflows[wname]["_queue_waits"].append((first_start - created).total_seconds())

    out = {
        "generated_at": now.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "repo": repo,
        "window_days": args.days,
        "truncated_at_page_cap": truncated,
        "deep_sampled": len(sampled),
        "deep_errors": deep_errors,
        "totals": totals,
        "workflows": [],
    }
    for name in sorted(workflows):
        w = workflows[name]
        row = {k: v for k, v in w.items() if not k.startswith("_")}
        row["name"] = name
        row["queue_wait_seconds"] = dist(w["_queue_waits"])
        row["run_duration_seconds"] = dist(w["_durations"])
        row["runs_detail"] = sorted(w["_run_rows"], key=lambda x: x.get("created_at") or "", reverse=True)
        out["workflows"].append(row)

    if args.json:
        print(json.dumps(out, indent=1, ensure_ascii=False))
        return 0

    # text table
    print(f"queue report — {repo} — last {args.days}d — generated {out['generated_at']}")
    print(f"totals: runs={totals['runs']} queued={totals['queued']} cancelled={totals['cancelled']} "
          f"completed={totals['completed']} in_progress={totals['in_progress']}"
          + ("  [truncated at page cap]" if truncated else ""))
    hdr = f"{'workflow':40s} {'runs':>5s} {'queued':>6s} {'canc':>5s} {'compl':>6s} {'supersed':>8s} {'qwait p50/p90/max (min)':>26s} {'dur p50/max (min)':>20s}"
    print(hdr)
    print("-" * len(hdr))
    def fmt_dist(d, div=60.0):
        if d["n"] == 0:
            return "-"
        p50 = d["p50"] / div if d["p50"] is not None else 0
        p90 = d["p90"] / div if d["p90"] is not None else 0
        mx = d["max"] / div if d["max"] is not None else 0
        return p50, p90, mx
    for wf in out["workflows"]:
        qw = fmt_dist(wf["queue_wait_seconds"])
        du = fmt_dist(wf["run_duration_seconds"])
        qs = f"{qw[0]:.1f}/{qw[1]:.1f}/{qw[2]:.1f}" if isinstance(qw, tuple) else "-"
        ds = f"{du[0]:.1f}/{du[2]:.1f}" if isinstance(du, tuple) else "-"
        print(f"{wf['name'][:40]:40s} {wf['runs']:5d} {wf['queued']:6d} {wf['cancelled']:5d} "
              f"{wf['completed']:6d} {wf['superseded']:8d} {qs:>26s} {ds:>20s}")
    print(f"deep sample: {len(sampled)} runs (job-level queue waits), errors={deep_errors}")
    print("note: run duration is wall clock created->updated and includes in-run job queueing; "
          "job-level qwait = first job started_at - run created_at")
    return 0


if __name__ == "__main__":
    sys.exit(main())
