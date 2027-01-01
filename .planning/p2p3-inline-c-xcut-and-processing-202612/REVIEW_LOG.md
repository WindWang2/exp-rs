# REVIEW_LOG — p2p3-inline-c-xcut-and-processing-202612

三份独立只读审查（子代理额度 3/3，均为 `Explore` 只读代理，未派生下级代理、未修改文件）。
格式：`| 编号 | 严重度 | 状态(open/closed) | 位置 | 问题与处置 |`。门禁判据：
`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。

| 编号 | 严重度 | 状态 | 位置 | 问题与处置 |
|------|--------|------|------|------------|
| R1-1 | P2 | closed | PR_BODY / BASELINE / master-residuals EN-05-F04 行 | 位置列把 `src/processing/algorithms/terrain_analysis.cpp:817-842` 抄成 `src/operators/algorithms/terrain_analysis.cpp:818-842`。已在三处文档订正（commit `ef8c7312e9`），防护与用例本就正确。 |
| R3-1 | P2 | closed | EVIDENCE gate-6 核验行 | 原行内嵌字面串导致裸 grep 计数为 1（自引用），已拆写改写 → 裸 grep = 0（`ef8c7312e9`）。 |
| R3-2 | P2 | closed | EVIDENCE gate-2 | 评审在全部目标构建后实测 `ctest -N` = 44（+2 为 master 既有 `test_app_swarm_w4_21` 的 `[X-UI-02-F03/F04]` 巧合命中松散正则）；已在 gate-2 节加实测注记，阈值 ≥42 不变。 |
| R3-3 | P2 | closed | EVIDENCE gate-2 红先记录 | 4 项 fixed（X-EN-01-F01、X-EN-05-F01、X-EN-05-F02/X-UI-07-F04、EN-14-F03）的红先只有概述 → 已补 verbatim 断言原文 + 展开值 + 文件行号（`ef8c7312e9`）。 |
| R3-4 | P2 | closed | EVIDENCE gate-3 vs 既有无前缀目标 | `test_harness_error` / `test_provider_http` 为既有无前缀目标，`ctest -N '<目标>::'` 匹配 0 属预期（GOAL 的 TEST_PREFIX 规则只约束新增目标）；EVIDENCE 如实记录直跑断言/用例数而不虚构，PR_BODY 已声明该约定。无需改动。 |
| R3-5 | P2 | closed | EVIDENCE gate-7 | 散文写"27 个路径"，实际 `git diff --name-only origin/master | wc -l` = 26（枚举清单本身即 26 个）→ 已改为 26（`ef8c7312e9`）。 |
| R3-6 | P2 | closed | algorithm_preflight.cpp / detection_postprocess.cpp | span lambda 的 `const int bits = k;` 冗余拷贝与 float 位模式 "bits" 名义冲突；`-0.0f` 归一 `v = 0.0f;` 读作自赋值。已改为直接用 `k`、`v = +0.0f;` 加符号位注记，重建 6 目标 rc=0 复跑全绿（`ef8c7312e9`）。 |
| R2-1 | P1 | closed | src/cli/cli_commands.cpp `executeBounded` runner（:1504 原址） | **排水门漏计适配器探针 runner**：`executeBounded` 跑 `adapter->execute`（进程内插件即 DSO 内代码）且超时 detach，但未挂 `ScopedBoundedProbe`——PT_TIMEOUT/CANCEL/CONCURRENCY(×4)/CRASH 可留多个脱管线程在插件代码里，`inFlight` 却为 0 → 照样 dlclose。修复：内层 runner 首行加计数器。红→绿见 EVIDENCE 评审补遗。 |
| R2-2 | P1 | closed | src/cli/cli_commands.cpp PT_REVOKE 后段（:2076–:2097 原址） | **round-trip 与收尾 unload 绕过排水门**：即便 PT_REVOKE 因探针未排干跳过 unload，:2077 照旧 `load()`、:2097 照旧无条件 `registry.unload()`，把跳过逻辑完全架空。修复：`if ( probesDrainedForRevoke )` 包裹 round-trip 与收尾 unload；跳过时 `PT_ROUNDTRIP` 判负、`roundTripRegistrations=false`（汇总判负）、`PT_PROCESS_CLEANUP` 因无 retired 记录走 `unknown → addSkipped`（不谎报）。红→绿见 EVIDENCE。 |
| R2-3 | P2 | closed | src/cli/cli_commands.cpp `boundedProbeGate()` | 函数内静态对象在进程退出时析构，而 30 s 排水超时后仍卡死的脱管线程可能活过 `main()`，其 `~ScopedBoundedProbe` 会锁已析构 mutex/cv（静态析构 UAF，与 X-EN-05-F01 同类）。修复：改为永不析构的堆单例指针。红→绿见 EVIDENCE。 |
| R2-4 | P1 | closed | src/processing/framework/algorithm_preflight.cpp extent 镜像段 | **extent 公式与运行时 `compareGrids` 不等价**：运行时 `sameExtent` 容差尺度取 8 个 min/max 边界最大值、比较 `minX/maxX/minY/maxY` 四界、`extentsOverlap` 判 X∧Y；原实现用 `|gt[0]|` 作尺度、比 `(x0, y0-eaH)` 形式、overlap 只判 X、且 `eb` 借用 `first` 的宽高——在 `x0=0` 边界出现**误拒运行时接受的栅格对**（行为用例实证）。修复：逐字对齐运行时四角 min/max（各用各的宽高）、8 边界尺度 1e-9 容差、2D overlap；`missing_crs` 同步按 trim 判空（对齐 `crsWkt.trimmed().isEmpty()`）。补南向正控/位移反控与近原点容差判别用例。 |
| R2-5 | P2 | closed | src/operators/runtime/device_planner.h + PR_BODY | EN-14-F02 在 capacity=0 且 `projected>INT_MAX` 时拒绝预留，与头文件原注释 `(unenforced devices always admit)` 字面冲突，且属未声明的第 5 条契约变化（清单原文明确授权 `projected > INT_MAX` typed refusal）。已核对 0 MiB 预留不变式（`reservedMb ≤ INT_MAX` 归纳成立，0 MiB 恒成功）→ 同步头文件注释并在 PR_BODY 补第 5 条契约声明。 |

---

## Review #1 — Phase 0 基线审计复核（子代理 #1，只读）

- **结论：PASS（无 P0/P1；P2 = 1 条，已 closed 见 R1-1）**
- 审查范围：43 行处置逐项独立复核（`origin/master` = `f4ac91982b`，审查时 HEAD `7e4d5c9596`）。
- **31/31 already-fixed 核实**：20 行有 `src/` 内清单编号 pin；其余 11 行实读代码确认防护在位
  （如 X-BUILD-01-F02 的 3.22 FATAL_ERROR 守卫、X-DOC-01-F05 的 NO_SESSION→2 / SEAMS_UNAVAILABLE→5、
  X-IO-02-F05 cardinality、EN-05-F05 parseBounded(128, 64MiB)、EN-14-F06 序列化、EN-14-F07 会话身份指纹）。
  10 个引用修复提交全部存在且触及对应文件。每条都有携带清单编号的测试用例。
- **11/11 fixed 核实**：diff 补丁与 BASELINE 缺陷描述逐一吻合（heal、failMorphology、listener 撤下、
  排水门、preflight 全阶梯、offset 拒绝融合、VRAM int 顶拒绝、64 位 timeout、位模式 dedup 键），
  每条均有带编号回归用例（测试文件与行号已在复核中点名核实）。
- **X-EN-03-F10 not-reproduced（D6）**：判定"诚实且完整"——上游清单（`lists/xcut.md:115`）确仅含
  截断指针 `[已知:R1/150-14 同类新站点]`，`R1/150-14` 在全仓不可考；两站点为统一
  `QProcess::splitCommand(EXTRA)` 惯例，全仓恰 10 个 wrapper 使用该惯例；EXTENT/PIXEL_SIZE
  硬化校验在位。
- **交叉核对**：GOAL 三表 C1(31)+C2(6)+C3(6) = 43 个编号与 PR_BODY 首列集合一致、无重复；
  状态 ∈ 允许词表（fixed 11 / already-fixed 31 / not-reproduced 1），deferred/needs-product = 0；
  master-residuals wave-3 表恰 43 行且与 PR_BODY 一致。

## Review #3 — Standards/Spec 与 Completion gate 核验（子代理 #3，只读）

- **结论：PASS（无 P0/P1；P2 = 6 条，全部 closed 见 R3-1..R3-6）**
- 评审用自己的命令实测 G1–G9（G8 在评审执行时 REVIEW_LOG.md 尚未创建，标记 PENDING——现由本文件闭合（gate-8 grep = 0））：
  - G1 PASS（43 行、ID 集一致、状态分布 11/31/1、证据格无空、deferred+needs-product = 0）；
  - G2 PASS（42 个 ID 全部出现在 `TEST_CASE(` 名内；实测 `ctest -N` = 44 ≥ 42）；
  - G3 PASS（15 目标构建 rc=0 记录在案；抽查 6 个 `ctest -N` 计数与 EVIDENCE 完全一致）；
  - G4 PASS（`-- src` 越界为空、`-- .github` 为空）；G5 PASS（落点 12 具名目标全覆盖、收尾 0 红）；
  - G6 语义 PASS（无任何全量套件调用记录；自引用已消除）；G7 PASS-as-recorded
    （local-gate 第二轮仅 translations FAIL，pristine-master 对照证明既有；`scripts/` 无改动）；
  - G9 PASS（0）。
- **四准则审查**：9 个源文件全部为外科手术式局部修改（`git diff -w` 核对，无纯空白改动、
  无顺手清理、无行尾空白、无孤立代码或投机抽象）；C++20/Qt6 风格与周边一致；
  五个新目标在 `tests/CMakeLists.txt` 单块插入、位于上游 `# Finaliser sweeps` 块之前，
  均带 `TEST_PREFIX "<目标>::"`；`.gitignore` 仅三行白名单追加；**26 个变更文件全部在 GOAL 写范围内**。

---

## Review #2 — 内循环对抗审查 + 终审（主代理内联完成）

**子代理执行情况（GOAL 明文"子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额"）**：
子代理 #2（agent_d483bb71…，`Explore` 只读）于 02:53:52 因宿主会话挂起被置为 `status: stopped`，
`output.txt` 仅 31 字节 `"Background agent task stopped."`（空报告，未返回任何审查结论）。
因此**不派生第 4 个子代理**（3 个名额已用完），由主代理严格按 #2 的职责清单与 6 项检查表内联完成本项审查。
完整过程、命令与红→绿记录同步写入 `EVIDENCE.md` 的"Review #2 内联对抗审查补遗"节。

- **结论：修复后 PASS —— 发现 2 条原修未竟的 P1 绕过路径 + 1 条 extent 镜像 P1 偏差 + 2 条 P2，全部修复并闭环（R2-1..R2-5 均 `closed`，P0/P1 open = 0）**。
  这正体现了对抗审查的价值：R4/R6 的修复方向正确，但 R4 的排水门只覆盖了 `runBounded` 一路 runner，
  漏掉了 `executeBounded`（另一路同样超时 detach 的插件代码 runner）和 PT_REVOKE 之后的收尾 unload。

### #2 检查表逐项结论

1. **契约/数值变化**：位模式 dedup、INT_MAX timeout 预算、显式非零 offset 拒绝融合、探针未排水时 PT_RESTART/PT_REVOKE
   判负（含本次补全的 `executeBounded` 纳入与 PT_ROUNDTRIP 连带判负，已并入 PR_BODY 第 4 条）4 条声明准确；
   另补齐第 5 条声明（EN-14-F02 capacity=0 溢出上限拒绝，R2-5）。除此之外无其它既有数值结果或对外契约变化
   （preflight 仅把 `valid=true` 的错误放行改为与运行时一致的拦截；R2-4 消除的是新引入的误拒）。
2. **防御性校验是否误拒合法输入**：`dedupKeyComponent` 上限 1e15 比旧码（`llround(v*100)` 后 1e15 → `|v| ≤ 1e13`）
   更宽、false 分支仅 `continue`，非有限照旧跳过；`tryReserve` 仅 `projected > INT_MAX` 拒正增量，`previousMb>0`
   恢复与 capacity 分支逐字一致，0 MiB 恒成功（`reservedMb ≤ INT_MAX` 不变式）；`http_provider` 64 位化保留原内层 `max(1,…)+1` 再顶夹取（非溢出输入与旧式逐值恒等）；fused `offset=0` 保持融合
   （恒等减法，位等价用例通过），非数值 offset 拒绝融合走未融合 typed 路径（结果不错误）。
3. **生命周期/线程**：`JobEngine::setListener` 持 `m_mutex` 写、`notify` 持 `m_mutex` 拷局部后 `if (listener)` 判空并
   `try/catch(...)`——`setListener({})` 后引擎 shutdown 及被放弃 worker 迟到回调全部判空安全（`job_engine.cpp:722-726,1225-1245`）；
   `failMorphology` lambda 内部 `GDALClose(dst)`、`QFile::remove(morphStage)` 后无条件 `throw RSOperatorError`（无 fall-through）；
   排水门 `ScopedBoundedProbe` 在 runner 线程自身作用域内 RAII（detach 后尾段仍计数）、`wait_for` 带谓词无虚假唤醒问题；
   补齐后覆盖全部两处 `std::thread runner`（:1504/:1584），其余并发点（PT_CONCURRENCY 外层 `probes` 均 `join`、PT_QUOTA 两个
   `std::async` 均 `.get()` 阻塞至返回）均无脱管线进入 unload；`registry.unload` 全文件 4 处中 `:1090` 属 `disable` 子命令
   （无探针生命周期），其余 3 处（PT_RESTART/PT_REVOKE/收尾）现已全部在排水门内。
4. **错误类型与中间产物**：形态学预算拒绝错误码保持 `ErrorCode::InvalidInputData` 不变，改走 `failMorphology` 清理 `.morph~`
   并关闭 `dst`；`cli_commands` 编译干净（`test_cli_commands_json` 12/12 全绿）。
5. **not-reproduced 理由**：唯一 X-EN-03-F10（D6）经 #1 与本代理复核成立（上游描述截断、`R1/150-14` 不可考、10 个 wrapper
   `splitCommand(EXTRA)` 惯例一致、EXTENT/PIXEL_SIZE 硬化在位）。无 `wontfix-with-reason` 条目。
6. **新测试目标在最终 rebase 后重编译并运行**：已在每次 rebase 后重建并复跑（最新一轮 15 目标全部 `cmake --build` rc=0，
   前缀目标 `ctest -N '<目标>::'` 为 2/21/4/7/4，运行 100% passed；无前缀目标直跑全部 100%），具体 HEAD 与数字见 EVIDENCE 末节。

### 补充观察（已在终审中顺手闭合）

- `http_provider.cpp` 64 位换算初版把外层 clamp 下界设为 1 而丢了内层 `max(1,…)`，导致 `m_timeoutMs == 0`
  时由旧值 2 s 变 1 s——内联审查当场发现并恢复内层 `std::max<long long>(1, …) + 1` 外再 clamp：
  现在**除发生溢出的 INT_MAX 场景外与旧式逐值恒等**，无需契约声明覆盖。
