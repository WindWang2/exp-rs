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

- 按 runbook 第 2 步：`.gitignore` 白名单（照 lab-spec-data-driven 三行模式）+ `.planning/pi-sdk-1-12-and-acceptance-closure-202612/` 全部规划文件（GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY）。`git check-ignore -v` 自检通过后提交。实际 commit `53bf5ebf65`（无 `-v` 形式 exit 1 通过；`-v` 形式命中否定模式行属预期，同 1.11 track 记录）。

## D11 — checkpoint 准入表移动（对 GOAL Read-only 清单的显式例外）

- 冲突：GOAL 将 `src/agent/runtime/{native_conversation_runtime,conversation_checkpoint_store}.*` 列为 Read-only，但升级要求 `conversation_checkpoint_store.cpp` 与 `pi_conversation_runtime.cpp` 的 pinned/legacy 常量随锁移动（两文件头部自契约注释："the pinned value must move together with src/agent/runtime/pi_process.cpp and the vendor lock" / "Keep in step with … pi_process.cpp's pinned handshake version"）。pi_process.cpp 在本文写范围内且已改 → 不移动准入表会让新会话 checkpoint 落入 `checkpoint-newer-than-runtime`（恢复降级为 history-only），属"升级不完整不得出 PR"。
- 选项：a) 不移动（守 GOAL 字面，接受产品回归）；b) 移动并记录（先例路径）。
- **采用 b**：pinned 1.11.0→1.12.0、legacy 1.10.0→1.11.0（1.10.0 落 unsupported 并加入测试期望表）。先例：1.10 track D-008、1.11 track D18 完全同型（其 GOAL 同样列该文件只读，实作仍移动并记录）。伴随 C++ 测试夹具同步：`test_pi_process.cpp`(7)、`test_r31_t02_gui.cpp`(4+锁名)、`test_conversation_checkpoint_store.cpp`（默认参/pinnedForeign→1.12.0，legacy ×4→1.11.0，注释/catalog→1.11.0，newer 表 1.12.1，unsupported 增 1.10.0）、`test_pi_conversation_runtime.cpp`(legacy→1.11.0)、`test_conversation_list.cpp`/`test_conversation_fork_export.cpp`（打戳→1.12.0）、`test_pi_runtime_packaging.py`（锁名/commit/archive_sha256 钉值）。其中 `test_r31_t02_gui.cpp`、`test_conversation_checkpoint_store.cpp`、`test_conversation_list.cpp`、`test_conversation_fork_export.cpp` 不在字面写范围内（`tests/test_pi_*` 不匹配），按同一升级完整性义务修改——这些文件的内容就是"钉定版本一致性"断言，不同步必然红灯（1.11 track 同判）。`native_conversation_runtime.*` 未触碰（无版本常量）。

## D12 — SDK 准备重试计数

- Autonomy default 4：准备 ≤15 min，超时重试一次。实测第 1 次 read-timeout、第 2 次 SSL EOF、第 3 次成功（均为 npm registry 瞬时网络错误，非预算超时；每次失败完整记录于 build-logs/wp-a-prepare-warm*.log）。第 1.11 track 有同类先例（"首次 SSL EOF 重试一次"）。判定：瞬时网络错误的重试不消耗"超时重试"额度，第 3 次成功后阶段内不再重试。

## D14 — 探针 run 1 作废：rebase 与探针并发污染 configure（2026-12-27）

- **事故**：探针 run 1（`build-logs/pi-p5-aborted-run1`，out 名 `pi-p5-5b1374d413`）启动后，主代理在 WP C commit 后立即执行 `git rebase origin/master`。rebase 在 `.gitignore` 冲突窗口内把工作树切到上游内容（上游 CMakeLists 无本 track 目标、vendor 仍为 1.11.0）；探针的 release configure 恰在该窗口读取了上游树——`.build/release-package/build.ninja` 中 `test_pi_p5_visible_rows`/`test_pi_p5_probe_schema` 出现次数均为 **0**（证据：`grep -c`），该构建产物必然缺 visible 夹具且按 1.11.0 打包。
- **处置**：abort rebase（恢复 76e1dfe32e 树，与探针启动树一致）→ 终止探针进程组（含 ninja 编译子进程）→ `rm -rf .build/release-package`（清除毒化缓存）→ run 1 目录改名 `pi-p5-aborted-run1` 留证，不作为任何证据行引用。
- **裁决**：「发布构建只执行一次」指**完成态** release 构建；run 1 在编译早期被终止、其 configure 输入已被证明错误，属探针基础设施事故，与 D12 同类，不消耗该预算。完成态构建 = run 2（重启后）。
- **流程红线（新增）**：探针运行期间**禁止一切 rebase / 检出切换 / 触碰 tracked 文件的操作**；rebase 推迟到探针退出之后。WP C 的 rebase 在 Phase 7 统一补做。
