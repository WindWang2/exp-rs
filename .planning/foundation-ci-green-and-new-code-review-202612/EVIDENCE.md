# EVIDENCE — foundation-ci-green-and-new-code-review-202612

规则：每条能力声明 → 本机命令 + 退出码；未执行的显式标 `not-executed`。线上 CI 日志只作失败线索（BASELINE §2），不作本 track 证据。

## Phase 0（2026-12-09）

| # | 命令 | exit | 结果摘要 |
| --- | --- | --- | --- |
| E0.1 | `git fetch origin --prune` | 1→0 | 首跑 TLS `unexpected eof`（瞬时），重试成功；`origin/master` = `2ce21996d416994d94479ea8ad93ab0e94719a1a`；`git log --oneline 2ce21996..origin/master` 空 |
| E0.2 | `gh auth status` | 0 | 登录 WindWang2（keyring）；Linux 无需 GOAL 中的 APPDATA 变通（DECISIONS D-001） |
| E0.3 | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | 4 个开放 PR：#2262/#2263/#2264/#2265（#2265 基线后新增） |
| E0.4 | `gh pr view 226{2,3,4,5} --json files --jq '.files[].path'` | 0 | 275 路径 → `/tmp/pr_files_all.txt`；与本 track Write scope 交集 4 文件（BASELINE §3） |
| E0.5 | `gh run view 47751493057 --json jobs` | 0 | Tier 1 failure / Tier 2 cancelled / Windows subset skipped（BASELINE §2 表） |
| E0.6 | `gh run view --job 146405105620 --log-failed` | 0 | 134887 行 → 失败用例 **#3656**（`Subprocess aborted`，断言全过后 `malloc(): unaligned fastbin chunk detected`）；`Test #5807` 无命中 → DECISIONS D-002 |
| E0.7 | 12-04/12-05 运行 job log-failed 抽取 | 0 | 12-05（e1808321）7 项失败（Task Center 家族多例 aborted）；12-04 job 日志无 FAILED 段（未取到清单） |
| E0.8 | `cmake --preset dev-default` | **1** | OpenCV not found（首跑失败） |
| E0.9 | `cmake --preset dev-default -DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` + `CMAKE_BUILD_PARALLEL_LEVEL=2` | **0** | "Generating done (41.1s)" / "Build files have been written to: …/build-dev"（Generator: Unix Makefiles, Debug）；新测试目标追加后（tests/CMakeLists.txt 变更）随构建闭包重跑一次并回填 R8 节 |
| E0.10 | `git check-ignore -v .planning/foundation-ci-green-and-new-code-review-202612/GOAL.md` | 0（-v 显示白名单行）/ 1（plain，未忽略） | runbook 第 2 步意图达成：GOAL.md 不被忽略 |
| E0.11 | 子代理 #1 只读审计（review/ 台账 + 上波五 track REVIEW_LOG + 新文件清单） | — | FINAL_REPORT.md 不存在（三前序 track 同结论）；复审范围 = 23 新文件 + conversation_checkpoint_store；justified 全表取回（BASELINE §4） |
| E0.12 | 资源监测 | — | 16 cores / 62 GB；构建期 load 4.9–9.3（< 24 上限）、RSS 37–52%（< 70% 上限）；`-j2` 全程未放宽 |

## 轮次表（内循环）

| 轮 | 任务 | 复现/审查记录 | 失败用例 | 修复 | 验证 (ctest -R <family> -j1) | commit | 通过? |
| --- | --- | --- | --- | --- | --- | --- | --- |
| R2 | 子代理 #2 对抗审查 23 新文件（全读） | REVIEW_LOG Review #1：2×P1 + 3×P2 + 8×P3 + 1 suspect + 6 justified 复核成立 | R2-01/R2-02 回归：test_results_panel_wave3_modal_refresh / test_dialog_wave3_pool_marshal；R2-03/R2-13 锁：test_output_catalog 新增 2 用例 | 6823700f1c（P1×2 + P2 部分 + P3×5 + suspect；R2-04/10 → deferred-2265；R2-03 双站点 + R2-08/11 justified） | 待构建闭包后统一跑 | 6823700f1c | 构建后 |
| R5/R6 | sleep 清偿 | 基线 128（`scan_sleep_assert.py --root .`）；池 = 全部非 PR 文件 | — | 21 文件、63 正向站点 → `waitUntil(谓词, 预算, 描述)`；负向 oracle（约 20 处，"窗口内无事发生"即 oracle）与 deadline 循环（3 处）保留并记录 | 复扫 `sleep_assert_sites=65`（≤68 达成；65 含 R1 排水提交再清的 2 处）；替换文件编译验证随闭包 | ca8ee4598b + 9ca6c7ce04 + a95c62737b | 数值达成；编译待验 |
| R7 | 台账真相 | ADR `uniq -d` 空（唯一）；CHANGELOG 命中 0 → 补齐 | — | CHANGELOG 补 2 节 + 3 节标 PR 号 + sweep 节（命中 7 ≥ 3）；adr/README 补 196 行完整索引 + review/r6 链接（4 链接 test -e OK） | `ls docs/adr \| awk -F- '{print $1}' \| sort \| uniq -d` = 空；`grep -cE '2253\|…\|2261' CHANGELOG.md` = 7 | 8a8a5d6b53 | ✓ |
| R1 | #3656 CI 转绿 | CI 证据（BASELINE §2）+ 机制互证（D-006）；修复 = terminal 观测后 `waitUntilIdleForTests()` 排水 + 起始等待条件化（a95c62737b，6 用例统一） | 无新增失败用例可写（修复前二进制未曾在本机构建——排水修复先于闭包完成，无法跑修复前 20 次对照；判定不依赖复现率，见 D-006） | a95c62737b + a95c 同族修正 9ca6c7ce04/760435f5b0/8c2d9e98d5 | `ctest -R "Classification Task Center" -j1 --repeat until-fail:20` → 100% / exit 0（6 用例 × 20 轮，32.5s）；`ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20` → exit 0（gate 1 字面命令，283s；此前一次失败系 `workflow_crash_helper` 未构建，补建后全绿） | a95c62737b | ✓ |
| R8 | tier=platform + 复核 + 验证批次 | 子代理 #3 Standards 审查（REVIEW_LOG Review #3，11 发现全处置，3491a0841b） | 构建期发现并修复 4 处测试转换编译/逻辑错误（括号 ×11、plain-bool .load ×3、completed 声明、TTL 谓词驱动）| 9ca6c7ce04/760435f5b0/8c2d9e98d5 等见 git log | **V1** crash_recovery repeat20 exit 0；**V2** wave3 3/3；**V3** output_catalog+mcp_resources+results_panel 29/29；**V4** 20 个 R5 转换族 86/86（TTL 修复后补跑 4/4）；**V5 gate 2** `ctest -L tier=platform -j1 --timeout 600` → **100% (5/5) exit 0**（Windows 子集被跳过仅因 Tier 1 失败的证明） | 3491a0841b 等 | ✓ |

### 构建期环境事实

- gcc-16 (cachyos) Debug 全量调试信息下多次瞬时 `internal compiler error: Segmentation fault`（dwarf2out）与 `ld signal 11`——同轮重跑即恢复（对象缓存命中），非代码缺陷；`-j2` 全程未放宽，RSS 峰值 52%。
- 首次构建 exit 2（ICE×69+ld×1），第二次重跑 exit 0；验证批次构建经 7 轮迭代收敛（每轮修 1-2 处转换错误 + 工具链瞬态）。

## OUT_OF_SCOPE

（范围外发现记录于此；P0 级另标 PR_BODY 顶部。）

- **R2-03 余部（P2）**：`src/agent/spatial_tools/governance_tools.cpp:1066`、`src/cli/outputs_commands.cpp:370` 的同款 `toStdString → fs::path` ACP 问题与显示侧 `:299` — 文件不在本文 Write scope（results_panel 部分已修 + export seam 已在源头修复，这两个调用点受益于 export 内部转换，仅 CLI 直接构 path 处待后续 track）。
- **mcp_resources.cpp 隐式窄转换（Review #3 §6-4，P3）**：:297/:356 本次新增代码以 `fs::...(found->path)` 隐式 string→path — 与 R2-03 同类 ACP 病；与该文件既有风格一致非回归，随 governance_tools/outputs_commands 留后续 track 统一走 `portable::pathFromUtf8`。
- **vendored QgsTask 未 start 即 cancel 的双 `mNotStartedMutex.release()`（R1 排查中发现的独立缺陷，src/core/qgstaskmanager.cpp:52-63/97-101）**：`cancel()` 对 Queued 任务 `terminated(); release()` 后 `~QgsTask` 再次 release —— QMutex 二次释放 UB；Linux futex 实现下写 0 无害，属 src/core（只读）→ 留后续 track。
- **R5 保留站点**：负向 oracle（约 20 处，`// bounded window: the survival/absence check below IS the oracle` 家族 + selection_context/layout_designer 的明示 #1751 决定）与 3 处 deadline 循环 + mid-loop oracle（test_workflow_cache_e2e 849/1285/1372）不转换——转换会弱化"窗口内无事发生"的 oracle 或重构风险大于收益。
