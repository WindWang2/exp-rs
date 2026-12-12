# PLAN — pi-p4-p5-execution-and-default-flip

执行主机：Linux（cachyos-3080）。SDK：1.7.0（D1）。每 Phase 结束 commit + rebase（runbook 第 3–4 步）。

| Phase | 内容 | 本机落法 | 关键产出 |
| --- | --- | --- | --- |
| 0 | 基线审计 + 自检 + 规划文件 | 已完成（BASELINE §1–§9）；GOAL 逐字落盘；.gitignore 白名单 + 首次 commit | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE |
| 1 | 工作包 A：三 stage | 按既有准备脚本在 Linux 逐个评估：Node/SDK stage（`prepare_pi_runtime.py`，1.7 升级已支持 linux-x64）尝试备齐；product wrapper stage（`prepare_pi_product.py`）尝试备齐；Python stage 需 CPython 3.12.16（本机无、不可下载 Windows 形态）→ 如实记录。每个 stage：命令 + 退出码 + receipt 路径；Windows 形态 stage（P5 搬迁消费）不可备 → 标注消费方缺失 | receipt + EVIDENCE Phase 1 |
| 2 | 工作包 B：P5 实跑 | `pwsh` 缺失 → 实测运行取证（exit 127 + 静态 guard 引用：`pi_p5_release_probe.ps1:81-83` pwsh<7.4 → exit 3；`:137-142` 非 Windows → executed:false + exit 3）。P5 = not-executed（不伪造）；矩阵「离线·搬迁」行如实标注 | EVIDENCE Phase 2 |
| 3 | 工作包 C：P4 | (a) configure（dev-default + 先例本地依赖配方）→ 构建 `test_python_agent_gui_delivery`（-j2 硬约束，ccache 热）；(b) 版本漂移缺陷实跑复现（红）；(c) 最小修复（BASELINE §8 表）→ 重建复跑（绿）；(d) `--language en --runs 1` 与 `--language zh_CN --runs 1` fixture 取证 + 截图（`SICNU_PI_P4_SCREENSHOT_DIR`）；(e) `--real` 无凭据 → exit 3 + not-executed 报告；(f) `ctest -R agent_backend` 回归 | EVIDENCE Phase 3 + P4-REAL |
| 4 | 脱敏复核 + 报告 | `build_redactions` 已内置；gate 5 扫描（rg 脱敏模式）0 命中；报告 JSON 复核 | gate 5 断言 |
| 5 | 工作包 D | 矩阵判定：离线·搬迁 not-executed → **默认不翻转**；`default-flip: not-executed`；台账 2026-12-08 基线/2026-12-09 实跑结论行；windows-packaging.md / model-validation.md 仅在与实跑事实不一致时修订 | 台账 + 文档 |
| 6 | 交叉复核 | 3 只读子代理（#1 基线审计 / #2 对抗 / #3 Standards-Spec）；失败则主代理内联 | REVIEW_LOG.md |
| 7 | 修复 | P2/P3 fixed or justified；P0/P1 = 0 | REVIEW_LOG disposition |
| 8 | Rebase + PR | 存在性断言 → push → `gh pr create`（do not merge） | PR URL |

完成门（GOAL Completion gate 1–9）逐条落点：gate 1→Phase 1；gate 2→Phase 2（预期 not-executed 如实标注）；gate 3→Phase 3/5 矩阵表；gate 4→P4-REAL 节（预期 not-executed + 变量名）；gate 5→Phase 4；gate 6→Phase 5（else 分支）；gate 7→Phase 5 台账；gate 8→Phase 6/7；gate 9→Phase 8 复验。
