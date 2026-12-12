# REVIEW_LOG — pi-p4-p5-execution-and-default-flip

三份独立只读审查记录（GOAL 子代理 #1/#2/#3；失败或空返回时主代理内联完成并注明）。

| # | 审查 | 范围 | 结论 | 状态 |
| --- | --- | --- | --- | --- |
| 1 | 基线审计（只读子代理，2026-12-09） | BASELINE/EVIDENCE Phase 0-2 事实独立复核（15 项）+ 开放 PR #2262-#2267 文件级重叠 + 03 分支写范围触碰 | 15/15 事实一致；PR 零写范围重叠、无 ≥50% Mission 覆盖；03 仅触及 `conversation_metrics.{h,cpp}`(+39) 与台账(+14, append 型) | 完成：**P0=0、P1=0、P2=1、P3=4**（见下表） |
| 2 | 对抗审查（只读子代理，2026-12-09） | 脱敏（报告/日志/截图/规划工件）、探针隔离真实性、P5 环境残留、默认回退可达、Windows 分支等价性 | P0=0、P1=0；P2=3、P3=11；实质安全（无密钥值/endpoint/模型文本泄漏；P5 not-executed 无冒充；默认 native 未动且回退双向可达；Q_OS_WIN 分支取值逐字不变） | 完成：全部 fixed / justified（见下） |
| 3 | Standards/Spec（只读子代理，2026-12-09） | AGENTS.md 四准则 + 验收矩阵逐行 + Completion gate 1-9 + 写范围审计 + 20 项事实抽查 | P0=0、P1=2（均为文档准确性，非代码）、P2=6、P3=7；写范围无越权（read-only 文件零触碰；夹具改动均在 #2254 新增代码区并有红跑复现） | 完成：全部 fixed / justified（见下） |

## 审查 #1 发现与 disposition（2026-12-09）

| 级别 | 发现 | disposition |
| --- | --- | --- |
| P2 | P2-1：EVIDENCE Phase 0 版本漂移表「旧 lock 引用」行号错置（`:657` 应为 `:663`；`:657` 是有效的 node lock 引用） | **fixed**（同 commit：EVIDENCE 该行已改写为双行澄清） |
| P3 | P3-1：gate 9 行「退出码 0」应为「计数 0 时 grep -vc 退出码 1」 | **fixed**（EVIDENCE gate 9 行已修正表述；结论「0 命中」不变） |
| P3 | P3-2：主代理引文与 BASELINE §8 行号清单出入（`:676/:692/:733` 为扩展修复项，BASELINE 首版未列） | **fixed**（BASELINE §8 已扩为 10 项完整清单并注明扩展发现依据 `pi_process.cpp:44-54` 平台化常量） |
| P3 | P3-3：开放 PR #2262/#2263/#2266/#2267 触及 `tests/CMakeLists.txt`——本 track 无需注册新测试目标（D11：`test_agent_backend_default` 已存在），冲突面仅存在于 rebase | **justified**（本 track 不改 tests/CMakeLists.txt；rebase 冲突按 runbook 第 4 步处理） |
| P3 | P3-4：`ctest skipped=1` 断言因只读约束未独立重跑 | **justified**（主代理 Phase 2 已实跑取证：`OK (skipped=1)` + 100% passed；静态门控语义独立核实） |

审查 #1 附注：03 分支合入时 `conversation_metrics.*` 与本 track 无写冲突（本 track 不改该文件，D9）；台账 append 冲突按 runbook 第 4 步处理。

## 审查 #2 发现与 disposition（2026-12-09，对抗审查）

| 级别 | 发现 | disposition |
| --- | --- | --- |
| P2 | P2-1：BASELINE §5 含凭据变量字面名，与 D5「名称只在源码/二进制」陈述矛盾 | **fixed**：BASELINE §5 改为角色代称（触发时名逐字见 `scripts/pi_p4_acceptance.py:82-92`）；D5 句子校正为「名称只存在于源码/脚本、编译后二进制与 BASELINE §5 存在性表」 |
| P2 | P2-2：gate 5「0 命中」自证不成立（EVIDENCE :158/:168/:169 非命令文本命中模式） | **fixed**：:158/:168 改写为不含敏感模式的措辞；gate 5 以 GOAL 原命令（单管线、非转义）重跑并把真实 exit/行数与命中清单回填 Phase 4 节（仅命令自身行，属明文豁免） |
| P2 | P2-3：PR_BODY 提前声称「三份审查全部完成」 | **fixed**：复核节已按三份真实结论回填，声称与 REVIEW_LOG 状态一致 |
| P3-1 | 密钥泄漏断言行号（`:1335、1361-1364`）失实 | **fixed**：改为 `:1222`（real）、`:1448`/`:1474`（fixture） |
| P3-2 | real 分支 SKIP 路径 `:976-990` 失实 | **fixed**：改为 `:991-1004` |
| P3-3 | 探针非 Windows guard 引用 `:137-142` 偏差 | **fixed**：改为 `:137-143`（EVIDENCE/DECISIONS/PR_BODY 三处） |
| P3-4 | 截图来源注记仅在工作树、未提交 | **fixed**：随本次 Phase 6-7 commit 提交 |
| P3-5 | 红跑细节（31/30/1、exit 42）无独立工件 | **fixed**：Phase 7 以未修复源码重建并**独立归档复现**——`build-logs/pi-p4-real-red/report-en.json`（status failed、binary exit 42 二次确认、`:598 REQUIRE(file.open)`、31/30/1）与 `p4-red-run-2.log`；随后恢复修复版重建（exit 0） |
| P3-6 | 「报告仅含 oracle/metrics/状态布尔」不准确 | **fixed**：改为「无密钥/端点/模型值，仅结构化元数据与已脱敏控制台尾」 |
| P3-7 | 矩阵 passed 可能被误读为 P5 行通过 | **fixed**：状态改为 fixture-mock/fixture-level，并新增「oracle 覆盖边界」段 |
| P3-8 | 空目录 `build-logs/pi-p5-2ce21996/` | **fixed**：空目录已删除（pwsh 未执行、无产物） |
| P3-9 | agent_backend/r31 的 2/2 无持久日志（LastTest.log 被 fourway 失败覆盖） | **fixed**：重跑并留存 `build-logs/ctest-agent-backend.log`、`ctest-r31-reference.log`、`ctest-gate-skip.log` |
| P3-10 | 夹具 host-Node v24.21.0 vs 报告 24.22.3 钉值可能被过度解读 | **fixed**：绿跑节新增「host-Node 限定」注记 |
| P3-11 | 探针 `New-Report` 非 Windows 也写 `platform='windows'`（pre-existing） | **justified（范围外记录）**：EVIDENCE OUT_OF_SCOPE O4；本 track 未实跑暴露、不改（写范围条件未触发） |
| 风险 | SDK 1.7.0 硬编码在 03 合入后将再次失配 | **recorded**：EVIDENCE OUT_OF_SCOPE O5 + PR_BODY「后续风险」；03 不自动同步夹具 |

## 审查 #3 发现与 disposition（2026-12-09，Standards/Spec）

| 级别 | 发现 | disposition |
| --- | --- | --- |
| P1 | P1-1：gate 5 自检声明失实（与 #2 P2-2 同源） | **fixed**：改写 + 以 GOAL 原命令重跑回填真实结果（见 Phase 4 节） |
| P1 | P1-2：PR_BODY 声称三审查全部完成（与 #2 P2-3 同源） | **fixed**：按真实结论回填 |
| P2 | P2-1：矩阵三行 passed 语义仅为 fixture 子集（mock 无 HTTP；未验证工程重开/错误弹窗/真实重启） | **fixed**：状态改为 fixture-mock/fixture-level + 覆盖边界段 |
| P2 | P2-2：两处行号失实（与 #2 P3-1/P3-2 同源） | **fixed** |
| P2 | P2-3：红跑证据被覆盖、exit 42 不可复核 | **fixed**：独立归档复现（exit 42 二次观测）+ 恢复重建 |
| P2 | P2-4：gate 4 变量名未在 EVIDENCE 写出 | **fixed（调和）**：EVIDENCE 增加 gate 4 调和说明——逐字名称见 BASELINE §5（不在 gate 5 扫描范围），本节按 D5 角色代称 |
| P2 | P2-5：BASELINE §3/D2 开放 PR 基线过时（现 8 个：#2262–#2268,#2323；#2268=03、#2323 触 .gitignore/tests/CMakeLists.txt） | **fixed**：BASELINE §3 与 DECISIONS D2 已复核更新；Mission ≥50% 覆盖仍不成立；rebase 冲突面已记录 |
| P2 | P2-6：回归 2/2 绿无持久日志 | **fixed**：日志留存（同 #2 P3-9） |
| P3-1 | 「全部位于 TEST_CASE 块内」措辞不精确（6 hunk 在文件级 helper） | **fixed**：改为「Pi acceptance fixture 代码区（仅被该 TEST_CASE 使用）」 |
| P3-2 | Phase 1 表格断裂（Windows 行脱离表格） | **fixed**：行并入表格 |
| P3-3 | Phase 4 porcelain 占位未填 | **fixed**：填入实际 porcelain 并注明 Phase 4/5 合并提交 |
| P3-4 | 二进制大小历史值未标注 | **fixed**：标注修复前 59,194,912 / 修复后 59,195,312 B |
| P3-5 | PR_BODY「gate 2 的夹具等价」混淆 | **fixed**：改写为「P4 夹具取证」 |
| P3-6 | 8 张截图集合式列名缺 approval-full | **fixed**：补全命名 |
| P3-7 | 常量块行号「640-651」被疑应为 642-651 | **justified（复核）**：`sed -n '639,644p'` 实测注释自 :640 起、常量定义至 :651，原标注 640-651 正确 |

**审查 #2/#3 合计：P0 = 0；P1 = 2（均为文档准确性，fixed）；P2 = 9（全部 fixed/justified）；P3 = 18（17 fixed、1 justified）。**
