# ci: 工作流并发与路径过滤、队列报表、受管 env 预置与抖动监视

Track: `zcode/testenv-and-ci-queue-governance-202612` · baseline `origin/master@bade6ca01c`（2026-12-16）· **local evidence only** — 未触发、未等待、未引用任何在线 CI 运行作为通过/失败依据；全部 GitHub 访问为只读统计。

## P0 (out of scope)

（无）

## Summary

2026-12-16 的只读队列统计：近 7 天 500 条工作流运行**全部滞留 `queued`**（Platform CI 169 / Pi Runtime 167 / Python Runtime 164，0 completed / 0 cancelled / 0 in_progress——分页截断，实际更多）。机制三层叠加：账号级执行器实际约 1 并发；push 的 concurrency 组键含 `github.sha` 使每次 push 自成一组、永不取消永不取代；Runtime Package 无路径过滤、在只改 `src/**` 的 push 上也排队（单条 wall-clock 实测 p50 9.4h/15.6h）。主干最后一次完整通过停在 12-03。

本 PR 四个工作包：

1. **A — 并发与过滤**：三条工作流 push 分组从 per-SHA 收敛为 `<workflow>-<branch>`（组内至多 1 running + 1 pending，新 push 取代 pending 不腰斩 running；PR 仍按 PR 号分组并 `cancel-in-progress: true`）；两条 Runtime Package 工作流增加输入闭包 `paths:` 过滤（逐文件核对的工作流实际读取路径，宁宽勿漏；闭包清单与核对过程见 `docs/ci/queue-governance.md` §3 与 DECISIONS D-011）。这是对 #1490 决策的**有意反转**——单执行器供给曲线下"每个 commit 都有结论"不可达，覆盖率为新鲜度让位；恢复条件与风险写进运维手册 §2。
2. **B — 队列报表**：`scripts/ci/queue_report.py`（纯 stdlib + `gh api` 只读）输出 queued/cancelled/completed 计数、job 级排队时长下钻采样（run 级 `run_started_at` 在本账号实测恒等于 `created_at`，必须下钻）、wall-clock 运行时长分布、superseded 启发式。实测单次 27s ≤ 120s 预算。
3. **C — 受管 env 预置**：`scripts/ci/prepare_managed_env.{ps1,sh}` 幂等预置 `build-managed/`（python-runtime 3.12.16 + hash-locked geospatial wheelhouse、pi-sdk Pi 1.8.0/Node 24.22.3、pi-product），幂等靠 freshness-aware `--verify-stage`（比对当前 pin，非文件存在性）——二次运行秒级 `unchanged`、无网络无重写。不写用户级目录；供 04 解除 #730 钉值后与本机 ctest 直接消费。
4. **D — 抖动监视与标签审计**：`scripts/ci/flake_watch.ps1` 对固定家族做 N 轮串行 ctest（逐轮 wall time + 进程树峰值 RSS + 首失败原文留档；`ctest -N` 空选择拒绝运行防 vacuous pass）；`scripts/ci/audit_labels.py` 审计 `tier=platform` 四源一致性（注册处/ps1 驱动/sh 驱动/opt-in workflow 默认值），输出 missing/dangling/unexercised 缺口。

文档：`docs/ci/queue-governance.md`（壅塞机制、并发语义与反转取舍、过滤闭包、四个工具用法、饱和处置顺序）。

## Completion gate 逐条证据

（详细命令输出与退出码全部在 `.planning/testenv-and-ci-queue-governance-202612/EVIDENCE.md`）

| # | gate | 状态 | 证据摘要 |
| --- | --- | --- | --- |
| 1 | concurrency ≥3 命中 + cancel-in-progress ≥3 命中 + 两 Runtime workflow 含 paths: | ✅ | ci/pi-runtime/python-runtime 三文件；`rg` 命中行进 EVIDENCE |
| 2 | YAML 可解析 | ✅ | `yaml.safe_load` 全部 workflow → `ok` |
| 3 | queue_report --days 7 --json exit 0，含三键 | ✅ | exit 0（27s）；runs=500 queued=500 cancelled=0 completed=0 |
| 4 | env 预置两次 exit 0、第二次 unchanged | ✅ | 首跑 5min prepared 三 stage（780MB）；二跑 verified×3 + `unchanged` exit 0；sh 变体对照同结果 |
| 5 | flake_watch 两家族×10轮 | ✅ | **exit 0**；10轮×17用例全过；peakRSS 486.2–487.6MB 零增长；round 日志+summary json 在 build-logs/flake-watch/ |
| 6 | audit_labels --json exit 0 含 labeled/missing | ✅ | `labeled=5 missing=0`，dangling/unexercised 空；`--strict` exit 0 |
| 7 | 三份独立审查 P0/P1=0 | ✅ | REVIEW_LOG.md：grep 口径命中 0；A2 级 7 findings 全 fixed，S3 两条 P1 经权威 diff 证伪 |
| 8 | 不可判定词命中数 0 | ✅ | GOAL.md 逐字存档自检 |

## 关键决策（详见 DECISIONS.md）

- **D-010 push 分组反转**：`workflow+branch`（放弃 per-SHA）。代价明确：被取代的中间 commit 永远无流水线结论，二分定位成本上升；执行器扩容后可再评估。
- **D-011 路径过滤闭包**：按 prepare/test/CMake 项目实际读取路径逐文件核对；包含式过滤宁宽勿漏。
- **D-012 pi-product 参数分流**：`prepare_pi_product.py` 无 `--cache-dir`/`--offline`（不下载任何东西），预置脚本对它单独组参。
- **platform-tests-optin.yml 不动**：dispatch-only、无队列贡献；加 concurrency 对其手动并发语义反而有害（同人有意连发两配置时取消旧运行不是操作者意图）。

## 审查处置表（三独立只读审查，全表在 REVIEW_LOG.md）

| 级别 | ID | 发现 | 处置 |
| --- | --- | --- | --- |
| P1 | A2-1 | pi-runtime paths 漏列 `current-architecture-docs.test.mjs` 逐字断言的 3 个 docs 文件 → docs-only 改动静默跳过验证 | **fixed**：PR+push 两处闭包补三个精确路径 |
| P1 | A2-2 | prepare_managed_env.sh 逻辑 pwd 使符号链接 Root 逃逸，rm -rf 落靶外 | **fixed**：realpath/pwd -P 物理解析 + 先验后建；实测拒绝 |
| P1 | A2-3 | prepare_managed_env.ps1 同类 junction/symlink 逃逸 | **fixed**：reparse point 探测拒绝；实测 exit 2 且正常路径幂等不变 |
| P1 | S3-1/2 | 疑似 tests/CMakeLists 违规块与 node --test 行 | **refuted**：权威 `git diff origin/master...HEAD` 不含这些文件——上游 commit 经 rebase 带入，子代理误对照陈旧检出 |
| P2 | A2-4 | audit_labels 驱动正则静默失配 → --strict 假绿 | **fixed**：驱动存在但零命中即硬错误 |
| P3 | A2-5/6/7 | mkdir 顺序 / flake_watch 退出码 / docs 表题 | **fixed** |
| P3 | S3-3/4 | RSS 机制偏重 / 证据节待补 | justified（spec 交付物）/ fixed |

复核过程本身的方法论记录：两只子代理无 shell 权限，gh 类复核项由主代理亲验补位（队列 page1 仍 100/100 queued；开放 PR #2537 零重叠）；基线审计 0 discrepancies。

## Test plan

- [x] `python3 scripts/ci/queue_report.py --days 7 --json` → exit 0
- [x] `pwsh scripts/ci/prepare_managed_env.ps1 -Root build-managed` ×2 → 均 exit 0、第二次 `unchanged`
- [x] `bash scripts/ci/prepare_managed_env.sh --root build-managed` → `unchanged` exit 0
- [x] `python3 scripts/ci/audit_labels.py --json` → exit 0 `labeled=5 missing=0`
- [x] `python3 -c "import glob,yaml; ..."` → `ok`
- [x] `pwsh scripts/ci/flake_watch.ps1 -Family 'test_workflow_crash_recovery_r4|Classification Task Center' -Rounds 10` → **exit 0**（10×17 全过，RSS 零增长）
- [x] `rg -n 'concurrency:' .github/workflows` ≥ 3、`rg -n 'cancel-in-progress' .github/workflows` ≥ 3、两 Runtime workflow 含 `paths:`

Generated with [Devin](https://devin.ai)
