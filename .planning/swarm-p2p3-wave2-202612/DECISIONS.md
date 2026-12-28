# DECISIONS — swarm-p2p3-wave2-202612

Unattended mode: every decision taken without asking is recorded here (AGENTS.md §3.1 duty discharged).

| # | phase | decision | options considered | taken default & why |
|---|---|---|---|---|
| D-1 | P0 | `origin/master` 已从 GOAL 快照 `535b0b2ba` 前进到 `dec0e3d243`；worktree 建在 `dec0e3d243` 上 | (a) 停在旧基线 (b) 用新 origin/master | (b)——runbook step 1 明文 `origin/master`；#3015 已合入，其 deferred 集合按 GOAL 规则解除并回工作清单 |
| D-2 | P0 | configure 预设用 `linux-dev`（GOAL 写 `build-dev`，CMakePresets.json 无此名） | `linux-dev` / `dev-default` | `linux-dev`——AGENTS.md §2 指定且与 CI 无关；`dev-default` 面向 Windows。差异记 EVIDENCE.md |
| D-3 | P0 | wave1-disposed 只收非 `untouched` 行（161 条），`untouched` 19 条留在工作清单 | (a) 全收 183 行 (b) 剔除 untouched | (b)——"已处置集合"语义；untouched 明文"留后续波次"，本 track 即后续波次；gate 1 差异说明写入 EVIDENCE.md |
| D-4 | P0 | 分片顺序 = platform→foundation→engine-core→services→application→vendored；processing(112)/operators(84)/cli(31)/scripts(21) 等共 252 条入 REMAINDER | (a) 先啃 processing/operators 大头 (b) 广度优先覆盖五清单全模块面 | (b)——10×24 容量 < 494；gate 只需 ≥200 行且 open=0；广度优先保证五张清单每张都有处置行，engine 大头留 wave 3（PR_BODY 顶部声明） |
| D-5 | P0 | wave-1 `untouched` 的 19 条 engine 条目纳入本 track 可领取范围 | 排除 / 纳入 | 纳入——它们不在 wave1-disposed 集合，按封闭清单定义天然属于本 track；逐条处置时优先级照分片表 |
| D-6 | P0 | `scripts/local-gate.sh` 在 origin/master=dec0e3d243 不存在（wave-1 后被移除/改名），gate 7 无法原样执行 | (a) 从旧分支找回脚本执行 (b) not-executed 如实记录 + 用等价定向验证替代 | (b)——write scope 禁改 scripts/local-gate.sh；回找旧脚本执行属伪造门禁；PR_BODY 明示。等价验证 = 存在性断言 + 全部定向测试 |
| D-7 | P0 | gate 9 自检对 GOAL.md 执行：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` = **0** ✓ | — | 已验证（Phase 0） |
| D-8 | R1 | engine 清单含 15 条旧编号 `EN-16-P3-N` 行（gist 第二张表），按独立条目计数（总 463 ✓） | 丢弃 / 计入 | 计入——issue 声明 463 条必须对齐；处置时以行内引用的 `EN-16-P03-xx` 交叉标注 |
| D-9 | R1 | `_ODD_` 15 条（位置列"（见报告原文）"或复合路径）单独成桶放入 R11 | 散入各轮 / 单独一轮 | 单独一轮——它们需先从 gist 报告原文定位真实位置，批量处理省重复开销 |
| D-10 | P0 | 位置列指向根 `CMakeLists.txt` / `cmake/**` / `src/**/CMakeLists.txt` / `scripts/dev/check_*` 的条目：根 CMakeLists.txt 在 #3002 文件表内 → deferred-owned-by-3002；其余 write-scope 排除项（→01/02 track）→ wontfix-with-reason 并注明路由 | 直接改 / 排除 | 排除——GOAL Write scope 是硬边界；状态词表里无"deferred-to-track"，wontfix-with-reason 附"路由到 01/02"是唯一封闭态 |
