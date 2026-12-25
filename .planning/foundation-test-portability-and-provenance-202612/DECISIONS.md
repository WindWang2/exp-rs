# DECISIONS — foundation-test-portability-and-provenance-202612

每条 = 选项 + 采用的默认 + 依据（autonomy=full 下的"呈现选项"义务在此履行）。

## D-01 · 扫描脚本的 `unconditional_posix` 口径

- **选项 A**：纯源码级守卫扫描——文件内有任何无守卫 POSIX include/调用即计数（含 `if(NOT WIN32)` 门控目标的 10 个文件、#2863 认领的 2 个文件）。
- **选项 B**：源码级分类 + CMake 注册门解析——只把"会在规范 MSVC 构建中编译且失败"的文件计入 `unconditional_posix`（GOAL Mission 的原话口径："tests/ 在规范 Windows/MSVC 构建下可编译"）；`windows_gated=N` 与 `deferred=N` 单列披露。
- **采用：B**。依据：Mission 与 Completion gate 2 的判定对象是"规范 Windows/MSVC 构建"的可编译性；`if(NOT WIN32)` 目标在该构建中不存在，计入会使指标与"可编译性"脱钩；BASELINE 5.2/5.3 逐文件披露保证不静默。#2863 认领的两文件经 `--exclude` 清单（带 `deferred-owned-by-2863` 理由）披露，PR_BODY 同步声明。

## D-02 · 裸调用（无 `::` 前缀）grep 口径

- GOAL 原文模式 `::?(getpid|…)\(` 的 `?` 使裸调用在列。主代理与子代理 #1 的初版分类均漏裸调用（只匹配 `::` 形态），Phase 0 复核时以 GOAL 原文模式重跑，补齐 #2812（`setenv` 裸调用）与 #2814 三文件的分类。**采用 GOAL 原文模式为唯一口径**，扫描脚本一致。

## D-03 · `provenance_verify.cpp` 零改动

- GOAL 写范围含该文件（"仅 #2795 的身份覆盖面…Phase 0 取其 hunk，冲突则 deferred-owned-by-2863"）。Phase 0 实测：#2863 对该文件的 hunk 是 #2759 bounded-JSON-parse 修复，与 #2795 的 ladder resume 身份无关；#2795 的验收（改测试→重建→resume 不复用旧 passed）完全落在 `scripts/verification_ladder.py` 及其测试内。
- **采用：不改该文件**（`deferred-owned-by-2863`，零冲突形态）。依据：YAGNI + Surgical Changes（AGENTS.md §3.2/§3.3）；对其改动只会制造与 #2863 的冲突面。

## D-04 · pipeline 步骤 surface 透传机制

- **选项 A**：`noteTaskSurface(taskId,"cli")` 在 runner 提交后逐任务注记——零 API 改动，但注记发生在任务已存在之后，快步骤存在"终态记录先于注记"的竞态（review 必然 P1）。
- **选项 B**：`TaskCenter::submitPipeline` 增带 source 的重载——竞态安全，但要改 `task_center.h`（不在写范围）。
- **选项 C**：`WorkflowDefinition` 增可选 `surface` 字段（默认空 = 现行为），`submitPipeline` 写点处一行 `info.source = QString::fromStdString(def.surface)`，CLI runner（含 resume 路径）提交前置 `surface="cli"`。
- **采用：C**。依据：写范围（`src/workflow/**`、`task_center.cpp` 写点、`rs_pipeline_runner` 文件全部在列）；竞态安全（值在任务创建前就位）；默认空字段使 GUI/workflow 路径行为逐字节不变（D-08 回退语义保留）；只透传来源信息，不改调度/优先级/审批（Autonomy default 2）。

## D-05 · MCP 持久化接线形态

- `setRunRecordStorePathProvider` 已存在但全仓无调用者；GUI 靠面板轮询主动 open。**采用：`McpServer::start` 一处接线安装 provider**（`AgentServices::workspaceService()` 空指针 → 空串 → memory-only 回退，既有语义）。不加新 API、不改 store。

## D-06 · #2834 拒绝形态

- **选项 A**：split 分支内先转换再分卷（改写 split 语义，波及 resume/checkpoint 格式）。
- **选项 B**：类型化拒绝 `splitSizeBytes>0 && format!=Native`（issue 建议 2；ExportStatus 增 `SplitFormatConflict` 枚举 + wire 名 + CLI 映射 + 入口处 NOTHING-created 校验）。
- **采用：B**。依据：issue 正文两个选项并列，B 最小且不改既有 split 契约；A 会把转换内核与分卷流式写入耦合。

## D-07 · #2795 resume 身份纳入物

- issue 建议"至少纳入所有已注册测试可执行文件的路径、大小和 mtime/内容 hash；更稳妥……无法枚举时拒绝 resume"。WP D 交付物要求"测试二进制哈希与源码哈希"。
- **采用：注册二进制（路径+大小+mtime_ns，从 `*_include.cmake` 的 `TEST_EXECUTABLE` 解析）+ 测试源码树（`tests/**` 的 .cpp/.h/.py 内容 sha256，排序确定性）纳入 `ctest_registration_identity`**。不纳入：全 build 树（18 GiB，噪声）、非测试源码（由 git SHA 覆盖）。无法解析任何 TEST_EXECUTABLE 时身份退化为注册文件+源码哈希（不拒绝 resume——注册文件内容变化本身已改变身份；"无法枚举"仅指二进制，披露在输出里）。

## D-08 · #2807 契约方向

- **选项 A**：测试对齐现行实现（断言 marshalling 成功 + loopback 收到请求）。
- **选项 B**：生产侧恢复拒绝契约（改 http_provider）。
- **采用：A（待 WP B 复核后确认）**。依据：现行契约（marshalling 到 session dispatcher）是有意的线程亲和设计（`http_provider.cpp:101-130` 注释），恢复拒绝会破坏既有调用方；issue 建议 1 = "改为断言 worker 调用被成功 marshalling"。

## D-09 · #2833 修复形态（不改 `.github/**`）

- issue 建议 `-L tier=platform` + label alias 或 TEST_PREFIX；GOAL 写范围限定 = "使目标名与 CTest 用例名正则一致"。
- **采用：给 `test_cli_batch_manifest` 的 12 个用例注册行追加同目标名可匹配的 CTest name（`TEST_PREFIX test_cli_batch_manifest::` 或等价），使现有 CI 正则 `…|cli_batch` 能命中；本 track 的 `ctest -N -R cli_batch_manifest` ≥ 12 为验收**。不改 workflow 文件。

## D-10 · 可移植层落点与 API

- `tests/support/` 是既有测试辅助头目录（`exprs_test_env.h` 等，header-only、quoted-include 免 CMake 接线）；GOAL 允许 `tests/test_support/**` 或"既有测试辅助头所在目录"。
- **采用：`tests/support/sicnu_test_portability.h`（header-only，namespace `sicnu_test`：`pid()`、`setEnv/unsetEnv/getEnv`、`scopedEnv` RAII；勘误 Phase 5：`terminateProcessTree` 未实现——D-15 YAGNI 裁决取代本条初稿 API 清单，`getEnv` 亦未实现，测试直接读 `::getenv`）+ 独立单测目标 `test_support_portability`**。header-only 避免为 79 文件迁移新增链接依赖；命名沿用 GOAL 指定的 `sicnu_test` 空间。裸 Windows 等价：`_getpid`/`_putenv_s`/`_getenv_s`/`TerminateProcess`；socket fixture 迁移到 Qt（QTcpServer）而非 winsock 适配。

## D-11 · #2800 Python 脚本平台策略

- Windows `send_signal(SIGINT)` 抛 ValueError；issue 给出"独立 process group + console control event 或等效；不支持则显式 skip（不留痕不许）"。
- **采用：平台分支——POSIX 保持 SIGINT 契约测试；Windows 改发 `CTRL_BREAK_EVENT`（`CREATE_NEW_PROCESS_GROUP`）作为等效中断 + `finally` 强制 `kill()/wait()` 回收**；行为断言按平台取对应退出码。不静默 skip。

## D-12 · 预算计量

会话无 token 计数接口 → 按 goal-template 的可测量代理指标：每 Phase 把 时间戳/工具调用数/触及文件数 记入 EVIDENCE.md 预算节，对照包线判断超支（1.5× 上报后继续）。

## D-13 · #2837 维持 deferred，但归属理由更新（前提过时）

- Phase 0 前提："#2837 在 #2864 清单内"。Phase 4 复核实测：**#2864 的 PR 正文把 #2837 明确列入「未覆盖（后续批次）」**，且 `output_retention.cpp` 不在其文件清单 → `deferred-owned-by-2864` 的触发条件（"issue 落在开放 PR 文件"）不成立。
- 选项 A：改由本 track 实现 intent-journal 提交顺序修复。选项 B：复核 + 如实记录，留给后续批次。
- **采用：B**。依据：(1) WP D 交付物对 #2837 的字面要求是"复核"；(2) 崩溃一致性 journal 是独立的大改动（intent journal + 崩溃恢复扫描 + 回滚语义），半做比不做更糟；(3) 完成门槛 1–10 不含 #2837。复核结论：缺陷确认存在——archive `output_retention.cpp:614`（先 rename 移动）→ `:667`（manifest）→ `:691`（ledger）；restore `:832→881→892` 同构；进程内 rollback（L569/L785）只覆盖返回型失败，不覆盖崩溃窗口。状态记 `deferred`（后续批次），PR_BODY 单独说明。

## D-14 · 提交粒度偏离 runbook 第 3 步（每工作包一 commit）

- 四个工作包的实现交错进行（共享 `tests/CMakeLists.txt` 与构建等待），文件级无法按包分割；**采用：单一实现 commit（信息内逐包枚举）+ 规划文件 commit**，EVIDENCE 记录该偏离。rebase 检查点不受影响（单 commit 同样可整体重放）。

## D-15 · 可移植层未含 process/信号 helper（YAGNI）

- WP A 交付物行字面列有"进程启动与信号"，但迁移实测：5.1 表全部 would-fail 文件只需 pid/env/fixture 修复——C++ 侧无一处需要跨平台 spawn/信号 helper（#2800 是 Python、#2802 是 cmd 引号、kill/SIGKILL 全部在 windows-gated 或 already-guarded 文件）。**采用：不加 speculative API**（AGENTS.md §3.2），需要时再扩 seam。
