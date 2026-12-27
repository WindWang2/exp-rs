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
| agent | `zcode/swarm-fix-agent-202612-w1` | `exp-rs-swarm-agent-202612` | 26 + #2945（5 处） | 运行中 |
| app | `zcode/swarm-fix-app-202612-w1` | `exp-rs-swarm-app-202612` | 24 | 运行中 |
| vendored | `zcode/swarm-fix-vendored-202612-w1` | `exp-rs-swarm-vendored-202612` | 12 | 运行中 |
| processing | `zcode/swarm-fix-processing-202612-w1` | `exp-rs-swarm-processing-202612` | 26 | 运行中 |
| operators | `zcode/swarm-fix-operators-202612-w1` | `exp-rs-swarm-operators-202612` | 26 | 运行中 |
| geospatial | `zcode/swarm-fix-geospatial-202612-w1` | `exp-rs-swarm-geospatial-202612` | 26 | 运行中 |
| scripts-build | `zcode/swarm-fix-scripts-build-202612-w1` | `exp-rs-swarm-scripts-202612` | 26 | 运行中 |
| tests-xcut | `zcode/swarm-fix-tests-xcut-202612-w1` | `exp-rs-swarm-tests-202612` | 15 + 3 条 #2859 尾项 | 运行中 |

第一波指派条目合计 181（每片目标深度修复 ≤ 约 12 条，其余回滚到后续波次）。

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

## 结果汇总（按波次填写）

（待第一波代理回报）
