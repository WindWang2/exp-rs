# DECISIONS — foundation-fast-suite-last-mile-202612

> Unattended autonomy：所有"应呈现选项"的场景按 GOAL 授权以决策记录替代提问。每条含：选项、所取默认、依据。

## D-1 构建入口 preset 名

- 选项：(a) 照 GOAL 字面用 `build-dev`；(b) 用 `CMakePresets.json` 实际存在的 `linux-dev`。
- **取 (b)**：`CMakePresets.json` 无 `build-dev` 配置 preset（configure 侧只有 base/linux-dev/win-dev/dev-default/offline-lab/ci-*/sanitizer-debug/release-package）；AGENTS.md §2 与 #2917/#3016 两前序 track 的实际命令均为 `linux-dev`。GOAL 的 `build-dev` 为陈旧名（其"Build entry"还点名了 D-028 这类陈旧路径缺陷，同性质）。

## D-2 Phase 0 时点漂移：#3015 已合入

- GOAL 基线称 open PRs = {#3002, #3015}；Phase 0 实测 `origin/master` = `dec0e3d243`（#3015 的 merge commit），开放 PR 仅剩 #3002。
- 影响：OWNED_BY_OPEN_PR 表只含 #3002；其 100 文件与本 track 写范围交集 = **仅 `.gitignore`**（双方都是追加各自的 whitelist 三行/一节，语义独立；`tests/CMakeLists.txt` 不在 #3002 清单内，GOAL"已知重叠"两句中的 CMakeLists 句对应已合入的 #3015，失效）。
- Mission 覆盖 tripwire：#3002 不触碰本 track 任何被钉文件 → 不满足 ≥50% 覆盖 → 继续。

## D-3 封闭清单第 7 条 = `ci_gate_scripts`；其处置需触碰 `tests/test_ci_gate_scripts.py`

- 事实：#3016 PR_BODY「未通过」表实有 **7 行**；GOAL Mission 表只列了 6 行（第 7 行 `ci_gate_scripts` 未列出，但 GOAL 正文"剩余的 7 条"与 Work package D"其余条目"将其纳入）。
- 选项：(a) 不修（该文件不在 GOAL Write scope 文件清单内）→ 清单第 7 条无处置，违背 Mission 与 Completion gate 5"剩余每条都有归属"的意图；(b) 修（把 Write scope 文件清单读作"点名条目的手段文件 + 清单项处置的必要文件"）。
- **取 (b)**：封闭清单约束的是工作项（清单外失败不处理），不是剥夺清单内条目的处置手段；WP-D 的存在正是为"上文未点名的条目"。触碰范围最小化：仅该过期用例的夹具与断言。此项解释记入 PR_BODY。

## D-4 source-pin #1（llm settings status colors）→ fixed-test

- 选项：(a) fixed-source：补回 `#include "app/design_tokens.h"` + `SicnuUi::Tokens::statusOk( SicnuUi::Tokens::themeIsDark( this ) )`；(b) fixed-test：needle 更新为 #2993 后的新契约。
- **取 (b)**，依据：① #2993（合并入 master，2026-12-27）PR 正文明确写明"改为本地状态色辅助函数（保持 `src/app/design_tokens.h` 原色以兼容 `test_theme_selector_parity`）"——Autonomy default 2 第 2 分支的直接适用；② (a) 会回退 #2993 的解环目标（agent L4 → app_shell L5 向上泄漏 +1 边），并可能触发 #2993 引入的 `scripts/dev/check_module_includes.py` 门禁；③ 实测局部辅助函数与令牌**逐值一致（8/8）**、`llmDialogThemeIsDark` 与 `themeIsDark` 逐字同逻辑——意图（状态色跟踪主题、来自令牌色值）在新机制下完整保留。
- needle 设计（oracle 不弱不弱化）：保留 4 条 hex-npos 反断言与 `m_testInFlight`/`contains(tr("Testing"))` 原断言；把单条机制 needle 换成**双文件同步钉**——主题跟踪契约（palette lightness < 128）+ 四个状态色 RGB 三元组在 dialog 与 `design_tokens.h` 两侧同时存在。这比原 needle 更强（原 needle 钉机制不钉值同步；新 needle 钉值同步，任何一侧单独改色即红）。判定：非"文件存在即通过"式放宽。
- `test_theme_selector_parity` 影响面：其被测对象是 QSS ↔ `design_tokens.h` 同步；本 track 零触碰两侧 → 不受影响（R2 定向复验确认）。

## D-5 source-pin #2（expression line edits）→ fixed-test

- 选项：(a) fixed-source：恢复 `QgsExpressionBuilderWidget::parserError()` 的常真保守桩；(b) fixed-test：needle 更新为 #2908 的真实现。
- **取 (b)**，依据：`632f50d087 2026-12-27 fix(gui): resolve GUI/UI issues #2905-#2912` 中 #2908 写明 "implement QgsExpressionBuilderWidget::parserError() … using QgsExpression::hasParserError()"——有意的真实现替换（晚于测试 3 天）；常真桩是"对一切输入显示解析错误"的死桩，真实现是严格改进；被钉文件在 `src/gui`（本 track 写范围外，源码侧修复不可行）。
- needle 设计：`"parserError() const { return true; }"` → 两针钉真实现（定义行 + `return exp.hasParserError();`）；TEST_CASE 名尾段 "while builder stubs stay conservative" 相应改写，保持前缀 `expression line edits validate`（Completion gate 2 正则依赖）。

## D-6 `test_local_gate_semantics` pass-path → fixed-fixture（沙箱补 git 仓库），`local-gate.sh` 零触碰

- 归因：#2990（`89161e7377`）晚于夹具给 github 步加了 fail-closed（#2975 意图：origin/master 不可得时门禁必须失败而非假装通过）。沙箱不是 git 仓库 → github 步必红。
- 选项：(a) 修 `scripts/local-gate.sh`（如 github 步在非 git 目录降级 not-executed）→ **否**：会弱化真实门禁的 fail-closed 语义，正是 GOAL 对抗审查点名的禁止项；(b) 修夹具：沙箱 `git init` + 初始 commit + `update-ref refs/remotes/origin/master HEAD`，使 github 步的零差断言有真实可比对象。
- **取 (b)**。commit 以 `-c user.email/user.name` 提供身份、`git init -q -b master` 静音；宿主**有**全局 `core.hooksPath`（指向已不存在的 `/home/kevin/projects/exp-rs/.git/hooks`）——git 对缺失 hooksPath 目录的容忍性已实证（临时仓 commit exit 0）；夹具仍显式传 `-c core.hooksPath=<沙箱内空目录>` 隔离宿主钩子状态，使夹具不依赖宿主配置。

## D-7 全图构建与 fast-suite 人口变化

- 构建：照 #3016 实证路线 `cmake --build --preset linux-dev`（全图，-j2；ccache 跨 worktree 共享）。`run_fast_suite.py` 自身不构建，只发现+执行。
- `LABELS FAST` → `LABELS SLOW` 后，`test_local_gate_semantics` 退出 fast suite 人口（`-LE "SLOW|LONG_RUN|tier=platform"`）——与 GOAL"补 LABELS SLOW"指令及 w6b_55 规则一致；其验收由定向 ctest 承担（gate 1）。收尾全量的"failed 减少 1 条"来自转绿+退出人口两个效应，PR_BODY 如实分开表述。

## D-8 翻译新鲜度 = closed-as-passing；find_lupdate() 缺陷 = 已复现 → 修

- 基线复测 PASS（unfinished=0, new=0；tracked 24754 = regenerated 24754）→ #3014 的红已清偿，本 track 无翻译条目可补；`.ts` 零触碰。
- `LUPDATE=/nonexistent/lupdate` → 未捕获 `FileNotFoundError`、exit 1 ≠ 契约 exit 2 → 在写范围（"仅当…被复现时修掉"）内修 `find_lupdate()`：存在性检查缺失时走与"no lupdate findable"相同的环境错误路径。

## D-9 基线全量的 attempt 组成（attempt-1 拒绝 / attempt-2 部分无效 / attempt-3 块级重跑）

- 事实链见 EVIDENCE `FAST_SUITE`：attempt-1 被并发 ctest 写竞态拒绝；attempt-2 的发现 ctest 读到两份被截断的 `*_tests.cmake`（本 track 自己的镜像实验 ctest PID 2750899 从未被杀），注册表在分块执行时比发现名单多 14 条 → chunk 42–66 按错位索引执行（48 漏跑 / 34 标签泄漏 / **4693** 错位——审查 #1 复算修正，原记 4667 漏计了 26 条无空白前导的 Failed/Skipped 行）；chunk 00–41 零错位。
- 选项：(a) 整体重跑（第 3 次全量启动，违背"只跑两次"且 attempt-2 的 0–41 本就有效）；(b) 只重跑受影响块 `--chunks 42-66`（#3016 先例："块级重跑，非第二次全量"）。
- **取 (b)**。采信前以自写脚本对全部 67 块做 meta-vs-log 逐条比对（13258 / 0 错位 / 0 漏跑 / 0 泄漏）作为门槛。基线 = attempt-2[00–41] ⊕ attempt-3[42–66]，两者注册表一致。
- **自责记录**：两次事故均为本 track 自致（并发实验 + 误判进程已清）。R8 的硬约束（预热 -N ×2、独占、逐 pid 核对命令行、事后核验）由此导出。

## D-10 #3002 在套件期间合入 → 修复轮前 rebase（基点 `dec0e3d243` → `8251370945`）

- 事实：收基线时 `git fetch` 发现 #3002 已合入（873 文件），与本 track 写范围重叠仅 `.gitignore`、`tests/CMakeLists.txt`；**本 track 清单 7 条的被钉文件逐文件 diff 为空**。范围外新红的被钉/测试文件中 `src/app/main.cpp`、`src/processing/algorithms/geometric_transform.cpp`、`tests/test_preflight.cpp` 有 include 路径调整（`0ea2d21528`/`8e2832d97a`），未触 needle 行——R6 定向复验仍红且症状相同（审查 #1 修正措辞）。
- 选项：(a) 留在旧基点做完修复再 rebase；(b) 立即 rebase。
- **取 (b)**：修复在将合并的目标 master 上验证；避免收尾时的大冲突；`.gitignore` 冲突两侧白名单均保留（#3015/#3002 同款处置）。rebase 中本 track 的冲突解析脚本把 `>>>>>>>` 行并入了自己的块（切片终点算到 marker 之后），以 fix-forward 提交 `ea12f48d1b` 删除；`git diff origin/master -- .gitignore` 现为恰好本 track 的 4 行。
- 影响：基线（17 failed）在旧基点测得；修复与收尾在新基点。新基点上以**定向** ctest 复验 17 条（不跑全量）：9 条范围外新红 + `module_registry` 仍红，`r23_e_merge_registration_integrity` 转绿（它以 `--base origin/master` 活引用比对（lost = base − head），#3002 **新增** `test_verify_forwarding_removed`（`2941ef0cf2`）、旧基点 HEAD 缺它 → 报 lost 而为伪红（审查 #1 修正方向））→ 该条 **closed-as-passing**。

## D-11 GOAL Completion gate 的字面 ctest 正则有两处空匹配（假绿）

- `ctest -R '^test_buildci_swarm_w6b_55$'` 与 `ctest -R '^test_theme_selector_parity$'` 均返回 "No tests were found!!!" + **exit 0**——这两个二进制按 Catch2 TEST_CASE 名注册（`test_buildci_swarm_w6b_55::<case>` ×10、`test_theme_selector_parity::Theme: …` ×4），`$` 锚在二进制名后匹配不到任何条目。这与 `docs/development/master-residuals.md` GOAL 03 节"注册名注记"记录的陷阱同类。
- 处置：gate 1b 改用 `^test_buildci_swarm_w6b_55::`（10/10），gate 2 的 parity 改用 `theme_selector_parity`（4/4）；EVIDENCE 同时保留字面命令的输出（如实显示空匹配）与等价命令的输出。PR_BODY 写明。

## D-12 子代理 #1（Phase 0 基线审计）由主代理内联完成后，再以只读子代理独立复核

- Phase 0 的清单复现与 source-pin 提交先后由主代理内联完成（BASELINE §3）。为满足"三份独立审查"，子代理 #1 的职责调整为**独立复核 Phase 0 基线与 D-9 取证链**（重跑 meta-vs-log 核验、核对 attempt-2 失效归因、核对 7 条清单的复现结论），只读。

## D-13 台账纳入范围外新红，并给出集合内状态（审查 #3 P2）

- 事实：GOAL Autonomy default 2/6 规定"清单之外的新红 → 记入 EVIDENCE OUT_OF_SCOPE 并写明归属，不处理"；但 Completion gate 4 要求"台账覆盖**基线清单内每一条**，状态均在集合内"。基线 `summary.json` 的 17 条包含 9 条范围外新红，二者在字面上冲突。
- 选项：(a) 台账只列 #3016 的 7 条（gate 4 词法通过、语义有 9 条无状态）；(b) 台账以独立子表纳入这 9 条，状态记 `deferred-owned-by-<owner>`。
- **取 (b)**：`deferred-owned-by-<track>` 正是 GOAL 为"在清单内但归他人"预留的状态（`module_registry` 为先例）。owner 取被钉源 / 引入提交所在子系统；**当前无活跃 track 拥有它们**，PR_BODY「未通过」表明确列为待分诊——不以状态词掩盖"未修复"的事实。`r23_e_merge_registration_integrity` 复验为绿 → `closed-as-passing`。
- 状态词归一：BASELINE 曾写 `fixed-baseline`（不在集合内）→ 台账与 BASELINE 统一为 `fixed-test`（棘轮基线是测试侧 oracle 数据，产品零触碰）。
- 精度修正（审查 #1）：source-pin #2 的 needle `parserError() const { return true; }` 随测试文件创建于 `80ee411448`（2026-12-09），`0aa7f5f425`（12-24）只替换了相邻的 `isExpressionValid` 针、该行为上下文；源侧 #2908（12-27）晚于 needle **18 天**（原记"3 天"有误，结论不变）。

## D-14 收尾全量后 master 再次前进（#3017 + #3018）→ 第二次 rebase；`module_registry` 转 closed-as-passing

- 事实：收尾全量（`8251370945` + 本 PR，12:10–13:36）期间 origin/master 前进到 `8ef6a2daab`：#3017（outputs-mcp-http-sessions-auth）与 **#3018（module-registry-completeness = track 01）** 合入。对本 track 写范围的触碰仅 `.gitignore`（追加式）与 `tests/CMakeLists.txt`（4 个 hunk 均不在本 track 注册行附近）。
- 选项：(a) 停在 `8251370945` 出 PR（与 master 有 40 文件漂移，`r23_e` 伪红、`module_registry` 仍红）；(b) 再次 rebase 并定向复验，**不**第三次跑全量（GOAL：全量只跑两次）。
- **取 (b)**。定向复验（`8ef6a2daab` + 本 PR）：`module_registry` **Passed**（#3018 根治 → 清单 #6 状态由 `deferred-owned-by-…` 改记 `closed-as-passing`，与 GOAL 03 对 item-5 "由 #3003 合入根治"的记法同款）；`r23_e` **Passed**（证实为活引用伪红）；本 track gates 1–3 合计 19/19、自测直跑 20/20；9 条范围外红仍红。
- 收尾全量的 12 条分解：9 范围外 + `module_registry`（已由 #3018 关闭）+ `r23_e`（伪红）+ `ObiaMainWindow: busy admission…`（**flaky**：隔离 3/3 Passed、整二进制 11/11、基线通过；`deferred-owned-by-obia`）。Completion gate 5 的字面公式"failed ≤ 基线 − fixed = 17 − 6 = 11"对原始 12 **不成立**；对归因后的有效集（最终基点 9 条，全部范围外）成立。PR_BODY 同时给出原始计数与归因，不以归因替换原始计数。
- **过程错误与恢复（如实）**：第一次解析 `.gitignore` 冲突时，冲突区含两条 `>>>>>>>`（git 真实 marker + 上次 rebase 遗留在被重放提交内容里的杂散文本）。本 track 的解析脚本正确地断言失败、未写文件，**但同一 shell 命令链里的 `git add .gitignore && git rebase --continue` 仍被执行**，把带 4 行 marker 的文件提交为 `b3cbb1eb61`，下一个提交（原 fix-forward）随即冲突。处置：`git rebase --abort` 回到已知良好态 `62e8210e3b`，重做 rebase，解析时以 `&&` 链守卫（marker 计数 = 0 才 add/continue）。结果：原 fix-forward 提交被 git 作为空提交丢弃，**历史中不再有任何含 marker 的提交**（10 commits；对 `origin/master..HEAD` 逐提交核验）。`resolving-merge-conflicts` 技能的"never --abort"在此处的读法：禁止以 abort 放弃冲突解析；本次 abort 是对"提交了未解析文件"这一过程错误的回滚，紧接着以同一 rebase 完成解析。
- 重建：一次 `ld 以信号 11` 链接崩溃（`tests/test_run_rerun`，1891/2758；#3016 EVIDENCE R5 记录的同类瞬态），续建 872/872 exit 0；注册表 13289 ×2 稳定。
