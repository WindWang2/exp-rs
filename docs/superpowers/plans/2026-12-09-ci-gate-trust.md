# 实现计划：CI 门禁可信化（Phase 0）

> **For agentic workers:** 按 Task 顺序执行。每个 Task 的完成标准是一段可核对的命令输出，
> 没有输出不算完成。推送、合入、改分支保护都是对外动作，执行前必须得到用户批准。
> 本计划里标「假设」的内容没有被运行验证过，遇到与实际不符的地方以实际为准并写进 REVIEW_LOG。

> 计划日期：2026-12-09 · 对应路线图：`docs/superpowers/specs/2026-12-09-land-then-harden-roadmap.md` Phase 0
> 状态：DONE_WITH_CONCERNS。根因是有证据支持的假设，Task 1 负责确认。

**Goal:** 让 master 的必需检查重新提供信息（G0：同一提交连续 3 次 Tier 1 首跑通过），
并把 9 个开放 PR 全部落地（G1），此后不再临时解除分支保护。

**Architecture:** 三层。(1) 证据层：在本机复现中止并抓到全部线程的调用栈。
(2) 结构层：仓库已有的收尾监听器 `tests/support/task_center_lifecycle.h`
（`testRunEnded` 时调用 `TaskCenter::instance().shutdown()`）从 4 个文件扩大到全部测试可执行文件，
做法是把它编成 OBJECT 库并挂到 `Catch2::Catch2WithMain` 的接口上，测试作者不可能再遗漏。
(3) 流程层：固定的 PR 落地顺序和重跑规则，写进 `docs/agents/`。

**Tech Stack:** C++20、Catch2 v3（`Catch::EventListenerBase`）、CMake（OBJECT 库、导入目标的接口属性）、
ctest `--repeat until-fail`、gdb、GitHub Actions + `gh`。

## 已知事实（读码得到）

| 事实 | 位置 |
|---|---|
| 一用例一进程 | `ci.yml` Tier 1 注释引用的 #1414 |
| `JobEngine::instance()` 不析构，退出时没人等工作线程 | `src/jobs/job_engine.cpp:182-192` |
| 终态记录先于 worker 的安全点发布 | `src/jobs/job_engine.cpp:733-737` |
| 同一形态的历史记录：「Catch2 通过后在收尾阶段死掉」 | `src/jobs/job_engine.cpp:875-882` |
| 收尾监听器，4 个文件在用 | `tests/support/task_center_lifecycle.h` |
| 出问题的文件不含它，只在用例开头调 `shutdownForTests()` | `tests/test_classification_task_center.cpp:339`、`:363` |
| #2266 只加了 `waitUntilIdleForTests()`，仍中止 | PR 提交 `a95c6273`；run 48139988221 的 head `eb0a84c7` |
| `waitUntilIdleForTests()` 只等两个计数器，超时静默返回 | `src/jobs/job_engine.cpp:724-746` |
| 24 个测试文件直接提交作业 | `git grep -l -E 'submitJob\(|JobEngine::instance\(\)\.submit' -- tests` |
| 同一种中止在 3 个测试文件里出现过（12-09 夜查日志） | `master` `e1808321` 的 Tier 1：`tests/test_classification_task_center.cpp`、`tests/test_agent_workflow_executor.cpp`、`tests/test_trace_chain_8.cpp` |
| `master` `2ce21996` 的 Tier 1 只失败分类取消用例（10,781 个里） | run `47751493057`，Tier 1 job `146405105620` |
| `JobEngine::shutdown()` 带时限地等 worker 退出，超时放弃 | `src/jobs/job_engine.h:304`（默认 5000 ms）、`src/jobs/job_engine.cpp:318-341` |
| `Catch2WithMain` 在 `tests/CMakeLists.txt` 出现 834 次；`sicnu_add_test()` 定义在 `:126-158` | `tests/CMakeLists.txt` |

**假设 H1**：用例返回后，分离的 worker 线程仍在收尾，进程随即 `exit()`，静态析构与它竞争，
glibc 检出堆损坏并 abort。Task 1 的调用栈决定 H1 成立与否。

12-09 夜补充：Tier 2 在**另一个单例**（`RsScanPool`）上抓到了同一类机制的 ASan 栈（见文末实施记录）。
它是旁证，不是这条用例的直接证据。

---

## Task 1：复现并抓栈

在 Linux 主机上做（失败发生在 Linux GCC 的 Tier 1）。Windows 上的尝试见文末「实施记录」：
`../exp-rs-issues-20261206/build-dev` 里有现成的二进制，但构建树没有第一方代码的 PDB，
而且未打补丁的二进制循环 300 次也没有复现。

**Step 1: 建 worktree，只构建这一个测试目标**

```bash
cd /path/to/projects
git -C exp-rs fetch origin --prune
git -C exp-rs worktree add ../exp-rs-ci-gate -b track/ci-gate-trust-202612 origin/master
cd ../exp-rs-ci-gate
cmake --preset dev-default
cmake --build build-dev -j2 --target test_classification_task_center
```

期望：构建成功，没有 `error` 行。`build-dev` 是全新目录，首次配置和构建 qgis_core 依赖需要数小时，
并行度保持 `-j2`。

**Step 2: 定位二进制并循环运行**

```bash
BIN=$(find build-dev -name 'test_classification_task_center' -type f | head -1); echo "$BIN"
export QT_QPA_PLATFORM=offscreen
ctest --test-dir build-dev -R "Classification Task Center keeps cancellation running until its worker exits" \
      --repeat until-fail:300
```

期望二选一：
- 输出含 `Subprocess aborted` 或 `malloc():` 且 `Test #... FAILED`：复现成功，进入 Step 3。
- `100% tests passed`：本机复现率低于 CI。改为单核制造抢占后重跑：

```bash
taskset -c 0 ctest --test-dir build-dev \
  -R "Classification Task Center keeps cancellation running until its worker exits" --repeat until-fail:300
```

**Step 3: 在 gdb 里抓全部线程的栈**

```bash
mkdir -p flake-evidence
for i in $(seq 200); do
  taskset -c 0 gdb -q -batch -ex run -ex "thread apply all bt" --args "$BIN" \
      "Classification Task Center keeps cancellation running until its worker exits" \
      > "flake-evidence/run-$i.log" 2>&1
  if grep -q -E "SIGABRT|SIGSEGV|Program terminated" "flake-evidence/run-$i.log"; then
    echo "reproduced on iteration $i"; break
  fi
  rm -f "flake-evidence/run-$i.log"
done
```

期望：目录里留下一个日志，含 `Program received signal SIGABRT` 和每个线程的 `#0 ... #N` 栈。
把文件改名为 `flake-evidence/backtrace.txt`，提交进分支（它是证据，不进 `src/`）。

**Step 4: 按栈分支（必须写进 `REVIEW_LOG.md`）**

| 栈里看到 | 结论 | 走向 |
|---|---|---|
| worker 线程在 `workerLoop` / `runOperatorJob` 收尾或 TaskCenter 通知中，main 线程在 `exit` 或静态析构里 | H1 成立 | Task 2、Task 3，然后 Task 4 |
| 堆损坏发生在 `JobEngine` 内部的容器修改（取消与完成同时发生） | 生产缺陷 | 另开 issue 贴栈，在引擎里修；Task 2、3 作为纵深防御保留；修完后回到 Task 4 |
| 200 次都没抓到 | 证据不足 | 仍然执行 Task 2、3（它们在结构上消除了已知窗口），以 G0 验收，并在 REVIEW_LOG 写明「未复现」 |

**提交**：`test(ci): capture the Task Center teardown abort backtrace`

---

## Task 2：把收尾监听器接进出问题的测试文件

**Step 1: 加一行 include**

文件：`tests/test_classification_task_center.cpp`，第 10 行 `#include "support/bounded_wait.h"` 之后。

```cpp
#include "support/task_center_lifecycle.h"
```

**Step 2: 重新构建并重复运行**

```bash
cmake --build build-dev -j2 --target test_classification_task_center
taskset -c 0 ctest --test-dir build-dev \
  -R "Classification Task Center keeps cancellation running until its worker exits" --repeat until-fail:300
ctest --test-dir build-dev -R "Classification Task Center" -j1
```

期望：第一条 `100% tests passed, 0 tests failed out of 300`；第二条全部通过
（同文件的 6 个用例都要过，确认 `testRunEnded` 的关停没有破坏别的用例）。

**提交**：`test(classification): shut TaskCenter down at run end`

---

## Task 3：把监听器扩到其余提交作业的测试

> 这一节在 2026-12-09 按实验重写过。原写法不生效，且即使生效也不该用。**尚未实施。**

**为什么不能全局接线。** 用一个最小工程在 CMake 3.29.3 上实测：

| 写法 | 结果 |
|---|---|
| 在 `tests/` 里 `set_property(TARGET Catch2::Catch2WithMain APPEND PROPERTY INTERFACE_LINK_LIBRARIES sicnu_test_lifecycle)`，对象库用普通名字 | 三个消费者全部 `LNK2001`，对象没有被链进去。CMake 配置不报错 |
| 同一行写到定义 Catch2 的目录作用域（根 `CMakeLists.txt`，`FetchContent_MakeAvailable(Catch2)` 在 `:989`） | 同样失败 |
| 值改成 `"$<TARGET_OBJECTS:sicnu_test_lifecycle>"` | 写在 `tests/` 或根作用域都生效，三个消费者都链到了对象 |

前两种失败是静默的：配置成功，没有任何测试拿到监听器。第三种能生效，但不能用在
`Catch2::Catch2WithMain` 上，因为 `tests/CMakeLists.txt` 里有一批**有意保持轻量**的目标：
`sicnu_add_io_test`（`:176`，注释写明「no Qt, no QGIS」）、SDK 测试、fuzz 目标、
`test_platform_portability`（`:542`）等，`:26` 的注释写明它们「只链接 Catch2::Catch2WithMain」。
监听器引用 `TaskCenter::instance()`，全局接线会把 `sicnu_processing` 和整条 Qt/QGIS/GDAL 依赖拖给它们。

修订后的做法是两步，都要在有完整构建树的环境里做：每个被改的可执行文件要重新链接才算验证。

**Step 1: 生成候选清单**

```bash
cd <worktree>
for f in $(git grep -l -E "submitJob\(|JobEngine::instance\(\)\.submit|shutdownForTests\(|waitUntilIdleForTests\(" \
            -- 'tests/*.cpp' 'tests/support/*.h' 'tests/support/*.cpp'); do
  git grep -q "task_center_lifecycle.h" -- "$f" || echo "$f"
done | tee task_center_lifecycle_candidates.txt
```

2026-12-09 在 origin/master 上得到 60 个文件，其中含 `test_obia_task_center.cpp`、
`test_job_engine.cpp`、`test_r27_t02_job_engine.cpp`、`test_execution_plane_7.cpp` 等。

**Step 2: 逐个加 include 并分类。** 每个文件加 `#include "support/task_center_lifecycle.h"`，然后归入三类：

| 类别 | 判据 | 处理 |
|---|---|---|
| A | 包含 `TEST_CASE`，由 `Catch2::Catch2WithMain` 链接，且引用 `TaskCenter::instance()` | 加 include，重新链接，跑一遍该可执行文件的全部用例 |
| B | 只用 `JobEngine`，不引用 `TaskCenter` | 先确认链接通过；若出现 `TaskCenter` 未解析符号，把目标加进 Step 3 的允许清单并写明原因 |
| C | 不是 Catch2 用例（`benchmark_*.cpp`、独立的 `main`） | 不改，记入允许清单 |

`benchmark_quality7.cpp`、`benchmark_scale8.cpp`、`test_execution_benchmarks.cpp` 从名字看属于 C 类，执行时以文件内容为准。

**Step 3: 加一道漂移门禁，防止回流。** 新文件 `tests/test_task_center_lifecycle_gate.cpp`：

```cpp
#include <catch2/catch_test_macros.hpp>
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <string>

namespace
{

// Touching the engine's lifecycle from a test leaves detached workers that
// can still be unwinding when the one-case-per-process exit (#1414) starts
// static destruction. Such a file must include the run-end shutdown listener.
const QRegularExpression kEngineLifecycle(
    QStringLiteral( R"(submitJob\(|JobEngine::instance\(\)\.submit|shutdownForTests\(|waitUntilIdleForTests\()" ) );
const QRegularExpression kCatch2Case( QStringLiteral( R"(\bTEST_CASE\s*\()" ) );

QStringList offenders( const QString &testsRoot, const QSet<QString> &allowed )
{
    QStringList result;
    QDirIterator it( testsRoot, { "*.cpp", "*.h" }, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories );
    while ( it.hasNext() )
    {
        const QString path = it.next();
        QFile file( path );
        if ( !file.open( QIODevice::ReadOnly ) )
            continue;
        const QString text = QString::fromUtf8( file.readAll() );
        if ( !text.contains( kEngineLifecycle ) || !text.contains( kCatch2Case ) )
            continue;
        if ( text.contains( QStringLiteral( "task_center_lifecycle.h" ) ) )
            continue;
        const QString relative = QDir( testsRoot ).relativeFilePath( path );
        if ( !allowed.contains( relative ) )
            result << relative;
    }
    return result;
}

} // namespace

TEST_CASE( "every Catch2 test that drives the engine shuts TaskCenter down at run end", "[gate][taskcenter]" )
{
    const QString testsRoot = QString( CMAKE_SOURCE_DIR ) + "/tests";
    QSet<QString> allowed;
    QFile allowlist( testsRoot + "/task_center_lifecycle_allowlist.txt" );
    if ( allowlist.open( QIODevice::ReadOnly ) )
        for ( const QByteArray &line : allowlist.readAll().split( '\n' ) )
        {
            // "<path> # <reason>": the reason is for humans, only the path is matched.
            const QString entry = QString::fromUtf8( line ).section( '#', 0, 0 ).trimmed();
            if ( !entry.isEmpty() )
                allowed << entry;
        }

    const QStringList missing = offenders( testsRoot, allowed );
    INFO( "add #include \"support/task_center_lifecycle.h\" or list the file with a reason:\n"
          << missing.join( '\n' ).toStdString() );
    REQUIRE( missing.isEmpty() );
}
```

`CMAKE_SOURCE_DIR` 由 `sicnu_add_test()` 提供；用 `sicnu_add_test( test_task_center_lifecycle_gate )` 注册。
`tests/task_center_lifecycle_allowlist.txt` 的初始内容是 Step 2 里 B、C 两类文件，每行「路径 # 原因」。

**Step 4: 验证。** 每个改过的可执行文件重新链接并全量跑过；门禁用例先红（列出 60 个文件）后绿。
**提交**：`test(support): shut TaskCenter down at run end in every engine-driving test` 和
`test(gate): require the TaskCenter run-end shutdown in engine-driving tests`

## Task 4：把修法放进 #2266，而不是另开 PR

> **2026-12-09 夜更新：本任务已被 PR #2325 取代，下面的步骤留作备查。**
> 用户指示「提交PR」，修复从 track 分支单独向 master 提了 PR #2325（含交接记录），没有放进 #2266 的分支。
> `git merge-tree` 实测两边合并无冲突，#2325 合入后 #2266 不需要 cherry-pick。

#2266 排在落地顺序第一位，它自己就在修 CI。把 Task 2 的提交放到它的分支上，省一轮完整 CI（Task 3 完成后再追加）。

**Step 1: 在该分支的 worktree 上应用两个提交**

```bash
git -C exp-rs fetch origin
git -C exp-rs fetch origin zcode/foundation-ci-green-and-new-code-review-202612:refs/remotes/origin/zcode/foundation-ci-green-and-new-code-review-202612
git -C exp-rs worktree add ../exp-rs-pr-2266 -B zcode/foundation-ci-green-and-new-code-review-202612 origin/zcode/foundation-ci-green-and-new-code-review-202612
cd ../exp-rs-pr-2266
git cherry-pick <Task2-sha>
```

期望：无冲突。#2266 也改了 `tests/test_classification_task_center.cpp`（+30/−4），
冲突只可能出现在 include 区，保留双方即可。

**Step 2: 推送并等检查（需要你批准推送）**

```bash
git push origin zcode/foundation-ci-green-and-new-code-review-202612
gh pr checks 2266 --watch
```

期望：三个必需上下文全部 `pass`：Tier 1、Tier 2、Tier 3。
`gh` 在本机偶发 EOF，失败就用循环重试 4 次，不要换命令。

如果 Tier 1 又在同一用例中止：Task 1 的栈不对，回到 Task 1 Step 4 的第二行。

**Step 3: 合入（需要你批准；走正常路径，不解除保护）**

```bash
gh pr merge 2266 --merge
```

期望：命令成功，分支保护没有报错。**这次合入之后不再临时解除保护**（路线图 D5）。

---

## Task 5：按顺序落地其余 8 个 PR

**落地顺序与依据**

| 序 | PR | 规模 | 依据 |
|---|---|---|---|
| 1 | #2266 | +1700 / −389 | 已在 Task 4 合入 |
| 2 | #2263 | +1211 / −124 | 栈底，无依赖。12-09 晚 `mergeStateStatus=CLEAN` 但没有 CI 记录，落地前先跑一轮 |
| 3 | #2262 | +14945 / −1016 | 与 #2263、#2264 是一组堆叠 PR，README 写明「#2262–#2264 优先合入」 |
| 4 | #2264 | +17698 / −1848，680 文件 | 栈顶；拆不拆由你定（D1），默认不拆。同样没有 CI 记录 |
| 5 | #2265 | +519 / −190，18 文件 | OCR 委托审查出口门禁（`fix/ocr-delegate-egress-20261208`），独立 |
| 6 | #2267 | +4620 / −62 | 平台能力二期，独立 |
| 7 | #2268 | +1675 / −378 | Pi SDK 1.8.0。与 #2262 都改 `pi/mcp_bridge.ts`，所以排在 #2262 之后 |
| 8 | #2324 | +749 / −12 | Pi P4/P5，README 写明依赖 #2268 |
| 9 | #2323 | +5256 / −88 | 产物管理二期。与 #2268 都改 `agent_copilot_dock_widget.cpp`，排最后 |

每个 PR 重复下面的流程：

```bash
gh pr view <N> --json mergeable,mergeStateStatus,statusCheckRollup
```

- `mergeable` 为 `CONFLICTING`：把分支取到本地 rebase 后强推（需要你批准强推）：

  ```bash
  git fetch origin pull/<N>/head:pr-<N>
  git worktree add ../exp-rs-pr-<N> pr-<N>
  git -C ../exp-rs-pr-<N> rebase origin/master
  git -C ../exp-rs-pr-<N> push --force-with-lease origin pr-<N>:<PR 的分支名>
  ```

- 检查还在跑或尚未触发：等待。`gh pr checks <N> --watch`。
- 某个必需检查失败：先判断是不是已知抖动。

  ```bash
  gh run view <run-id> --log-failed | grep -E "Subprocess aborted|FAILED|Test +#"
  ```

  - 是 `Subprocess aborted` 一族：`gh run rerun <run-id> --failed`，最多 2 次。
  - 同一个用例失败 2 次，或者不是抖动：这不是抖动，在 PR 里修，修完再推。
- 三个必需上下文都绿：`gh pr merge <N> --merge`（需要你批准）。

每合入一个，把其余 PR 的 `mergeable` 重新看一遍。

**完成标准**：`gh pr list --state open` 输出为空，或每个未合入的 PR 有一条写明原因的关闭评论。

---

## Task 6：把门禁纪律写下来

新文件 `docs/agents/ci-gate.md`：

```markdown
# CI 门禁纪律

- master 的三个必需检查必须真绿才能合入。不临时解除分支保护，不用 `--admin`。
- 必需检查失败时：`Subprocess aborted` 一族允许 `gh run rerun <run-id> --failed`，最多 2 次。
  同一个用例失败 2 次就不是抖动，先修再合。
- 驱动引擎的测试（提交作业、`shutdownForTests()`、`waitUntilIdleForTests()`）必须包含
  `support/task_center_lifecycle.h`；`tests/test_task_center_lifecycle_gate.cpp` 会拦住遗漏。
  不要把监听器全局挂到 `Catch2::Catch2WithMain` 上：轻量测试有意只链接 Catch2。
- 抓抖动栈的方法见 `docs/superpowers/plans/2026-12-09-ci-gate-trust.md` Task 1。
- 描述符或 surface schema 变更后重生成 `tests/surface_diff_snapshot.json`（目标 `surface_snapshot_regen`）
  和 `data/processing/algorithm_meta/capability/*.json`。
```

并在 `CLAUDE.md` 的 `## Agent skills` 一节加一行指向它。
注意：主工作树的 `CLAUDE.md` 有你未提交的本地修改，这一步在 worktree 里基于 `origin/master` 做，
合入时你会遇到一次冲突，保留你的本地内容再加这一行。

**提交**：`docs(agents): record the CI gate discipline`

---

## Task 7（可选，不阻塞 G0）：让中止在 CI 日志里自带分类

`.github/workflows/ci.yml` 的 `Execute Fast CTest Suite` 步骤改为把输出同时落盘，
失败时调用仓库已有的 `scripts/ci/diagnose_flake.ps1`：

```yaml
        - name: Flake triage (classification only; never turns a failure into a pass)
          if: failure()
          shell: pwsh
          run: ./scripts/ci/diagnose_flake.ps1 -FailLog ctest-tier1.log -Json
```

ctest 那一步的 `run:` 改为：

```bash
set -o pipefail
ctest --test-dir build -LE "SLOW|LONG_RUN|tier=platform" -j4 --output-on-failure 2>&1 | tee ctest-tier1.log
```

期望：失败时步骤日志末尾多出一段形状分类（A/B/C/D），步骤结论仍是失败。

**提交**：`ci(triage): classify Tier 1 aborts from the ctest log`

---

## 实施记录（2026-12-09）

**已完成：Task 2，本地验证通过。** 提交 `70890865`，分支 `track/ci-gate-trust-202612`，
worktree `../exp-rs-ci-gate`（基于 `origin/master` `2ce21996`）。12-09 夜随 PR #2325 推送并提交，见本节末尾的补充。

验证方法：本机没有针对 origin/master 的构建树，唯一完整的构建在 `../exp-rs-issues-20261206/build-dev`
（分支 `track/issues-all-20261207`，1,309 个测试程序）。不改那棵构建树，而是取出它给
`test_classification_task_center` 用的原始编译命令和链接输入，只重编改过的这一个文件，重链接到临时目录。

| 检查 | 结果 |
|---|---|
| 用原树的真实编译选项编译改后的文件并重链接 | 通过（编译加链接共 52 秒） |
| 可执行文件里有没有监听器 | 补丁版含 `TaskCenterLifecycle` 的 RTTI 和 Catch2 注册对象，原版没有 |
| 6 个用例全跑 | 6/6 通过 |
| 出问题的用例循环 300 次（补丁版） | 0 失败 |
| 同一循环（未打补丁的原版） | 0 失败 |

最后一行是这次验证的边界：**Windows 上没有复现中止**。这里能证明的是「监听器已接入，且不破坏任何用例」，
不能证明「它修好了 CI」。修复是否成立要看 Linux 的 Tier 1。

**没有做到的**

- Task 1 的抓栈：构建树里没有第一方代码的 PDB，`cdb` 无法按函数名下断点。
- Task 3：原写法不生效，而且会波及轻量测试，已改写（见上），没有实施。
- 另外两个中止过的文件（`tests/test_agent_workflow_executor.cpp`、`tests/test_trace_chain_8.cpp`）没有加监听器。

**顺带查清的事实**

- `TaskCenter::instance()` 是函数内静态对象（`src/processing/framework/task_center.cpp:401`），只有析构时才调
  `shutdown()`；`JobEngine::instance()` 是不析构的单例（`src/jobs/job_engine.cpp:182-192`）。
  所以未打补丁的进程里，没有任何东西在 `exit()` 之前等分离的 worker。
- `TaskCenter` 的代码静态链接进测试程序（不在 `sicnu_processing.dll` 的导入表里），其余第一方库多数是 DLL。
- PR #2266 提交信息里的 `#3656`、第三波 README 里的 `#5807` 不是本仓库的 issue 编号
  （issue 目前到 #2322），是 ctest 的用例序号。`#3656` 已对日志确认：`master` 12-07 那次 ctest 里它就是分类取消用例；
  `#5807` 没有核对。不要在提交信息里当 issue 引用。
- 这台 Windows 机器的 `cdb`（10.0.22621.755）带 `-g` 时，`-c` / `-cf` 的启动命令不会执行；要用 `-G -c "…"`。
- 给 `Catch2::Catch2WithMain` 追加对象库的三种写法和结果见 Task 3 开头的表。

**2026-12-09 夜补充：已随 PR #2325 提交**

用户指示「提交PR」。修复没有按 Task 4 放进 #2266 的分支，而是从 track 分支单独向 master 提了
[PR #2325](https://github.com/WindWang2/exp-rs/pull/2325)：2 个提交（`70890865` 修复，`782a6f74` 交接记录），
2 个文件，+142 行。提交前读了 #2266 那次运行和 `master` 最近三次推送的 Tier 1 / Tier 2 日志，
结论同样写进了 `agent.md`：

| master | Tier 1 | Tier 2（Debug + ASan/UBSan） |
|---|---|---|
| `54460431`（12-04） | 通过 | 失败 1 个：`test_d16_temporal_phenology_e2e` |
| `e1808321`（12-05） | 失败 7 个：3 个中止，4 个漂移门禁 | 失败 4 个：同样是那 4 个漂移门禁 |
| `2ce21996`（12-07） | 失败 1 个：分类取消用例 | 取消，没有结论 |

- **覆盖范围比原先以为的窄。** 同一种中止（断言全过之后 `malloc(): unaligned fastbin chunk detected`）在 12-05 那次
  还出现在 `tests/test_agent_workflow_executor.cpp` 和 `tests/test_trace_chain_8.cpp`。PR #2325 只覆盖分类文件。
  Task 3 的候选清单是按 `submitJob(` 这类直接调用筛的，不全：`test_agent_workflow_executor.cpp` 经
  `AgentWorkflowExecutor` 间接提交，没筛进来，却真的中止过。清单要改成「所有经过引擎的测试」，做法待定。
- **同类机制有了栈，但不是这条用例的。** #2266 那次运行的 Tier 2 在它自己新增的 `tests/test_dialog_wave3_pool_marshal.cpp`
  里报 heap-use-after-free：`exit()` 静态析构 `RsScanPool` 时，`m_ownerActiveGeneration`、`m_canceled`、`m_canceledMutex`
  先于 `m_pool` 销毁（`m_pool` 声明在最前，最后才析构，析构才等线程），还在跑的体检线程调 `isStale()` 去读它们。
  这是产品缺陷，已单独修：PR #2326（分支 `track/rsscanpool-exit-uaf-202612`，提交 `f43f5fd9`）。
- 同一次 Tier 2 的另一个失败是 `tests/test_r18_c_progress_units.cpp:284`（`CHECK` 得到 `5 == 4`），`master` 上就有，原因没有查。

查日志的办法：`gh run view <run> --json jobs` 取 job 号，`gh api repos/WindWang2/exp-rs/actions/jobs/<job>/logs`
下载整份日志（Tier 1 / Tier 2 各约 18 MB，一分钟），搜 `The following tests FAILED`。
脚本在 `%TEMP%\exp-rs-ci-gate\`（`search_ci_log.py`、`show_lines.py`）。

**2026-12-10 补充：CI 两轮的结果，Task 1 换了做法**

详细记录在根目录 `agent.md` 的「2026-12-10 现状」一节。要点：

- #2325 第一轮（run `48334260562`，head `782a6f74`）：Tier 1 失败 2 个，都是 `All tests passed` 之后 SIGSEGV
  （`test_agent_workflow_executor`、`test_georef_match_task_center` 各一条）。后者本来就带监听器，所以 **Task 2 的监听器
  不是这一族的完整修复**。分类取消用例这轮通过，但这是概率性的，不能当作修好。
- Task 1（抓栈）在本机走不通：Windows 上相关用例各循环 600 次，0 次崩溃；Linux 全量构建完成后，原始顺序 4×300、
  带报告器顺序 4×300、四路并行 4×1000，共 6,400 次也全部通过。改成在 CI 上抓：
  Catch2 3.7 只在用例体执行期间挂信号处理，`testRunEnded()` 和 `exit()` 阶段没有保护、也不打印任何东西。
  `f4204009` 给 Linux 的每个测试程序挂了崩溃报告器（`tests/support/teardown_crash_report.{h,cpp}`），
  这两个阶段崩溃时打印线程、出错地址、调用栈和函数名。
- **`f4204009` 自己的错**：对别名目标 `Catch2::Catch2WithMain` 调 `set_property`，CI 的 CMake 3.28.3 在配置阶段就拒绝
  （run `48456048952`）。本机 WSL 是 4.5.1，4.5 才接受这种写法。修正 `8dde4a05` 是另一个会话推到分支上的，
  和我本地的修正相同；并用官方 3.28.3 二进制验证了分支上这份文件：已提交的写法复现同一条报错，改后配置、构建、三个轻量测试都通过。
- 退出路径只读审查（`0b9fa56d`）把最强假设缩到：`JobEngine` worker 先发布 `m_liveWorkers == 0`，
  之后才完成线程/TLS 析构；`shutdown()` 只等计数器，`exit()` 可能与线程收尾竞争。agent 另有「失败路径早退、
  coordinator checkpoint 尾部仍在跑」的独立假设。都还是假设，等 `[test-crash]` 的线程标签和栈分流。
- JobEngine worker 退出竞态已在独立 worktree `../exp-rs-jobengine-exit`（分支 `track/jobengine-worker-exit-202612`）
  本地红绿验证：保留 joinable 句柄，counter 归零后 join 到 TLS 析构完成，超时才 detach；新增 TLS 门控回归测试。
  Windows / Linux 都是旧实现失败、修后完整 5 用例 35 断言通过、新用例 100 次 0 失败；换上修复后 4 条历史崩溃用例各 300 次也全部通过。尚未提交、推送或提 PR。
- `tests/test_r18_c_progress_units.cpp:284` 的 `5 == 4` 查清了，是测试的竞态，不是产品缺陷，修复 `784c39d2`。
- #2326 重跑后 Tier 1 通过；Tier 2 写这份记录时还在跑。
- Task 3、Task 4 以后的任务没有动。

## 验收

- **G0**：9 次合入会在 master 上触发 9 次 push 运行。其中任意连续 3 次 Tier 1 首跑全绿即达成；
  用 `gh run list --branch master --workflow "<CI 工作流名>" --limit 10` 核对。
- **G1**：`gh pr list --state open` 为空或有理由的关闭。
- 门禁恢复信息量的直接证据：G0 之后第一次有 PR 因为真实失败被拦下（而不是靠人读日志）。

## 延后项（写下来，本计划不做）

- **`JobEngine` 的退出钩子**：在引擎里注册 `atexit` 关停。`atexit` 只对「注册之后构造的静态对象」
  保证顺序，窗口缩小但不消除，而且会改变生产退出路径。等 Task 1 的栈证明需要它再做。
- **`waitUntilIdleForTests()` 超时静默返回**（`job_engine.cpp:742-743`）：它返回 `void`，调用方无法知道
  没等到。改成返回 `bool` 会牵动全部调用点，归入 Phase 1 的单独 issue。
- **同进程多用例的状态污染**：未复现，见路线图 §5 非目标。

## 自查

- 覆盖：G0（Task 1–4、Task 6）、G1（Task 4–5）、纪律（Task 6）、可观测性（Task 7）。
- 占位符：`<N>`、`<run-id>`、`<Task2-sha>` 是执行时才存在的值，不是未写完的内容。
- 类型一致：`tests/support/task_center_lifecycle.h` 定义 `sicnu::test::TaskCenterLifecycle`，
  Task 2、Task 3、Task 6 引用的都是这个头文件。
