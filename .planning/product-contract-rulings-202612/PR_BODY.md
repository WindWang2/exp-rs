# fix(contracts): 产品契约裁决清单 —— 台账中 13 条待裁决条目的收口（ADR 0224）

**未使用 CI，验收全部来自本地命令**（`ctest` 定向目标 + `scripts/local-gate.sh --fast` 的实际退出码；不读取任何远端运行结果或 PR 检查状态）。PR 只创建、不合并——最终裁决权在维护者。

**本地门禁如实声明**：`local-gate.sh --fast` → **exit 1**，7 步中 6 步 PASS（configure / build / ctest 25 matched / node 162 tests 0 fail / words / github），唯一红步 **translations**（17 个问题）。其中 **14 个在本分支基线上就已存在**（master 自身在该步为红），**3 个是本 PR 新增的 `tr()` 字符串**（`QgisDesktopWindow` "Slow autosave writes: …"、"Autosave writes are within budget again: …"；`QgsClipboard` "%1 feature(s) could not be projected …"）。`resources/translations/**` 为本 track 只读（归属翻译 track 02），故这 3 条随 .ts 更新移交，未使用 `--skip` 掩盖。明细见 EVIDENCE.md "Final verification"。

## 产品裁决清单（13 行）

| # | 编号 | 状态 | 行为用例（本机通过） | 对外可见的变化 |
| --- | --- | --- | --- | --- |
| 1 | EN-29-F09 | implemented-as-default | `test_contract_rulings_w1_data::EN-29-F09 a failed live snapshot refuses the save typed and closes the store` | live 快照失败/节扫描不完整 → 保存拒绝（`lastSaveFailure()` 带"重建索引"恢复提示，按原因分型）并关店；部分文档不进降级守卫缓存 |
| 2 | X-EN-06-F15 | implemented-as-default | `test_contract_rulings_w1_data::X-EN-06-F15 auth-less descriptors keep the legacy URL-level identity, auth-bearing ones split by credential` | 仅非空 `authConfigId` 纳入 SourceKey 与持久化去重串；无认证身份逐字节不变（零迁移），有认证的按认证身份拆分 |
| 3 | EN-20-F11 | implemented-as-default | `test_contract_rulings_w1_wms::EN-20-F11 an oversized GetFeatureInfo answer is aborted at the receive-stage cap`（+ GetMap 推导帽源级钉） | FeatureInfo 新增 64 MiB receive 帽+abort（覆盖 redirect hop）；GetMap 推导帽 w×h×4×2（floor 256 MiB）；GetLegend/GetTile 保持既有帽 |
| 4 | EN-23-F07 | implemented-as-default | `test_contract_rulings_w1_python::EN-23-F07 a refused spawn reports the typed SpawnFailed outcome and keeps the synchronous bound` | 同步契约保留（kStartWaitMs）；`lastStartOutcome()`/`lastStartError()` 类型化报告每次尝试 |
| 5 | EN-23-F10 | implemented-as-default | `test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate`（脚本化 ctest，nm 0 命中） | opt-in 嵌入通道保留为显式白名单例外；默认构建宿主可执行文件无 `Py_Initialize` 符号（门禁固化） |
| 6 | EN-24-F04 | implemented-as-default | `test_contract_rulings_w1_python::EN-24-F04 the plugin execute boundary validates against the declared schema before running the operator` | 声明界（schema minimum/maximum）在插件执行边界先校验；越界类型化拒绝；插件 clamp 保留为纵深 |
| 7 | EN-16-P3-10 | implemented-as-default | `test_contract_rulings_w1_geo::EN-16-P3-10 an open-phase transport failure reports the unreachable badge, not fail`（+ 可达源负例 `…a structural open failure on a reachable origin stays fail, never unreachable`） | open 阶段失败按**类型化重探测**分类（64 KiB ranged GET，同预算同策略）：传输类失败/HTTP 错误 → unreachable（reason 命名 open 阶段与类型化原因）；可达源上的结构失败保持 OpenFailed→fail。不读 GDAL 错误文本（`/vsicurl/` 路径名会被误当传输证据） |
| 8 | EN-17-F07 | implemented-as-default | `test_contract_rulings_w1_geo::EN-17-F07 an authority-less WKT keeps the cube valid and mixes are refused, never guessed` | authority-less WKT 参与协商（语义键），cube 保持 valid 且 CrsInfo 保留 WKT；labeled/unlabeled 混合类型化拒绝 |
| 9 | EN-17-F08 | implemented-as-default | `test_contract_rulings_w1_geo::EN-17-F08 the descriptor round-trips exactly and the export variant masks only the path` | toJson 往返保真不变；新增 `toExportJson()`（仅 path 换脱敏 display 形态） |
| 10 | EN-18-F04 | implemented-as-default | `test_contract_rulings_w1_geo::EN-18-F04 a handle whose latched size belongs to a superseded generation fails typed` | latched size 属被取代 generation 的句柄 Read/Seek_END 类型化失败；未锁 size 句柄保留有界 adoption/restart |
| 11 | UI3-02-F06 | implemented-as-default | `test_contract_rulings_w1_app::UI3-02-F06 an untransformable feature is skipped and reported, the rest pastes` | 不可变换要素跳过（绝不静默写入错误坐标系）；跳过数经 message bar + message log 报告；剪贴板保留完整源集；契约文档 `docs/ui-architecture.md` §14.1 |
| 12 | UI3-02-F13 | implemented-as-default | `test_contract_rulings_w1_app::UI3-02-F13 the autosave backoff grows with over-budget writes, caps at 8x, and returns after two in-budget writes`（+ 接线源级钉 `…the autosave tick and the sidecar write are wired to the backoff`） | 自适应退避：×2 步进、硬上限 8×配置值且不低于配置值、连续两次预算内回归；tick 按有效间隔调度、每次写回灌退避、每次偏离/回归通知用户；配置键不变 |
| 13 | cn_products 别名层 | implemented-as-default | `test_contract_rulings_w1_geo::cn_products band aliases: local numbering resolves to official roles, unknown numbers degrade` | 常量别名表（MUX 1–4→B5–B8、WFI 1–4→B13–B16；来源注明、可随官方文档修订）；未知编号降级 unknown note；`isAliasRow` 保证注册表回退 band 清单只含官方行 |

`blocked-by-*` 合计：**0 行**。

## 偏离预选（implemented-as-other）

无 — 13 条全部按预选默认读法实现。以下为**预选读法内部的边界记录**（非读法切换）：

| 条目 | 边界 | 原因 |
| --- | --- | --- |
| #1 | serializer 侧的即时拒绝（`DataProjectSerializer::write` 中拒绝部分文档）不在本 track 写入范围 | 该文件不在 write scope；in-scope 契约已覆盖 saveStoreAs 拒绝+关店+typed 错误与部分文档缓存隔离，见 ADR 0224 #1 边界注记 |
| #3 | GetTile 的 receive 帽在共享 core 管理器（`src/core/qgstiledownloadmanager.cpp`，64 MiB 固定）保持现状 | `src/core` 只读；推导帽重写记为后续 track |
| #5 | 门禁为脚本化 ctest（nm 扫描默认构建产物），Linux-only 注册 | 符号扫描依赖 binutils；Windows 走 `scripts/build.ps1` 链路另议 |
| #13 | **只读范围的最小守卫**：`src/processing/algorithms/satellite_products.cpp` 注册表回退 band 清单循环加了 6 行 `isAliasRow` 跳过（该目录归属 track 01，本 track 只读） | review #2 F3（P1）强制：别名行只用于角色查找，若不跳过，无清单的 CBERS sidecar 会把本地别名与官方编号一起枚举到同一 TIFF——这是裁决未授权的回归。仅此 6 行，无其他改动；DECISIONS D-13。请 track 01 知悉（先合入者为准） |
| #9 / 门禁 | `local-gate --fast` 的 translations 步为红（见顶部声明）：14 个既有 + 3 个本 PR 新增 `tr()` 字符串 | `resources/translations/**` 归属翻译 track 02，本 track 只读；3 条字符串随 `.ts` 更新移交 |

## 旧断言 → 新断言（对应裁决编号）

| 旧断言 | 新断言 | 裁决 |
| --- | --- | --- |
| `test_data_manager.cpp` "Source identity excludes authentication binding"：不同 authConfigId 的 `sourceKey()` 相等 | "Source identity splits by auth binding"：不同非空 authConfigId 的 key 不等；无认证身份保持相等 | #2 |
| `test_data_manager.cpp` "Registering the same source reuses one asset…"：重复请求携带**不同** authConfigId 仍期望复用同一资产 | "同一来源"保持无认证描述符以验证复用；不同非空 auth 绑定 → 第二个资产（不复用） | #2 |
| `test_data_source_providers.cpp` "different auth bindings still deduplicates"（`secondResult.assetId == firstResult.assetId`） | 不同 auth 绑定为不同资产（不 dedup）；相同 auth 绑定仍 dedup | #2 |
| `test_cn_product_families11.cpp` MUX 波段表 `table.bands.size() == 4` | 8 行 = 4 官方行 + 4 别名行（`isAliasRow` 计数 4；本地 B1→官方 B5 blue、B4→B8 nir） | #13 |
| `test_a2_w2.cpp` UI3-02-F06 源级钉：`++failedTransforms;`、"pasting untransformed geometry"、`if ( failedTransforms > 0 )` | `++skippedTransforms;`、"feature skipped"、`featureList.erase( iter )`、message bar + message log 双报告 | #11 |

## 新增 / 修改的测试目标

| 目标 | 类型 |
| --- | --- |
| `test_contract_rulings_w1_data` | 新增（Catch2，`TEST_PREFIX` 注册） |
| `test_contract_rulings_w1_wms` | 新增（Catch2） |
| `test_contract_rulings_w1_python` | 新增（Catch2 + 脚本化符号门禁 add_test） |
| `test_contract_rulings_w1_geo` | 新增（Catch2，SKIP_RETURN_CODE 77 离线守卫） |
| `test_contract_rulings_w1_app` | 新增（Catch2，链接 shell） |
| `test_data_manager` / `test_data_source_providers` / `test_a2_w2` / `test_cn_product_families11` | 断言翻新（见上表） |

## 范围外发现（OUT_OF_SCOPE）

- UI3-02-F13 (c)：后台快照写 — 需要线程安全的项目快照设计（台账原路由：session/autosave 产品 track）。
- #8 的 OSRIsSame 等价管线（labeled ↔ unlabeled 放宽）需要 `Crs` API 扩展；离线镜像索引仅存 authid（WKT 语义比较只覆盖 probed 路径）。
- #9 的导出面接线（query_planner describe staging → toExportJson）。
- #1 的 serializer 即时拒绝。
- P0：无。
