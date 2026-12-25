# DECISIONS — foundation-test-debt-p2p3-burn-202612b

unattended 模式下每条已采纳决策的台账（GOAL 覆盖 AGENTS.md 的"surface options"义务由此履行）。

| # | 日期 | 决策点 | 选项 | 采纳 | 依据 |
|---|---|---|---|---|---|
| D-001 | 2026-12-26 | GOAL「Build entry」写的 preset 名 `build-dev` 在 `CMakePresets.json` 中不存在 | (a) 按 GOAL 字面找 build-dev；(b) 用仓库实际开发 preset `linux-dev`；(c) 自建新 preset | (b) `linux-dev`（AGENTS.md §2 canonical，Ninja、binaryDir `.build/linux-dev`、build jobs 2） | GOAL 的意图是"经 CMakePresets.json preset 配置"；`build-dev` 是 stale 名称（defect D-028 同类）。GOAL 同时规定 `.build/<preset>` 语义，`linux-dev` 满足。不新增选项（Autonomy default #7） |
| D-002 | 2026-12-26 | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 在当前树中不存在（Phase 0 步骤 5 指定阅读） | (a) 停止等待；(b) 记录 not-found，以 gist + #1751 裁决为重复清偿防线继续 | (b) `find` 全树无命中，记入 EVIDENCE.md；重复清偿防线 = 清单条目逐条对照当前 master 源码 + #1751 sleep 对照表 | 文件缺席是事实；GOAL 的目的是"避免重复清偿"，该目的由逐条复现 + 处置台账达成 |
| D-003 | 2026-12-26 | #1751 sleep 裁决的适用范围 | (a) 删除所有 sleep；(b) 按 PR_BODY.md「sleep 对照表」分类处置 | (b) 负向 oracle（48 处）与 deadline-loop（5 处）sleep 保留；清单中要求删除这类 sleep 的条目 → `wontfix-superseded-by-1751` | `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md:189-` 明文；GOAL Autonomy default #2 |
| D-004 | 2026-12-26 | 首次 commit 内容：runbook 第 2 步说「.gitignore 与 GOAL.md」，Phase 0 步骤 7 说「GOAL.md + BASELINE.md」 | (a) 严格最小（只 .gitignore+GOAL.md）；(b) 超集：.gitignore + GOAL.md + BASELINE.md + gist 副本 + review_list.tsv | (b) 超集同时满足两处表述；gist 副本与 TSV 是 BASELINE.md 的数据来源，commit 后 `import_review_list.py --check` 才能自包含运行 | runbook「一并」为下限非上限；导入脚本本体随 R1 commit |
| D-005 | 2026-12-26 | `git check-ignore -v` 对否定模式（`!*.md`）返回 0 且带输出，与 runbook「确认无输出（exit 1）」字面不符 | (a) 视为失败改写 .gitignore；(b) 用语义等价断言替代 | (b) `git check-ignore -q <file>` 退出码 1（未被忽略）+ `git add --dry-run` 显示文件可加入 → 白名单生效；verbose 模式对否定模式总是打印匹配行，属 git 行为非白名单失效 | runbook 的意图是"GOAL.md 必须可跟踪"，两条实证命令均通过 |
| D-006 | 2026-12-26 | 本机 RSS/负载触发器可测性 | (a) 记 not-executed 并无条件 -j2；(b) Linux 上用 `ps`/`uptime` 实测并按阈值降 -j1 | (b) Linux 宿主可测（`free`/`ps`/`uptime`），构建期间 60s 周期日志 CPU/RSS，RSS > 70% 或 load > 24 时降 -j1 | GOAL Build resources 硬规则；16 核 62 GB 共享宿主 |
