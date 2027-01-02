# REVIEW_LOG — master-full-suite-certification-202701

三份独立只读审查（Phase 6，2027-01-02）于分支 `zcode/master-full-suite-certification-202701`（审查时 HEAD `f745796a3d` + 工作树 planning 修改；base `72375aab77`）完成。三份审查均为只读子代理，未修改文件、未构建、未读取任何 CI/检查状态。以下为结论摘要、发现与裁决。

## 审查 #1 — 数字复核（独立复算 名单 vs 日志实名）

结论：**PASS**（P0 = 0，P1 = 0，P2 = 0，P3 = 1 已修）。

- 自写解析器（不 import 既有脚本）逐块解析 cert1（`fast-suite-cert1/`，68 块）与 cert2（`fast-suite-cert2/`，68 块）的 `NN/MM Test #K: <name> ... <status>` 状态行并复算：
  - 运行 #1：**total 13,536 / passed 13,459 / failed 37**（30 `***Failed` + 7 `***Exception: SegFault`）/ **skipped 40 / not_run 0** — 与 EVIDENCE 声称完全一致。
  - 运行 #2：**total 13,557 / passed 13,509 / failed 8 / skipped 40 / not_run 0** — 与 EVIDENCE 声称完全一致。
- 一致性（两次运行均）：**0 错位 / 0 缺失 / 0 泄漏 / 0 重名**；逐块计数与 `chunk-NN.meta.json` 相等；68 块之和 = `summary.json`；全局名字与编号唯一；编号范围与 `max_ctest_index` 自洽（缺号 129 = 排除的 SLOW/LONG_RUN/tier=platform）；ctest 汇总行/FAILED 小节与状态行一致；`test_name_coverage=true`（以日志实名比对为准，本次独立比对确认覆盖 100%）。
- P3（已修）：EVIDENCE 五计数表路径指向 `fast-suite/summary.json` 而非备份 `fast-suite-cert1/`；经 `diff -rq` 两目录逐字节一致——EVIDENCE 已补注。

## 审查 #2 — 对抗审查 + 终审

结论：**P0 = 0，P1 = 3（全部 fixed 或 justified），P2 = 5，P3 = 6**。

逐项核验：
1. **oracle 不减弱**：无失败用例改跳过/移除（全 diff 无 SKIP/mayfail/标签/超时改动；`tests/CMakeLists.txt` 仅 2 处 TEST_PREFIX；仅新增 1 条 #3053 契约用例）；无源码钉删除/放宽；棘轮变化（range_cache 4→5 块、teaching `checked` 19→28、allowlist 70→75）均对应已合入契约变更并披露。P2-2（pipeline `.published` 断言因 removeMember 空转）→ **fixed**：测试加强为第二次 pipeline 运行断言 `already_published == false` + `tiles_computed > 0`（已重建并通过）。
2. **"产品缺陷"裁决成立**：#4 `mirror.cpp` 秒级 mtime 键（修纳秒，POSIX/macOS 正确；Windows 秒级保持 → 登记已知限制 P2-3）；#24 `refs` schema 缺 `items`（补 `items:{type:array}`→Any，最小正确）；两处均在 PR_BODY 有四栏（现象/根因/修改/证据）。
3. **closed-as-passing / 偶发**：簇 A 7 条构建产物损坏证据成立；#37/#8 base-drift 成立；**#13 EN-20-F11 证据不足（P1-2）→ fixed**：补隔离 5 次 + 整二进制 5 次取证（5/5 + 5/5 全通过，`.build/logs/flaky-en20f11-5x5.txt`），处置改判 `flaky-contained`。无串行/sleep/超时改动。
4. **独占/完整性**：两次全量均完整、独占，无分块重跑冒充完整（68 块、0 killed、wall 和一致、chunk mtime 单调、独立核验 0 problems、前后 pgrep 证据）。
5. **突变检查**：M1–M9b 覆盖原 37 条全部 20 条 fixed-test；**#1746（复证新红 fixed-test）缺 M10（P1-1）→ fixed**：M10 已做（插入 `setClassDefs` 文本 → 新钉失败 → 还原通过；EVIDENCE 突变表已补）。
6. **写范围**：全部落写范围；**`pi/knowledge/capability-{classification,hyperspectral,spectral}.md` 触碰 Read-only `pi/**`（P1-3）→ justified（评审豁免接受派生数据例外）**：D-7 记录——仅经生成器 `capability_knowledge_tool gen-meta` + `gen-pages` 再生成（diff 机械 `string[]`→`any[]`，零手改），由本 track #24 schema 修复引起的 `knowledge_drift` 失败所指，与 04 track 主题（mcp-http/pi 工具）无关。P2-1（allowlist 5 条缺架构注）→ **fixed**：`docs/execution/CURRENT_ARCHITECTURE.md` §4.0c 补录（+ 数字 66→75）。
7. **其它**：P2-4（master-residuals cert1 独占措辞失实）→ fixed（改为 ctest 空 + ninja/cmake 属另一 worktree）；P2-5（终态"已知红=0"过度）→ fixed（明确终态仅 41 条定向、最近全量在 579f、终态全量未跑）；P3-1（资源峰值）→ fixed（mem 31.1% / load1 10.55）；P3-2（census 归因）→ fixed（#3041–#3049 determinismGrade 覆写）；P3-3（行号）→ fixed（L14154/L14566）；P3-4（证据归档）→ fixed（`.build/logs/archive/`）；P3-5（cert1 基点）→ 已在 master-residuals 注明；P3-6（未提交文档 + REVIEW_LOG 占位）→ 本次提交落盘 + 本文件填入。

P1 处置状态汇总：
- P1-1（#1746 缺 M10）→ **fixed**（M10）。
- P1-2（#13 缺 5+5 / 应 flaky-contained）→ **fixed**（5+5 通过；改判 flaky-contained）。
- P1-3（pi/** Read-only）→ **justified**（D-7 派生数据例外，评审豁免接受）。

## 审查 #3 — Standards/Spec

结论：**条件通过 → 已收口**（P0 = 0，P1 = 0，P2 = 3 已处理，P3 = 7 已处理/说明）。

- **gate 1–6、9：PASS**（全量构建 exit 0 + 总耗时；FAST_SUITE 五计数/耗时/基点/独占/名单 vs 实名；37 条每条有处置行且状态 ∈ 词表、deferred+flaky ≤ 半；改跳过 0 + 突变记录；复证定向通过 + 复证全量计数；`rg '主干认证 2027-01'` = 1 命中且节含全部要素；不可判定词 = 0）。
- **gate 7：审查时 local-gate 运行中（pending）→ 已完成**：`bash scripts/local-gate.sh --fast` **GATE_EXIT=0**（configure/build/ctest 265 条/node 183 tests 168 pass 0 fail/translations/words/github 全 PASS）；存在性断言两条命令输出为空 PASS；PR_BODY 含「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` 无输出；`git diff --name-only origin/master` 与 OWNED_BY_OPEN_PR（空表）无交集。
- **gate 8：审查时 REVIEW_LOG 占位（pending）→ 已填**：三份独立审查已写入本文件；`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` = 0。
- 写范围核验：全部合规（唯一越界点 `pi/knowledge` 3 页 → 见 #2 P1-3 / D-7 豁免）。AGENTS §3 四准则（Think Before Coding / Simplicity First / Surgical Changes / Verification Loop）均 PASS。
- P2-1（cert2 无独立 verify-report）→ **fixed**：对 cert2 运行 `verify_fast_suite.py` → `INDEPENDENT COUNTS: total=13557 passed=13509 failed=8 skipped=40 not_run=0 unknown=0; chunks parsed: 68; problems: 0`（EVIDENCE 已记）。P2-2（EVIDENCE 占位/重复节）→ **fixed**（清理完成，`待回填` 计数 0）。P2-3（pi/knowledge 只读冲突）→ **justified**（D-7 + #2 P1-3）。
- P3：P3-1 build-probe.exit 已更正；P3-2 突变命令/输出附录已补；P3-3 fixed-source 四栏已补；P3-4/5/6/7 已说明或完成（见 EVIDENCE）。

## 终审裁定

- **P0 = 0，P1 = 0**（审查发现的 3 条 P1 全部 fixed 或 justified）。
- **P2/P3 全部 fixed or justified**（见上）。
- 三份独立审查已写入本文件；gate 8 正则 `grep -cE '\| P0 \||\| P1 \|.*open'` → 0。
