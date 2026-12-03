# PLAN — foundation-hardening-202612

GOAL 全文见 `GOAL.md`；本文件是执行序与当前状态的薄台账。

## 执行序

| Phase | 内容 | 状态 |
| --- | --- | --- |
| 0 | 基线审计（SHA/PR 重叠/307 P2 解析/旧 P1 溯源/workflow·ADR·脚本盘点）+ 规划文件落盘 + 首次 commit | done |
| R1 (Phase 1) | 基础设施：scan_sleep_assert.py + ≥40 处 sleep→条件等待 + tier=platform 标签与 windows-test-tier/macos-test-tier job + run_test_tier.{ps1,sh} + diagnose_flake.ps1（4 形态） | pending |
| R2–R9 (Phase 1–4) | P2 清偿内循环：agent → processing → operators → app → geospatial，每轮 ≤10 条 | pending |
| R10 (Phase 4 内) | 文档台账：ADR 去重（19 组 46 文件）+ docs/adr/README.md + CLAUDE.md/AGENTS.md/goal-template 注记 + build.cmd 移出根目录 + .gitignore 加 `=` | pending |
| 5 | 测试 + CHANGELOG + 认证（Completion gate 1–8 逐条跑） | pending |
| 6 | 3 只读子代理交叉复核（基线审计已并入主代理 Phase 0 → 名额分配见 DECISIONS D-6） | pending |
| 7 | 复核发现修复 | pending |
| 8 | Rebase + 存在性断言 + push + gh pr create | pending |

## 内循环协议（R2–R9，每轮）

① 取下一条未处置项 → ② 复现（记录命令）→ ③ 失败用例（红，`tests/test_<module>_swarm_p2_<topic>.cpp`）→ ④ 最小修复（绿）→ ⑤ `ctest -R <family> -j1` → ⑥ commit `fix(<module>): <issue#> <一句话>` → ⑦ EVIDENCE.md 轮次表。

出口：307 条全处置 / rounds≤10 / 包线用尽。PR_BODY.md 处置表 ≥80 行（gate 2）。

## 主机适配（linux host，记 DECISIONS D-1）

- 构建入口：CMakePresets build preset `dev-default`（GOAL 所写 `build-dev` 不存在，最近似名）。
- gate 1 的"本机 Windows"按本机 = linux 执行；windows/macos 的 tier=platform 运行记 `not-executed`（CI-only）。
- gate 4/5 的 PowerShell 命令以 linux 等价命令执行（`ls | cut -d- -f1 | uniq -d`、`ls build.cmd …`）。
- `ninja` 在用户交互 zsh 有 `-j16` alias：本 track 全部构建显式 `-j2`，别名在非交互 shell 不生效。
- ccache 可用（主仓历史命中率 98%）→ worktree 首次构建预期大部分命中。
