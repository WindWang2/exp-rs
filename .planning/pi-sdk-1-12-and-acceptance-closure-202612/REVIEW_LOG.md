# REVIEW_LOG — pi-sdk-1-12-and-acceptance-closure-202612

三份独立只读审查（子代理上限 3，各一职责、不再派生）。发现格式：`| # | 严重度 | 状态 | 摘要 |`，严重度词表：P0 崩溃/数据静默损坏/凭据泄漏；P1 未处理边界/竞态/契约违背；P2 性能/非确定性/缺失防御；P3 代码债/文档脱节。状态 ∈ {open, fixed, justified, noted}。

审查对象：分支 `zcode/pi-sdk-1-12-and-acceptance-closure-202612`（证据产出提交 `57405d7e5e`）。所有命令均为本地命令；未读取任何 CI 运行结果或 PR 检查状态。

**汇总：P0 = 0 项；P1 = 2 项（全部 fixed）；P2 = 5 项（4 fixed，1 justified）；P3 = 6 项（1 fixed，5 justified）。**

## 审查 #1 — 基线审计（Phase 6；886k tokens / 27 次工具调用）

| # | 严重度 | 状态 | 摘要 |
| --- | --- | --- | --- |
| 1-6 | P2 | fixed | `BASELINE.md` §4 记 ndvi 行为 passed，`preflight_rows()` 快照却为 partial → 结论按 D9 同步为 passed（D19） |
| 1-16 | P3 | fixed | `pi/product-runtime/README.md:8` 仍述 "Pi 1.11.0 SDK" → 改为 1.12.0（Write scope 内） |
| 1-16b | P3 | justified | `pi/README.md:27/101/166-180` 仍述 "r44 pins the current 1.11.0 CLI" → Write scope 之外，不改（D16，PR body 后续项） |
| 1-17 | P3 | fixed | `BASELINE.md` §6 引 `PiRecipe.cmake:33`，实际为 :24 → 更正 |
| — | — | — | 核实一致：1.12.0 差异表、供应链值（lock / semver 7.8.6 / 8 个 pi-* / 补丁哈希）、矩阵其余 10 行 + P4-REAL、新旧探针缺口分析、版本钉值扫描 |

## 审查 #2 — 对抗审查（Phase 6；2.79M tokens / 60 次工具调用）

| # | 严重度 | 状态 | 摘要 |
| --- | --- | --- | --- |
| 2-3 | P1 | fixed | `BASELINE.md:148` 写出三个凭据角色的变量名，违反驱动脚本自身的「变量名不落盘」策略 → 改为角色描述，名字只留在 `pi_p4_acceptance.py::_TEST_ENV_NAMES` |
| 2-4 | P1 | fixed | 机器可读矩阵结论陈旧（`matrix.json` 早于最终探针 12 h；`preflight_rows()` 仍 partial）；EVIDENCE 矩阵节当时为占位 → 结论同步 + `matrix.json` 重生成；EVIDENCE 矩阵 / Phase 5 / 脱敏节全部填毕（审查读到的是定稿前快照） |
| 2-5 | P2 | fixed | GOAL gate 7 字面脱敏模式与截图文件名子串冲突，探针目录每次都有误报 → 截图改名 `job-titles`；历史运行目录归档到 `build-logs/p5-probe-history/`；字面命令现仅 1 行 = 检查命令自身 |
| 2-6 | P2 | fixed | 四组合 zh 截图的 Model 下拉框露出夹具模型名首字母（遮蔽矩形未覆盖下拉框左端）→ 矩形覆盖整个下拉框（左边界按语言 0.25 / 0.29）；终版 zh/en 截图目检无模型文本；schema 锁固定策略锚点 |
| 2-7 | P2 | fixed | `probe-stage.log`、报告 `build_dir`、`matrix.json` 含用户主目录路径 → `.sh` `deidentify()`、`.ps1` `build_dir` 同策略、驱动 `deidentify_paths()`；终版探针目录 `rg '/home/'` = 0；单测新增断言 |
| 2-8 | P2 | fixed | `--preflight` 在凭据齐全的主机上抛 RuntimeError（exit 1），违反「恒 exit 0」契约 → 不变量改为「不可运行的行必须列出所缺前置」；新增单测（修前红：RuntimeError） |
| 2-9 | P2 | justified | `--skip-build` 复用任意含 `CMakeCache.txt` 的目录，无来源校验 → master 既有行为，`.sh` Write scope 限定为两行补齐；事实核对：复用的发布构建产出于 `09d6959f0d`，其后 diff 不含产品代码（发布构建 tests=OFF），内容等价；列入 OUT_OF_SCOPE |
| 2-13 | P3 | justified | 迁移根下原始截图副本未清理 → 证据目录之外、仅合成内容、既有行为；列入后续项 |
| 2-14 | P3 | fixed | Linux 形态四组合未设 `SICNU_TEST_REQUIRE_PI=1`（`.ps1` 有且被锁）→ `.sh` 补齐并加双形态锁（GOAL 的 #2 职责点名该空过面） |
| 2-15 | P3 | justified | r46 e2e 在无 `surface_mcp_host` 的宿主上会 skip 且 exit 0 → skip 原因显式打印；本机日志 `tests 2 / pass 2 / skipped 0`（`wp-e-r46-e2e.log`）；r44 冻结记录诚实 |
| 2-16 | P3 | justified | `--json` 单独使用被忽略（既有行为）；`pi/README.md` 陈旧散文（D16）；四张画布图像素内容相同（同一栅格的确定性离屏渲染，每张各自经 oracle 校验——冗余而非陈旧） |
| — | — | — | 核实成立：供应链闭合（包集零增减、semver 7.8.6 + integrity、补丁文件字节不变）；无 1.11.0 残留消费路径；探针不可空过（判定由子结果组装、12 图精确集合、REQUIRE 语义、预算守卫真实触发、原始日志删除）；画布 oracle 不可空过；r46 诚实 |

## 审查 #3 — Standards / Spec（Phase 6；893k tokens / 30 次工具调用）

| # | 严重度 | 状态 | 摘要 |
| --- | --- | --- | --- |
| 3-9 | P2 | justified | GOAL Read-only 清单字面含 `conversation_checkpoint_store.*`，但被修改 → 文件自契约注释强制钉值随 `pi_process.cpp` 与 vendor lock 联动，DECISIONS D11 已披露；审查认定「诚实、有依据的例外，接受」 |
| 3-11 | P3 | fixed | DECISIONS 编号跳过 D13 → 加「编号说明」（所引 D13 均指 1.11 track） |
| — | — | — | 核实成立：构建纪律（无 build 目录、无 FetchContent、worktree）、硬规则逐字验证（`src/app` / `.github` diff 空）、无 CI 读取、凭据零泄漏、回环监听、默认后端未动、41 个改动文件全部映射到 A–E、无投机抽象、D1–D14 锚点核实 |

## 主代理自查（审查之外，均为本地校验当场发现）

| # | 严重度 | 状态 | 摘要 |
| --- | --- | --- | --- |
| S-1 | P1 | fixed | rebase 与探针 configure 并发，生成树读到上游内容（0 处本 track 目标）→ run 1 作废、清目录、隔离留证；红线「探针运行期禁 rebase」（D14） |
| S-2 | P2 | justified | 发布构建 104 min 超出探针 90 min 预算守卫（构建本身成功）→ 不放宽守卫；`--skip-build` 续跑同一完成态构建，报告 `mode=reused`（D15） |
| S-3 | P1 | fixed | 首轮探针 passed 后目检：四张画布截图字节相同的白底、标题截图无任务行 → 真实 `RsJobPanel` 行断言；画布 show → `renderComplete` → 逐格对照掩膜；负向实验实证 fail-closed（D17） |
| S-4 | P2 | fixed | dev 腿直接运行 stage 内解释器，重写 `__pycache__`，收据守卫拦截 install → 从成功 install 的发布 ZIP 取回收据版本字节，`verify_stage` OK；红线「不直接运行 build-managed 内解释器」（D18） |
| S-5 | P3 | fixed | 批量编辑脚本变量名错误一度覆盖 `.ps1`；另一处编辑引入不可见字符致 `bash -n` 失败 → 均被即时校验（`git diff` / `bash -n`）捕获，`.ps1` 自 HEAD 恢复后重放（CRLF 保留），行恢复为 HEAD 精确字节 |

## 汇总

P0 = 0 项；P1 = 2 项（2-3、2-4）全部 fixed；P2 = 5 项（4 fixed、1 justified：2-9）；P3 = 6 项（1 fixed：2-14；5 justified：2-13、2-15、2-16 三则）。未处置项均已列入 EVIDENCE `OUT_OF_SCOPE` 与 PR body「已知后续项」。

gate 11 自检：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。
