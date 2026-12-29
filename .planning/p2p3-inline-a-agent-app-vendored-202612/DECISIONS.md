# DECISIONS — p2p3-inline-a-agent-app-vendored-202612

 autonomy=full：全部决策在此留痕，不向用户提问。

| # | 时间 | 决策 | 选项与理由 |
|---|---|---|---|
| D1 | P0 | 分支基点取当前 `origin/master` = `08653f39d8`，而非 GOAL 快照的 `8ef6a2daa` | #3019 已在 Phase 0 前合入（`gh pr list --state open` → `[]`）。GOAL 规定"off `origin/master`"，取最新可避免已知 rebase；39 个位置对该新 SHA 重新核对（子代理#1），漂移按符号名重定位。备选（按 8ef6a2daa 开分支）被否：#3019 已改 `tests/CMakeLists.txt`/`.gitignore`/`master-residuals.md` 三个本 track 必改文件，基于旧点必产生 rebase 冲突。 |
| D2 | P0 | vendored 修改标注：**仓库无既有约定**（`gh pr diff 3006` 全文无 `exp-rs` 前缀，注释为普通解释性文字，沿个别文件内既有 `ANTIGRAVITY:` 加固注释风格）→ 按 autonomy defaults 第 2 条，本 track 在 `src/core`、`src/gui` 每个改动块上方加 `// exp-rs <清单编号>: <一句话原因>`。**这是新增的标注方式**。 | 备选：不加标注（随 3006 先例）——被 GOAL gate 4 否（要求每个改动块有标注）；选 defaults 规定的显式标注。 |
| D3 | P0 | `OWNED_BY_OPEN_PR` 表为空（Phase 0 时点开放 PR = 0），无 deferred-owned-by 条目 | 实测输出：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`。 |
| D4 | P0 | 测试落点：新增三个测试可执行 `test_a1_w2` / `test_a2_w2` / `test_a3_w2`（各自可拆 `*_b` 等多个源），注册行照 tests/CMakeLists.txt 既有模板；分钟级用例 `LABELS SLOW` | 待子代理#1 报告注册模板后定稿链接库清单。 |
