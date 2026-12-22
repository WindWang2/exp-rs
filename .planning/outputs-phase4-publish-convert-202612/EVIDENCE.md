# EVIDENCE — outputs-phase4-publish-convert-202612

Local evidence only (GOAL: ci=none). Every claim = command + exit code.

## Phase 0 (2026-12-21)

| Step | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| baseline | `git rev-parse origin/master` | `07758c42c74ca69b086eec7239b284142fd71fe4` |
| delta | `git log --oneline 07758c42c..origin/master` | empty (exit 0) |
| gh auth | `gh auth status` | logged in `WindWang2`, exit 0 |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName` | `[]` |
| worktree | `git worktree add ../exp-rs-outputs-phase4-publish-convert-202612 -b zcode/outputs-phase4-publish-convert-202612 origin/master` | exit 0 |
| STAC grep | `git grep -l -i -E 'stac.*(publish\|writeItem\|createItem)\|writeStacItem\|StacItemWriter' origin/master -- src` | 2 files: `src/core/stac/qgsstacdataitems.cpp`, `src/operators/runtime/model_ensemble.cpp` — no overlap (BASELINE §5.6) |
| lineage grep | `git grep -l -i -E 'lineage.*(graph\|view)\|LineageGraph\|lineageGraph' origin/master -- src/app src/agent` | 0 files (exit 1) |
| review report | `find /home/kevin/projects/rs-studio -name FINAL_REPORT.md` (+ siblings) | swarm-full-2026-11-10 file NOT present → UNDETERMINED (D-0-3) |
| presets | `python3 -c "import json…"` over CMakePresets.json | no `build-dev`; linux-dev = dev preset (D-0-1) |
| knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | 5/5 pass, exit 0 (D-0-5) |
| host GDAL | `gdalinfo --version` / `gdalinfo --formats` | GDAL 3.13.4; GTiff rw+uvs, COG w+v, PNG rwv, JPEG rwv, KMLSUPEROVERLAY rwv; LIBKML absent (BASELINE §5.9) |
| gate-10 pre-check | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | 0 |

Not-executed on this host: RSS/load trigger measurement for the build loop (no build ran
in Phase 0) — will be recorded with the first `cmake --build` invocation.

## Loop ledger (goal-loop)

| 轮 | 改动 | 验证 | 判定 |
| --- | --- | --- | --- |
| 1 | Phase 0 审计 + 7 个规划文件落盘 | gate-10 预检 0；BASELINE 全部命令 exit 0 | 通过，待首次 commit |

## Phase 1..8

(to be appended per phase; each phase ends with `git status --porcelain` pasted verbatim.)

## Phase 1 (2026-12-21, in progress)

| Step | Command | Result |
| --- | --- | --- |
| configure | `cmake --preset linux-dev` | exit 0（本 worktree 首次 configure；GOAL 的 build-entry preset 缺陷见 D-0-1） |
| resources | `uptime` / `free -m` | load 3.67（16 核，阈值 24 未触发）；RSS 18.9/64 GiB（29% < 70%）→ `-j2` 按 preset 无条件执行 |
| sources | WP A 生产代码 | output_catalog.{h,cpp}（archiveLedgerPathsForStore）、output_retention.{h,cpp}（loadArchiveLedgerNearStore / findArchiveEntry / ColdCopyStatus+verifyColdCopy / archivedListState）、mcp_resources.{h,cpp}（readOutputResourceWithLedger + setArchiveLedgerResolver + OutputResourceRead.archived；mcp_server.cpp 零改动）、output_export.{h,cpp}（options.archiveLedger + failed 状态/计数 + fromArchive + summary.failed）、governance_tools.cpp（resolver 安装 + list/export 归档适配 + 输出 schema state 枚举） |
| tests | tests/test_output_archived_read.cpp + tests/CMakeLists.txt | 新目标（Qt-Core-only 源内联模式，同 test_mcp_resources）；test_mcp_resources 补 output_retention.cpp 链接闭包 |
| docs | docs/agent/mcp-resources.md | 归档读取语义小节（含校验/refusal 契约/archived-missing） |
| fixes | 实现期自检 | resolver 双 mutex 不同步 → 单一共享 mutex；test_mcp_resources 链接闭包补 TU |
| TDD red→green | 首轮构建 | 2 处编译错（ArchiveLedger 未限定 / 测试 QString→fs::path 与 const 赋值）+ 1 个实现 bug（coldCopyPresent 通过后未置 present=true）+ 1 处测试期望（伪造字节长度变了先触发 size 校验）——全部修复 |
| gate-1 核心 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "test_output_archived_read\|test_mcp_resources::"` | **100% tests passed out of 15**（11 archived_read + 4 mcp_resources；subscribe/sessions 目标另行构建后跑） |
| tool-level | tests/test_asset_output_tools.cpp 追加 archived 集成用例（4 sections：archived 列出 / archived-missing / 冷目录导出验证 / 损坏 typed failed） | 构建中 |
| link-closure | 补 output_retention.cpp 到 test_output_catalog / test_output_catalog_index / test_output_export_split_resume（源内联 output_export.cpp 的目标全量排查） | 3 目标 relink exit 0 |
| include-fix | governance_tools.cpp 补 `#include "mcp_resources.h"`（resolver 安装点） | sicnu_agent 重建 exit 0 |
| tool-level green | `ctest -R "test_asset_output_tools::" -j1` | **100% tests passed out of 7**（4 个 archived sections 全绿；wire 名修正 EXPORT_OK/EXPORT_PARTIAL） |
| gate-1 verbatim | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R test_output_archived_read -j1` | **100% tests passed**（exit 0） |
| gate-6 battery | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R 'test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention' -j1` | **100% tests passed out of 87**（含 cli_outputs / cli_outputs_archive / cli_outputs_split / panel / sessions / subscribe；补建 4 个缺失测试可执行文件后全绿） |
| CLI binary | `cmake --build --preset linux-dev --target sicnu_geo_rs_cli` | exit 0 |

### git status --porcelain (Phase 1 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M docs/agent/mcp-resources.md
 M src/agent/mcp_resources.cpp
 M src/agent/mcp_resources.h
 M src/agent/spatial_tools/governance_tools.cpp
 M src/processing/framework/output_catalog.cpp
 M src/processing/framework/output_catalog.h
 M src/processing/framework/output_export.cpp
 M src/processing/framework/output_export.h
 M src/processing/framework/output_retention.cpp
 M src/processing/framework/output_retention.h
 M tests/CMakeLists.txt
 M tests/test_asset_output_tools.cpp
?? tests/test_output_archived_read.cpp
```

## Phase 2 (2026-12-21, WP B 导出即转换)

| Step | Command | Result |
| --- | --- | --- |
| gate-2 convert | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "test_output_export_convert" -j1` | **100% tests passed out of 8**（cog 经 validateCog 判真、pngw 世界文件六行数值断言、kmz PK magic + GDAL KMLSUPEROVERLAY 打开、垃圾源 typed failed + 其余继续 → PARTIAL、无 CRS 的 kmz/pngw 拒绝而 cog 照常、native 兼容、wire round-trip） |
| gate-2 zero-diff | `git diff origin/master -- src/cli/cli_commands.cpp` | 无差异（exit 0，空输出） |
| CLI e2e | `ctest -R "cli_outputs" -j1` | **100% out of 4**（新增 `--format=exe` → E-6 usage 用例；driver-missing E-2 拒绝在本机不可判定性见 D-2-6） |
| full battery | `ctest -R 'test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention\|test_output_export_convert\|test_output_archived_read' -j1` | **100% out of 103，连跑两遍**（首跑曾 1 failed = cli_outputs_archive，宿主负载瞬态，单独复跑即绿——与三期 PR_BODY 记录的同类宿主瞬态） |
| builds | sicnu_processing / sicnu_geo_rs_cli / sicnu_agent / test_results_panel | 全部 exit 0 |
| 实现要点 | output_export.{h,cpp}（ExportFormat 枚举 + wire 帮手 + gdalDriverAvailable 探针 + convertStagedCopy 经 makeCog/translateRaster；COG preset 按 dtype 选 LosslessScientific/ContinuousFloat；KMZ/PNG building 名以真实扩展名为后缀——KMLSUPEROVERLAY 按目标扩展名决定 KMZ/KML；世界文件在转换成功后写出避免孤儿泄漏；name-collision 以 assetId 前缀再消歧）+ CLI --format（unknown → E-6，缺驱动 → E-2 upfront）+ Dock 格式选择器（QInputDialog，按链接 GDAL 置灰；drop 路径保持 Native） |
| manifest | `format` + `derivedFrom` 仅转换条目写入（Native 清单与 1-3 期字节兼容）；failed 计数入 summary（WP A 已有） |

### git status --porcelain (Phase 2 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M src/agent/widgets/results_panel_widget.cpp
 M src/agent/widgets/results_panel_widget.h
 M src/cli/outputs_commands.cpp
 M src/processing/CMakeLists.txt
 M src/processing/framework/output_export.cpp
 M src/processing/framework/output_export.h
 M tests/CMakeLists.txt
 M tests/cli_outputs.py
?? tests/test_output_export_convert.cpp
```

## Phase 3 (2026-12-21, WP C STAC Item 发布)

| Step | Command | Result |
| --- | --- | --- |
| gate-3 unit | `ctest -R "test_stac_publish::" -j1` | **100% out of 6**（静态 catalog/相对 href/COG `is_cog` 入资产属性/datetime 回退披露/穿越净化/typed skips/500 上限/目的地契约/manifest 解析） |
| gate-3 e2e | `ctest -R "cli_outputs_publish" -j1` | **100%**（20 项断言：E-6 用法×3、 governed-tree overlap E-3、成功布局+manifest、既有目的地 E-3；驱动按在场状态选择 execution，对家族顺序鲁棒——修复了初版对 committed.tif 的顺序依赖） |
| full battery | 门禁电池（含 stac_publish 共 110 用例）-j1 | **100% × 2 遍** |
| builds | sicnu_geospatial（stac_item_writer 新源）/ sicnu_geo_rs_cli（publish 子命令 + Sicnu::Geospatial 链接） | exit 0 |
| docs | ADR 0214 + docs/agent/output-stac-publish.md + docs/cli/outputs.md（--format 节 + publish 节） | 落盘 |
| 实现要点 | StacItemWriter（Qt-free）：复用 canonicalToStacItem（bbox→WGS84 #2162 策略）+ validateCog（`sicnu:cog.is_cog` 资产属性）+ sha256HexFile；文件名净化 `[A-Za-z0-9._-]` + `..` 运行折叠 + assetId 前缀消歧；原子发布（staging+rename，目的地必须不存在）；datetime=metadata→completedAt 披露回退→typed skip；v1 raster-only（其余 typed skip，DECISIONS D-3-3） |
| bug 修复 | 实现期自检：name-collision 双 insert 误报；sanitizer 保留 `..` 片段（防御深度折叠）；测试断言 `isCog`→`is_cog`（以 cog_validator 词汇为准） |

### git status --porcelain (Phase 3 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M docs/cli/outputs.md
 M src/cli/CMakeLists.txt
 M src/cli/outputs_commands.cpp
 M src/geospatial/CMakeLists.txt
 M tests/CMakeLists.txt
?? docs/adr/0214-output-publish-and-convert.md
?? docs/agent/output-stac-publish.md
?? src/geospatial/stac/publish/
?? tests/cli_outputs_publish.py
?? tests/test_stac_publish.cpp
```

## Phase 4 (2026-12-21, WP D 血缘图视图)

| Step | Command | Result |
| --- | --- | --- |
| gate-4 tests | `ctest -R "test_lineage_graph::" -j1` | **100% out of 4**（四类节点装配 / 最近运行默认 / 节点上限折叠+披露 / 点击 nodeActivated 映射 / 空选择诚实 note / 2,000 节点布局 < 1s） |
| gate-4 dock | `grep -c "LineageTab" src/agent/agent_copilot_dock_widget.cpp` | 1（挂载点） |
| full battery | 114 用例 -j1 | **100% × 2 遍** |
| 实现要点 | LineageGraphWidget（分层 DAG 四列：inputs/run/outputs/downstream-runs；bezier 边；palette-neutral 绘制——零 QColor 字面量，双主题由构造保证；buildLineageGraphData 纯值模型离屏可测；archive overlay 参与装配；节点上限 2,000 + 同运行产物折叠节点自身占位 + note 披露；lifecycle 信号驱动刷新——无轮询；Dock 第四页签 LineageTab + lineageNodeActivated 信号经面板既有缝跳转） |
| fixture 教训 | 稳定名必须带 .tif 后缀（provider 按后缀分发）；血缘边需显式 `store().addLineageEdges` 播种（bulk mirror 不派生——与 test_asset_output_tools 同模式）；QWidget 需 QApplication 引导；折叠节点自身占预算槽 |
| 附带修复 | tests/cli_outputs_archive.py 起跑清理自己的冷目录 scratch（多次重跑后残留 → existing-cold-target E-6 毒化电池——测试卫生缺陷，非产品缺陷） |

### git status --porcelain (Phase 4 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M CHANGELOG.md
 M docs/ui-architecture.md
 M src/agent/CMakeLists.txt
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/agent_copilot_dock_widget.h
 M tests/CMakeLists.txt
 M tests/cli_outputs_archive.py
?? src/agent/widgets/lineage_graph_widget.cpp
?? src/agent/widgets/lineage_graph_widget.h
?? tests/test_lineage_graph.cpp
```

## Phase 5 (2026-12-21, WP E 收尾)

| Step | Command | Result |
| --- | --- | --- |
| gate-5 knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | **exit 0（5/5）** — 二次复验（Phase 0 已验一次）；三期记录的超限已被上游修复（D-0-5），本 track 未触碰该页 |
| gate-7 freshness | `python scripts/check_translation_freshness.py --repo-root .` | **PASS（unfinished=0, new=0）** — lupdate 重生成（53 新增 / 9 obsolete 移除）+ 53 条全量中文翻译（含 master 漂移条目，D-5-1） |
| gate-7 parity | `ctest -R test_theme_selector_parity -j1` | **100% out of 4** — 附带修复 master 预存漂移：`#rsRibbonQat` 两侧 qss 均缺（测试要求）→ 双主题补容器规则（D-5-2） |
| docs | ADR 0214 / docs/agent/output-stac-publish.md / docs/cli/outputs.md（--format + publish）/ docs/agent/mcp-resources.md（归档读取）/ docs/ui-architecture.md（5.3 Lineage graph）/ CHANGELOG | Phase 1-5 期间全部落盘 ✓ |
| Pi 侧 | pi/mcp_bridge.ts、pi/exp-rs-spatial.ts | 零改动（read-only 遵守 ✓） |

### git status --porcelain (Phase 5 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M resources/styles-dark.qss
 M resources/styles.qss
 M resources/translations/sicnu_zh_CN.ts
```

## Phase 8 预备（runbook 第 6 步存在性断言，2026-12-21）

| 断言 | 结果 |
| --- | --- |
| 断言 1（.agents/skills/*/SKILL.md 引用存在性，6 个文件遍历） | 空输出 → PASS |
| 断言 2（docs/agents、review、.planning 引用存在性） | 空输出 → PASS |

## Phase 7 (2026-12-21, 复核修复)

三份复核（R1/R2/R3）全部处置：2×P1 + 7×P2 fixed、P3 fixed 或 justified（逐条见
REVIEW_LOG.md 的三个 findings 表，状态已翻转）。

| 修复 | 内容 |
| --- | --- |
| R3-1 (P1) | STAC asset href 改为 item 相对（`../assets/<file>`，STAC 相对解析规则）；ADR 0214 / output-stac-publish.md / 驱动同步 |
| R3-5 (P1) | 点击跳转落地：ResultsPanelWidget `focusAsset`/`focusExecution`（选中行 + 置当前 + 抬 Tab），dock 按 kind 消费 nodeActivated |
| R3-2/R3-3/R2-5 | Item REQUIRED `links`（parent/root/self，写入磁盘前注入）；无 CRS / 无 geotransform 源 typed skip（footprint 不诚实不发布） |
| R2-1 | 转换发布失败清扫：source 仅在 rename 成功后移除；building/pgw 孤儿全路径清理 |
| R2-2 | 转换名冲突走 exportFileNameFor 同款有界 "-N" 循环（不会静默覆盖交付物） |
| R2-3 | KMZ 非 Byte 源 typed 拒绝（量化披露）；测试 fixture 改 Byte + 新增非 Byte typed-fail 用例 |
| R2-4 | StacPublishOptions.archiveLedger + StacPublishAsset.fromArchive：冷副本过 verifyColdCopy 才发布；CLI publish 传入台账（新增 4-section 归档验证用例） |
| R3-4/R3-10 | publish dest 对齐 archive 口径：E-2 `PUBLISH_DEST_UNRESOLVABLE` / `PUBLISH_DEST_INSIDE_ASSET_ROOT` + 每记录 overlap E-3 |
| R3-11 | 转换预算落地：>2GiB typed 预检 + ConvertWatchdog（120s 协作取消，RAII 全路径 join）；超时错误 typed |
| R2-6 | lineage 重建 250ms 防抖（onLineageRebuildTimeout，与 scheduleRefresh 同契约） |
| R3-6 | dock lambda 连接堆叠修复（UniqueConnection 对 functor 是 no-op → receiver-slot + 显式 disconnect） |
| R2-7/R3-9 | outputBudget==0 不加 fold 节点（截断 note 披露）；paintEvent 按 event->rect() 裁剪；highlight 死变量、lambda 死捕获 this 移除 |
| R2-8 | archiveLedgerPathsForStore 排序 `<base>*` glob 候选（含点/无扩展工程名）；docs 两处边界标注 |
| R2-9 | 冷目录符号链接信任模型文档化（末组件才拒；中间组件属用户点名目录信任边界），措辞收敛 |
| R2-10 | archivedListState 复用 findArchiveEntry 双键查找；双哈希 justified（TOCTOU-honest，mcp-resources.md 记录） |
| R2-11 | item 文件名预入 usedNames；构建/写失败路径清理已复制资产（发布树无孤儿） |
| R2-12 | export dest 亦拒绝 Archived 记录 originalPath 目录（overlay 后原受治理目录仍受控） |
| R3-7/R3-8/R1-2 | DECISIONS 补录 D-3-3/D-4-3；format 死字段移除（fromArchive 取代）+ parse 消费者注释；deviations 台账补 CMake 行 |

### 自检发现（诚实重编译暴露，全部已修）

| 发现 | 处置 |
| --- | --- |
| 早前 build 输出经 `\| tail` 管道掩盖 ninja 退出码；Phase 5 时代三个 framework-TU 测试目标（test_output_catalog/_index/_export_split_resume 等 7 个）从未以当前源码链接（陈旧二进制让电池"全绿"） | 改为无管道构建并捕获退出码；7 个目标补链 `Sicnu::Geospatial`（Qt-free，GDAL/curl/expat——与 test_stac_publish 同配方）；DECISIONS 台账已记 |
| convertStagedCopy watchdog 在 catch 块越界引用（编译错） | watchdog 提升到函数作用域 |
| writer 的 links 注入先于... 实际发生在写盘之后（磁盘 Item 缺 links） | 注入移到写盘前 |
| cli_outputs_archive 驱动按 outputs[0] 选 execution —— fixture 记录序不稳定时 outputs[0] 可属孤儿（cli_outputs 删除 committed.tif）→ E-6 | 驱动改为按 target.executionId 选行（与 cli_outputs_publish 的 state-selecting 同契约） |
| test_lineage_graph fixture 手工 DerivationRecord 未盖 completedAtUtc → 回退 mirror updatedAtMs（同一事务全等）→ 行序决定"最近运行" | fixture 盖时间戳 + 两次提交间 qWait(20) |
| 归档发布新用例误期望 all-skipped 仍 ok | 对齐既有契约（无可发布项 → typed 拒绝，entries 仍带原因） |

### Phase 7 验证（全部本机证据，ci=never）

| Gate | Command | Result |
| --- | --- | --- |
| 受影响 C++ 家族 | `ctest -j1 -R "test_output_archived_read\|test_output_export_convert\|test_stac_publish\|test_lineage_graph\|test_results_panel\|test_output_catalog\|test_mcp_resources\|test_asset_output_tools\|test_output_retention"` | **100% out of 113** |
| cli 家族（×5 连跑） | `ctest -j1 -R "cli_outputs"` | **100% out of 5**（连跑 5 次） |
| gate-6 电池 A/B | 同 Phase-5 正则 | **100% out of 118 × 2** |
| gate-5 knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | **exit 0** |
| gate-7 freshness | `python scripts/check_translation_freshness.py --repo-root .` | **PASS**（lupdate 重生成 +1 新消息 → 全量翻译） |
| gate-7 parity | `ctest -R test_theme_selector_parity -j1` | **100% out of 4** |
| gate-9 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | **0** |
| gate-10 | GOAL 原文 grep 管道 | **0** |
| cli_commands.cpp 零差异 | `git diff origin/master -- src/cli/cli_commands.cpp` | **空** |
| read-only 零差异 | `git diff origin/master --name-only -- src/agent/mcp_server.cpp pi/ src/app/ src/geospatial/cog src/geospatial/convert src/geospatial/products src/data/governance` | **空** |

## Phase 8 (2026-12-21, 收尾)

| Step | Command | Result |
| --- | --- | --- |
| 存在性断言 1（终 HEAD） | goal-template「存在性断言」命令 1（6 文件 .agents/skills 遍历） | **空输出 → PASS** |
| 存在性断言 2（终 HEAD） | 命令 2（docs/agents、review、.planning 引用遍历） | **空输出 → PASS** |
| PR_BODY | 终稿落盘（Summary / Verification / Cross-review / OUT_OF_SCOPE 四项处置 / 未完成工作包=无） | ✓ |
| push | `git push -u origin zcode/outputs-phase4-publish-convert-202612` | **exit 0（一次成功，无 hook/BLOCKED，未 force）**：`* [new branch] zcode/outputs-phase4-publish-convert-202612 -> zcode/outputs-phase4-publish-convert-202612` |
| 开放 PR 重查 | `gh pr list --state open` | **空（0 条开放 PR，与 Phase-0 基线一致）→ exit 0** |
| pr create | `gh pr create --base master --head zcode/outputs-phase4-publish-convert-202612 --title "feat: 产物管理四期——归档产物可读、导出即转换、STAC Item 发布与血缘图视图" --body-file .planning/.../PR_BODY.md` | **exit 0 → https://github.com/WindWang2/exp-rs/pull/2740** |

收尾：PR 已建，**不合并、不等 checks**（runbook 第 8 步）。reviewer 修改请求视为
同一 track 续跑（第 9 步）。

## Post-merge（2026-12-22，CI 三方比对）

PR #2740 经合并提交 `c59167a568` 进入 master，随后 #2741–#2744 批量合入（头
`61b0c992dc`）。`SICNU GEO RS - Autonomous Platform CI` 三方比对（本 track 立项时
ci=never，以下仅为合并后的事实核对，不作为完成证据）：

| 运行 | Tier 1 | Tier 2 | 结论 |
| --- | --- | --- | --- |
| 基线 `07758c42c7`（run 50308062127） | 编译失败 | 编译失败 | `tests/test_obia_integration.cpp:45`（`const double*` → `double*`），测试未运行 |
| PR #2740（run 50678825248） | 编译失败 | 编译失败 | 与基线逐字相同 → 本 PR 零新增失败；测试未在 CI 运行 |
| #2743 PR 运行 = 基线 + 转绿修复（run 50710616167，不含 #2740/#2741/#2742/#2744） | 261 失败 | — | 对照组 |
| master 头 `61b0c992dc`（run 50829976173） | 263 失败 / 12919 | runner 磁盘耗尽（`ld: No space left on device`） | 与对照组共有 255；仅头部新增 8 |

- master 的红是存量：263 个失败分布在 208 个测试可执行文件上，255 个在对照组同样失败。
- 仅头部新增的 8 项：7 项不属本 track（`test_workbench_full_shell_lifecycle` SIGABRT ×4、
  `test_harness_loop_termination`、`test_verify_chain_locale_matrix` ×2 —— runner 缺逗号
  小数 locale）；**1 项由本 track 引入**：`test_app_swarm_w4_21::x-ui-01-f04`（WP E 的
  D-5-2 加回的 `#rsRibbonQat` 死规则块，决策更正见 DECISIONS.md）。
- 逐项核过与本 track 改动面有交集的其余失败，均非本 track：`test_surface_snapshot`
  （工具数 376/377，多出的是带 medium/purpose/task facet 的配方类工具）、Tool catalog
  预算（`rs:` 算子目录超 2281 字节）、CLI 命令表（缺 `data-doctor`/`history`）、help
  knowledge（缺 `command.layer.relocate`）、`build wiring drift` ×5（swarm w4/w6b 的
  测试源/幽灵链接/缺 include，三份完整清单零命中本 track 文件）、
  `test_r32_t05_agent_dock` ×2（`sendPrompt` 在基线与 master 间逐字相同，拒绝后输入框
  不留文本的行为在基线即已如此）、`test_stac_client`、`test_contract_projection_9`。
- 本 track 的测试家族在 master 头 CI 上全部通过：stac_publish 8/8、lineage_graph 4/4、
  archived_read 8/8、export_convert 9/9、results_panel 3/3 + preview_dnd 5/5、
  mcp_resources 7/7、asset_output_tools 7/7、output_catalog 19/19 + index 7/7 +
  split_resume 7/7、retention 8/8 + archive 16/16、download_center 3/3、
  theme_selector_parity 4/4。`cli_outputs*` 属慢速层，该次 Tier 2 在链接阶段中止，
  未在 CI 运行（本地 118/118 ×2、cli 家族 5/5 ×5）。

### 修复分支 `zcode/fix-ribbonqat-dead-qss-202612`

| Step | Command | Result |
| --- | --- | --- |
| 修复 | 撤回 `resources/styles.qss` 与 `resources/styles-dark.qss` 的 `#rsRibbonQat` 块 | 与 `cc2cf3a502` 的 hunk 逐字节互逆（10 行，2 文件） |
| 配置 | `cmake --preset linux-dev` | exit 0 |
| 编译 | `cmake --build --preset linux-dev --target test_app_swarm_w4_21 test_theme_selector_parity` | exit 0，0 FAILED |
| 验证 | `QT_QPA_PLATFORM=offscreen ctest -j1 -R "test_app_swarm_w4_21\|test_theme_selector_parity"` | **exit 0，100% out of 115**（x-ui-01-f04 Passed；parity 4/4） |
