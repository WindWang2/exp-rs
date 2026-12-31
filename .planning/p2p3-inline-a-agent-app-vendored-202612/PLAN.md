# PLAN — p2p3-inline-a-agent-app-vendored-202612

基线：worktree 分支 `zcode/p2p3-inline-a-agent-app-vendored-202612` ← `origin/master` = `08653f39d8`（2026-12-29，含 #3019）。
预算：300M tokens；轮次 ≤10；每轮 ≤4 条；单条 ≤20 分钟；构建 `-j2`、ctest `-j1` + offscreen；只定向测试。

## 轮次分片

| 轮 | 工作包 | 条目 | 备注 |
|---|---|---|---|
| R1 | A1 | AG3-01-F05, AG3-01-F06, AG3-02-F02, AG3-02-F03 | Json 校验组 + executor 竞态 |
| R2 | A1 | AG3-02-F04, AG3-02-F05, AG3-02-F12, AG3-02-F10 | 光谱单位/顺序 + modalities 契约 + 熵源 |
| R3 | A1 | AG3-02-F06, AG3-02-F07, AG3-02-F08, AG3-02-F09 | 生命周期/资源上限（行为不可见变化约束） |
| R4 | A2 | UI3-02-F15, UI3-02-F16, UI3-02-F05, UI3-02-F06 | session JSON 截断 / 删除失败 / 状态机 / 剪贴板 CRS |
| R5 | A2 | UI3-02-F09, UI3-02-F12, UI3-02-F13, UI3-02-F17 | OBIA sidecar / catalog 写失败 / autosave / rollBack |
| R6 | A2 | UI3-03-F02, UI3-03-F03, UI3-03-F04, UI3-03-F05 | 并发 epoch / Swipe QPointer / 死槽裁决 / int 窄化 |
| R7 | A3 | VD-01-F01, VD-01-F02, VD-04-F01, VD-04-F02 | 空输入/越界/自赋值/负精度守卫 |
| R8 | A3 | VD-02-F01, VD-02-F02, VD-02-F03, VD-09-F07 | plugin 同名 / PROJ 版本 / 同步空列表 / sprite 相对解析 |
| R9 | A3 | VD-09-F04, VD-09-F08, VD-10-F05, VD-05-F03(+F04) | 渲染空符号 / auth 未初始化 / 导出短写 / stub 刷新与 enabled |
| R10 | 补跑 | UI3-03-F06 + A3 溢出条目（≥2）+ 两次超时补跑 | 台账 39 行 + PR_BODY |

A2 13 条 = 4+4+4+1(→R10)；A3 14 条 = 4+4+4+2(→R10)；R10 共 ≥3 条补跑 + 台账。

## 内循环协议（每轮）

① 取片 → ② 逐条按"位置+触发条件"复现归因（diagnosing-bugs）→ ③ 产品缺陷先写失败用例（名含编号，进 `tests/test_<a1|a2|a3>_w2*.cpp`）→ ④ 最小修复 → ⑤ `ctest -N -R` 先验匹配数 → 定向 `ctest -R -j1` → ⑥ commit（`fix(<a1|a2|a3>): <编号> …`）→ ⑦ EVIDENCE.md 回填。每两轮 `git fetch && git rebase origin/master`。

## 收口（Phase 5–7）

- 全部被改测试目标定向复跑；`bash scripts/local-gate.sh --fast` 退出码 0。
- 子代理 #2 对抗审查、#3 Standards/gate 审查 → REVIEW_LOG.md；P0/P1=0。
- `docs/development/master-residuals.md` 追加 39 行台账；PR_BODY 处置表 39 行。
- rebase → push → `gh pr create`（不合并，不读检查状态）。
