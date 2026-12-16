# DECISIONS — testenv-and-ci-queue-governance-202612

## D-001 · concurrency.group 形态（工作包 A）

- 背景：master 现状按 `github.sha` 分组 = 每次 push 唯一组，并发控制对主干失效（BASELINE §5.1）。
- 选项：(a) 全事件统一 `<file>-<branch>` + cancel-in-progress true；(b) PR 用 PR 号组 + true，push 用分支组 + false；(c) 维持 sha 分组。
- **采取 (b)**（GOAL 原文直译：PR 分支 cancel-in-progress: true；主干按工作流分组、保留最新 pending）。push（含 `agent/**`）分组键 `<file>-<branch>`，`cancel-in-progress: false` —— 组内至多 1 running + 1 pending，新 push 自动取代旧 pending，进行中的主干运行不被腰斩（防饥饿取舍：牺牲"最新代码立刻得到执行器"，换取"进行中的运行能出完整结论"，与 GOAL 一致）。PR 分组键 `<file>-pr-<number>`。

## D-002 · queue_report.py 排队时长口径

- 背景：run 级 `run_started_at` 在实测样本中恒等于 `created_at`（BASELINE §5.3）—— 等待发生在 job 级。
- **采取**：报表同时输出 run 级状态计数（queued/cancelled/completed/superseded）与 job 级排队分布；job 级下钻用 `runs/{id}/jobs?per_page=100`，默认只对最近 `--deep 25` 条已完成的运行取样，使总请求数受控（runs ≤5 页 + jobs ≤25 次），单次运行 ≤2 分钟（Autonomy default 4）。`--deep 0` 可完全关闭下钻。

## D-003 · pwsh 供应

- 系统无 pwsh；**采取**用户态 PowerShell 7.7.1 解压至 `/tmp/pwsh-install/pwsh/`（不入仓、不写用户级配置目录）。Evidence 中 gate 4/5 的命令以该二进制路径执行；脚本本身保持 Windows/Linux 双平台可运行（仅用 PowerShell 内置模块，路径全部 `$PSScriptRoot` 相对）。

## D-004 · 开发 preset 选择

- GOAL 写 `build-dev`（不存在）；goal-template 现行口径 `linux-dev`/`win-dev`。**采取 `linux-dev`**（Ninja, Debug, -g1, ENABLE_TESTS=ON），与本机 AGENTS.md 一致。

## D-005 · `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 缺失

- 当前 master 无此文件（fd 全仓 0 命中）。**采取**：记 not-found 并继续；build-ci 相关知识改由 foundation track 的 PR_BODY（R1 根因）与 PROMPT_DEFECTS 提供。

## D-006 · Runtime Package paths 过滤集

- 原则：**宁宽勿漏** —— 漏掉真实输入会让发布流程静默缺验证（子代理 #2 的对抗点）；多包含目录的代价只是多跑一次 20–120 分钟的打包工作流。
- python-runtime 输入集与 pi-runtime 输入集按 Phase 0 §5.2 闭包 + prepare 脚本内部分析定稿，实现时逐条注释来源；两 workflow 文件自身列入。

## D-007 · platform-tests-optin.yml 处置

- dispatch-only 工作流，不在"三条工作流"内；其 concurrency 缺失不产生排队问题（人工触发）。**采取**：不修改，仅在对照表记录。

## D-008 · flake_watch 家族解析

- `-Family` 参数按 ctest `-R` 正则直传；`Classification Task Center` 命中的是 `test_classification_task_center` 二进制内用例（含空格，属 Catch 用例名层）；`test_workflow_crash_recovery_r4` 命中二进制级注册名。两者语义不同但 ctest -R 统一处理。首轮必须先构建 `workflow_crash_helper`（foundation 证据：缺它则 execve 失败假阳性）。

## D-009 · 开放 PR 比对结果

- `gh pr list --state open` = 空 → 无文件剔除、无 ≥50% 覆盖停止条件触发。

## D-010 · check-ignore 断言口径修正

- runbook 原文期望 `git check-ignore -v <GOAL.md>` 无输出 exit 1。实测（/tmp scratch repo 对照实验）：check-ignore 对命中**任何**模式（含 `!` 否定白名单）的路径都 exit 0 并打印命中行；exit 1 仅在零命中时出现。三行白名单模式下 .md 文件必然命中否定行。
- **采取**：断言改为"输出行的模式列以 `!` 开头（即命中 `!.planning/testenv-and-ci-queue-governance-202612/*.md`）"，辅以 `git add` 不需 `-f` 且 `git status` 显示 `A` 为终审证据。对照：`.planning/x/log.txt`（非 md）命中肯定行被忽略，仓库根随机文件 exit 1。

## D-011 · Runtime Package 路径过滤终稿

- 逐脚本核对闭包（`grep` 实证：prepare 脚本仅 import 标准库；tools/ci 两个 CMakeLists 各 include 一枚 `cmake/{Pi,Python}Runtime.cmake` 且无二次 include；archive_windows_application.py 自包含）。
- `data/tools/**`（GOAL 默认候选）实测无任何引用 → 不纳入；`data/python/**` 是 python-runtime 真实输入（requirements.lock）→ 纳入。
- pi 侧比 workflow 字面多出的输入：`scripts/archive_windows_application.py`（test_windows_application_archive.py 的对象）—— 已纳入。
- 两侧均包含 workflow 文件自身：工作流自身的修改必须触发重验。

## D-012 · prepare 脚本参数分流

- `prepare_pi_product.py` 的 CLI 无 `--cache-dir`/`--offline`（不下载任何东西）；ps1/sh 对它单独组参。其余两个 runtime 脚本支持全部参数。

## D-013 · 构建期 rebase 延期

- runbook 第 4 步要求每个 Phase commit 后 rebase；但 origin/master 在构建期间推进到 28d13f2ff8，而工作树正在编译 C++ 源。此刻 rebase 会改写 src/** 造成混合版本对象。
- 选择：flake 证据采集完成后、push 前一次最终 rebase（runbook 第 6/7 步前）。安全性论据：权威 diff 证实本 track 与上游零文件重叠。
