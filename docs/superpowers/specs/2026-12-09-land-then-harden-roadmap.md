# 路线图：先落地，再加固（Land, then Harden）

> **状态：DONE_WITH_CONCERNS。** 规划完成。文中全部结论来自读码和 CI 元数据，
> 没有构建、运行或复现任何缺陷；抖动用例的根因是有证据支持的假设，见 §4.2。
> 日期：2026-12-09 · 基线：`origin/master` = `2ce21996` · 本地 master `54460431`（落后，未改动）
> 方法：gstack（ETHOS、autoplan 六原则、plan-ceo-review 与 plan-eng-review 的审查项）
> 加 Matt 的 brainstorming → writing-plans → executing-plans。
> 本文件只定方向、边界和门禁。实现步骤在文末「计划清单」的四个实现计划里。

> **2026-12-10 执行补充（以下 §1–§2 保留 12-09 快照）：** `origin/master` 已到 `09a43dfc`，
> 原队列 9 个 PR 合入 1 个（#2324），现在 10 个 open PR。Phase 0 新增两条独立修复：
> #2325 处理测试退出阶段中止，#2326 处理 `RsScanPool` 退出 use-after-free。
> #2325 的 CMake 别名目标错误和 r18_c 测试竞态已修；本机 Linux 6,400 次相关执行仍未复现中止，
> 等 CI 的 `[test-crash]` 栈。#2326 的 Tier 1 / macOS / AppImage 已通过，Windows 依赖 job 是 runner 失联，
> Tier 2 仍在跑。当前事实以根目录 `agent.md` 的「2026-12-10 现状」为准。

## 1. 一页结论

外部差距报告把问题定义成「缺功能」。逐条核对后这个前提不成立：报告 24 条具体论断里
12 条与代码不符（8 条已修、4 条早已存在），真缺口是 7 项，其中排在最前的两项
（不稳定测试卡合并、QGIS GUI 桩）被报告排到了后面。

真正卡住进度的是**落地吞吐**，不是功能数量：

- 9 个开放 PR，0 个合入，合计约 +48,400 / −4,100 行在排队。
- 必需检查 Tier 1 最近两次推送都失败。`master` `2ce21996`（12-07）在 10,781 个用例里只失败 1 个，就是 `Subprocess aborted`；
  再前一次（12-05）失败 7 个，其中 3 个是同一种中止。
- 12 月以来的合入都靠临时解除分支保护，门禁已经不提供信息。
- PR #2266 自称修好了这族抖动，但它自己 12-09 03:15 的 Tier 1（run 48139988221）
  跑在含修复的提交 `eb0a84c7` 上，同一个用例照样中止。修复提交 `a95c6273` 是它的祖先。

所以下一步是：**先让门禁重新可信并把 9 个 PR 落地，再清偿崩溃类缺陷，最后才补经核实的缺口。**
新功能波次在 PR 队列清空之前不再启动。

## 2. 经核实的现状

| # | 事实 | 证据 |
|---|---|---|
| 1 | 开放 PR 9 个，全部未合入 | #2266（+1700/−389，42 文件）· #2267（+4620/−62，47）· #2268（+1675/−378，45，Pi SDK 1.8.0）· #2323（+5256/−88，40，产物管理二期）· #2324（+749/−12，12，Pi P4/P5）· #2262（+14945/−1016，187）· #2263（+1211/−124，53）· #2264（+17698/−1848，680）· #2265（+519/−190，18，OCR 审查出口门禁；12-09 晚刷新时补入） |
| 2 | Tier 1 的 `Subprocess aborted` 是一族，不止一个文件 | `master` `2ce21996`：10,781 个里只失败分类取消用例这一条；`master` `e1808321`（12-05）：`test_classification_task_center`、`test_agent_workflow_executor`、`test_trace_chain_8` 各中止一次，日志都是断言全过之后 `malloc(): unaligned fastbin chunk detected`；run 48139988221：1/10786，同一条，0.37 s |
| 3 | #2266 的修复不充分 | `a95c6273`（01:15）⊂ run head `eb0a84c7`（03:15），仍中止 |
| 4 | 合入靠临时解除保护 | 分支保护 `enforce_admins=true`，3 个必需上下文；#2261 于 12-07 走的就是这条路 |
| 5 | 12-08 专项审查的 54 个 issue 全部未关闭 | P0：#2269、#2270；P1：#2271–#2309；系统性：#2315–#2321；索引 #2322 |
| 6 | 仓库已有测试收尾监听器，但只有 4 个测试文件包含它 | `tests/support/task_center_lifecycle.h`；使用者为 `test_execution_plane`、`test_georef_match_task_center`、`test_task_center`、`test_tool_call_dispatcher` |
| 7 | 出问题的测试不在其中，且只在用例开头关停引擎 | `tests/test_classification_task_center.cpp:339`、`:363`；全文件无 `task_center_lifecycle.h` |
| 8 | `JobEngine` 是不析构的单例，进程退出时没有任何东西等分离的工作线程 | `src/jobs/job_engine.cpp:182-192` |
| 9 | `algorithm_preflight` 对未标记量纲的输入直接放行 | `src/processing/framework/algorithm_preflight.cpp:494-495` |
| 10 | 融合与光谱指数算子未声明量纲契约，输出不打标 | `rs_image_fusion_operator.cpp:33-35`、`rs_spectral_index_operator.cpp:87`；`image_fusion.cpp:199` Brovey 除以波段数 |
| 11 | `QgsExpressionLineEdit` 桩不建任何输入控件，校验恒真 | `src/gui/antigravity_codeeditor_stubs.cpp:331-363` |
| 12 | JSON 解析与取值入口有 15 个 P0/P1，根因相同 | #2269–#2282、#2302（P0 两个：#2269、#2270）；系统性 issue #2315 |
| 13 | 图层裸指针有 5 个 P1，根因相同 | #2283–#2287；系统性 issue #2316 |

## 3. 前提质疑

| 报告前提 | 核对结果 |
|---|---|
| 「量纲状态机缺失」 | 已有（ADR 0158，`src/core/radiometric_state.h`）。缺的是**覆盖**：生产代码零调用 `validateBandPreflight`，未标记输入静默放行。 |
| 「复现包缺失」 | 已有（ADR 0138，`src/experiment/reproduction_bundle.*`）。 |
| 「卫星产品解析器缺失」 | 已有（`satellite_products.*`、`src/geospatial/products/`）。 |
| 「构建有编译阻断」 | 不成立。主干可以编译，红的是测试。 |
| 「CI 需要转绿」 | 方向对，但已有 PR #2266 在做，且它没有做成。不该再开一条并行的「CI 转绿」轨道。 |
| 「5 项能力缺失」 | 成立。物理法云掩膜、Segment Anything、LightGBM/XGBoost、NDDiffuse、带掩膜的切片导出，代码里确实没有。 |

## 4. 两个根因判断

### 4.1 落地吞吐（已由数据证实）

```
 track / worktree ──PR──▶ Tier 1 Linux        ──▶ Tier 2 ASan   ──▶ Tier 3 MSVC  ──▶ merge
                           10,786 用例，-j4         约 1.5 h          最长 4 h
                           每次 1 个抖动 ✗
                                 │
                                 ▼
                    重跑 1.5–2 h，或临时解除保护（现状）
```

在制品（开放 PR）是 9，吞吐受制于一个不可信的门禁。gstack 的状态诊断在这里适用：
落后时**停止开工，开始完工**。专注是做减法。

### 4.2 抖动用例（有证据的假设，待 Task 1 的回溯确认）

```
 单用例进程（#1414：一个用例一个进程）
 main 线程                                  worker 线程（detached）
 ─────────────────────────────────────      ─────────────────────────────────────
 submitPostProcess(worker)                  runOperatorJob()：worker->run()
 waitForTerminalTask() 看到 Canceled         发布终态 Canceled
 unique_ptr<RsPostProcessTask> 析构          收尾：executor/context 析构、监听器通知
 用例返回                                    ↑
 Catch2 testRunEnded：此进程无监听器          这段仍在运行 = 竞争窗口
 exit()：静态析构开始                         访问已释放内存 → glibc 堆损坏 → abort
```

支持证据：

- `job_engine.cpp:875-882` 的注释记录了同一形态：「全部是 Catch2 通过后在收尾阶段死掉」。
- `job_engine.cpp:733-737` 写明终态记录先于 worker 的安全点发布。
- 收尾监听器存在（事实 6），出问题的文件没用它（事实 7）。
- #2266 只加了 `waitUntilIdleForTests()`，它只等 `m_queuedCount == 0 && m_running == 0`
  两个计数器（`job_engine.cpp:738`），不管 TaskCenter 一侧的收尾，也不在运行结束时关停。
  加了它仍然中止。

没有确认的部分：中止时的实际调用栈。CI 日志里没有回溯。所以实现计划的 Task 1 是复现并抓栈，
其余任务按抓到的栈走分支。

## 5. 目标与非目标

**目标**

1. G0：master 上同一个提交连续 3 次 Tier 1 首跑通过，零重跑。
2. G1：9 个开放 PR 全部合入，或有记录的关闭理由。此后不再临时解除分支保护。
3. G2：12-08 审查的 2 个 P0 和 18 个崩溃类 P1 清零（JSON 族 15 个，其中 P0 两个；图层指针族 5 个）。
4. G3：报告核实出的 5 项契约缺口各有「有名字的错误」，不再有静默路径。
5. G4：5 项真缺失能力各有一份 spec，按价值顺序实现。

**非目标（写下来，避免反复）**

- 不重做 P2/P3 的通用清偿。现有传送带（#2262–#2264，剩 5,338 条）继续走。
- Phase 0 期间不启动「增加功能 / Pi 结合 / 产物管理」类新波次。
- 不整体替换 `src/gui` 的 vendored QGIS 桩。只修经核实会出错的 reach 到的控件。
- 不同一进程多用例间的状态污染（88 个测试文件碰 `QgsProject::instance()`）。
  这一项没有复现，列为观察项：Phase 0 抓到相关栈再立项。
- 不在没抓到栈之前改 `JobEngine` 的生产语义。

## 6. 备选方案

| 方案 | 做法 | 优点 | 代价 | 结论 |
|---|---|---|---|---|
| A. 按报告补功能 | 照报告逐项开发 | 短期可见产出多 | 重复已修项；PR 队列继续积压；门禁继续失效；新代码继续带同类崩溃 | 否决 |
| **B. 先落地再加固** | 门禁可信 → 清空队列 → 结构性清偿崩溃 → 契约缺口 → 新能力 | 每一步都让下一步更便宜；门禁恢复信息量 | 前两周没有新功能 | **推荐** |
| C. 停机重构 | 整体重写测试夹具和 GUI 桩 | 一次性根治 | 大爆炸式变更，无法审查；与 9 个待合 PR 全面冲突 | 否决 |

B 的可逆性：每个阶段都是独立的合并提交，回退粒度是一个提交。这是选 B 而不是 C 的主要理由。

## 7. 阶段与门禁

| 阶段 | 日期 | 内容 | 离开条件 |
|---|---|---|---|
| **Phase 0 门禁可信化** | 12-09 → 12-16 | 复现抖动并抓栈；结构性修复；返工并合入 #2266；按序落地其余 8 个 PR | G0 + G1 |
| **Phase 1 崩溃类清偿** | 12-16 → 12-23 | `sicnu::jsonio`（#2315）+ 13 个 JSON issue；图层守卫（#2316）+ 5 个图层 issue | G2 |
| **Phase 2 契约缺口** | 12-23 → 2027-01-06 | 量纲契约覆盖；表达式校验；Python 取消通知守护进程；STAC 远程嗅探；`SicnuPythonApi` 走 ActiveViewHost；第二批 20 个数据与功能类 P1 | G3 |
| **Phase 3 真缺失能力** | 2027-01-07 起 | 每项先出 spec 再实现 | G4 |

Phase 0 的时间估算依据：每个 PR 需要 Tier 1（约 1.5–2 h）、Tier 2、Tier 3（最长 4 h）三个必需检查。
合入是串行的，9 个 PR 至少 3 天，加上 #2266 返工和抖动修复。

**顺序约束**：Phase 1 的三条轨道从 Phase 0 落地后的新 master 起步。
#2262（187 文件）和 #2264（680 文件）改动的面很宽，提前开工会在 rebase 时大面积冲突。

## 8. 需要你决定的事

gstack 把决策分三类。下面只列真正属于你的；其余是机械性的，计划里直接定了。

| # | 决策 | 类型 | 我的建议 | 你不决定时的默认值 |
|---|---|---|---|---|
| D1 | #2264（680 文件，+17698）是否拆分后再合 | 口味 | 不拆。它是清扫程序的产物，已有自己的审查记录；拆分的成本是数天，而它排在 #2262、#2263 之后、门禁可信之后再合，回退粒度是单个合并提交 | 不拆 |
| D2 | 光谱指数与融合的未标记输入：告警还是拒绝 | 产品行为 | 告警（有名字、不静默），标记了但不被接受的状态才拒绝。理由见计划三；拒绝会破坏「带 scale 参数的缩放 DN」这条已支持的路径 | 告警 |
| D3 | GUI 桩路线：继续自建，还是引入真实的 Qsci / QWT | 口味 | 继续自建。先把 `QgsExpressionLineEdit` 做成真控件（计划四，改动局限在一个编译单元）。`QgsLayoutHtmlWidget`、`QgsAttributesFormProperties` 等到有用户可见故障时再逐个处理 | 继续自建 |
| D4 | Phase 0 期间是否冻结新功能波次 | 用户挑战 | 冻结。队列里已有约 4.8 万行 | 冻结 |
| D5 | 何时停止临时解除分支保护 | 用户挑战 | #2266 合入之后立即停止。G0 达成前的那一次合入是最后一次 | #2266 之后 |

## 9. 错误路径图（本路线图改变的静默路径）

| 位置 | 现在 | 改后 | 错误名 |
|---|---|---|---|
| `algorithm_preflight.cpp:494` | 输入无 `SICNU_RADIOMETRIC_STATE` → `continue`，`valid = true` | 进入 `warnings`；端口声明 `radiometricStateRequired` 时进入 `compatibility.issues`，`valid = false` | `radiometric_state_unmarked` |
| `image_fusion.cpp:199`（Brovey） | 输出可能继承输入的量纲标记，值约为 1/n | 除 Gram-Schmidt 外清除量纲标记，写 `SICNU_DERIVED_PRODUCT=image_fusion:<method>` | 无状态 + 派生标记 |
| `rs_spectral_index_operator.cpp:87` | 输出不写量纲状态 | 输出写 `SICNU_RADIOMETRIC_STATE=indices`（词表已有） | `indices` |
| `antigravity_codeeditor_stubs.cpp:351`、`:363` | 表达式校验恒真 | 用 `QgsExpression::checkExpression` 真校验；非法时控件显示错误样式并带说明 | 解析器错误文本 |
| 15 个 JSON 入口 | 抛 `Json::LogicError` / 栈溢出 / 废弃 `Json::Reader` 无深度上限 | 统一走 `sicnu::jsonio`，返回命名的失败枚举 | `ParseFailure::{TooDeep,SyntaxError}` 或 `std::nullopt` |
| 测试进程退出 | 工作线程与静态析构竞争 | 每个测试可执行文件在 `testRunEnded` 关停 TaskCenter | 无（结构性消除） |

12-09 夜新增的一条，**已单独修（PR #2326，带回归测试；CI 结果未出）**：`RsScanPool` 在 `exit()` 的静态析构里先销毁代数表和互斥量，
最后才析构 `m_pool`（析构才等线程），还在跑的扫描线程调 `isStale()` 会读到已释放的内存。
证据是 #2266 新增的测试 `tests/test_dialog_wave3_pool_marshal.cpp` 在 run 48139988221 的 Tier 2 里报的
heap-use-after-free（ASan 栈完整）。这是产品缺陷，应用退出时若有扫描在跑同样会踩。
修法：给 `RsScanPool` 加析构函数，先把在途的代数全部判为过期，再 `m_pool.waitForDone()`。
它和表里最后一行是同一类机制（静态析构撞上活线程）。

## 10. 测试图

```
                      ┌──────────────── 单元（Tier 1，一用例一进程）────────────────┐
                      │ test_preflight            量纲契约：标记不符 / 未标记 / 必填   │
                      │ test_fusion_provenance    融合输出标记                        │
                      │ test_jsonio               深度、语法、类型                    │
                      │ test_codeeditor_stubs     表达式校验                          │
                      │ 全部可执行文件             收尾监听器（testRunEnded 关停）      │
                      └──────────────────────────────────────────────────────────────┘
                      ┌──────────────── 契约门禁 ────────────────┐
                      │ surface_diff_snapshot（描述符变更后重生成）│
                      │ capability sidecar（同上）                │
                      │ R25-D 算子契约清单                        │
                      └──────────────────────────────────────────┘
                      ┌──────────────── 集成（Tier 2 / 3）────────┐
                      │ ASan/UBSan 全量 · Windows MSVC 构建        │
                      └──────────────────────────────────────────┘
```

新代码的测试落点：量纲 → `tests/test_preflight.cpp` 与新文件 `tests/test_fusion_provenance.cpp`；
JSON → 新文件 `tests/test_jsonio.cpp`，各入口用 issue 正文里的复现输入；
表达式 → `tests/test_codeeditor_stubs.cpp` 现有的 `QgsExpressionLineEdit` 节。

## 11. 失败模式与缓解

| 失败模式 | 触发信号 | 缓解 |
|---|---|---|
| 抓不到中止栈（本机复现率远低于 CI） | `--repeat until-fail:300` 全过 | 用 `taskset -c 0` 把进程钉到单核制造抢占；仍抓不到就按假设 H1 做结构性修复，以 G0（连续 3 次绿）验收 |
| 栈指向 `JobEngine` 内部（取消与完成竞争） | 栈里有容器修改 | 那是生产缺陷：另立 issue，在引擎里修，结构性修复作为纵深防御保留 |
| 全局收尾监听器改变个别测试的行为 | 某些测试在 `testRunEnded` 后断言 | 监听器只在运行结束后执行；出现这种测试就把该测试文件加入排除名单并记录原因 |
| 9 个 PR 互相冲突或与新 master 冲突 | rebase 出冲突 | 按 #2263 → #2262 → #2264 的栈顺序；每次落地后其余 PR 逐个 rebase |
| 描述符变更导致漂移门禁红 | D8 / capability 测试失败 | 计划三的 Step 里包含 `surface_snapshot_regen` 与 capability sidecar 重生成 |
| 量纲告警淹没用户 | 告警数异常 | 告警只在端口声明了契约时产生，目前只有 4 个算子族 |
| 清偿期间又来一波 swarm 审查 | 新增 P0/P1 | 新 P0 进 Phase 1 队列尾部；不插队，除非它阻塞 G0 |
| 并发会话抹掉本地分支引用 | `agent/*` 引用消失 | 分支前缀用 `track/`；见记忆 `exp-rs-concurrent-worktree-ref-loss` |

## 12. 六个月视角

- 现在把测试收尾做成结构性的，后面每一波 goal 轨道都不必再各自处理抖动。
- `sicnu::jsonio` 是一次投入：60 多处手写 `Json::CharReaderBuilder` 以后按同一入口迁移，
  新增 P1 的速度会下降。
- 量纲契约从「有机制、没人调用」走到「算子声明、preflight 报告」，之后才谈得上默认拒绝。
- 5 项新能力各自 spec 先行。它们是产品方向问题，不是这份路线图能替你定的。

## 13. 验收指标

| 指标 | 现在 | Phase 0 结束 | Phase 1 结束 |
|---|---|---|---|
| Tier 1 首跑通过 | 0（每次 1 个中止） | 连续 3 次 100% | 保持 |
| 开放 PR 数 | 9 | ≤ 2 | ≤ 2 |
| 临时解除保护的次数 / 周 | ≥ 1 | 0 | 0 |
| 12-08 P0 + 崩溃类 P1 | 2 + 18 | 2 + 18 | 0 |
| 有名字的量纲静默路径 | 0 | 0 | 2（未标记、派生融合） |

## 14. 与 `/goal` 波次的对应

下一波建议命名 `zcode-goals-20261210/`，5 条 prompt：

| # | slug | 对应计划 | 启动时机 |
|---|---|---|---|
| 01 | `track/ci-gate-trust-202612` | 计划一 | 立即，单独跑 |
| 02 | `track/json-safe-parsing-202612` | 计划二 | #2262、#2263、#2264 落地之后 |
| 03 | `track/layer-guard-202612` | 未写实现计划（#2316，#2283–#2287） | 同上 |
| 04 | `track/radiometric-contract-202612` | 计划三 | 同上 |
| 05 | `track/expression-validation-202612` | 计划四 | 同上 |

03 的方向已定（`QPointer<QgsVectorLayer>` + `destroyed()` 钩子统一替换裸指针），实现计划在
#2283–#2287 的 issue 正文对照过 origin/master 之后写，避免与 #2264 的 680 个文件冲突后返工。

Phase 2 的另外三项（Python 取消通知守护进程、STAC 远程嗅探、`SicnuPythonApi`）各有一个明确的切入点，
但不在本批计划里：`src/python/isolated/python_ipc_server.cpp:564-573`、
`src/geospatial/formats/format_profiles.cpp:68-71`、`src/app/main_window.cpp:335-368`。

## 15. 计划清单

| 文件 | 范围 |
|---|---|
| `docs/superpowers/plans/2026-12-09-ci-gate-trust.md` | Phase 0：抖动根因、#2266 返工、9 个 PR 落地顺序、门禁纪律 |
| `docs/superpowers/plans/2026-12-09-json-safe-parsing.md` | Phase 1a：`sicnu::jsonio` 与 15 个 JSON issue 的迁移 |
| `docs/superpowers/plans/2026-12-09-radiometric-contract-coverage.md` | Phase 2 第一项：量纲契约覆盖 |
| `docs/superpowers/plans/2026-12-09-expression-validation-fail-open.md` | Phase 2 第二项：表达式校验 |

截至 2026-12-09 夜：计划一的 Task 2 已实现并随 PR #2325 提交（分支 `track/ci-gate-trust-202612`，修复提交 `70890865`，
只覆盖 `tests/test_classification_task_center.cpp`；CI 结果未出）。Task 1 的 Linux 栈没抓到；Task 3 起未开始，
而且候选清单已确认不全。实施记录见计划一文末。
四个计划之外的一条：`RsScanPool` 退出时 use-after-free 已随 PR #2326 提交（见 §9）。
