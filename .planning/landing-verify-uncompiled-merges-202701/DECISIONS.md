# DECISIONS — landing-verify-uncompiled-merges-202701

Unattended 模式：每个被采纳的决策在此记录（选项 + 采纳理由）。

## D-1 · worktree 基点取当前 origin/master（5dcd616996），非 GOAL 捕获时的 6d6d8ddb9

- **背景**：GOAL 捕获后 origin/master 前进了 4 个提交（#3052、#3053 合入）。runbook 第 1 步要求 `git worktree add … origin/master`。
- **选项**：(a) 基于当前 origin/master `5dcd616996`；(b) 基于 GOAL 捕获 SHA `6d6d8ddb9`。
- **采纳**：(a)。runbook 逐字要求 origin/master；集合 S 的基点 `96a3e27ff^1` 与两条目标 PR 的意图不受影响；(b) 会立刻需要 rebase。
- **影响**：#3052/#3053 的改动不在集合 S 也不在本 track 的修复范围（它们有各自的 track），若其与集合 S 冲突按 rebase 规则处理。

## D-2 · 分层标签普查口径：违规 = 显式登记的 `TIMEOUT ≥ 300` 且生效标签含 FAST

- **背景**：`sicnu_add_test`/`sicnu_discover_tests` 在调用者未传 TIMEOUT 时注入默认 300（挂起止损，#2355）、未传 LABELS 时注入默认 FAST。若把默认注入也算违规，普查得 1176 条，等于把整个 tier-1 信号 lane 翻成 SLOW。
- **选项**：(a) 只算显式 TIMEOUT ≥ 300（普查 184 条）；(b) 按生效属性算（1176 条）。
- **采纳**：(a)。依据：`tests/CMakeLists.txt` 内注释明示默认 300 "only lands on FAST-tier cases whose budget is seconds"——默认值是设计内的挂起止损，不是"登记"；GOAL 的完成标准用语是"登记"（registration）；Autonomy default #2 的"改标 SLOW"对象是登记项。附带裁决：修复落在实际书写显式 TIMEOUT 的 `sicnu_add_test`/`sicnu_discover_tests` 行（GOAL 写 scope 里点名 "set_tests_properties 行" 是按预期机制描述，实际违规面在注册行；两处是同一语义编辑，取改动面最小者）。
- **影响**：184 行 `tests/CMakeLists.txt` 注册行补/改 `LABELS SLOW`；TIMEOUT 数值与其余内容不动。

## D-3 · affected_targets.py 的映射来源与失败语义（R6 前定稿）

- **映射**：源文件 → 目标以 `compile_commands.json` 的 `file→output→CMakeFiles/<t>.dir/` 为准（全量验证过的规则）；头文件 → 目标以 `ninja -t deps` 全量输出的反向映射为准（deps 块 `<output>: #deps N` + 依赖行）。
- **失败语义**：compile_commands.json 缺失/不可解析/推导中途出错 → 打印原因并以非 0 退出（门禁据此使构建步 FAIL）；**绝不**静默回退到默认消费者清单。
- **头文件查不到**：记 `unresolved` 清单（stderr），并把同名 `.cpp` 所属目标并入受影响集合（Autonomy default #2）。
- **改动文件取法**：与 `check_source_pin_impact.py::changed_files` 一致（status porcelain ∪ diff --name-only，rename 取目标侧、去引号）；`--since <提交>` 映射为 `git diff --name-only <提交>` 并集工作树状态。

## D-4 · 默认消费者清单保留为 local-gate.sh 常量

GOAL Autonomy default #1 明示"原样保留"。L3 只改构建步的目标**来源**（常量 ∪ 推导），不改其余步骤语义。

## D-5 · L1 构建策略：`-k 0` 一次 harvest 全部独立编译错误；ccache 全 miss 是既定环境事实

- **背景**：本 host ccache 配置 `base_dir` 为空（`ccache -p` 实测），跨 worktree 的缓存共享不成立（AGENTS.md 的预期与实测相反：20 秒窗口 hits delta=0，全部 miss）。空构建树 + 全 miss + `-j2` + host 负载 12 → 4803 步构建预计数小时。AGENTS.md 未设 base_dir 属环境事实，本 track 不改全局 ccache 配置。
- **裁决**：(a) 构建加 `-k 0`（keep-going）：一次通过暴露全部独立编译错误，避免逐错重启（每轮 ninja 依赖式续跑，已完成步骤不重做）；逐条修复后重跑直至退出码 0。(b) 接受构建墙钟时长跨多个 90 分钟窗口——同一"批"在 ninja 增量语义下连续，资源日志持续记录。build 进程重启不重做已完成 TU（ccache 本地 miss 但 ninja 记账 .o 已在）。
- **影响**：EVIDENCE.md 记录每次 build 调用的退出码与错误 harvest 数。

## D-6 · 集合 S 中 docs/ 说明文件（6 个）与 .agents/.claude/AGENTS.md/agent.md/review 等非编译文件

这些文件不进任何编译目标（compile_commands.json 无对应记录）；L1 的"每个文件都被某个目标编译过"对它们天然以"非编译文件"类目满足——在 BASELINE.md 的映射表中单列并标注 not-compiled（文档/清单），不构造人工目标。
## D-7 · .ts 再生成回到 canonical `-no-obsolete`（作废初版"保留 vanished"的裁决）

- **初版裁决（已被否决）**：不带 `-no-obsolete`，把 3 条 stale 条目保留为 `<translation type="vanished">`，以使 gate 7 的 diff "纯新增"。
- **否决机制（L2 实测）**：`test_i18n` 的完备性 oracle `CHECK( unfinished == 0 )` 把**任何** `type=` 属性（含 vanished）计为未完成——保留 vanished 使该 oracle 必红（探针 pass-leg 实测失败）。该 oracle 是仓库的权威稳态声明；checker 注释同样明示 "-no-obsolete will drop them on the next update" 是预期流程。
- **裁决修正**：回到仓库 canonical `sicnu_i18n_update` 流程（带 `-no-obsolete`）。3 条死源条目（其源字符串已不在代码中）连同其译文随流程清除——"不改动既有译文"指存活字符串的译文，三者不是。checker 仍 PASS（unfinished=0, new=0）；`test_i18n` 3/3 通过。PR_BODY 在 gate 7 处如实声明这 3 处删除及其机制。
- **附带修正**：L2 首轮对 test_i18n 的选择器（子串 `test_i18n`）实际只命中 migrated-translations 用例而漏跑完备性用例——复跑改用全部用例名选择，两例均已裁决。

## D-8 · 预建父提交基点工作树（`../exp-rs-landing-base-96a3e27ff`，detached @ `bf9990b1`）

- **背景**：L2 的 baseline-red 裁决要求在父提交临时工作树上重建同一测试目标并比对失败输出。两个候选基点：`bf9990b1`（#3050 之前）与 `96a3e27ff`（#3051 之前，含 #3050）。
- **采纳**：先建 `bf9990b1`（detached）并完整构建 37 目标闭包（后台，与主构建并行，各自 -j2 并受资源守卫监控）；如需 #3051 基点（test_workspace_services 的裁决），在同一工作树 `git checkout 96a3e27ff` 后增量重建。把 L2 的潜在关键路径提前消化。
- **清理**：GOAL 规则——结束后 `git worktree remove`（不带 --force）。
- **附注**：拦截实验工作树以 `--detach <track HEAD>` 建立而非分支检出——git 拒绝把同一分支检出到两个工作树（首次尝试 `git worktree add ../exp-rs-gate-probe-a1b2c3d zcode/landing-verify-...` 失败，exit 128）。detached 检出同一提交满足"临时工作树"语义。

## D-9 · 门禁构建步自举的实现形态（L3）

- **DEFAULT_CONSUMERS 常量**：保留在 `scripts/local-gate.sh`（原 12 目标清单逐字保留），`affected_targets.py` 从该文件解析常量——单一事实源，两侧不可能漂移（替代双清单同步方案）。
- **构建步目标来源**：`--targets` 显式覆盖 > 派生（默认消费者 ∪ 推导目标）> 派生失败 → 构建步 FAIL（fail-closed，绝不静默回退）。`--full` 语义不变。
- **失败透传**：脚本退出码与 stderr 原因逐字进入门禁输出（自测 6c 锁定）。


## D-11 · gate-4 的 `test_workspace_services::` 字面选择器 0 匹配（既有家族无 TEST_PREFIX）

- **背景**：GOAL Completion gate 4 写 `ctest -N -R 'test_workspace_services::'` ≥ 1；实测 0——该既有家族经 `sicnu_add_test` 注册且无 `TEST_PREFIX`，用例按 Catch2 英文标题注册（`::` 约定只约束"新增测试目标登记"）。
- **裁决**：不改既有家族注册（会破坏外部 `-R` 消费者）；以等价用例名选择器验收——`ctest -N -R "failed document restore keeps the previous governed rows"` = 1；`test_workspace_services` 28/28 全绿且含 `keep-me` 用例。偏差在 EVIDENCE gate-4 声明与 PR_BODY 如实记录。

## D-12 · 存活的无编译记录改动源 → fail-closed（审查 #2 R2-02 后的策略）

- **背景**：compile_commands.json 只反映上次 configure 的源集合；配置后新增/重命名的 src 源在旧映射里查不到。初版只对 `tests/` 源 fail-closed，src 源静默略过——正是 #3050 的形态（新 src 文件）。
- **裁决**：存活（磁盘上存在）且无编译记录的改动源（tests/ 或 src/）一律派生失败（exit 1，stderr 列名并提示 reconfigure/register）；已删除的源（磁盘不存在）跳过并留 `deleted` 迹。补救路径 = 门禁自带的 configure 步（或 `cmake --preset linux-dev`）刷新 compile_commands 后重跑。deleted/重命名的边界写进单测（19 例）。

## D-13 · mcp overflowProbe 双平台分支（审查 #2 R2-04）

- **背景**：还原 POSIX 探针修复 Linux 竞态，但撤销了 #3050 的 MSVC 可移植性改动（MSVC 无 POSIX socket 头）。
- **裁决**：`#ifdef _WIN32` 双分支——POSIX 构建用内核级 socket（原评审设计，规避 connect-completion 竞态）；Windows 构建保留 #3050 的 QTcpSocket 形式。两平台意图兼得；Linux 重建 11/11 通过。
