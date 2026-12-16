# BASELINE — foundation-ui-agent-swarm-p2-burn-202612

Captured: 2026-12-16 · branch `zcode/foundation-ui-agent-swarm-p2-burn-202612` off `origin/master` = `9af771a925`

## 0. Master drift since GOAL snapshot

- GOAL snapshot: `239ce0303` (2026-12-16). Actual `origin/master` at track start: `9af771a925`.
- `git log --oneline 239ce0303..origin/master` → **60 commits** (swarm-fix merge series), of which 5 touch the write scope:

```text
b06d01992e fix(verify): compare wide grid counts safely
b874282d72 fix(verification): reject empty provenance subjects
2f35bdf053 fix(verification): judge nonfinite observations first
a2b953ec2a fix(verification): explain dB domain consequences
8ea0070e33 fix(verification): reject wrong-typed relational references
```

- Write-scope overlap: the 5 verification commits touch `src/verify` — rebase discipline applies (runbook step 4), no scope removal needed.
- **#2354** ("feat(verification): shared result lattice — harness 第四值 + 零约束拒绝 (#2319)") is **inside** the GOAL snapshot `239ce0303` (`git merge-base --is-ancestor 7430d1fb6b 239ce0303` → true). `result_lattice.h` + ADR 0212 + X-AG-04-F01/F02 fixes already exist on the base. R1 = adoption widening (3 → ≥6 files) + regression tests, not greenfield.

## 1. Environment / auth

- Platform: Linux (CachyOS, 6.18.67-1-cachyos-lts x64), zsh. GOAL's Windows-only step (`$env:APPDATA`) not applicable on this host — `gh auth status` run directly.
- `gh auth status` → logged in as `WindWang2` (exit 0). No EOF encountered; retry logic not needed.
- Open PRs: `gh pr list --state open` → `[]` (0). No file-level overlap to exclude; no PR covers ≥50% of the Mission.
- Open issues: 30 (28 swarm umbrellas incl. #2310–#2314 + #2319 + #1751) — matches GOAL.

## 2. Review sources actually used

- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`, `findings_verified.tsv`, `prior_status.tsv` **do not exist in this repo** (searched main worktree + git history: `git log --all --diff-filter=A -- "review/swarm-ui-agent-2026-12-08/*"` → empty). Autonomy default #1 fallback chain: the gist attachments ARE the authoritative P2/P3 lists ("完整清单（gist 附件）" in each umbrella issue body). All five gists downloaded and parsed → **158 P2 rows exactly matching the advertised counts** (#2310: 53, #2311: 10, #2312: 58, #2313: 12, #2314: 25). The §8 table below IS the P2 universe of record for this track.
- `review/PROMPT_DEFECTS.md` Part II read (L1/L2 de-facto conventions; precedence rules confirmed).
- `docs/agents/goal-template.md` read (existence-assertion section; GOAL-over-AGENTS.md precedence confirmed).
- `review/PROMPT_DEFECTS.md` + previous track `.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md` used for the sleep/ACP/configure-depends residue facts.

## 3. Judgment-system inventory (#2319, `rg 'Indeterminate|indeterminate'` over the GOAL scope)

| # | System | Entry points | Disposition (ADR 0212) | result_lattice ref today |
|---|---|---|---|---|
| 1 | `verify::VerificationStatus` (ADR 0172) | `src/verify/verify_types.h`, `verify_status.cpp`, `verify_levels.cpp`, `verify_engine.cpp`, `projections.cpp` | Converged | verify_status.cpp ✓ |
| 2 | `harness::Verdict` artifact gate | `src/agent/harness/harness_verification.{h,cpp}` | Converged + fourth state | harness_verification.cpp ✓ |
| 3 | `agent_loop::VerificationReport` | `src/agent_loop/session_seams.{h,cpp}`, `scientific_agent_session.cpp` | Already conformant (fail-closed sentinel, R28-T03) | none yet |
| 4 | `lab::Verdict` educational scoring | `src/agent/lab_grader_kernels.{h,cpp}` | Kept, justified; vacuous-declaration refusal enforced at validator | none yet |
| 5 | `grader::ReportVerdict` | grade roll-up in `src/agent/harness/*` | Kept, justified (scheduling-outcome vocabulary) | none yet |
| 6 | `dataset::AuditVerdict` | `src/dataset/**` (outside this track's rg scope) | Kept, justified | n/a |
| 7 | `experiment::RunComparison` | `src/experiment/**` (read-only) | Kept, justified (relational, different algebra) | n/a |
| 8 | `replay_deviation::Verdict` / `DigestVerdict` | reproducibility surfaces | Kept, justified | none yet |
| — | `status_lattice.{h,cpp}` (RS14-10 Slice A) — the pre-#2354 private copy of the same algebra, same namespace `sicnu::verification` | users: `pack.h`, `report.h`, `checks_*.cpp`, `render_teaching.h`, `render_agent.h`, `verification_types.h` | Converging its combine onto `latticeCombine` = the duplication removal #2319 asks for | none yet |

`rg -l 'result_lattice'` over the GOAL's rg scope today = **3 files** (result_lattice.h itself, verify_status.cpp, harness_verification.cpp). Gate #1 needs ≥6.

## 4. sleep_assert baseline (`scripts/test_hygiene/scan_sleep_assert.py`)

- **Correction (recorded 2026-12-16):** an initial scan was accidentally run in the main clone (local `master` = `9b8018da1c`, ~40 commits behind the track base) and reported 85 pairs over tests/ — wrong tree. The authoritative worktree scans:
  - `scan_sleep_assert.py --root tests` → **59 sleep_assert_sites** across 27 files.
  - `scan_sleep_assert.py --root .` (the gate command) → **59** — the worktree's `refs/` carries 0 sites, so the gate's raw number equals the tests/ pool exactly.
- Top offenders (worktree base): test_r14_D_vector_edit_honesty.cpp 8, test_execution_governor_11.cpp 6 (all negative oracles: `sleep(50ms); REQUIRE_FALSE(...)`), test_maptool_layer_guard.cpp 6 (survival oracles after layer death), test_canvas_teardown_r4.cpp 5, test_dual_viewport_teardown_r4.cpp 4 (both negative oracles with explicit "the window IS the oracle" comments).
- Previous track exit: 65 (gate ≤68). Series: 128 → 65 → 59 (drift self-corrected by upstream commits). Target: positive pairs ≤ 37 per gate #3 (negative oracles & deadline loops excluded; per-site classification recorded in EVIDENCE.md); genuine positive pairs get `sicnu_test::waitUntil` replacements regardless of the count arithmetic.

## 5. ACP residue (string→path conversions)

- `src/agent/spatial_tools/governance_tools.cpp:1066` — `toStdString → fs::path` implicit
- `src/cli/outputs_commands.cpp:370` — same
- `src/agent/mcp_resources.cpp:297,:356` — `fs::...(found->path)` implicit
- Canonical-helper precedent: `portable::pathFromUtf8` (used across src/geospatial, teaching_admin). Gate #5 requires one helper name matching `toLocalPath|toNativePath|ACP` at all three call sites.

## 6. Stale configure-depends

`src/agent/CMakeLists.txt:294-301` — `CMAKE_CONFIGURE_DEPENDS` lists `vendor/pi/runtime.lock.json`, `vendor/pi/package.json`, `vendor/pi/package-lock.json`, `vendor/pi/patches/manifest.json`, two patch files, `vendor/node/runtime.lock.json`. On-disk `vendor/pi/` holds only package.json/package-lock.json/patches; the `runtime.lock.json` files are gone. The Pi recipe digest now flows through `scripts/prepare_pi_product.py --print-recipe-digest` whose FATAL_ERROR guard must keep working after the cleanup.

## 7. Presets / build entry

- `CMakePresets.json` configure presets: base (binaryDir `${sourceDir}/.build/${presetName}`, generator Ninja), linux-dev, win-dev, dev-default, offline-lab, ci-fast, ci-full, sanitizer-debug, release-package.
- GOAL says "development preset `build-dev`" — that preset name does not exist in CMakePresets.json. Taken: configure/build/test via `linux-dev` (AGENTS.md canonical); gate #4 check via `dev-default` as written. Recorded in DECISIONS.md D-1.

## 8. P2 inventory (158 rows = the universe of record; per-row dispositions live in PR_BODY.md)

| 编号 | issue | 位置 | 一句话 |
|---|---|---|---|
| UI-01-F01 | #2310 | src/app/active_view_host.cpp:521-551 | active_view_host.cpp:531-551 removeLayers 移除循环不判空，null 元素在 :551 layer->id() 必崩；现有两个调用方均已过滤 null，属防护不对称的 late… |
| UI-02-F01 | #2310 | src/app/qgsclipboard.cpp:521 | qgsclipboard.cpp:518-523 transformedCopyOf 对 g.transform(ct) 无 QgsCsException 处理，跨 CRS 粘贴遇投影失败时整次粘贴中止并触发全局异常… |
| UI-03-F02 | #2310 | src/app/main_window_vector.cpp:649 | tr() 串含 %1 但从未调用 .arg(vlayer->name())，状态栏显示字面 %1，层名丢失。 |
| UI-03-F03 | #2310 | src/app/main_window_vector.cpp:701 | startEditing() 失败被静默忽略；状态栏仍报 "Edits saved for %1"，暗示一切正常。且 m_editLeases 已写入新 lease（acquireEditLease:848），却没有… |
| UI-03-F04 | #2310 | src/app/qgsmaptooldeletering.cpp:102-107 | qgsmaptooldeletering.cpp:95-117 canvasReleaseEvent 无 vlayer 判空、mPressedFid 初始值 0 与哨兵 -1 不一致，"无先行 press 的 rel… |
| UI-03-F07 | #2310 | src/app/qgsmaptoolsplitparts.cpp:113-115 | 无论返回码一律 endEditCommand()——失败时已写入编辑缓冲的部分改动被提交为一个 undo 步骤。兄弟工具 splitfeatures（cpp:124-131）在非 Success 时走 destroy… |
| UI-03-F08 | #2310 | src/app/qgsmaptoolfeaturearray.cpp:196-216 | 无实际操作数上限的无界循环跑在 GUI 线程（U2），且循环不变量（fids）被重复计算。 |
| UI-03-F09 | #2310 | src/app/qgsmaptoolfeatureaction.cpp:147 | exec() 是同步阻塞，返回后菜单对象既无父对象也无人删除。 |
| UI-04-F02 | #2310 | src/app/workbench/inspector_host.cpp:78-82 | 谓词用错——"不支持"≠"不可见"；文档承诺的 stale-cancel 语义没有实现。 |
| UI-05-F02 | #2310 | src/app/workbench/classification_studio_widget.cpp:218 | classification_studio_widget.cpp:218 extractRegion 用 int 域 w * h 与 static_cast<int>(samples.size()) 反推 bands… |
| UI-05-F03 | #2310 | src/app/workbench/mission_tool_host_install.cpp:33 | 注释声明 sidecar 是"两次保存之间"的权威，但持久层自己承认失败时只剩 XML 通道（且 loadMissionRuntime 专门为"sidecar 缺失时 last-good 仍可恢复"加了 #1169 … |
| UI-06-F02 | #2310 | src/app/dialogs/sicnu_algorithm_dialog.cpp:203-218 | runPrepared(state->parameters, *state->context, fb) 在 worker 线程持有 mFeedback 的裸指针（:680-682），成功/失败回调路径与 worker… |
| UI-06-F03 | #2310 | src/app/dialogs/temporal_analysis_dialog.cpp:418-470 | 同步 GDALOpen × (N+1) 在 GUI 线程上，每次添加/加载都触发；对 /vsicurl/、网络盘或无 overview 的源正是 #1805 F7 在 orthorectification 里修掉的同… |
| UI-06-F04 | #2310 | src/app/dialogs/image_enhancement_panel.cpp:414-422 | dialog 解析、校验并转发 params["customKernel"]，但 rs:image_enhancement 的 schema 与 run() 从不读该键（git grep customKernel -… |
| UI-07-F01 | #2310 | src/app/dialogs/stac_browser_dialog.cpp:305-314 | stale landing 的 — 兜底只按**行号**回写，不区分该行现在属于哪一代 feature；stale landing 到达早于新 landing 时被其纠正，晚于则永久污染。 |
| UI-07-F02 | #2310 | src/app/dialogs/stac_browser_dialog.cpp:392-428 | 对 UI 动作发起的网络 GDALOpen 既无超时保证（依赖其它路径是否先设过全局配置）也无取消路径，且用 QApplication::setOverrideCursor 锁全应用光标数分钟。 |
| UI-07-F03 | #2310 | src/app/dialogs/spectral_library_dialog.cpp:399-406 | 失败后未回滚 m_library.entries 的内存追加，内存态与磁盘态发散；重试把已"失败"的条目一起写盘。 |
| UI-08-F04 | #2310 | src/app/georeferencer/qgsgeoref_shell_window.cpp:1210-1212 | 视图模型同步丢失 per-point CRS（注释自称"marker display heuristics"，但显示语义已变）。 |
| UI-08-F05 | #2310 | src/app/georeferencer/qgsgeoreftransform.cpp:39-40 | GUI 线程同步 GDAL IO，且在无界输入（内点数、多选删除行数）上线性放大。 |
| UI-08-F06 | #2310 | src/app/georeferencer/qgsgeoreftransform.cpp:423 | 同一坐标对在两条代码路径用了不同的 transform context。 |
| UI-08-F07 | #2310 | src/app/georeferencer/qgsgeoreferencermainwindow.cpp:276-289 | 无 owner 的堆对象依赖"窗口活着收到终态信号"这一隐含前提。 |
| UI-08-F08 | #2310 | src/app/georeferencer/qgsgeoref_shell_window.cpp:1789-1797 | 守卫方向写反/不对称——它防的"(0,0)/(0,0) bug"恰好是它放行的组合。 |
| UI-09-F02 | #2310 | src/app/georeferencer/rs_georeferencing_session.cpp:56-72 | ~RsGeoreferencingSession 以 active==false 快照判定"未在执行"并 delete mPendingWarpTask，与 worker 在拾取 job 之后、active.stor… |
| UI-09-F03 | #2310 | src/app/georeferencer/rs_georef_params_panel.cpp:629-651 | 一次性 RPC 模式进入就永久改写用户持久化的目标 CRS，双向都不对称（进入时强制覆写、退出时无回滚）。 |
| UI-10-F03 | #2310 | src/app/shell/ribbon_controller.cpp:301 | unavailabilityReason(const QString &id)（command_registry.h:98）按命令 id 查找，未知 id 返回空串（command_registry.cpp:168-… |
| UI-10-F04 | #2310 | src/app/shell/rs_job_panel.cpp:453 | statusToString 把 Dispatching 渲染为 tr("Scheduling")（:372-373），isActiveStatus 也把 Dispatching 算活动态（:118），但 passe… |
| UI-10-F05 | #2310 | src/app/shell/workbench_enum_provider.cpp:79-83 | provider 用空 id 落实了"哨兵不可选中"的一半，form 这半没有兑现：readFieldValue 只对 Asset/Model 两种把空 data 读作"无值"，Enum 落到 currentText… |
| UI-11-F02 | #2310 | src/app/classification/qgsclassificationmainwindow.cpp:2345-2503 | 完成回调把**旧影像**的输出路径、图层、精度写回刚被新影像打开流程清空的状态；m_workflow->setHasFullClassifyResult(true) 使工作流声称"新影像已有完整分类结果"。 |
| UI-11-F03 | #2310 | src/app/classification/qgsclassificationmainwindow.cpp:4169-4201 | 写顺序颠倒了"先设路径、再开影像"的依赖：开新影像清空成果路径发生在路径恢复之后。4262-4272 又把 setHasFullClassifyResult(true)/setHasPostProcessResult… |
| UI-11-F04 | #2310 | src/app/classification/qgsclassificationmainwindow.cpp:2594 | rs_classifier_setup_bar.h:40-45 明确声明"Callers must refuse the run instead of falling back to the default band… |
| UI-11-F05 | #2310 | src/app/classification/rs_classify_flowchart_widget.cpp:333-376 | 步骤 4-8 卡片的 metric 徽标永远显示 "Unclassified / Accuracy not assessed / No post-processing applied / Not exported"，… |
| UI-12-F03 | #2310 | src/app/widgets/cross_section_widget.cpp:233-237 | drawChart（cross_section_widget.cpp:233-237）对含 NaN 的样本未做 isfinite 过滤即 static_cast<int>（形式 UB、画线错乱）；start==end… |
| UI-12-F04 | #2310 | src/app/widgets/histogram_widget.cpp:332-340 | 项目自身在 cross_section_widget.cpp:70-72 已把此定为约定并注明理由（"reading QPointer internals off-thread would race"，故先在 GUI… |
| UI-12-F05 | #2310 | src/app/widgets/band_role_combo.cpp:22 | #1561 已在 spectral_profile_widget 把"网络源的 GDAL 调用必须离开 GUI 线程"确立为规则（同文件 isNetworkSource 判定清单现成可复用），此处未跟进；失败仅 qW… |
| UI-13-F01 | #2310 | src/app/editing/rs_roi_semantics.cpp:144 | RsPixelRasterizer::rasterize 的头文件契约（rs_pixel_rasterizer.h:36-42）明确要求"对覆盖结果做判断的调用方 MUST 传 ok 并 fail-closed"；这… |
| UI-13-F04 | #2310 | src/app/vertextool/qgsvertextool.cpp:3130-3137 | matchEdgeCenterTest 裁剪边到可视范围时只防空不防"单点交"，asPolyline() 空表在 release 下（断言编译为空）polyline[0]/[1] 越界读（qgsvertextool.… |
| UI-13-F06 | #2310 | src/app/vertextool/qgsvertexeditor.cpp:285-306 | 失败分支没有 return false，而是让半径值冒充 X 坐标进入 moveVertex。 |
| UI-14-F01 | #2310 | src/app/maptools/qgsmaptoolshapecircle2tangentspoint.cpp:152-158 | currentDist 在循环内从不更新，比较基准始终是 centers[0] 的距离；最终选中的是"比 centers[0] 更近的最后一个候选"，而不是最近候选。 |
| UI-14-F02 | #2310 | src/app/map_tools/rs_roi_spectrum_tool.cpp:164-200 | meanSpectrum 把"零像素覆盖"定义为成功（全 NaN 填充），工具层原样把 NaN 向量当成功结果回传，违反其自身头文件契约"失败时 values 为空并携带错误消息"（rs_roi_spectrum_t… |
| UI-15-F02 | #2310 | src/app/panels/data_manager_panel.cpp:1892 | 与 F01 同型，但上界受行数上限约束（20k），故降为 P2。每行还做 4 个字符串拼接 + escapeHtml。 |
| UI-16-F02 | #2310 | src/app/agent_ops/agent_ops_control_center_dock.cpp:232-240 | startWorker 的 requestCancel 目的是停掉**在跑的**上一个任务，但它发生在 startSession 的 clearCancel 之后，毒化了**刚排队的**任务；测试注释（tests/t… |
| UI-16-F03 | #2310 | src/app/obia/rs_obia_main_window.cpp:867 | window 的"thin client"声明异步提交，但**状态再水化**（重 IO）被放回 GUI 线程槽内同步执行；readCsvLines 还把整个 CSV 一次性读入 QStringList。与同分片 va… |
| UI-16-F04 | #2310 | src/app/visualanalytics/va_data.h:141-147 | filterScatterByXRange（va_data.h:141-147）循环界只看 xs、对 ys 缺少与 groups/cols/rows 相同的守卫，属真实的防御性 helper 缺陷；但全仓唯一 Sca… |
| UI-16-F05 | #2310 | src/app/obia/rs_obia_main_window.cpp:1983-1986 | 用用户可见字符串匹配驱动逻辑（U7 + 逻辑错误）；不匹配时静默落入默认 BottomUp——用户选了另外两种策略却得到第一种。 |
| UI-17-F04 | #2310 | src/app/teaching_admin/teaching_admin_dock.cpp:146-203 | 注释自述该 kill 循环就是为了让 join 不再"block the GUI thread for the in-flight grader's whole timeout"，但缓解只落在 Linux；Windo… |
| UI-18-F02 | #2310 | src/teaching/course_home_view_model.cpp:21 | course_home_view_model.cpp:21 的 static_cast<int>( asDouble() ) 对超范围数值（如 1e300）是 UB，显示垃圾的模块序号/预计用时；应照抄同文件 #19… |
| UI-18-F03 | #2310 | src/teaching/lab_completion_ledger.cpp:359-362 | unscoped 投影把内部命名空间键当作 lab id 泄漏进 sicnu.curriculum.progress/1 文档，聚合口径与去重口径不一致。 |
| UI-19-F01 | #2310 | src/app/experiment_studio/experiment_studio_dock.cpp:730 | 字段编辑的失效逻辑与"持久化"耦合——invalidateDesignerDraft 即使没有 draft 可清（hadDraft 为 false）也无条件 savePersistedSession()；整个写路径（… |
| UI-19-F03 | #2310 | src/app/experiment_studio/experiment_studio_dock.cpp:1769-1772 | 失败 Result 被静默替换为空 QVector，报告照常生成并作为成功结果投递（deliverStudyResult → applyLiveStudyResult 走成功分支），诊断无处落地——既不进 error… |
| UI-20-F02 | #2310 | src/gui/stac/qgsstacsourceselect.cpp:438 | 本意是判断 geom 是否仍等于其外包矩形（矩形用 bbox 参数、多边形用 intersects 参数），写成了恒真表达式。 |
| UI-20-F03 | #2310 | src/gui/stac/qgsstacsourceselect.cpp:355-367 | 没有区分"预取阶段"与"分页阶段"的状态标志；每次分页取回集合都会重跑 item 搜索，而 onItemCollectionRequestFinished 里 mItemsModel->addItems() 是追加且… |
| UI-20-F04 | #2310 | src/gui/stac/qgsstacdataitemguiprovider.cpp:203-218 | setAuthcfg 与 setContentFrom* 顺序颠倒；对照 qgsstacsourceselect.cpp:149（setAuthcfg 在前）即为正确写法。 |
| UI-20-F05 | #2310 | src/gui/stac/qgsstacitemlistmodel.cpp:146-186 | nextItemIndex++ 应按 item 递增（放在外层循环末尾），现在按资产递增。 |
| X-UI-02-F02 | #2311 | src/app/classification/rs_classify_flowchart_widget.cpp:69 | loadThemeQss（main_window_misc.cpp:61-74）只对**全局 QSS 文件**做 font-size: Npx 正则缩放并重设 qApp->setFont；控件内联 setStyleS… |
| X-UI-02-F03 | #2311 | src/app/main_window_menus.cpp:940 | 状态栏整体 setFixedHeight(28)、CRS 选择器 setMaximumHeight(22) 为硬编码像素。 状态栏 QSS 标签为 11px（会缩放至 22px），QgsProjectionSelec… |
| X-UI-02-F04 | #2311 | src/app/classification/rs_jm_matrix_widget.cpp:28 | paintEvent 白底黑字硬编码（:28、:54 Qt::black），字号为固定 9pt 的 QFont—— 既不随主题也不随 uiScale。 |
| X-UI-03-F02 | #2311 | src/app/teaching_admin/teaching_admin_dock.cpp:146 | Teaching Admin 批量评分进行中退出应用时，~TeachingAdminDock 在 GUI 线程自旋等 batch 线程 join，而非 Linux 平台的 terminateInFlightBatch… |
| X-UI-03-F03 | #2311 | src/agent/agent_copilot_dock_widget.cpp:531 | 以嵌套 processEvents 等待流结束，是重入与输入饥饿的经典形态；超时后仍在流式时就继续切换（返回 false 的处理见调用方），状态机靠轮询而非信号。 |
| X-UI-03-F04 | #2311 | src/app/widgets/python_script_editor.cpp:175 | (a) 重量级初始化在 GUI 线程；(b) new QThread 并发形态既不在 test_execution_authority_11.cpp allowlist（其正则 QThread::create 抓不到… |
| X-UI-04-F01 | #2311 | src/app/dialogs/stac_browser_dialog.cpp:396 | 违反唯一 sanctioned pool 契约；行为差异用户可见（长禁用窗口）。 |
| X-UI-05-F01 | #2311 | src/app/map_tools/measure_tool.cpp:44-65 | mPoints 是旧 CRS 的地图坐标，却按新 CRS 的单位与椭球解释。旧 CRS 为经纬度、 新 CRS 为投影（或反之）时，长度/面积错若干个数量级；QMessageBox 直接把错值呈现为测量结果。 mRu… |
| X-UI-06-F02 | #2311 | src/processing/framework/algorithm_engine.cpp:47 | GUI 进程写、CLI 进程用另一个 QSettings 身份读——键相同、文件不同。仓库自己的约定是 CLI 显式 按 GUI 身份读（src/cli/outputs_commands.cpp:448 注释 "co… |
| X-UI-06-F03 | #2311 | src/app/workbench/georef_dual_window.h:51 | 整个视口同步子系统（eventFilter 光标同步 georef_dual_window.cpp:214-233、 extent 同步 :246-264、updateCrosshair → crosshairPos… |
| AG-01-F01 | #2312 | src/agent/interaction_tool_registry.cpp:1052 | get_lineage/data:get_lineage 的 handler 对非字符串 asset_id 直接 asString() 抛 Json::LogicError；两条执行面均有 catch 兜底、不会崩溃… |
| AG-01-F02 | #2312 | src/agent/mcp_server.cpp:2531-2544 | interaction_tool_registry.cpp:833-838 的注释声称 "#1452 … the same shape McpServer::handleListLayers already inde… |
| AG-02-F02 | #2312 | src/agent/data_platform_tools.cpp:814-820 | dataset:leakage_audit mode=run 的三个可选阈值参数用无 ok 指针的 QVariant::toDouble()，无法转换的输入静默归 0.0（=检查关闭），负值也无校验；dataset:… |
| AG-02-F03 | #2312 | src/agent/data_platform_tools.cpp:659-677 | dataset:leakage_audit mode=run 的 assembleAuditSamples 无行数/内存上限（同文件同类扫描器均有 kMaxCatalogScan=10000 上限），大库上一声调用即… |
| AG-02-F04 | #2312 | src/app/teaching/lab_validate_service.cpp:66-71 | verifyVector 的修复（#634 把 feature count 改为 force=0）与同一函数里 GetExtent 的 bForce=1 自相矛盾——换了一个入口做同样的全量扫描；且整个验证/评分链路… |
| AG-03-F02 | #2312 | src/agent/raster_display_service.cpp:42-58 | bandStatistics 虽有 250000 采样上限，但仍要对数据源做实际读取；同步阻塞 GUI 线程（U2）。 |
| AG-03-F03 | #2312 | src/agent/workspace_state.cpp:141-159 | 若 grounding 工具确实在 keeper 线程执行（AgentToolHost 的 ownerThread() 判定暗示 keeper 有独立线程），这是跨线程 QObject 访问；且若另一线程持 QgsP… |
| AG-03-F04 | #2312 | src/agent/contracts/spatial_contracts.cpp:458 | validateExecutionPlan 对 "id"/"step" 为对象/数组的 step 直接 asString() 抛 Json::LogicError，验证器自身违反"返回 problems"契约；当前仅… |
| AG-04-F01 | #2312 | src/agent/harness/recipe_catalog.cpp:160 | recipe loader 的 kind/recipe_id/schema_version 读取无 isString 门，一个坏 recipe 文件使 reload() 抛 Json::LogicError 且因 m… |
| AG-04-F02 | #2312 | src/agent/harness/tool_shortlist.cpp:224 | boundedFilter 只裁剪了用于回显和 scoreCandidate 的副本（209-211 行），打分主循环直接迭代原始数组，O(工具×N + 算子×N) 且每项重复构造 lowered 字符串——与本文件… |
| AG-04-F03 | #2312 | src/agent/harness/tool_shortlist.cpp:381 | harness:tool_shortlist 的 limit 越过 isIntegral() 型检后在 asInt() 处抛 Json::LogicError，MCP 边界兜成无 errorCode 的 untype… |
| AG-04-F04 | #2312 | src/agent/harness/capability_graph.cpp:335 | harness:resolve_intent 的 understanding、instantiate 的 bindings 子字段在 schema 无类型声明下直达 asInt/asBool/asString，对象/… |
| AG-04-F05 | #2312 | src/agent/harness/recipe_tools.cpp:191-199 | 该块的注释自称"Validate compile-ability immediately so the agent sees typed issues now rather than at execution tim… |
| AG-04-F06 | #2312 | src/agent/harness/capability_relations.cpp:503 | 注释声称"the grid fixer precedes everything"，实现只保证了 fixer 在前，没有保证其余节点可达；任何源自 grid_fixer 的图边都会造成无声截断。已核对 data/pro… |
| AG-05-F02 | #2312 | src/agent/harness/plan_tools.cpp:136 | harness:repair_plan 等工具对 steps/outputs/inputs 标量元素与字符串布尔值直接 get()/asString()/asBool()，抛 Json::LogicError；三个执… |
| AG-05-F03 | #2312 | src/agent/harness/workflow_ir.cpp:294 | workflow IR 链（readWorkflowIr/analyze/lower/repair）对模型输出中类型混淆的 kind/max_ram_mb/deterministic 等字段直接 asString/a… |
| AG-05-F04 | #2312 | src/agent/harness/workflow_explain.cpp:212 | off-by-one——恰好超出 1 条时"如实上报截断"的契约（头文件 "reports truncation honestly"）失效；causes_total=9 但 causes 只有 8 条且无 trunc… |
| AG-05-F05 | #2312 | src/agent/harness/workflow_facts.cpp:533-543 | 注释声称"只填 scene 未声明的槽位"，实现是无条件按位覆盖——声明与实现相反（S3）；且 dates 数组只包含有时间的 scene（无时间的 scene 不占位），并行数组按下标对齐时还会**错位**。被覆盖… |
| AG-05-F06 | #2312 | src/agent/harness/plan_tools.cpp:1706-1711 | 计划的**交付物**缺失被降级为 warning 而非 FAIL——计划承诺的产品不存在时运行仍报 completed（A5/S1：不可用证据读作部分成功）。空产物集的对称场景已 fail-closed（1678-1… |
| AG-06-F01 | #2312 | src/agent/harness/run_loop.cpp:427-430 | transient 判别的第一个条件是死条件；只有失败消息恰好含 "timed out" 才会发 retry_transient 提案。 |
| AG-06-F03 | #2312 | src/agent/harness/scientific_preflight.cpp:517 | min-scene 阻断只信 scene_count 标量，dates 数组本身就是场景数证据（行 522 起还在用它做排序检查）；场景数证据可用却被读作"未验证"。 |
| AG-06-F04 | #2312 | src/agent/harness/scientific_preflight.cpp:1234 | 本文件 745 行（inference 打包）与 workflow_analysis.cpp:231 都用共享闭表 isGeographicAuthid（注释明言"shared … so both layers ag… |
| AG-06-F05 | #2312 | src/agent/harness/context_checkpoint.cpp:434-439 | harness 会话文档读取端（context_checkpoint.cpp:434-439、:185-197、:485）对值类型零门控，畸形 JSON 触发 Json::LogicError；两个分发边界（mcp_… |
| AG-06-F06 | #2312 | src/agent/harness/evidence.cpp:265 | 对照同仓库 context_checkpoint.cpp:351-356、389-390（B-17：>64KiB 拒读、不全量缓冲），证据读取路径没有大小上限；A3 面上"文件读入无界即 OOM 面"。 |
| AG-07-F01 | #2312 | src/agent/harness/curriculum_catalog.cpp:386 | curriculum_catalog.cpp:386 校验器对非字符串先修元素反而抛 Json::LogicError（消息串无条件 asString，与 :381-383 的守卫不对称）；当前唯一调用方是 test… |
| AG-07-F02 | #2312 | src/agent_loop/scientific_agent_session.cpp:455 | scientific_agent_session.cpp:455 blocked 分支对 PreflightReport.checks 逐元素裸 asString，而 in-tree 唯一写对象的实现是测试用 fak… |
| AG-07-F03 | #2312 | src/agent/harness/curriculum_progress.cpp:227-231 | 分母只数课程内 lab，分子数全部完成键——分子可大于分母；同时 completed_lab_ids 输出（只输出 allLabs 交集）与 overall_percent 自相矛盾。 |
| AG-07-F04 | #2312 | src/agent/harness/curriculum_progress.cpp:98 | 契约说"valid progress document"，实现只做 schema 一项检查（等价于 validateDoc 的第一关）。无效文档能被 markCompleted"成功"写入并被静默修复/覆盖，事后 v… |
| AG-07-F05 | #2312 | src/agent/harness/lab_copilot.cpp:506 | lab_copilot.cpp:506/:573 对模型可注入的 role 字段裸 asString（同函数 kind/lab_id 均有守卫），对象型 role 触发 Json::LogicError，被 MCP … |
| AG-07-F06 | #2312 | src/agent/harness/lab_diagnostics.cpp:62 | lab_diagnostics.cpp:62-63/77-78 四个字符串字段裸 asString，违反头文件 "nothing throws" 显式契约；模型可注入的对象型 observation 成员（schem… |
| AG-07-F07 | #2312 | src/agentbench/evaluator.cpp:343-359 | O(n²) 对比较 + 每对两次全量 JSON 序列化 ≈ 10¹⁰ 次序列化，套上 reproducibility 双 pass。不比较哈希/长度预筛，直接全量序列化。 |
| AG-08-F02 | #2312 | src/agent/cartography/quality.cpp:713 | quality.cpp:713 对未经校验的 chart binding chart_id 裸 asString（本构建 jsoncpp 对 number/object/array 均抛 LogicError，见 t… |
| AG-08-F03 | #2312 | src/agent/cartography/typography.cpp:194 | 硬换行超预算时截断未被上报——与头文件契约"overflow is never silent"（typography.h:24）和 fitTextIntoBox 的 truncated 语义直接矛盾。段内换行超预算会… |
| AG-08-F04 | #2312 | src/agent/cartography/quality.cpp:1997 | 规则与修复的适用范围不对称；该 issue 每轮修复 applied=0、preflight 复检仍 repairable，produce 修复循环（produce.cpp:220）烧满迭代上限。 |
| AG-09-F03 | #2312 | src/agent/cartography/style_spec.cpp:1000 | style_spec.cpp:1000/:163/:254 对非字符串 kind/resampling/blend_mode 裸 asString（违反"返回 problems"契约），坏样式文件使 StyleReg… |
| AG-09-F04 | #2312 | src/agent/cartography/solution_registry.cpp:170 | solution_registry.cpp:170/:240-241 对非字符串 kind/quality_grade、:456-457 对未经形状校验的 title/description/keywords 裸 a… |
| AG-09-F05 | #2312 | src/agent/cartography/cartography_tools.cpp:997 | cartography_tools.cpp:996 的 compactTemplateSummary 漂移回未守卫版本（registry.cpp:1182 同名函数已 isString 守卫），顶层 descript… |
| AG-09-F06 | #2312 | src/agent/cartography/produce.cpp:170-173 | ProduceResult.quality 在失败分支被当"问题列表"复用（数组），而 JSON 投影只接受 object 型 quality——错误细节在最后一步被吞。校验失败的完整清单只能靠重跑 cartogra… |
| AG-10-F01 | #2312 | src/agent/spatial_tools/temporal_workspace_tools.cpp:617 | temporal_workspace_tools.cpp:617 在判型前先取 searchResponse["features"]，:618-619 的顶层数组支持永不可达；result_json inline 数… |
| AG-10-F02 | #2312 | src/agent/spatial_tools/temporal_collection_tools.cpp:505-510 | SpatialToolResult::toJson()（spatial_tool.h:56-70）失败分支只序列化 error，不输出 output；MCP handleSpatialToolCall（mcp_ser… |
| AG-10-F03 | #2312 | src/agent/spatial_tools/capability_tools.cpp:146-153 | authid 提取算法把 authority 名当成了完整 authid；代码编号恒被丢弃。 |
| AG-10-F04 | #2312 | src/agent/spatial_tools/result_assessment_tool.cpp:226 | spatial:assess_result/spatial:sample_pixels 的嵌套参数值（expectations.value_min、points.lon/lat、fields 元素）无类型守卫，错型输… |
| AG-10-F05 | #2312 | src/agent/spatial_tools/temporal_workspace_tools.cpp:590 | stackLimit 约束了递归深度，但文档体积无上限——A3“无界读入即 OOM 面”。同文件其他工具（governance、io_tools hash 预算）都给了预算，此处遗漏。 |
| AG-11-F01 | #2312 | src/agent/layout_tools/layout_tools.cpp:149 | layout_tools.cpp 多处（:149/151/639/1201）jsoncpp 错型访问缺守卫，MCP 面因门只查顶层标量而数组元素穿门、AgentToolHost 面无门，抛 Json::LogicEr… |
| AG-11-F02 | #2312 | src/agent/mapspec/mapspec.cpp:1470 | upgradeMapSpec 对 items[].kind 缺 isString() 守卫，错型 kind 使 cartography:produce 以无码异常文本失败，违背 mapspec.h:142 "malf… |
| AG-11-F03 | #2312 | src/agent/mapspec/mapspec.cpp:544 | appendMapSpecItem/findMapSpecItem/removeMapSpecItem 对 id 缺 isString() 守卫，畸形文档使 patch/remove/explain 类 cartog… |
| AG-12-F01 | #2312 | src/agent/tool_catalog/agent_tool_catalog.cpp:440 | AgentToolCatalog::searchTools 的 schema 属性过滤（agent_tool_catalog.cpp:440）对数组型 "type" 缺 isString() 守卫，单个畸形 cust… |
| AG-12-F02 | #2312 | src/agent/tool_catalog/agent_tool_catalog.cpp:685 | --export-tools/--export-openai-tools CLI 路径（main.cpp:250）对 toOpenAiToolDefinition() 无 try/catch，normalizedIn… |
| AG-12-F03 | #2312 | src/agent/runtime/agent_tool_host.cpp:855-864 | 读发现类空间工具中，几何配准含 GDALOpen（网络路径/慢盘无界）与 CPU 匹配，asset:export 含同步文件写——都在 GUI 线程上无进度、不可取消地运行；与 docs 的 thin-client/… |
| AG-13-F01 | #2312 | src/agent_ops/task_center_executor.cpp:244-255 | getTaskInfo 查不到行被当作"任务失败"，而 task_center.h:359 明确注明行清除后应改用 isExecutionQuiescent(jobId)（job 记录可存活）判断；执行器没有用这条判… |
| AG-13-F02 | #2312 | src/agent_ops/repair_approval.cpp:235-248 | 审批门的安全性（#1733 的"密钥不离开 coordinator"前提）依赖操作系统的熵源；注释只声明了 Linux 行为，未对 Windows/MinGW 的确定性 random_device 兜底（未用 RAN… |
| AG-14-F01 | #2312 | pi/exp-rs-spatial.ts:68 | catalogDrift 是模块级单例而注册集是闭包级状态，默认导出不复位（pi/exp-rs-spatial.ts:65/300），同进程 session 替换后 drift 门按上一会话的陈旧比较结果放行/误拒、… |
| AG-15-F01 | #2312 | pi/knowledge/capability-classification.md:15 | 真实算子 schema 把 bands 声明为 **1-based 整数数组**（rs_model_task_operators.cpp:43-51、rs_inference_operator.cpp:215-226… |
| AG-15-F02 | #2312 | pi/README.md:74 | 实际默认值是 …,mission,asset（pi/exp-rs-spatial.ts:128，注释明说 asset 含 GOAL 05 产物生命周期工具）；README 的文档化默认值漏掉 asset。同一漂移也存… |
| AG-15-F03 | #2312 | pi/knowledge/capability-classification.md:163 | 算子 schema 只有 algorithm/bands/k/maxSamples/output/scale（rs_kmeans_operator.cpp:94-120，sidecar rs-kmeans-class… |
| AG-15-F04 | #2312 | pi/knowledge/capability-optical.md:23 | 处置文本引用了一个从未声明过的参数（可能来自旧版 apply_mask 的 API）；实现里掩膜语义固定为"band 1，value > 0 = masked"。 |
| AG-15-F05 | #2312 | pi/knowledge/capability-raster_spatial.md:60 | 算子没有最大孔洞面积参数（所有闭合孔洞无条件填充，"局限"行也如此声明），失败模式描述了一个不存在的旋钮。 |
| AG-15-F06 | #2312 | pi/knowledge/capability-raster_spatial.md:356 | 失败模式假设存在一个不存在的"统计量名称"参数（疑似从 gdal/other 工具族的 zonal 契约复制而来）。 |
| X-AG-01-F01 | #2313 | src/agent/harness/context_checkpoint.cpp:658 | 6 个被实现的参数在 schema 中未声明。schema 驱动的客户端（或照 schema 组参的模型）不会传它们 → checkpoint 落盘时历史字段全空。 |
| X-AG-01-F02 | #2313 | src/agent/data_platform_tools.cpp:1297 | #2163 的修复（split_role 过滤）依赖一个 schema 未声明的参数；声明了的 split_role 在不传 undeclared 参数时**永远匹配空集**。 |
| X-AG-02-F02 | #2313 | src/agent_ops/operations_coordinator.cpp:76 | 文档承诺的门覆盖面与实际接线不符；教学宿主显示的自治等级与门实际评估的策略解耦。 |
| X-AG-03-F06 | #2313 | src/agent/harness/evidence.cpp:267-292 | evidence.cpp:269-274 的 parse 在类型守卫 try 之外且无 stackLimit pin，深嵌套的 <output>.verification.json sidecar 使 Json::E… |
| X-AG-04-F01 | #2313 | src/agent/harness/harness_verification.cpp:390 | 声明的期望在证据收集不到时被**静默丢弃**，而不是像本仓库自己的教义那样落成 Indeterminate/honest warning（对照 check_runner.cpp:84 "Unknown kinds a… |
| X-AG-04-F02 | #2313 | src/agent/lab_grader_kernels.cpp:387 | "accepted but inert" 的断言形状——正是 verify_types.cpp:187（"vacuous check"）、 faultlab #1464（"accepted-but-inert"）明确… |
| X-AG-04-F03 | #2313 | src/agent/harness/scientific_preflight.cpp:517 | 同一函数对"完全无事实"给 honest warning（:496-499），对"一半事实"却零提示—— 部分证据比无证据更受优待，方向反了。 |
| X-AG-05-F01 | #2313 | src/agent/harness/run_loop.cpp:51 | run_loop.cpp:51/76/99 的三张无锁 static 账本依赖"工具执行面已串行化"的注释假设，而同仓库在 plan_tools.cpp 对同一假设已明确弃用并加锁；当前 harness:diagno… |
| X-AG-05-F02 | #2313 | src/agent/mcp_server.cpp:1266 | 自治阶梯的 L0/exam/AUTONOMY_* 拒绝只存在于 harness:execute_plan 与 labAsk 两条路径；engine 级直提面完全绕开。默认 research 策略是 L5/agent（… |
| X-AG-06-F02 | #2313 | src/agent/contracts/spatial_contracts.cpp:59 | mask 角色词表在 3 处各自手写且集合不同：spatial_contracts isMaskRole（无 scene_classification，且**大小写敏感**）、workflow_facts isMas… |
| X-AG-06-F03 | #2313 | src/agent/harness/workflow_facts.cpp:754 | 生产方（inspect，1-based，与 GDAL/style_spec.cpp:152 asInt() < 1、output_verifier.cpp:757 "bands are 1-based" 一致）与该消… |
| X-AG-06-F04 | #2313 | src/workflow/workflow_ir_v2.cpp:135 | v1Port 的期望形状与 golden fixture 一致、与真实生产方词表相反。fixture 本身喂给 readWorkflowIr 会因 unknown artifact fact key: resolut… |
| SP-01-F01 | #2314 | src/workflow/pipeline_run_coordinator.cpp:741-862 | 派发列表跨同步信号发射存活；派发循环与 onNodeFinished 均不校验"节点是否仍处于可执行状态/run 是否已终态"。类内其余路径（析构、hash 泵、#1158 取消消费）都有显式防护，唯独这条 defe… |
| SP-01-F02 | #2314 | src/workflow/workflow_run_coordinator.cpp:936-944 | #1448 的释放前提是"终态 checkpoint 已持久、run 已死"，但 #2123 的重试重开路径可以在捕获与释放之间复活 run；两契约在窗口内互相矛盾，没有互斥保护。 |
| SP-02-F01 | #2314 | src/workflow/workflow_repair_engine.cpp:155-157 | WorkflowRepairEngine::applyRepairPlan 用 insertOperatorId.mid(3) 生成 adapter id，对 5 字符前缀的 gdal:reproject 产出含 '… |
| SP-02-F02 | #2314 | src/workflow/workflow_ir_v2.cpp:492 | WorkflowIR::migrateFromV1（workflow_ir_v2.cpp:462-497）对含重复节点 id 的 V1 文档以"最后同 id 节点 + 按条目递增的 inputIndex"索引 inp… |
| SP-02-F03 | #2314 | src/workflow/artifact_gc.cpp:237-247 | 先删 sidecar 后删主文件的顺序，恰好把"主文件存活但 sidecar 缺失"这个最坏窗口最大化；单文件的 rename-then-delete 只保证单文件原子性，不保证集合原子性。头文件契约与之相反。 |
| SP-02-F04 | #2314 | src/workflow/ir2_registry_node_executor.cpp:277-279 | IR2 registry 节点执行器的执行前预清理（ir2_registry_node_executor.cpp:277-279）对被非 "input" 参数（mask/reference 等）引用的声明 outpu… |
| SP-02-F05 | #2314 | src/workflow/workflow_ir_v2.cpp:419 | 这正是 ir2_registry_node_executor.cpp:31-34 注释里点名的 fail-open 模式（"defaults executed as if the user configured no… |
| SP-03-F01 | #2314 | src/verification/render_teaching.cpp:496-509 | renderTeaching 的空 reasons 兜底（render_teaching.cpp:496-509）会对 verdict=unverified 的报告输出 trustworthy 词汇原句，违反 ren… |
| SP-03-F02 | #2314 | src/verification/packs_builtin.cpp:290-294 | scientificContractFor 的三个派生检查字面量故意留在家族闭词汇之外（packs_builtin.cpp:290-328），导致派生 pack 对任何 operator 恒带 SPEC_INVALI… |
| SP-04-F01 | #2314 | src/grader/grader_matcher.cpp:42-53 | 判定某阶段"已满足"存在两套口径——criterion 匹配接受 acceptedAlternatives，而序检查的前置满足探测与 requiredStages 探测只接受精确 key。同一份证据下两个特性给出矛盾… |
| SP-05-F01 | #2314 | src/recipes/lab_document.cpp:214 | lab_document.cpp:214 对 duration_minutes 裸 asInt()，字符串值抛 Json::LogicError，逃出 parseLabDocument/loadLabDocument… |
| SP-05-F03 | #2314 | src/contracts/determinism_census.cpp:42-51 | 同库其余每个扫描面解析器（lab_document.cpp:335、lab_source.cpp:166、 provider_interfaces.cpp:112、scientific_recipe.cpp:43）都… |
| SP-05-F04 | #2314 | src/contracts/snapshot_diff.cpp:47-50 | snapshot_diff.h:7-10 声明 "every snapshot drift must render as a readable, attributable diff"，h:29-30 又说 censu… |
| SP-05-F05 | #2314 | src/contracts/graph_assembly.cpp:195-222 | 同文件 :80-96 专门造了 readSurface 并注释 "A missing file must be reported as a bounded assembly gap ... otherwise a r… |
| SP-05-F06 | #2314 | src/recipes/lab_source.cpp:103-104 | lab_source.cpp:103-107（filesWithSuffix）与 provider_interfaces.cpp:96-100（collectIds）的 range-for directory_ite… |
| SP-06-F01 | #2314 | src/planner/planner_proposal.cpp:246-272 | 该文件头自declared威胁模型是"UNTRUSTED INPUT"，但 RAM/成本类预算检查信任提案自报的聚合值，从未从 steps 重算（sum(step.estimatedRamMb) 与 max(step… |
| SP-06-F02 | #2314 | src/planner/planner_proposal.cpp:211-236 | 基线规划器为每个 analysis 步从 currentDomain 事实生成 numeric_domain 前置（planner_core.cpp:546-552），并对域缺口强制 bridge。提案校验器声称"a… |
| SP-06-F03 | #2314 | src/planner/planner_core.cpp:376-456 | 当 align 与 calib 同时存在时，align 步（无 expectedTransitions，数据流上无效果）的输出成为孤儿，calib 与 analysis 的显式图线指向未对齐的数据；"cross-sc… |
| SP-07-F01 | #2314 | src/explain/adapters/provenance_file_evidence.cpp:250-251 | provenance_file_evidence.cpp:250-251 对 provenance JSON 的 elapsedMs 无 isfinite/范围守卫直接 static_cast<long long>(… |
| SP-07-F02 | #2314 | src/science_context/broker.cpp:155 | 锁内做无界外部 IO（A9"持锁做 IO"）。锁的动机（缓存键一致性快照，R14-E review 7）只覆盖 mCapFacts/mRecipes/mAssets 的元数据读取，resolver IO 不需要也不应… |
| SP-07-F03 | #2314 | src/science_context/agent_adapter.cpp:359-361 | total 报的是截断后的条数，truncated 恒为 false——与 exp.science_context.v1 bundle 里一丝不苟的 TruncationMeta（droppedRecipes/tru… |
| SP-08-F02 | #2314 | src/study/study_runner.cpp:246-250 | 头文件自述的 truthful-state 契约（ADR 0130，"every SUBMITTED point ends as exactly one of recorded/failed/cancelled"）在… |
| SP-08-F03 | #2314 | src/scientific_state/teaching_view.cpp:88 | valueForClaim 的 substr(close+2) 对以 ']' 结尾的 claim path 抛 std::out_of_range，违反 teaching_view.h:34 的 "never thr… |
| SP-08-F04 | #2314 | src/scientific_state/model_sidecar.cpp:90-104 | 同模块 asset_state_json.cpp 的约定是 withinArrayCap **拒绝超限文档**（"refuse before materializing"），头文件也宣称 "Untrusted-inp… |
| SP-09-F02 | #2314 | src/faultlab/fault_expectations.cpp:137-140 | truth_is 作用于 number observable 时判定对象是一个从不被写入的幻影布尔，而不是"relation not defined for number observables"的 fail-clo… |

