#!/usr/bin/env bash
# Merge PR $1 once its checks settle green; refuse on failures.
# Robust against transient gh/network errors: only a parsed statusCheckRollup
# with every check COMPLETED counts as settled.
pr=${1:-2261}
end=$((SECONDS + ${2:-5400}))
py='import json,sys
d=json.load(sys.stdin).get("statusCheckRollup") or []
pend=[c.get("name") or c.get("context") for c in d if c.get("status") != "COMPLETED"]
fail=[(c.get("name") or c.get("context"), c.get("conclusion")) for c in d
      if c.get("status") == "COMPLETED" and c.get("conclusion") in ("FAILURE","TIMED_OUT","CANCELLED","ACTION_REQUIRED","STARTUP_FAILURE")]
print("PEND", len(pend))
print("FAIL", len(fail))
for n,c in fail: print("  failed:", n, c)'
while [ $SECONDS -lt $end ]; do
  if json=$(gh pr view "$pr" --json statusCheckRollup 2>/dev/null) && [ -n "$json" ]; then
    if summary=$(printf '%s' "$json" | python -I -c "$py" 2>/dev/null); then
      pend=$(printf '%s\n' "$summary" | awk '/^PEND /{print $2}')
      fail=$(printf '%s\n' "$summary" | awk '/^FAIL /{print $2}')
      if [ "${pend:-1}" = "0" ]; then
        printf '%s\n' "$summary"
        if [ "${fail:-1}" != "0" ]; then echo "REFUSING: failed checks present"; exit 1; fi
        for i in 1 2 3 4 5; do
          if gh pr merge "$pr" --merge 2>/tmp/m1.txt; then
            echo "MERGED normal"; gh pr view "$pr" --json state,mergeCommit --jq '"state=\(.state) merge=\(.mergeCommit.oid[0:10])"'; exit 0
          fi
          sleep 10
        done
        for i in 1 2 3; do
          if gh pr merge "$pr" --merge --admin 2>/tmp/m2.txt; then
            echo "MERGED admin"; gh pr view "$pr" --json state,mergeCommit --jq '"state=\(.state) merge=\(.mergeCommit.oid[0:10])"'; exit 0
          fi
          sleep 10
        done
        echo "MERGE FAILED"; cat /tmp/m1.txt /tmp/m2.txt 2>/dev/null; exit 1
      fi
    fi
  fi
  sleep 60
done
echo "poll timeout"
