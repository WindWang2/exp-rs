# REVIEW_LOG — security-output-transactions-and-contracts-202612

Phase 6 三份独立审查（全部只读）落盘于此。审查 gate：P0/P1 = 0；P2/P3 fixed or justified。
三份审查均由 `Explore`（只读工具集）子代理执行，子代理各自声明未修改任何文件、未执行 git 写操作 / 构建 / 测试、未读取 CI 或 PR check 状态、未派生子代理；主代理对关键结论（#2869 重叠）做了独立复核。

| # | 审查者 | 职责 | 状态 |
|---|---|---|---|
| 1 | 子代理 #1（Explore 只读） | Phase 0 基线审计复核（21 条 issue 位置 + 开放 PR 文件交集独立核对） | completed（4 findings 全部 fixed） |
| 2 | 子代理 #2（Explore 只读） | 对抗审查（staging 路径与清理、取消/发布竞态、symlink/路径穿越、锁与生命周期、数值结果变化） | completed（17 fixed，1 justified） |
| 3 | 子代理 #3（Explore 只读） | Standards/Spec 审查（AGENTS.md 四准则 + issue 验收 + Completion gate 逐条） | completed（14 fixed，1 justified） |

---

## 审查 #1 — Phase 0 基线审计独立复核（子代理 #1 原始报告 + 主代理处置）

复核 worktree：`/home/kevin/projects/rs-studio/exp-rs-security-output-transactions-and-contracts-202612`（branch `zcode/security-output-transactions-and-contracts-202612`，复核时 HEAD `da540baa2a`，领先 `origin/master` 7 个 commit，`git diff --name-only origin/master` 共 58 个文件）。子代理全程只读，`git status --porcelain` 为空。

### 1. 只读核对命令（子代理报告均 rc=0）

- `git rev-parse --abbrev-ref HEAD` / `HEAD` / `origin/master` / `master`；`git ls-remote origin master`：本地 master、origin/master、远端 master 三者均为 `8de0c23f442541b1599363d40c254c8ed5978e65`。
- `git diff --name-only origin/master`、`git log --oneline origin/master..HEAD`、`git status --porcelain`：58 文件、工作区洁净。
- `git diff --name-only origin/master -- .github` 与 `git diff --quiet origin/master -- .github`：输出空，rc=0（未触碰 `.github/`）。
- `git diff` / `git log` 核对 `src/operators/runtime/python_environment.cpp`：diff 与 log 均空 → 未修改、未被任何分支内 commit 触碰。
- `git show origin/master:<path>`（33 文件锚点行抽查）：全部命中预期符号。
- `gh issue view <n> --json number,title,state,body` ×21：21/21 EXIT:0，21 条当前全部 `OPEN`。
- `gh pr list --state …`（当前未关闭 PR）与 `gh pr view 2863/2864/2866/2867/2868/2869`、`gh pr diff`（6 个 PR）：全部 EXIT:0。未执行任何禁用命令（`gh run` / `gh pr checks` / `statusCheckRollup` 均未使用）。

### 2. 21 条位置/症状核对

**一致 21 条 / 不一致 0 条。** 21 条全部仍 OPEN，未被 #2863/#2864 正文认领；BASELINE「各认领 issue 的修复位点」表的文件路径、符号锚点、复现要点与 21 条 issue 正文一致，`origin/master` 行号抽查全部命中。

非错误的表述差异（子代理备注，主代理确认属实）：
- 少数行「位置」取 issue 摘要区间，「## 位置」小节给单行起点（如 #2773 `:674-686` vs `:676`），锚点列已给出精确行。
- #2818 锚点列的 `if (m_rehydrateWatcher && m_rehydrateWatcher->isRunning()) return false;` 是基线 `startRehydration()` 内既有守卫（issue 证据字段原文），修复方向（纳入 `isBusy()` 准入）表述正确。

### 3. 开放 PR 重叠复核要点

- **基线 PR 复核**：#2863 与本分支实际修改文件交集只有 1 个 `src/operators/rs/rs_recode_operator.cpp`（本分支 hunk 基线行 `270-275/309-314/321-331/358-363/388-402` vs #2863 `1-6` 头 include 与 `104-114` `parseRecodeMap`，文本与语义均不相交）；BASELINE 表中其余 5 个文件本分支均未修改（4 个裁决不触碰、atomic_fs.cpp 最终实现未改）。#2864 与本分支零交集。
- **后至开放 PR（Phase 0 后新出现）**：当前 6 个未关闭 PR = #2863、#2864、#2866（network credentials，35 文件）、#2867（test portability，55 文件）、#2868（pi-sdk 1.11，46 文件）、#2869（p1-batch3，34 文件，栈在 #2864 之上）。
  - #2866/#2867/#2868 正文未认领本 track 21 条中任何一条；与本分支共享 `.gitignore`（同锚点追加，文本冲突高危）、`CHANGELOG.md`（同位置前插，文本冲突高危）及 `tests/CMakeLists.txt`（行区间不相交）。
  - #2869（创建于 `2026-12-24T01:56:41Z`，晚于 Phase 0）正文认领本 track 13 条：#2761 #2763 #2767 #2768 #2772 #2782 #2784 #2785 #2786 #2787 #2797 #2798 #2799。24 个共同修改文件、22 个基线 hunk 区间直接重叠（另 `tests/test_experiment_debugger.cpp` 同一测试块紧邻修改，仅 `test_experiment_benchmark_r4.cpp` 区间不相交）。典型：`plugin_registry.cpp` 两边都改 `loaded()` 返回 `std::optional<LoadedPlugin>` 快照（近乎重复）；`sar_speckle.cpp` 两边都改 `:389/:464` 但 #2869 用 `speckleOutputStateToken` + `rs_sar_speckle_operator.cpp` band-map（语义分歧）。
- `python_environment.cpp` 未触碰；`master`（本地、origin、远端）均未移动。

### 4. Findings 与主代理处置（处置后）

| ID | Severity | File:Line | 问题描述 | 证据 | 处置（fixed / justified） | 状态 |
|---|---|---|---|---|---|---|
| R1-01 | P1 | `.planning/security-output-transactions-and-contracts-202612/DECISIONS.md`（D-001/D-003）、`GOAL.md`（Phase 0 step 3） | Phase 0 之后新出现的 #2869 认领并实现了 21 条中的 13 条，按 D-003 的交集口径为 13/21=61.9%，与本 track 已实现的 13 条大面积重复/分歧（22 个文件 hunk 区间重叠），需裁决并披露 | `gh pr list`（未关闭 PR 共 6 个）；`gh pr view 2869` 正文列出上述 13 条（issue 本身仍 OPEN，因 #2869 未合并，且 base 为未合并的 `zcode/p1-batch2-202612`）；`gh pr diff 2869` 与 `git diff origin/master` 24 文件交集 | **fixed（justified by D-012）**：主代理独立 `gh pr view 2869` / `gh pr list` 复核属实（`createdAt=2026-12-24T01:56:41Z` = 本地 `09:56:41 +0800`）。GOAL 的认领剔除与 ≥50% 停止条款是 Phase 0 动工前基线门检（当句点名 #2863/#2864 与两个特定重叠文件），Phase 0 实测 0% 已通过；#2869 创建于本地 `09:56:41`（Phase 0 在本地 `00:22–00:38`），晚于本分支全部 20 条修复提交（本地 `01:42`–`02:29`）7 小时以上，未合并、不基于 master。剔除 13 条会直接击穿 Completion gate 1–5。裁决保留 21 条实现（D-012，含 (a)/(b)/(c) 三备选与理由），并在 `PR_BODY.md` 顶部加醒目「合并前必读」披露块（13 条重叠清单、#2761 语义分歧、仅本 PR 提供的 7 条独有修复、合并冲突提示）。本 PR 不合并，合并取舍交维护者 | fixed |
| R1-02 | P2 | `BASELINE.md`（OWNED_BY_OPEN_PR 快照时点）、`.gitignore:979`、`CHANGELOG.md:1` | 基线后新增 #2866/#2867/#2868 未在原表内，共同修改 `.gitignore`（同锚点追加）与 `CHANGELOG.md`（同位置前插），将来若先合入 master 会产生文本冲突；`tests/CMakeLists.txt` 区间不相交 | `gh pr diff 2866/2867/2868` 与本分支 diff：三者 `.gitignore` 均在基线 :977-979 后追加各自 4 行块，`CHANGELOG.md` 均在基线 :1-3 前插小节 | **fixed**：DECISIONS 追加 D-013（当前 6 个未关闭 PR ∩ 实际修改文件的精确快照 + 冲突解决预案：`.gitignore` 取并集、`CHANGELOG` 小节并存、禁止 force push）；PR_BODY 顶部披露块一并告知维护者 | fixed |
| R1-03 | P3 | `BASELINE.md:28` | `OWNED_BY_OPEN_PR` 表把 #2863 对 `catalog_service.cpp` 的 hunk 写成「#2774 collection 过滤修复」，实为 #2759 `readJsonFile` 的 `parseBounded` 迁移；纯文档描述笔误，本分支未改该文件 | `gh pr diff 2863`：`catalog_service.cpp` 仅 `readJsonFile`（:497-498）与 include 两处 hunk；#2774 在 `src/geospatial/catalog/asset_query.cpp` | **fixed**：DECISIONS 末尾追加勘误（保留 BASELINE 作为 Phase 0 原始快照不改写） | fixed |
| R1-04 | P3 | `DECISIONS.md`（D-001）、`BASELINE.md:19,:22` | #2863 认领计数文字「25 条（14 P0+11 P1）」自相矛盾；实际正文含 14 个 P0 编号 + 18 个不同 P1 编号；与 21 条交集仍恒为 0 | 子代理对 #2863 正文逐编号正则与人工核对（交集 0） | **fixed**：DECISIONS 末尾追加勘误说明计数笔误，并确认 0 交集结论不变 | fixed |

---
## 审查 #2 — 对抗审查（子代理 #2 原始结论 + 主代理处置）

- 审查基准：提交快照 `8d8003ad76`（审查中途主代理准备修改工作区时，已通过消息将子代理基准钉到不可变提交 `8d8003ad76`，故本审查所有 file:line 均对应该快照）。
- 只读声明（子代理）：未修改任何文件、未运行构建或测试二进制、未触碰 CI、未派生子代理。

### 逐项检查向量结论（子代理报告要点）

1. **Staging 路径与清理**：`reservedStagedPathFor` 命名（pid + 计数器 + random_device 熵、保留最终扩展名）碰撞概率可忽略。#2762 RAII staged 守卫在失败时丢弃 staged 不动旧目标（但 publish 在 `progress(1.0)` 之前 → R2-03）；#2767 声明顺序保证异常时先析构 writer 再 `discardStaged`（pre-cancel 竞态 → R2-11）；#2768 四个内建子类输出参数全部命中改写且各只传一个输出 flag，`OutputCleanup` 不再触碰真实 target（sidecar/`.partial` → R2-09；大写扩展名 sidecar → R2-05）；#2772 guard 顺序本身修好 Windows 句柄关闭但非 staged（与 R3-01 交叉印证）；#2797 continuum 已组发布，normalize/stack 两段 `publishStagedFile` 无整体回滚（R2-10）及 stub sidecar 名（R2-16）。
2. **取消与发布竞态**：QGIS `writeRaster` 内层循环末尾确实检查 `rasterFeedback->isCanceled()` 并返回 Canceled，中途 DirectConnection 转发能阻止 publish；pre-connect 取消与 publish 前复查缺失见 R2-11。OTB 子进程循环与退出后均有 `throwIfCancelled()` 且在 try 内、任何异常经外层 catch `terminateGracefully` 再抛出，publish 不会执行（发布后极窄 TOCTOU 不单列）。
3. **Symlink 与路径穿越（#2763）**：`subdir/../`、`./../` 被 `split('/')` 抓到；反斜杠/`C:\` 在目标存在时由 canonical 包含兜底、不存在时存在性检查跳过；`/vsi` 已做 `CaseInsensitive` 拦截，`://` 亦拦截；场景内指向外部的 symlink 被 canonical 前缀拦截（根目录边界只会多拒不会越界放行）。但全部 band 条目被判 hostile 导致 `bands` 为空时，目录回退把刚拒绝的同批 symlink 不加检查地重新收进来 → **R2-04 (P1)**。
4. **锁与生命周期**：#2782 `LoadedPlugin` 成员（string/裸指针/bool/shared_ptr）均可拷贝，两个调用方已同步为 `std::optional` 且仅只读 `uiContribution`，无遗漏调用方（`uiContribution` 内裸指针的并发 dlclose 风险在库内 unload 均在 GUI 线程，仅作说明不单列）。#2799 `addStep` 追加下 index 稳定，原测试场景正确；残余 owner 生命周期与越界见 R2-15。#2783 `_WIN32` 宏保护正确、`portable::wideFromUtf8` 命名空间可达（审查用 `g++ -fsyntax-only` 验证规则）、`GetModuleFileNameW` 缓冲不会越界读（超长路径限制见 R2-17）。
5. **数值与语义**：#2769 无 NoData 时 dtype policy 不变、普通整数 NoData 精确匹配（非整/超 int32 问题见 R2-07）；#2761 `effectiveBandRadiometricState` 无 band map 时回退 `recognizedSarState(ds)` 单带行为不变、band 为 1-based 核实无误（多带 `band=0` dataset token 覆盖见 R2-14）；#2777 `normalizeCnBandId` 对 `"B1"`/`"QA"`/空串安全不产生双前缀；#2784 SQL 占位符与 bind 顺序数量正确、两处工具调用传的版本值非空且等于行版本，**无发现**；#2785 分母双算见 R2-06；#2786 `outputsVerifiablyEqual` 无反向/空真问题，`#2787` 门槛问题见 R2-08、早退丢 additional 见 R2-12；#2818 `isBusy` 改动本身正确且 `startRehydration` 自守不自我死锁（pending/链/清理问题见 R2-01/02/13）。附带核对 #2798 `compareGrids` 与 #2796 Python 解析边界均未发现缺陷。

### Findings 与处置（处置后）

| ID | Severity | File:Line | 问题描述 | 证据 | 处置（fixed / justified） | 状态 |
|---|---|---|---|---|---|---|
| R2-01 | P1 | src/app/obia/rs_obia_main_window.cpp:1351 | #2819 破坏了平面分割链：startFeaturesTask(level<0, false) 仍读已确认 m_segLabelsPath（首次运行为空）而非 pending 路径，且 onRehydrateFinished 忽略其 -1 返回值，首次分割链静默中断、永不 apply。 | loadRasterFile 清空 m_segLabelsPath(:606)；首次 startSegmentationTask 只写 m_pendingSegLabelsPath(:677)；onRehydrateFinished Segmentation 分支(:887) 调 startFeaturesTask(-1,false) 未查返回值 → labelsPath 空返回 -1。RED 实测：_ocr_p1_2819 用例首轮 waitUntil(segmentCount>0 && !isBusy) 20s 超时。 | fixed：startFeaturesTask 在 level<0 时取 !m_pendingSegLabelsPath.isEmpty()?pending:confirmed；onRehydrateFinished 对平面链 startFeaturesTask<0 做 statusBar+日志告警并清理 pending（D-018）。新增全链模拟执行体测试 _ocr_p1_2819 覆盖 segment→rehydrate→features→apply→refuse→cancel。 | fixed |
| R2-02 | P1 | src/app/obia/rs_obia_main_window.cpp:757 | #2819 的 scratchPath 返回会话内固定文件名，pending 与 confirmed 指向同一文件：第二次任务确认前覆写旧栅格，拒绝时删除 confirmed 文件且 m_segLabelsPath 仍指向它。 | scratchPath(:752-758) 恒为 <scratch>/seg_labels.tif；hierarchy 三个固定名同理(:1520-1522)。 | fixed：scratchPath 每次生成 <base>_<自增序号>.<suffix> 唯一名；promote 仅 pending 非空时切换；新增 discardPendingSegLabelPath/discardPendingHierarchyPaths 保护不删任何 confirmed 路径（D-018）。测试断言两代路径不同、拒绝后 confirmed 文件字节与路径均不变。 | fixed |
| R2-03 | P1 | src/processing/algorithms/satellite_products.cpp:1000 | #2762 cancel-vs-publish 顺序颠倒：staged->publish 在最终 progress(1.0) 回调之前执行，调用方在 1.0 tick 做 throwIfCancelled 时目标已被覆盖后才抛取消。 | warp 内部进度上限 0.95（0.2+0.75f），直发仅 0.05/0.2；回调 f>=0.99 抛错时 warp 全程不抛 → publish 覆盖 absOut → progress(1.0) 抛异常。RED 实测 _ocr_p1_2762 新增 f>=0.999 抛错断言失败。 | fixed：将 progress(1.0) 移到 staged->publish 之前；progress(1.0) 抛错则不 publish，staged guard 析构丢弃 staged。RED→GREEN 通过。 | fixed |
| R2-04 | P1 | src/processing/algorithms/satellite_products.cpp:1161 | #2763 canonical/symlink 防线被 out->bands.isEmpty() 目录回退整体绕过：全部被拒的外部 symlink 在 fallback 中不经 canonical 检查被重新收进结果。 | QDir::Files 含指向文件的 symlink；fallback 直接 bf.path=tif.absoluteFilePath() 不做 canonical 检查。RED 实测：B2–B5 全部换为指向场景外栅格的 symlink 时旧代码 discoverLandsat 返回 true。 | fixed：新增 rejectedHostileCount；被拒后禁止落入目录回退、直接 fail-closed 返回 false 并写明 errorMessage；同时给 fallback 候选也加 canonical 前缀校验（双保险）。RED→GREEN 通过。 | fixed |
| R2-05 | P1 | src/geospatial/util/atomic_fs.cpp:368（经 otb_operator_base.cpp:403 调用） | sidecarsFor 对 kMainExtensions 大小写敏感导致 .SHP 剥不掉 stem、找不到 .shx/.dbf/.prj；.tfw/.shp.xml 放错追加族拼出 x.tif.tfw / x.shp.shp.xml，发布残缺向量或丢世界文件。 | kMainExtensions 全小写且 compare 大小写敏感；kAppendedSuffixes 含 .shp.xml/.tfw。RED 实测：新建 .SHP + .tfw 组发布用例两节均失败。 | fixed：sidecarsFor 改为 asciiLower 大小写不敏感剥离扩展名；stem 列表固定含 .shx/.SHX/.dbf/.DBF/.prj/.PRJ 等双拼写；.shp.xml 仅按 stem 拼且仅当 lowerExt==.shp；.tfw 仅 .tif、.jgw/.jpw 仅 jpg/jpeg（条件只依赖 lowerExt，保证 staged/target 索引严格对齐）；追加族保留 .aux/.aux.xml/.ovr/.sicnu-manifest.json。同时 OTB 支持 ? 扩展文件名查询拆分。RED→GREEN 通过（D-021）。 | fixed |
| R2-06 | P1 | src/experiment/benchmark_runner.cpp:175 | #2785 把 abstention 双重计入 headline 分母：弃权行同时进 predictionsAbstained 与 truthRowsWithoutMatrixCell，OA 多扣且 support 超过 truth 行数（与 R3-04 同根因）。 | 2 truth（1 对 1 弃权）→ scored=1, abstentions=1, truthRowsWithoutMatrixCell=1 → denominator=3，OA=0.333、support=3>2。RED 实测新用例 50 对+50 弃权得 0.333/support=150。 | fixed：单独统计 unmatchedEvaluableTruthRows（非空标签、不在 ignoreLabels、未进矩阵），传参 missingPredictions = unmatchedEvaluableTruth - predictionsAbstained，两者相加恰为 unmatchedEvaluableTruth 且不重叠；同时把 ignore/空标签 truth 行排除在分母外（D-016）。补 50+50=0.5/support=100 与 ignore 标签排除断言，RED→GREEN 通过。 | fixed |
| R2-07 | P1 | src/operators/rs/rs_recode_operator.cpp:430（:283/:348） | #2769 对非整数或超 int32 的有限 NoData（-3.4e38、-9999.5、3e9）强选 Int32 并 static_cast<int>（UB/截断），又把原 double 声明为 NoData，使 NoData 像素全变真实标签（与 R3-02 同根因）。 | :283 仅查 isfinite；:348 超 Byte/UInt16 即选 GDT_Int32；:430 static_cast<int>(declaredNoData) 对 -3.4e38/3e9 为 UB，而 setBandNoDataValue 声明原 double。 | fixed：仅整数且 \|declaredNoData\|<=2^24（float32 精确整数域且落在 Int32 内）才旁路穿透与重声明；非整或超域有限哨兵保持 toLabel 的 InvalidInputData 类型化拒绝（D-015）。补 -3.4e38 拒绝断言，RED→GREEN 通过。 | fixed |
| R2-08 | P1 | src/experiment/debugger/first_divergence.cpp:820 | #2787 anyVerifiedEqualOutput 只要一个共享步骤 Verify::Equal 就判 equivalent，其余共享步骤（含最终输出）digest 缺失时不产 finding 也不产 gap。 | outVerify==Unknown 且 digest 为空时不满足 :677 条件；profile 规则命中 S1(Equal) 后 :820-828 判 equivalent 且无 gap。RED 实测：Slice D 新增仅 step0 digest 相等、step1 清空的反例旧代码判 equivalent。 | fixed：equivalent 要求全部匹配共享步骤 outputVerify 非 Unknown（均可比 digest）且至少一个 Verify::Equal（allSharedComparable && anyVerifiedEqualOutput），否则 incomplete + 命名 gap 并保留 additionalFindings（D-020 及补充，兼容既有参数容差规则）。全量 test_experiment_debugger 62/62 全绿，RED→GREEN 通过。 | fixed |
| R2-09 | P2 | src/operators/otb/otb_operator_base.cpp:281 | OTB OutputCleanup 只 rename/remove staged 主文件，遗留 staged sidecars；先删既有 <target>.partial；多输出逐个 publish 无跨组回滚。 | 失败时 .shx/.dbf/.prj 遗留在 staged 随机名下；多输出场景本仓库 4 个内建 OTB 子类均为单输出（审查核实子类逐一检查），当前不触发跨组部分发布。 | 代码修复：OutputCleanup 清理所有 sidecarsFor(staged) 候选（removeFileQuiet），保证无 staged .tmp 伴生残留；rename 失败改 discardStaged 连 sidecar 清理。justified 保留项：既有 <target>.partial 先删后改名的行为与 master F09 完全一致不改；内建 4 子类单输出故跨组回滚属假设性扩展（YAGNI），记录 D-019。 | justified |
| R2-10 | P2 | src/operators/rs/rs_feature_normalize_operator.cpp:522（feature_stack :473 同构） | normalize/stack 在 closeWithError 失败时泄漏 staged sidecar，且 sidecar/main 两次 publishStagedFile 无回滚：主文件失败时已覆盖目标 sidecar，混合代际。 | outputCleanup 只含 stagedOutPath 且提前 armed=false；close 失败只 remove stagedOutPath；两次独立 publish 无整体回滚。 | fixed：OutputCleanup 增加 sidecarPath 并用 discardStaged 清理两者；armed=false 移到 publish 成功之后；publish 改用 publishStagedMembers({sidecar→targetSidecar, cube→target}) 走 .bak 备份与回滚（sidecar 先主文件后）。回滚测试（主目标置空目录强制 rename 失败）验证旧 sidecar 字节恢复，RED→GREEN。 | fixed |
| R2-11 | P2 | src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp:82（native_clip_raster.h:108 同构） | #2767 取消接线漏掉 connect 之前的取消（pre-cancel 不重放），且 writeRaster 后、publish 前未复查 feedback->isCanceled()。 | rasterFeedback 默认未取消，canceled 信号不重放历史；预取消后 writeRaster 走 Success 并 publish。RED 实测新增 pre-cancel（run 前 feedback.cancel()）两段均未抛取消且覆写旧文件。 | fixed：connect 前加 if (feedback && feedback->isCanceled()) throw QgsProcessingException；writeRaster 返回 Success 后、publish 前再复查一次 isCanceled()（native clip 同步）。RED→GREEN 通过；两测试合并公共 helper 并正名 (_ocr_p1_2767)。 | fixed |
| R2-12 | P2 | src/experiment/debugger/first_divergence.cpp:829 | #2787 incomplete 早退分支丢弃已收集的 additional findings（含已接受的 EquivalentAlternativePath 规则证据），与注释承诺不符。 | :769-782 已构造 additional；!anyVerifiedEqualOutput 分支未 append 即 return，additional_findings 为空。 | fixed：incomplete 早退前补 for (entry : additional) report.additionalFindings.append(entry.finding)；测试断言 partialRuleRecorded 为 true（RED→GREEN）。 | fixed |
| R2-13 | P2 | src/app/obia/rs_obia_main_window.cpp:1043（1015/718/873 同列） | OBIA 任务失败/取消/提交被拒/rehydrate 失败均不清 m_pending*Path 四个成员（也不清 pending 文件），陈旧 pending 泄漏到后续重水合与链选择；submitOperatorTask 无 isBusy 兜底。 | 非 Completed 分支只清 m_pendingSegMap 等；cancelActiveTask 与 admission 失败分支不清路径成员。RED 实测：_ocr_p1_2819 中 held 任务 cancelActiveTask 后 pendingSegPath 非空断言失败（注：该用例在前段链失败先行中断，cancel 子断言于 GREEN 验证通过；成员清理代码由 diff 直接审查确认）。 | fixed：新增 discardAllPendingLabelPaths()（内部调两个受 confirmed 保护的 discard helper），在 cancelActiveTask、onObiaTaskUpdated 非 Completed、submitOperatorTask taskId<0、onRehydrateFinished !result.ok 四处统一调用；submitOperatorTask 入口加 if (isBusy()) return -1 单飞兜底（此时 m_pendingTaskId 尚未写，不自锁）。 | fixed |
| R2-14 | P2 | src/processing/algorithms/sar/sar_speckle.cpp:395（:473 同处） | #2761 在 band=0 多带过滤且各带状态不同时，每轮用当前带 state 覆盖 dst dataset 级 token，最后一带覆盖前面所有带（band 1 被标成 band 2 state）。 | rs_sar_speckle_operator.cpp 对 band=0 循环调 speckleRaster(..., outBand=b+1)；speckleRaster 两处把 dataset 级 kCalibrationKey/kRadiometricStateKey 写为当前带 state。RED 实测新增 2 带 sigma0+gamma0 band=0 用例失败。 | fixed：dataset 级 state 仅在 outBand==1 写入（始终描述 dst 第 1 带，单带 band=2 输出 outBand==1 行为不变），另对每轮 outBand 调 dst.setBandMetadataItem 写 band 级 kRadiometricStateKey 与 kCalibrationKey。RED→GREEN 通过。 | fixed |
| R2-15 | P2 | src/sdk/exprs/workflow_builder.cpp:124 | 改存 owner+index 后 mOwner 仍裸指针、stepAt 无边界检查；owner 赋值/移动或销毁后使用 builder 会 UAF 或被 jsoncpp steps[index] 自动补 null 撑大数组。 | steps[index] 按 jsoncpp 语义自动插入 null 使 size 达到 index+1，在文档里造出伪 step。RED 实测：first 保留后 builder=WorkflowBuilder("other",...) 再 first.withTitle，旧代码未抛异常且 steps.size()==1。 | fixed：stepAt 加 index>=steps.size() 边界检查并抛 std::out_of_range（拒绝静默扩数组造伪 step），且 stepAt 收为 private（friend class WorkflowStepBuilder）；WorkflowStepBuilder 构造私有化（friend class WorkflowBuilder）并在头注释声明 step builder 不得比 owner 活得久。justified 残余：临时对象跨语句持有 step builder 属 C++ 生命周期误用，通过文档约束+越界抛错双重防护，不做 shared_ptr 重设计。RED→GREEN 通过。 | fixed |
| R2-16 | P3 | src/processing/features/feature_cube.cpp:261 | #2797 把 stagedSidecar 传给 writeFeatureCubeMetadata，TIFF 内嵌 stub 的 sidecar 字段写成 staged 随机名（含 .tmp），与最终发布的常规 sidecar 名不一致。 | stub[sidecar] 取 QFileInfo(sidecarPath).fileName()，而 sidecarPath 为 staged 路径；reader 靠 conventional 回退扫描碰巧读对。 | fixed：writeFeatureCubeMetadata 新增默认空参 declaredSidecarName（其它调用方不变），normalize/stack 传 QFileInfo(sidecarTarget).fileName()；测试断言 stub 不含 .tmp 且含最终常规文件名。RED→GREEN 通过。 | fixed |
| R2-17 | P3 | src/plugins/host/plugin_host_session.cpp:141（plugin_host_process_runtime.cpp:38） | GetFileAttributesW 用未加 \\?\ 长路径前缀的 wideFromUtf8；GetModuleFileNameW 固定 MAX_PATH 缓冲，路径超长返回空 worker 路径。 | portable.h 已有 widePathFromUtf8（长路径自动加 \\?\ 前缀）。 | fixed：GetFileAttributesW 改用 portable::widePathFromUtf8；GetModuleFileNameW 改为从 MAX_PATH 起倍增至 32768 的动态 std::vector<wchar_t> 缓冲循环。测试源码钉同步改为 widePathFromUtf8 并 PASS。Windows 分支编译/运行 not-executed（Linux 宿主），已在 PR_BODY 显式标注。 | fixed |
| R2-18 | P3 | src/operators/rs/rs_modis_georeference_operator.cpp:133（satellite_products.cpp:971） | warp 中途取消被 bridge 吞成 FALSE 后 operator 统一报 ComputationError 丢失取消码；progress(0.2) 直发抛异常时 tempSinu 未清理泄漏。 | bridge catch(...) 返回 FALSE → georeferenceModis 返回 false → operator 直接 throw ComputationError；tempSinu 清理只在 :994 正常路径执行。 | fixed：georeferenceModis 内用 TempSinuGuard RAII 守护 tempSinu（任何退出路径清理）；rs_modis_georeference_operator 在 !ok 分支抛 ComputationError 前先 context.throwIfCancelled()。_ocr_p1_2762 中 0.2 抛错后无 *sinu_tmp* 残留断言 GREEN 通过（注：该子断言在 RED 阶段因前段 1.0 tick 断言先行失败未执行到，如实记录，GREEN 全段通过）。 | fixed |

---

## 审查 #3 — Standards/Spec 审查（子代理 #3 原始结论 + 主代理处置）

- 审查方式（子代理声明）：只读静态审查，未修改文件、未运行 ctest 或测试二进制、未触碰 CI、未派生子代理。审查期间主代理并行完成了 `da540baa2a`、`aeb4e916f6` 两笔提交，子代理部分文档快照读于提交前（已在 R3-08 处置中说明）。
- 总览（子代理原报）：20 个非延期 issue 均有 TEST_CASE 名含 `_ocr_p1_<n>`；0 个 P0，原报 8 个 P1、3 个 P2、4 个 P3（全部经主代理核实并处置，见下表）。

### 一、AGENTS.md 四准则结论与处置

| 准则 | 子代理结论要点 | 主代理处置 |
|---|---|---|
| 3.1 Think Before Coding | D-001..D-011 基本连贯；但 EVIDENCE 引用悬空 D-024 / D-012，#2772 非 staged、#2818/2819 取舍、#2784 默认空版本、#2785 分母方案未记决策；D-011 与 PR_BODY 口径不一 | D-014..D-021 全部补记（含备选/采用/理由），悬空引用与 wontfix 口径已修正，D-008 笔误记勘误（R3-09 fixed） |
| 3.2 Simplicity First (YAGNI) | 复用既有设施、无新依赖/构建选项；冗余源码钉、`stepAt` 放 public、2767 两例样板重复 | 删冗余 2782 源码钉，`stepAt` 私有化，2767 抽公共 helper（R3-12/R3-13 fixed） |
| 3.3 Surgical Changes | 总体局部无整文件重排；normalize/stack 新块 Allman 与 K&R 文件不一致、OBIA 重复注释两行、多一空行 | 已统一 K&R 风格、删重复注释与多余空行（R3-14 fixed） |
| 3.4 Goal-Driven Execution | 正面认可 Phase 0 配置码、RED/GREEN、stash 事故恢复、`not-executed` 标注诚实记录；指出 Gate 5 宽 ctest 记录/计数/红绿声明不一致 | 宽 ctest 实测与 master 归因已记录（`aeb4e916f6` 及 Phase 7 重跑），计数与红绿文字更正，#2772 改真 staged 补真 RED→GREEN（R3-01/R3-08 fixed） |

### 二、原 Completion gate 核验问题与修复后对照

- Gate 1：#2762/#2767（取消）/#2797 原已字节全等 + 无残留达标；审查指出的 **#2772 非 staged、#2768 `.partial` 口径、#2767 pre-cancel 遗漏**均已修复（D-014/D-019/D-011 同族 pre-cancel R2-11），并补齐 #2797 feature_normalize 的用例。
- Gate 2：#2769 测试未证映射旁路（补 `map["255"]=7` 与 UInt16 60000）与 `-3.4e38` 强转 UB 已修；#2763 空转漏洞与 symlink 覆盖已补；#2798 网格错位拒绝原已充分。
- Gate 3：原已通过；按 R3-13 精简后 2782/2799/2783 各 1 个用例，接口为 `std::optional<LoadedPlugin> loaded( const std::string &pluginId ) const;`。
- Gate 4：**原报未通过项全部处置**——#2785 分母公式修复（D-016）；#2787 用例改挂 Slice D 且门槛收紧为全共享步骤可比较且无 Unknown + 至少一个 verified-equal（D-020 及补充）；#2818/#2819 改真行为测试且 OBIA 代码修齐（D-018）；#2785 选计入分母路线的依据见 D-016（WP D 明文允许）。
- Gate 5：`_ocr_p1_2796` 充分；宽套件实测与 master 归因见 EVIDENCE 及 Phase 7 复跑；`:242` 数值现与 master 一致。
- Gate 6/7/9：子代理实测 Gate 6 表格 21 行、20 fixed + 1 deferred-owned-by-2863、行内 `open` 计数 0；Gate 7 声明与 `.github` diff 空通过；Gate 9 GOAL 与 PR_BODY/CHANGELOG 封闭词表命中 0。
- PR runbook 附加核对（子代理提出）：已核对 GOAL runbook 行号（存在性断言在本 GOAL 为第 5 步、push 为第 6 步——EVIDENCE 小节标题沿用模板「第 6 步」字样属模板编号残留，更正说明见 EVIDENCE Phase 7 节）；补齐 `git check-ignore -v` 输出粘贴与 `git fetch`/`git rebase` 记录（见 EVIDENCE Phase 7 节）；#2783 Windows `not-executed` 已写进 PR_BODY；PR_BODY #2772 与红绿表述已改实。

### 三、Findings 与处置（处置后）

| ID | Severity | File:Line | 问题描述 | 证据 | 处置（fixed / justified） | 状态 |
|---|---|---|---|---|---|---|
| R3-01 | P1 | src/operators/rs/rs_spectral_unmixing_operator.cpp:163（tests/test_spectral_unmixing.cpp:510） | #2772 未做 staged 输出与旧目标字节不变回归：失败仍先截断再删既有 outputPath；旧测试用全新目录无旧目标，Linux 下 RED 也 passed；PR_BODY/EVIDENCE 验收描述与实测矛盾。 | outDataset.create 直写 outputPath、partialGuard 删除 outputPath；旧测试只 CHECK_FALSE(exists)。 | fixed：output 与 errorOut 均改 reservedStagedPathFor staged 路径，PartialOutputGuard 只守 staged 且 setCloseFirst 仍在首次 create 前；closeWithError 全过后 publishStagedGroup（errorOut 先、abundance 后）再 disarm，publish 失败 discardStaged + typed FileNotWritable。测试改为预置旧目标字节断言 + 600×600 多 tile 取消双目标 sha256 断言。Linux 实测 RED（旧目标被删/字节不符）→ GREEN（D-014）。 | fixed |
| R3-02 | P1 | src/operators/rs/rs_recode_operator.cpp:348（:283/:430） | #2769 对任意有限 NoData 强选整型输出并 static_cast：Float32 常见 -3.4e38 触发 float→int UB 且输出 Int32 声明该 NoData；分数 sentinel 被截断使 NoData 像素变真实类别。 | 与 R2-07 同根因；补充 Red 实测 -3.4e38 用例（旧代码把 NoData 强转写入并返回成功 → FAIL(expected typed refusal)）。 | fixed：仅整数且 \|v\|<=2^24 穿透（D-015），非整/超域有限哨兵走 toLabel 既有 InvalidInputData 类型化拒绝；测试断言 -3.4e38 抛 RSOperatorError(InvalidInputData)，RED→GREEN 通过。 | fixed |
| R3-03 | P1 | tests/test_rs_operators.cpp:4693 | Gate 2 要求 NoData 不参与映射，但 #2769 测试 map 只含 1→2，255 未进映射表且未映射值本就透传 → 删掉全部旁路只留 setBandNoDataValue 也会通过，dtype 范围排除也未测。 | map["1"]=2、NoData=255，values[0]==255 在纯透传下同样成立。 | fixed：map 加 map["255"]=7（旧代码 RED：values[0] 被映射成 7，实测失败）证明映射旁路；另加 UInt16 60000（map["60000"]=9）验证哨兵范围/dtype 策略；RED→GREEN 通过。 | fixed |
| R3-04 | P1 | src/experiment/benchmark_runner.cpp:175 | #2785 分母重复算 abstention、把 ignore/空标签 truth 行计入分母与 support；既有 :242 在 master 因词表失败为 1/3，本分支公式改成了 1/6。 | 与 R2-06 同根因；coverage 用例实测 :226/:231/:236/:242 四处失败且 :242 值为 0.1667（master 为 0.3333）。 | fixed：按 D-016 修复分母为 scored + unmatchedEvaluableTruth（只算一次，排除 ignore/空标签），coverage 字段不动。修复后 coverage-record 既有失败保持与 master 完全相同的位置与数值（含 :242 = 0.3333），不再被本分支扭曲为 1/6；新增 50 对+50 弃权=0.5 与 ignore 排除断言 RED→GREEN 通过（D-016 说明 Gate 4/WP D 口径）。 | fixed |
| R3-05 | P1 | tests/test_experiment_debugger.cpp:2521 | Gate 4 命令选中的合并用例只测 #2786（4 参 analyze 无 profile，不触发 firstSubstantive<0 分支）；真正测 #2787 的 Slice D 名不含 _ocr_p1_2787。 | 合并用例两侧算子相同 → 只走 findings.isEmpty() 分支；回退 #2787 代码 Gate 4 命令仍全绿。 | fixed：Slice D TEST_CASE 名改为 ...(_ocr_p1_2787)（tags 同步加 ocr_p1_2787），原合并用例改名 digest-less evidence never yields identical verdicts (_ocr_p1_2786) 专测 #2786；Slice D 内新增部分 digest 反例直接测 #2787 分支。ctest -R '_ocr_p1_2787' 与 '_ocr_p1_2786' 各自选中对应用例且 GREEN。 | fixed |
| R3-06 | P1 | src/app/obia/rs_obia_main_window.cpp:677（:752-757, :1238-1241, :1404-1411） | #2819 scratchPath 非唯一导致 pending==confirmed，任务确认前覆写旧栅格、拒绝时删掉 m_segLabelsPath 仍指向的已确认文件；取消/失败分支未清 4 个 pending 路径成员。 | 与 R2-02/R2-13 同根因。RED 实测 _ocr_p1_2819 失败（21s 超时于首轮链 apply，随后修复后覆盖拒绝/路径唯一断言）。 | fixed：见 D-018 全量修复（唯一 scratch、受 confirmed 保护删除、promote 非空保护、失败/取消/提交被拒/rehydrate 失败统一清理 pending 路径与文件）；全链行为测试验证 confirmed 文件字节不变、两代路径不同、被拒文件已清、cancel 清空 pending。 | fixed |
| R3-07 | P1 | tests/test_obia_main_window.cpp:466 | #2818/#2819 用例基本是源码字符串钉，唯一运行时断言是构造后 !isBusy()（master 也过），且源码钉固化了固定 seg_labels.tif 错误写法。 | 源码钉 m_rehydrateWatcher && isRunning() 在 master 的 startRehydration 中已存在。 | fixed：删除全部源码钉与 tests/CMakeLists.txt 给 test_obia_main_window 新增的 CMAKE_SOURCE_DIR define；拆为两个独立 TEST_CASE：_ocr_p1_2818 真实跑 startRehydration 验证运行中 isBusy()==true 且三类任务入口均返回 -1、稳定后 isBusy()==false；_ocr_p1_2819 用 JobEngine 模拟执行体驱动生产全链验证 apply/refuse/cancel（QTimer 点击真实 QMessageBox No）。20 个非延期 issue 均有精确 (_ocr_p1_<n>) 命名的行为用例。 | fixed |
| R3-08 | P1 | .planning/security-output-transactions-and-contracts-202612/EVIDENCE.md:148/:260 与 PR_BODY 测试声明 | 审查读取 EVIDENCE 时尚无 Gate 5 宽正则 ctest 的执行记录而 PR_BODY 已声称逐条归属；另 EVIDENCE 用例计数失真、PR_BODY『每条均有红→绿』与 #2772 RED passed 冲突。 | 审查 #3 自报其阅读 EVIDENCE 时主代理正并行提交 da540baa2a、aeb4e916f6，读到的是提交前内容。 | fixed：(1) 宽正则 ctest 全量执行记录（构建齐全部 NOT_BUILT 目标后 253 用例、0 NOT_BUILT，246 passed、7 failed，7 条全部在独立 origin/master worktree 以完全相同文件:行号复现（见 Phase 7 最新复跑），含日志路径与退出码）已在 aeb4e916f6 写入 EVIDENCE『Gate 5 广谱定向套件与 master 归因』节；本次 review-fix 后已复跑并在 Phase 7 EVIDENCE 追加最新汇总（253 用例 246 passed，7 失败均为同一组 master 红）。(2) EVIDENCE 三处计数/红绿描述已就地加更正注记，EVIDENCE:3 D-024 与 :39 D-012 悬空引用已修正，#2772 改为真 staged 后 20 条均有实测 RED→GREEN（#2818 补充行为测试在原分支已通过、在 master 基线语义下为 RED，已在 EVIDENCE 与 PR_BODY 如实区分）。(3) PR_BODY 测试声明同步按最终实测更新。 | fixed |
| R3-09 | P2 | .planning/security-output-transactions-and-contracts-202612/DECISIONS.md:61（D-011 等） | DECISIONS 存在悬空引用（D-012、D-024）与多处重大取舍未记录；EVIDENCE wontfix-needs-design 说法与 PR_BODY fixed 不一致；D-008 有错别字。 | DECISIONS 原仅 D-001..D-011；EVIDENCE:3/:39/:143 引用不符。 | fixed：追加 D-014（#2772 staged 决策与 Linux RED 更正）至 D-021，覆盖 #2769 哨兵域、#2785 分母方案与 Completed 口径、#2784 默认空版本参数、OBIA 最小契约闭合（明确不采用 wontfix-needs-design，与 PR_BODY fixed 一致）、.partial 调和、#2787 全共享步骤门槛与用例归属、sidecar/stepAt/stub 取舍；D-008 笔误在勘误中记录。 | fixed |
| R3-10 | P2 | src/operators/otb/otb_operator_base.cpp:281 | Gate 1『无 .partial 残留』字面要求与 #2768 保留的 F09 .partial 取证行为冲突（测试 Section 2 与既有 F09 用例明确要求 .partial 存在）。 | OutputCleanup 改名 staged→<target>.partial；F09 既有测试 :456/:511/:561 要求 .partial 存在。 | justified：在 D-019 记录口径裁决——Gate 1 针对 #2768 要求的是既有目标不被改名/删除、目标位置不留半成品、目录无 staged .tmp 残留；本运行 staged 半成品按 F09 契约改名 <target>.partial 取证属预期行为，不硬改 3 条既有 F09 测试契约。代码侧补 staged sidecar 清理确保无 .tmp 伴生泄漏，测试同时断言旧目标字节全等且无 staged 残留。 | justified |
| R3-11 | P2 | tests/test_satellite_products.cpp:1256（satellite_products.cpp:1127） | #2763 测试在全部波段被过度拒绝时空数组循环 0 次即过；绝对路径/VSI 段没测 stackToGeoTiff fail-closed；canonical 符号链接校验无 symlink 用例。 | assertBandsInsideScene 只 range-for info.bands，无 B2–B5 存在断言；仅 ../ 段测了 stackToGeoTiff。 | fixed：断言 info.bands 非空、B2/B3/B4/B5 全部在表、B6 不在表；四个拒绝段（../、绝对路径、VSI、外部 symlink）全部断言 stackToGeoTiff(B6) 失败且 err 含 missingBands；另加 R2-04 全波段外部 symlink fail-closed 段。RED→GREEN 通过。 | fixed |
| R3-12 | P3 | tests/test_swarm_fix_processing.cpp:951/:1023 等 6 处 TEST_CASE 名 | 6 个 TEST_CASE 名不含闭合字面 (_ocr_p1_<n>)（2 个带 PROC- 前缀、1 个带 contract pin 后缀、2 个合并编号名）；2767 两条约 80% 样板重复。 | ctest -R 靠子串匹配尚能选中，但命名与约定不一致。 | fixed：2767 两例改 ... (_ocr_p1_2767) 并抽 verifyOcrP1267StagedCancel 公共 helper（去掉约 100 行重复样板）；删冗余 2782 源码钉用例；2786/2787 与 2818/2819 拆成独立 (_ocr_p1_<n>) 用例。经脚本逐编号核对 20 个非延期 issue 均存在精确 (_ocr_p1_<n>) 用例名。 | fixed |
| R3-13 | P3 | src/sdk/exprs/workflow_builder.h:63（tests/test_exprs_plugin_loader.cpp:2610） | WorkflowBuilder::stepAt 仅供 WorkflowStepBuilder 内部使用却放 public SDK 接口；2782 多一个与类型赋值编译期检查重复的源码钉 TEST_CASE。 | 全仓 grep 确认 stepAt 仅被 WorkflowStepBuilder::json() 调用；快照 TEST_CASE 中 const std::optional<LoadedPlugin> snapshot = registry.loaded(...) 编译期已保证非裸指针。 | fixed：stepAt 移入 private 并加 friend class WorkflowStepBuilder（附边界检查）；删除冗余源码钉 TEST_CASE（保留真实快照行为 TEST_CASE）。Gate 3 变为 3 个用例（2782/2799/2783 各一），与三条 issue 一一对应。 | fixed |
| R3-14 | P3 | src/operators/rs/rs_feature_normalize_operator.cpp:524（feature_stack:477 等） | 局部新增代码风格与文件主体不一致（Allman + 内空格 vs K&R + 无内空格）；rs_obia_main_window.cpp 重复添加两行既有 UI-16-F03 注释；test_plugin_host_process.cpp 多一空行。 | normalize 文件主体 K&R，新增 publish 块写成 Allman；OBIA cpp :1077-1078 注释重复两行。 | fixed：两个 feature operator 的 OutputCleanup 与 publish 新块统一改为 K&R 与无内空格写法；删除重复的 UI-16-F03 注释两行与多余空行。otb_operator_base.cpp 原 #647/OPS-RT-3 注释要点已保留并迁入 run() 参数改写处（说明为何按输出参数名匹配），属功能性重定位说明，非无关注释 churn。 | fixed |
| R3-15 | P3 | tests/test_satellite_products.cpp:1253 | #2763 测试在系统共享临时目录写死 ocr_p1_2763_secret.tif 且不清理，跨 worktree/重跑互相污染并遗留垃圾文件。 | QDir::temp().filePath("ocr_p1_2763_secret.tif") 无托管清理。 | fixed：改用独立 QTemporaryDir outsideTmp 存放外部 secret.tif，测试结束自动清理、并发隔离。 | fixed |

---

## 汇总核对

- 审查条数：3 份（#1 基线审计复核、#2 对抗审查、#3 Standards/Spec 审查），全部由独立只读子代理执行并落盘正文与发现表。
- P0 发现：3 份均为 0。
- P1 处置：#1 1 项 fixed（D-012 裁决 + PR_BODY 顶部披露）；#2 8 项全部 fixed；#3 8 项全部 fixed。
- P2/P3 处置：全部 fixed 或 justified（justified 项均在处置列给出明确理由与决策编号）。
- Gate 8 正则自检：`grep -cE`（gate 命令原文）实测结果粘于 EVIDENCE Phase 7 节。
