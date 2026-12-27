# DECISIONS — docs-adr-ledger-truth-202612

Unattended 模式：此处记录每个"可选方案 + 实取默认"，替代向用户提问（GOAL Operating envelope）。

| # | 事项 | 备选 | 实取 | 依据 / Phase |
| --- | --- | --- | --- | --- |
| D-01 | 开放 PR #3002 重叠 `docs/adr/0218-single-digest-and-verify-core.md`（其 WP D 自己追加"后续"段） | (a) 本 track 也改 0218（撞车）；(b) 让位 | **(b) 让位**：本 track 不触碰 0218；"后续：中间层移除"段由 #3002 落，PR_BODY 注明。两 PR 均未新增 ADR 文件 → 不预留号段 | Phase 0；GOAL Phase 0 第 3 步 |
| D-02 | 0213 撞号保留方 | (a) 按合入时间；(b) 字母序（Autonomy default 2 的回退） | **(a) 按合入时间**：#2872 `0213-run-history-record.md` 2026-12-25T09:45Z 早于 #2744 `0213-session-resilience.md` 09:52Z（`gh pr view` mergedAt 可判定）→ 后者重编号，字母序裁决不触发 | Phase 0；Autonomy default 1 |
| D-03 | 新 ADR 编号 | GOAL gate 4 字面写 `0219-benchmark-label-vocabulary.md` | **先重编号后新 ADR**（Autonomy default 3 明令 + 其自带示例 `0219-session-resilience.md`）→ session-resilience=0219、benchmark=**0220**、atomic-journal=**0221**；gate 4 按其自注"编号以 Phase 0 复核为准"落到 `0220-benchmark-label-vocabulary.md` | Phase 0 复核 |
| D-04 | "staged 输出发布"ADR（GOAL `0220-staged-output-publication.md`，仅当未被 ADR 记录时写） | (a) 写；(b) 不写 | **(b) 不写**：ADR 0214 §5 已明文 "staging dir + single rename, destination must not exist, ≤500 items, manifest `sicnu.stac-publish/1`"；GOAL 条件不成立，只入 PR_BODY「无需 ADR」表 | Phase 0 §4 #3 |
| D-05 | atomic_fs 撕裂 journal 恢复裁决是否新 ADR | (a) 不写（已有 #2881 PR 正文 + atomic_fs.h 注释）；(b) 写 | **(b) 写 `0221-atomic-journal-graceful-recovery.md`**：真实两案之争且 fail-closed 被试过又回撤（"非显然的落选项"，ADR-FORMAT "Rejected alternatives" 命中）、契约难以回退、已实现已合入、无 ADR 覆盖（ADR 0177 只覆盖 workflow 检查点族）。Mission"Phase 0 盘点出的其它…各补一份简短 ADR"明文授权 | Phase 0 §4 #2 |
| D-06 | 运行时文档注记落点：GOAL 写 `CLAUDE.md` 与 `.agents/AGENTS.md`，但两者在 origin/master 上是**纯指针 shim**（各 10 行，"Edit `AGENTS.md`, not this file"），"每个编号唯一 / 33 renumbered duplicates"的过期文本实际在**根 `AGENTS.md:74`** | (a) 照 GOAL 字面改两个 shim；(b) 改根 `AGENTS.md` 的 §4 句子，shim 不动 | **(b)**：注记更新在它实际所在处（根 AGENTS.md）；向 shim 添加带最高号的句子会把一个必然过期的数字（X-DOC-01-F01 明言）复制三份并违背 shim 自身的"勿编辑"声明。gate 6 按其实质（注记行与 `ls docs/adr` 一致）对根 AGENTS.md 验证，偏差在 EVIDENCE/PR_BODY 如实声明 | Phase 0 §3 |
| D-07 | `CHANGELOG.md:286` 与 `docs/development/master-residuals.md:86` 的处置 | (a) CHANGELOG 不在 GOAL 写路径表内，不动；(b) CHANGELOG 文件名 token 替换；master-residuals 仅换文件名 | **(b) 两处都改**：CHANGELOG 的 `0213-session-resilience.md` 在重编号后成为断链（goal-01 dedup 先例"cross-references updated in place"）；master-residuals R6 节除文件名外还断言"ADR 未落 / 最高 0218 / 取 0219"，本 track 完成后即成假话——台账说谎正是本 track 要消灭的事，故按处置后事实改写该节末条（内容最小、只述本 track 落地的事实） | Phase 2/3 |
| D-08 | 51 模块注册表是否补 ADR | (a) 现在补；(b) 待 #3002 合入后补 | **(b) 待合入后再记录**：决策仍在开放 PR #3002 中演进（模块图、包含方向门禁），Autonomy default 2"仍在开放 PR 中 → 不写 ADR"；现状由 repo-layout / module-map / AGENTS.md §4 记录 | Phase 0 §4 #4 |
| D-09 | 检查脚本形态 | (a) 只报退出码；(b) 摘要行 + `--json` | **(b)**：stdout 首行 `duplicates=N index_missing=N broken_links=N`（满足 gate 1 的字面子串），`--json` 输出明细数组。三项检查：①编号唯一；②「Complete index」节覆盖目录内全部编号文件；③README 内全部 `](…)` 相对链接可解析（映射表反引号旧名不算链接）。0215/0216 空号不报错。仅 Python 标准库 | Phase 1 |
| D-10 | README 导语改写幅度 | (a) 保留"generated 2026-12-09 / Numbering is unique"旧断言；(b) 重写 | **(b) 重写**：旧断言已被 0213 撞号证伪（GOAL Write scope："删除已失效的占位段落"）；新导语如实记录：两次 dedup 史、验证方式改指 `scripts/dev/check_adr_ledger.py`、0215/0216 与历史缺口"预留未用/未发放" | Phase 3 |
