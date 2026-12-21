# CI 队列治理与测试环境运维手册

> GOAL-06（track `zcode/testenv-and-ci-queue-governance-202612`）。本文回答四个问题：
> 队列为什么壅塞、现在的工作流并发语义是什么、四个 `scripts/ci/` 工具怎么用、
> 队列再次饱和时按什么顺序处置。全部结论只依赖本机证据与对既有运行的只读统计——
> 不触发任何 workflow。

## 1. 背景：2026-12-16 的队列壅塞

只读统计（`scripts/ci/queue_report.py --days 7`，方法见 §4）：

| 指标 | 实测 |
| --- | --- |
| 近 7 天创建的运行 | ≥500（5×100 分页上限命中） |
| 其中仍 `queued` | **500（100%）** |
| completed / cancelled / in_progress | 0 / 0 / 0 |
| 最近一次 completed 的运行时长（wall clock） | Pi Runtime p50 564min、Python Runtime p50 933min |

机制拆解（三层叠加）：

1. **执行器实际约 1 个并发**（账号级，2026-12-13 本机观测）。每 1 个主干 push 当时产生
   3 条工作流运行，每个 `devin/*` PR 再各产生 3 条。
2. **push 的 concurrency 组键含 `github.sha`**（#1490 为对抗"新 push 取消旧 pending"
   而设）——每次 push 自成一组，组内永远只有一条运行，任何运行既不被取消也不被取代，
   队列无界增长。
3. **Runtime Package 无路径过滤**——只改 `src/**` 的 push 也让两条打包工作流排队，
   单条 wall-clock 实测可达 9–28 小时（含 job 级排队），进一步稀释执行器。

## 2. 并发语义（本 track 之后）

三条工作流统一形态：

```yaml
concurrency:
  group: <workflow-file>-${{ github.event_name == 'pull_request' && format('pr-{0}', github.event.number) || github.ref_name }}
  cancel-in-progress: ${{ github.event_name == 'pull_request' }}
```

| 事件 | 组键 | cancel-in-progress | 效果 |
| --- | --- | --- | --- |
| pull_request | `<file>-pr-<N>` | true | 同 PR 新 commit 立即取消旧运行（PR 只需最新态结论） |
| push（master/main/agent/**） | `<file>-<branch>` | false | 组内至多 1 running + 1 pending；新 push 取代仍 pending 的旧运行，进行中的运行不被腰斩 |
| workflow_dispatch | `<file>-<branch>` | false | 与 push 同组，人工触发参与同一取代关系 |

### 与 #1490 的决策反转（必须理解的取舍）

#1490（2026-10）当时的问题：组键 `workflow+ref` 下，新 push 取消旧 pending —— 在单执行器
下几乎每个 push 都在开始前被下一个 push 取代，主干 25 条运行 15 cancelled、0 success。
当时的对策（per-SHA 组键）让**每个**合入的 commit 都得到完整运行——这在执行器充裕时正确，
在单执行器 + 每天约 80 个 PR 的吞吐下等于队列死刑：每条运行排队数小时且永不减少。

本 track 反转回按分支分组，理由是供给曲线不可逆时，**覆盖率必须让位于新鲜度**：
主干流需要的是"最新 master 是绿的"，而不是"每个中间 commit 都有结论"。代价明确：
被取代的中间 commit 永远没有流水线结论——如果它们单独引入破坏，破坏会被后续
commit 的运行一起检出，但二分定位成本更高。这是单执行器约束下的故意选择；
若未来执行器扩容，可重新评估恢复 per-SHA（恢复 = 还原本文件的 concurrency 段）。

`cancel-in-progress: false`（push）意味着进行中的旧运行会跑完才让位——在运行长达
数小时时"最新"会滞后，但换来的是**每条启动的运行都能产出完整结论**，避免饥饿死循环
（旧运行反复被腰斩 → 永远没有任何结论，比 12-16 更糟）。

## 3. Runtime Package 路径过滤

两条打包工作流只在输入闭包变化时触发（push 与 pull_request 同集）。闭包按 workflow
正文 + prepare/test 脚本实际读取路径逐条核对（证据：track BASELINE §5.2 与 DECISIONS D-011）。

**pi-runtime.yml**：`pi/**`、`vendor/pi/**`、`vendor/node/**`、`cmake/PiRuntime.cmake`、
`tools/ci/pi_runtime/**`、`scripts/prepare_pi_runtime.py`、`scripts/prepare_pi_product.py`、
`scripts/archive_windows_application.py`、`tests/test_pi_runtime_packaging.py`、
`tests/test_pi_product_packaging.py`、`tests/test_windows_application_archive.py`、
`docs/agent/pi-adapter.md`、`docs/development/pi-product-agent/README.md`、
`docs/adr/0122-pi-spatial-intelligence-layer.md`（后三者被
`pi/product-runtime/test/current-architecture-docs.test.mjs` 逐字断言——
docs-only 改动若漏列会让该契约静默缺席，对抗审查 P1-1 实证）、
`.github/workflows/pi-runtime.yml`

**python-runtime.yml**：`vendor/python/**`、`data/python/**`、`cmake/PythonRuntime.cmake`、
`tools/ci/python_runtime/**`、`scripts/prepare_python_runtime.py`、
`tests/test_python_runtime_packaging.py`、`.github/workflows/python-runtime.yml`

设计原则**宁宽勿漏**：过滤是包含式的，漏列真实输入会让打包验证静默缺席（比多跑
一次更糟——多跑最多费执行器，漏跑费的是发布正确性）。新增输入路径时的纪律：
**改 prepare/packaging 脚本引入新文件依赖的人，必须同步把该路径加进对应过滤清单**。
`ci.yml`（Autonomous Platform CI）不加过滤——它是平台门禁，任何变化都可能影响它。

## 4. `queue_report.py` —— 队列报表（只读）

```bash
python3 scripts/ci/queue_report.py --days 7          # 文本表
python3 scripts/ci/queue_report.py --days 7 --json   # 机器可读（gate 3）
python3 scripts/ci/queue_report.py --deep 40         # job 级下钻采样 40 条（默认 25）
```

输出字段（GOAL Autonomy default 1）：工作流 · 分支 · 排队时长 · 运行时长 · 结论 · 是否被取代。

口径要点：

- **run 级** `run_started_at` 在本账号实测恒等于 `created_at`——等待发生在 job 级，
  所以"排队时长"必须下钻 `runs/{id}/jobs` 取首个 job 的 `started_at − created_at`。
  为控制 API 用量，下钻只对最近 `--deep N` 条非 queued 运行采样（默认 25，`--deep 0` 关闭）。
- **run duration** 是 `created→updated` 的 wall clock，**包含**运行内 job 排队——
  12 月实测 564–1690min 的运行并不等于代码真的跑了那么久。
- **superseded（被取代）** 是启发式：cancelled 且同 (workflow, branch, event) 存在更新的
  运行。GitHub 不暴露"谁取消了运行"，该列只作趋势参考。
- 网络纪律：全部 `gh api` GET；runs 列表至多 5 页 ×100；瞬态 EOF/5xx 重试 2 次；
  从不触发、取消或修改任何运行。单次运行实测 27s（预算 120s）。

## 5. `prepare_managed_env.{ps1,sh}` —— 受管 env 预置

```powershell
pwsh scripts/ci/prepare_managed_env.ps1 -Root build-managed   # Windows/Linux pwsh 通用
```
```bash
scripts/ci/prepare_managed_env.sh --root build-managed        # POSIX
```

产物（全部在 worktree 内，**不写用户级目录**）：

```
build-managed/
  python-runtime/   # Python 3.12.16 + hash-locked geospatial wheelhouse
  pi-sdk/           # Pi 1.8.0 / Node 24.22.3 SDK 闭包
  pi-product/       # Pi product wrapper（绑定 pi-sdk receipt）
  cache/            # 跨次复用的下载缓存
  managed-env.json  # 预置戳
```

幂等契约：每个 stage 用自己的 `--verify-stage` 复核——该验证比对的是**当前 pin**
（python pin/requirements、pi/node 版本与 recipe 哈希、product 源配方），不是单纯的
文件存在性。全部通过时打印 `unchanged` 并以 0 退出，无网络、无重写；否则只重建
过期/缺失的 stage。track 04 解除 `SICNU_PYTHON_EXECUTABLE` 钉值后可直接消费
`<Root>/python-runtime`；本机 ctest 经 `SICNU_PYTHON_RUNTIME_STAGE` /
`SICNU_PI_RUNTIME_STAGE` / `SICNU_PI_PRODUCT_STAGE` 指向对应目录。

## 6. `flake_watch.ps1` —— 抖动家族重复监视

```powershell
pwsh scripts/ci/flake_watch.ps1 -Family 'test_workflow_crash_recovery_r4|Classification Task Center' -Rounds 10 -Out build-logs/flake-watch
```

与 `diagnose_flake.ps1`（静态形状分类）互补：本工具真跑。每轮一次独立 ctest
（串行 `-j1`、`--output-on-failure`、单轮超时默认 600s、总预算 5400s），每 2s 采样
ctest 进程树的峰值 RSS；首轮失败即停并保留**首失败原文**
（`<Out>/first-failure-round<k>.log`）。退出码：0 = 全轮通过；2 = 观测到失败轮；
3 = 用法/构建错误。

纪律：

- 运行前目标二进制必须已构建；`test_workflow_crash_recovery_r4` 还需要
  `workflow_crash_helper`，缺它会出现 execve 假阳性（foundation track 实证）。
- 脚本会先做 `ctest -N -R` 空选择检查——正则选不到任何测试时拒绝运行（exit 3），
  防止"选了个寂寞全绿"的 vacuous pass。
- 不与编译并行（GOAL Build resources）；计划性使用时挂在大构建之后。
- 结果判读：失败原文按 `.agents/skills/diagnosing-bugs` 的归因格式记录轮次、
  RSS 曲线与断言原文；修测试归 01 track，本工具只观测。

历史抖动家族（diagnose_flake.ps1 编目）：`test_workflow_crash_recovery_r4`（A 形状
线程/静态析构）、`Classification Task Center` 取消（#3656 排水）、JobEngine 退出、
plugin-host 崩溃恢复（B 形状 4002/4100 竞态）。

## 7. `audit_labels.py` —— tier=platform 标签审计

```bash
python3 scripts/ci/audit_labels.py --json   # labeled=<n> missing=<m>；--strict 时缺口非零 exit 2
```

`tier=platform` lane 的有效性取决于四个独立来源一致：注册处
（`tests/CMakeLists.txt` 的 `sicnu_add_platform_tier_alias`）、`run_test_tier.ps1`
默认目标、`run_test_tier.sh` 默认目标、`platform-tests-optin.yml` 输入默认值。
审计输出三类缺口：`missing`（驱动要求但无标签——lane 选不到）、`dangling`
（有别名但二进制未定义——构建不出）、`unexercised`（有标签但无驱动使用——死重）。
缺口只报告不自动修；补标签只允许改 `tests/CMakeLists.txt` 的 LABELS 行
（本 track 的写范围约束，后续 track 同）。

## 8. 超时与 job 依赖核对表（三条工作流全部 job，2026-12-16）

| job | timeout-minutes | needs | 触发 |
| --- | --- | --- | --- |
| scripts-dev-oracles | 10 | — | 全部 |
| tier1-fast-required | 360 | — | 全部 |
| tier2-full-integration | 360 | — | 全部 |
| tier3-windows-deps | 300 | — | 全部 |
| tier3-platform-windows | 360 | tier3-windows-deps | 全部 |
| windows-test-tier | 360 | tier3-windows-deps | 仅 dispatch |
| tier3-platform-macos | 360 | — | 全部 |
| appimage-package | 360 | — | 全部 |
| package (pi-runtime.yml) | 120 | — | 全部（过滤后） |
| package (python-runtime.yml) | 20 | — | 全部（过滤后） |

核对结论：所有 job 均显式超时；唯一依赖边是 windows 两 job ← deps（正确——产物复用）；
无缺失超时、无环、无冗余依赖。360 = GitHub 托管硬上限（ci.yml 内注释），在单执行器
账号下这些上限同时是执行器占用的上限——这是 §2 取舍成立的结构性原因。

新增作业（pi-acceptance-host-agnostic-202612，2026-12-20）：`platform-tests-optin.yml`
追加 `pi-p5-release-probe`（windows-latest，timeout 360，无 needs，仅 `workflow_dispatch`）。
它不在任何 push/PR/schedule 路径上——不触发即零 runner 花费；被 dispatch 时在 job 内
自备依赖（vcpkg manifest 安装 + 内容键 cache、qca/qtkeychain 源码钉值构建）、准备三个
pinned stage、构建 Release 包树与测试 harness，然后运行 `scripts/pi_p5_release_probe.ps1`
并把报告与截图作为 artifacts 上传、结论写入 job summary。退出码 0/2 算有结论（2 = 验收项
失败或 partial，但报告完整，job 判红）；1/3 判红且属基础设施/宿主问题。当前作业为
dispatchable / not pass-ready：`.ps1` 既有受管 env 未预置与 Catch2 filter 缺陷修复前，
不把其产物当作 Windows 通过证据。排队语义：dispatch 运行走
工作流默认并发（本文件 §2 的组键不涉及 dispatch 事件），重复 dispatch 需人工排队自担。

## 9. 队列再次饱和时的处置顺序

1. `python3 scripts/ci/queue_report.py --days 7` 看 totals：queued 占比与体积。
2. 若 queued 主体是 Runtime Package 且对应 push 只改 `src/**` → 路径过滤未生效或
   闭包漏了排除项，按 §3 的纪律核对输入集。
3. 若 queued 主体是同分支重复 push → concurrency 分组被人改回 per-SHA 或 per-run，
   对照本文件 §2 的组键形态。
4. 紧急释放执行器：手工取消**除每分支最新 pending 外**的全部排队运行
   （`gh run cancel` 是人工动作，不属于任何自动化）。
5. 长期选项只有一个：扩容执行器；之后才可重评估 §2 的 per-SHA 反转。
