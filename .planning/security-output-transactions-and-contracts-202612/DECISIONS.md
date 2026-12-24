# DECISIONS — security-output-transactions-and-contracts-202612

autonomy=full：每条决策记录 = 备选项 + 采用默认 + 依据。追加式，勿重写历史条目。

## D-001 Phase 0 · track 认领清单复核

- 备选：(a) 21 条全部保留 (b) 发现重叠则移除
- 采用：**(a) 21 条全部保留**。逐条 `gh issue view` 核对：全部 OPEN，#2863 认领 25 条（14 P0+11 P1…正文 17 个+3 重复）、#2864 认领 5 条，与本 track 21 条零交集。

## D-002 Phase 0 · 与开放 PR 文件重叠的处置

- 备选：(a) 所有重叠文件一律 deferred (b) 按 GOAL 指定 + hunk 核对分级
- 采用：**(b)**。GOAL 明文指定的两个文件按其裁决：
  - `src/geospatial/fabric/catalog_service.cpp`（#2775 不在本 track 认领清单）→ 不触碰。
  - `src/operators/runtime/python_environment.cpp` → **#2773 = `deferred-owned-by-2863`**（已核对其 hunk：仅 parseBounded 迁移，不修 QLockFile 位点 → PR 合入后需后续 track 修复）。
  - 其余重叠文件（`atomic_fs.cpp`、`sensor_profile.cpp`、`rs_recode_operator.cpp`、`rs_obia_common.cpp`）逐 hunk 核对：#2863 的改动全部是 #2759 parseBounded JSON 解析迁移，与本 track 修复位点（不同函数/新增函数）不相交 → 保留修复；rebase 冲突风险低（详 BASELINE OWNED_BY_OPEN_PR 表）。

## D-003 Phase 0 · Mission ≥50% 覆盖停止条款

- 核对：#2863+#2864 认领集合与本 track 21 条零交集 → 覆盖率 0% → 不触发。

## D-004 staged-publish 助手命名（Autonomy default #3）

- 备选：(a) 新增 `sicnu::publish::stagedWrite()` (b) 沿用 `atomic_fs` 既有命名
- 采用：**(b) 沿用 `atomic_fs` 既有命名**。`atomic_fs.h` 已有完整契约（`reservedStagedPathFor` / `stagedPathFor` / `fsyncFile` / `publishStagedFile` / `discardStaged` / `writeFileAtomic` / `publishStagedGroup`），五个写入点均可薄接入；不新增平行 API。仅当出现无法薄接入的共同样板时才在 `atomic_fs` 命名空间内加薄 helper（Phase 1 定）。

## D-005 是否新增 ADR（Autonomy default #3）

- 备选：(a) 新增 `docs/adr/0215-staged-output-publication.md` (b) 不新增
- 采用：**(b) 不新增**。staged 发布已是仓库既定约定（ADR 0214 §5 "staging dir + single rename"、`atomic_fs.h` 契约头注释、raster_clip/ROI 导出/分类器组发布先例），本 track 是"统一接入"而非新决策。0215 留空不复用（撞号顺延规则）。

## D-006 修复位点以 issue 正文为准（GOAL Write scope 文件名偏差）

- GOAL 列出的文件名（如 `rs_modis_georeference_operator.*`、`rs_sar_speckle_operator.*`、`scripts/**/elf_dep*`、`src/plugins/framework/plugin_runtime_host.cpp`）与 issue 正文"位置"（`satellite_products.cpp`、`sar_speckle.cpp`、`scripts/report_bundle_dependencies.py`、`src/plugins/host/plugin_host_{session,process_runtime}.cpp`）存在偏差。
- 采用：**以 issue 正文"位置"为准**（GOAL Phase 0 step 6 明文），GOAL Write scope 已预留"存在者；另有同名功能文件 Phase 0 以 git grep 定位"。偏差清单：
  - #2762/#2763 → `src/processing/algorithms/satellite_products.cpp`
  - #2761 → `src/processing/algorithms/sar/sar_speckle.cpp`
  - #2783 → `src/plugins/host/plugin_host_session.cpp` + `plugin_host_process_runtime.cpp`
  - #2784 → `src/dataset/dataset_store_samples.cpp` + 调用方 `src/agent/data_platform_tools.cpp`（WP D 交付物明文"annotation 查询补 dataset_version_id"）
  - #2796 → `scripts/report_bundle_dependencies.py`
- 以上均不在任何开放 PR 文件清单内，无归属冲突。

## D-007 #2782 调用方修改的 scope 判定

- 备选：(a) 只改 sdk 内部、保留裸指针签名（不满足 Completion gate 3）(b) 改签名 + 同步 2 个调用方（`main_window.cpp:322`、`plugin_manager_dialog.cpp:162`）
- 采用：**(b)**。Completion gate 3 要求接口不再以裸指针形式返回，调用方同步是"直接必需的最小修改"（AGENTS.md Surgical Changes 的 Local Isolation 允许任务直接要求的行）。

## D-008 测试目标组织（Autonomy default #3）

- 备选：(a) 每条 issue 一个新测试目标（21 个新 CMake 目标）(b) 并入同模块既有测试目标、按 issue 号命名用例
- 采用：**优先 (b) 并入**（模块已有测试目标时）；无合suitable 目标时新建 `tests/test_<module>_ocr_p1_<issue#>.cpp`。Completion gate 的 `-R '_ocr_p1_<n>'` 正则要求用例/目标名带 issue 号——并入时用用例名（Catch2 test case 名含 issue 号即可被 ctest -R 匹配）满足。Phase 1 按各模块实际目标名落定。

## D-009 证据不足判定词（Autonomy default #1）

- 复用 `result_lattice` 三值代数（Pass/Fail/Indeterminate）；各模块保留自有 wire 拼写（如 benchmark 的 Completed/PARTIAL、debugger 的 identical/divergent/incomplete），聚合经 `latticeCombine` 映射，空证据 → Indeterminate；不新增第四种判定词。

## D-010 构建入口 preset

- GOAL envelope 写 "development preset `build-dev`"，仓库 `CMakePresets.json` 实际为 `linux-dev`（AGENTS.md §2 同）。采用 `linux-dev`（本 GOAL 优先级高于自身笔误；name 一致性以仓库预设为准）。

## D-011 OBIA 两条的处置边界（Autonomy default #2）

- #2818/#2819 以最小改动闭合契约（busy 准入纳入 rehydration、拒绝时恢复旧路径）；跨线程重设计（每任务独立 scratch 队列等）若超出最小改动 → 该部分记 `wontfix-needs-design`，Phase 4 落定具体切分。

## D-012 Phase 6 · 后至 PR #2869 认领重叠的处置（审查 R1-01）

- 触发：审查 #1 复核时发现当前开放 PR 从 Phase 0 的 2 个变为 6 个（#2863/#2864 + 新增 #2866 #2867 #2868 #2869）。主代理已亲自复核（`gh pr list --state open`、`gh pr view 2869 --json ...`，均 exit 0，未读任何 CI/check）：
  - 主机本地时区为 UTC+8（`CST`）。Phase 0 时间为本地 `2026-12-24 00:22–00:38`（= UTC `16:22–16:38Z`，基线 commit `39178e2ce4` 提交于本地 `00:31:45 +0800`）。**#2869 的 `createdAt` 为 `2026-12-24T01:56:41Z` = 本地 `09:56:41 +0800`** —— 比 Phase 0 晚约 9.4 小时，且**晚于本分支全部 20 条代码修复的提交时间**（WP A `01:42:44`、WP B `01:47:46`、WP C `01:58:44`、WP D `02:21:46`、#2796 `02:29:09` 本地，均已落 commit）。Phase 0 时开放 PR 只有 #2863/#2864（创建时间 `13:37Z`/`14:42Z` = 前一日 `21:37`/`22:42` 本地，均早于 Phase 0），认领交集 = 0；#2866/#2867/#2868 分别创建于 `19:06Z`/`20:54Z`/`20:56Z`（本地 `03:06`/`04:54`/`04:56`），也都在 Phase 0 之后。
  - #2869 分支 `zcode/p1-batch3-202612`，base 为 **`zcode/p1-batch2-202612`**（即 #2864 的 head，而 #2864 base 又是 #2863 的 head `zcode/p0-batch-202612`）——栈式三层未合并链，**未合入 master**。`origin/master` 仍为 `8de0c23f44`（本地 `master`、`git ls-remote origin master` 三者一致）。
  - #2869 正文认领了本 track 21 条中的 **13 条**：#2761 #2763 #2767 #2768 #2772 #2782 #2784 #2785 #2786 #2787 #2797 #2798 #2799。21 条 issue 在 GitHub 上目前仍全部 `OPEN`（因为 #2869 未合并）。

- 规则定位：GOAL「Phase 0 step 3」的认领剔除与 ≥50% 停止条款写在**基线审计（动工前）**步骤内，同句明写「#2863（56 文件）与 #2864（15 文件…）的路径列入 OWNED_BY_OPEN_PR 表」「重叠的文件（`catalog_service.cpp`、`python_environment.cpp`）」——均以 Phase 0 时点的开放 PR 快照为前提。本 track 已按该规则在 Phase 0 通过门检（0% 覆盖）。后至 PR（#2869 在本分支 20 条修复全部提交完毕 7 小时之后才创建）扫入同一批 issue，不是 Phase 0 门检的追溯触发条件；且 Phase 0 的停止规则目的（避免为一个已被别人做完且已落地的 Mission 白动工）与当前事实不同（origin/master 上 21 条缺陷一个都没被修）。

- 备选：
  - (a) **保留 21 条实现与测试**，在 DECISIONS（本节）、PR_BODY 顶部与 REVIEW_LOG 显著披露 #2869 重叠与分歧点，继续按 runbook 出 PR（不合并），由维护者决定合并取舍与顺序。
  - (b) 从本分支剔除被 #2869 认领的 13 条实现与用例，只做剩余 7 条 + #2773 deferred。后果：直接击穿 Completion gate 1–5（gate 1–4 明文要求 `_ocr_p1_(2762|2767|2768|2772|2797)`、`_ocr_p1_(2763|2769|2798)`、`_ocr_p1_(2782|2799|2783)`、`_ocr_p1_(2761|2777|2784|2785|2786|2787|2818|2819)` 回归用例 100% passed；删掉这 13 条后这些正则要么命中 0 个测试、要么红），并销毁已红绿验证且未被任何已合入代码覆盖的工作。
  - (c) 套用 Phase 0 ≥50% 停止条款现在停止、不建 PR。后果：以动工前快照门检追溯否决已完成且全绿的交付，且丢掉未被 #2869 覆盖的 8 条（其中 #2762 #2769 #2777 #2783 #2796 #2818 #2819 共 7 条为已修复非重叠成果）。

- 采用：**(a)**。理由：(1) 规则适用范围为 Phase 0 基线门检；(2) #2869 未合并且不在 master 上（甚至不直接基于 master）；(3) (b) 与 GOAL 自身 Completion gate 硬性冲突；(4) PR 契约本就是"创建不合并"，维护者拿到双方 PR 与显式重叠披露即可择优合并。
- 需要让维护者知晓的语义分歧（写进 PR_BODY 顶部披露）：
  - **#2761**：本分支用 `effectiveBandRadiometricState(src, band)` 写 dataset 级状态；#2869 用新增 `speckleOutputStateToken(src, band)`（混合波段返回空 token）并额外改 `src/operators/rs/rs_sar_speckle_operator.cpp` 写 `kGeocodeBandStatesKey` band-map。两套契约不同，合并时二选一。
  - 其余 12 条两边均为同缺陷并行实现，22 个文件基线行区间直接重叠（详见审查 #1 报告）。
  - **#2762、#2769、#2777、#2783、#2796、#2818、#2819 这 7 条修复只有本 track 提供**（#2869 未认领），加上 #2773 的 `deferred-owned-by-2863` 追踪，本 PR 仍具独立不可替代价值。

## D-013 Phase 6 · R1-02 新开放 PR 文件重叠快照与冲突预案

- 当前（Phase 6 时点）6 个开放 PR 的文件清单与本分支实际修改文件（58 个）的交集：
  - #2863：仅 `src/operators/rs/rs_recode_operator.cpp`（hunk 基线行 270+ vs PR 1-6 / 104-114，文本与语义均不相交）。
  - #2864：0 个交集。
  - #2866 / #2867：`.gitignore`、`CHANGELOG.md`、`tests/CMakeLists.txt`。
  - #2868：`.gitignore`、`tests/CMakeLists.txt`。
  - #2869：24 个文件（其中 22 个 hunk 区间与 #2869 直接重叠，见 D-012）。
- 预案（本 track 不修改他人 PR、不猜测其合并顺序）：
  - runbook 的 `git rebase origin/master` 在 origin/master 仍为 `8de0c23f44` 时为空操作；若 push 前 master 移动（例如 #2866/#2867 已合入导致 `.gitignore` 白名单块或 `CHANGELOG.md` 顶部小节文本冲突），按「保留双方 `.gitignore` 白名单行并集、保留双方 CHANGELOG 小节上下并存」解决（worktree 内正常 rebase 冲突解决，非跨目录删除、非 force push——若 rebase 改写已推送历史则严禁 force push，改为不动已推送提交）。
  - 本 track 首次 push 用 `git push -u origin zcode/security-output-transactions-and-contracts-202612`（新分支首次推送，非 force）。

## 勘误（Phase 6 审查 #1 提出 R1-03 / R1-04；不改写上方历史条目）

- R1-03（BASELINE.md:28）：`catalog_service.cpp` 在 #2863 中的 hunk 实为 **#2759 `readJsonFile` 的 `parseBounded` 迁移**（`@@ -497,11 +498,11 @@` + 头 include），不是「#2774 collection 过滤修复」——#2774 修复实际位于 `src/geospatial/catalog/asset_query.cpp`。本分支未修改 `catalog_service.cpp`，该描述笔误对代码与裁决无影响。
- R1-04（D-001 / BASELINE.md:22）：#2863 正文认领计数原文「25 条（14 P0+11 P1…）」为计数笔误；实际 #2863 正文列出 14 个 P0 编号 + 18 个不同 P1 编号（BASELINE.md:19 已逐字列出这 18 个 P1）。无论按 25、32 还是 33 计，与本 track 21 条的交集均为 **0**。

## D-014 Phase 7（审查 R3-01）· #2772 改为真 staged 双输出 + 关句柄后组发布

- 审查发现：Phase 1 的 #2772 只把 `setCloseFirst` 提前到 `create` 前，仍直写 `outputPath` 并由 `PartialOutputGuard` 失败时删除 `outputPath` —— 违反 WP A「每条配旧成果字节不变用例」与 Gate 1「旧目标 sha256 不变」。旧测试在全新目录断言 `!exists(output)`，Linux 下 RED 也 passed（当时误记 `not-reproduced-on-linux` 并引用了不存在的 `D-012`）。
- 备选：(a) 保留 guard 重排 + 补顺序源码钉、记偏离 (b) 与其他四处一致改 staged 输出 + 旧目标字节断言。
- 采用：**(b)**。`output` 与 `errorOut` 都用 `reservedStagedPathFor` 建 staged 文件，`PartialOutputGuard` 只守护 staged 路径且 `setCloseFirst` 仍在首次 `create` 前注册；两个 dataset `closeWithError` 成功后 `publishStagedGroup`（errorOut 先、abundance 后）再 `disarm`，publish 抛错由 guard + `discardStaged` 清 staged 并抛 typed `FileNotWritable`。
- 关键更正：预置旧成果文件后，errorOut create 失败在 **Linux 同样触发旧目标被 guard 删除的 RED**（旧 guard 删除的是 `outputPath` 本身，与 Windows sharing violation 无关）→ 本缺陷在 Linux 有真行为 RED（预置旧目标字节断言失败），修复后 GREEN。Phase 1 EVIDENCE 中「#2772 RED passed（预期）/ not-reproduced-on-linux / 详 D-012」系当时错误判断与悬空编号，以此条与 Phase 7 EVIDENCE 为准。
- 顺带勘误：D-008 中「无合suitable 目标」为输入笔误（应为「无合适目标」）。

## D-015 Phase 7（R3-02 / R2-07）· #2769 NoData 旁路的可精确表示域

- 备选：(a) 任意有限整数哨兵都转 Int32 穿透 (b) 仅整数且 |v| ≤ 2^24（float32 精确整数界、必在 Int32 内）穿透，其余有限非整/超域浮点哨兵保持 `toLabel` 类型化拒绝 (c) 非整数/超大哨兵改 Float32 输出保留原值。
- 采用：**(b)**。(a) 对 `-3.4e38` 触发 float→int UB、对 `-0.5` 截断成 `0` 却声明 NoData=`-0.5`（NoData 失效）；>2^24 整数 `block` float 读虽与 sentinel 同舍入可匹配，但相邻整数类会舍入成同一 float 被误当 NoData。(c) 改变 `rs:recode` 整型标签栅格输出契约，超出最小修复。(b) 覆盖全部真实整型标签背景（255、65535、-9999 等），`-3.4e38`/`-0.5` 走 `toLabel` 既有 `InvalidInputData` 类型化拒绝（`toLabel` 原文即声明拒绝 float sentinel）。
- 测试同步补强：`map["255"] = 7` 显式映射哨兵以证明映射旁路（不只靠未映射透传）；补 UInt16 60000 与 `-3.4e38` 拒绝用例。

## D-016 Phase 7（R3-04 / R2-06）· #2785 分母口径与 Gate 4 判定词措辞

- 分母缺陷：abstention 行 `continue` 时未入 `matchedIds`，故已包含在 `truthRowsWithoutMatrixCell` 内；同时把该计数再连同 `predictionsAbstained` 相加会双算 abstention（50 对+50 弃权 → 分母 150、OA 0.333），且把 `ignoreLabels` / 空 truth 标签行也算进分母（违背 `evaluation.h` "excluded from ALL metric denominators"）。
- 采用：在 truth 行循环里单独统计 `unmatchedEvaluableTruthRows`（`!truthClass.isEmpty() && labelIndex.contains && !ignoreLabels.contains` 且不在 `matchedIds`）；调用 `metricResultsFromConfusion` 传 `abstentions = predictionsAbstained`、`missingPredictions = max(0, unmatchedEvaluableTruthRows - predictionsAbstained)`（abstention 检查在 ignore/空标签检查之后，故所有 abstention 行都 ⊆ unmatchedEvaluableTruthRows，两者相加恰为 unmatchedEvaluableTruthRows，各计一次）。coverage 记录字段 `unmatched_truth_rows` 保持原定义不动。
- 对既有 `:242`（coverage-record 用例）的影响：master 上 `makeDefinition()` 词表含 `"forest"`（含 prediction 标签并入 labelSet），`x1` 实际是第 2 个矩阵单元而非未匹配 → master 在该断言得 `0.333`（测试期望 `0.5` 属 master 既有失败）。修正后本分支在该断言回到与 master **完全一致的数值 `1/3`**（此前错误公式给的是 `1/6`），基线失败性质不变、数值无分歧。
- Gate 4 括号措辞与 WP D 对齐：WP D 交付物明文「Benchmark 缺失 prediction 计入分母或判 Indeterminate」，本 track 选计入分母路线（status `Completed`、OA=0.01、support=100，另保留 `accuracy_scored_only`），非「证据缺失却给通过」——用例对该边界做了断言，选择记此条（Gate 4 口径说明）。

## D-017 Phase 7（R3 表 #2784 备注）· `annotationsOfSample` 保留默认空版本参数

- 新参数 `datasetVersionId = QString()` 置于参数表末尾、默认空，保持所有既有内部调用方源码兼容（Surgical Changes）；生产 QA / leakage 审计两处（`data_platform_tools.cpp`）显式传 `sample.datasetVersionId()`。头文件注释说明显式空版本 = legacy 跨版本并集语义。审查 #2 核实 SQL 占位符与 bind 1–4 / 1–3 顺序数量正确、版本值非空。

## D-018 Phase 7（R3-06/R3-07/R2-01/R2-02/R2-13）· OBIA pending/confirmed 与测试方式定稿

- 修正 D-011 与 EVIDENCE:143 早期临时说法：#2818/#2819 **完整按最小契约闭合为 `fixed`**，不采用 `wontfix-needs-design`（PR_BODY 处置表与 D-011 以此条统一口径）。
- 代码契约：
  1. `isBusy()` 含 `m_rehydrateWatcher->isRunning()`（#2818 原有逻辑保留），并在 `submitOperatorTask` 入口补 `isBusy()` 单飞兜底（此时 `m_pendingTaskId` 尚未写入，不会自锁）。
  2. `scratchPath` 每次调用生成唯一文件名（`<base>_<自增序号>.<suffix>`），从根上保证 `pending != confirmed`，任何未确认任务都不会就地覆写已确认栅格。
  3. 拒绝只通过 `discardPendingSegLabelPath()` / `discardPendingHierarchyPaths()` 删除非 confirmed 的 pending 文件；提升仅在 pending 非空时切换 confirmed 路径。`startFeaturesTask(level < 0, false)` 平面分割链也优先消费 `m_pendingSegLabelsPath`（R2-01：此前只改了 hierarchy 分支导致首次平面分割链静默断掉）；`onRehydrateFinished` 对平面链 `startFeaturesTask` 返回值做 `< 0` 检查并用 statusBar + 日志报错、清理 pending（不用模态 QMessageBox 阻塞后台链）。
  4. 失败/取消/提交被拒/rehydration 失败统一调 `discardAllPendingLabelPaths()` 清 pending 文件与路径成员，杜绝残留 pending 被后续 fallback 消费（R2-13）。
- 测试：弃用全部源码字符串钉，改为通过 `JobEngine::registerExecutor` 注入模拟 `rs:obia_segment` / `rs:obia_features` 执行体（真实写标签 GeoTIFF 与特征 CSV 文件），驱动**生产全链** `startSegmentationTask → TaskCenter → rehydrate → startFeaturesTask → apply/refuse`：
  - #2818：真实 `startRehydration` 跑大标签栅格时断言 `isBusy()` 为真且 `startSegmentationTask` / `startHierarchyTask` / `startFeaturesTask` 全部返回 `-1`，链稳定后 `isBusy()` 恢复 false。
  - #2819：第一轮真实全链走到 apply（`segmentCount() > 0`、`m_segLabelsPath` 切到第 1 代路径）；第二轮预置训练标签并经 `QTimer` 点击真实 `QMessageBox` 的 **No**，断言 confirmed 文件字节不变、confirmed 路径不变、两代 pending 路径不同且被拒 pending 文件已删除；另断言 `cancelActiveTask()` 清空 pending 路径成员。

## D-019 Phase 7（R3-10 / R2-09）· Gate 1「无 `.partial` 残留」与 F09 `.partial` 取证契约的调和

- 事实：#2768 issue 本体缺陷是「未提交失败/取消把**既有目标**改名成 `.partial` 甚至删除」。仓库既有 F09 契约（`otb_operator_base.cpp` 注释与 master 代码一致，既有测试 `test_otb_operators.cpp:456/:511/:561` 明文要求）则规定「**本次运行产生的**半成品在失败/取消/超时时保留为 `<target>.partial` 供取证，绝不当作成功产品」。
- 采用（justified，不改 F09 既有测试）：保留 F09 取证命名 `<target>.partial`；旧目标本身字节不变、永不被改名/删除。Gate 1 的「无 `.partial` 残留」在 #2768 上落实为：**旧目标未被改名为 `.partial`、目标路径无半成品残留、目录无 staged `.tmp` 文件/伴生 sidecar 残留**。为此在 `OutputCleanup` 里补清 staged sidecars（`sidecarsFor` + `removeFileQuiet`），`.partial` 覆盖旧 `.partial` 的行为与 master 完全一致（不改历史行为）。测试保留 Section 2 `.partial` 存在断言（与 F09 一致）并断言旧目标字节全等 + 无 `.tmp` 残留。

## D-020 Phase 7（R3-05 / R2-08 / R2-12）· #2787 等价判定收紧与用例命名归属

- #2787 的 Gate 4 用例真正落到改写后的 `Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787)`（TEST_CASE 名内嵌编号，Catch2 CTest 测试名即 TEST_CASE 名，`-R '_ocr_p1_2787'` 可选中），并补第三段「一步 digest 相等、另一共享步骤 digest 为空」反例。原合并用例改为仅 #2786 的 `(_ocr_p1_2786)`。
- 语义：profile 接受的 `equivalent` 现在要求 `alignment.matches` 中**每个**匹配步骤 `outputVerify == Verify::Equal`（原为「任意一个」），否则 `incomplete` + 命名 gap，且保留 `additionalFindings`（被接受的规则证据不丢，R2-12）。

## D-021 Phase 7（R2-05 / R2-10 / R2-16 / R3-13）· 共享 sidecar 枚举与 feature cube 元数据/发布

- `sidecarsFor`（`atomic_fs.cpp`）：扩展名大小写不敏感剥离；stem 后缀含 `.shx/.SHX` 等大小写双候选（固定位置）与 `.shp.xml`（仅 `.shp`）；world file `.tfw`（`.tif`）/`.jgw`+`.jpw`（`.jpg`）取 stem 拼接；追加族保留 `.aux`、`.aux.xml`、`.ovr`、`.sicnu-manifest.json`。条件分支只依赖 `lowerExt`（staged 与 target 相同），保证 `publishStagedGroup` 按索引配对时 staged/target 长度与顺序严格一致。与 #2863 在该文件的 hunk（`recoverFromJournalFile` :497-506）不相交。
- OTB staged 参数改写剥离 `?&...` 扩展文件名查询后缀用于 staged 命名与 publish/rename 目标（纯文件路径），查询后缀原样传给子进程 OTB 参数；`buildResult` 仍返回用户原始 `params`（含原查询串的目标拼写由调用方原参决定，与既有行为一致）。
- `writeFeatureCubeMetadata` 新增默认参数 `declaredSidecarName = QString()`（默认行为不变），normalize/stack 传入最终常规 sidecar 文件名使 TIFF 内嵌 stub 写常规名而非 staged 随机名。sidecar+主文件改用带回滚备份的 `publishStagedMembers` 发布（sidecar 先、cube 后），`OutputCleanup` 同时持有 `stagedSidecar` 并在 publish 成功后才 `armed = false`，close/publish 失败不再泄漏 sidecar 或留下混合代际。`stepAt` 收为 `private`（`friend class WorkflowStepBuilder`）并加 `std::out_of_range` 边界检查；`WorkflowStepBuilder` 构造私有化；删除冗余的 2782 源码钉 TEST_CASE（快照类型赋值本身编译期保证非裸指针）。

### D-020 补充（运行全量 test_experiment_debugger 后细化，不放宽 #2787）

- 初版把门槛写成「每个匹配步骤都 `Verify::Equal`」，跑全量既有套件发现 `Slice D: parameter tolerance accepts within-window...` 与 `Slice G: declared tolerance accepts a near-threshold run end-to-end` 两个既有用例变红：参数容差规则的本意就是接受「参数在窗口内导致 digest 有差异（`Verify::Different`）」的步骤，而未变化步骤仍为 `Verify::Equal`。
- 定稿规则（同时满足 #2787、R2-08 与既有容差契约）：`equivalent` 要求 **(a) 所有 `alignment.matches` 共享匹配步骤的 `outputVerify` 均非 `Unknown`（即有可比 digest，无缺失/未知 mode）** 且 **(b) 至少一个 `Verify::Equal`**；任一条件不满足 → `incomplete` + 命名 evidence gap，并保留 `additionalFindings`。既有容差两例回到 `equivalent`，#2787 无 digest 反例与 R2-08 部分 digest 反例均为 `incomplete`+gap。
