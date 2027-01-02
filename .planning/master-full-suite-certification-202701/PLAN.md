# PLAN — master-full-suite-certification-202701

Track: `zcode/master-full-suite-certification-202701` · worktree `../exp-rs-master-full-suite-certification-202701` · 基点 `origin/master` = `5dcd616996`（GOAL 文基线 `6d6d8ddb9` 之后 +4 提交：#3052、#3053 已合入）。

## 启动条件裁决

GOAL 启动条件：同批 01（`zcode/landing-verify-uncompiled-merges-202701`）已合入才直接继续；未合入时以 Phase 0 构建探针裁决。
实测：`git cat-file -e origin/master:scripts/dev/affected_targets.py` → 失败（01 **未合入**）→ 走构建探针路径：空构建树 `cmake --preset linux-dev && cmake --build --preset linux-dev`（`-j2`），退出码 0 → 继续；非 0 → 记首批错误原文、写收尾报告、停止。

## 阶段计划

| 阶段 | 内容 | 出口判据 |
| --- | --- | --- |
| P0 | 基线审计 + worktree + GOAL/BASELINE 落盘 + 构建探针 + 发现期健全性 + 宿主事实 | 探针 exit 0；`ctest -N` 总数、`_NOT_BUILT`=0、无重名、标签分布入档 |
| R1 (C1) | 全量构建入档（若 P0 探针即该构建则复用其证据）+ 发现期健全性 | EVIDENCE 构建节完整 |
| R2 (C2) | 认证运行：`python3 scripts/dev/run_fast_suite.py` 独占一次；运行前后 `pgrep` 证据；四个计数 + 名单 vs 实名核对 | FAST_SUITE 节完整；失败清单全文入 BASELINE.md |
| R3–R6 (C3) | 失败封闭处置（内循环：取簇 → 复现 → 归因 → 最小修复 → 定向复验 → commit → 回填） | 每条失败有处置状态 ∈ 词表 + 证据指针 |
| R7 (C4) | 定向复证全部处置用例（先 `ctest -N` 记匹配数）；预算允许且修复已落地 → 复证全量一次 | 每条定向绿 |
| R8 (C5) | `docs/development/master-residuals.md`「主干认证 2027-01」+ PR_BODY.md | gate 6 的 rg ≥ 1 命中 |
| Ph5 | `local-gate.sh --fast` exit 0 + 存在性断言 | 两输出摘要入 EVIDENCE |
| Ph6 | 3 只读子代理交叉复核（数字复核 / 对抗审查 / Standards） | REVIEW_LOG 三份，P0/P1 = 0 |
| Ph7 | 复核发现修复 + rebase + push + `gh pr create`（do not merge） | PR URL 报告 |

## 认证运行协议（C2）

1. 前置：本构建树无任何构建/ctest 在跑（`pgrep -a ctest; pgrep -a ninja` 双空）。
2. `QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py --json <build>/build-logs/fast-suite/cert-summary.json`（默认分块 200、`-j1 --timeout 600`、排除 `SLOW|LONG_RUN|tier=platform`）。
3. 超时包线：单次 ≤ 150 分钟；超时记 EVIDENCE 并重试一次（计入两次限额）。
4. 采信前核验（照 #3019）：meta 名单 vs 各 chunk 日志实名的逐条比对（总数一致、0 错位、0 缺失、0 泄漏）；never-ran = 0；label-leak = 0。
5. 运行期间不构建、不跑其它 ctest（独占）。

## 处置内循环（C3，R3–R6）

每轮：① 从失败清单取 1–3 条或一个簇 → ② `ctest -N -R <pattern>` 记匹配数后定向复现 → ③ 归因（diagnosing-bugs 五类：源码钉住漂移 / oracle 过期 / 产品缺陷 / 偶发 / 环境）→ ④ 最小修复（写范围内）→ ⑤ 定向复验 → ⑥ commit + EVIDENCE/认证记录草稿回填。
包线：每条 ≤ 30 分钟。簇优先级：单一根因覆盖 ≥ 5 条。出口：清单全处置 / rounds 用尽 / 包线用尽。

## 修复写范围（硬边界）

- 失败用例指向的测试源文件 + 直接夹具；`tests/CMakeLists.txt` 仅注册行与标签。
- 产品源文件仅限裁决为真实产品缺陷的条目所指向文件（PR_BODY 四栏：现象/根因/修改/证据）。
- 派生数据仅经生成器再生成。
- Read-only 硬红线：`.github/workflows/**`、`scripts/dev/run_fast_suite.py`、`scripts/local-gate.sh`、`cmake/**`、同批其它 track 主题文件（main_window.cpp 自动保存段、src/app/session/**、src/agent/mcp_http_*、main.cpp --mcp-http 段、task_center*、src/jobs/**、pi/**、src/gui/raster/**、resources/translations/**、vendor/**、非失败指向的 src/core、src/gui）。
