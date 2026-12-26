# DECISIONS — pi-sdk-1-12-and-acceptance-closure-202612

autonomy=full：每个决策记录"选项 + 采用默认 + 依据"。后续追加编号续写。

## D1 — 开放 PR 与 Write scope 重叠处置

- 选项：a) 剔除重叠文件不动；b) 停止（Mission ≥50% 覆盖才触发）；c) 照常执行、rebase 时处理。
- **采用 c**：#2882（29 文件）与 #2883（57 文件，GOAL 快照后新出现）与本文 Write scope 的交集都只有 `.gitignore`（双方均为追加白名单行模式，rebase 冲突机械可解）。两 PR 均不触 Pi 供应链/验收/探针/手册任一交付物，Mission 覆盖远低于 50%。GOAL 快照"仅 #2882（22 文件）"的漂移记入 BASELINE §1。

## D2 — 新增 GUI 可见行 harness 的落点与注册

- 选项：a) 改 `tests/test_python_agent_gui_delivery.cpp` 加 TEST_CASE；b) 新文件 `tests/test_pi_p5_visible_rows.cpp`（匹配写范围 `tests/test_pi_*`）；c) 只在探针里拼脚本不改测试。
- **采用 b**：该交付文件不在本文 Write scope（GOAL 只列 `tests/test_pi_*` 与 `test_pi_p5_probe_schema.cpp`），方案 a 越权；c 无法覆盖"应用级退出/重开"（需跨进程两 phase 编排，属测试驱动职责）。新文件注册进 `tests/CMakeLists.txt` 是新增测试目标的必要伴随改动（先例：1.11 track 新增 `test_native_conversation_runtime_limits.cpp` 时同型注册，D 记录同此）；`tests/CMakeLists.txt` 与开放 PR #2882/#2883 有交集，rebase 时处理。

## D3 — visible-rows harness 的后端选择

- 选项：a) 仅 Native（轻，无需 Pi 前缀）；b) Pi 后端（与探针 Pi 段一致）。
- **采用 b（Pi 后端，REQUIRE_PI 语义）**：探针交付段的 Pi 行结论应与 Pi 运行时绑定（1.12.0）；且探针本就装配了合并 Pi 前缀（.sh:396-413），复用同一前缀零额外成本。结果卡→上图接线（`showResultOnMapRequested`→`displayAsset`）本身后端无关，但证据更强者为准。

## D4 — "应用退出/重开"的实现形态

- 选项：a) 同进程 `QgsProject::clear()` 后重读；b) 跨进程两 phase（探针先跑 deliver 进程、再起新进程 reopen）。
- **采用 b**：矩阵行原文"正常退出/重开仍可读取"——进程级退出/重开才是该行语义；a 是 1.11 track 已有的"进程内恢复"覆盖（checkpoint restore），补它不消除缺口。新 harness 以 `SICNU_PI_P5_VISIBLE_PHASE=deliver|reopen` 两阶段 + 工程路径/资产清单文件交接。

## D5 — 错误弹窗的触发路径

- 选项：a) 专用失败注入工具；b) displayAsset 失败路径（损坏/删除已交付栅格后再次点击结果卡上图按钮）。
- **采用 b**：shell 的接线（main_window_docks.cpp:1025-1035）在 displayAsset 失败时弹 `QMessageBox::warning(tr("Add to Display"), tr("Cannot add the data assets to the current view."))`——这正是"错误弹窗"行的双语落点，且不需要新注入通道。harness 复刻同一 8 行接线（引用源行号注释），模态框用 QTimer 抓图后关闭（offscreen 安全）。

## D6 — codeload 源归档哈希的钉定值

- 实测：同 commit 树按 tag 名与按 commit 名下载的 gzip 字节不同（`0bfc0629…` vs `d4da29df…`，解包树逐字节一致）。
- **采用**：锁文件记录 commit-URL（`https://codeload.github.com/earendil-works/pi/tar.gz/145f6b3a…`）下载的 sha256 `d4da29df…`；研究记录注明 gzip 非确定性事实。该字段是审计记录（prepare 脚本实际强制的是 npm tarball integrity），不构成可复现性风险。

## D7 — Node 套件解释器

- 1.11 track D14 事实：`main.mjs` 校验 `process.versions.node === 24.22.3`，系统 node 24.21.0 会 3 处 INSTALLATION_INVALID 失败。
- **采用**：Node 侧全部测试以 staged node 24.22.3 运行（GOAL Tests 行的 `node --test` 以 staged node 满足）。1.12.0 engines `>=22.19.0` 不变 → 不触发 Autonomy default 7 的停止条件。

## D8 — preflight 的"变量已设置但无效"防误报

- GOAL 审查关注点：`--preflight` 不得把"变量已设置但无效"报为满足。
- **采用**：preflight 输出对每个变量给 `present`（存在布尔）与 `semantics: presence_only` 字段并显式声明"有效性只能由对应行的实际运行判定"；对 stage/工具/二进制类前置做真实可执行性检查（存在 + 可执行 + 关键子路径在），不存在"设置了就算满足"的行。矩阵行的 verdict 不由 preflight 断言为 passed——passed 只能来自本机实跑证据，preflight JSON 的 verdict 字段输出的是**当前台账结论 + 本机可执行性**，二者分列（`verdict` 与 `host_runnable`）。

## D9 — 探针行的 partial → passed 判定口径

- **采用**：`ROW_RESULT`/`ROW_BILINGUAL` 的判定从"固定字符串"改为"子项表驱动"：每个子项（点击上图/工程重开/错误弹窗/任务标题/双语标签…）有独立可执行步骤与结果，行文本逐项列出 `passed` / `failed` / `not-executed-on-this-host`；行 verdict = 全 passed → passed，任一 failed → failed，含 not-executed 子步但无 failed → partial（列出缺步）。不再出现"因无步骤而 partial"的表述。

## D10 — 首次 commit 内容

- 按 runbook 第 2 步：`.gitignore` 白名单（照 lab-spec-data-driven 三行模式）+ `.planning/pi-sdk-1-12-and-acceptance-closure-202612/` 全部规划文件（GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY）。`git check-ignore -v` 自检通过后提交。
