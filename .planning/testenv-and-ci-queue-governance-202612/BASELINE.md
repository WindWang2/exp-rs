# BASELINE — testenv-and-ci-queue-governance-202612

Captured 2026-12-16 (CST) in worktree `../exp-rs-testenv-and-ci-queue-governance-202612`.

## 0. 与 GOAL 预置基线的偏差（Phase 0 实测修正）

| GOAL 预置 | Phase 0 实测 | 影响 |
| --- | --- | --- |
| `origin/master` = `239ce0303` | `origin/master` = **bade6ca01cceac1b40ffe437166a40daef621ba3**（12 个新 commit，见 §1） | 以实测为准 |
| "工作流文件里没有 `concurrency`、`paths` 过滤" | **三条工作流已有 `concurrency`**，但 push 分组按 `github.sha` —— 每次 push 自成一组，既不取消也不取代，与队列堆积现象一致；`paths` 过滤确实没有 | 工作包 A 从"新增"变为"修正分组 + 新增 paths" |
| `build.cmd`/`configure_*.cmd` 不可信（D-028） | 同 GOAL，未使用 | — |
| 开发 preset `build-dev` | 不存在；CMakePresets v6 实际提供 `linux-dev`（Ninja/Debug/-g1/ENABLE_TESTS=ON，`dev-default` 继承之） | 按 goal-template 现行口径用 `linux-dev`，记 DECISIONS |

## 1. `git log --oneline 239ce0303..origin/master`（12 commits）

```
bade6ca01c Merge pull request #2517 from WindWang2/devin/1797431543-db-domain-consequence
a2b953ec2a fix(verification): explain dB domain consequences
370ddac562 Merge pull request #2516 from WindWang2/devin/1797431386-relational-operand-types
8ea0070e33 fix(verification): reject wrong-typed relational references
c1e6defc28 Merge pull request #2515 from WindWang2/devin/1797431309-v1-params-type
34903cd7c8 fix(workflow): reject wrong-typed V1 params
4fd4911a7c Merge pull request #2514 from WindWang2/devin/1797431195-ir2-input-reference
7604c42daf fix(workflow): protect aliased IR2 input parameters
d06e1f0394 Merge pull request #2513 from WindWang2/devin/1797430953-repair-adapter-id
849c316a71 fix(workflow): generate safe repair adapter ids
1d90278137 Merge pull request #2512 from WindWang2/devin/1797430758-workflow-progress-clamp
6e06eb2465 fix(workflow): clamp restored run progress
```

## 2. gh 登录态

`gh auth status` → `Logged in to github.com account WindWang2 (keyring)`，token scopes 含 `repo`/`workflow`。gh 2.107.0。一次成功，未用重试/降级路径。

## 3. 开放 PR 文件级比对

`gh pr list --state open --limit 50 --json number,title,headRefName,files` → **`[]`（0 个开放 PR）**。无重叠剔除；无 PR 覆盖本 Mission。

## 4. review/ 阅读结果

- `review/PROMPT_DEFECTS.md` D-020：CLAUDE.md Quick Commands 指向不存在的 build 路径/make（已漂移）；D-028：根目录 `build.cmd`/`configure_*.cmd` 硬编码已消亡 track 路径 —— 本 track 不用它们，用 preset。
- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`：**当前 master 不存在**（`fd swarm-ui-agent` 全仓 0 命中；`fd FINAL_REPORT` 仅命中其他 track 的 .planning 存档）→ 记 not-found，不阻塞。
- `docs/agents/goal-template.md`：现行模板；构建口径 `linux-dev`/`win-dev` preset；存在性断言两条命令在"存在性断言"节（Phase 8 执行）。
- `.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`：R1 根因 #3656 Task Center 取消用例未排水导致堆损坏；修复 `waitUntilIdleForTests()`；`test_workflow_crash_recovery_r4` repeat20 全绿需先建 `workflow_crash_helper`；`ctest -L tier=platform` 当时 5/5。

## 5. 工作流盘点（`.github/workflows`，4 文件）

### 5.1 触发 / concurrency / timeout / 依赖矩阵

| 文件 | name | on | concurrency.group | cancel-in-progress | jobs(timeout,needs) |
| --- | --- | --- | --- | --- | --- |
| ci.yml | SICNU GEO RS - Autonomous Platform CI | push: master/main/agent/**; PR: master/main; dispatch | `${{ github.workflow }}-${{ push? github.sha : github.ref }}` | `github.event_name == 'pull_request'` | scripts-dev-oracles(10,-) · tier1-fast-required(360,-) · tier2-full-integration(360,-) · tier3-windows-deps(300,-) · tier3-platform-windows(360,deps) · windows-test-tier(360,deps;dispatch-only) · tier3-platform-macos(360,-) · appimage-package(360,-) |
| pi-runtime.yml | Pi Runtime Package | PR/push: master/main; dispatch | `pi-runtime-${{ push? sha : ref }}` | PR | package(120,-) windows-latest 单 job |
| python-runtime.yml | Python Runtime Package | PR/push: master/main; dispatch | `python-runtime-${{ push? sha : ref }}` | PR | package(20,-) matrix ubuntu/windows/macos |
| platform-tests-optin.yml | Platform Tests (opt-in) | workflow_dispatch only | 无 | — | macos-test-tier(360,-) |

**关键诊断**：push 事件分组键含 `github.sha` —— 每次 push 生成唯一组，组内永远只有一条运行，GitHub concurrency 的"取消 pending/取消 in-progress"机制对主干完全失效。这解释了 12-16 五次主干 push × 3 工作流全部并存排队的现象。PR 事件的 `ref` 分组 + `cancel-in-progress: true` 语义本身正确。

ENABLE_TESTS：ci.yml 各 tier 在 configure 步骤显式开启（tier1 Release / tier2 Debug+sanitizers / tier3 平台编译）；无 workflow 级 `env.ENABLE_TESTS`。

### 5.2 Runtime Package 输入闭包（Phase 0 逐文件核对）

**python-runtime.yml** 实际读取：`tests/test_python_runtime_packaging.py`、`vendor/python/runtime.lock.json`（cache key hashFiles）、`data/python/geospatial-v1/requirements.lock`（同）、`scripts/prepare_python_runtime.py`、`tools/ci/python_runtime/**`（cmake -S 项目）、workflow 文件自身。

**pi-runtime.yml** 实际读取：`tests/test_pi_runtime_packaging.py`、`tests/test_pi_product_packaging.py`、`tests/test_windows_application_archive.py`、`vendor/node/*.json`、`vendor/pi/*.json`、`vendor/pi/patches/*`、`scripts/prepare_pi_runtime.py`、`scripts/prepare_pi_product.py`、`tools/ci/pi_runtime/**`（cmake 项目 + relocated_smoke.py）、`pi/product-runtime/**`（node --test 用例与 main.mjs）、workflow 文件自身。间接闭包（prepare 脚本内部读取）在 Phase 1 复核后定稿，记入 DECISIONS.md。

### 5.3 队列与运行时长分布（只读统计，`gh api`）

**近 7 天（created >= 2026-12-09，5×100 页截断）**：共 500 条运行取满分页上限，**全部 status=queued** —— Platform CI 169 / Pi Runtime 167 / Python Runtime 164，0 completed / 0 cancelled / 0 in_progress。运行级队列处于完全壅塞状态。

**最近 60 条 completed（不分时间窗）**：
| 工作流 | n | 结论分布 | 最新一次 created | 运行时长(run_started→updated) p50/max |
| --- | --- | --- | --- | --- |
| Pi Runtime Package | 42 | failure 42/42 | 2026-12-15T17:48 | 564.2m / 1213.9m |
| Python Runtime Package | 18 | success 18/18 | 2026-12-15T17:37 | 933.1m / 1690.1m |

注：所有样本 `run_started_at == created_at`（运行级即刻入队，实际等待发生在 job 级），故 run 级"排队时长"不可从此口径计算 —— queue_report.py 需下钻 job 级 started_at（设计见 DECISIONS D-002）。120 分钟 timeout 的 job 实测 564–1690 分钟 wall-clock，印证执行器串行化饥饿。

**cancelled**：最近 100 条 cancelled 运行的最新一条为 2026-12-12T17:45（7 天窗外沿）。

## 6. 测试标签盘点

- 注册机制：`sicnu_discover_tests`（tests/CMakeLists.txt:103）包 catch_discover_tests，未传 LABELS 时注入 `${SICNU_DEFAULT_TEST_LABEL}` = `FAST`（:204）；成本层词汇 FAST/SLOW/LONG_RUN（TIMEOUT 缺省 300，#2355 吊死止损）。
- `tier=platform` 是**附加选择 lane**（#1682）：`sicnu_add_platform_tier_alias`（:22305 附近）对 5 个二进制注册 `platform_tier_<name>` 单条 add_test 别名，LABELS `"FAST;tier=platform"`：`test_platform_portability`、`test_portability_source_contract`、`test_plugin_host_process`、`test_workflow_run_lock_r4`、`test_agent_ops_ui_smoke`。
- 全文件 `LABELS` 命中 76 行（多为 SLOW，少数 LONG_RUN/FAST/tier=platform）。
- 本机 ctest 侧核实：`ctest -N -L tier=platform` 需构建树，worktree 构建配置进行中；审计脚本以 CMakeLists 解析 + 构建树 ctest -N 双口径实现（DECISIONS）。
- `windows-test-tier`/`macos-test-tier` 经 `scripts/ci/run_test_tier.ps1` 构建 tier=platform 目标子集后 `ctest -L tier=platform`；platform-tests-optin.yml 的 targets 输入默认值与 5 个别名一致。

## 7. 既有 CI 脚本盘点（scripts/ci/）

`run_test_tier.ps1`(66 行) / `run_test_tier.sh`(52) / `diagnose_flake.ps1`(105) —— 无 queue_report/flake_watch/prepare_managed_env/audit_labels 同名文件。diagnose_flake.ps1 是静态诊断（形状分类），flake_watch 是动态重复监视，职责不同。

## 8. 构建环境本机事实

- cmake/ctest/ninja/gcc 在 PATH；`pwsh` 系统缺失 → 用户态 PowerShell 7.7.1 已落 `/tmp/pwsh-install/pwsh/pwsh`（`pwsh-ok 7.7.1` 实测），供 gate 4/5 使用，记 DECISIONS D-003。
- 主仓 `.build/linux-dev` 与 `.build/dev-default` 存在（Ninja）；ccache 在位（历史命中 11.89%，跨 worktree 预处理命中为主）。
- OpenCV 系统包：`/usr/lib/cmake/opencv5`（主仓 CMakeCache 实测值）。
- 运行机：Linux 6.18.67-1-cachyos-lts，16 核 / 62 GB（AGENTS.md 记载）；build 资源硬约束 -j2/ctest -j1。
