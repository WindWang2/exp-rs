# REVIEW_LOG — outputs-phase4-publish-convert-202612

Three independent reviews (GOAL envelope): #1 Phase-0 baseline audit, #2 adversarial,
#3 standards/spec. All read-only; findings tracked with severity + status until
P0/P1 = 0 and every P2/P3 is fixed or justified.

| # | Reviewer | Phase | Scope | Findings | Status |
| --- | --- | --- | --- | --- | --- |
| 1 | read-only subagent (or main-agent inline fallback) | 6 | 三期 OUT_OF_SCOPE 核对、归档记录结构、STAC/COG 接口、与开放 PR/04 的重叠 | pending | pending |
| 2 | read-only subagent (or main-agent inline fallback) | 6 | 对抗：冷目录路径穿越与符号链接、转换失败部分产物、KMZ/PNG 坐标与 NoData、STAC href 注入与 bbox、血缘图大数据量布局 | pending | pending |
| 3 | read-only subagent (or main-agent inline fallback) | 6 | Standards：AGENTS.md 四准则、workspace_containment、STAC 规范字段、Completion gate 逐条 | pending | pending |

(Findings tables appended in Phase 6; gate 9 = `grep -cE '\| P0 \||\| P1 \|.*open'` → 0.)

## Review #1 — 基线审计复核 (read-only subagent, 2026-12-21)

范围：三期 OUT_OF_SCOPE 四项闭环核对、归档记录结构（ArchiveLedger 字段语义/路径推导 vs D-3-2）、STAC/COG 接口只读复用、开放 PR/04 重叠、read-only 纪律。逐项核验：9 项 PASS、1 项 WARN（gh 网络不可达，以 Phase-0 `[]` 为准，Phase 8 前重查）。

**结论：无 P0/P1。**

| ID | 严重度 | 位置 | 描述 | 状态 |
| --- | --- | --- | --- | --- |
| R1-1 | P3 | .planning/…/PR_BODY.md + EVIDENCE.md | 三期四项 OUT_OF_SCOPE 的处置需在 PR_BODY「OUT_OF_SCOPE」节逐条落位（③=上游已修+复验 exit 0；④=WP A 闭环；①②=后续）；EVIDENCE 补 OUT_OF_SCOPE 节 | fixed in Phase 8（PR_BODY 终稿落位） |
| R1-2 | P3 | src/cli/CMakeLists.txt + src/geospatial/CMakeLists.txt | deviations ledger 漏记两处构建图改动（CLI 链 Sicnu::Geospatial、geospatial 注册 stac_item_writer.cpp） | fixed（DECISIONS.md 台账补两行） |
| R1-3 | P3 | src/cli/outputs_commands.cpp（projectPath 派生 vs store 派生） | CLI 台账双推导在受支持形态（.qgz/.qgs）下重合；大小写扩展/无扩展工程理论上产生孤儿台账（静默降级无归档）。建议 CLI 入口补后缀校验或 docs 记录边界 | fixed（archiveLedgerPathsForStore 补 `<base>*` glob 候选 + docs 边界记录） |

## Review #2 — 对抗审查 (read-only subagent, 2026-12-21)

范围：冷目录路径穿越与符号链接、转换失败部分产物、KMZ/PNG 坐标与 NoData、STAC href 注入与 bbox、血缘图大数据量布局。已核实无问题：路径穿越守卫（pathInside 组件级 + symlink_status）与 restore 纪律一致；世界文件源 geotransform 正确（translate 不重采样）；Float→PNG typed 拒绝；TooLarge 回滚覆盖已转换文件；href 注入不可行；geometry:null 无 bbox STAC 合法。

**结论：无 P0/P1。6×P2 + 6×P3。**

| ID | 严重度 | 位置 | 描述 | 状态 |
| --- | --- | --- | --- | --- |
| R2-1 | P2 | output_export.cpp convertStagedCopy | 转换晚段失败孤儿泄漏进发布树（pgw 写失败/building rename 失败不清理；remove source 先于 rename） | pending → fixed |
| R2-2 | P2 | output_export.cpp name-collision 分支 | renamed 未查 usedNames → POSIX rename 静默覆盖交付物 | pending → fixed |
| R2-3 | P2 | output_export.cpp KMZ 分支 | KMLSUPEROVERLAY 对非 Byte 源静默量化 + 默认 JPEG 有损 + 变换失败不报错 | pending → fixed（typed 预检 + 披露） |
| R2-4 | P2 | outputs_commands.cpp publish + stac_item_writer | Archived 记录冷字节未经验证即发布（与 export 契约不对称） | pending → fixed |
| R2-5 | P2 | stac_item_writer（经 canonicalToStacItem） | hasExtent 且 crs 无效 → bbox 以原始单位逐字写 WGS84 | pending → fixed（typed skip） |
| R2-6 | P2 | dock + lineage_graph_widget | lineage 重建 UI 线程同步执行；2,000 输出 ≈ 4,000 次 CTE + provenance 查询/事件 | fixed（onLineageRebuildTimeout 250ms 防抖，与 scheduleRefresh 同契约） |
| R2-7 | P3 | lineage_graph_widget.cpp fold 预算 | outputBudget==0 时 fold 节点仍追加 → ceiling+1；paint 无可视裁剪 | fixed（fold 仅在 outputBudget>0；paintEvent 按 event->rect() 裁剪） |
| R2-8 | P3 | output_catalog.cpp 路径反推 | 含点项目名（v1.2.qgz）下 store 反推候选失配 → agent/MCP 面静默降级 | fixed（排序 glob 候选 + docs/cli/outputs.md + mcp-resources.md 标注） |
| R2-9 | P3 | coldCopyPresent + mcp_resources | 中间组件符号链接可被跟随（末组件才拒）+ TOCTOU 无防护——既有信任模型，文档过强 | justified（信任模型已文档化：冷目录本身由用户点名信任，边界=台账记录的相对路径末组件；措辞已收敛） |
| R2-10 | P3 | mcp_resources + archivedListState | 归档读双次全文件哈希；ledger 线性扫 O(rows×page) | fixed/justified（archivedListState 复用 findArchiveEntry 双键查找；双哈希 justified——第二次哈希覆盖实际交付的字节，TOCTOU-honest，见 mcp-resources.md） |
| R2-11 | P3 | stac_item_writer | 资产复制先于 item 构建 → skip 时孤儿资产入发布树；item 文件名不入 usedNames | fixed（item 名预入 usedNames；构建/写失败路径清理已复制资产） |
| R2-12 | P3 | governance_tools asset:export | overlay 后 dest vs 冷目录检查，原 live 源目录不再查 → dest 可进受治理树（restore fail-closed 兜底） | pending → fixed（补 originalPath 检查） |

## Review #3 — Standards/Spec 审查 (read-only subagent, 2026-12-21)

范围：AGENTS.md 四准则、workspace_containment、STAC 1.0.0 必填字段、MCP 规范一致性、Completion gate 预核验、ADR 0214 一致性。四准则/surgical/read-only 纪律 PASS。

**结论：无 P0。2×P1（R3-1 href 基准、R3-5 点击跳转未落地）+ 5×P2 + 4×P3。**

| ID | 严重度 | 位置 | 描述 | 状态 |
| --- | --- | --- | --- | --- |
| R3-1 | P1 | stac_item_writer.cpp:236 + docs/ADR/测试 | Item 位于 items/ 内，asset href `./assets/x` 解析为 items/assets/x（不存在）→ 应为 `../assets/x`；测试把错误期望钉死 | pending → fixed |
| R3-5 | P1 | dock + results_panel | nodeActivated 零消费者；面板无选中/过滤 API → "点击跳转"未落地（D-4-2 承诺） | pending → fixed |
| R3-2 | P2 | stac_item_writer | Item 缺 REQUIRED `links`（无 parent/root/self） | pending → fixed |
| R3-3 | P2 | stac_mapper 经 writer | 无 geotransform 源 bbox 整个缺省（STAC 要求显式存在/ null） | pending → fixed（typed skip） |
| R3-4 | P2 | outputs_commands.cpp publish | dest 只对照选中记录目录，未对照资产根（archive 块口径） | pending → fixed |
| R3-6 | P2 | dock lambda connect | Qt::UniqueConnection 对 lambda 是 no-op → setContext 重复叠加 rebuild | pending → fixed |
| R3-11 | P2 | convertStagedCopy | 转换预算（≤120s/文件、≤2GiB）未实现未记 deviation | pending → fixed（预检+计时取消） |
| R3-7 | P3 | 代码注释 | 引用不存在的决策号 D-3-3/D-4-3 | fixed（DECISIONS.md 补录 D-3-3/D-4-3） |
| R3-8 | P3 | stac_item_writer.h | parseStacPublishManifest 无生产消费者；StacPublishAsset.format 死字段 | fixed/justified（format 死字段移除、由 fromArchive 取代；parse 函数补消费者注释，函数保留给 CLI 发布校验面） |
| R3-9 | P3 | lineage_graph_widget + dock | highlight 死变量、lambda 死捕获 this | fixed（两者皆除） |
| R3-10 | P3 | outputs_commands.cpp | publish unresolvable dest → E-6，archive 同情形 → E-2（不一致） | fixed（PUBLISH_DEST_UNRESOLVABLE → E-2，口径与 archive 一致） |
