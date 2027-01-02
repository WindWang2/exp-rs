# DECISIONS — master-full-suite-certification-202701

 autonomy=full：本文件承担 AGENTS.md §3.1 的"surface options"义务——每条记 option / taken default / 理由。

| # | 时点 | 决策 | 备选与理由 |
| --- | --- | --- | --- |
| D-1 | P0 | 启动条件走 GOAL 写明的探针路径：`affected_targets.py` 不在 origin/master（01 未合入）→ 构建探针裁决是否继续 | 备选：直接停止等 01。拒绝理由：GOAL 明文"未合入时先做构建探针——能完整构建才继续"；探针与 C1 工作包同一构建，一次投入两处交付 |
| D-2 | P0 | `git check-ignore -v` 在本机 git 2.98.0 对**否定型 deciding pattern** 输出该 `!` 行且 exit 0（对照：不存在对应否定行的路径 → 无输出 exit 1）；runbook 步骤 2 的字面预期（无输出 exit 1）在本机版本不可达。采纳功能等价判据：普通 `git check-ignore <GOAL.md>` exit 1（不忽略）+ 非 `*.md` 文件仍被忽略 + `git add` 成功。三项已实测通过 | 备选：改写白名单为两行目录级。拒绝理由：三行模式是 `.planning/lab-spec-data-driven/` 既定模式，非 md 工件（日志）必须保持忽略；判据功能等价且更强（add 成功是最终事实） |
| D-3 | P0 | 首 commit 仅含 `.gitignore` + GOAL.md（runbook 步骤 2 逐字）；BASELINE 等其余 planning 文件在探针完成后第二次 commit | 备选：首 commit 全量落盘。理由：runbook 步骤 2 明文"把 .gitignore 与 GOAL.md 一并作为首次 commit"；BASELINE 需要探针与发现期数据 |
| D-4 | P0 | 构建探针 = C1 的全量构建（同一构建只跑一次，证据两处复用） | GOAL Phase 0 步骤 5 称探针为"Phase 0 唯一一次全量构建"；C1 交付物即"空构建树上的全量构建退出码"，两者同一事实源 |
| D-5 | P0 | 构建探针 exit 1 → 走 GOAL 失败路径：**停止并报告，不修复、不 push、不建 PR**。唯一失败 TU `raster_calculator.cpp`（Qt `slots` 宏吞标识符）由 `90181ed25c`（**#3050**，GOAL 点名的两条未编译合入之一）引入，属同批 01 责任层；01 会话正在其构建树活跃构建（分支未 push）→ 修复会与之冲突，且 GOAL 明文"不与 01 重复修同一批编译错误"。备选（自行修复一行改名后继续认证）：拒绝——违反 GOAL 硬边界；01 落地后本 track 重发即可（规划文件与核验工具已就绪、可复用） |
| D-6 | P0（用户续跑） | 用户指示「继续」且 `origin/master` 未动（`5dcd616996`，01 分支已写好同款修法但未 push/未合入、其 PR 未建）→ **在本 track 分支应用与 01 分支逐字一致的两 TU 修复**（`slots`→`bandSlots`，raster_calculator.cpp + band_math_algorithm.cpp 各 3 处；`diff` 与 01 分支 diff 逐字一致实证 `DIFF_IDENTICAL_TO_01`），commit `8ebb93d803`，续跑构建并继续认证。理由：用户直接指令优先于 GOAL 的"停止"路径；修复与 01 分支内容相同 → 01 合入后 rebase 自然对齐（内容一致即空操作/可 drop）。PR_BODY 将披露该两文件为"预认证阻断修复（与 01 同款）"而非认证失败处置行 |
| D-7 | R3/复证 | `pi/knowledge/capability-{classification,hyperspectral,spectral}.md` 的再生成落在 GOAL Read-only 的 `pi/**（→ 04）` 下——裁决：GOAL Write scope 明列「派生数据（仅经其生成器再生成，不手改）」，且这 3 页是复证失败 `knowledge_drift::knowledge pages document only schema-declared parameters (#2317)` 的失败所指（由本 track #24 schema 修复引起；页面头注 "由 scripts/capability_knowledge_tool gen-pages 自动生成 — 手动编辑是缺陷（ADR 0154）"）。仅经生成器 `gen-meta`+`gen-pages` 再生成（3 页 diff 机械 `string[]`→`any[]`，9 个 sidecar 机械 `item_type` 移除/`type: any`），零手改；与 04 track 主题（mcp-http/pi 工具）无关 | 备选：不修（留红）或手改页面。拒绝：留红违反封闭处置；手改违反 ADR 0154 生成器契约。已在 PR_BODY 披露 |
