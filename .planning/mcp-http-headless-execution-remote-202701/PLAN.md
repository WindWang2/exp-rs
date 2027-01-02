# PLAN — mcp-http-headless-execution-remote-202701

Track: 远程产物通道端到端 —— 无头 HTTP 会话可执行算法 · 桥接侧远程端点 · 推送的真实一腿
Branch: `zcode/mcp-http-headless-execution-remote-202701` · Worktree: `../exp-rs-mcp-http-headless-execution-remote-202701`

## Phase 0 — 基线审计（本文件所在阶段）

1. ✅ `git fetch origin --prune`；`origin/master` = `5dcd61699`（自 GOAL 基线 `6d6d8ddb9` 前进 4 个 commit：#3052、#3053 —— 见 BASELINE.md）。
2. ✅ `gh auth status` OK；`gh pr list --state open` → 0 条 → `OWNED_BY_OPEN_PR` 空。
3. ✅ 规范与记录已读（PROMPT_DEFECTS Part II、goal-template、ADR 0217/0222/0225、prior EVIDENCE/DECISIONS、headless README、runbook）。
4. 宿主形态对照 + 调用图 → BASELINE.md（已起草，随复现结果定稿）。
5. 复现基线（等 `sicnu_geo_rs` 构建完成）：HTTP 形态提交 `rs:radiometric_calibration` 75 s 观察；stdio 形态同请求对照；`run_workflow` 文档化样例拒绝原文。
6. 桥接现状 + 宿主网络事实 + ADR 编号复核 → BASELINE.md。
7. 首次 commit：`.gitignore` 白名单 + GOAL.md + BASELINE.md + DECISIONS/EVIDENCE 骨架。

## Phase 1 — WP A（E1）：无头 HTTP 会话的执行面

- 先写失败用例（TDD）：`tests/test_mcp_http_headless_execution.cpp`（新目标，TEST_PREFIX `test_mcp_http_headless_execution::`）：
  - 用例 1：真实桥接（进程内 `McpHttpBridge`，回环 + 令牌）initialize 后 `tools/call rs:radiometric_calibration`（输入为临时目录内生成的小栅格）→ 轮询 `execution status` ≤ 60 s → 类型化结果（status success / output / assetId）且产物文件落在工作区。
  - 用例 2：退出排空——在途任务存在时销毁桥/退出宿主，在途任务被取消并记录，进程正常退出（≤ 5 s 上限）。
  - 用例 3：并发两会话，各自任务的进度/结果只回到各自通道。
  - 用例 4：只读令牌提交算法 → 类型化越权错误且任务未创建。
- 根因定位（diagnosing-bugs 技能）：对照 stdio `start()` 与 HTTP 接线（BASELINE.md 对照表），先在真实进程复现，再定位到文件与函数。
- 修复位置按 Autonomy default #2 的根因归属路由（宿主接线 → main.cpp；绑定 → 会话实例；引擎 → task_center*/jobs/**）。
- 验证：`ctest -R test_mcp_http_headless_execution -j1` 全绿 + `ctest -R 'test_mcp_http_bridge|test_mcp_http_entry'` 不回退。

## Phase 2 — WP B（E2）：run_workflow 文档化样例收敛

- 根因：`workflowDefinitionFromJson`（src/workflow/workflow_definition.cpp:158-172）fail-closed 要求每个 step 有 `id`；`data/pipelines/*.json` 的 steps 无 `id`。
- 决策（ Autonomy default #2）：改样例（给 steps 补 `id`）为首选——校验器的 fail-closed 是有记录的设计决定（DAG 引用/checkpoint 恢复），不应为样例放宽；保留校验器行为不变。
- 交付：文档化最小样例（`data/pipelines/` 中取一个或新增）+ `run_workflow` 在无头 HTTP 模式 30 s 内收敛的 Node 用例（并入 r50）+ `docs/headless/README.md` 或 `docs/agent/mcp-resources.md` 至少一处指向样例。

## Phase 3 — WP C（E3）：桥接侧远程端点

- `pi/mcp_bridge.ts` `parseHttpEndpoint`：
  - `https://` 且 `EXP_RS_MCP_HTTP_CA_FILE` 有效 → 接纳任意 host（回环或非回环；证书主机名校验照 Node `https` 默认规则）；CA 文件缺失/不可解析维持 `HTTP_CA_INVALID`。
  - `https://` 非 CA → 非回环 host 类型化拒绝（缺 CA 文件）；回环维持原样。
  - `http://` 维持 loopback-only。
- Node 用例并入 r50（或就近 r45/r49 追加——以不回退既有用例为限）：非回环 https+CA 接纳、明文非回环拒绝、https 缺 CA 拒绝且零请求。
- `docs/headless/README.md` 漂移段修正（删 "always binds 127.0.0.1" / "refuses any non-loopback bind" 表述，改为 `--mcp-http-host` 现实）。

## Phase 4 — WP D（E4）：端到端真实一腿

- `pi/test/r50_headless_execution_e2e.test.mjs`（新）：
  - 真实进程（`--mcp-http 0 --mcp-http-host 127.0.0.1 --mcp-http-token-file … --mcp-http-tls-cert/key …`）+ 真实 McpBridge：initialize → 订阅 `exp-rs://outputs/**` → `tools/call rs:radiometric_calibration` → 轮询/等待任务完成 → `notifications/*` 送达 → `resources/read` 取回产物字节。
  - 远程形态变体：绑定本机非回环地址（192.168.31.130 或等价），桥接经 `https://<非回环>:<port>` + CA 连接（连接目标仍为本机）。
  - 预算：整体 ≤ 240 s；单算法执行 ≤ 60 s。
- `scripts/pi_p4_acceptance.py`：新行 `mcp_http_headless_execution`（ROWS 定义 + preflight yield 两处）。

## Phase 5 — WP E：文档与 ADR

- `docs/adr/0227-mcp-http-headless-execution.md`（domain-modeling/ADR-FORMAT 体例）。
- `docs/development/pi-product-agent/acceptance-runbook.md`（新行重跑命令）+ `implementation-ledger.md`（本 track 台账）。
- `docs/agent/mcp-resources.md`、`docs/security/network-boundaries.md`（入口 16 段补桥接侧远程端点）。
- 最终 rebase 后重建全部新增测试目标并重跑；`bash scripts/local-gate.sh --fast`。

## Phase 6 — 交叉复核（3 只读子代理）

#1 基线审计复核；#2 对抗审查 + 终审；#3 Standards/Spec 审查。失败/空 → 主代理内联补审。

## Phase 7 — 修复 + Rebase + PR

复核发现修复 → 最终 rebase → 重跑断言 → push → `gh pr create`（标题见 runbook 第 7 步）→ do not merge。
