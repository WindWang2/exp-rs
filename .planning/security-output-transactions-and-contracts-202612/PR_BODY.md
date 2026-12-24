# fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条）

> **未使用 CI，验收全部来自本地命令**（`QT_QPA_PLATFORM=offscreen` + targeted
> `ctest -j1`，逐条证据见
> `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`）。
> master 只读（分支自 `origin/master` = `8de0c23f44` 分出）；force push 禁止；
> 本 PR 创建后不合并、不读取检查状态。

与开放 PR 的文件级比对见 BASELINE.md「OWNED_BY_OPEN_PR」表：#2863/#2864 的认领
issue 与本 track 21 条零交集；重叠文件中仅
`src/operators/runtime/python_environment.cpp`（#2773）按 GOAL 指定处置为
deferred，其余修复位点与 #2863 的 parseBounded hunks 不相交（逐 hunk 核对）。

## Issue 处置表（21 行，每行有且仅有一个状态）

| Issue | 包 | 主题 | 状态 | 本地验收（全部实测通过） |
|---|---|---|---|---|
| #2762 | A | modis_georeference 重投影绕过 staged publication，失败/取消毁旧成果 | fixed | `ctest -R '_ocr_p1_2762' -j1`：warp 中途取消后旧目标 sha256 不变 |
| #2767 | A | resample / clip-by-extent 直接写最终目标 | fixed | `ctest -R '_ocr_p1_2767' -j1`：取消后旧目标字节不变，无 `.partial` 残留 |
| #2768 | A | OTB 失败/取消清理改写既有目标 | fixed | `ctest -R '_ocr_p1_2768' -j1`：输出走 staged 路径，清理不触碰目标 |
| #2772 | A | unmixing `errorOut` 创建前未关数据集（Windows sharing violation） | fixed | `ctest -R '_ocr_p1_2772' -j1`：guard `setCloseFirst` 先于两次创建 |
| #2797 | A | continuum_removal / feature_stack / feature_normalize 失败删除既有输出 | fixed | `ctest -R '_ocr_p1_2797' -j1`：staged 创建 + 组发布，失败只清 staged |
| #2763 | B | Landsat MTL `FILE_NAME_BAND_*` 路径逃逸（绝对路径 / `..` / vsi） | fixed | `ctest -R '_ocr_p1_2763' -j1`：恶意条目进 missingBands fail-closed 流 |
| #2769 | B | `rs:recode` 不识别有限 NoData | fixed | `ctest -R '_ocr_p1_2769' -j1`：NoData 不参与映射/范围统计，输出保留 NoData |
| #2798 | B | `rs:obia_features` 不校验 labels CRS/geotransform | fixed | `ctest -R '_ocr_p1_2798' -j1`：`compareGrids` typed refusal |
| #2782 | C | `PluginRegistry::loaded()` 返回内部元素指针，锁外解引用竞争 | fixed | `ctest -R '_ocr_p1_2782' -j1`；新签名 `std::optional<LoadedPlugin>` 快照 |
| #2799 | C | `WorkflowStepBuilder` 保存 vector 元素指针，append 重分配后 UAF | fixed | `ctest -R '_ocr_p1_2799' -j1`：builder 改存 owner + index |
| #2783 | C | Windows worker 路径发现用 ANSI API，非 ASCII 安装路径失真 | fixed | `ctest -R '_ocr_p1_2783' -j1`：`GetModuleFileNameW`/`GetFileAttributesW` + UTF-8 内部路径 |
| #2761 | D | SAR speckle 输出沿用 dataset 级辐射定标状态（band 缺失） | fixed | `ctest -R '_ocr_p1_2761' -j1`：`effectiveBandRadiometricState(src, band)` |
| #2777 | D | CN 数字 BandID calibration 路径未归一（`B1`/`1` 分裂） | fixed | `ctest -R '_ocr_p1_2777' -j1`：`normalizeCnBandId` 应用 |
| #2784 | D | annotation 查询缺 `dataset_version_id` 维度，跨版本串标 | fixed | `ctest -R '_ocr_p1_2784' -j1`：SQL 按 dataset_version_id 过滤 |
| #2785 | D | Benchmark 分母漏掉无矩阵单元的 truth 行（accuracy 虚高） | fixed | `ctest -R '_ocr_p1_2785' -j1`：`abstentions + missingPredictions` 计入分母 |
| #2786 | D | FirstDivergence identity shortcut 覆盖缺失/不可比 digest | fixed | `ctest -R '_ocr_p1_2786' -j1`：身份短路需 `outputsVerifiablyEqual` |
| #2787 | D | 全部输出证据缺失 + operator 差异 → 误判 equivalent 无 gap | fixed | `ctest -R '_ocr_p1_2787' -j1`：等价结论需 verified 输出证据 |
| #2818 | D | rehydration 运行中 `isBusy()` 放行新任务，复用同一 scratch 路径 | fixed | `ctest -R '_ocr_p1_2818' -j1`：busy 契约覆盖 rehydration |
| #2819 | D | 拒绝确认后路径成员指向新任务输出，新旧证据混用 | fixed | `ctest -R '_ocr_p1_2819' -j1`：pending/confirmed 分离，拒绝恢复旧路径 |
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
- 每条 issue 均有红→绿证据（修复暂存构建 = RED，修复后 = GREEN），命令与输出粘入 EVIDENCE.md。
- 受影响模块定向套件（`ctest -R 'operator|classification|benchmark|first_divergence|plugin|workflow_builder|obia' -j1`）：构建齐全部匹配目标后共 252 条发现用例，245 passed、7 failed。7 条失败均已在 `origin/master`（`8de0c23f44`）独立 worktree 构建复现于**完全相同文件与行号**（既有 master 红，非本 track 引入，归属明细见 EVIDENCE.md Phase 5）。
- `git diff --name-only origin/master -- .github` → 无输出（未触碰任何 workflow）。
