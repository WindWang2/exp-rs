# EVIDENCE — swarm-p2p3-wave2-202612

Every capability claim = local command + exit code, or explicitly `not-executed`. No CI reads anywhere (hard rule).

## Phase 0 (2026-12-28)

| step | command | exit | result |
|---|---|---|---|
| fetch | `git fetch origin --prune` | 0 | `origin/master = dec0e3d243`（GOAL 快照 535b0b2ba 之后又合入 #3015/#3016 等,log 见 BASELINE.md） |
| auth | `gh auth status` | 0 | logged in as WindWang2 (keyring) |
| open PRs | `gh pr list --state open --limit 50 --json …` | 0 | 仅 #3002（100 文件）；#3015 已合入 |
| PR files | `gh pr view 3002 --json files --jq '.files[].path'` | 0 | 100 paths → `lists/pr3002-files.txt` |
| gists | `gh api gists/<id>` ×5（带认证） | 0×5 | engine 134365B / xcut 40817B / agent 11109B / app 10293B / vendored 10909B |
| vendored gist id | `gh issue view 2858 --json body -q .body` | 0 | `6729979495e649d92b98f21c3e9ed286` |
| wave1 PR bodies | `gh pr view 3004..3012 --json number,body` ×9 | 0×9 | 处置表 183 行 → 19 untouched / 3 out-of-universe / **161 disposed** → `lists/wave1-disposed.txt` |
| parse | `python3 /tmp/w2-scripts/build_worklist.py` | 0 | 463/125/26/28/26 全对齐;worklist 494 actionable + 13 deferred-3002 |
| shard | greedy fill（layer order） | 0 | `lists/shards.tsv` R2–R11 ×24 + R12×2;remainder 252 |
| gate9 pre-check | `grep -E "尽量|适当|必要时|合理|充分|酌情" …/GOAL.md \| grep -vc "grep -E"` | 0 | **0** ✓ |
| vendored 判定 | `git log --name-only --format= 6dd11772ce..origin/master -- src/core/ src/gui/ \| sort -u` | 0 | 2212 本地修改文件;14 条 actionable VD 全部 in-scope |
| review 读件 | goal-template 存在性断言节 :246+;PR3007/3008 处置表;#2880 PR_BODY 范式 | — | 完成 |

**Phase 0 step 8（本机基线定向运行）**：见下方"R2 基线"小节（configure 完成后回填）。

### Configure record

- Preset: `linux-dev`（D-2;GOAL 的 `build-dev` 不存在于 CMakePresets.json——preset 列表实测 `['base','linux-dev','win-dev','dev-default','offline-lab','ci-fast','ci-full','sanitizer-debug','release-package']`）。
- Configure exit code: _pending 回填_
- CPU/RSS 采样：`ps`/`uptime` 可测 → 硬约束适用。

### R2 基线（src/data + src/runtime 定向目标）

_pending 回填_

### OUT_OF_SCOPE

- （预留节,收尾时汇总）

### 预算行

- （超 1.5× 阶段包线时追加）

## Round log

| round | shard | items | fixed | verdicts | commit | evidence |
|---|---|---|---|---|---|---|
| R1 | 清单+分片 | — | — | — | (first commit) | BASELINE.md |
| R2 | src/data(20)+src/runtime(4) | | | | | |
| R3 | runtime(5)+sdk(7)+plugins(6)+providers(6) | | | | | |
| R4 | providers(4)+python(15)+geospatial(5) | | | | | |
| R5 | geospatial(24) | | | | | |
| R6 | geospatial(16)+dataset(8) | | | | | |
| R7 | dataset(7)+analysis(17) | | | | | |
| R8 | analysis(9)+experiment(15) | | | | | |
| R9 | experiment(14)+study(2)+agent_ops(2)+agent(6) | | | | | |
| R10 | agent(5)+app(10)+core(9) | | | | | |
| R11 | gui(5)+_ODD_(15)+tests(4) | | | | | |
| R12 | tools(1)+tests(1)+收口 | | | | | |

（每轮小节：`git status --porcelain` 全文 + 定向测试输出摘要 + 逐条处置。）
