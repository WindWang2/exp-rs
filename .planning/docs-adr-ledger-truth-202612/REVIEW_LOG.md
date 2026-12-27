# REVIEW_LOG — docs-adr-ledger-truth-202612

三份只读审查（GOAL：子代理 ≤3，各一职，不再派生）。子代理失败或返回空时主代理内联补审（本 track 未触发：三份均成功返回）。

## 审查 #1 · 基线复算（Phase 0 独立复核）

- 状态：已完成（返回 9 项：P0=0 / P1=1 / P2=3 / P3=5；按当时 HEAD `6346f3247b` 复算）。其"复核一致"清单独立复算通过：203 = 201+2、重复集与缺口集逐项相符、脚本与独立 comm 双向一致、track 外引用处置与 `.planning` 零改动、7 个提交文件集与声明一致、`git diff --stat origin/master -- src tests cmake pi` 为空、§4 全部核验（0214 §5 实文、benchmark_runner.cpp 实存符号、#2883/#2881 MERGED、`3e6c377442` 为 origin/master 祖先、#3002 仍开放）。

## 审查 #2 · 对抗审查

- 状态：已完成（返回 5 项：P0=0 / P1=2 / P2=1 / P3=2）。
- 核对通过项（原文摘要）：全仓 `.planning` 外无任何指向 `0213-session-resilience` 的残留文件名/链接（唯一命中 = README 映射行本体（:39））；其余全部裸编号 `ADR 0213`（CHANGELOG :25/:164/:186/:366、ui-architecture :976/:1022、docs/cli/history.md、conversation-recovery.md、src/tests 注释）语义均指 run-history，保留正确；两处声明范围外的 `(ADR 0213)` 注释未动、src/tests/cmake/pi 对 origin/master 零 diff；ADR 0219 正文与原 0213 逐字一致（仅标题行 + Renumbered 行）；头部/README 映射/AGENTS.md 三方口径一致；ADR 0221 与 #2881 裁决（`3e6c377442` 实存、PR MERGED）、D-048/D-051、`publishStagedGroup` `.bak` sweep、`writeJournalFile` `.tmp`+fsync+原子 rename 一致；ADR 0220 与 #2883（MERGED）裁决一致且所引函数/计数器名均在 benchmark_runner.cpp 实存；ADR 0177/0213-run-history/0214/0218 与新 ADR 无矛盾；AGENTS.md §4 四项声明逐项与 `ls docs/adr` 实况相符、无旧残句；README 索引八行标题与文件首行逐字一致；`check_adr_ledger.py` 实跑 exit 0 且行为与描述相符。

## 审查 #3 · Standards / Spec 审查

- 状态：已完成（返回 4 项：P0=0 / P1=2 / P3=2；gate 1–7、9 全部 PASS，3b/6 两处声明偏差经其独立核验属实且理由成立；gate 8 当时 FAIL = 审查时尚未落盘——本文件即其整改）。
- 格式正面结论：ADR 0220/0221 符合 ADR-FORMAT（标题形态、节皆承载实质、编号=最高+1）；0219 重命名合规（`git diff -M` 相似度 97%，仅标题行+Renumbered 行，slug 未变）；分配顺序符合 Autonomy default 3（0218→0219→0220→0221 连续不跳号）；AGENTS.md 新句可执行、事实性、六词零命中；七件套齐备。

## 发现登记表

| 审查 | ID | 级别 | 发现 | 处置（fixed / justified） |
| --- | --- | --- | --- | --- |
| #2 | F-01 | P1 | master-residuals「接手清单」第 1 条仍指示新建 `0219-benchmark-…`（已落 0220 且照做会复现撞号形态） | **fixed**（commit `6346f3247b`）：改写为"已落 0220（2026-12-27 本 track）"并补 D-058 引用 |
| #2 | F-02 | P1 | 同清单第 3 条仍称"0213 撞号（范围外，登记）需补登记"，与 R6 节"已处置"自相矛盾 | **fixed**（同上）：改写为已处置 + README 映射 + check 脚本指针 |
| #2 | F-03 | P2 | ADR 0221 缺 D-048 明载的 carve-out：oversize/unreadable journal 仍 fail loud（源码 `atomic_fs.cpp` 两处 throw "journal kept" 实存） | **fixed**（同上）：Decision 补 Carve-out 句、Consequences 注明该 throw 是有意边界 |
| #2 | F-04 | P3 | ADR 0220 的 `no_overlap` 判据溯源不全（实出 D-058/终跑明细 #1，非 D-010/D-030） | **fixed**（同上）：Status 行补 D-058 与 PR_BODY「终跑原始失败去向明细」#1 |
| #2 | F-05 | P3 | README 导语 "fifth/sixth-wave GOALs" 波次归属不可按字面核实，与本 track 自述"前两波"不一致 | **fixed**（同上）：改为 "earlier waves' GOALs" |
| #3 | F-1 | P1 | **合入先后事实错误**：GOAL 基线"#2872 12-25 09:45 早于 #2744 09:52"与证据矛盾（gh mergedAt #2744 = 2026-12-21T15:07:19Z < #2872 = 2026-12-25T09:45:59Z；run-history ADR 进入 PR 实为 #2742，mergedAt 与 #2744 **同秒**，批量合入、平行分支、`git merge-base --is-ancestor` 非祖先）→ 先后**不可判定**；落点本身无须翻案（字母序 r < s，且 GOAL 写范围/gate 3/default 3 示例三处均指定重命名 session-resilience；翻转将违反 gate 7 src/tests 零 diff） | **fixed**（commit `6346f3247b`）：README 第二批说明、0219 Renumbered 行、BASELINE §2、DECISIONS D-02、EVIDENCE Phase 0 第 4 行、PR_BODY 六处改写为 "合入先后不可判定 → Autonomy default 2 字母序回退"的如实陈述；EVIDENCE 同步补 gh pr view 2742/2744、git log --diff-filter=A、merge-base 三条复现命令 |
| #3 | F-2 | P1 | gate 8 断言先于事实：REVIEW_LOG 当时全"待执行"、EVIDENCE/PR_BODY 已写 "P0/P1 = 0" | **fixed**：三份审查全部完成后回填本文件（即此处）、EVIDENCE「Completion gate 断言汇总」与 PR_BODY 结论行；gate 8 grep 口径按登记表实测 |
| #3 | F-3 | P3 | EVIDENCE Phase 0 命令转写失真：`grep -iE 'labelSet\|词表'` 在 `-E` 下 `\|` 为字面竖线（必然空结果）；断言本身经审查独立复核为真 | **fixed**（commit `6346f3247b`）：改为可复现的 `git grep -l -i -e labelSet -e 词表 -- docs/adr` 形式 |
| #3 | F-4 | P3 | AGENTS.md 注记内嵌 top/next 硬编码与 X-DOC-01-F01 张力 | **justified**：GOAL Write scope 与 gate 6 明文要求该两数字；同句自带 "ls docs/adr 为准" 权威规则与 check 脚本指针，属规范内缓存、自含缓解（审查自己的建议即"无需处置"） |

| #1 | R-01 | P1 | BASELINE §5 编号表 0213 行仍以已废弃的"#2872 09:45Z 早于 #2744 09:52Z"为据，与 §2/D-02 修正口径矛盾 | **fixed**：改写为 first-parent 合并提交序（453e7bd9ec 23:02:05 早于 61b0c992dc 23:06:02 +0800）+ 字母序同落点双支撑 |
| #1 | R-02 | P2 | BASELINE §2 bullet 前半仍称 run-history ADR "#2872 12-25T09:45Z 合入"（实为 #2742 于 12-21 引入） | **fixed**：前半改"#2742 于 2026-12-21 引入，与 #2744 同批；#2872 是 12-25 追加修改 PR" |
| #1 | R-03 | P2 | "`grep -rn '0213' tests/ scripts/` → 0 命中"为假（tests/ 实 5 命中，均裸编号注释/TEST_CASE 名；scripts/ 0） | **fixed**：BASELINE §3 与 EVIDENCE 两处改为实测计数并注明无文件名常量（结论不变） |
| #1 | R-04 | P2 | BASELINE §3 引用计数失实（14→23、9→12、4 处→3 处） | **fixed**：主代理按钉住基线 `12906c22f` 复测确认（22+1 / 12 / 3 文件 3 处）后改写 |
| #1 | R-05 | P3 | gate 3b/映射行行号漂移（README:37 → :39） | **fixed**：EVIDENCE 与 REVIEW_LOG 摘要统一更新 |
| #1 | R-06 | P3 | shim 行数"各 10 行"不准（10/11 行） | **fixed**：BASELINE §3 改"10 行 / 11 行" |
| #1 | R-07 | P3 | "合入先后不可判定"可再精确：first-parent 合并提交序可分辨（#2742 早 4 分钟），两种读法落点相同 | **fixed**：README 注、0219 头、D-02、BASELINE §2/§5、EVIDENCE、PR_BODY 全部升级为"合并提交序先入 + 字母序同落点"的更强真实理由（比"字母序回退"更优：default 1 在正确事实下直接成立） |
| #1 | R-08 | P3 | "开放 PR 2 条"为 2026-12-27 时点快照，Phase 7 前已 7 条 | **fixed**：BASELINE §1 加 Phase 7 复核附录（#3002 仍开放；#3004–#3008 零重叠、无新增 ADR——主代理逐 PR `--json files` 核对）；EVIDENCE 加复核行 |
| #1 | R-09 | P3 | REVIEW_LOG 未提交（登记进行中） | **fixed**：随本登记一并提交 |

## 结论


- 审查 #1：P0 = 0，P1 = 1，P2 = 3，P3 = 5（全部 fixed）
- 审查 #2：P0 = 0，P1 = 2，P2 = 1，P3 = 2（全部 fixed）
- 审查 #3：P0 = 0，P1 = 2，P3 = 2（fixed = 3，justified = 1 即 F-4；gate 8 的 FAIL 即本文件未落盘所致，已整改）
- **终版：18 项发现（P1 = 5，P2 = 4，P3 = 9）全部 fixed or justified，开放 P0/P1 = 0；`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。**

复核（主代理）：修复后重跑 `python scripts/dev/check_adr_ledger.py` → `duplicates=0 index_missing=0 broken_links=0`（exit 0）；`git grep -n -F '0219-benchmark' -- docs` → 0 命中；`grep -E "尽量|适当|必要时|合理|充分|酌情" AGENTS.md docs/adr/0219-*.md docs/adr/0220-*.md docs/adr/0221-*.md docs/adr/README.md` → 0 命中。
