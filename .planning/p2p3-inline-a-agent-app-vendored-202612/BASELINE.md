# BASELINE — p2p3-inline-a-agent-app-vendored-202612

- 分支基点：`origin/master` = `08653f39d803257be6532d899e4bdb99562511ed`（2026-12-29，含 #3019）。
- GOAL 快照基线 `8ef6a2daa` → 本基线的增量（`git log --oneline 8ef6a2daa..origin/master`，11 commits）：
  80b3e249d3, d2da6a2a3e, 8c6e0b6bc1, b8c4765a23, ddddedb08f, 3608a5bb75, b1cfc489c4, 55bb8446fb, ca674b465e, 6436eea7d2, 8da56f680d, 08653f39d8（#3019 merge）。
- 开放 PR：**0**（`gh pr list --state open --limit 50` → `[]`）。`OWNED_BY_OPEN_PR` 表：**空**。
- gh 登录态：WindWang2（keyring）。

## Vendored 本地修改约定（Phase 0 第 5 步）

`gh pr diff 3006`（vendored-w1 批次）：`src/core`、`src/gui` 修改**无** `exp-rs` 前缀或补丁清单标注；注释为普通解释性文字，个别文件沿既有 `ANTIGRAVITY: #<issue> hardening` 风格。**仓库无统一约定** → 按 autonomy defaults 第 2 条：本 track 每个 vendored 改动块上方加 `// exp-rs <清单编号>: <一句话原因>`（新增标注方式，记 DECISIONS.md D2）。

PR 3006 wontfix 条目（VD-07-F03）理由写法：指出引用块是既有的 QwtPlot 桩/vtable 规避、全部使用点已有空守卫、无可复现缺陷、恢复需超出本片范围 —— 沿用该粒度。

## 39 条定位核对表（子代理#1 独立核对，HEAD=08653f39d8）

图例：**已修** = 守卫/修复已在 HEAD（多为带注释回归守卫）→ 处置 `already-fixed`；**在案** = 缺陷仍在 → 真修 `fixed`；**存疑** = 复核后定。

| # | 编号 | 状态 | HEAD 位置（新行号） | 入口 |
|---|---|---|---|---|
| 1 | AG3-01-F05 | **部分** | boundedFilter 66-74 挡非串；但 scoreCandidate tag/family 循环 108-115 无空串守卫，显式 `tags:[""]` 仍 `find("")` 全匹配 | harness:tool_shortlist |
| 2 | AG3-01-F06 | 已修 | stalenessReport 455-475（isObject+path isString+revision isIntegral） | checkpoint JSON fromJson/staleness/resume |
| 3 | AG3-02-F02 | 已修 | 252-265 fallback 带 `#2312 AG-13-F01` 注释：row 消失后 job snapshot 仲裁 Succeeded→kCompleted / Cancelled / Failed | TaskCenterExecutor poll 循环 |
| 4 | AG3-02-F03 | 已修 | 376-387 非字符串 → typed INVALID_PARAMETER | spatial:sample_features |
| 5 | AG3-02-F04 | 已修 | 262-269 `all_of>0`+`is_sorted`+`adjacent_find` 判重 | 光谱 continuum 校验 |
| 6 | AG3-02-F05 | 已修 | 94-104 读 WAVELENGTH_UNITS（um/µm/micrometers/microns ×1000，m ×1e9） | readSpectrum() |
| 7 | AG3-02-F06 | **在案** | 同步执行点 900-909 `( *spatial )->execute( args )`（readDiscovery 含 raster_inspect/vector_inspect：92-110）；对照 748/768 python 路径已走 QtConcurrent | AgentToolHost::execute()（GUI keeper 线程） |
| 8 | AG3-02-F07 | 已修 | loadHistoryFrom 105-127（16MiB 上限 + schema fail-closed + 条数截断） | DownloadCenterWidget::loadHistory() |
| 9 | AG3-02-F08 | 已修 | dtor 165-174 等待全部 QFutureWatcher（注释引 exit-139） | OutputPreviewWidget dtor |
| 10 | AG3-02-F09 | 已修 | 93-106 种子 ±inf，非有限跳过 | thumbnail 下采样拉伸 |
| 11 | AG3-02-F10 | 已修 | randomHex 138-156 用 getentropy（注释点名 MinGW random_device 确定性）；nonce 写入 201 | repair_approval issueApproval |
| 12 | AG3-02-F12 | **在案** | matcher 562-609 多 facet 间 AND（`allMatched`）；meta_protocol_tools.cpp:38/115 契约文本 = "ANY-of" → 语义矛盾。host 解析 797-811 收数组或逗号串 | MCP search_tools |
| 13 | UI3-02-F05 | 存疑→复核 | 963-973 失败分支（step→failed、panel setFailed、statusMessage、早退）——是否覆盖"末步 Completed 但 commit 失败"触发 | WorkflowSessionController::onTaskUpdated |
| 14 | UI3-02-F06 | **在案** | 517-532 转换失败 → 保留未转换几何继续粘贴（注释引 UI-02-F01/#2316） | QgsClipboard::transformedCopyOf |
| 15 | UI3-02-F09 | 已修（**按符号重定位**：GOAL 位置 `rs_obia_main_window.cpp:1101` 为状态分支；解析函数 `parseUncertaintyCsv` 在 adapter） | 解析在 rs_obia_operator_adapter.cpp:447-505（坏表头 475-479/截断 486-490/非数值 498-502 均 typed error） | OBIA uncertainty.csv |
| 16 | UI3-02-F12 | **在案** | 505-518 catalog sidecar 嵌入失败仅 qWarning | QgisDesktopWindow::writeAutosaveSidecar |
| 17 | UI3-02-F13 | **在案** | 565-574 project->write 同步在 GUI 槽内 | autosaveTick |
| 18 | UI3-02-F15 | **在案** | 305-325, 329-344 仍字节截断（"honest clamp"） | CrashRecord live payload |
| 19 | UI3-02-F16 | **在案** | 212-224 publish 失败→219 `QFile::remove(staged)` 返回值未查 | RecoveryDialog::onRecover |
| 20 | UI3-02-F17 | 已修 | 378-388 `!rollBack()` → MessageBar Critical | facade stop-editing Discard |
| 21 | UI3-03-F02 | **在案** | 253-269, 356-370 worker 线程裸读 m_requestEpoch | RoiStatisticsWidget::computeStatistics |
| 22 | UI3-03-F03 | **在案** | 547-564 QPointer 失效重建但 base/compare 层仅创建时 set | GeorefDualWindow::onToggleSwipeComparison |
| 23 | UI3-03-F04 | **在案** | runMagicWandAt 全仓仅 tests 调用（定义 877-895；头 253；tests 109/125/133） | 死槽裁决 |
| 24 | UI3-03-F05 | **在案** | 121-129 `static_cast<int>(ceil(length))` 先窄化后 clamp | cross-section profile |
| 25 | UI3-03-F06 | **在案** | 312-317 floor/ceil→int→clamp，超范围 UB | ROI bbox 像素映射 |
| 26 | VD-01-F01 | 已修（注册层） | `registerFeature` 的 `GEOSisEmpty_r → continue` 守卫（096194d98c）挡住清单路径；直接构造 FeaturePart 时空点 `getNumPoints()==1`（NaN 坐标），UB 前提不成立（Review 3 S2 / D20） | PAL FeaturePart::createCandidates |
| 27 | VD-01-F02 | 已修 | 291-310 `convexHull.size()<3 → return false` | GeomFunction::reorderPolygon |
| 28 | VD-02-F01 | 已修 | 246-255 同名即 reportPluginFailure+false | PluginHost::loadPythonPlugin |
| 29 | VD-02-F02 | 已修 | 3269-3285 `#if PROJ_VERSION >= 9.2` | CRS 类型校验 |
| 30 | VD-02-F03 | 已修 | 2988-3002 codesQueryFailed 判空跳过 authority | CRS 数据库同步 |
| 31 | VD-04-F01 | 已修 | reset 167-173 自赋值守卫（注释点名 double delete） | QObjectUniquePtr |
| 32 | VD-04-F02 | 已修 | 6893-6908 负 precision 界内才 cast；已有回归 tests/test_core_swarm_w5_01.cpp:122 | qgsDoubleToString |
| 33 | VD-05-F03 | 存疑→复核 | 704-763 各槽 beginCommand/endCommand 包裹；未见明显二次刷新/嵌套循环残留 | QgsLayoutHtmlWidget 槽群 |
| 34 | VD-05-F04 | 已修 | 774-805 Manual/Url radio 槽尾部同步 enabled | 来源模式切换 |
| 35 | VD-07-F01 | 已修 | 1060-1076 注释 "first style is not exempt" + 全样式 exists 避撞 | Save Multiple Styles |
| 36 | VD-09-F04 | 已修 | 1342-1354 fillSymbol 空→break | 文本渲染 shape 背景 |
| 37 | VD-09-F07 | 已修 | 364-377 `.` 前缀走 QUrl::resolved（RFC 3986） | sprite URL 解析 |
| 38 | VD-09-F08 | 已修 | 41-76 disabled 分支不调 setupUi；65-66 `if (buttonBox)` | QgsAuthConfigEdit 构造 |
| 39 | VD-10-F05 | 已修 | 1212-1230 打不开报错；1222-1228 短写 `!= payload.size()` 报错 | exportUserExpressions_pressed |

统计：已修 21 + 部分 1（#1）+ 在案 14（#7,12,14,16,17,18,19,21,22,23,24,25,26 + #33 存疑）+ 存疑 2（#13, #33）。复核轮内收敛 #13/#33；#1 补全。

## 测试落点表（源文件 → 测试目标）

| 源文件 | 测试目标 | 备注 |
|---|---|---|
| agent/harness/tool_shortlist.cpp | test_tool_shortlist (:13881) | 一行式宏 |
| agent/harness/context_checkpoint.cpp | test_context_checkpoint (:13879) | 一行式宏 |
| agent_ops/task_center_executor.cpp | test_agent_ops_task_center_executor (:14056) | TEST_PREFIX |
| agent/spatial_tools/sample_tools.cpp | test_edit_sample_tools (:16940) | |
| agent/spatial_tools/spectral_spatial_tools.cpp | test_spectral_agent_tools (:16817) | |
| agent/runtime/agent_tool_host.cpp | test_agent_tool_host (:11241) | |
| agent/widgets/download_center_widget.cpp | test_download_center (:2743), test_download_center_restore (:2768) | |
| agent/widgets/output_preview_widget.cpp | test_results_panel_preview_dnd (:26314), test_execution_authority_11 (:16499) | |
| agent_ops/repair_approval.cpp | test_agent_ops_core (:14039), test_cli_agent_ops (:14090), test_r27_t03_approval_gate (:22560) 等 | |
| agent/tool_catalog/agent_tool_catalog.cpp | test_agent_tool_catalog (:5240) | |
| app/shell/workflow_session_controller.cpp | test_workflow_session_controller (:10859) | |
| app/qgsclipboard.cpp | test_r14_D_vector_edit_honesty (:20538) | |
| app/obia/rs_obia_main_window.cpp | test_obia_main_window (:9366) | adapter 另见 test_app_swarm_w1_08 |
| app/main_window.cpp | **无测试目标编译该 TU**（:17882 仅注释） | 相关：test_autosave_store, test_recovery_dialog |
| app/session/crash_record.cpp | test_crash_record (:2129) | |
| app/session/recovery_dialog.cpp | test_recovery_dialog (:2161) | |
| app/qgis_app_facade.cpp | test_app_swarm_w1_08, test_maptool_layer_guard (:5270), test_r14_D_vector_edit_honesty | |
| app/widgets/roi_statistics_widget.cpp | test_roi_statistics_widget (:6994)、**test_roi_statistics_teardown_r4**（析构契约，链接 test_fixture_app_shell 直编该 TU :18178） | TU 亦在 fixture app_shell |
| app/workbench/georef_dual_window.cpp | test_georef_dual_window (:7647), test_georef_dual_window_workbench (:15788) | |
| app/workbench/classification_studio_widget.cpp | test_classification_studio_widget（D15 foreach :16205；fixture :17575 直编 TU） | tests/test_classification_studio_widget.cpp 有 3 处调用 |
| app/widgets/cross_section_widget.cpp | 无专项目标（fixture app_shell :18187） | test_r27_t04_cross_section_async 不编该 TU |
| core/pal/feature.cpp + geomfunction.cpp | test_core_swarm_w5_09（W5 foreach :25836，qgis_core_contract 车道） | |
| core/plugin_host.cpp | test_plugin_host (:11063) 等 5 个 | |
| core/proj/qgscoordinatereferencesystem.cpp | test_crs (:656) 等 40+ | |
| core/qobjectuniqueptr.h | test_core_swarm_w5_04 (:25855 追加 sicnu_core) | |
| core/qgis.h | test_core_swarm_w5_01（负 precision 回归已在 :122） | |
| gui/antigravity_codeeditor_stubs.cpp | test_codeeditor_stubs (:1681) | |
| gui/vector/qgsvectorlayerproperties.cpp | test_vector_properties (:7197) 等 | |
| core/textrenderer/qgstextrenderer.cpp | test_core_swarm_w2_14 (:1578), test_core_swarm_w5_14 | |
| core/vectortile/qgsvectortileutils.cpp | test_core_swarm_w5_15（source_contract 车道） | |
| gui/auth/qgsauthconfigedit.cpp | **无测试引用（缺口）** | |
| gui/qgsexpressionbuilderwidget.cpp | test_gui_swarm_w5_16（gui_contract 车道）, test_codeeditor_stubs | |

## 新增测试注册决策（D4 定稿）

- `test_a1_w2`：**实际落地为** `sicnu_add_test` 胖车道宏（F12 用例驱动 `AgentToolCatalog::searchTools`，需要 `sicnu_processing` 等符号；初版按窄车道显式块注册后改定）。以下为 Phase 0 的初始设计记录：显式 `qt_add_executable` 块（模板 = test_agent_swarm_p2_spatial_tools :25092）+ `Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets sicnu_agent GDAL::GDAL` + `sicnu_link_jsoncpp` + include src/tests/binary dir + `CMAKE_SOURCE_DIR` define（F02 源契约断言需要）+ `sicnu_discover_tests(TEST_PREFIX "test_a1_w2::" TIMEOUT 300)`。
- `test_a2_w2`：同模板 + app TU 直编需要时仿 D15 Package G（:16205）。
- `test_a3_w2`：模板 = test_swarm_fix_vendored (:23449)，链 `qgis_core qgis_gui`；vendored 纯契约条目优先 `sicnu_add_qgis_core_contract_test` / `sicnu_add_qgis_gui_contract_test` 车道（:350/:390）。
- 分钟级用例：`sicnu_add_test(... LABELS SLOW)` 一行式或 `set_tests_properties(... PROPERTIES LABELS SLOW)`；默认注入 FAST（:103-140）。

## 基线定向运行

**not-executed（如实记录）**：Phase 0 时 worktree 为冷构建树，上表既有目标一个都未构建；PRE_TEST 发现模式下未构建目标在 `ctest -N` 里只有 `<目标>_NOT_BUILT` 占位（实测 `ctest -N -R 'crash_record'` → `test_crash_record_NOT_BUILT`，Total 1），因此 Phase 0 无法给出各目标的真实用例数与基线运行结果。GOAL 预设的"每条 ≤20 分钟、只构建该轮影响目标"也排除了为取基线而全量构建。处置：收口阶段在**修复后的代码**上逐目标运行（见 EVIDENCE「Phase 5 收口」）；15 个目标 100% 通过 → 这些目标上没有需要归因的基线红；唯一观察到的基线红是与构建无关的脚本用例 `test_i18n_string_audit`（`band_tools.cpp=23 > file cap 20`，归属 processing/i18n，见 EVIDENCE）。

## 附录 · 39 条定位上下文（`origin/master` = `08653f39d8`；每条引用行起 5 行，`git show origin/master:<file>` 机械生成）

行号为 Phase 0 重核对后的 HEAD 行号（与上表一致）。改动过的文件在此之后已有本 track 的修改，故上下文取基线版本。

**1. AG3-01-F05** — `src/agent/harness/tool_shortlist.cpp:68`

```
    67        break;
    68      // non-string entries must not degrade to the empty string — an empty
    69      // tag matches every tool downstream, silently disabling the filter
    70      if ( entry.isString() )
    71        out.append( entry.asString().substr( 0, 64 ) );
```

**2. AG3-01-F06** — `src/agent/harness/context_checkpoint.cpp:463`

```
   462      // identity is stale-by-construction, never an exception
   463      if ( !saved.isObject() || !saved.get( "path", "" ).isString()
   464           || saved.get( "path", "" ).asString().empty() )
   465      {
   466        entry["stale"] = true;
```

**3. AG3-02-F02** — `src/agent_ops/task_center_executor.cpp:254`

```
   253          {
   254              if ( !lastSeenJobId.empty() )
   255              {
   256                  const auto job = sicnu::jobs::JobEngine::instance().snapshot( lastSeenJobId );
   257                  if ( job && job->state == sicnu::jobs::JobState::Succeeded )
```

**4. AG3-02-F03** — `src/agent/spatial_tools/sample_tools.cpp:381`

```
   380            // is a typed INVALID_PARAMETER instead
   381            if ( !name.isString() )
   382              return SpatialToolResult::failure( "fields entries must be strings", "INVALID_PARAMETER",
   383                                                 "validation" );
   384            const int idx = defn->GetFieldIndex( name.asString().c_str() );
```

**5. AG3-02-F04** — `src/agent/spatial_tools/spectral_spatial_tools.cpp:263`

```
   262      const size_t n = spectrum.size();
   263      const bool wavelengthGrid = n >= 2 && wavelengthsNm.size() == n &&
   264                                  std::all_of( wavelengthsNm.begin(), wavelengthsNm.end(),
   265                                               []( double nm ) { return nm > 0.0; } ) &&
   266                                  std::is_sorted( wavelengthsNm.begin(), wavelengthsNm.end() ) &&
```

**6. AG3-02-F05** — `src/agent/spatial_tools/spectral_spatial_tools.cpp:96`

```
    95          {
    96            bool ok = false;
    97            double nm = QString::fromUtf8( wl ).toDouble( &ok );
    98            // external products may declare units other than nm — 0.66 µm is
    99            // 660 nm, not 0.66 nm
```

**7. AG3-02-F06** — `src/agent/runtime/agent_tool_host.cpp:100`

```
    99      QStringLiteral( "spatial:notifications" ),
   100      QStringLiteral( "spatial:raster_inspect" ), QStringLiteral( "spatial:vector_inspect" ),
   101      QStringLiteral( "spatial:list_models" ), QStringLiteral( "spatial:understand" ),
   102      QStringLiteral( "spatial:search_capabilities" ), QStringLiteral( "spatial:describe_capability" ),
   103      // Outputs management track (GOAL 05): listing generated outputs is read-only.
```

**8. AG3-02-F07** — `src/agent/widgets/download_center_widget.cpp:113`

```
   112      // file must not be slurped unbounded into memory
   113      constexpr qint64 kMaxHistoryBytes = 16 * 1024 * 1024;
   114      if ( file.size() > kMaxHistoryBytes )
   115          return history;
   116      const QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
```

**9. AG3-02-F08** — `src/agent/widgets/output_preview_widget.cpp:169`

```
   168      // running while the process tears down static state crashed libgdal at
   169      // exit (observed as exit-139 after a green test run). Waiting here is
   170      // bounded by the per-file thumbnail budget.
   171      const auto watchers = findChildren<QFutureWatcherBase *>();
   172      for ( QFutureWatcherBase *watcher : watchers )
```

**10. AG3-02-F09** — `src/agent/widgets/output_preview_widget.cpp:98`

```
    97      // let the finite scan below establish the real range
    98      float minValue = std::numeric_limits<float>::infinity();
    99      float maxValue = -std::numeric_limits<float>::infinity();
   100      for ( const float value : samples )
   101      {
```

**11. AG3-02-F10** — `src/agent_ops/repair_approval.cpp:145`

```
   144  #if !defined( _WIN32 )
   145      if ( ::getentropy( raw.data(), raw.size() ) != 0 )
   146          return {};
   147  #else
   148      for ( std::size_t i = 0; i < bytes; i += sizeof( unsigned int ) )
```

**12. AG3-02-F12** — `src/agent/tool_catalog/agent_tool_catalog.cpp:571`

```
   570      {
   571        bool allMatched = true;
   572        for ( const auto &wanted : wantedModalities )
   573        {
   574          bool modMatch = containsIgnoreCase( tool.name, wanted )
```

**13. UI3-02-F05** — `src/app/shell/workflow_session_controller.cpp:966`

```
   965        const QString commitError = commitResult.diagnostics().isEmpty()
   966                                      ? tr( "Output commit failed" )
   967                                      : commitResult.diagnostics().first().message;
   968        emit stepStatusChanged( targetStepId, "failed" );
   969        if ( panelShowsThisJob && m_panel )
```

**14. UI3-02-F06** — `src/app/qgsclipboard.cpp:522`

```
   521        // feature to its untransformed geometry — the same NothingHappened
   522        // idiom the array/offset tools use — and keep pasting the rest.
   523        try
   524        {
   525          g.transform( ct );
```

**15. UI3-02-F09** — `src/app/obia/rs_obia_operator_adapter.cpp:475`

```
   474      const int classCol = header.indexOf( QStringLiteral( "class_id" ) );
   475      if ( idCol < 0 || entropyCol < 0 || classCol < 0 )
   476      {
   477          if ( error )
   478              *error = QObject::tr( "Uncertainty CSV must have segment_id,entropy,class_id columns" );
```

**16. UI3-02-F12** — `src/app/main_window.cpp:512`

```
   511          QStringList details;
   512          for ( const sicnu::data::Diagnostic &diagnostic : written.diagnostics() )
   513            details.append( QStringLiteral( "[%1] %2" )
   514                              .arg( diagnostic.code, diagnostic.message ) );
   515          qWarning( "autosave: SICNU data catalog not embedded: %s",
```

**17. UI3-02-F13** — `src/app/main_window.cpp:567`

```
   566    budget.start();
   567    const bool wrote = project->write( QString::fromStdString( sidecarCopy ) );
   568  
   569    if ( !wrote )
   570    {
```

**18. UI3-02-F15** — `src/app/session/crash_record.cpp:324`

```
   323    bytes += Json::writeString( builder, taskArray );
   324    if ( bytes.size() >= kLivePayloadBytes )
   325      bytes.resize( kLivePayloadBytes - 1 ); // build-time bounded; honest clamp.
   326    return bytes;
   327  }
```

**19. UI3-02-F16** — `src/app/session/recovery_dialog.cpp:219`

```
   218      {
   219        QFile::remove( staged );
   220        QMessageBox::warning( this, tr( "Session recovery" ),
   221                              tr( "Cannot copy the autosave copy to:\n%1\n%2" )
   222                                .arg( target, QString::fromUtf8( e.what() ) ) );
```

**20. UI3-02-F17** — `src/app/qgis_app_facade.cpp:382`

```
   381          // below may touch this layer after the lease is released.
   382          if ( !layer->rollBack() && mMessageBar )
   383            mMessageBar->pushMessage( tr( "Discard Edits" ),
   384              tr( "Failed to discard edits on layer '%1'." ).arg( layer->name() ),
   385              Qgis::MessageLevel::Critical );
```

**21. UI3-03-F02** — `src/app/widgets/roi_statistics_widget.cpp:260`

```
   259  
   260          if (sicnu::app::RsScanPool::instance().isStale(scanGeneration, self.data()) || !self || self->m_requestEpoch != reqId) {
   261              QMetaObject::invokeMethod(qApp, [self, reqId]() {
   262                  if (!self || self->m_requestEpoch != reqId)
   263                      return;
```

**22. UI3-03-F03** — `src/app/workbench/georef_dual_window.cpp:553`

```
   552          mSwipeTool = new SwipeMapTool(mReferenceCanvas);
   553          if (mSourceLayer)
   554              static_cast<SwipeMapTool*>(mSwipeTool.data())->setBaseLayer(mSourceLayer);
   555          if (mReferenceLayer)
   556              static_cast<SwipeMapTool*>(mSwipeTool.data())->setCompareLayer(mReferenceLayer);
```

**23. UI3-03-F04** — `src/app/workbench/classification_studio_widget.cpp:877`

```
   876  
   877  void ClassificationStudioWidget::runMagicWandAt( const QPoint &seedPixel, double spectralTolerance )
   878  {
   879    if ( mLayer.isNull() || !mClassTable || mClassTable->currentRow() < 0 )
   880      return;
```

**24. UI3-03-F05** — `src/app/widgets/cross_section_widget.cpp:125`

```
   124                                  constexpr int kMaxProfileSamples = 10000;
   125                                  const int steps = std::clamp(static_cast<int>(std::ceil(length)), 2,
   126                                                               kMaxProfileSamples);
   127  
   128                                  values.resize(steps);
```

**25. UI3-03-F06** — `src/app/widgets/roi_statistics_widget.cpp:314`

```
   313          const int rHeight = GDALGetRasterYSize(ds);
   314          const int xOff = std::clamp(static_cast<int>(std::floor(pxMin)), 0, rWidth);
   315          const int yOff = std::clamp(static_cast<int>(std::floor(pyMin)), 0, rHeight);
   316          const int xSize = std::clamp(static_cast<int>(std::ceil(pxMax)) - xOff, 0, rWidth - xOff);
   317          const int ySize = std::clamp(static_cast<int>(std::ceil(pyMax)) - yOff, 0, rHeight - yOff);
```

**26. VD-01-F01** — `src/core/pal/feature.cpp:2591`

```
  2590      {
  2591        case GEOS_POINT:
  2592          if ( mLF->layer()->arrangement() == Qgis::LabelPlacement::OrderedPositionsAroundPoint )
  2593            createCandidatesAtOrderedPositionsOverPoint( x[0], y[0], lPos, angleInRadians );
  2594          else if ( mLF->layer()->arrangement() == Qgis::LabelPlacement::OverPoint || mLF->hasFixedQuadrant() )
```

**27. VD-01-F02** — `src/core/pal/geomfunction.cpp:294`

```
   293    // a fully collinear input degenerates the hull to 2 points — indexing
   294    // convexHull[2] below would be out of bounds
   295    if ( convexHull.size() < 3 )
   296      return false;
   297  
```

**28. VD-02-F01** — `src/core/plugin_host.cpp:249`

```
   248      // (unique owner lost) and plugin(name) would silently rebind.
   249      if ( m_plugins.contains( adapter->name() ) )
   250      {
   251          // host retains ownership — the adapter is reclaimed at unloadAll()
   252          reportPluginFailure( QDir( pluginDir ).dirName(),
```

**29. VD-02-F02** — `src/core/proj/qgscoordinatereferencesystem.cpp:3283`

```
  3282  #if PROJ_VERSION_MAJOR > 9 || ( PROJ_VERSION_MAJOR == 9 && PROJ_VERSION_MINOR >= 2 )
  3283      case PJ_TYPE_DERIVED_PROJECTED_CRS:
  3284  #endif
  3285      case PJ_TYPE_OTHER_CRS:
  3286        break;
```

**30. VD-02-F03** — `src/core/proj/qgscoordinatereferencesystem.cpp:2992`

```
  2991      // content. Skip this authority's sync instead of destroying data.
  2992      const bool codesQueryFailed = ( codes == nullptr );
  2993      proj_string_list_destroy( codes );
  2994      if ( codesQueryFailed )
  2995      {
```

**31. VD-04-F01** — `src/core/qobjectuniqueptr.h:169`

```
   168      {
   169        if ( p == mPtr.data() )
   170          return; // self-assignment: deleting first would write back a dangling pointer
   171        delete mPtr.data();
   172        mPtr = p;
```

**32. VD-04-F02** — `src/core/qgis.h:6898`

```
  6897    {
  6898      if ( precision < 0 )
  6899      {
  6900        const double roundFactor = std::pow( 10, -precision );
  6901        const double rounded = std::round( a / roundFactor ) * roundFactor;
```

**33. VD-05-F03** — `src/gui/antigravity_codeeditor_stubs.cpp:712`

```
   711  void QgsLayoutHtmlWidget::mUrlLineEdit_editingFinished()
   712  {
   713    if ( !mHtml || !mUrlLineEdit )
   714      return;
   715    // #2827: user edits belong on the layout undo stack — mirror upstream.
```

**34. VD-05-F04** — `src/gui/antigravity_codeeditor_stubs.cpp:782`

```
   781    mHtml->endCommand();
   782    // the inactive source's editor must not stay editable — manual mode owns
   783    // the HTML editor, URL mode owns the url input
   784    if ( mHtmlEditor )
   785      mHtmlEditor->setEnabled( true );
```

**35. VD-07-F01** — `src/gui/vector/qgsvectorlayerproperties.cpp:1066`

```
  1065              QString safePath = fi.absolutePath() + '/' + safeBaseName + suffixPart;
  1066              // the first style is not exempt: overwriting an existing file is
  1067              // silent data loss regardless of position in the selection
  1068              if ( stylesSelected.count() > 1 )
  1069              {
```

**36. VD-09-F04** — `src/core/textrenderer/qgstextrenderer.cpp:1342`

```
  1341  
  1342        std::unique_ptr< QgsFillSymbol > renderedSymbol;
  1343        renderedSymbol.reset( background.fillSymbol() ? background.fillSymbol()->clone() : nullptr );
  1344        if ( !renderedSymbol )
  1345          break;
```

**37. VD-09-F07** — `src/core/vectortile/qgsvectortileutils.cpp:369`

```
   368        }
   369        else if ( sprite.startsWith( '.'_L1 ) )
   370        {
   371          // RFC 3986 resolution against the style URL itself: the final
   372          // segment (style.json) is replaced by the relative reference. The
```

**38. VD-09-F08** — `src/gui/auth/qgsauthconfigedit.cpp:65`

```
    64      // The generated UI (and its buttonBox) only exists in the else branch.
    65      if ( buttonBox )
    66        buttonBox->button( QDialogButtonBox::Save )->setEnabled( false );
    67    }
    68    else
```

**39. VD-10-F05** — `src/gui/qgsexpressionbuilderwidget.cpp:1224`

```
  1223    // part of the payload and still report success-length minus the tail
  1224    if ( jsonFile.write( payload ) != payload.size() )
  1225    {
  1226      QMessageBox::warning( this, tr( "Export user expressions" ), tr( "Error while writing the expressions file." ) );
  1227      return;
```
