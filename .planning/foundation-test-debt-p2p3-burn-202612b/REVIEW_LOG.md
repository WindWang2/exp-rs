# REVIEW_LOG — foundation-test-debt-p2p3-burn-202612b

三份独立审查记录：审查 #1 = 子代理 #2（内循环对抗审查 + Phase 6 复审），审查 #2 = 子代理 #3（Phase 6 Standards/Spec 审查），审查 #3 = 子代理 #1（Phase 0 基线审计）。三名子代理全程只读（无 Write/Edit/git 写、无构建与测试执行、无 CI 查询、未再派生子代理）；主代理承担 100% 实现、修复与裁决。共使用 3 个子代理名额（未超上限 3）。

## 审查闭环汇总

- 子代理 #2（对抗审查）原报：最高严重级发现 0 条致命级、1 条高危级（REV-A01 中位数时序判据稀释持锁尖刺）、2 条中危级（REV-A02/REV-A03）、5 条低危级（REV-A04～REV-A08）。**处置结果：8 条全部修复并本机复跑/直接验证通过（状态均为已闭环，无遗留未闭环项）**。
- 子代理 #3（Standards/Spec）原报：0 条致命级、1 条高危级（REV-S01 跨 track 文件重叠与协调）、3 条中危级（REV-S02～REV-S04）、3 条低危级（REV-S05～REV-S07）。**处置结果：REV-S02～REV-S07 共 6 条已代码/文档修复并实测；REV-S01 经核查属对方晚于我方提交 2 小时的本地未提交工作区改动竞态，给出 D-021 协调决策与合并冲突收敛协议并如实披露开放 PR 文件交集后闭环（justified/resolved），无遗留未闭环项**。
- 子代理 #1（Phase 0 基线审计）：Phase 0 当时结论 6 节全部 PASS、4 条 NOTE（其中 2 条导入脚本 NOTE 已当轮修复，2 条为说明性备注），无 P0/P1 级发现。
- **当前未闭环统计：P0 级未闭环 = 0 条；P1 级未闭环 = 0 条；P2/P3 级发现全部已修复（fixed）或已给依据闭环（justified）**。

## 审查 #1 · 对抗审查（子代理 #2，Phase 6 复审）— 原报定级与主代理逐条处置

**审查方法（子代理原文要点）**：静态只读审查 worktree 相对 `origin/master`（`33dbcba457`）的全部 `tests/`、`src/` 改动 diff（约 5437 行 diff，分 13 批逐行读取全部 140 个变更文件），逐条比对全部 74 行被删断言（含 45 行 `REQUIRE`）的替代代码；深读 `offline_probe.h` 与 Catch2 v3.7.1 源码退出码常量（`TestFailureExitCode=42` 等，普通失败无返回 77 路径）、`workflow_run_coordinator.cpp` 锁与 400ms 延迟次序、`range_cache.cpp` telemetry 计数语义、`selection_context.cpp` 150ms 防抖间隔，以及 18 条涉及 Windows/MSVC 分支条目的目标平台代码。子代理确认：除下表发现外，其余删除断言均属等价改写、加强或前置 bounds/null 守卫；本机 Linux 失败转跳过 = 0；`SKIP_RETURN_CODE 77` 不会掩盖普通失败；`TE-17-F04` 300ms 负向窗口合规；两处产品修复的内存/索引/线程安全本身无缺陷；#1751 既有 sleep 裁决未被违反。

| 编号 | 原评级别 | 闭环状态 | 位置/条目 | 问题（审查指出） | 处置与本地验证证据 |
|---|---|---|---|---|---|
| REV-A01 | P1 级 | 已修复（fixed） | tests/test_workflow_run_coordinator.cpp（TE-18-F06） | 原逐样本 queryMs<100 改为中位数<100 后，全速自旋循环产生大量截断为 0 ms 的快样本；单次 m_mutex 在 ~400 ms 人工延迟期间被持有的反转回归只产生 1 个慢样本，中位数仍为 0，确定性掩盖目标回归（给出产品 persist/load 锁释放次序与两个目标用例行号）。 | 采纳审查建议改为最大值门限 `REQUIRE( queryTimesMs.back() < 250 )`（保留 median/max 于 INFO）：任一 ~400 ms 阻塞样本直接判失败，250 ms 容许多数单次 >100 ms 抢占尖刺且低于 400 ms 窗口 150 ms。台账 orig/new/basis 已更新；重编后 Phase 5 逐文件复跑：total=14 passed=14 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-A02 | P2 级 | 已修复（fixed） | tests/test_r30_t07_gui.cpp（TE-13-F05） | 改为去目录写权限位注入 session_write_failed 后，Windows NTFS 与 root/CAP_DAC_OVERRIDE 下写位不生效会保存成功，使本可用例变跨平台红；DirPermGuard 硬编码恢复 0700 而非原权限（与 REV-S04 同源）。 | 改为双分支 `if (canEnforceDirWriteBits)`（`Q_OS_UNIX` 且 `geteuid()!=0`）：主分支去写位并保存/恢复 `QFile::permissions` 原值，sessionPath 从不删除且磁盘字节 == before；else 分支（Windows/root）走可移植目录占位 lane 只断言 session_not_a_file 类型错误与摘要，不伪造字节比对；未新增 SKIP。本机 Linux 非 root 实测主分支：total=12 passed=12 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）（Windows/root else 分支本机未实机执行，已在台账标明 not-executed）。 |
| REV-A03 | P2 级 | 已修复（fixed） | tests/test_lab_session_store_r16_c_t05.cpp（TE-07-F07） | 整例开头 `#ifdef _WIN32 SKIP` 把 Windows 上本可正常运行的 Unicode 路径往返断言一并跳过，构成平台级失败转跳过且丢失宽路径覆盖，与本 track D-020 口径不一致。 | 删去整例 SKIP，Unicode 保存/加载/列表断言在所有平台无条件执行；仅权限子段包在 `#ifndef _WIN32` + `if (geteuid()!=0)` 普通代码块内（无 SKIP 宏），并补 DirPermGuard RAII 恢复权限。Windows 执行断言只增不减；本机 Linux 完整执行权限子段与 Unicode 断言：total=3 passed=3 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）（Windows 二进制运行 not-executed 于 Linux 宿主，已在台账明示）。 |
| REV-A04 | P3 级 | 已修复（fixed） | tests/test_lineage_graph.cpp（TE-07-F23） | 4 处 LineageAppStateGuard 声明在 qputenv/setDefaultFormat/org/app 修改之后，快照捕获的是覆盖值，析构未恢复原状态（与 REV-S03 同源）。 | 4 处守卫全部前移到 `new QApplication` 之后、第一条状态修改语句之前。重编后本机复跑：total=4 passed=4 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-A05 | P3 级 | 已修复（fixed） | tests/test_python_runtime_packaging.py（TE-11-F08） | 解包目标为 sandbox/nested/unpacked 时逃逸落点是 sandbox/nested/escape，而检查写在了 sandbox/escape 与 tmp/escape，偏一层漏检部分落盘后报错残留。 | 改为对整个私有临时根 `Path(directory).rglob(Path(name).name)` 按成员 basename 检查无任何泄漏文件（覆盖所有可能落点），原 assertRaises 异常检查保留。本机复跑：total=1 passed=1 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-A06 | P3 级 | 已修复（fixed） | tests/test_diagnostics_bundle_redaction.cpp（TE-05-F11） | 自写 zip 解压 helper 在 method==8 且 uncompSize==0 时 avail_out=0，zlib inflate 直接返回 Z_BUF_ERROR 导致空成员误抛异常假失败。 | `zs.avail_out = uncompSize ? uncompSize : 1;`（缓冲分配已为 1 占位，total_out==0 校验保持正确），并清理未使用 `<cstring>`。重编后本机复跑：total=8 passed=8 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-A07 | P3 级 | 已修复（fixed） | tests/test_io_range_cache.cpp（基线红 L05 修复） | 为容纳 #2778 有界重试把 fallback_reads>0 放宽为 `fallback_reads>0 ｜｜ rangedResponses > rangedBefore+1`：fallback_reads 是进程累计值（同进程前序用例已推高），rangedBefore 在 打开 前采集（打开 元数据 GET 也计入），判据过松。 | 先在 打开() 完成后才快照 `fallback_reads` 与 `server.requestLog().size()`，彻底排除 打开 元数据 GET 与进程累计值污染；判据改为 `fallbackAfter > fallbackBefore ｜｜ sawRepeatedRangeRequest`（read 窗口新增请求切片中存在 `bytes=` 签名在全量非去重日志里出现次数 ≥2，即同一字节区间被再次请求，直接捕获 http_fetch/CPL 层重试——首轮实测发现 `retried_fetches` 不含 CPL 层重试后已精确化为此直接信号，未退回松判据）。字节逐值比对与 resetFired 原样保留。重编后本机全文件复跑 total=39 passed=39 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）；L05 单例 `ctest -R ... --repeat until-fail:5 -j1` 连续 5 次全部通过、退出码 0（`/tmp/te_p5/l05_repeat5.log` 含 EXIT=0）；BASELINE §3.1 L05 行已同步更新。 |
| REV-A08 | P3 级 | 已修复（fixed，按审查替代路径+如实披露） | tests/test_pi_p4_real_model.py（TE-10-F01） | 两处问题：① 改动代码位于本机必走 SkipTest 的分支却标 fixed，与 D-020 回退口径不一；② 两段 findall 拼接取 [-1] 在两类行同现时非 stdout 最后一行。 | 按审查给出的替代路径保留修复：抽取模块级纯函数 `extract_report_paths` 用单一正则 `r"report:\s*(\S+?\.json)"` 保序匹配（两种真实驱动格式均含 "report: "），本机直接调用该函数对 2 种格式与混合顺序断言 6/6 通过（`probe_exit=0`，日志 `/tmp/te_review_py_verify.log`）；同时不隐瞒真实模型未跑事实——外层脚本 unittest 内部 SkipTest（exit 0）与基线相同、真实模型 API 子进程 not-executed 已在台账/PR_BODY/EVIDENCE 明确披露。CTest 本机复跑：total=1 passed=1 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |

## 审查 #2 · Standards/Spec 审查（子代理 #3，Phase 6）— 原报定级与主代理逐条处置

**审查方法（子代理原文要点）**：通读 `AGENTS.md` 与 `.agents/AGENTS.md` shim、`GOAL.md`（写范围/只读清单/Autonomy defaults/8 条 Completion gate/runbook）、`PLAN.md`/`DECISIONS.md`/`BASELINE.md`/`EVIDENCE.md`/`PR_BODY.md`、`import_review_list.py` 全文（先确认 `--check` 纯只读再实跑，exit 0 输出 `191 条（P2 122 / P3 69）`），实测 `grep -cE` 门槛 2/7/8 与 `git diff --name-only` 只读目录检查（均符合字面门槛）。四准则结论：无新第三方依赖/构建选项/ADR/测试目标，未新增 `tests/` 助手文件，复用 `platform/portable.h` 与 `sicnu_test_portability.h`，`tests/` 下新增 TEST_CASE 仅 2 个且名称含清单编号，纯空白差异仅约 21 行，Top 10 大 diff 文件逐个人工复核。

| 编号 | 原评级别 | 闭环状态 | 位置/条目 | 问题（审查指出） | 处置与本地验证证据 |
|---|---|---|---|---|---|
| REV-S01 | P1 级 | 已协调闭环（justified / resolved，依据 D-021） | 跨 track 写范围与 `atomic_fs` 策略重叠 | 本地并行 track `...202612c` 工作区未提交改动与本 track 7 个文件重叠（其中 6 个 hunk 区间相交，含 `atomic_fs.cpp` 与 `python_worker_provider.cpp`），对方 `sidecarSlots(targetLowerExt)` 与本 track `sidecarsForPair` 跨格式 sidecar 携带策略不同；其 mtime 12:19–12:45 晚于本 track R2（约 10:10）。 | ① 事实核查（命令：`git fetch origin` 后 `git rev-parse origin/master` = `33dbcba457` 未变；本分支 `git rebase origin/master` 实测输出“当前分支...是最新的”无冲突；`gh pr list --json number,title,headRefName` 与 `gh pr view <n> --json files` 仅读允许字段、未读任何 CI/checks）：远端开放 PR 只有 #2877（track 04 数据）与 #2878（接线），二者 `src/` 与本 PR 交集为空，文件交集仅 #2877=`.gitignore, tests/CMakeLists.txt, tests/test_contract_cross_surface_11.cpp` 与 #2878=`.gitignore, CHANGELOG.md, tests/CMakeLists.txt`；`...202612c` 无开放 PR、无 `origin/master` 提交，重叠为其本地未提交 WIP 且晚于我方 R2 commit `59d009e095`（10:10:54）两小时以上，我方 R2 时与 Phase 0 快照均满足“文件不在其它并行 track 写范围”。② `atomic_fs` 双方实现均经对抗审查确认向量等长、下标在界、线程安全；语义差异仅限跨格式非目标 sidecar（`.shp.xml`）是否随组携带，本 track 由 `_te_p2p3_` 回归 (a) 显式钉住并验证并集语义，不为未提交 WIP 盲改已验证实现。③ 在 DECISIONS D-021 写明完整合并冲突协调协议（Phase 7 push 前再 rebase；若冲突按 `resolving-merge-conflicts` 技能收敛并在本机复跑受影响测试与 `_te_p2p3_` 后出 PR）并在 PR_BODY 披露。 |
| REV-S02 | P2 级 | 已修复（fixed） | PR_BODY.md 状态与统计滞后于台账 | 台账已将 TE-11-F06/TE-11-F15 改判 wontfix-with-reason（fixed=142/wontfix=34），PR_BODY 仍写 fixed 144/32 与旧 P2 行；L09 说明误提 TE-07-F15。 | 已由 `/tmp/te_prbody_final.py` 直接从 `/tmp/te_ledger.json` 与 Phase 5 实测结果重新生成 `PR_BODY.md`（脚本断言全部 fixed 文件在 Phase 5 store 中 100% passed 后才落笔）；L09 说明改为准确引用本文件 `TE-11-F12` 与实测结果。三方一致性脚本核验 PR_BODY 191 行状态 == BASELINE §2 191 行状态 == 台账状态，不一致数 = `0`；`grep -cE` 行首 `｜ TE-` 计数 = 191，状态列为未处置态计数 = 0。 |
| REV-S03 | P2 级 | 已修复（fixed） | tests/test_lineage_graph.cpp（TE-07-F23 守卫位置） | 同 REV-A04：4 处守卫实例化在状态修改之后，保存覆盖值。 | 已前移 4 处实例化到首个状态修改前；重编并本机复跑 total=4 passed=4 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-S04 | P2 级 | 已修复（fixed） | tests/test_r30_t07_gui.cpp（TE-13-F05 权限位注入与 0700） | 同 REV-A02：权限位注入跨平台/root 失效且恢复硬编码 0700。 | 与 REV-A02 同一修复（双 lane + 恢复原 `QFile::permissions` + 无 SKIP）；本机非 root 主分支复跑 total=12 passed=12 failed=0 skipped=0 exit=0（最新一次命令见 EVIDENCE 复跑台账）。 |
| REV-S05 | P3 级 | 已修复（fixed） | BASELINE.md §2 两行与 §4 一行 `\｜` 朴素拆列 | TE-17-F14、TE-16-F13 单元格内 `\｜` 使 Markdown 正常但 Python 朴素 split 多出 1 列错位。 | `te_sync.py` 的 `esc()` 改为全角 `｜` 后重新同步；只读 Python 按 `split('｜')` 核验 §2 全部 191 行 `len(parts)==10`（恰 8 列）、§4 全部 144 行 `len(parts)==6`（恰 4 列），异常行数均 = 0（断言通过、退出码 0）。 |
| REV-S06 | P3 级 | 已修复（fixed） | 产品修复行数口径与 D-014 来源披露 | `atomic_fs.cpp` 非注释新增 34/净 +17 ≤40，但非注释毛增删 51、原始毛增删 82 >40；原 R2 明细未注明口径且未写明是基线红 L03/L07 经 D-014 授权而非 gist 行直指产品代码。 | 在 EVIDENCE R2 明细与 PR_BODY §二 精确写明两套口径（`atomic_fs.cpp` 原始 `+56/−26` 净 +30、非注释 `+34/−17` 净 +17、毛增删含原数组/push_back 行搬移；`python_worker_provider.cpp` 原始 `+20/−1`、非注释 `+13/−1`）以及基线红 L03/L07 经 D-014 授权的来源链，未为凑口径再改代码。 |
| REV-S07 | P3 级 | 已修复（fixed） | Phase 5 覆盖纯 CMake 目标与重配后 77 属性生效 | ① `test_r33_t02_wire_admission`（纯 CMake 改的 fixed 文件）与 `cli_outputs_archive`/`cli_outputs_split`（纯 RESOURCE_LOCK）不在按源文件 diff 的 139 循环；② Phase 5 启动后新加的 2 行 `SKIP_RETURN_CODE 77` 需重配才写入 CTest 属性；③ `_te_p2p3_` 原只匹配 1 例（L07 R18B 名不含），且 gate 5 日志无显式 EXIT 行。 | 已在 Phase 5 主批结束后由 `/tmp/te_phase5_post_fixes.py` 串行执行：① `cmake --preset linux-dev` 重配（EXIT=0）+ 受影响目标重编（EXIT=0）；② 重配后实测三目标全部用例 `SKIP_RETURN_CODE==77`（`prop77_ok=True`）、四个 `cli_outputs*` `RESOURCE_LOCK` 正确（`lock_ok=True`），并将 `test_r33_t02_wire_admission.cpp` 与 `cli_outputs_archive.py`/`cli_outputs_split.py` 逐文件纳入最终复跑表；③ `SICNU_FORCE_OFFLINE=1` 强测三目标全部映射为 skipped 且 CTest 退出码 0（明细见 EVIDENCE）；④ 给 R18B 用例标题补 `_te_p2p3_` 后缀并重编发现，最终 `ctest -R '_te_p2p3_' -j1` 覆盖两处产品修复共 total=2、passed=2、failed=0、退出码 0，`/tmp/te_p5_gate5.log` 含显式 `EXIT=` 行。 |

---

## 审查 #3 · 基线审计（子代理 #1，Phase 0）— 2026-12-26 · 总体结论：6 节全部 PASS（含 4 条 NOTE，无 FAIL）

**§1 清单解析与 TSV 忠实性 — PASS**
- 独立解析（不经 import_review_list.py）：`grep -c '^| TE-'` → 191；P2=122 / P3=69；ID 唯一（`uniq -d` 0 行）
- 与 review_list.tsv 做全量 191 行五字段机械 diff：完全一致；ID 集合 diff → IDENTICAL
- NOTE 1（已修复）：36 个 P3 复合行 suggestion 列带尾随 " /" 装饰符 → 导入脚本已改为去装饰符，重新生成后 `--check` 退出码 0
- NOTE 2（已修复）：TE-07-F25（3 文件）、TE-16-F10（4 文件）次级文件位置归一化丢失 → 导入脚本新增 `extra_locations` 列（复合行位置回显逐字保留），现 9 行携带次级位置

**§2 file 列去重文件数 — PASS**
- 177（169 cpp + 8 py）；无重复 id；文件列规范

**§3 文件→构建目标映射 — PASS**
- stem 直接注册 144；仅多文件二进制源 3（test_cartography_quality/templates、test_platform5 → test_mapspec，tests/CMakeLists.txt:1760-1771）
- foreach 惰性注册 21（文件均存在，含 sicnu_add_source_contract/io_test/qgis_core_contract 等变体）；modal_watchdog 为 OBJECT 辅助库非测试可执行
- test_linux_install_smoke.py 确认未注册 CTest（grep 无命中）
- 7 个 .py 的 add_test 注册名逐一对上（含 r35_t05_worker_daemon_identity 无 test_ 前缀，tests/CMakeLists.txt:23246）

**§4 行号漂移抽查 — PASS（无需重定位）**
- 11 条抽查（TE-01-F02、TE-03-F03、TE-05-F04/F05、TE-07-F08、TE-08-F06、TE-09-F09、TE-14-F06、TE-16-F14、TE-17-F16）行号全部命中描述
- NOTE：TE-14-F06 uniqueTemp() 全文件仅定义处 1 次命中 → Dead Code 属实

**§5 GOAL.md Completion gate — PASS**
- 恰 8 条（GOAL.md:104-111），逐条核对一致
- NOTE 3：GOAL 标题"176 条"为历史命名，正文已解释（第七波缩 176 → 现 191 全可动）

**§6 BASELINE.md §2 — PASS**
- 表 191 行、全部 `open`、ID 集合与 TSV 一致、P2=122/P3=69；§1 基线 SHA 与 origin/master 祖先关系成立
- NOTE 4：worktree HEAD = planning 首次 commit（父提交 = 基线 33dbcba457），与 runbook 一致

**处置**：两条 NOTE 均已当轮修复（导入脚本 v2）；其余 NOTE 无需动作。P0/P1 发现：0。

> **时点说明**：本节为 Phase 0 基线审计原文（审查时全部清单条目尚未处置，故文中提及初始状态字段为未处置态）；该字段在本 track 最终处置表中已清零，最终处置以 `BASELINE.md` §2 与 `PR_BODY.md` 为准（191 条状态列均无未处置项）。
