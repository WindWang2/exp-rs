## 概述

处置 OCR 全项目深审（#2861）P2/P3 三张清单（#2855 agent / #2857 app / #2858 vendored）中
从未被 2026-12-20 以来任何已合入 PR 提及的 **39 条**（内嵌清单，逐字见
`.planning/p2p3-inline-a-agent-app-vendored-202612/GOAL.md`）。分支基线
`origin/master = 08653f39d8`（2026-12-29，含 #3019）。

**处置统计：fixed 13 · already-fixed 24 · wontfix-with-reason 1 · needs-product-track 1**
（deferred 0；`deferred-*` + `needs-product-track` = 1 ≤ 8）。

要点：

- **24 条 already-fixed**：Phase 0 对 HEAD 逐一核对发现，上一批 swarm PR（#3004–#3012 及更早的
  review-swarm shard）已修掉带注释守卫的多数条目（getentropy 熵源、16 MiB 下载历史上限、PROJ 9.2
  条件编译、CRS 同步空列表守卫、QObjectUniquePtr 自赋值守卫等），但从未在清单上销账。本 track
  为每条补钉住测试（行为级优先，无法确定性驱动的用源契约钉并注明），防止回归。
- **13 条真修**（最小守卫 / 错误传播修复，逐条见下表）。其中两处是**行为级钉住抓到的部分修复**：
  VD-04-F02（前一批只挡住 long-long cast 域，极负精度仍输出 "nan"）与 AG3-01-F05（前一批只挡
  非字符串元素，显式空串 tag 仍全匹配）。
- **AG3-02-F06 的范围裁决**：清单点名四个面；只有 `spatial:raster_inspect` / `spatial:vector_inspect`
  被下放到 QtConcurrent（两个纯路径 GDAL/OGR 工具，结果文档逐字段不变）。`asset:export` **不下放**
  ——其 `execute()` 读主线程 `DataManager` / `WorkspaceService`，下放即违反线程亲和；
  `spatial:geometric_registration` 本就经 dispatcher→TaskCenter 执行、不经过该分支。下放附带两项
  对等保障：worker 异常转换为内联路径同款 `native_dispatch_error`；析构排空在途调用（对齐
  `OutputPreviewWidget` 记录的 libgdal exit-139 教训）。
- **wontfix-with-reason（UI3-03-F04）**：`runMagicWandAt` 是 W4-23 台账记载的留待接线集成缝
  （拟接 main_window_view.cpp canvas 点击，该文件不在本 track 写范围）；git grep 证实仅 tests 调用。
- **needs-product-track（UI3-02-F13）**：autosave 离线化与保持同步两种读法并存（QgsProject::write
  线程亲和），见 DECISIONS.md D9。
- **vendored 约定**：仓库此前对本地修改 vendored QGIS 无统一标注（`gh pr diff 3006` 验证：无前缀、
  无补丁清单）；本 track 按 GOAL defaults 新增 `// exp-rs <清单编号>: <一句话原因>` 标注于每个
  vendored 改动块上方。vendored 改动仅两文件：`src/core/pal/feature.cpp`（空几何守卫）与
  `src/core/qgis.h`（负精度守卫）。

**回归测试**：新增 3 个测试目标（37 个用例，用例名全部含清单编号）：
`test_a1_w2`（A1，12）/ `test_a2_w2`（A2，11）/ `test_a3_w2`（A3，14）。

**未使用 CI，验收全部来自本地命令**（定向 `ctest -R` + `scripts/local-gate.sh --fast`）；
证据与退出码见 `.planning/p2p3-inline-a-agent-app-vendored-202612/EVIDENCE.md`。

## 分条明细

| 编号 | 级别 | 位置 | 状态 | 说明 / 证据 |
|---|---|---|---|---|
| AG3-01-F05 | P2 | `src/agent/harness/tool_shortlist.cpp` | fixed | `test_a1_w2::AG3-01-F05`（行为级）。前一批（4251cf9ca7）只挡了非字符串元素；显式 `""` 经 `scoreCandidate` 的 `find("")` 仍全匹配。本 track 在 `boundedFilter` 单一收口点丢弃空白条目（同治 tags/families） |
| AG3-01-F06 | P2 | `src/agent/harness/context_checkpoint.cpp` | already-fixed | `test_a1_w2::AG3-01-F06`（行为级：object 型 path / string 型 revision → stale-by-construction，无 LogicError）。HEAD `stalenessReport` 已带 isObject/isString/isIntegral 守卫 |
| AG3-02-F02 | P2 | `src/agent_ops/task_center_executor.cpp` | already-fixed | `test_a1_w2::AG3-02-F02`（源契约钉 #2312 AG-13-F01 仲裁分支：row 消失后由 job snapshot 判 Succeeded/Cancelled/Failed，job 记录也消失才 TASK_NOT_FOUND） |
| AG3-02-F03 | P2 | `src/agent/spatial_tools/sample_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F03`（行为级：fields[] 含数字/对象元素 → typed INVALID_PARAMETER，无异常逃逸） |
| AG3-02-F04 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F04`（行为级：[700,500,600] 与 [500,500,600] → continuum_valid=false；严格递增对照为 true） |
| AG3-02-F05 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F05`（行为级：WAVELENGTH=0.66 + WAVELENGTH_UNITS=um → 660 nm） |
| AG3-02-F06 | P2 | `src/agent/runtime/agent_tool_host.cpp` | fixed | `test_a1_w2::AG3-02-F06`（源契约）。`spatial:raster_inspect` / `spatial:vector_inspect` 改经 QtConcurrent 下放（与 python-approval 快照同惯用法），结果文档逐字段不变；worker 异常转换为内联路径同款 `native_dispatch_error`；析构排空在途调用（libgdal exit-139 对等）。`asset:export` **不下放**——其 execute() 读主线程 DataManager/WorkspaceService；`geometric_registration` 本就走 dispatcher→TaskCenter |
| AG3-02-F07 | P2 | `src/agent/widgets/download_center_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F07`（源契约钉：16 MiB 字节上限 + schema fail-closed + 条数上限） |
| AG3-02-F08 | P2 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F08`（源契约钉：析构 waitForFinished 排空 thumbnail） |
| AG3-02-F09 | P2 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F09`（源契约钉：±inf 种子 + 非有限跳过） |
| AG3-02-F10 | P2 | `src/agent_ops/repair_approval.cpp` | already-fixed | `test_a1_w2::AG3-02-F10`（行为级：同参两次铸发 nonce 必异且均可通过 MAC 校验；熵源 getentropy） |
| AG3-02-F12 | P2 | `src/agent/tool_catalog/agent_tool_catalog.cpp` | fixed | `test_a1_w2::AG3-02-F12`（行为级：ANY-of 单调性 {optical} ⊆ {optical,sar}）。schema 文本与 host 层（AG3-02-F11 注释）均定义 ANY-of，仅 matcher 为 AND |
| UI3-02-F05 | P2 | `src/app/shell/workflow_session_controller.cpp` | already-fixed | `test_a2_w2::UI3-02-F05`（源契约钉：commit 失败 → failed/setFailed 早退，先于 success） |
| UI3-02-F06 | P2 | `src/app/qgsclipboard.cpp` | fixed | `test_a2_w2::UI3-02-F06`（源契约钉）。转换失败计数经 messageBar Warning 上报；#2316 的降级粘贴语义保留，不再静默错位 |
| UI3-02-F09 | P2 | `src/app/obia/rs_obia_operator_adapter.cpp` | already-fixed | `test_a2_w2::UI3-02-F09`（源契约钉：坏表头 / 截断行 / 非数值非有限 三类 typed error） |
| UI3-02-F12 | P2 | `src/app/main_window.cpp` | fixed | `test_a2_w2::UI3-02-F12`（源契约钉）。catalog 嵌入失败由 qWarning-only 改走 `notifyAutosaveIssue`（日志 + 通知中心） |
| UI3-02-F13 | P2 | `src/app/main_window.cpp` | needs-product-track | 读法 A = autosave 保持 GUI 线程同步（QgsProject::write 与 layer/provider 线程亲和，以停顿换一致性）；读法 B = 离线化（需 project-write 序列化器重构 + 线程亲和审计）。无法判定哪侧正确 → 两读法并存（DECISIONS D9） |
| UI3-02-F15 | P2 | `src/app/session/crash_record.cpp` | fixed | `test_a2_w2::UI3-02-F15`（行为级：40×2 KiB 通知 → 片段 < 32 KiB、嵌入后可解析、保留最新且有序）。字节截断改为条目级收缩，片段按构造良构 |
| UI3-02-F16 | P2 | `src/app/session/recovery_dialog.cpp` | fixed | `test_a2_w2::UI3-02-F16`（源契约钉）。copy-fail 与 publish-catch 两分支均检查 staged 清理结果，失败即 qWarning |
| UI3-02-F17 | P2 | `src/app/qgis_app_facade.cpp` | already-fixed | `test_a2_w2::UI3-02-F17`（源契约钉：rollBack 失败 → MessageBar Critical） |
| UI3-03-F02 | P2 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | `test_a2_w2::UI3-03-F02`（源契约钉）。`m_requestEpoch` → `shared_ptr<atomic>`：worker 按值捕获计数器、不再解引用 widget，消除 QPointer 检查后析构的 UAF 窗口；GUI 闭包判定不变 |
| UI3-03-F03 | P2 | `src/app/workbench/georef_dual_window.cpp` | fixed | `test_a2_w2::UI3-03-F03`（源契约钉）。每次 enable 重设 base/compare 层（重载图层后 swipe 显示新层而非悬垂旧层） |
| UI3-03-F04 | P2 | `src/app/workbench/classification_studio_widget.cpp` | wontfix-with-reason | `runMagicWandAt` 全仓仅 tests 调用（git grep：定义 + 头 + `tests/test_classification_studio_widget.cpp` 三处）；`.planning/issues-sweep-20261206/ledgers/W4-23.jsonl` 记其为留待接线的集成缝（拟接 main_window_view.cpp canvas 点击，非本 track 写范围）。删除 ~20 行死代码的收益 < 移除已记录集成缝的风险（DECISIONS D10） |
| UI3-03-F05 | P2 | `src/app/widgets/cross_section_widget.cpp` | fixed | `test_a2_w2::UI3-03-F05`（源契约钉）。采样数在 double 域封顶后再窄化，ceil > INT_MAX 不再 UB |
| UI3-03-F06 | P2 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | `test_a2_w2::UI3-03-F06`（源契约钉）。bbox floor/ceil 在 double 域 clamp 后再窄化 |
| VD-01-F01 | P2 | `src/core/pal/feature.cpp` | fixed | `test_a3_w2::VD-01-F01`（源契约钉）。exp-rs 守卫：坐标数组空 → 无候选（空 GEOS_POINT 直访 x[0]/y[0] 的 UB 消除） |
| VD-01-F02 | P2 | `src/core/pal/geomfunction.cpp` | already-fixed | `test_a3_w2::VD-01-F02`（行为级：共线四边形 reorder 返回 false，无越界） |
| VD-02-F01 | P2 | `src/core/plugin_host.cpp` | already-fixed | `test_a3_w2::VD-02-F01`（源契约钉：同名即 reportPluginFailure + false，不覆盖属主条目） |
| VD-02-F02 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | `test_a3_w2::VD-02-F02`（源契约钉：PJ_TYPE_DERIVED_PROJECTED_CRS 的三处使用均在 `PROJ_VERSION ≥ 9.2` 条件内） |
| VD-02-F03 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | `test_a3_w2::VD-02-F03`（源契约钉：codesQueryFailed → 跳过该 authority，不删 tbl_srs） |
| VD-04-F01 | P2 | `src/core/qobjectuniqueptr.h` | already-fixed | `test_a3_w2::VD-04-F01`（行为级：reset/operator= 自赋值后对象存活、不 double delete） |
| VD-04-F02 | P2 | `src/core/qgis.h` | fixed | `test_a3_w2::VD-04-F02`（行为级）。前一批（test_core_swarm_w5_01 只钉 `1e19,-3` 的 long-long 域）未覆盖极负精度：`-INT_MIN` 一元取负 UB、`pow(10,巨值)=inf` 致 `0*inf=NaN` 输出 "nan"。本 track 在 double 域取负并封顶指数（exp-rs 标注）；precision ∈ [-300,-1] 输出逐位不变 |
| VD-05-F03 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | `test_a3_w2::VD-05-F03`（源契约钉：每条编辑路径恰一次 loadHtml——setUrl 内部加载则 stub 不加载；setHtml 不加载则 stub 加载）。指控与 096194d98c 之前的旧版相符 |
| VD-05-F04 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | `test_a3_w2::VD-05-F04`（源契约钉：Manual/Url radio 槽尾部同步 enabled） |
| VD-07-F01 | P2 | `src/gui/vector/qgsvectorlayerproperties.cpp` | already-fixed | `test_a3_w2::VD-07-F01`（源契约钉："first style is not exempt" + 全样式 exists 避撞） |
| VD-09-F04 | P2 | `src/core/textrenderer/qgstextrenderer.cpp` | already-fixed | `test_a3_w2::VD-09-F04`（源契约钉：null clone → break，先于 startRender） |
| VD-09-F07 | P2 | `src/core/vectortile/qgsvectortileutils.cpp` | already-fixed | `test_a3_w2::VD-09-F07`（源契约钉：QUrl::resolved 相对解析） |
| VD-09-F08 | P2 | `src/gui/auth/qgsauthconfigedit.cpp` | already-fixed | `test_a3_w2::VD-09-F08`（源契约钉：disabled 分支 `if ( buttonBox )` 守卫） |
| VD-10-F05 | P2 | `src/gui/qgsexpressionbuilderwidget.cpp` | already-fixed | `test_a3_w2::VD-10-F05`（源契约钉：`write() != payload.size()` 短写校验） |

## 验证

<!-- EVIDENCE-TODO -->

## 直接助手文件

无——本 track 未新建任何生产源文件；全部改动落在清单位置文件与 `tests/`。

Refs #2855, #2857, #2858（伞形 issue，不关闭）。
