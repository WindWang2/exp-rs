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
