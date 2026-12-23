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
