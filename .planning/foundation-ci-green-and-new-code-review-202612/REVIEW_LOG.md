# REVIEW_LOG — foundation-ci-green-and-new-code-review-202612

三份独立审查的发现与处置（gate 6 核验本文件）。格式：

| ID | 级别 (P0/P1/P2/P3) | 文件:行 | 发现 | 处置 (fixed/justified/deferred-owned-by-<PR#>) | 证据 |
| --- | --- | --- | --- | --- | --- |

## Review #1 — R2–R4 新代码对抗审查（子代理 #2，输入 = BASELINE §4 范围）

审查基点 master `2ce21996`；主对象 23 新文件全读 + 次对象 3 文件全读（覆盖度见 PR_BODY 附录）。发现 2×P1、3×P2、8×P3、1 suspect、P0=0。

| ID | 级别 | 文件:行 | 发现 | 处置 | 证据 |
| --- | --- | --- | --- | --- | --- |
| R2-01 | P1 | src/agent/widgets/results_panel_widget.cpp:266（同根因 :349，指针来源 :247） | onExport/onDiscard 持有指向 `m_lastRecords` 内部的裸指针跨模态对话框（嵌套事件循环）使用；dock 的 assetAdded→scheduleRefresh 250ms 去抖在模态循环里触发 `refresh()` 整体重赋 `m_lastRecords` → 返回后 UAF 读 | **fixed**（打开模态对话框前按值拷贝 record，两处同修）+ 回归用例 | 三段代码互证：:247 / agent_copilot_dock_widget.cpp:397-400 / :132 |
| R2-02 | P1 | src/app/dialogs/data_doctor_dialog.cpp:296；stac_browser_dialog.cpp:299 | 池线程上解引用/拷贝 QPointer（`marshalTo(self.data(),…)` 且内层 lambda 按值拷 `self`）——两文件自身注释承认的 GUI 线程析构竞态 | **fixed**（改为 marshal 到 qApp，QPointer 只在 GUI 线程 lambda 内解引用；stac_browser_dialog.cpp:404 已有正确惯用法）+ 回归用例 | 同文件 ：404 正确形对照 |
| R2-03 | P2 | results_panel_widget.cpp:276（同根因 governance_tools.cpp:1066、outputs_commands.cpp:370；显示侧 :299） | `QString::toStdString()`（UTF-8）喂 `std::filesystem::path` → Windows/MSVC 按 ACP 误读非 ASCII 路径；反向 `fromStdString` 展示 mojibake | **fixed**（results_panel_widget 两处 in-scope）；governance_tools.cpp / outputs_commands.cpp 不在本文 Write scope → 记 OUT_OF_SCOPE（PR_BODY 列明） | 仓内既有 pathFromUtf8 seam（portable）对照 |
| R2-04 | P2 | src/geospatial/cog/cog_remote.h:38 + .cpp:85 | 远端 COG 探测 `blockPrivateNetworks=false` 默认关，与结构校验的 `SICNU_COG_ALLOW_PRIVATE` fail-closed 门不对称 → 用户 href 的 SSRF 探测面默认开 | **deferred-owned-by-2265**（#2265 正是该出口门禁收敛 PR，文件其所有） | cog_validator.cpp:89-101 有门，probe 侧无 |
| R2-05 | P3 | output_export.cpp:652 | manifest destination 用 weakly_canonical 的 ec 未检查 → 失败写空 destination（verify 不受影响） | **justified**（自描述性瑕疵；该 ec 随后 :690 被覆盖，无控制流影响；修复收益低） |  |
| R2-06 | P3 | mcp_resources.cpp:299 | blob 路径缺 ：327 已有的第二次 symlink 复检（≤8MiB 分支），同威胁两种姿态 | **fixed**（读前加同款 symlink_status 复检）+ 回归断言 | :326-333 注释自证 |
| R2-07 | P3 | mcp_resources.cpp:347（:291 陈旧值） | 增长越过 8MiB 落 manifest 分支时 sizeBytes 报 stat 旧值、sha256 为新内容 → manifest 自相矛盾 | **fixed**（落分支前重取 file_size 刷新） |  |
| R2-08 | P3 | output_export.cpp:107-108 | 碰撞循环 attempt<100 耗尽后返回仍重复的名字 → :603 overwrite_existing 静默覆盖 | **justified**（assetId 为 UUID，100 次碰撞实际不可达；失败模式需同机同用户竞速） |  |
| R2-09 | P3 | data_doctor_dialog.cpp:396-411 | cancelled/timeout 但带部分 findings 的 item 不显示不完整标记；:428-429 注释声称的"first row repeats the state"无对应实现 | **fixed**（非 completed 项首行附加 state；并修注释漂移）+ 回归断言 |  |
| R2-10 | P3 | cog_remote.cpp:37 | `check.get("verdict","").asString()` 对非字符串 verdict 抛 Json::LogicError 无捕获 → pool lambda 逃逸 qTerminate | **deferred-owned-by-2265**（文件属 #2265；当前唯一生产者恒写字符串，潜伏项如实随 PR） | cog_validator.cpp:50-57 |
| R2-11 | P3 | output_export.cpp:580→603 | symlink 复检与 copy_file（跟随链接）间 TOCTOU；需同机同用户写者 | **justified**（信任域内；窗口已被 :580 有意收窄，非回归） |  |
| R2-12 | P3 | output_retention.cpp:111-121 | quota 清扫把 sizeBytes≤0 记录按 0 计额仍 Purge 且不减 liveBytes，契约未写明 | **justified**（确定性、header 注释背书；补一行 header 契约说明） |  |
| R2-13 | suspect | output_export.cpp:531-539 | staging 目录（dest 父目录下固定名前缀）可被预置 symlink 穿透：create_directories 跟随链接 → staging 落别处 / rename 把 symlink 发布为 destDir | **fixed**（staging 用 create_directory（非 directories，带 O_EXCL 语义）+ 创建后 is_symlink 复核失败重试）+ 确定性夹具回归 | 验证方法：dest 父目录预置 `.exp-rs-export-*` dangling symlink |

justified 复核（6 条上波辩护）：S2-P2-11 / S2-P2-12 / S2-P3-21 / R3-2 / R3-3 / R2-2(pi-sdk) 全部**成立**，细节见子代理报告（PR_BODY 附录 B）。

P1 修复的回归用例：R2-01 → `tests/test_results_panel_wave3_modal_refresh.cpp`（模态循环中触发 refresh，断言导出/丢弃仍指向原 record）；R2-02 → `tests/test_dialog_wave3_pool_marshal.cpp`（对话框析构与池任务并发，QPointer 只在 GUI 线程解引用）。命名遵循 Autonomy default #3（`test_<module>_wave3_<topic>`）。

## Review #2 — Phase 6 交叉复审（子代理 #2）

（待 Phase 6 回填）

## Review #3 — Phase 6 Standards/Spec 审查（子代理 #3：AGENTS.md 四准则 + Completion gate 逐条）

（待 Phase 6 回填）
