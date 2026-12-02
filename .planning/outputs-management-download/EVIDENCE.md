# EVIDENCE — outputs-management-download

All evidence is local-command based. No CI is used, triggered, or cited.

## Phase 0

### Commands & exits

| Command | Exit | Note |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | origin/master = `c728cf9a8026…` |
| `git log --oneline c728cf9a..origin/master` | 0 | 空（无新提交） |
| `gh auth status` | 0 | logged in (WindWang2) |
| `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 0 | 12 PRs (#2241–#2253) |
| `git worktree add ../exp-rs-outputs-management-download -b zcode/outputs-management-download origin/master` | 0 | HEAD c728cf9a80 |
| `git check-ignore -q .planning/outputs-management-download/GOAL.md` | 1 | 未被忽略（白名单生效）；`check-ignore -v` 显示否定规则 `!.planning/outputs-management-download/*.md`（.gitignore:888） |
| `cmake --preset dev-default -DCMAKE_BUILD_PARALLEL_LEVEL=2` | **1** | 失败：OpenCV 缺失（`src/processing/CMakeLists.txt:12`） |
| `cmake --preset dev-default -DCMAKE_BUILD_PARALLEL_LEVEL=2 -DOpenCV_DIR=/home/kevin/projects/rs-studio/main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5` | **0** | Generating done (37.9s) |
| gate#10 `grep -E "尽量\|适当…" GOAL.md \| grep -vc "grep -E"` | 0 hits | 通过 |

### Build resource log

- Host: Linux, 16 cores. RSS/load measurement: `ps`/`uptime` available（将随每次 build 记录）。
- Generator: Unix Makefiles (preset default); parallelism via `cmake --build --parallel 2`（等价 Ninja -j2 约束；`-j$(nproc)` 未使用）。
- OpenCV_DIR 决策记 DECISIONS.md D-006。

### Phase 0 `git status --porcelain`（首次 commit 前）

（待首次 commit 时粘贴）

## OUT_OF_SCOPE

（按 Autonomy default 6 记录范围外发现；`resources/subscribe` 预列为后续项。）
