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
