# EVIDENCE — p2p3-inline-a-agent-app-vendored-202612

全部验收只认本地命令实际输出；不读取任何 CI / PR 检查状态。

## Phase 0

| 项 | 命令 | 结果 | 退出码 |
|---|---|---|---|
| fetch + SHA | `git fetch origin --prune; git rev-parse origin/master` | `08653f39d803257be6532d899e4bdb99562511ed`（#3019 已合入） | 0 |
| 基线增量 | `git log --oneline 8ef6a2daa..origin/master` | 11 commits（fast-suite-last-mile track + merge） | 0 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（空） | 0 |
| gh 登录态 | `gh auth status` | Logged in (WindWang2, keyring) | 0 |
| PR #3019 文件清单 | `gh pr view 3019 --json files --jq '.files[].path'` | 17 个文件（tests/gate/docs/.gitignore），与 39 个位置文件零相交 | 0 |
| PR 3006/3010/3011 文件清单 | `gh pr view <n> --json files` | 见 BASELINE.md 体例节 | 0 |
| vendored 标注约定 | `gh pr diff 3006 | grep -E '^\+' | grep 'exp-rs'` | 无命中 → 无约定 → 新增 `// exp-rs <编号>:`（D2） | 1（无命中） |
| worktree | `git worktree add ../exp-rs-p2p3-inline-a-agent-app-vendored-202612 -b zcode/p2p3-inline-a-agent-app-vendored-202612 origin/master` | HEAD → 08653f39d8 | 0 |
| configure | `cmake --preset linux-dev`（worktree 内） | Generating done；build files written | 0 |
| GOAL.md gate9 自检 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0（命中数） | — |
| 39 条定位核对 | 子代理#1（只读） | → BASELINE.md 核对表 | — |

资源监测：Linux 宿主；`uptime`/`free` 可测；构建统一 `-j2`，RSS>70% 或 load>24（1.5×16 核）时降 `-j1`。
60s 采样器：`.planning/p2p3-inline-a-agent-app-vendored-202612/build-resources.log`（含 TRIGGER-DOWNJ1 行检测）。
冷构建树首次构建（worktree 新建）：qgis_core/gui → sicnu_agent 链 → fat 车道补 sicnu_processing 等；共享宿主多 epic 并行（load 基线 7–21）。
git status --porcelain（R1–R9 编辑全部暂存待验证）：12 生产文件 + 3 测试文件 + tests/CMakeLists.txt + master-residuals.md。

## 内循环轮次表

| 轮 | 条目 | 处置 | 用例/证据 | ctest 结果 | commit |
|---|---|---|---|---|---|
| （待填） | | | | | |

## OUT_OF_SCOPE

（无记录 / 追加于此）

## 收尾

（待填：存在性断言、local-gate --fast、push、PR URL）
