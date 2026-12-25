# EVIDENCE — foundation-derived-data-resync-202612

证据政策：每条能力声明映射到 本机命令 + 退出码，或显式标注 not-executed。不读取任何 CI 运行结果。

## Phase 0

### 上游复核

- `git fetch origin --prune` → OK。
- `git rev-parse origin/master` → `33dbcba45762ec9bece2c8a965f6bf9fa2946757`；`git log --oneline 33dbcba45..origin/master` → 空。
- `gh auth status` → exit 0，账号 WindWang2（keyring）。
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`（开放 PR 为 0）。未读取任何 workflow 运行/检查状态。

### 构建

- configure：`cmake --preset linux-dev` —— 退出码：**待回填**。

### 资源日志（构建期间每 60 s）

> 待回填：RSS（`ps`/`free`）与 load（`uptime`）。宿主 16 核 / 62 GB，两者均可测。

## OUT_OF_SCOPE（范围外发现，autonomy default #6）

> 待回填。
