# EVIDENCE — run-history-cross-project-and-bridge-sync-202612

政策：每条能力声明映射到「本地命令 + 退出码」，或显式标 `not-executed`。No CI：不读取任何远端运行结果。

## Phase 0（2026-12-25）

| Claim | Command | Result |
| --- | --- | --- |
| master 基线 | `git fetch origin --prune; git rev-parse origin/master` | exit 0 · `8de0c23f442541b1599363d40c254c8ed5978e65` |
| 基线无漂移 | `git log --oneline 8de0c23f4..origin/master` | exit 0 · 空输出 |
| gh 登录态 | `gh auth status` | exit 0 · WindWang2 active |
| 开放 PR = 8 条 | `gh pr list --state open --limit 50 --json number` | 2871/2870/2869/2868/2867/2866/2864/2863 |
| 文件并集 403 路径 | `gh pr list … --json files`（快照 /tmp/open_pr_files.txt） | 403 行缩进路径 |
| npm 1.11.0 | `npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity` | exit 0 · `sha512-fbrXgetaUwe5gn6rU4KUe5kzqZOzuupjmerbTNCa+0KPtkdJpVUkQEMC1WF93T1zT6qC+oOk961uUFKv24WbPA==` |
| npm latest | `npm view @earendil-works/pi-coding-agent dist-tags` | `{ legacy-node20: 0.74.2, latest: 1.11.0 }` |
| 子代理 #1 审计 | 只读 Explore 代理（32 次工具调用） | 三项结论与主代理盘点一致，增量见 BASELINE §6 |

## Build resources 记录

- CMAKE_BUILD_PARALLEL_LEVEL=2 / ctest -j1：全程执行（各工作包小节记录）。
- Linux 宿主 RSS/负载可测（`ps`/`uptime`）——是否触发降 j1 按实测记录。
- configure 退出码（首次）：待工作包 A 首次构建后记录于此。

## OUT_OF_SCOPE（范围外发现）

（待各阶段补充）

## git status --porcelain（各工作包 commit 前）

（待各工作包小节粘贴）
