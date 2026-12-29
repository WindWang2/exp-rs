# fix(dev): 本地门禁转绿 —— lifecycle 前置如实跳过、翻译新鲜度清零、任务分类法词表对齐

> **未使用 CI，验收全部来自本地命令。** 本 PR 的每一条能力声明都映射到文末 Verification 表的一条本地命令 + 退出码；未运行的检查显式标注 `not-executed`。全程未读取任何 CI 运行结果或 PR 检查状态。

## 为什么

`bash scripts/local-gate.sh --fast` 是本波口径每条 track 提 PR 前的唯一门禁，但在干净的 `origin/master` 检出上**必然 exit 1**——#2877、#2878、#2879 三条已合入 PR 的完成门禁都因此未达成（#2877 的「范围外发现」P1/P2/P3 即本 PR 的立项依据）。本 track 让这道门禁在干净检出上转绿，且不依赖 `--skip`。

## 成因清单（基线实测，冷 worktree 复现）

基线（worktree 从 `8e5b6a3688` 冷检出、ninja -j2 全量构建后）：`bash scripts/local-gate.sh --fast` → **exit 1，失败步 ctest + node + translations**（比 GOAL 基线的两步多一个 ctest，见成因④）：

1. **node 步**：`model-runtime-lifecycle.test.mjs`（#2868 引入）在缺 `SICNU_TEST_PI_NODE_MODULES`（Pi SDK stage）时 assert 失败，门禁把它与主套件一起判 FAIL。主套件本身 151 tests / 0 fail。
2. **translations 步**：17 条其它 track 的源串未进 `.ts`（逐条清单与所属提交见 `.planning/local-gate-green-202612/BASELINE.md` §5），另 1 条过期条目（RunHistoryDialog 'all projects'）。
3. **脚本语义与自身注释不符**：头部承诺「工具不可用的检查打印 `not-executed` 行且不改退出码」，但 lifecycle 前置缺失被计为 FAIL；translations 步对 checker 的 exit 2（环境错误）同样计为 FAIL。
4. **ctest（GOAL 基线之后的新成因，干净检出口径下必现）**：门禁默认测试正则含 `cli_history`，匹配 `test_cli_history_dispatch`，但默认构建目标列表没有该目标；`catch_discover_tests(DISCOVERY_MODE PRE_TEST)` 对从未构建的二进制注册 `<exe>_NOT_BUILT` 占位测试并记失败。前序 track 未暴露是因为其构建目录是暖目录。

另有一处相邻数据债：`sicnu_geo_rs_cli --export-catalog`（drift 测试提示的再生成入口）在 master 上 **exit 6**——59 个描述符里 49 个的 taskFamily 不在 `kKnownTaskFamilies` 封闭词表内，fail-closed 拒绝整个导出。

## 做了什么（按 commit）

| Commit | 内容 |
| --- | --- |
| `c94151e0d3` + 复核修复 | **门禁脚本语义（WP A）**：node 步把 lifecycle 的「前置未满足」（测试打印 `# SKIP reason=prerequisite-unmet` 标记行 + exit 0）与真实断言失败分开计数——skip 只报告、不失败；translations 步以 checker exit 2（其文档化的环境错误契约，含 `find_lupdate()` 的 `$LUPDATE` 优先解析）映射为 `not-executed`——checker 是工具检测的唯一权威，门禁不持有第二份候选清单（审查 #2 P2 后从预检改为单一机制）；lifecycle 测试文件缺失注册 `node-lifecycle` NOT-EXECUTED 行（`--strict` 可计）；`ctest -N` 失败与空选择分 diagnostics；新增 `--strict` 把所有 not-executed 步计为失败（默认关闭）；i18n 日志加 `$$`；默认构建目标列表补 `test_cli_history_dispatch`（成因④的最小修复，其依赖已在列表内）；新文件 `tests/test_local_gate_semantics.sh`（CTest `LABELS FAST`）以 **19 条检查**锁定 通过/失败/工具缺失/空选择 四种退出路径与 lifecycle 的 skip/fail/缺文件 分账——沙箱隔离、不触发构建 |
| `70daf16e76` | **lifecycle 前置如实 skip（WP B）**：`SICNU_TEST_PI_NODE_MODULES` 未设/空/非绝对路径 → 打印标记行与变量名、`t.skip()`、exit 0（与原 assert 完全同面的谓词；变量已设但路径损坏仍照常运行并如实失败——前置声明了但不成立必须响） |
| `c4a3fd8722` + 复核轮补译 | **翻译新鲜度清零（WP C）**：经 `sicnu_i18n_update` 目标（与构建同参的 lupdate）再生成后逐条填入中文译文（术语逐条对照 .ts 既有同 context 条目；`%1`/换行/破折号原样保留）；过期条目由 `-no-obsolete` 移除。GOAL 基线 17 条；track 期间主干前进（PR #2916 等又引入 1 条 `CircularString has an even number of points.`）→ 复核轮补译，累计 **18 条** |
| `57d881f675` | **任务分类法词表对齐（WP D）**：`kKnownTaskFamilies` 26 → 68 成员（运行时被拒的 22 种 + sidecar 实际使用的 20 种，只增不删）；两组拼写孪生经两键别名表归一，规范写法 = 仓库内实际 task 值多数派（`change_detection`→`change-detection`，4:10；`raster-cleanup`→`raster_cleanup`，1:28）；行为级测试锁定「合法族名通过 / 别名归一 / 错拼仍拒」。`data/**` 与 `src/operators/**` **零改动** |
| （本文档） | `docs/agents/goal-template.md` runbook 第 5 步补一句 `not-executed`/`--strict` 用法；`.planning/local-gate-green-202612/` 规划档案 |

## Verification（全部本地命令，2026-12-27）

第 1 条的最终采信记录见 EVIDENCE「WP-E」：审查修复完成后在删除 `.build` 的冷检出口径复跑（补齐"干净检出 exit 0"的最强证据；暖树复跑与基线冷构建失败已先行在案）。

| # | 命令 | 结果 |
| --- | --- | --- |
| 1 | `bash scripts/local-gate.sh --fast`（**冷检出口径**：`rm -rf .build` 后复跑，不带 `--skip`；rebase 到 `c1025a7d6b`） | **exit 0，七步全 PASS**（configure 全新 + 3911 步全量编译 + 56 tests + node 151/0fail + lifecycle skipped + translations PASS；`/tmp/lgg-gate-cold.log`）。基线对照：同 worktree 冷检出时 **exit 1**（ctest+node+translations） |
| 2 | `ctest -R test_local_gate_semantics -j1` | Passed（19 checks；直跑与 ctest 双绿） |
| 3 | `bash scripts/local-gate.sh --fast --strict`（人为制造 not-executed：`LUPDATE=<坏 wrapper>`） | exit 1 |
| 4 | `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`（缺前置） | exit 0，输出含 `skipped` 与 `SICNU_TEST_PI_NODE_MODULES` |
| 5 | `python3 scripts/check_translation_freshness.py --repo-root .` | PASS（unfinished=0，new messages=0；再生成幂等） |
| 6 | `ctest -R test_theme_selector_parity -j1` | 4/4 Passed |
| 7 | `.build/linux-dev/sicnu_geo_rs_cli --export-catalog <tmp>` | **exit 0**（基线 6），59 sidecars |
| 8 | `ctest -R 'algorithm_meta|descriptor|capability' -j1` | 100% tests passed（37 tests） |
| 9 | `git diff --name-only origin/master -- .github` | 无输出 |
| 10 | `git diff --name-only origin/master` × #2882 开放 PR 文件清单 | **实质无交集**：字面共享面仅 `.gitignore`（双方按 runbook 各自追加的白名单块，不同区块、rebase 无冲突）；其余 0 交集（以审查时点 #2882 当前 11 文件清单复核，DECISIONS D-17） |
| 11 | `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` | 0 |
| 12 | 存在性断言两条（goal-template 原文） | 输出为空 |

## deferred 表（属开放 PR #2882 的翻译条目）

**无。** 18 条源串所在文件（`src/app/dialogs/data_doctor_dialog.cpp`、`src/app/session/recovery_dialog.cpp`、`src/app/obia/rs_obia_main_window.cpp`、`src/app/widgets/spectral_profile_widget.cpp`、`src/agent/runtime/native_conversation_runtime.cpp`、`src/processing/providers/{qgis_algorithms,generic_cli,gdal_tools}` 等）经逐条 `git grep` 映射后无一在 #2882 的文件清单内（映射记录：BASELINE §5 与 Phase 6 D-17 复核；第 18 条所在文件 `src/core/geometry/qgscircularstring.cpp` 亦不在）。

## 范围外发现（未修改，详见 EVIDENCE「OUT_OF_SCOPE」）

- P3：`check_translation_freshness.py` 的 `find_lupdate()` 对 `$LUPDATE` 不做存在性检查，指向不存在路径时以未捕获的 `FileNotFoundError` 退出（exit 1），违背其自身「环境错误 = exit 2」契约（本 PR 的自测改用其文档化的「坏 wrapper」情形模拟）。
- 信息：`model_catalog.cpp:1558` 的第二份词表 `eoTaskVocabulary()`（模型目录命名空间，互不校验）；完成门禁 5 正则匹配的 10 个测试二进制在冷树上有 6 个 `_NOT_BUILT`（与成因④同类的验收命令缺口）。

## Review

三份独立审查（Phase 0 基线审计子代理 + Phase 6 对抗审查 + Standards/Completion-gate 审查，全部只读）结论见 `.planning/local-gate-green-202612/REVIEW_LOG.md`：**P0 = 0，P1 = 0**；P2 ×1（translations 预检与 checker 解析顺序不一致）与 P3 ×6（lifecycle 缺文件分支的 strict 语义、空选择诊断混同、i18n 日志无 `$$`、注释计数口径不可复现、EVIDENCE 编辑残迹、两处 Write-scope 扩张未记录）**全部已修复**；其余为信息级记录。对抗审查的实证面（skip 谓词同面性、变量名一致性、17 条译文逐条语义比对、词表差集空、--strict 语义、目标↔正则锁步）均"已查无发现"。

## 本机未验证项（如实）

- lifecycle 测试「有前置时通过」：宿主无 Pi SDK stage，`not-executed`。备齐命令：`SICNU_TEST_PI_NODE_MODULES=<含 @earendil-works/pi-coding-agent 与 pi-ai 的锁定 node_modules 根> node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`。缺前置路径已实测（第 4 条）。
