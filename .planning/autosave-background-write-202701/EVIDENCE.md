# EVIDENCE — autosave-background-write-202701

Format: every capability claim = local command + exit code. No CI reads anywhere in this track.

## Phase 0 (2027-01-01)

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| origin/master SHA | `git rev-parse origin/master` | 0 | `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| commits since GOAL baseline | `git log --oneline 6d6d8ddb9..origin/master` | 0 | 4 commits (#3052, #3053 merges) |
| gh auth | `gh auth status` | 0 | WindWang2, keyring |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]` |
| open issues | `gh issue list --state open --limit 20 --json number,title` | 0 | only #2857 |
| PR 3050 Still-open | `gh pr view 3050 --json title,body` | 0 | quoted in GOAL/BASELINE |
| PR 3051 tail | `gh pr view 3051 --json body` | 0 | "UI3-02-F13 is not in this change…" |
| #2857 checker comment | `gh issue view 2857 --comments` | 0 | UI3-02-F13 remains |
| ADR 0224/0225 exist on origin | `git ls-tree origin/master docs/adr/` + `git cat-file -e` | 0 | both present |
| worktree created | `git worktree add ../exp-rs-autosave-background-write-202701 -b zcode/autosave-background-write-202701 origin/master` | 0 | HEAD=5dcd616996 |
| planning whitelist | `git check-ignore -v .planning/.../GOAL.md` | 0 | matches negation `!.planning/autosave-background-write-202701/*.md` (whitelisted); `git add` acceptance below |
| GOAL.md indeterminate words | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc` | 1 (0 matches) | 0 ✓ |

### Build evidence

| Claim | Command | Exit | Result |
| --- | --- | --- | --- |
| configure | `cmake --preset linux-dev` (worktree) | pending | (log appended when finished) |

### Resource log (builds)

(pending first build)

## First commit

(pending — `git status --porcelain` pasted here per runbook step 3)

## WP-A / WP-B / WP-C / WP-D evidence sections

(pending)

## OUT_OF_SCOPE

(pending — candidates: thread-safe project snapshot design; manual-save/Save-As backgrounding)
