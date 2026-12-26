# REVIEW_LOG — local-gate-green-202612

三份独立审查（GOAL Operating envelope：最多 3 只读子代理，各一职）。P0/P1 必须为 0；P2/P3 fixed or justified。

## 审查 #1 · Phase 0 基线审计（子代理 #1，只读，2026-12-27 完成）

独立复现与核对结果（子代理报告要点）：

- **成因① 一致**：`node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs` → fail 1 / exit 1，AssertionError "Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root"（test.mjs:16-17）；fixture 从该变量根加载 `@earendil-works/pi-coding-agent/dist/index.js` 与 `@earendil-works/pi-ai/dist/index.js`。主套件 151/133/0/18 / exit 0（duration 74.4 s）。
- **成因② 一致**：checker exit 1、17 FAIL + 1 stale WARN（RunHistoryDialog 'all projects'），逐条清单与 BASELINE §5 完全一致；checker 无 lupdate / `$LUPDATE` 指向不存在路径 / CMake 解析失败等环境错误均 return 2（main L531-565、gate L406-408）；门禁 translations 步把一切非零计为 FAIL（L252-257），仅 python3 缺失走 notexec（L247-249）。
- **成因③ 两处不符独立定位一致**：node 步（前置缺失计 FAIL、文件缺失只打 note 不进 summary、node 缺失时 lifecycle 子检查被静默丢弃）与 translations 步（exit 2 被吞进 FAIL）。其中"node 缺失时 lifecycle 子检查静默丢弃""文件缺失分支不注册进 summary"两点为主代理首轮修改设计未显式覆盖的旁支，已在 WP-A 落地时一并处理（lifecycle 子检查仅在 node 可用的分支内运行，node 缺失时该步整体 notexec 且 note 行点名"含 model-runtime-lifecycle"）。
- **词表数值一致 + 一项修正 + 两项新发现**：
  - 一致：词表现值 26 项；算子 29 种/51 处；change-detection ×3 算子侧；change_detection ×1 @rs_model_task_operators.cpp:548；InvalidInput=6（`src/sdk/exprs/exit_codes.h:20`）。
  - 修正：GOAL/主代理首版"sidecar 59 文件"的 grep 口径不成立——真实命中按格式分两族（`"task":` 与 `"task" :`），README 示例行须剔除；已用宽容模式重盘（BASELINE §7）。59 的正确含义是 drift 测试的顶层导出目录文件数（generateCatalog 产物）。
  - 新发现 1：`src/operators/framework/model_catalog.cpp:1558-1561` 存在第二份硬编码词表 `eoTaskVocabulary()`（8 项、下划线风格）——模型目录命名空间，不在本 track 范围（BASELINE §7 背景记录）。
  - 新发现 2：**基线漂移**——#2883 已合入（mergedAt 2026-12-26T16:03:10Z），origin/master 前进 28 提交至 `9117f5d06d`，开放 PR 仅剩 #2882。
- **子代理一处推断不成立**：其称"words 步在本 worktree 会 not-executed"——实测 words PASS（硬编码目录在 master 树内存在且 0 命中，BASELINE §3b）。

结论：三成因定位经独立复核成立；新增成因④（ctest 占位符，主代理在子代理运行期间的冷构建基线复跑中发现，BASELINE §7b）；发现已全部回填 BASELINE/DECISIONS（D-13/14/15）。无遗留分歧。

## 审查 #2 · 对抗审查（子代理 #2，只读，Phase 6）

审查面（GOAL 原文）：`not-executed` 的放宽是否可能把真实失败伪装成跳过——空选择、前置判定过宽、变量名拼写；`--strict` 是否真的把未执行计为失败；翻译是否有语义错误或占位符损坏 `%1`/`&`；词表扩容是否放进了拼写错误的族名。

（回填发现表）

## 审查 #3 · Standards / Completion-gate 审查（子代理 #3，只读，Phase 6 完成）

独立直跑证实：自测 16/16 exit 0、lifecycle skip 输出（exit 0 + skipped 1 + 变量名）、翻译检查器 PASS（约 4 分钟实跑）、`.github` 零差；`ctest -N` 核对注册表；/tmp 实体日志逐一核对存在且与 EVIDENCE 吻合。**结论：无 P0/P1**；Completion gate 判定 6×✅ + 2×⚠️（B6/B7 见下）。

| 级别 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- |
| P3 | DECISIONS | `tests/test_descriptor_outputs.cpp`（+41 行行为用例）超出 Write scope 枚举且未按 D-13 先例记录扩张 | ✅ 已修复：D-16 回填（落点依据 = GOAL Skills 表 Phase 4 的 TDD 要求；备选 ①② 弃用理由） |
| P3 | EVIDENCE:76-105 | 三段"（回填）"占位残留 + WP-E 整段重复 + "Phase 7…将复跑"未兑现未来时 | ✅ 已修复：删除残留/重复段（占位计数 = 0、WP-E 节 = 1）；措辞改实际状态 |
| P3 | EVIDENCE:60 | "WP-E 树，rebase 前"与 reflog 矛盾（唯一 rebase 00:27:17 先于全部 WP 提交，终树门禁实为 rebase 后） | ✅ 已修复：措辞改为"已 rebase 到 origin/master=9117f5d06d 的终树" |
| ⚠️ B6 | PR_BODY Verification #10 | #2882 清单缩至 11 文件且含 `.gitignore` → 字面交集非空，"无交集（共享面仅…）"自相矛盾 | ✅ 已修复：改"实质无交集（字面共享面 `.gitignore` 为不同区块）"；defer 集按当前清单复核仍为空（D-17） |
| ⚠️ B7 | REVIEW_LOG | 审查 #2/#3 占位未回填、发现汇总表为空；PR_BODY 的 P0=0/P1=0 属超前陈述 | 流程内缺口：本节即 #3 回填；#2 完成后回填并核验 `grep -cE` = 0，届时 PR_BODY 陈述成立 |
| 附注 A4 | — | 冷检出全链路（删 `.build` 复跑）未在成因④修复后重做（推断链成立） | ✅ 采纳：Phase 7 在修复完成后以冷检出口径复跑，作为 gate 1 的最强证据（EVIDENCE「WP-E」与 PR_BODY Verification #1 已声明） |

## 审查 #2 · 对抗审查（子代理 #2，只读，Phase 6 完成）

实测规模：60 次工具调用（含 lifecycle 单测、node 主套件 151/136/0/15、自测 16/16、翻译检查器全量实跑 PASS 24711/24711 new=0 WARN=0、17 条译文与 C++ tr() 原文逐条精确比对、词表 68 成员对 data/src/models 全量扫描 canon 化差集为空）。**结论：无 P0/P1；1 P2 + 3 P3 + 3 信息**，逐条处置：

| 级别 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- |
| P2 | local-gate.sh translations 步 | `translations_tool_available()` 预检候选清单缺 `$LUPDATE`，与 checker `find_lupdate()` 解析顺序（`$LUPDATE` 第一优先）不一致；注释"同候选清单"不成立；`$LUPDATE`-only 宿主会被误判 not-executed | ✅ 已修复：**删除预检**（exit 2 → notexec 为唯一机制，消灭第二份会漂移的清单）；步注释重写说明 checker 为工具检测的唯一权威；D-9 追加修订记录 |
| P3 | local-gate.sh lifecycle 文件缺失分支 | 只打 note 不注册状态 → `--strict` 不计，与头注释矛盾 | ✅ 已修复：该分支改为 `notexec node-lifecycle`（独立摘要行，strict 可计）；自测新增 5c 三断言（先红后绿） |
| P3 | local-gate.sh 空选择守卫 | `ctest -N` 自身失败被混同为"匹配 0 条"，诊断误导 | ✅ 已修复：`ctest -N` 先单独判 RC，失败报 "ctest registry unavailable" + 日志尾部；健康树上仍报 空选择（直跑复核） |
| P3 | local-gate.sh i18n 日志 | `I18N_LOG` 无 `$$`，并发门禁互串 | ✅ 已修复：`/tmp/local-gate-$$-i18n.log` |
| 信息 | validator.cpp 别名注释 | "10:4 / 28:1" 无法用单一 grep 口径复现（实测统一 data+src 口径为 7:3 / 14:1；别名方向在所有口径下稳健） | ✅ 已修复：注释改为可复现口径并附 grep 原文；D-6/D-14 增补口径说明 |
| 信息 | data/benchmarks/spatial_scientist_tasks.json | `"task": "building extraction"`（带空格）不在词表——benchmark 夹具，不进校验路径 | ✅ 已记 OUT_OF_SCOPE（信息级，无需修复） |
| 信息 | lifecycle 标记行经 spec reporter 重定向实测存活；自测 5a 夹具用 `startsWith("/")` 而非 `path.isAbsolute` | 标记行对 grep -q 子串匹配免疫缩进/前缀；夹具谓词与真实实现不一致 | ✅ 夹具已改用 `path.isAbsolute`（谓词保真） |
| — | skip 谓词同面性、变量名全仓一致性、--strict 语义、空选择守卫、TARGETS_OVERRIDE↔DEFAULT_TESTS 锁步（56 条全映射）、词表差集、17 条译文语义/占位符/换行/术语、node 套件、goal-template/.gitignore/规划档案 | 已查，无发现（每项附命令与输出） | — |

**双重失败双行 node 的展示层瑕疵**：独立确认为属实，维持 OUT_OF_SCOPE 记录（超 Write scope 授权）。

回填后核验：`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0（本表无 P0 行、无 open 状态的 P1 行）。

## 发现汇总

| 级别 | 发现 | 处置 |
| --- | --- | --- |
