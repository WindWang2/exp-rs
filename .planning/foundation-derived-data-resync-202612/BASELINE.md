# BASELINE — foundation-derived-data-resync-202612

基线抓取时间：2026-12-26（本 track 启动时）。

## 1. 上游状态复核（Phase 0 step 1–3）

| 项 | 值 | 证据 |
| --- | --- | --- |
| `origin/master` SHA（启动时） | `33dbcba45762ec9bece2c8a965f6bf9fa2946757` | `git rev-parse origin/master` |
| `git log --oneline 33dbcba45..origin/master` | 空（无新提交） | 本地输出 |
| `gh auth status` | 已登录 `WindWang2`（keyring） | `gh auth status` exit 0 |
| 开放 PR | **0**（空数组） | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]` |
| 开放 issue | 10（基线口径，含 7 个 P2/P3 汇总清单） | 基线陈述；本 track 不依赖 issue 状态推进 |
| worktree | `../exp-rs-foundation-derived-data-resync-202612` @ `33dbcba457` | `git worktree list` |

结论：基线与 GOAL 抓取时一致，无重叠开放 PR，无 Mission ≥50% 覆盖风险，无需让位。

## 2. 表 2 — #2875 不可本机处置表（18 条全文抄录）

来源：`.planning/foundation-fast-suite-green-202612b/PR_BODY.md` 表 2（#2875）。
本 track 范围：第 1–3、5–18 条（`out-of-write-scope`）；第 4 条 `deferred-qgis-vendored`（src/gui 只读区 double free）**不属于本 track**。

| # | 基线用例 | 类别 | 复现命令 | 理由 / 再生成指引 | 本 track 归属 |
| --- | --- | --- | --- | --- | --- |
| 1 | `Committed artifacts are drift-free vs a fresh compile` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed artifacts are drift-free vs a fresh compile$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ | WP-B 科学配方 |
| 2 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed reference pages match regeneration byte-for-byte \(zero-diff\)$' -j1` | docs/generated/help regeneration | WP-B 帮助页 |
| 3 | `Contract snapshot is fresh (byte-compare against live graph)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Contract snapshot is fresh \(byte-compare against live graph\)$' -j1` | generated contract snapshot under data/ — verify | WP-B 契约快照 |
| 4 | `Full shell: work panels share control sizing and toolbox actions follow selection` | deferred-qgis-vendored | `QT_QPA_PLATFORM=offscreen ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | src/gui/processing/qgsprocessingalgorithmdialogbase.cpp:468 moveShortHelpToTab double free（sweep 6f82436040 引入）；修复建议 QPointer 或 delete 前移 | **不在本 track**（src/gui 只读） |
| 5 | `Generated lab documentation is in sync (zero diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Generated lab documentation is in sync \(zero diff\)$' -j1` | docs/labs regeneration | WP-B 实验室文档 |
| 6 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Help ↔ registry: no phantom and no uncovered commands \(#869 class\)$' -j1` | help registry data — verify | WP-B 帮助页 |
| 7 | `QSS Empty State and Widget Contrast Analysis` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^QSS Empty State and Widget Contrast Analysis$' -j1` | resources/*.qss (theme) — verify | Phase 0 复现后定性（写范围无 resources/**） |
| 8 | `Shell command ids all have help knowledge` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shell command ids all have help knowledge$' -j1` | command.layer.relocate missing from data/help/commands.json | WP-B 帮助页 |
| 9 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shipped algorithm_meta sidecars agree with the registry descriptors \(#707, #729\)$' -j1` | data/processing/algorithm_meta/*.json regeneration | WP-B 能力元数据 |
| 10 | `Spatial Scientist Benchmark suite` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Spatial Scientist Benchmark suite$' -j1` | data/benchmarks/spatial_scientist_tasks.json wf-001..008 carry "host": "TaskPanel" (string); #2314 typed host validation rejects it — fix is a data edit | WP-C host 字段 |
| 11 | `committed contract graph snapshot mirrors the live surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed contract graph snapshot mirrors the live surface$' -j1` | data/contracts snapshot | WP-B 契约快照 |
| 12 | `committed snapshots equal the fresh generation byte-for-byte` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed snapshots equal the fresh generation byte-for-byte$' -j1` | data/ snapshot (command layer.relocate node) | WP-B 契约快照/帮助 |
| 13 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ | WP-B 科学配方 |
| 14 | `test_catch_forwarding` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_catch_forwarding$' -j1` | cmake/SicnuCatchAddTests.cmake discovery probe registers failure-cmake_DISCOVERY_FAILED | WP-C discovery probe |
| 15 | `test_i18n_string_audit` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_i18n_string_audit$' -j1` | hard_en=1: agent_copilot_dock_widget.cpp:688 findChild(..., QStringLiteral("outputsFilterEdit")) 是对象名查找被计为硬编码英文（9d5bc3be8e 引入）；修复 = 扫描器白名单或改写调用点 | WP-C i18n 审计 |
| 16 | `test_xui02_theme_scaling_bypass` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_xui02_theme_scaling_bypass$' -j1` | rs_classify_flowchart_widget.cpp stylesheet_font 5 → 0 债务已还清，tools/X-UI-02/baseline.json 未同提交更新 | WP-C X-UI-02 基线 |
| 17 | `the documented CLI command table matches the implemented surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the documented CLI command table matches the implemented surface$' -j1` | docs — verify | WP-B 帮助/CLI 文档表 |
| 18 | `the mission family is wired into every surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the mission family is wired into every surface$' -j1` | pi/exp-rs-spatial.ts tool-domain list lacks mission | WP-C Pi mission |

## 3. 表 4 第 3–13 条（本 track 范围内）全文抄录

来源：`.planning/foundation-fast-suite-green-202612b/PR_BODY.md` 表 4（#2875）。

| # | 级别 | 发现 | 位置 | 建议（PR 正文） |
| --- | --- | --- | --- | --- |
| 3 | P1 | `data/agent/scientific_recipes/*.json` 仍是 pre-`1c68d9ab11` 的 intent（`test_recipe_equivalence`、`test_teaching_foundation_e2e` 漂移） | `data/agent/scientific_recipes/` | 用 recipe 编译器重新导出并提交（与 `tests/data/scientific_recipes/reference/*` 同契约，D-017） |
| 4 | P1 | `data/processing/algorithm_meta/*.json` 与 registry 描述符漂移（#707/#729） | `data/processing/algorithm_meta/` | `sicnu_geo_rs_cli --export-catalog data/processing/algorithm_meta` |
| 5 | P2 | 契约快照漂移（`contract_graph.snap.json` / `determinism_census.snap.json` / contract inventory） | `data/contracts/` | `contract_inventory --source-root <repo> --out data/contracts/…`、`--census-out …`（`test_contract_platform_9`/`test_snapshot_gate_r4` 的 FAIL 文本给出精确命令） |
| 6 | P2 | `data/help/commands.json` 缺 `command.layer.relocate`；CLI 文档表 / help registry 与实现漂移 | `data/help/`、`docs/` | 重新生成 help 数据与参考页 |
| 7 | P2 | `docs/labs/*.md` 再生成漂移；`docs/generated/help` 参考页漂移 | `docs/` | `scripts/gen_lab_docs.py` / help 参考页生成器 |
| 8 | P2 | `data/benchmarks/spatial_scientist_tasks.json` 的 wf-001..008 `"host": "TaskPanel"` 是字符串，#2314 的 typed host 校验拒绝 | `data/benchmarks/` | 改数据为 typed host 词表值 |
| 9 | P2 | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 `mission` | `pi/` | 在 Pi 适配器补 `mission` |
| 10 | P3 | `test_i18n_string_audit` `hard_en=1` 误报：`findChild(..., QStringLiteral("outputsFilterEdit"))` 是对象名查找 | `scripts/audit_i18n_strings.py` + `src/agent/agent_copilot_dock_widget.cpp:688`（#2870） | 扫描器识别对象名查找，或改名 |
| 11 | P3 | `test_xui02_theme_scaling_bypass`：`rs_classify_flowchart_widget.cpp` stylesheet_font 5→0 已还债，`tools/X-UI-02/baseline.json` 未同提交更新 | `tools/` | 与 widget 改动同提交更新基线 |
| 12 | P3 | `test_catch_forwarding`：`cmake/SicnuCatchAddTests.cmake` 的 discovery probe 注册了 `failure-cmake_DISCOVERY_FAILED` | `cmake/SicnuCatchAddTests.cmake` | 修 probe 或一致地注册失败条目 |
| 13 | P3 | QSS Empty State and Widget Contrast Analysis | `resources/*.qss` | 复核主题对比度 |

**PR 正文给出的命令行标志警示**：`--export-catalog`、`--census-out`、`--source-root` 在 `src/cli` 中未按字面检索到（GOAL 已复核 0 命中）。真实入口必须从各测试失败输出与生成器源码核实 —— 见 §5 生成器入口表（WP-A 定稿）。

## 4. 科学配方数据日期佐证

`git log -1 --format='%h %ad' --date=short origin/master -- data/agent/scientific_recipes/` → `0deafe2b8 2026-12-16`；配方 JSON 15 个。

## 5. 生成器入口表（WP-A 定稿；Phase 0 先立骨架）

> 待填：每类一行 — 源 / 生成器 / 确切命令（从生成器源码与测试失败输出核实）/ 输出路径 / 新鲜度测试名。
> 只读子代理 #1 独立盘点中；主代理以本机复现输出交叉核对后定稿。

## 6. 本机复现记录（Phase 0 step 7）

> 待填：逐条运行 §2 中属于本 track 的测试，粘"期望 / 实际"与测试建议的再生成命令。
> 依赖 `.build/linux-dev` 配置与相关目标构建完成。

## 7. 构建记录

- configure：`cmake --preset linux-dev`（GOAL 写的 `build-dev` preset 不存在，实际开发 preset 为 `linux-dev`，CMakePresets.json 三处一致）——见 DECISIONS.md D-1。
- configure 退出码：待 configure 完成后记录。
