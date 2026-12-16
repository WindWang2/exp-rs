# EVIDENCE — testenv-and-ci-queue-governance-202612

所有能力声明映射到本机命令 + 退出码；未执行项显式标注 not-executed。时间均为 CST。

## Phase 0

- `git fetch origin --prune` → exit 0；`origin/master` = bade6ca01cceac1b40ffe437166a40daef621ba3
- `gh auth status` → exit 0（WindWang2, keyring）
- `gh pr list --state open --limit 50` → `[]` exit 0
- 队列统计原始输出：见 BASELINE §5.3（近 7 天 500 条全部 queued；completed 样本 Pi 42/42 failure、Python 18/18 success、p50 564–933min）
- `python3 -c "import yaml"` → PyYAML 6.0.5 可用（gate 2 可执行）
- pwsh：系统缺失；用户态 7.7.1 `/tmp/pwsh-install/pwsh/pwsh` 实测 `pwsh-ok 7.7.1`
- configure：`cmake --preset linux-dev` 进行中，退出码待补

## OUT_OF_SCOPE

（待补）

## Phase 1（工作包 A）

- `git diff` 三文件：+65/-13，仅 concurrency/paths 块（EVIDENCE 快照：ci.yml concurrency 19–33 行；pi-runtime.yml on.paths 6–32/36–47、concurrency 45；python-runtime.yml 同构）
- gate 1 实测：`grep -rn 'concurrency:' .github/workflows` → 3 命中（ci.yml:19, python-runtime.yml:33, pi-runtime.yml:43）；`grep -rn 'cancel-in-progress'` → 4 命中 ≥ 3；`paths:` 存在于 pi/python 两个文件
- gate 2 实测：`python3 -c "import glob,yaml; ..."` → `ok`（PyYAML 6.0.5）
- 表达式语义复核：`github.event.number` 仅在 pull_request 分支求值（`&&`/`||` 短路惯用法，GitHub 官方文档模式）；push/dispatch 事件取 `github.ref_name`
- 与 #1490 决策冲突的处置：ci.yml 注释内明确记载反转理由（7 天 500 运行全 queued）；详细权衡留 docs/ci/queue-governance.md（Phase 5）

git status --porcelain（Phase 1 commit 前）:
```
 M .planning/testenv-and-ci-queue-governance-202612/DECISIONS.md
```
（DECISIONS D-010 追加早于首次 commit 落盘，随本 Phase 一并入库）
