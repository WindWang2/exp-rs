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
