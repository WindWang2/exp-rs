# fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条）

> **未使用 CI，验收全部来自本地命令**（`QT_QPA_PLATFORM=offscreen` + targeted
> `ctest -j1`，逐条证据见
> `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`）。
> master 只读（分支自 `origin/master` = `8de0c23f44` 分出）；force push 禁止；
> 本 PR 创建后不合并、不读取检查状态。

与开放 PR 的文件级比对见 BASELINE.md「OWNED_BY_OPEN_PR」表：Phase 0（00:22–00:38）时仅有
#2863/#2864 两个开放 PR，认领交集为 0。

> **⚠️ 合并前必读：与本分支创建后新出现的开放 PR 重叠**
>
> - **#2869**（`zcode/p1-batch3-202612` → base `zcode/p1-batch2-202612`，栈式叠在 #2864/#2863 之上，**未合入 master**，创建于 `2026-12-24T01:56:41Z`（= 本地 `09:56:41 +0800`），晚于 Phase 0 约 9.4 小时，且晚于本分支全部 20 条修复的提交时间 `01:42`–`02:29` 本地）在正文中认领并实现了本 track 21 条中的 **13 条**：`#2761 #2763 #2767 #2768 #2772 #2782 #2784 #2785 #2786 #2787 #2797 #2798 #2799`。本分支对它们的实现已独立红→绿验证完成，未因一个未合并的后至 PR 销毁已完成工作（裁决与备选分析见 `DECISIONS.md` **D-012**）。两边有 22 个文件 hunk 区间直接重叠，**合并时大概率冲突，请维护者二选一或择一合并**。
> - **#2761 存在语义分歧**：本分支用 `effectiveBandRadiometricState(src, band)` 写 dataset 级状态；#2869 用新增 `speckleOutputStateToken(src, band)`（混合波段不写 dataset 级 token）并另改 `rs_sar_speckle_operator.cpp` 写 band-map。合并时须二选一。
> - **仅本 PR 提供的修复（#2869 未覆盖）**：`#2762`（MODIS warp 输出事务化）、`#2769`（recode NoData）、`#2777`（CN BandID 归一）、`#2783`（Windows worker 宽字符路径）、`#2796`（ELF 解析有界化）、`#2818`/`#2819`（OBIA busy 与拒绝回滚）。#2773 仍按 GOAL 指定 `deferred-owned-by-2863`。
> - **与 #2866 / #2867 / #2868 的文本插入重叠**（若它们先合入 master）：`.gitignore` 白名单段（取并集即可）、`CHANGELOG.md` 顶部 `[Unreleased]` 小节（上下并存即可）、`tests/CMakeLists.txt`（hunk 区间不相交）。

下表「状态」指**本 PR 分支自身**对该 issue 的处置结果。

## Issue 处置表（21 行，每行有且仅有一个状态）

| Issue | 包 | 主题 | 状态 | 本地验收（全部实测通过） |
|---|---|---|---|---|
| #2762 | A | modis_georeference 重投影绕过 staged publication，失败/取消毁旧成果 | fixed | `ctest -R '_ocr_p1_2762' -j1`：warp 中途取消后旧目标 sha256 不变 |
| #2767 | A | resample / clip-by-extent 直接写最终目标 | fixed | `ctest -R '_ocr_p1_2767' -j1`：取消（含预取消）后旧目标字节不变，无 `.tmp`/`.partial` 残留 |
| #2768 | A | OTB 失败/取消清理改写既有目标 | fixed | `ctest -R '_ocr_p1_2768' -j1`：输出走 staged 路径并支持 `?` 扩展文件名；清理只动 staged 与伴生 sidecar（F09 `.partial` 取证仅针对本次 staged 半成品，旧目标字节不变） |
| #2772 | A | unmixing `errorOut` 创建前未关数据集（Windows sharing violation） | fixed | `ctest -R '_ocr_p1_2772' -j1`：双输出 staged 化 + `setCloseFirst` 先于两次 create；失败/取消后预置旧目标 sha256 不变（Linux 实测 RED→GREEN） |
| #2797 | A | continuum_removal / feature_stack / feature_normalize 失败删除既有输出 | fixed | `ctest -R '_ocr_p1_2797' -j1`：staged 创建 + 组发布，失败只清 staged |
| #2763 | B | Landsat MTL `FILE_NAME_BAND_*` 路径逃逸（绝对路径 / `..` / vsi） | fixed | `ctest -R '_ocr_p1_2763' -j1`：恶意条目进 missingBands fail-closed 流 |
| #2769 | B | `rs:recode` 不识别有限 NoData | fixed | `ctest -R '_ocr_p1_2769' -j1`：有限整型 NoData（|v|≤2²⁴）不参与映射与范围统计并在输出保留；超域哨兵类型化拒绝 |
| #2798 | B | `rs:obia_features` 不校验 labels CRS/geotransform | fixed | `ctest -R '_ocr_p1_2798' -j1`：`compareGrids` typed refusal |
| #2782 | C | `PluginRegistry::loaded()` 返回内部元素指针，锁外解引用竞争 | fixed | `ctest -R '_ocr_p1_2782' -j1`；新签名 `std::optional<LoadedPlugin>` 快照 |
| #2799 | C | `WorkflowStepBuilder` 保存 vector 元素指针，append 重分配后 UAF | fixed | `ctest -R '_ocr_p1_2799' -j1`：builder 改存 owner + index |
| #2783 | C | Windows worker 路径发现用 ANSI API，非 ASCII 安装路径失真 | fixed | `ctest -R '_ocr_p1_2783' -j1`：`GetModuleFileNameW`/`GetFileAttributesW`（`widePathFromUtf8`）+ UTF-8 内部路径；**Windows 分支编译/运行 not-executed**（Linux 宿主，宽字符源码钉与 POSIX 行为段实测） |
| #2761 | D | SAR speckle 输出沿用 dataset 级辐射定标状态（band 缺失） | fixed | `ctest -R '_ocr_p1_2761' -j1`：单带用 `effectiveBandRadiometricState`；多带逐带 band 级声明，dataset 级保持 band 1 |
| #2777 | D | CN 数字 BandID calibration 路径未归一（`B1`/`1` 分裂） | fixed | `ctest -R '_ocr_p1_2777' -j1`：`normalizeCnBandId` 应用 |
| #2784 | D | annotation 查询缺 `dataset_version_id` 维度，跨版本串标 | fixed | `ctest -R '_ocr_p1_2784' -j1`：SQL 按 dataset_version_id 过滤 |
| #2785 | D | Benchmark 分母漏掉无矩阵单元的 truth 行（accuracy 虚高） | fixed | `ctest -R '_ocr_p1_2785' -j1`：缺失 prediction 与 abstention 各计一次入分母，ignore/空标签行不入分母 |
| #2786 | D | FirstDivergence identity shortcut 覆盖缺失/不可比 digest | fixed | `ctest -R '_ocr_p1_2786' -j1`：身份短路需 `outputsVerifiablyEqual` |
| #2787 | D | 全部输出证据缺失 + operator 差异 → 误判 equivalent 无 gap | fixed | `ctest -R '_ocr_p1_2787' -j1`：共享匹配步骤全部有可比较 digest 且至少一个 verified-equal 才判 equivalent，否则 incomplete + gap |
| #2818 | D | rehydration 运行中 `isBusy()` 放行新任务，复用同一 scratch 路径 | fixed | `ctest -R '_ocr_p1_2818' -j1`：真实 rehydration 运行中 `isBusy()` 为真并拒绝三类任务准入 |
| #2819 | D | 拒绝确认后路径成员指向新任务输出，新旧证据混用 | fixed | `ctest -R '_ocr_p1_2819' -j1`：每任务唯一 scratch、pending/confirmed 分离；全链模拟执行体测试验证拒绝保留旧目标字节 |
| #2796 | D | ELF 依赖报告对损坏 bundle 巨量分配/异常中止（traceback 非零退出） | fixed | `ctest -R '_ocr_p1_2796' -j1`：全部读取按实际文件大小 + 上限有界，typed unparsed |
| #2773 | E | 托管 Python 环境 `QLockFile` 因目录未创建误报 busy | deferred-owned-by-2863 | 文件 `python_environment.cpp` 在 #2863 清单（GOAL 明文指定）；已核对 #2863 hunk 仅 parseBounded 迁移、不修该位点 → #2863 合入后由后续 track 修复 |

`open` 状态行数 = 0（20 × fixed，1 × deferred-owned-by-2863）。

## 提交清单（按工作包顺序）

1. `Phase 0` — GOAL/BASELINE/DECISIONS/EVIDENCE/PLAN 落盘 + `.gitignore` 白名单
2. `WP A` — 输出事务化五条（#2762 #2767 #2768 #2772 #2797）
3. `WP B` — 输入信任三条（#2763 #2769 #2798）
4. `WP C` — 生命周期与宿主三条（#2782 #2799 #2783）
5. `WP D` — 证据诚实性八条（#2761 #2777 #2784 #2785 #2786 #2787 #2818 #2819）
6. `#2796` — ELF 依赖报告脚本加固
7. `WP E` — 本 PR 元数据 + CHANGELOG

## 测试说明

- 全部测试使用仓库内夹具与合成数据，无外部下载、无新增第三方依赖、无新增构建选项。
- 20 条非延期 issue 均经红→绿验证（含 Phase 6 审查后第二轮修复的独立 test-first RED 证据，命令与输出见 EVIDENCE.md）。其中 #2818 的 `isBusy()` 纳入 watcher 逻辑在本分支初版已就位，Phase 6 补强为真实 rehydration 运行中的准入行为测试（在 master 无该逻辑的语义下为 RED）；#2783 的 Windows 分支编译/运行标为 not-executed。全部 20 条非延期 issue 在 CTest 注册名中均有精确 `(_ocr_p1_<n>)` 用例。
- 五个 Gate 家族定向命令全部 100% passed（分别 12 / 3 / 4 / 10 / 1 条 CTest 用例，合计 30 条 `_ocr_p1_` 用例全绿）；受影响模块既有套件（debugger 62/62、OBIA 窗口 14/14、OTB 基础与操作算子、卫星产品、工作流、插件加载、SDK schema、原子持久性等）均绿，模块套件内的少量失败均验证为 master 既有红（逐条位置对照见 EVIDENCE.md）。
- 受影响模块定向套件（`ctest -R 'operator|classification|benchmark|first_divergence|plugin|workflow_builder|obia' -j1`）：构建齐全部匹配目标后共 253 条发现用例（0 NOT_BUILT），**246 passed、7 failed**。7 条失败均已在 `origin/master`（`8de0c23f44`）独立 worktree 构建复现于**完全相同文件与行号**（既有 master 红，非本 track 引入；本 track 的 #2785 分母修正后 `test_experiment_benchmark_r4.cpp:242` 的失败数值与 master 完全一致为 1/3，归属明细见 EVIDENCE.md Phase 5 / Phase 7）。
- `git diff --name-only origin/master -- .github` → 无输出（未触碰任何 workflow）。
