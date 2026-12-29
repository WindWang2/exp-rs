# REVIEW_LOG — module-registry-completeness-202612

> Phase 6 的三份独立审查（3 只读子代理）记录于此。P0/P1 = 0 为收尾门槛。

## RV-1 · 基线审计独立复核（子代理 #1）— 已完成（2026-12-29）

审查对象：worktree（review 期间 HEAD 从 5c0cc72fdf 前进到 1097811278；代码面在 dec0e3d243..HEAD 间仅 check_domain_targets.py 1 行 + 测试/文档，基线等价）。

**结论：CONFIRMED with 1 discrepancy。P0 = 0，P1 = 0。**

逐项复算全部成立：未登记 108（双向 0 差异）、全部 OBJECT、35 个文件、108 行表的文件/类型/父库/所属模块列全对（父库列 97 项机械确认 + 11 项人工确认）；`modules.py check --no-text-links` exit 1 / library_targets=211 / 108 条问题逐项相同；七脚本静态 7/7 exit 0 且输出行逐字匹配；`module_registry` ctest exit 8 / 108 条；注册表 99 目标（`git diff 535b0b2ba dec0e3d243 -- cmake/modules.json` 恰 +21）；19 个增量提交；configure 期 OBJECT 豁免（165-168 正则）属实；phase8 门禁 0 注册命中；51 modules / 683 edges；§2.1 suitability 三项事实属实。

| 级别 | 编号 | 发现 | 处置 |
| --- | --- | --- | --- |
| P2 | F-1 | `include_root_policy` 私有头包含实为 **290**（+ unowned 25），4 处文档沿用 GOAL/#3015 的 285（未复测） | **已修**：BASELINE §4/§5(V-3)、EVIDENCE OOS-1、PR_BODY 表3 → 290（D-017） |
| P2 | F-2 | review 起点提交的 BASELINE §2 散文段漏计 agentbench / 误列 suitability（两错误总数恰好抵消） | 已由 track 自行订正（88e21e9d69，D-013）；RV-1 确认订正后与其逐模块计数一致 |

## RV-2 · 对抗审查（子代理 #2）— 已完成（2026-12-29）

审查点：(a) 错误层登记与 configure 期链接边校验；(b) `excluded_targets` 滥用；(c) 干净检出假失败；(d) 驱动吞失败；(e) CTest 注册。

**结论：P0 = 1（WP B 原方案），P1 = 1（D-012 路线），P2 = 1，P3 = 3。全部处置如下。**

| 级别 | 编号 | 发现 | 处置 |
| --- | --- | --- | --- |
| (a) **P0（已修）** | 登记全部 108 会使 configure FATAL：`sicnu_cli_{core,commands,io}` 经 `_sicnu_cli_configure_subtarget` 链接 10 个未声明模块（33 条未声明边 + 条件 qgis_gui）；其余 105 个的 268 条跨模块边全部已声明；"登记遮蔽"反向不成立（99→108 的入边为 0，校验覆盖单调扩大） | **已修**：主代理直读 `src/cli/CMakeLists.txt:140-178` 复核确认；WP B 修订为 105 登记 + cli 三兄弟 `excluded_targets`（D-016）；depends_on 修正（+10，≤L4 合法）记 V-5 移交模块图修复 track |
| (b) **P1（已裁决，D-016）** | D-012 将 3 个真实目标送 `excluded_targets`，理由属"工具限制"而非目标本性；建议"登记 + modules.py 构建树感知存在性检查"（在 Write scope 的 modules.py 条款内） | **已裁决维持排除（D-016）**：建议的修复使裸跑 `modules.py check`（无构建树）出现 3 条伪问题——为 3 行数据换共享基础设施行为面，净劣化；`_sicnu_operators` 先例同为"解析器不可见"类；excluded 条目不被门禁强制执行是注册表设计的既有性质（先例同）。PR_BODY 已以 P1-3 披露 |
| (d) **P2（已修）** | `check_module_includes --build <无 compile_commands 的目录>` 静默退化为弱静态分析 exit 0（fail-open，与 phase3-7 不对称；C-5 实验少计一行） | **已修**：驱动对该行预检 artifact，缺失 → `refused` 失败行（7f69ff2b7f）；failsim 复测 exit 1 且报错准确 |
| P3 | (a) | 错误层登记的"遮蔽"理论风险：仅当子目标登记进非真实归属模块且链接该模块目标时成立；parent's-module 规则下属语义约定 | 无需动作（已文档化） |
| P3 | (d) | SCC 仅报告不计入退出码（V-4 恒绿）；UnicodeDecodeError 未捕获（已在 464266b5fa 加固 utf-8/replace）；逐行超时和可超 ctest 300s（ctest 超时仍判 Failed） | SCC 项记入 README「常设门禁」节草稿（WP D）；其余无需动作 |
| P3 | (e) | CTest 注册与 include_root_policy 先例一致；TIMEOUT 300 vs 实测 59.4s ≈ 5×余量；引号/空格路径安全；Windows 预设同样安全 | 无需动作 |

干净检出核验（(c)）：13 行的 configure 期输入全部确认（build.ninja / feature-flags manifest / generated header / compile_commands——`CMAKE_EXPORT_COMPILE_COMMANDS: ON` 在 base 预设，全预设继承；全部 preset 含 win-dev）。无假失败路径。

## RV-3 · Standards/Spec 审查（子代理 #3）— 已完成（2026-12-29）

审查对象：HEAD `88e21e9d69`，diff = 11 文件 +800/−1（含 planning）。审查点：`.agents/AGENTS.md` 四准则、`cmake/SicnuModules.cmake` 既有校验语义、Completion gate 逐条核验。

**结论：P0 = 0，P1 = 0。**

| 级别 | 编号 | 发现 | 处置 |
| --- | --- | --- | --- |
| P2 | F-1 | 驱动的 `--json`/`--list` 无 GOAL 内消费方（§3.2 无投机参数） | **已豁免**：D-014 记录理由（README 节引用 + 本 track 证据提取自用） |
| P2 | F-2 | D-012 的预演断言未以 command+exit 行落 EVIDENCE | **已修**：EVIDENCE 新增「WP B 预演证据」节（B-P1…B-P5） |
| P3 | F-3 | `SicnuModules.cmake` 行号引用 165 → 实为 165-168 | **已修**：三处订正（D-015） |
| P3 | F-4 | `.gitignore` 不在 Write scope 枚举内但被修改 | 无需动作：D-002 已裁决（runbook 第 2 步 + append-only） |
| P3 | F-5 | `tests/CMakeLists.txt` 注释块超出"仅 add_test 行"字面 | 实质合规：TIMEOUT/LABELS/env 为 Autonomy default #1 强制 |
| P3 | F-6 | 驱动 140 行 vs 预告 ~130 行 | GOAL 无行数上限，容差内 |

**四准则核验：全 PASS**（Think Before Coding：13 条决策含 2 次 GOAL 前提实测修正；YAGNI：GATES 元数据与七脚本 argparse 逐一核对一致；Surgical：`src/**` 与 `.github` diff 为空、Write scope 尊重；Verifiable：全部声明有命令+退出码）。

**SicnuModules 语义核验：D-003 断言属实**（类型过滤 165-168 不含 OBJECT_LIBRARY）；登记 OBJECT 子目标不会触发 registered-target 校验的存在性/SOURCE_DIR/SICNU_MODULE/ALIAS 问题；**两个 WP B 语义提示**：(1) 登记后子目标 `LINK_LIBRARIES` 进入跨模块边校验——可能浮出未声明边（缓解预案已在 PLAN 风险表）；(2) `modules.py` 的 extra 检查证实 D-012（suitability 三兄弟必须走 excluded_targets）语义正确。Completion gate 状态表：3/4/9 DONE；1/6 BLOCKED（#3002）；其余 PARTIAL/NOT-EXECUTED（按计划阶段推进）。

## RV-4 · 主代理内联复核 WP B / WP D 的实际 diff（子代理名额已用尽，按 GOAL 内联完成；2026-12-29）

复核对象：`277ff64b31`（WP B）与 `72684c16ef`（WP D），基线 `8251370945`。方法 = 可机械验证的一律用命令验证（EVIDENCE D-1…D-11、R-12…R-17），不可机械验证的读源码核对。

**结论：P0 = 0，未处置的 P1 = 0。**

| 级别 | 发现 | 处置 |
| --- | --- | --- |
| (已修) P2 | PLAN 附录 B.2 的 `repo-layout` 草稿有两处与事实不符："Phase 2–7 文本可见的子目标都已登记"（cli 三兄弟文本可见却是排除）、"每次拆分都有专用脚本接入 `phase_gates`"（Phase 8 的脚本未接入，D-010） | 落地前改写：126 个已登记子目标 + 6 条带理由排除；Phase 2–7 接入 `phase_gates`，Phase 8 由 `check_phase8_processing_shell.py` 单独把关 |
| (范围外) P1 | `check_phase8_processing_shell.py` 在合并后主干上失败（期望 31/260，实为 30/259）；对 `origin/master` 干净导出复现，失败文本逐字相同，与本 PR 无关 | **不在 Write scope，不修**；EVIDENCE D-10 / OOS-8，PR_BODY 顶部披露，给出两个期望常量的修法与接入建议 |
| P3 | `sicnu_domain_assembly` 的目标文件被两个父库消费（`sicnu_plugins_framework` → plugins、`sicnu_geo_rs_shell` → app_shell）；交叉检查把它标了出来 | 维持 D-005：按源目录 `src/plugins/assembly` 归 plugins（Autonomy default #1）；它只链接 `Qt6::Core`，不产生跨模块边 |
| P3 | RV-2 的 P1（6 条 excluded 条目不被任何门禁强制执行） | 维持 D-016 裁决；PR_BODY 以 P1-3/P1-4 披露 |

逐项核验（全部通过）：105 个新增目标与 BASELINE §2 表逐行一致；除追加外注册表与主干完全相同；configure 925 条边全部已声明；`module_registry` 转绿；`module_<name>` 聚合目标以 OBJECT 库为依赖在 Ninja 图中可解析；模块映射与生成器输出逐字节一致；`repo-layout` 与 README 的数字声明与实测一致；`include_root_policy`、`build_module.py`、`scripts/dev` 单测在登记后不受影响；Write scope 之外只有 `.gitignore`（D-002），`.github` 与 `src` 的 diff 为 0 字节。

