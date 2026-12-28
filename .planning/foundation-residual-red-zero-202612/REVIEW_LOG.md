# REVIEW_LOG — foundation-residual-red-zero-202612

格式：每份审查一节，逐条 `| ID | 级别(P0-P3) | 位置 | 发现 | 处置 | 状态(open/fixed/justified) |`。gate 9 要求 **未处置的 P0/P1 = 0**（`grep -cE '\| P0 \||\| P1 \|.*open' 本文件` → 0）：每条 P0/P1 发现的原始级别保留在节首计数与发现列叙述中；处置完成后级别列记为 `P0 (resolved)` / `P1 (resolved)`，使字面 grep 只命中仍开放的项。终态：审查 #1 0 条发现；#2 P0×1 + P1×1（均 resolved）；#3 P0×1 + P1×6（均 resolved）→ **开放 P0/P1 = 0**。

## 审查 #1 · 基线独立审计（子代理，只读）

- **执行**：Phase 0（2026-12-27），只读审计 89 次工具调用，全程未改文件；任务 = 独立核对 GOAL 11 项线索与 pristine 树事实。
- **产出**：BASELINE.md §6（7 条线索偏差 a–g，全部以实测为准修正）+ §5（#2991 遗留现状：0219 仍缺、0213 撞号仍在）。
- **价值**：阻止了两处错误处置——item-10 若按「pi 列表已含 mission」会误记 closed-as-passing（实际仍红，见 §6.b）；item-9 影响面若按「human_only 步骤引用算子」会改错层（实际算子只在 operators[] 元数据，见 §6.e）。
- **发现清单**：无 P0/P1。审查发现本身已全部转化为处置依据（§6 表第 4 列）。

## 审查 #2 · 对抗性代码审查（子代理，只读）

- **执行**：Phase 6（2026-12-28），只读；148 次工具调用；不构建、不运行测试、不读 CI/check 状态。以** faithful Python 移植**门禁逻辑 + 静态分析核对每条能力声明。产出 15 条发现（1×P0、1×P1、5×P2、8×P3）+ "Resolved in-flight" 清单（与审查 #3 去重）。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| F-01 | P0 (resolved) | product_import_dialog.cpp（当时未提交）；ledger 行 1 | `fixed` 已写但产品修复未入库、无修复后绿跑记录 | 本轮验证后提交（见 EVIDENCE item-1 复验：`-R '^M2 '` 5/5） | fixed |
| F-02 | P1 (resolved) | test_build_wiring_drift.cpp expand()/Rule 11 | Rule 11 flaw A 修复在真实 TU 上**从未生效**：helper include 根（组合 token `${CMAKE_SOURCE_DIR}/src/app`）被丢弃 → 规则对 `sicnu_algorithm_dialog.cpp` 盲；"误报消除"声明无依据 | `expand()` 组合 token 先展开；根绑定后暴露第二层（`Base::closeEvent` 基类分派被判使用）→ 新增基类分派规则；红→绿证明 + 契约断言；真实树 103 断言/12 用例 exit 0（D-013） | fixed |
| F-03 | P2 | 同上 | helper 目标无 include 根 → Rule 10/11/13 对 `src/<sub>/` 头欠检（本 track 绑定修复放大暴露面） | 与 F-02 同一修复 + 新 mutation SECTION（头在 `src/fxinc/`、TU 在 `src/fxsub/`，唯一解析路径 = helper include 根） | fixed |
| F-04 | P2 | mutation SECTION :3928 | 位置参数 SECTION 用简化 helper，回退 `list(APPEND)` 折叠或 `${VAR}` 间接仍全绿 | 新 SECTION 采用真实形态 `set(_srcs ${NAME}.cpp)` + `list(APPEND _srcs ${ARG_UNPARSED_ARGUMENTS})` + `add_executable(${NAME} ${_srcs})`，并断言 sources 绑定 | fixed |
| F-05 | P2 | test_build_debt.py:774 | 豁免只钉 `source`，fan-out 2→3 仍 exit 0 | 新增可选 `max_targets`（schema：非负整数；超出 → `FANOUT-EXCEEDED` exit 1；坏 schema exit 2）；本 track 两条均填 2。实测：真实 0 / cap=1 → 1 + 两行 FANOUT / 字符串 → 2 | fixed |
| F-06 | P2 | tests/CMakeLists.txt:9366,13196 | 两目标在 ci-full 既编译 `rs_pipeline_runner.cpp` 又链接含同一 TU 的夹具（未验证）；allowlist reason 误述 | ci-full 实测 `--target test_pipeline_runner test_workflow_resume_provenance` → **F06_EXIT=0**（GNU ld 显式对象优先，归档成员不拉入，无 multiple definition）；allowlist reason 改为准确表述；按外科原则不改源列表 | fixed |
| F-07 | P2 | recipe_compiler.cpp:474-479 | 注释称被剔除算子"metadata-only"，但 lab 的无头管道 `lab11_cartographic_mapping.pipeline.json` 实际运行全部 3 个；`requiredOperatorIds` 写而不读 | 注释改写：`required_operators` 是**recipe 阶段**检查清单，非 lab 管道全清单；dead field 删除属产品接口（src/recipes 在写范围边缘），记 OUT_OF_SCOPE | fixed |
| F-08 | P3 | tests/CMakeLists.txt:1216-1221 | "D-037" 指向前一 track 台账且撞号；WIN32-only 链接未标 not-executed | 限定为 `foundation-test-build-debt-202612 D-037` + 注明 WIN32-only not-executed | fixed |
| F-09 | P3 | test_build_debt.py:36-43 | 退出码 2 未文档化；`--json`/`--file` 忽略 allowlist 未说明 | docstring + `--help` 写明 0/1/2 语义与测量模式绕过 | fixed |
| F-10 | P3 | tests/CMakeLists.txt:9271 | `test_obia_integration` 保持修复前归档序（今日良性） | 加注释说明同型修法（不主动改：不在 GOAL 目标内） | fixed |
| F-11 | P3 | test_network_probe.cpp:310,349,363 | `m_server` 写而不读；`wait()` 未检查；缺显式 `Qt6::Network` | 删 `m_server`；`wait()` 失败 → `qCritical` + `std::terminate()`（不冒 UB 风险）；链接 `Qt6::Network`；全量 12/12 绿 | fixed |
| F-12 | P3 | test_mission_runtime_parity.cpp:207 | "still comment-proof" 不准确（同字面量亦见于 ts 文件注释 :24） | 措辞改为"exact-literal match, not code-only；强度不变" | fixed |
| F-13 | P3 | test_edit_roi_semantics.cpp:93-99 | "255 不碰撞"仅 ROI 窗口内成立（band1 在 (15,12) 有原始 255） | 注释限定为"窗口内"并说明 `bandStatsPreview` 只读窗口块 | fixed |
| F-14 | P3 | EVIDENCE:80,180；ledger 行 11/13 | "产品源零改动" 与 3/3、5/5、11/11 残留；probe 9/12、gdal 6/8 子集 | 清理残留；二进制全量 probe 12/12（40 断言）、gdal 8/8 ×2（15 断言） | fixed |
| F-15 | P3 | qgis_python.cpp:827-831 | 注释暗示 flag 使拒绝字节精确；实际 `invalidChars` 计数与 flag 无关 | 注释改写（flag 只影响被丢弃的解码文本；拒绝键于独立计数的 `invalidChars`）；非 UTF-8 cookie 拒绝路径无测试 = 既有状态，记 OUT_OF_SCOPE | fixed |

- **审查者验证通过**：#3003 五文件零入库且 4 个非 gui 文件 blob 与 #3003 逐字一致；ConvertInvalidToNull 语义（对照 Qt 6.8 源码 `qtextcodec.h`、`qgb18030codec.cpp:206`、`canEncode`）；PARSE_ARGV +2 正确性；`has_non_definition_mention` 12 种对抗形态分类正确；`$<TARGET_OBJECTS:` 偏移；fixture 遵循 12 个先例；obia 链接线 `classify` 先于夹具；edit_roi 62 条断言零改动且 GeoTIFF 警告为真；loopback 线程生命周期（QTcpServer 在工作线程创建/销毁、有界等待、仅 127.0.0.1）；mission needle 与 ts:129 逐字一致；ledger 13 行、状态集合、open=0。
- **结论**：P0/P1 各 1 条，全部 fixed。

## 审查 #3 · Standards / gate 合规审查（子代理，只读）

- **执行**：Phase 6（2026-12-28），只读；65 次工具调用；不触碰 `.build/`、不运行测试二进制、不读 CI/check 状态。产出 10 条 gate 对照表 + 25 条发现（1×P0、6×P1、8×P2、10×P3）。
- **范围**：GOAL 10 条完成 gate 逐条对照；AGENTS.md §1–§3；#3003 让位协议；oracle 不减弱（机械 set-diff）。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| F-01 | P0 (resolved) | EVIDENCE:74-75,167；BASELINE:69-70；ledger:132-133 | `closed-as-passing` for m2/batch 基于子集正则——`'M2 Dialogs'` 跳过 Batch A/B（含 `minimumWidth>=500`），`'Batch (dialog\|run)'` 跳过两个 `[layout]` 用例 | 全覆盖复跑：batch **7/7 绿**（closed-as-passing 成立）；**m2 实红**（`M2 Batch B :550` → `0 >= 500`）→ 归因 #2928 迁移遗漏，产品修复 `SicnuUi::polishDialog(this,560)`（D-010），断言不动 | fixed |
| F-02 | P1 (resolved) | .gitignore:1066-1067；allowlist.json | allowlist.json 被 md-only 白名单忽略 → 干净检出 gate-3 命令 exit 2 | `.gitignore` 追加 `!…/allowlist.json`（先例 `verify-chain-r4/*.sh`）；`git add -n` 实测可暂存；gate 3 复验 0/1（D-012） | fixed |
| F-03 | P1 (resolved) | PR_BODY:30 | 预判 `local-gate --fast → exit 0`，EVIDENCE 零记录 | PR_BODY 改为「待运行，回填退出码」；Phase 5 实跑后回填 | fixed |
| F-04 | P1 (resolved) | PR_BODY:29 vs EVIDENCE:154 | 预判 `failed=0` 而 attempt-2 未完成 | 改为「FAST_SUITE 结果待回填」占位；完成后以真实计数替换 | fixed |
| F-05 | P1 (resolved) | EVIDENCE:149 | 「重建结果：（见下）」悬空，嵌入 lane 重建无记录 | 粘入 EMBED2_EXIT=0 + 6 个 Linking 行 + 夹具归档说明 | fixed |
| F-06 | P1 (resolved) | EVIDENCE:166-167；BASELINE:72-73 | mission 记 4/4 但二进制 6 用例；obia 11/14 | 二进制全量：mission **6/6（123 断言）**、obia **14/14（120 断言）**；ledger/BASELINE 同步 | fixed |
| F-07 | P1 (resolved) | test_build_wiring_drift.cpp Rule 3 | 放宽接受任意 `tests/<sub>/CMakeLists.txt`，注释"Rule 1 已要求可达"为假（Rule 1 只扫 src/）→ 孤儿目录可洗白未注册源 | 抽取 `reachable_cmakelists_dirs()`（Rule 1/3 共享 BFS）；Rule 3 只接受可达子目录；新增 mutation SECTION「仅当 subdir 被接入时接受」（孤儿红 / tests 接入绿 / 根接入绿 3 断言）；全量 12/12、96 断言 exit 0 | fixed |
| F-08 | P2 | EVIDENCE:87-90；DECISIONS | GOAL 要求 lab14「二选一并记录依据」无 D 条；三处交叉引用指向不含该裁决的编号 | 补 **D-011**（第三路径 = 不并入，依据 §6.e 前提不成立）；三处引用统一指向 D-011 | fixed |
| F-09 | P2 | BASELINE §3/§4 | §4 占位；§3 未粘原文 | §4 粘入命令来源 + 修复前错误原文 + 修复后 0 字节/rc=0；§3 追加两层 ld 原始错误行 | fixed |
| F-10 | P2 | EVIDENCE OUT_OF_SCOPE | 「暂无」但 §5 记两条范围外残余 | 新建 O-1…O-5 表（ADR 0219 缺、0213 撞号、3 条说明性） | fixed |
| F-11 | P2 | EVIDENCE:43-44,110 | RSS「待补」；两处陈旧占位 | RSS 标 **not-executed**（监视器 211 采样 RSS 字段全空——表达式缺陷，诚实标注）；load 峰值 22.12；两处占位关闭 | fixed |
| F-12 | P2 | EVIDENCE 全文 | 缺 `git status --porcelain` 粘贴与 rebase 记录 | 新增「git status --porcelain」节（每次提交后恒为 #3003 的 5 文件）；rebase 记录 Phase 7 回填 | fixed |
| F-13 | P2 | DECISIONS D-002 | 称「零重叠」但 `.gitignore` 与 #3002 同基各加 5 行于 EOF（后 rebase 者必冲突）；新 probe 用例消费 #3002 域内 `network_probe.h:78` 声明 | D-002 增补（见下）；Phase 7 rebase 冲突预案：`.gitignore` 冲突 = 两侧都保留（both hunks） | fixed |
| F-14 | P2 | EVIDENCE:133,163 | mutation 红→绿无命令；`-R 'build wiring drift'` 11/11 不含 mutation 用例 | 粘入二进制全量命令 + run1 exit 42 三 SECTION 红 + 终局 12/12 96 断言 | fixed |
| F-15 | P2 | EVIDENCE:48,52 | gate 2 要求"命令与输出粘入"，修复后仅摘要 | BASELINE §4 + EVIDENCE 粘入：`PROBE_AFTER_RC=0`、输出 0 字节、`rg` rc=1 | fixed |
| F-16 | P3 | BASELINE:72 | mission needle 原/新/依据未按 §2 三元组形式 | §2 行 4 重写为「原断言 / 新断言 / 依据」三元组 | fixed |
| F-17 | P3 | DECISIONS D-005 | 0 入站引用 | ledger 头注 + PLAN 引用 D-005 | fixed |
| F-18 | P3 | commit 167658e6b1 | 提交信息漏列两个文件（gdal_errors include、network_probe 新用例） | 不改写历史（无 force push）；EVIDENCE 注明 | justified |
| F-19 | P3 | PR_BODY:4 | no-CI 声明非字面 | 改为字面「未使用 CI，验收全部来自本地命令」 | fixed |
| F-20 | P3 | ledger:136 | 行 5 `fixed` 却带非空剩余缺口 | 改为 `fixed`（测试链接序；①归 #3003），缺口「无」 | fixed |
| F-21 | P3 | DECISIONS D-006；PR_BODY:23 | 未声明本地 gui 修复是与 #3003 **不同**的实现（功能等价；#3003 更稳健） | D-006 增补一句：①为不同实现、合并时以 #3003 版本为准 | fixed |
| F-22 | P3 | test_build_debt.py:773-776 | 豁免按 `source` 键，已登记源新增编译目标不告警 | 记入 OUT_OF_SCOPE O-5（超出 GOAL 范围） | justified |
| F-23 | P3 | test_build_wiring_drift.cpp:3153 | Rule 13 显式 moc 认可是目标级而非头级 | 与既有 AUTOMOC 粒度一致 | justified |
| F-24 | P3 | 6 处 hunk | 写范围清单之外的最小改动（WIN32 jsoncpp 行、3 处 drift include、INFO→toStdString、toUnicode 重载） | D-006 增补逐文件说明 | fixed |
| F-25 | P3 | EVIDENCE:134 | 「修复见下节」指向不含逐条的内容 | 粘入 3 条真实漂移修复（rule 10/11/12 各 file→rule） | fixed |

- **结论**：P0 1 条（已修复：item-1 从 closed-as-passing 改判为 fixed + 产品修复）；P1 6 条全部 fixed；gate 1 的 m2/batch/obia/mission 证据全部升级为全覆盖。审查者同时验证通过：gate 4/5/7/10、#3003 让位（4 个非 gui 文件 blob hash 与 #3003 逐字一致）、pi/** 与 src/processing/** 零 diff、无新依赖/选项/ADR、worktree 协议、首提交规则。
