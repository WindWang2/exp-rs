# EVIDENCE — fast-suite-last-nine-202612

原则：每个能力声明 ↔ 一条本地命令 + 退出码；未执行的明确标 `not-executed`。不读取任何 CI 运行结果。

## Phase 0（2026-12-29）

| # | 命令 | 结果 |
| --- | --- | --- |
| 0.1 | `git fetch origin --prune` | exit 0 |
| 0.2 | `git rev-parse origin/master` | `08653f39d803257be6532d899e4bdb99562511ed`（#3019 已合入） |
| 0.3 | `git log --oneline 8ef6a2daa..origin/master` | 12 条，粘 BASELINE §0 |
| 0.4 | `gh auth status` | Logged in (WindWang2, keyring) |
| 0.5 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（0 开放 PR） |
| 0.6 | `git worktree add ../exp-rs-fast-suite-last-nine-202612 -b zcode/fast-suite-last-nine-202612 origin/master` | exit 0，HEAD `08653f39d8` |
| 0.7 | `cmake --preset linux-dev`（worktree） | exit 0 |
| 0.8 | `git check-ignore -v .planning/fast-suite-last-nine-202612/GOAL.md` | 命中白名单 `!.planning/fast-suite-last-nine-202612/*.md`（.gitignore:1107） |
| 0.9 | `git check-ignore .planning/fast-suite-last-nine-202612/GOAL.md` | 无输出，exit 1（未被忽略 ✓，DECISIONS D-3） |
| 0.10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 ✓ |

资源记录：构建期 load 10.95（16 核，阈值 24）→ 维持 `-j2`；RSS 触发条件未触发（未达 70%）；同树单 ctest 纪律生效。

构建策略（DECISIONS D-7）：全图 28,846 边的全量构建于 23:35 停止（`TaskStop`，ninja 增量无损失），改定向构建 9 个 target（8 个测试二进制 + `capability_knowledge_tool`）。`local-gate --fast` 的 build 步按自身白名单构建受影响 target（scripts/local-gate.sh:121-135），不依赖全图。

### 定向基线运行数字（构建完成后回填）

（待回填）

### 突变检查记录（R1–R2 回填）

（待回填：每条 fixed-test 的"源码临时回退 → 测试失败 → 还原 → 测试通过"）

### 轮次表

| 轮 | 条目 | 处置 | 验证 | commit |
| --- | --- | --- | --- | --- |
| （待回填） | | | | |

## OUT_OF_SCOPE 节

（待回填）

## git status --porcelain 快照

（每轮 commit 后回填）
