# PLAN — foundation-test-portability-and-provenance-202612

Phase 0 已完成（BASELINE.md/DECISIONS.md 落盘）。执行序与验收锚点：

## Phase 1 · 工作包 A（可移植层与 POSIX 迁移）

1. `tests/support/sicnu_test_portability.h`（header-only，namespace `sicnu_test`）：`pid()` / `setEnv` / `unsetEnv` / `getEnv` / `scopedEnv`（RAII 恢复）/ `terminateProcess`（POSIX kill(TERM,KILL) / Windows TerminateProcess）——D-10。
2. 新单测目标 `test_support_portability`（CTest 同名；`tests/CMakeLists.txt` 注册行 = 允许的"条件编译行"改动）。
3. 逐文件迁移 BASELINE 5.1 表 #1–#20（pid/env → 可移植层；socket fixture → QTcpServer；部分守卫补全）；#21 fixture 文件名合法化（#2815）；#22 cmd 引号（#2802，`set "VAR=value"`）。
4. `scripts/dev/scan_posix_in_tests.py`：源码级守卫分类 + CMake `if(NOT WIN32)` 门解析 + `--exclude` 清单（BASELINE 5.3）；输出 `unconditional_posix=0` 与逐文件清单。
5. 迁移目标本机复跑（gate 3 正则）全绿。

## Phase 2 · 工作包 B（测试诚实性）

1. #2800：`cli_data_doctor.py` 平台分支中断 + `finally` 回收（D-11）。
2. #2803：`test_dem_z_offset.cpp` 期望轴改为 `x1-x0==0`、`y1-y0==+5e-5`（依据 LINE_NUM_COEFF 推导注释）。
3. #2807：`test_provider_http.cpp` 用例改断言 marshalling 成功路径（D-08，复核后定稿）。
4. #2833：`test_cli_batch_manifest` 用例名与正则一致（D-09）；`ctest -N -R cli_batch_manifest` ≥ 12。

## Phase 3 · 工作包 C（运行历史 provenance）

1. `workflow_types.h` `WorkflowDefinition::surface`（默认空）；`task_center.cpp` 写点一行消费；`rs_pipeline_runner.cpp` fresh+resume 两路置 `cli`（D-04）。
2. `mcp_server.cpp` `start()` 一处 provider 接线（D-05）。
3. 回归测试：`test_processing_ocr_p1_surface`（CLI pipeline 步骤终态记录 surface==cli；GUI 路径仍 gui）+ `test_agent_ocr_p1_mcp_persist`（MCP 进程写 → store 文件可被重新读取）；ADR 0213 后续项一节更新。

## Phase 4 · 工作包 D（导出与验证契约）

1. #2834：`ExportStatus::SplitFormatConflict` + wire 名 + `output_export.cpp` 入口校验（NOTHING created）+ `outputs_commands.cpp` 组合拒绝与状态映射（D-06）；`test_output_export_ocr_p1_2834`。
2. #2795：`verification_ladder.py` 身份扩展（D-07）+ 行为回归 `test_buildci_ocr_p1_2795`（stub ctest 的 fake build dir：改源码+touch 二进制 → resume 必须重跑）。
3. #2837 复核：`gh pr view 2864` hunk 对照 issue 建议（intent journal → move → atomic commit）核验记录，不改代码。

## Phase 5 · 收口

- 全部六条 gate 正则复跑；CHANGELOG 条目；ADR 0213 更新复核；#2849 文档切片（`pi/knowledge/` 凭据形态说明 + `docs/agent/**` 与 `docs/security/network-boundaries.md` 互链）。
- 存在性断言两条命令。

## Phase 6 · 交叉复核

- 子代理 #2（对抗）：可移植层语义保持、env 竞态/泄漏、子进程回收、resume 身份绕过面、surface 对调度的影响面。
- 子代理 #3（Standards）：AGENTS.md 四准则 + 14 条 issue 验收逐条 + Completion gate 10 条逐条。
- （子代理 #1 已于 Phase 0 消耗。）子代理失败/空返回 → 主代理内联补审，记 EVIDENCE.md。

## Phase 7 · 修复 + rebase + PR

- 复核发现修复；`git fetch && git rebase origin/master`（冲突 → resolving-merge-conflicts 技能）；PR_BODY.md；push；`gh pr create`（runbook 6–7 逐字）。
