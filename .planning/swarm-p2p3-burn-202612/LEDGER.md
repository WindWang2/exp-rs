# LEDGER — swarm：P2/P3 清单剩余条目清偿（2026-12-27 起）

编排 worktree `/home/kevin/projects/rs-studio/exp-rs-swarm-p2p3-202612`，分支 `zcode/swarm-p2p3-burn-202612`（基于 master `12906c22f3`）。本文件是唯一的进度台账；各分片的结果以 PR 正文为准，本台账只记汇总。

## 范围与起点

| 清单 | issue | 表格条目 | 此前已处置 | 起点剩余 |
|---|---|---|---|---|
| engine | #2854 | 448 | 0 | 448 |
| xcut | #2860 | 118 | 2 | 116 |
| tests | #2859 | 191 | 191（PR #2880：142 fixed / 34 wontfix / 8 not-reproduced / 3 already-fixed / 3 needs-product-track / 1 deferred） | 0（3 条产品侧尾项转入 tests-xcut 片） |
| app | #2857 | 28 | 0 | 28 |
| agent | #2855 | 26 | 8（PR #2882） | 18 |
| vendored | #2858 | 26 | 14（PR #2882：11 fixed + 3 already-healed） | 12 |
| 独立 | #2945 | 5 处 | 0 | 5 处（并入 agent 片） |

合计：表格条目 837（清单标题计数 859，差额为未进表格的条目），此前已处置 215，**起点剩余 622 + #2945**。完整起点清单见 `REMAINING.tsv`。

既成事实（不属本 swarm，供关闭 issue 时参考）：#2859 的 191 条已由 #2880 全部处置，issue 仍未关闭。

## 规则

- 契约全文见 `CONTRACT.md`（分片代理必读）；每个条目的状态必须是 fixed / already-fixed / not-reproduced / wontfix / deferred / untouched 之一，并附命令输出或代码引用。
- 分片按目录所有权划分，同一波内一个文件只归一个代理；PR 引用伞形 issue 用 `Refs #`，不合并、不读 CI、不在 issue 上评论。
- 验证全部来自本机构建 + 定向 ctest（`QT_QPA_PLATFORM=offscreen`、`-j1`）。

## 第一波（2026-12-27 23:00 派发，8 片）

| 分片 | 分支 | worktree | 条目 | 状态 |
|---|---|---|---|---|
| agent | `zcode/swarm-fix-agent-202612-w1` | `exp-rs-swarm-agent-202612` | 26 + #2945（5 处） | PR #3010 — 11 修 / 13 早已修 / deferred 1、wontfix 2、not-reproduced 3、untouched 1；验证全绿 |
| app | `zcode/swarm-fix-app-202612-w1` | `exp-rs-swarm-app-202612` | 24 | PR #3011 — 11 修 / 7 早已修 / deferred 5、not-reproduced 1；验证全绿 |
| vendored | `zcode/swarm-fix-vendored-202612-w1` | `exp-rs-swarm-vendored-202612` | 12 | PR #3006 — 11 修 / 1 不修；验证全绿 |
| processing | `zcode/swarm-fix-processing-202612-w1` | `exp-rs-swarm-processing-202612` | 26 | PR #3005 — 20 修 / 5 早已修 / 1 延后；验证全绿 |
| operators | `zcode/swarm-fix-operators-202612-w1` | `exp-rs-swarm-operators-202612` | 26 | PR #3007 — 12 修 / 5 早已修 / 1 无法复现 / 8 未触及；验证全绿 |
| geospatial | `zcode/swarm-fix-geospatial-202612-w1` | `exp-rs-swarm-geospatial-202612` | 26 | PR #3004 — 18 修 / 7 早已修 / 1 延后；验证全绿 |
| scripts-build | `zcode/swarm-fix-scripts-build-202612-w1` | `exp-rs-swarm-scripts-202612` | 26 | PR #3012 — 13 修 / 2 早已修 / deferred 1、untouched 10；验证全绿 |
| tests-xcut | `zcode/swarm-fix-tests-xcut-202612-w1` | `exp-rs-swarm-tests-202612` | 17（15 条清单项 + 2 条 #2859 尾项） | PR #3008 — 4 修 / 9 早已修 / deferred 3、wontfix 1 |

第一波各 PR 表格合计 **188 行**：起点池内 180 条、#2945 的 5 处、#2859 的 3 条产品侧尾项（每片目标深度修复 ≤ 约 12 条，其余回滚到后续波次）。

## 后续波次池（未指派）

src/cli 31、src/analysis 30、src/experiment 29、src/data 22、src/python 15、src/dataset 15、src/providers 11、src/runtime 9、src/sdk 7、src/plugins 6、src/study 2、其他 3；以及第一波各片未触及的条目。

## 预检（最新 master 可构建性）—— 结果：master 红构建，已热修（PR #3003）

- configure：`cmake --preset linux-dev` exit 0（22:53:57–22:55:56，0 错误）。
- 预热构建暴露 **master @12906c22f3 在 linux-dev 预设下无法构建**（昨天 `343362fdc4` 同机两目标均可编，均为当日合入引入）：
  1. `libqgis_gui.so` 链接失败——moc 多重定义（`QgsDockBrowserTreeView::metaObject()`、`QgsFeatureFilterWidget::metaObject()`）。根因：#3001（Phase 7）的孤儿头计算把 `QGIS_GUI_PRIVATE_HDRS` 里的 `.cpp` 伴生源也当成孤儿塞回 `qgis_gui`，且未镜像 AUTOMOC 的 `X.cpp`↔`X_p.h` 配对规则。
  2. `sicnu_plugins_hostprocess` 3 个 TU 与 `tests/test_plugin_host_process.cpp` 编译失败——`RSOperator` 不完整类型。根因：#2993（Phase 0 解环）从 `src/sdk/exprs/plugin_interface.h` 摘掉了向上的 `#include "operators/framework/rs_operator.h"`，这 4 个 TU 此前只靠这条传递包含。
- 热修分支 `zcode/hotfix-master-red-202612`（`eb9fa00e38` 插件宿主 3 个 TU 补直接包含；`fdd53a869e` 修正 `src/gui/CMakeLists.txt` 孤儿规则；`af04eb69d9` 测试 TU 补包含）→ **PR #3003**（未合并）。
- 热修验证：同一目标集（22 个夹具 + 3 个生产库 + 2 道门禁 + 各片 80 个测试目标，共 1,040 步）`BUILD_RC=0`，FAILED=0；定向 ctest 14 个用例 100% 通过（含 `test_plugin_host_process`、`test_build_wiring_drift`、`test_mission_surface_parity`、`test_surface_e2e`）。
- 编排决定：(a) 8 个代理在预热期间**暂停构建**（避免 9 个冷构建目录重复编译同一批 TU），预热由编排 worktree 的单个构建以 `-j8` 完成——偏离"每构建 -j2"常规，前提是其余构建全部暂停；(b) 放行时各片先 `git rebase origin/zcode/hotfix-master-red-202612` 再构建，PR base 仍为 master，正文注明底部 3 个热修提交在 #3003 合入后自动从 diff 消失。23:33 创建 `/tmp/swarm-state/BUILD-GO` 并通知全部 8 片。

## 结果汇总

### 第一波（2026-12-27 23:00 – 12-28 00:10）

8 个代理在"暂停构建、只核实与改代码"的阶段把 8 片全部处置并提交（共 66 个修复/测试提交，均已 rebase 到热修 #3003 之上）。放行构建后主机 OOM、运行时崩溃、代理全部中断（见下"事故"）。按用户约束**最多 4 片、严格串行**，由编排者在预热过的单个构建目录里逐片验证并开 PR：

| 分片 | PR | 条目 | fixed | already-fixed | 其他 | 验证 |
|---|---|---|---|---|---|---|
| geospatial | #3004 | 26 | 18 | 7 | deferred 1 | 构建 0 失败；ctest 91/91 |
| processing | #3005 | 26 | 20 | 5 | deferred 1 | 构建 0 失败；ctest 38/38 |
| vendored | #3006 | 12 | 11 | 0 | wontfix 1 | 构建 0 失败；自带回归 16/16；相关现有测试 8 个二进制 78 用例全过 |
| operators | #3007 | 26 | 12 | 5 | not-reproduced 1、untouched 8 | 构建 0 失败；ctest 70/70（含 surface 快照门禁） |
| **合计** | | **90** | **61** | **17** | deferred 2、wontfix 1、not-reproduced 1、untouched 8 | |

编排者在代理提交之上追加的 3 个修正（都写进了对应 PR 的验证一节）：

- geospatial `0140b6f8d3`：EN-16-F17 的回归用例首轮失败——PROJ 对纬度 90° 报告成功并返回有限的越域坐标，只有越过极点才判失败；修复补上"非有限坐标同样计为失败样本"，用例改用纬度 91°。
- vendored `3a7cd82733`：VD-09-F01 首轮**编译失败**——代理写了 Qt6 不存在的 `QList::removeDuplicates()`，改为就地去重。
- operators `c3a842d375`：按文档流程用 `surface_snapshot_regen` 重新生成 `tests/surface_diff_snapshot.json`（3 条描述字符串变化）。

### 第二批（2026-12-28 00:10 – 01:10）

同法（预热目录、串行、`-j2` 构建 / `-j1` ctest）验证剩余 4 片并开 PR：

| 分片 | PR | 行 | fixed | already-fixed | 其他 | 验证 |
|---|---|---|---|---|---|---|
| tests-xcut | #3008 | 17 | 4 | 9 | deferred 3、wontfix 1 | 构建 0 失败；ctest 22/22；2 道门禁二进制直接运行 |
| agent | #3010 | 31 | 11 | 13 | deferred 1、wontfix 2、not-reproduced 3、untouched 1 | 构建 0 失败；ctest 50/50；`Closes #2945` |
| app | #3011 | 24 | 11 | 7 | deferred 5、not-reproduced 1 | 构建 0 失败（含主程序 `sicnu_geo_rs`）；ctest 34/34 |
| scripts-build | #3012 | 26 | 13 | 2 | deferred 1、untouched 10 | 构建 0 失败；`cmake --preset linux-dev` exit 0；ctest 6/6（新脚本测试 + 命令面用例）；SFCGAL 探针复现；示例插件直接编译链接通过（`build-examples.sh` 在预热目录缺安装产物未能执行，RC=1） |
| **合计** | | **98** | **39** | **31** | deferred 10、wontfix 3、not-reproduced 4、untouched 11 | |

**第一波总计**：188 行，fixed 100 / already-fixed 48 / deferred 12 / wontfix 4 / not-reproduced 5 / untouched 19。

编排者在代理提交之上追加的修正（第二批，均写进对应 PR）：

- agent `88d90d2a39`：X-EN-01-F03 首轮**编译失败**——代理用的 `GDAL_OF_UNIQUE` 在本项目所链接的 GDAL 里不存在；还原两处 `GDALOpenEx` 标志，该项改记 not-reproduced。另补入漏掉的 X-EN-04-F01（untouched）行，`Closes #2945` 写进正文。
- tests-xcut：无代码修正；PR 验证段按实况改写——定向 ctest 对该片是 "No tests were found"（退出码 0 但零用例），门禁二进制改为直接运行；`test_build_wiring_drift` 与 master 同红、违规集合与分片无关。
- app：无代码修正；复核确认 `JobEngine::shutdown()` 返回"截止时仍在跑的线程数"、查询路径的 `app` 恒为 `QgsApplication`、版面导出边长检查此前一直拿 0.0 比较（死检查）。PR 正文明示：UI3-01-F15 的读取回退翻转了 a1029d69d9 台账里"旧设置有意不迁移"这一半决定（写入路径仍只写作用域键）。
- scripts-build `08846fb633`：代理的两条 fixed 自带缺陷——(a) wordcount 的 `in_word` 只在含词的块上刷新，词正好结束在 1 MiB 块边界且后跟整块空白时下一个词被多减一次（3 个探针各少计 1，旧实现正确）；(b) `gen_lab_docs.load_labs` 在 `try` 之外 `read_text`，坏 UTF-8 仍是裸 traceback，且"字节上限"是整读后才比较长度。两处已修并补回归用例。`6c0cf935cf`：data-provider-demo 用的 `std::filesystem::u8path` 在 C++20 已弃用、每次编译告警，改为 `std::u8string` 构造。
- PR 标题/概述与表格对账：#3006（10→11 修）、#3008（already-fixed 8→9）、#3010（12→11 修）已按表格更正。

**剩余池**（机械计算：`REMAINING.tsv` 622 行 − 第一波表格覆盖且已处置的 161 行）= **461**，其中 19 条为第一波 untouched（EN-10 ×7、EN-31 ×6、EN-36-F04、EN-41 ×4、X-EN-04-F01），442 条未指派（见"后续波次池"）；子集已导出 `/tmp/swarm-state/REMAINING.wave2.tsv`。#2945 的 5 处全部在 #3010 内处置。

### master 红门禁：`test_build_wiring_drift`（未修，超出本 swarm 范围）

- master `12906c22f3`（含热修 #3003）上该门禁 **12 个用例中 4 个失败**，违规输出 248 行：`test_shell_component_bootstrap` / `test_component_framework` 未注册进 ctest；`sicnu_range_cache_disk_pid_guard` 的 jsoncpp 链接位置；新 OBJECT 库提供了伴生实现体；`tests/test_analysis_swarm_w1_07.cpp` 缺直接包含。来源是当日合入的 phase PR（#2993–#3001）。
- 该二进制自身未注册进 ctest，需从 `.build/linux-dev/tests` 直接运行并设 `SICNU_SOURCE_DIR=<worktree>`；带不带分片违规集合相同，故不是分片引入。建议单开修复轨道。

### 事故与教训（2026-12-27 23:34–23:41）

- **现象**：放行后 8 个 worktree 同时冷构建；可用内存从 53 GB 跌到 8.5 GB、开始交换，随后 ZCode 运行时进程崩溃，8 个代理全部中断。
- **根因**：`qgis.h` 预编译头的生成命令经 `ccache` 调用，`ccache` 为算哈希跑的 `cc1plus -E` 每个瞬时占 **22 GB**；PCH 生成不受 ccache 缓存、每个 worktree 各要跑一遍（10 个目标），8 个 worktree 并发即 OOM。该步骤单独跑只需约 11 秒——问题是并发，不是耗时。此前的资源守卫只看 CPU 负载与"发起前"的可用内存，没有覆盖这种瞬时峰值。
- **为什么复制 PCH 没用**：ninja 的依赖日志里没有复制进来的产物的记录，仍会重跑该边。
- **处置**：改在预热过的单个构建目录里串行验证（检出分片分支 → 增量构建 → 定向 ctest），每片构建只编它改过的文件；并行度回到预设的 `-j2` / ctest `-j1`；本机同时还有其他会话在构建。
- **教训**：(1) 多代理 swarm 在这台主机上**不能各自构建**——要么单个预热目录串行验证，要么全机级的构建互斥；(2) "只改代码不构建"的代理产出必须经过一次真实构建才能信：4 片里有 2 片首轮即失败（一处 Qt API 不存在、一处测试前提与 PROJ 实际行为不符）；(3) 代理报告的数字要机械复核（geospatial 草稿把 18 条 fixed 写成了 16）。
(4) ctest 退出码 0 不等于跑了测试："No tests were found" 同样返回 0，必须看 `tests passed out of N` 那一行；`sicnu_discover_tests` 注册的是裸 Catch2 用例名，用目标名做 `-R` 选不中（`ctest -N -N` 也不打印命令行，按路径 grep 会误判"未注册"）。
(5) 事后改动表格里的任何一行（还原、补行、改状态），标题与概述的计数就会漂移——开 PR 与收尾时各做一次"标题/概述 vs 表格"机械对账（本次查出 #3006、#3008、#3010 三处）。
(6) 代理的 fixed 需要行为探针而不只是构建：scripts-build 的 13 条 fixed 里有 2 条自身逻辑错误（跨块少计、`except` 够不着解码错误），分片自带的测试恰好都碰不到。
