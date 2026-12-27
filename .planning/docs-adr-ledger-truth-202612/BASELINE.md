# BASELINE — docs-adr-ledger-truth-202612

Baseline captured 2026-12-27（worktree `../exp-rs-docs-adr-ledger-truth-202612`，基于 `origin/master`）。

## §0 · git / gh 基线

| 项 | 值 | 命令证据 |
| --- | --- | --- |
| `origin/master` | `12906c22f369301dbab64ea2630017aac7568027`（= GOAL 基线 `12906c22f`，无新提交） | `git fetch origin --prune && git rev-parse origin/master`；`git log --oneline 12906c22f..origin/master` → 空 |
| `gh auth` | 已登录（WindWang2，keyring） | `gh auth status` exit 0 |
| 开放 PR | **2 条**（GOAL 基线为 0，见 §1） | `gh pr list --state open --limit 50` |
| 本地 main 检出 | `8de0c23f44`（落后 origin/master；Phase 0 全部盘点已改在 worktree = `12906c22f3` 上做） | `git rev-parse HEAD master origin/master` |

## §1 · 开放 PR 文件级比对（Phase 0 第 3 步）

| PR | 分支 | 标题 | 与本 track 的重叠 | 处置 |
| --- | --- | --- | --- | --- |
| #3002 | `zcode/arch-debt-layer2-wrappers-and-direction-202612` | 架构债务第二层（GOAL 所述"01"） | **`docs/adr/0218-single-digest-and-verify-core.md`**（其 WP D 含"ADR 0218 追加'后续'段"）、`.gitignore`（双方各自追加白名单块，rebase 时平凡冲突可解） | **0218 让位**：本 track 不改该文件——"后续：中间层移除"一段由 #3002 自己追加（其 PR 正文 WP D 明列）。记 DECISIONS D-01。#3002 的 100 文件清单中**无新增 ADR 文件**（`docs/adr/` 仅 0218 一处修改）→ 无需为 01 预留号段 |
| #3003 | `zcode/hotfix-master-red-202612` | master 红热修（qgis_gui moc / 插件宿主不完整类型） | 5 个文件全在 `src/`、`tests/` → 与本 track 零重叠 | 无动作 |

Mission 覆盖度：两 PR 均不覆盖本 Mission ≥ 50%（一个是 refactor、一个是 build hotfix）→ 继续。其余 GOAL 提及的"02（Phase 8）"未开放。

**Phase 7 前复核（2026-12-28）**：开放 PR 增至 7 条（#3002–#3008）——#3002 仍开放（0218 让位与 D-08 前提不变）；新增 #3004–#3008 为 swarm 修复批次，文件清单经 `gh pr view --json files` 逐一核对与本 track 写范围（docs/adr、docs/development、docs/ui-architecture、CHANGELOG、AGENTS、.gitignore、scripts/dev/check_adr_ledger.py）**零重叠**、无一新增 ADR 文件。

## §2 · ADR 现状盘点（Phase 0 第 5 步）

命令（worktree 内）：

```
ls docs/adr/ | grep -E '^[0-9]' | wc -l          → 201
ls docs/adr/ | grep -E '^[0-9]' | cut -d- -f1 | sort | uniq -d   → 0213
```

- **编号文件全集**：201 份；**最高号 `0218-single-digest-and-verify-core.md`**。
- **重复编号**：仅 `0213` —— `0213-run-history-record.md`（由 **#2742** 于 2026-12-21 引入，与 #2744 同一 12-21 批量合入；#2872 是其 12-25 的追加修改 PR）与 `0213-session-resilience.md`（#2744，同批引入）。两份文件内容互不引用（`git grep` 无 `docs/adr/` 内命中）。**合入先后实际无法判定**（Phase 6 审查 F-1 修正）：GOAL 基线"#2872 12-25 09:45 早于 #2744 09:52"与证据矛盾——gh mergedAt：#2744 = 2026-12-21T15:07:19Z、#2872 = 2026-12-25T09:45:59Z；且 run-history ADR 的**进入 PR 是 #2742**（`gh pr view 2742 --json files` 含该文件），其 mergedAt 与 #2744 同秒（2026-12-21T15:07:19Z，批量合入、平行分支、无祖先关系：`git merge-base --is-ancestor 281507457a 63a620152e` → 非祖先）。→ **Autonomy default 2 字母序回退适用**：`0213-run-history-record.md`（r < s）保留 0213，`0213-session-resilience.md` 重编号——与 GOAL 写范围/gate 3/default 3 示例指定的落点一致。
- **空号**：`0215`、`0216`（前两波预留未用）；另有历史性未发放号 `0011`、`0013`–`0023`、`0168`–`0170`、`0173`（dedup 前 de facto 缺口，README 起始注记已述 0179 起重编号史）。README 只需对 0215、0216 作"预留未用"说明（gate 5）；历史缺口随重写后的索引导语一并如实说明。
- **README「Complete index」覆盖**：索引表止于 `0211` + 无编号文件 `agent-atomic-audit.md`；导语"generated 2026-12-09 … Numbering is unique — verified by …"为**已失效占位断言**（0213 撞号使其为假）。脚本比对结果：

  - **目录有、索引无（index_missing = 6）**：`0212-result-lattice-shared-algebra.md`、`0213-run-history-record.md`、`0213-session-resilience.md`、`0214-output-publish-and-convert.md`、`0217-export-vault-and-mcp-http.md`、`0218-single-digest-and-verify-core.md`
  - **README 链接指向不存在文件（broken_links = 0）**：全部 `](…md)` 链接均可解析；映射表中 33 组旧文件名是反引号文本（非链接），不构成断链。

## §3 · 引用盘点（Phase 0 第 6 步）

`git grep -n -F`（worktree，含 `.planning`）命中分类：

### `0213-run-history-record`（按钉住基线 12906c22f 实测 23 个文件：`.planning` 22 + track 外 1）

| 位置 | 类别 | 处置 |
| --- | --- | --- |
| `docs/development/master-residuals.md:86`（提及两份撞号文件 + "最高 0218 → 取 0219"） | **track 内更新** | WP-B：改写为处置后的事实（撞号已消除、benchmark ADR 已落） |
| `.planning/{arch-debt-layer1…, feature-run-history-center…, foundation-fast-suite-green-202612b, foundation-test-portability…, master-residual-deep-water…, run-history-cross-project…, security-output-transactions…, wiring-debts…}/…` | 历史记录 | **保留原文**（GOAL Read-only：`.planning/<其它 track>/**` 历史不改写），解引用由 README 映射承担 |

### `0213-session-resilience`（`.planning` 12 个文件；track 外 3 文件 3 处）

| 位置 | 类别 | 处置 |
| --- | --- | --- |
| `docs/development/session-resilience.md:5` `[ADR 0213](../adr/0213-session-resilience.md)` | **track 内更新** | WP-B：链接与编号改 0219 |
| `docs/development/master-residuals.md:86` | **track 内更新** | 同上（见 §3 第一表） |
| `CHANGELOG.md:286` "ADR `0213-session-resilience.md`; ui-architecture §39; …" | **track 内更新** | WP-B：文件名 token 替换为 `0219-session-resilience.md`（CHANGELOG 不在 gate 3 的 grep 路径表内，但属"`.planning` 之外的引用"，不改会留断链——记 DECISIONS D-07） |
| `.planning/…`（9 个文件） | 历史记录 | 保留原文 |

### 相关旁证（不属撞号引用，但影响"运行时文档一致"）

- 权威指南文件实为**根 `AGENTS.md`**（12 KB）；`CLAUDE.md`（10 行）与 `.agents/AGENTS.md`（11 行）是**纯指针 shim**（"Edit `AGENTS.md`, not this file"）。`AGENTS.md:74` 仍写 "**every number is unique**"（撞号期间为假）+ "33 renumbered duplicates"。GOAL 写的是 `CLAUDE.md` 与 `.agents/AGENTS.md`——按 shim 实情处置，见 DECISIONS D-06。
- `tests/`、`scripts/` 中无断言 ADR **文件名**的契约（`grep -rn '0213' tests/ scripts/` → tests/ 5 命中、scripts/ 0；命中均为裸编号注释或 TEST_CASE 名，无文件名常量）→ Autonomy default 2 的"测试文件名常量"分支不触发（审查 R-03 修正计数）。

## §4 · 无 ADR 的已实现决策盘点（Phase 0 第 7 步）

扫描 `gh pr list --state merged --search "merged:>=2026-12-20" --limit 60`（46 条命中，#2740–#3001）+ `.planning` 记录交叉核对，逐条判断：

| # | 决策 | 出处 | 改变架构/契约？ | 已被 ADR 覆盖？ | 处置 |
| --- | --- | --- | --- | --- | --- |
| 1 | **benchmark 覆盖词表 = truth 侧权威**（prediction 侧未知标签 skip + 计数，不扩矩阵轴）+ 缺失分母用精确 `missingEvaluable`（`ignoreLabels` 不进 OA 分母）+ `no_overlap` 改按样本 ID 重叠判定 | #2883（`.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010 / D-030；PR_BODY「语义裁决」#1；`docs/development/master-residuals.md` R6） | 是（评估契约语义） | **否**（`grep -l 'labelSet\|truth.{0,20}词表' docs/adr/*.md` → 空） | **新 ADR**（GOAL 指定）→ `0220-benchmark-label-vocabulary.md` |
| 2 | **atomic_fs 撕裂/腐坏 journal = 优雅丢弃**（journal 先于发布落盘+fsync，解析失败即证明崩溃在发布前、无物可回滚；`.bak` sweep 覆盖残余窗口；X-DATA-01-F15 fail-closed 方向被回撤） | #2881（上游正式裁定 `3e6c377442`）；#2883 D-048/D-051 写者侧加固（`.tmp`+fsync+原子 rename）让位上游 | 是（崩溃恢复契约；曾有真实两案之争且 fail-closed 被试过又回撤——"非显然的落选项"） | 否（ADR 0177 记录的是 workflow 检查点 journal 的同族原则，未覆盖通用 `atomic_fs` helper 的恢复语义裁决） | **新 ADR**（Mission"其它已实现但无 ADR 的决策"授权）→ `0221-atomic-journal-graceful-recovery.md` |
| 3 | **输出先写 staging 再原子发布**（staging dir + single rename、目标必须不存在、预算门） | `.planning/security-output-transactions-and-contracts-202612/BASELINE.md:45`；#2869 staged 输出推广 | 是 | **是——ADR 0214 §5 明文**（"Publish atomicity and budgets mirror export: staging dir + single rename, destination must not exist…"） | **不写**（GOAL 0220 条件不成立）；只在 PR_BODY「无需 ADR」表引用 0214 §5 |
| 4 | **51 模块注册表 / 按模块构建 / configure-time 校验** | #2876（已合入）+ #2993–#3001（Phase 0–7，已合入）；epic 仍延续于开放 #3002 | 是 | 否（`modules.json` 仅在 ADR 0218 中被顺带提及） | **待合入后再记录**（Autonomy default 2：决策仍在开放 PR 中演进——#3002 正改动模块图与包含方向）；现状已由 `docs/repo-layout.md`、`docs/architecture/module-map.md`、`AGENTS.md` §4 充分记录 |
| 5 | 依赖倒置钩子（`registerStacArchiveColdCopyVerifier`）、`platform/radiometric_vocabulary.h` 抽取、`mission_value_types.h` 抽取等 | #2993 | 否（解环的**机制**，非带取舍的裁决） | — | 无需 ADR |
| 6 | catalog STAC item 区间重叠语义（instant 保持半开窗口） | #2869（#2775） | 否（缺陷修复恢复既定契约，测试钉死） | — | 无需 ADR |
| 7 | 注册表无权威 FWHM 即 `hasFwhmNm=false`、不虚构光学参数（D-020） | #2883 | 否（数据诚实既有契约的对齐，测试钉死；归属 ADR 0157/0201 产品适配域） | — | 无需 ADR |
| 8 | 凭据脱敏掩码 `***@` / `[redacted]` 细节（D-054） | #2883 | 否（实现细节，归属 ADR 0213-run-history 的 scrubbing 决策与 #2866 网络=收口批次） | 部分 | 无需 ADR；PR_BODY 一句话说明 |

## §5 · 编号分配（Phase 0 复核结论，依 Autonomy default 3"先重编号、再新 ADR，连续不跳号"）

| 号 | 文件 | 来源 |
| --- | --- | --- |
| 0213 | `0213-run-history-record.md`（**保持原号**） | master first-parent 合并提交序可分辨：run-history 的合并提交 `453e7bd9ec`（#2742，2026-12-21T23:02:05+0800）早于 session-resilience 的 `61b0c992dc`（#2744，23:06:02+0800）4 分钟（gh mergedAt 同秒不可分）→ 先入者留原号；字母序回退（r < s）落点相同。GOAL 基线"09:45/09:52"陈述与证据矛盾已废弃（审查 F-1/R-07） |
| **0219** | `0219-session-resilience.md`（由 `0213-session-resilience.md` 重编号，slug 不变；头部加 `renumbered from 0213`） | WP-B |
| **0220** | `0220-benchmark-label-vocabulary.md`（新） | WP-C（GOAL 指定 slug；GOAL gate 4 原文写 `0219-…`，其自注"编号以 Phase 0 复核为准"→ 实际为 **0220**） |
| **0221** | `0221-atomic-journal-graceful-recovery.md`（新） | WP-C（§4 #2） |
| 0215 / 0216 | 保持空号，README 注明"预留未用" | — |

处置后最高号 = **0221**，下一个可用号 = **0222**。

## §6 · 范围外（OUT_OF_SCOPE）

- 本地 main 检出 `8de0c23f44` 落后 `origin/master`（仅本地事实，无需动作；全部工作在 worktree 进行）。
- 无需编译验证的改动存在 → 本 track 无 OUT_OF_SCOPE 的编译项。
