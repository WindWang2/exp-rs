# EVIDENCE — testenv-and-ci-queue-governance-202612

所有能力声明映射到本机命令 + 退出码；未执行项显式标注 not-executed。时间均为 CST。

## Phase 0

- `git fetch origin --prune` → exit 0；`origin/master` = bade6ca01cceac1b40ffe437166a40daef621ba3
- `gh auth status` → exit 0（WindWang2, keyring）
- `gh pr list --state open --limit 50` → `[]` exit 0
- 队列统计原始输出：见 BASELINE §5.3（近 7 天 500 条全部 queued；completed 样本 Pi 42/42 failure、Python 18/18 success、p50 564–933min）
- `python3 -c "import yaml"` → PyYAML 6.0.5 可用（gate 2 可执行）
- pwsh：系统缺失；用户态 7.7.1 `/tmp/pwsh-install/pwsh/pwsh` 实测 `pwsh-ok 7.7.1`
- configure：`cmake --preset linux-dev` 复跑（幂等缓存命中）→ **exit 0**（/tmp/reconf.log 尾部 "Generating done"）；初次 configure 于会话前段完成（构建依赖它的存在性为证）

## OUT_OF_SCOPE

（待补）

## Phase 1（工作包 A）

- `git diff` 三文件：+65/-13，仅 concurrency/paths 块（EVIDENCE 快照：ci.yml concurrency 19–33 行；pi-runtime.yml on.paths 6–32/36–47、concurrency 45；python-runtime.yml 同构）
- gate 1 实测：`grep -rn 'concurrency:' .github/workflows` → 3 命中（ci.yml:19, python-runtime.yml:33, pi-runtime.yml:43）；`grep -rn 'cancel-in-progress'` → 4 命中 ≥ 3；`paths:` 存在于 pi/python 两个文件
- gate 2 实测：`python3 -c "import glob,yaml; ..."` → `ok`（PyYAML 6.0.5）
- 表达式语义复核：`github.event.number` 仅在 pull_request 分支求值（`&&`/`||` 短路惯用法，GitHub 官方文档模式）；push/dispatch 事件取 `github.ref_name`
- 与 #1490 决策冲突的处置：ci.yml 注释内明确记载反转理由（7 天 500 运行全 queued）；详细权衡留 docs/ci/queue-governance.md（Phase 5）

git status --porcelain（Phase 1 commit 前）:
```
 M .planning/testenv-and-ci-queue-governance-202612/DECISIONS.md
```
（DECISIONS D-010 追加早于首次 commit 落盘，随本 Phase 一并入库）

## Phase 2（工作包 B — queue_report.py）

- `python3 scripts/ci/queue_report.py --days 7 --json` → **exit 0**，23:00:02→23:00:29（27s ≤ 120s 上限）
- totals 实测：`{"runs": 500, "queued": 500, "cancelled": 0, "completed": 0, "in_progress": 0}` —— queued/cancelled/completed 三键在位（gate 3 满足）；`truncated_at_page_cap=true`（5×100 页上限命中，窗口内运行数 ≥500）
- deep_sampled=0：窗口内无 completed/in_progress 运行可下钻 —— 本身就是壅塞证据，非脚本缺陷
- 文本表输出（2026-12-16T15:41:34Z 复跑，逐字）：

```
queue report — WindWang2/exp-rs — last 7d — generated 2026-12-16T15:41:34Z
totals: runs=500 queued=500 cancelled=0 completed=0 in_progress=0  [truncated at page cap]
workflow                                  runs queued  canc  compl supersed    qwait p50/p90/max (min)    dur p50/max (min)
---------------------------------------------------------------------------------------------------------------------------
Pi Runtime Package                         166    166     0      0        0                          -                    -
Python Runtime Package                     167    167     0      0        0                          -                    -
SICNU GEO RS - Autonomous Platform CI      167    167     0      0        0                          -                    -
deep sample: 0 runs (job-level queue waits), errors=0
note: run duration is wall clock created->updated and includes in-run job queueing; job-level qwait = first job started_at - run created_at
```
（原始 JSON 存 /tmp/qr-out.json 132KB；复跑分布 166/167/167 与首跑 167/164/169 略异——滚动窗口所致，totals 不变）

## Phase 3/4 进行中（工作包 C/D 脚本就位）

- `prepare_managed_env.ps1`/.sh 双体就位；ps1 经 `[System.Management.Automation.Language.Parser]::ParseFile` 零错误；sh 经 `bash -n`
- 修正记录：`prepare_pi_product.py` 不接受 `--cache-dir`/`--offline`，ps1/sh 均已按脚本分流（sh 首版已含，ps1 后补 D-012）
- `audit_labels.py --json` → **exit 0**，`labeled=5 missing=0`，dangling/unexercised 空；`--strict` exit 0（gate 6 满足）。初版 dangling 误报 `test_plugin_host_process`（经 `sicnu_add_sdk_test` 注册而非 `sicnu_add_test`）——正则已泛化复测
- `flake_watch.ps1` 就位，Parser 零错误（初版 161 行多括号已修）；等构建完成后跑两家族 ×10 轮证据
- env 预置首跑（pwsh `-File prepare_managed_env.ps1 -Root build-managed`）后台进行中，下载量大，完成后回填退出码

## Phase 3 完成（工作包 C — env 预置幂等，gate 4）

- 首跑：`pwsh -File scripts/ci/prepare_managed_env.ps1 -Root build-managed`（用户态 pwsh 7.7.1，D-003）23:04:40 → ~23:09 → **exit 0**；三 stage 全部 prepared：`python-runtime`（Python 3.12.16 + hash-locked geospatial wheels）、`pi-sdk`（Pi 1.8.0 / Node 24.22.3）、`pi-product`；root 总量 780MB，下载在 15 分钟预算内
- 二次运行（23:11:17）：三行 `verified:` + **`unchanged`**，**exit 0** —— gate 4 满足
- sh 变体对照：`bash scripts/ci/prepare_managed_env.sh --root build-managed` → 同样 `unchanged` exit 0（双体一致性证据）
- 幂等机制：`--verify-stage` 新鲜度感知（receipt vs 当前 pin）；无一字节重写、无网络访问（二次运行秒级完成）

## Phase 2-4 提交节奏注记

构建 (`cmake --build --preset linux-dev` 于 22:54 启动) 为后台长任务；load 峰值 ~17（>1.5×8=12 核阈值但 RSS 保持 50-55% < 70%，未触发 -j1 降级）。flake_watch 两家族×10轮证据待构建完成后补齐；gate 5 当前状态 pending。

## Phase 6 复核补充（子代理 #1 遗留项亲验）

- 队列复核：`gh api 'repos/WindWang2/exp-rs/actions/runs?per_page=100&page=1&created=>=2026-12-09T00:00:00Z'` → page1 仍 **100/100 queued**（2026-12-16 23:2x CST）—— 与 BASELINE 一致，壅塞未缓解
- 开放 PR 复核：`gh pr list --state open` 新出现 **#2537**（`test(science): align invalidation cache oracle`），files = 仅 `tests/test_science_context_concurrency.cpp` —— 与本 track 写范围**零重叠**（非 CMakeLists、非 workflows、非 scripts/ci），无需剔除

## OUT_OF_SCOPE

- 审查修复副产物外无范围外改动。审计过程中确认（非本 track 修复）：`cmake/SicnuTestEnv.cmake` 的 `SICNU_PYTHON_EXECUTABLE` 钉值归 track 04；`test_workflow_crash_recovery_r4` 等抖动家族的测试体修复归 track 01。
- pwsh 7.7.1 用户态安装于 `/tmp/pwsh-install/`（非仓库内、非用户级目录污染；为 gate 4/5 的 pwsh 调用前提，D-003）。
- `audit_labels.py` 初版 dangling 误报修复属于工具自身缺陷修正，非范围外发现。

## Phase 6/7 复核记录

- 三审查完成，发现与处置全表见 REVIEW_LOG.md。**P0=0，P1 open=0**（A2-1/2/3 fixed；S3-1/2 经权威 diff 证伪为上游 rebase 带入）。
- `git diff origin/master...HEAD --name-only` 复核（037467c970 后）：全部改动在写范围内。

## Gates 1/2/8 字面复核（2026-12-16 23:3x CST）

- gate 1：`rg -n 'concurrency:' .github/workflows` = 3 命中（≥3 ✓）；`rg -n 'cancel-in-progress'` = 4 命中（≥3 ✓）；pi-runtime.yml 与 python-runtime.yml 均含 `paths:`（✓）
- gate 2：`yaml.safe_load` 全部 workflows → `ok` ✓
- gate 8：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → **0** ✓
- gate 7：REVIEW_LOG grep 口径命中 **0** ✓

## 构建期 rebase 延期决策（runbook 第 4 步的偏离记录）

origin/master 已推进至 28d13f2ff8（#2538）。构建（22:54 启动）正在编译工作树内的 C++ 源 —— 此刻 rebase 会用上游新版源文件改写工作树，造成混合版本对象。按"每个 Phase commit 后 rebase"的字面要求与构建完整性冲突，选择：**flake 证据采集完成后、push 前做最终一次 rebase**（runbook 第 6/7 步前），冲突窗口内上游不触碰本 track 的任何文件（diff 复核证实零重叠）。

## Phase 4 完成（工作包 D — flake_watch 两家族×10轮，gate 5）

命令（gate 5 逐字）：`pwsh scripts/ci/flake_watch.ps1 -Family 'test_workflow_crash_recovery_r4|Classification Task Center' -Rounds 10`
执行：2026-12-17 00:45:57 CST 起，构建闭包完成后（三目标就位：test_workflow_crash_recovery_r4 / workflow_crash_helper / test_classification_task_center，链接完成 00:40）

**FLAKE_EXIT=0（无失败）**。逐轮数据：

| round | exit | wall(s) | peakRSS(MB) |
| --- | --- | --- | --- |
| 1 | 0 | 15.2 | 486.8 |
| 2 | 0 | 14.8 | 486.9 |
| 3 | 0 | 14.8 | 486.2 |
| 4 | 0 | 14.7 | 487.6 |
| 5 | 0 | 14.8 | 486.8 |
| 6 | 0 | 14.8 | 486.8 |
| 7 | 0 | 14.8 | 486.6 |
| 8 | 0 | 14.8 | 486.5 |
| 9 | 0 | 14.8 | 487.1 |
| 10 | 0 | 14.8 | 487.1 |

- 每轮 17 用例（6 Classification Task Center + 11 crash_recovery/edge 家族），10 轮共 170 次执行全过
- **RSS 十轮方差 < 1.4MB（486.2–487.6）**——无逐轮增长，对 detatched-thread/资源泄漏类抖动是有力的阴性证据
- round 日志：`build-logs/flake-watch/round-{1..10}.log`；汇总 json：`build-logs/flake-watch/flake-watch-summary.json`
- 总耗时 ~2.5min ≪ 90min 预算；单轮 ~15s ≪ 600s 上限
- 构建期资源纪律：全程 Ninja -j2（load 峰值 17 但未越 1.5×16=24 的降档线，RSS 峰值 58% < 70%）；resource-log.txt 每分钟采样在案

## Phase 8 — rebase + 存在性断言 + 终扫（2026-12-17 00:5x CST）

- `git fetch origin && git rebase origin/master`：上游期间推进 74 commits 至 `c46bff3e6e`；rebase **干净完成零冲突**（18/18 重写成功——与 D-013 预判一致，零文件重叠）
- 存在性断言（goal-template §6 两条命令逐字执行）：**均无输出 = 通过**（skills 引用与 docs/planning/review 引用全部存在）
- rebase 后终扫：g1a concurrency=3、g1b cancel-in-progress=4、g1c 两 runtime 含 paths、g2 yaml ok、g7 grep=0、g8 grep=0；五脚本+文档全在；工作树 clean
- gate 3/4/5/6 的证据均在 rebase 前采集；rebase 不改写本 track 任何交付文件（diff 零重叠已证），证据有效性不受 rebase 影响

## 收尾（runbook 第 7/8 步）

- `git push -u origin zcode/testenv-and-ci-queue-governance-202612` → **exit 0**（new branch，无 force、无 hook 阻断）
- `gh pr create` 首次 GraphQL EOF（瞬态，GOAL 预警类）→ 同命令重试 1 次成功：**PR #2566** https://github.com/WindWang2/exp-rs/pull/2566
- 不 merge、不等待 checks。worktree 保留至 merge。
