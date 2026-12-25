# DECISIONS — modularize-project-202612

- **D-001 · 复用既有 worktree/构建树** · 新 track 分支 `zcode/modularize-project-202612` 从 `origin/master`（`c510955438`）切出，在既有 worktree `exp-rs-foundation-fast-suite-green-202612b` 内切换（既有 `.build/linux-dev` 24 GB 构建树复用；全新 worktree 会撞上共享对象库中 1 个损坏 blob，且全量重建需数小时）。目录名保持旧 track 名（不影响构建/提交），规划目录用新 slug `.planning/modularize-project-202612/`。
