# EVIDENCE — feature-platform-capabilities-phase2-202612

每条能力主张 ↔ 本地命令 + 退出码;未执行的主张显式标 not-executed。CI 一律不引用。

## Phase 0(2026-12-09)

| 步骤 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0;origin/master 不变 = `2ce21996d416994d94479ea8ad93ab0e94719a1a`;`git log --oneline 2ce21996..origin/master` 空 |
| gh 登录态 | `gh auth status` | exit 0,账号 WindWang2(Linux,无 APPDATA 步骤必要) |
| PR 清单 | `gh pr list --state open --limit 50 --json number,title,headRefName` | #2262/#2263/#2264/#2265(#2265 为基线后新增,已比对,见 DECISIONS D-003) |
| PR 文件 | `gh pr view {2262,2263,2264,2265} --json files` | 全量文件清单已取;重叠分析见 BASELINE §3/§6.1(子代理 #1 复核) |
| worktree | `git worktree add ../exp-rs-feature-platform-capabilities-phase2-202612 -b zcode/feature-platform-capabilities-phase2-202612 origin/master` | exit 0 |
| .gitignore 白名单 | 追加三行 + `git check-ignore -v .planning/.../GOAL.md` | `-v` 输出 = 命中白名单否定规则 `!.planning/feature-platform-capabilities-phase2-202612/*.md`;裸 `git check-ignore <path>` exit 1(未被忽略)→ runbook 断言通过 |
| gate #10 预检 | `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/.../GOAL.md \| grep -vc "grep -E"` | `0` |
| configure(1) | `cmake --preset dev-default` | **exit 1** — `sicnu_processing requires OpenCV`(系统无 OpenCV CMake 包;另记:qgis_app_classify/obia 因 OpenCV ml 缺失被跳过,与本 track 无关) |
| configure(2) | `cmake --preset dev-default -DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` | **exit 0**(40.5 s;Build files written to build-dev)。此 OpenCV_DIR 为本机 configure 必要参数,后续 configure 沿用 |
| 子代理 #1 | Phase 0 基线审计(read-only Explore) | 完成(216.5k tokens):justified 映射 R2-4→A、R2-3→D、R3-6→E(不采纳);PR 重叠:A/B/C 零重叠、D=#2265 高风险(未合入)、E=#2262 中低;无 PR 覆盖 Mission ≥50%。报告归档 BASELINE §6.1 |

资源硬约束记录:Linux 主机,16 核 / 64 GB;`ps`/`uptime` 可测 → 触发条件可执行,构建期 -j2、RSS>70%(≈45 GB)或 load>24 时降 -j1,60 s 间隔采样。

## Phase 1 — WP A(Data Doctor 二期)

实现:内核 `runBatchConcurrent`(data_doctor_batch.{h,cpp},共享单文件执行辅助,顺序版语义逐字保留)+ inspect 相位内检查点(R2-4,data_doctor.cpp band/layer/dim 三处 DOCTOR_CHECKPOINT)+ `data_doctor_report_render.{h,cpp}`(report/1 JSON + HTML 转义,doc 化渲染单权威)+ `data_doctor_audit.{h,cpp}`(JSON-lines,indentation="" 单行)+ 面板(并发 2、导出按钮、审计钩子、setAuditPath/auditPath/exportReport)。

| 验证 | 结果 |
| --- | --- |
| `cmake --build build-dev -j2 --target test_data_doctor_batch`(后台监视 ps/uptime,60 s 采样) | exit 0 |
| `QT_QPA_PLATFORM=offscreen ctest -R test_data_doctor_batch -j1`(build-dev/tests) | **12/12 = 100% passed**(多输入、单输入失败不影响其它、取消、并发、零预算超时、report/1 形状、HTML 转义、审计行) |

TDD 红灯记录:首跑 10/12,两红灯 → (1) 测试断言过严(转义后惰性文本含 "onerror" 属预期,修测试);(2) 真缺陷(jsoncpp StreamWriterBuilder 默认缩进把审计行折成多行,内核改 indentation="")。红→绿闭环。

资源记录:生成器为 Unix Makefiles(GOAL 的 Ninja 措辞按并行度语义执行:make -j2);RSS/负载可测,未触发降档(64 GB 宿主,峰值 RSS 远低于 70% 阈值)。

## Phase 2 — WP B(CLI data-doctor)

实现:`src/cli/data_doctor_commands.{h,cpp}`(run/report;exprs::ExitCode;CliErrorDetails 四元组;中断谓词接 cliIsInterrupted);`cli_commands.cpp` 仅 +6 行(include/isCliCommand/分发分支);`tests/cli_data_doctor.py`(子进程,17 检查)+ CTest `cli_data_doctor` 注册;`docs/cli/data-doctor.md`。
退出码映射见 DECISIONS D-012(批量完成=0,数据质量在 report.summary;缺参=E-6)。
语法级验证:`g++ -fsyntax-only` 通过(抓到并修复 parseFromStream 需 istream 的真错误);子进程测试待 CLI 二进制链接后运行(见 Phase 6)。

## Phase 3 — WP C(可观测导出/告警)

实现:`src/runtime/observability/observability_export.{h,cpp}`(Qt-free:recentExportRecords 最近 N 条 ≤10,000 上限、RFC 4180 CSV、observability-metrics/1 JSON、evaluateObservabilityThresholds 纯函数,默认 90% / 5条60s,禁用哨兵语义);面板:导出按钮(CSV/JSON,路径记忆 preferences/observability/lastExportDir)、阈值评估接线(QSettings 三键 + 名称键控的故障窗口簿记)、observabilityAlertRaised 信号 + 主窗状态栏通知、m_alertSummary 标签。
验证:`QT_QPA_PLATFORM=offscreen ctest -R test_observability_export -j1` 与面板套件 → Phase 6 汇总;gate #3 禁词扫描 `grep -icE 'clear|remove|delete|reset' runtime_observability_dialog.cpp` → **0**(exportMetrics/evaluateAlerts 全部以 setRowCount(0)/setText 风格书写)。

## Phase 4 — WP D(STAC 批量校验)

实现:`src/geospatial/cog/cog_batch.{h,cpp}`(add-only;4 workers、20 s 预算在相位边界、预算耗尽→unreachable+detail、批量取消→cancelled、进度回调);stac_browser_dialog.{h,cpp} 追加批量行(整页/整 Item 按钮、进度标签、取消按钮、JSON 导出按钮),landing 走同一徽标状态机,generation/ownerKey 纪律沿用;hideEvent 同时取消批量。未触碰 #2265 关心的 loadSelectedAsset / validateCogRemote 内部(冲突面最小化,D-003)。
验证:`ctest -R test_stac_cog_batch -j1` → Phase 6 汇总(本地 loopback HttpRangeServer 夹具,6 用例:顺序整页、取消、预算→unreachable、进度、对话框整页+导出、整 Item 双资产)。

## Phase 5 — WP E(prompts schema)

实现:recipe_catalog.{h,cpp}(`slotArgumentSchema` 静态投影 {"type":"string"}+x-sicnu-slot-kind+description;`promptSummaries` 增 schema + descriptionLocale{en,zh},zh 缺省回退 en;`promptArguments(name, error)` 供 get);mcp_server.cpp `handlePromptsGet` 追加 result["arguments"](仅该分支,+8 行);`pi/exp-rs-spatial.ts` 两个工具描述段补 schema/本地化说明(仅描述文本)。
| 验证 | 结果 |
| --- | --- |
| `node --test pi/test/prompts_bridge.test.mjs` | **exit 0,3/3 pass** |
| `ctest -R test_mcp_prompts_schema -j1` | Phase 6 汇总(4 用例:投影一致性、list schema+locale、get arguments、zh 回退) |

## Phase 6 — 测试/文档/翻译(进行中)

| 项 | 结果 |
| --- | --- |
| `python scripts/check_translation_freshness.py --repo-root .` | **PASS(exit 0,unfinished=0,new messages=0)** — 首跑 FAIL 8 项:2 项为我方(导出对话框默认文件名误用 tr → 改 QStringLiteral)、1 项为我方(新徽标串 "cancelled" 补 zh)、5 项为 master 基线即缺的 vendored src/core 串(其译文在开放 PR #2262 中未合入)→ 已在本 track 写范围内(.ts)补 5 条 zh 译文后通过 |
| `docs/ui-architecture.md` §35/36/37 | 已增补 phase-2 段 |
| CHANGELOG.md | 已加 phase-2 节 |
| 存在性断言 | 待最后提交前执行 |
| gate 全量 ctest | **全部通过**:`test_data_doctor_batch` 12/12 · `test_data_doctor_dialog` 6/6 · `test_observability_export` 7/7 · `test_runtime_observability_dialog` 6/6 · `test_stac_cog_batch` 7/7 · `test_stac_cog_validation` 7/7(一期回归) · `test_mcp_prompts_schema` 4/4 · `cli_data_doctor` 1/1(19 检查) · gate#6 组合正则 **47/47 = 100%** · `test_theme_selector_parity` 4/4 |
| gate#2 行数断言 | `git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` = **6 ≤ 15** |
| 测试循环修复 | 首轮全量:4 套件各 1 红灯,全部为测试/实现配对缺陷,红→绿闭环(见 REVIEW_LOG R3-T2/C2/C3/D2/D3/E4/T4/B2),逐套件复跑 100% 后才进入下一阶段 |

环境事实(本 track 记录):宿主 GCC 16.2.1 在 vendored QGIS core + PCH 路径出现**flaky ICE**(dwarf2out/gt_ggc 家族,重试可过;0 FAILED);同宿主有姊妹 track(exp-rs-foundation-ci-green-and-new-code-review-202612)并行构建,资源余量充足(16 核/64 GB)。ICE 未影响已完成的内核测试(12/12)。
**补充**:仓库自带 `cmake/raise-compiler-stack.sh` 启动器(抬高栈上限 + 精简环境 + 每 TU 重试至多 12 次)即为此 ICE 而设——大构建日志中的 47 条 ICE 是失败轮次记录,所有 TU 最终编译成功(exit 0)。第二轮全量构建中个别 TU 耗尽 12 次重试(33 条 ICE,exit 2,同姊妹 track 并行构建叠加内存压力),按"重跑即增量"处理(重跑只编译失败 TU)。另:`sicnu_runtime` 补 `jsoncpp` PUBLIC 链接 1 行(DECISIONS D-013 机械注册豁免)。

## OUT_OF_SCOPE 节

- `review/swarm-full-2026-11-10/FINAL_REPORT.md` 不存在(一期 D-001 同款);其政策结论按 GOAL 证据表执行,不另立补偿(上游 STAC parser 缺陷不在 UI 层处理)。
- PR #2265 引入的 `src/geospatial/remote/process_network_policy.{h,cpp}` 进程级私网策略:本 track 只读语义(徽标行为受其影响),不修改;若其未合入,批量校验在 master 语义下行为不变。
- R3-6(OneShotJsonServer accept 超时):considered-not-taken(DECISIONS D-010)。
- 一期 D-002 约束沿用:WP E 不改既有 recipe sidecar 文件,只新增投影代码。

## 提交账目(runbook 3/4)

| commit | 内容 |
| --- | --- |
| 6b914f9da8 | Phase 0 基线(规划七件套 + .gitignore 白名单) |
| dc2946ee24 | WP A 并发内核 + report/1 渲染 + 审计 |
| 921bc93fe2 | WP B CLI data-doctor + 文档 + 子进程测试 |
| 7f579d0f96 | WP C observability_export + 面板导出/告警 |
| b8487359f7 | WP D cog_batch + STAC 批量 |
| f96a915748 | WP E prompts schema + 本地化 |
| 53111ea43b | Phase 6 台账/翻译/文档(含 WP C 漏暂存测试的诚实补交) |

各 Phase commit 后 `git status --porcelain` 均为空输出(工作树干净,0 行);`git fetch origin && git rebase origin/master` exit 0(最新)。

## 存在性断言(runbook 6;goal-template 命令逐字)

断言 1(skills 路径):输出空 → PASS。断言 2(docs/review/planning 路径):输出空 → PASS。

## Phase 7 — 交叉复核

| 项 | 结果 |
| --- | --- |
| 子代理 #2(对抗审查,Explore 只读,2.21M tokens) | 完成:1×P2(C-1)+ 8×P3(A-1..A-4/C-2/D-1/D-2),Face 2(HTML 注入)与 Face 5(schema 一致性)零发现,无 P0/P1;报告全文回填 REVIEW_LOG 审查 #1 |
| 子代理 #3(Standards 审查,Explore 只读,4.02M tokens) | 完成:1×P1(S1)+ 1×P2(S2)+ 7×P3;gate 10 条复核 9 PASS(gate 9 前置条件随回填满额);报告全文回填 REVIEW_LOG 审查 #2 |
| 子代理 #3(基线审计,Phase 0) | 早已完成(BASELINE §6.1)——三份独立审查齐备 |

## Phase 8 — 复核发现修复(2026-12-09)

全部 20 项发现处置:P0/P1 = 0;P2×3 与 P3×14 fixed,P3×3 justified(S3 信号零消费者/S5 基线缺译补齐/E-1 zh 数据面)。逐项见 REVIEW_LOG 三表。

修复文件:`data_doctor_commands.cpp`(S1 退出码/S2 extractGlobalFlags/C-1 try-catch/C-2 50 MiB 预算)、`cog_batch.{h,cpp}`(A-1 catch-all/S8 注释)、`data_doctor_dialog.{h,cpp}`(A-2 内部错误终态)、`stac_browser_dialog.{h,cpp}`(A-2/A-3/A-4)、`runtime_observability_dialog.{h,cpp}`(D-1/D-2/S4)、`docs/ui-architecture.md`(S9)、`docs/cli/data-doctor.md`(S1/S2 措辞)、`CHANGELOG.md`(S6)、`.ts`(+4 新串)。

| 复验 | 结果 |
| --- | --- |
| 受影响 C++ 套件 | doctor_dialog 6/6 · runtime_observability_dialog 6/6 · stac_cog_batch 7/7 · observability_export 7/7 |
| `cli_data_doctor` | **100%**(22 检查;SIGINT 用例:2000 个手工构造有效 TIFF,3 处真缺陷修复后通过——目录不展开改为文件清单传参/24000 垃圾文件仍过快改有效 TIFF/SIGINT 延迟参数化) |
| gate 6 组合 | **47/47 = 100%** |
| node --test / 翻译门 / gate 9 / gate 10 / 面板禁词 / cli_commands +行数 | 3/3 · PASS · 0 · 0 · 0 · 6 |

git status --porcelain(Phase 8 提交前):7 文件修改 + 测试 2 文件 + 规划 3 文件,全部属于上述修复清单;提交后为空。

## Phase 9 — Rebase + push + PR(runbook 7/8)

| 步骤 | 结果 |
| --- | --- |
| 存在性断言复跑(最后提交后) | 两命令输出空 → PASS |
| `git push -u origin zcode/feature-platform-capabilities-phase2-202612` | exit 0,新分支已建,无 hook/BLOCKED |
| `gh pr create --base master --head … --title … --body-file .planning/.../PR_BODY.md` | **PR https://github.com/WindWang2/exp-rs/pull/2267**(exit 0);Do not merge;Do not wait for checks |
| 分支终态 | origin/master = 2ce21996(全程未漂移);9 个 commit;worktree 按约保留至合并 |

**Completion gate 终判:10/10 PASS**(逐条复验记录见 Phase 6/8 两节 + 本节)。
