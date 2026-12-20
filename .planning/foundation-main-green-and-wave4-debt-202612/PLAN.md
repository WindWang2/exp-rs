# PLAN — foundation-main-green-and-wave4-debt-202612

轨道:主干 CI 转绿 + #2739 回归验证 + 第四波 deferred 清偿 + 全量快速套件复跑。
分支 `zcode/foundation-main-green-and-wave4-debt-202612` @ worktree `../exp-rs-foundation-main-green-and-wave4-debt-202612`。

## 阶段与轮次

| Phase / 轮 | 内容 | 退出判据 |
| --- | --- | --- |
| 0 | 基线审计 + CI 证据 + 清单落盘 + 首次 commit | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE 落盘并 commit |
| R1(A 包) | ① `tests/test_obia_integration.cpp` const→非 const 修复 + `rg 'GDALSetGeoTransform' tests` 全量扫描同类写法 + `scripts/ci/compile_changed_guard.sh` ② `tests/test_r22_infra_bundle_guard.sh` incremental 失败根因与修复 ③ `test_obia_integration` 目标编译通过 | gate 1 + gate 2 |
| R2–R3(B 包) | #2739 25 处逐一定查:已有用例的跑 `ctest -R <family> -j1`;缺用例的补 `test_<module>_wave5_<topic>.cpp`(TDD 先红后绿);修复有误的改正 | gate 3(25 行表 + wave5 100%) |
| R4–R8(C 包) | #2652 24 行 deferred 逐条处置(9 scope 条目按缺陷现场实修;15 followup 条目按 wontfix-needs-design / fixed 判定)+ W1b 悬挂定位(`--timeout 120` 复现 ≤15 分钟)+ #2646 4 条 P3 复核 | gate 4 + gate 5 |
| R9(D 包) | 全量快速套件按家族分块,`ctest -LE "SLOW|LONG_RUN|tier=platform" -j1`,单块 ≤40 min 累计 ≤3 h;首批失败 ≤20 条修复 | gate 6(FAST_SUITE 计数) |
| R10(E 包) | PR_BODY 三张处置表 + 剩余清单 + CHANGELOG + 存在性断言 + 不可判定词断言 | gate 8 |
| 5 | 收尾测试 + 文档 + 认证 | 全 gate 复跑绿 |
| 6 | 3 只读子代理交叉复核 → REVIEW_LOG.md | gate 7(P0/P1=0) |
| 7 | 复核发现修复 | P2/P3 fixed or justified |
| 8 | rebase origin/master + push + `gh pr create`(do not merge) | PR URL 报告 |

## 内循环协议(每轮)

① 取本轮条目 → ② 复现并记录命令 → ③ 写失败用例(缺用例的修复) → ④ 最小修复 → ⑤ `ctest -R <family> -j1`(QT_QPA_PLATFORM=offscreen) → ⑥ commit `fix(<module>): <issue#>/<文件> <一句话>` → ⑦ EVIDENCE.md 轮次表 + `git status --porcelain` 粘贴。

## 风险与预案

- 全量构建 12122 步 @ -j2:预计数小时;R1 起点只依赖 autogen + tests 目录,可先 `cmake --build .build/linux-dev --target test_obia_integration -j2` 短路验证编译修复,全量构建并行推进。
- moc signal 11:R1 首次构建在 `src/core/layout/qgslayoutitemgroup.h` 的 moc 步骤崩溃(非资源压力);处置 = 重试一次 → 复现则查 moc_predefs/编译器组合,记 EVIDENCE。
- ccache 跨 worktree 共享命中(AGENTS.md §1.2):兄弟 worktree 有近邻提交的构建产物,命中率高;构建日志以实际 ninja 步骤数为准。
- src/core、src/gui 只读:deferred 条目落在其中 → `deferred-qgis-vendored`。
- agent_copilot_dock_widget.* 写范围排除 → X-UI-03-F03 按"文件属 03/04/05 track"处置(状态取 allowed 集合内、理由注明移交)。
