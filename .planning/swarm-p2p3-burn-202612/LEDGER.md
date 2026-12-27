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

## 预检（最新 master 可构建性）

- configure：`cmake --preset linux-dev` exit 0（22:53:57–22:55:56，0 错误）。
- 构建：22 个夹具 + `test_build_wiring_drift` / `test_mission_surface_parity` / `test_workbench_host` / `test_export_archive` / `test_surface_e2e`（4,528 步，进行中，日志 /tmp/swarm-state/logs/preflight-build.log）。

## 结果汇总（按波次填写）

（待第一波代理回报）
