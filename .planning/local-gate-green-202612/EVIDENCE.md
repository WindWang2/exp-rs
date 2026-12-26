# EVIDENCE — local-gate-green-202612

验收只认本地命令：每条能力声明映射到 本地命令 + 退出码，否则显式标 `not-executed`。未使用 CI；全程不读取任何远端运行结果或 PR 检查状态。

## 环境与 configure

- 宿主：linux 6.18.68-1-cachyos-lts x64 · node v24.21.0 · python3 3.14.10 · lupdate `/usr/lib/qt6/bin/lupdate` 在位。
- 资源触发器可测性：`/proc/meminfo`、`/proc/loadavg`、`nproc` 均可读 → RSS/负载触发器**可测**（非 not-executed）。
- configure：`cmake --preset linux-dev` → **exit 0**（`/tmp/lgg-configure.log`；GOAL 字面的 `build-dev` 预设不存在，见 DECISIONS D-1）。

## 构建期资源采样（60 s 间隔）

（回填：/tmp/lgg-resource-log.txt 摘要）

## Phase 0 基线

- `bash scripts/local-gate.sh --fast` → **exit 1**，失败步 **ctest + node + translations**（冷 worktree 全量构建 ninja -j2，3907 步，约 45 分钟；完整摘要见 BASELINE §3b）。ctest 失败为新发现的成因④：`test_cli_history_dispatch_NOT_BUILT`（BASELINE §7b，D-13）。
- `bash scripts/local-gate.sh --fast --skip node,translations` → **exit 1**（ctest 仍红；前序 track 的"3c → 0"在冷检出上不成立，见 BASELINE §3c）。
- 主 node 套件：单独运行 151/133/0/18 **exit 0**；门禁内运行 151/136/0/15（3 条测试因 ctest 先建的夹具由 skip 转通过；两次均 0 fail）。
- lifecycle 单测（缺前置）：fail 1，AssertionError "Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root"，exit 1。
- 翻译检查器：exit 1，17 problem(s)（BASELINE §5 逐条）+ 1 stale WARN（RunHistoryDialog 'all projects'）。
- `--export-catalog <tmp>`（基线）→ **exit 6**，49 描述符被拒、未知族名 23 种（BASELINE §7；原始输出 `/tmp/lgg-export-baseline.log`）。
- 词表差集：BASELINE §7（含 `"task" :` 格式变体修正与 raster 拼写对）。
- 资源采样：前 35 分钟 load 峰值 8.17、mem ≤22%，门禁 -j1 触发器未触发；采样窗未覆盖构建尾段（采样器 35 轮到期），如实标注。
- configure exit 0（见上节）；`origin/master` 在 Phase 0 期间前进至 `9117f5d06d`（#2883 合入，+28 提交），首次提交后即 rebase。

## WP-A 门禁脚本语义

（回填）

## WP-B lifecycle 前置判定

（回填）

## WP-C 翻译新鲜度清零

（回填）

## WP-D 词表对齐

（回填）

## WP-E 收尾

（回填）

## OUT_OF_SCOPE（范围外发现）

（回填）
