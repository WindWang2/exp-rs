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

## D-5 · 集合 S 中 docs/ 说明文件（6 个）与 .agents/.claude/AGENTS.md/agent.md/review 等非编译文件

这些文件不进任何编译目标（compile_commands.json 无对应记录）；L1 的"每个文件都被某个目标编译过"对它们天然以"非编译文件"类目满足——在 BASELINE.md 的映射表中单列并标注 not-compiled（文档/清单），不构造人工目标。
