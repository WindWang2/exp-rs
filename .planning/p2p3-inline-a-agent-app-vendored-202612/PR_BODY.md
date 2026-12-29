## 概述

处置 OCR 全项目深审（#2861）P2/P3 三张清单（#2855 agent / #2857 app / #2858 vendored）中
从未被 2026-12-20 以来任何已合入 PR 提及的 **39 条**（内嵌清单，逐字见
`.planning/p2p3-inline-a-agent-app-vendored-202612/GOAL.md`）。分支基线
`origin/master = 08653f39d8`（2026-12-29，含 #3019）。

**处置统计：fixed 12 · already-fixed 25 · wontfix-with-reason 1 · needs-product-track 1**
（deferred 0；`deferred-*` + `needs-product-track` = 2 ≤ 8）。

要点：

- **25 条 already-fixed**：Phase 0 对 HEAD 逐一核对发现上一批 swarm PR（#3004–#3012 及
  更早的 review-swarm shard）已修掉带注释守卫的多数条目（getentropy 熵源、16 MiB 下载
  历史上限、PROJ 9.2 条件编译、CRS 同步空列表守卫、QObjectUniquePtr 自赋值守卫等），
  但从未在清单上销账。本 track 为每条补钉住测试，防止回归。
- **12 条真修**（最小守卫/传播修复，逐条见下表）：crash payload 条目级收缩替代字节截断
  （UI3-02-F15）、modalities ANY-of 语义对齐（AG3-02-F12）、GUI 线程重 IO 下放
  （AG3-02-F06）、共享 atomic epoch 消除 UAF 窗口（UI3-03-F02）、PAL 空点守卫
  （VD-01-F01）等。
- **wontfix-with-reason（UI3-03-F04）**：`runMagicWandAt` 是 W4-23 台账记载的留待接线
  集成缝（拟接 main_window_view.cpp canvas 点击，该文件不在本 track 写范围）；git grep
  证实仅 tests 调用；删除收益小于移除已记录集成缝的风险。
- **needs-product-track（UI3-02-F13）**：autosave 离线化与保持同步两种读法并存
  （QgsProject::write 线程亲和），见 DECISIONS.md D9。
- **vendored 约定**：仓库此前对本地修改 vendored QGIS 无统一标注（`gh pr diff 3006`
  验证）；本 track 按 GOAL defaults 新增 `// exp-rs <清单编号>: <一句话原因>` 标注，
  每 vendored 改动块上方（gate 4）。

**回归测试**：新增 3 个测试目标（42 个用例，用例名全部含清单编号）：
`test_a1_w2`（A1，12 条目）/ `test_a2_w2`（A2，16）/ `test_a3_w2`（A3，14）——
行为级优先（光谱单位换算/乱序波长、modalities 单调性、熵源 nonce、崩溃片段解析、
reorderPolygon 共线、QObjectUniquePtr 自赋值、qgsDoubleToString INT_MIN），
无法确定性驱动的竞态/生命周期用源契约钉（并注明原因）。

**未使用 CI，验收全部来自本地命令**（`ctest -R` 定向 + `scripts/local-gate.sh --fast`）；
证据与退出码见 `.planning/p2p3-inline-a-agent-app-vendored-202612/EVIDENCE.md`。

## 分条明细

| 编号 | 级别 | 位置 | 状态 | 说明 / 证据 |
|---|---|---|---|---|
| AG3-01-F05 | P2 | `src/agent/harness/tool_shortlist.cpp` | fixed | test_a1_w2::AG3-01-F05 — [42]/[""] 均不再全匹配；boundedFilter 跳过空白串（补全 4251cf9ca7 的部分修复） |
| AG3-01-F06 | P2 | `src/agent/harness/context_checkpoint.cpp` | already-fixed | test_a1_w2::AG3-01-F06；HEAD 455-475 守卫（isObject/isString/isIntegral） |
| AG3-02-F02 | P2 | `src/agent_ops/task_center_executor.cpp` | already-fixed | test_a1_w2::AG3-02-F02（源契约钉 #2312 AG-13-F01 仲裁分支） |
| AG3-02-F03 | P2 | `src/agent/spatial_tools/sample_tools.cpp` | already-fixed | test_a1_w2::AG3-02-F03（行为级：INVALID_PARAMETER，无 LogicError） |
| AG3-02-F04 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | test_a1_w2::AG3-02-F04（[700,500,600]/[500,500,600] → continuum_valid=false） |
| AG3-02-F05 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | test_a1_w2::AG3-02-F05（0.66um→660nm 行为级） |
| AG3-02-F06 | P2 | `src/agent/runtime/agent_tool_host.cpp` | fixed | test_a1_w2::AG3-02-F06（源契约钉）+ 重 IO 四面 QtConcurrent 下放（调用方结果 JSON 不变） |
| AG3-02-F07 | P2 | `src/agent/widgets/download_center_widget.cpp` | already-fixed | test_a1_w2::AG3-02-F07（16MiB/schema fail-closed/条数上限 契约钉） |
| AG3-02-F08 | P2 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | test_a1_w2::AG3-02-F08（dtor waitForFinished 契约钉） |
| AG3-02-F09 | P2 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | test_a1_w2::AG3-02-F09（±inf 种子契约钉） |
| AG3-02-F10 | P2 | `src/agent_ops/repair_approval.cpp` | already-fixed | test_a1_w2::AG3-02-F10（同参两次铸发 nonce 必异，行为级；getentropy） |
| AG3-02-F12 | P2 | `src/agent/tool_catalog/agent_tool_catalog.cpp` | fixed | test_a1_w2::AG3-02-F12（ANY-of 单调性：{optical}⊆{optical,sar}；对齐 schema 与 AG3-02-F11 注释） |
| UI3-02-F05 | P2 | `src/app/shell/workflow_session_controller.cpp` | already-fixed | test_a2_w2::UI3-02-F05（failed 早退于 success 契约钉） |
| UI3-02-F06 | P2 | `src/app/qgsclipboard.cpp` | fixed | test_a2_w2 车道 + 行为修复：转换失败计数经 messageBar Warning 上报（#2316 降级语义保留，不再静默） |
| UI3-02-F09 | P2 | `src/app/obia/rs_obia_operator_adapter.cpp` | already-fixed | test_a2_w2::UI3-02-F09（坏表头/截断/非有限三类 typed error 契约钉） |
| UI3-02-F12 | P2 | `src/app/main_window.cpp` | fixed | catalog 嵌入失败 → notifyAutosaveIssue（警告+通知中心）；本条为嵌入路径行为修复，源契约并入 UI3-02-F15 车道验证 |
| UI3-02-F13 | P2 | `src/app/main_window.cpp` | needs-product-track | 读法 A=同步保留（QgsProject::write 线程亲和）；读法 B=离线化（序列化器重构+线程亲和审计）——两读法并存，D9 |
| UI3-02-F15 | P2 | `src/app/session/crash_record.cpp` | fixed | test_a2_w2::UI3-02-F15（40×2KiB 通知 → 片段 <32KiB 且嵌入后可解析、非空） |
| UI3-02-F16 | P2 | `src/app/session/recovery_dialog.cpp` | fixed | staged 清理失败检查 + qWarning（copy-fail 与 publish-catch 两分支） |
| UI3-02-F17 | P2 | `src/app/qgis_app_facade.cpp` | already-fixed | test_a2_w2::UI3-02-F17（rollBack 失败 → MessageBar Critical 契约钉） |
| UI3-03-F02 | P2 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | m_requestEpoch → shared_ptr<atomic>，worker 按值捕获不再解引用 widget（UAF 窗口消除）；test_roi_statistics_widget 回归 |
| UI3-03-F03 | P2 | `src/app/workbench/georef_dual_window.cpp` | fixed | toggle-on 每次重设 base/compare 层（重载后 swipe 显示新层而非悬垂旧层） |
| UI3-03-F04 | P2 | `src/app/workbench/classification_studio_widget.cpp` | wontfix-with-reason | W4-23 台账记载为留待接线的集成缝（拟接 main_window_view.cpp canvas 点击，非本 track 写范围）；删除收益 < 风险，git grep 仅 tests 调用 |
| UI3-03-F05 | P2 | `src/app/widgets/cross_section_widget.cpp` | fixed | double 域先 clamp 再窄化（ceil>INT_MAX 不再 UB）；fixture app_shell 构建回归 |
| UI3-03-F06 | P2 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | bbox floor/ceil 在 double 域 clamp 后窄化；test_roi_statistics_widget 回归 |
| VD-01-F01 | P2 | `src/core/pal/feature.cpp` | fixed | exp-rs 守卫：坐标数组空 → 无候选（空 GEOS_POINT UB 消除）；test_a3_w2::VD-01-F01（源契约） |
| VD-01-F02 | P2 | `src/core/pal/geomfunction.cpp` | already-fixed | test_a3_w2::VD-01-F02（行为级：共线四边形 reorder 返回 false） |
| VD-02-F01 | P2 | `src/core/plugin_host.cpp` | already-fixed | test_a3_w2::VD-02-F01（同名即 reportPluginFailure 契约钉） |
| VD-02-F02 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | test_a3_w2::VD-02-F02（PROJ>=9.2 守卫契约钉） |
| VD-02-F03 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | test_a3_w2::VD-02-F03（codesQueryFailed 跳过 authority 契约钉） |
| VD-04-F01 | P2 | `src/core/qobjectuniqueptr.h` | already-fixed | test_a3_w2::VD-04-F01（行为级：reset/=/self-assign 对象存活） |
| VD-04-F02 | P2 | `src/core/qgis.h` | already-fixed | test_a3_w2::VD-04-F02（行为级：INT_MIN 精度无 nan，已有 test_core_swarm_w5_01:122） |
| VD-05-F03 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | test_a3_w2::VD-05-F03（单次加载不变量契约钉；096194d98c 已重构） |
| VD-05-F04 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | test_a3_w2::VD-05-F04（radio 槽 enabled 同步契约钉） |
| VD-07-F01 | P2 | `src/gui/vector/qgsvectorlayerproperties.cpp` | already-fixed | test_a3_w2::VD-07-F01（styleIndex 0 不豁免碰撞检查契约钉） |
| VD-09-F04 | P2 | `src/core/textrenderer/qgstextrenderer.cpp` | already-fixed | test_a3_w2::VD-09-F04（null fillSymbol 跳过契约钉） |
| VD-09-F07 | P2 | `src/core/vectortile/qgsvectortileutils.cpp` | already-fixed | test_a3_w2::VD-09-F07（QUrl::resolved 契约钉） |
| VD-09-F08 | P2 | `src/gui/auth/qgsauthconfigedit.cpp` | already-fixed | test_a3_w2::VD-09-F08（buttonBox 守卫契约钉） |
| VD-10-F05 | P2 | `src/gui/qgsexpressionbuilderwidget.cpp` | already-fixed | test_a3_w2::VD-10-F05（短写校验契约钉） |

## 验证

<!-- EVIDENCE-TODO: ctest -N counts + targeted runs + local-gate summary -->

## 直接助手文件

（无 —— 本 track 未新建任何生产源文件；全部改动落在清单位置文件与 tests/。）

Refs #2855, #2857, #2858（伞形 issue，不关闭）。
