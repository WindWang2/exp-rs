# PLAN — swarm-p2p3-wave2-202612

## Round plan

| round | shard (≤24) | protocol |
|---|---|---|
| R1 | 清单落盘与分片 | done in Phase 0（BASELINE.md） |
| R2–R11 | `lists/shards.tsv` 的 R2–R11 各 24 条 | 内循环 ①取片→②逐条复现归因→③产品缺陷先写失败用例→④最小修复→⑤定向 `ctest -R <目标> -j1`→⑥commit（`fix(<module>): <区间> <一句话>`）→⑦EVIDENCE 轮次表+台账回填 |
| R12 | 尾片 2 条 + 台账 + PR_BODY 处置表 + 门禁 | 存在性断言 → `local-gate` → Phase 5 定向复跑 → Phase 6 三审查 → Phase 7 rebase+push+PR |

每两轮 `git fetch origin && git rebase origin/master`（runbook step 3）；#3002 合入后立即 rebase 并把 13 条 `deferred-owned-by-3002` 移回工作清单。

## Per-item disposition protocol

1. 读 gist 行（id · level · loc · summary）；行号过期 → 按符号名重定位。
2. `diagnosing-bugs`：按"位置+摘要"复现；归因 ∈ {产品缺陷, 测试缺陷, 清单描述过期, 设计如此}。
3. 状态判定（Autonomy defaults #1/#2）：fixed / fixed-test / already-fixed（附 `git log -S` 或 `rg` 证据）/ not-reproduced（附最小复现尝试）/ wontfix-with-reason（具体到风险>收益）/ deferred-owned-by-3002 / deferred-qgis-vendored（附补丁建议）/ needs-product-track（写明两种读法）。
4. 产品缺陷 → `tdd`：先写失败用例（`tests/test_<module>_w2_<编号后缀>.cpp` 或并入既有文件用例名含清单编号），跑红 → 最小修复 → 跑绿。
5. 定向测试只跑被改目标；单条 ≤20 分钟，超时记 EVIDENCE.md，本轮末尾重试一次。

## Test registration rules

`tests/CMakeLists.txt` 只追加/修改本 track 触及测试的注册行；带 `LABELS SLOW` 的分层规则须遵守；`QT_QPA_PLATFORM=offscreen`；`ctest -j1`。

## Closure sequence (Phase 5–7)

- Phase 5: 全部被改测试目标定向复跑（`ctest -R '_w2_' -j1` + 每被改模块 `ctest -R '<模块正则>' -j1`），逐模块写 EVIDENCE.md。
- Phase 6: 3 只读子代理（#1 Phase 0 基线审计独立复核；#2 对抗审查；#3 Standards/gate 审查）→ REVIEW_LOG.md。
- Phase 7: 复核发现修复 → 存在性断言 → `bash scripts/local-gate.sh --fast` → rebase → push → `gh pr create`（do not merge, 不读检查）。

## Ledger

`docs/development/master-residuals.md` 追加 "wave 2 (swarm-p2p3-wave2-202612)" 小节：处置表全行（id · 状态 · 证据）。
