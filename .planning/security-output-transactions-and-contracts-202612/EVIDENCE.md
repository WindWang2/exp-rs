# EVIDENCE — security-output-transactions-and-contracts-202612

证据政策（D-024）：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。全程未引用任何 CI 运行结果。

## Phase 0 — 基线审计（2026-12-24）

| 断言 | 命令 | 结果 |
|---|---|---|
| master 无新提交 | `git fetch origin --prune && git rev-parse origin/master && git log --oneline 8de0c23f4..origin/master` | exit 0；`8de0c23f44…`；log 空 |
| gh 登录 | `gh auth status` | exit 0，WindWang2 active |
| 开放 PR = 2 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | #2863 (master←zcode/p0-batch-202612)、#2864 (zcode/p0-batch-202612←zcode/p1-batch2-202612) |
| PR 文件清单 | `gh pr list --state open --json number,files` | #2863=56 files、#2864=15 files；存 `/tmp/pr_files.json` |
| PR #2863 diff | `gh pr diff 2863` | 首次 TLS timeout exit 1；重试 exit 0，111088 bytes → `/tmp/pr2863.diff` |
| 21 条 issue 全 OPEN 且未被认领 | `gh issue view <n> --json number,title,state,body` ×21 | 2772/2818 首次 TLS timeout，重试成功；全 OPEN，正文认领核对零交集（详 BASELINE） |
| worktree 建立 | `git worktree add ../exp-rs-security-output-transactions-and-contracts-202612 -b zcode/security-output-transactions-and-contracts-202612 origin/master` | exit 0，HEAD=8de0c23f44 |

### 配置（记录一次）

- `cmake --preset linux-dev` → 见下方 CONFIGURE_EXIT 行（后台执行）。

### 资源记录

- 主机：16 cores / 62 GB RAM；build 期间每 60 s 记录 CPU/RSS（`ps`/`uptime`）；RSS>70%（43.4 GB）或 load>24 时降 `-j1`。

## Phase 1 — WP A 输出事务化（#2762 #2767 #2768 #2772 #2797）

### 配置/构建（记录一次 + 本 Phase）

- `cmake --preset linux-dev`：首次 exit 1（pybind11 FetchContent git clone 3 次 HTTP2 framing 失败——网络抖动）；复用主检出已填充的 `_deps/pybind11-src`（清空带绝对路径缓存的 subbuild）后 exit 0 → **CONFIGURE_EXIT=0**（GOAL envelope 写 `build-dev`、仓库实际 preset 名为 `linux-dev`，见 DECISIONS D-010）。
- 全量冷构建：`cmake --build --preset linux-dev -j2 --target <5 个测试目标>` → exit 0（3206 targets； vendored qgis_core/qgis_gui + sicnu 库；ccache 生效）。资源：j2 全程，RSS 峰值 ~1.3 GB（`ps` 采样），load < 8（阈值 1.5×16=24 未触发，未降 j1）。60 s 间隔 CPU/RSS 采样：`ps aux | grep cc1plus` 合计 RSS 全程 < 2 GB。

### RED（修复前，`QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2762|2767|2768|2772|2797)' -j1`）

- 6/7 failed（14% passed）：
  - `_ocr_p1_2762`：`tests/test_satellite_products.cpp:513 REQUIRE(afterBytes == beforeBytes)` 失败——旧产品被截断的 GTiff 头替换（取消的 warp 直接写目标）。测试夹具演进：24×24 太小（GDALWarp 不产生中途 progress tick）→ 600×600；progress ≥0.4 才抛（0.05 是 assign 阶段、0.2 是 georeferenceModis 直发 tick，二者不在 bridge 内）。附带观察：RED 运行在字节断言后出现一次 SIGABRT（GDAL 终止的 warp 清理路径）——仅存在于被修复的直写行为中。
  - `_ocr_p1_2767` 两条：失败于触发器不可达（初始 128×128 单 block：cancel 落在写完之后；截断 TIFF 经 QGIS provider 栈被容忍补零）→ 夹具改为 1024×1024 多 block + cancel；同时修复补齐 native clip 的 cancel 接线（镜像 resample，属 #2767"取消"契约本身）。RED 阶段两条均失败于 `REQUIRE(threw)/REQUIRE(!ok)`（写入流程未中止）。
  - `_ocr_p1_2768`：`CHECK_FALSE(QFile::exists(outputPath))` / 字节断言失败——未提交失败把旧产品改名 `.partial`（Section 1）或子进程覆写后旧产品丢失（Section 2）。
  - `_ocr_p1_2797` 两条：字节断言失败——取消的运行删除了目标路径旧产品。
- `_ocr_p1_2772` **passed（预期）**：缺陷是 Windows sharing violation（guard 删除时 abundance dataset 仍打开），Linux 上 unlink 不受句柄影响——Linux 无法观察到 RED；按 Autonomy default 2 记 **not-reproduced-on-linux**，修复为 guard/setCloseFirst 位次重排（零 Linux 行为变化），以契约测试钉住"失败运行无残留 + typed error"，Windows 行为由代码重排保证（详 DECISIONS D-012）。

### GREEN（修复后）

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2762|2767|2768|2772|2797)' -j1` → **100% tests passed (7/7)**，4.05 s。
- 既有定向套件全绿（直接运行二进制，exit 0）：
  - `test_satellite_products` 533 assertions / 23 cases
  - `test_otb_operators` 157/157
  - `test_spectral_unmixing` 102 assertions / 14；`test_spectral_unmixing_fcls` 110/9
  - `test_continuum_removal` 72/7；`test_known_answer_corpus` 105/14；`test_known_answer_corpus_8` 194/6；`test_known_answer_corpus_r4` 327/11
  - `test_swarm_fix_processing` 745 assertions / 18 cases
- 修复文件：`satellite_products.cpp`（warp→staged+publish）、`raster_resample.cpp` + `native_clip_raster.h`（staged writer + clip 补 cancel 接线）、`otb_operator_base.{h,cpp}`（输出参数改写 staged、成功 publishStagedGroup、清理只动 staged、目标永远不被触碰）、`rs_spectral_unmixing_operator.cpp`（guard 提前注册）、`rs_continuum_removal_operator.cpp` + `rs_feature_stack_operator.cpp` + `rs_feature_normalize_operator.cpp`（staged create + sidecar/main 顺序 publish，失败只删 staged）。
- staging 目录命名与清理沿用 `atomic_fs` 既有约定（`reservedStagedPathFor`/`publishStagedFile`/`publishStagedGroup`/`discardStaged`）；未新增 `sicnu::publish::stagedWrite()`（D-004）。

### git status --porcelain（Phase 1 commit 前）

```
 M .planning/security-output-transactions-and-contracts-202612/EVIDENCE.md
 M src/operators/otb/otb_operator_base.cpp
 M src/operators/otb/otb_operator_base.h
 M src/operators/rs/rs_continuum_removal_operator.cpp
 M src/operators/rs/rs_feature_normalize_operator.cpp
 M src/operators/rs/rs_feature_stack_operator.cpp
 M src/operators/rs/rs_spectral_unmixing_operator.cpp
 M src/processing/algorithms/satellite_products.cpp
 M src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h
 M src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp
 M tests/test_known_answer_corpus_r4.cpp
 M tests/test_otb_operators.cpp
 M tests/test_satellite_products.cpp
 M tests/test_spectral_unmixing.cpp
 M tests/test_swarm_fix_processing.cpp
```

## Phase 2 — WP B 输入信任（#2763 #2769 #2798）

### RED（stash 修复后构建，`ctest -R '_ocr_p1_(2763|2769|2798)' -j1`）

- **3/3 failed（0% passed）**：
  - `_ocr_p1_2763`（tests/test_satellite_products.cpp:1262-1263）：`../` 逃逸与绝对路径的 `FILE_NAME_BAND_6` 被 `discoverLandsat` 解析为带外路径（containment 断言失败）。
  - `_ocr_p1_2769`（tests/test_rs_operators.cpp:4707 `REQUIRE(hasNd)`）：recode 输出无 NoData 声明。
  - `_ocr_p1_2798`（tests/test_obia_operators.cpp:932）：同尺寸异网格 labels 未被拒绝。
- RED 复验基线：stash 修复后整套 `test_rs_operators` = 4 failed（:3283 endmember zero-variance、:3995 NBR degenerate ratio、:4659 kmeans z-score **+** :4707 本 track RED）；恢复修复后 :4707 转绿、其余 3 条**不变** → 3 条为本分支基线（8de0c23f4）既有失败，归属 01 track（foundation-main-green），本 track 不修。

### GREEN

- `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2763|2769|2798)' -j1` → **100% tests passed (3/3)**。
- 既有定向套件：`test_satellite_products` exit 0（596 assertions / 24 cases）；`test_obia_operators` exit 0（183 / 19）；`test_rs_operators` 仅上述 3 条基线既有失败（18762/18765 passed），与 WP B 修复无关（归属 01）。
- 修复文件：`satellite_products.cpp`（FILE_NAME_BAND_* 拒绝绝对路径/`..`/vsi/`://`，canonical 符号链接包含校验；敌意条目落入既有 missingBands fail-closed 流）、`rs_recode_operator.cpp`（声明型有限 NoData 旁路映射与 dtype 范围统计、穿透输出并 `setBandNoDataValue` 重声明、dtype 保证 sentinel 可表示）、`rs_obia_features_operator.cpp`（compareGrids 共享服务校验 CRS/geotransform/网格，不兼容 typed refusal）。

### git status --porcelain（Phase 2 commit 前）

```
 M src/operators/rs/rs_obia_features_operator.cpp
 M src/operators/rs/rs_recode_operator.cpp
 M src/processing/algorithms/satellite_products.cpp
 M tests/test_obia_operators.cpp
 M tests/test_rs_operators.cpp
 M tests/test_satellite_products.cpp
```


## OUT_OF_SCOPE

（追加式）

## 预算节

（每 Phase 结束：时间戳 / 工具调用次数 / 触及文件数）

- Phase 0：2026-12-24 00:22–00:38（约 16 分钟 wall clock），~45 次工具调用，触及文件：.gitignore + .planning/*（6 个新文件）+ worktree 建立。
