# PLAN — foundation-test-debt-p2p3-burn-202612b

对 GOAL 的执行排程（轮次 ≤ 12，预算 360M tokens，无 CI）。

## 阶段映射

| Phase | 轮次 | 内容 | 出口条件 |
|---|---|---|---|
| 0 | —（本轮） | fetch/PR 比对/gist 导入/文档阅读/本机基线/落盘 | 首次 commit 完成；BASELINE.md 含 191 条表 |
| 1（R1 / 包A） | 1 | 导入脚本收尾 + 基线运行（分批） | `--check` 退出码 0；基线状态回填 BASELINE.md §3 |
| 2–4（R2–R4 / 包B） | 3 | 生命周期与资源类（TE-01/03/05/06 中生命周期、资源泄漏、句柄清理条目） | 每条有处置；文件定向复跑通过；逐轮 commit |
| 5–7（R5–R7 / 包C） | 3 | 断言强度与夹具类（弱断言、恒真断言、夹具不符） | 断言变更台账三栏齐全；复跑通过 |
| 8–10（R8–R10 / 包D） | 3 | 时序、超时与平台假设类（sleep/竞态/POSIX/路径编码） | sleep 条目按 #1751 裁决归类；可移植层沿用 |
| 11–12（R11–R12 / 包E） | 2 | 收口归类 + 处置表 | PR_BODY.md 处置表 191 行、open=0 |
| 5 | — | 全部被修改测试复跑 + CHANGELOG | EVIDENCE.md 逐文件记录 |
| 6 | — | 3 只读子代理交叉复核 | REVIEW_LOG.md 三份，P0/P1=0 |
| 7 | — | 复核修复 + rebase + push + PR | PR URL 上报，不合并 |

## 每轮协议（内循环）

① 取批（≤16 条，从 BASELINE.md §2 `open` 行）→ ② 复现判定（测试自身缺陷 / 产品缺陷 / 数据漂移 / 不复现）→ ③ 修复（产品缺陷先失败用例；≤40 行且不在其它 track 写范围才动 src）→ ④ 定向 `ctest -R <target> -j1` → ⑤ commit `test(<module>): <编号> <一句话>` → ⑥ EVIDENCE.md 轮次表更新。

## 构建与测试环境

- preset `linux-dev`（binaryDir `.build/linux-dev`，Ninja，`-j2`；RSS>70% 或 load>24 → `-j1`）
- 测试：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R <family> -j1 --timeout 600`（preset 自带 `-j1`）
- 资源日志：60s 周期记录 CPU/RSS（`uptime` / `free` / `ps`）至构建日志

## 风险与预案

| 风险 | 预案 |
|---|---|
| 首次全量构建耗时长 | configure 后仅构建清单涉及的测试目标（`cmake --build --preset linux-dev --target <tgt>`），避免 18056 文件全量；分批 ≤40 目标 |
| 行号过期（清单基于 2026-12-23 master） | 按符号名重定位；重定位记录在 EVIDENCE.md 轮次行 |
| `tests/CMakeLists.txt` rebase 冲突 | 加载 resolving-merge-conflicts 技能；每两轮 rebase 一次 |
| 测试目标需要产品库 | 目标构建自动拉起依赖；若个别目标依赖数据派生物 → deferred-owned-by-04 |
