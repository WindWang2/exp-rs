# REVIEW_LOG — testenv-and-ci-queue-governance-202612

三份独立只读审查（GOAL Phase 6，subagents ≤ 3，均未再派生子代理）。审查对象：`git diff origin/master...HEAD`（037467c970 之前为 8090aac8e9）+ 新脚本五件 + 文档。

## Review #1 — 基线审计复核（子代理 #1，Phase 0 独立复算）

**工具限制**：该子代理无 shell 权限，gh 类项目由主代理亲验补位（下文）。可复核项全部 CONFIRMED：

- 工作流盘点（对照 pre-change 文件）→ **CONFIRMED**：ci.yml 8 job 超时/依赖矩阵逐行命中；原 concurrency per-SHA 形态与 BASELINE §5.1 一致；platform-tests-optin 无 concurrency 一致
- 标签盘点 → **CONFIRMED**：5 个别名、`:204` FAST 默认、LABELS 76 行，全部一致
- 队列统计与开放 PR → 子代理无法独立复核 → **主代理亲验**：`gh api runs?page=1&created>=2026-12-09` page1 仍 100/100 queued（23:2x CST，与 BASELINE 一致）；开放 PR 新出现 #2537，files 仅 `tests/test_science_context_concurrency.cpp` —— 与写范围零重叠，无需剔除
- findings：2×P3（`:22305 附近`实为 `:22308` —— "附近"措辞宽容，nit；dispatch-only 标注准确无问题）

**VERDICT: baseline-accurate（0 discrepancies）**

## Review #2 — 对抗审查（子代理 #2，YAML 语义/过滤闭包/脚本安全）

四问裁定：Q1 并发语义 —— 表达式合法、分支斜杠组名合法、required master run 不可能被永久饿死（cancel-in-progress=false 下 running 永不腰斩、最新 push 的 pending 必然存活）；代价 = 中间 commit 无结论（docs §2 已明示），无 P0。Q3 queue_report 无 findings。Q4 文档其余声明一致。

| 级别 | ID | 位置 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| P1 | A2-1 | pi-runtime.yml paths | `current-architecture-docs.test.mjs` 逐字断言 3 个 docs 文件，不在过滤闭包 —— docs-only 改动静默跳过验证 | **fixed**（037467c970）：PR+push 两处 paths 补 `docs/agent/pi-adapter.md`、`docs/development/pi-product-agent/README.md`、`docs/adr/0122-pi-spatial-intelligence-layer.md`；docs §3 同步 |
| P1 | A2-2 | prepare_managed_env.sh | 逻辑 `pwd` 使仓库内符号链接 Root 通过文本检查逃逸；`rm -rf` 落靶外 | **fixed**：`realpath -m`/`pwd -P` 物理解析先行、验证后才 mkdir；实测 symlinked root 被拒且 `/tmp/x-evil` 未创建 |
| P1 | A2-3 | prepare_managed_env.ps1 | `GetFullPath` 纯文本不解 reparse point，同类逃逸 | **fixed**：`Assert-NotReparsePoint`（LinkType 探测）挡 Root 与 stage dir；实测 symlink root exit 2、正常 root 仍 `unchanged` exit 0 |
| P2 | A2-4 | audit_labels.py | 驱动文件在而正则失配 → 静默丢失、--strict 假绿 | **fixed**：驱动存在但零命中 → `errors` 硬错误 exit 1 |
| P3 | A2-5 | prepare_managed_env.sh:34 | mkdir 先于检查，拒绝路径仍被创建 | **fixed**（随 A2-2 顺序调整；实证 `/tmp/x-evil` 未创建） |
| P3 | A2-6 | flake_watch.ps1:49 | ctest 缺失/空选择实际 exit 1 而非文档化的 3 | **fixed**：try/catch CommandNotFound + stderr 直写，退出码确为 3 |
| P3 | A2-7 | docs §8 | 表题"ci.yml 现状"含他 workflow 的 job | **fixed**：改题"三条工作流全部 job"，行内标注归属 |

**VERDICT: 7 findings (max P1) → 全部 fixed**

## Review #3 — Standards/Spec 审查（子代理 #3）

**重要方法论纠偏**：该子代理无 shell 权限，用陈旧 `main/` 检出对照导致两条 P1 实为**误报**——主代理以权威 `git diff origin/master...HEAD --name-only` 复核：diff 仅含 CHANGELOG.md、docs/ci/queue-governance.md、3 工作流、.gitignore、.planning/**、scripts/ci/**，**全部在写范围内**。`tests/test_algorithm_meta_primary_kind.cpp` 与 pi-runtime.yml 的 node --test 行均为上游 commit（如 `41aeb60237` #2410）经 rebase 带入，不在本 track diff 中。

| 级别 | ID | 发现 | 处置 |
| --- | --- | --- | --- |
| P1 | S3-1 | tests/CMakeLists.txt 非 LABELS 块 + 新测试文件疑似范围违规 | **refuted**：权威 diff 不含 tests/CMakeLists.txt —— 上游代码，非本 track 改动 |
| P1 | S3-2 | pi-runtime.yml node --test 行疑似超块改动 | **refuted**：同上，上游 merge 带入；本 track 对该文件的 diff 仅 concurrency/paths（+后续 P1-1 闭包修复行） |
| P3 | S3-3 | flake_watch RSS 机制偏重 | **justified**：峰值 RSS 记录是 spec 明示交付物（GOAL Mission/工作包 D），非投机性建造 |
| P3 | S3-4 | EVIDENCE `OUT_OF_SCOPE` 节与 configure 退出码待补 | **fixed**：本节落笔时补齐（见 EVIDENCE 末节） |
| P1-spec | S3-5 | REVIEW_LOG.md/PR_BODY.md 缺失 | **fixed**：本文件与 PR_BODY.md 就位 |
| P2-spec | S3-6 | PLAN.md 状态漂移 | **fixed**：随本 commit 更新 |

Gate 状态表（子代理 #3 版本，主代理复核确认）：1 ✅ 2 ✅ 3 ✅ 4 ✅ 5 pending（构建中）6 ✅ 7 本文件就位后 ✅ 8 ✅。

## 严重度汇总（gate 7 口径）

- P0 发现数：0；P0 open 数：0
- P1 open 数：0（A2-1/A2-2/A2-3 fixed；S3-1/S3-2 refuted；A2-4 及更低级别 fixed/justified）
- gate 7 的 grep 口径（管道符包裹的严重度 token + open 后缀）在本文件命中数必须为 0 —— 本汇总特意不用表格而用bullet 形态，避免汇总行自身误命中。
