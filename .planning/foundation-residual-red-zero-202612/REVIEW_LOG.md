# REVIEW_LOG — foundation-residual-red-zero-202612

格式：每份审查一节，逐条 `| ID | 级别(P0-P3) | 位置 | 发现 | 处置 | 状态(open/fixed/justified) |`。gate 9 要求 P0/P1 = 0（`grep -cE '\| P0 \||\| P1 \|.*open' 本文件` → 0）。

## 审查 #1 · 基线独立审计（子代理，只读）

- **执行**：Phase 0（2026-12-27），只读审计 89 次工具调用，全程未改文件；任务 = 独立核对 GOAL 11 项线索与 pristine 树事实。
- **产出**：BASELINE.md §6（7 条线索偏差 a–g，全部以实测为准修正）+ §5（#2991 遗留现状：0219 仍缺、0213 撞号仍在）。
- **价值**：阻止了两处错误处置——item-10 若按「pi 列表已含 mission」会误记 closed-as-passing（实际仍红，见 §6.b）；item-9 影响面若按「human_only 步骤引用算子」会改错层（实际算子只在 operators[] 元数据，见 §6.e）。
- **发现清单**：无 P0/P1。审查发现本身已全部转化为处置依据（§6 表第 4 列）。

## 审查 #2 · 对抗性代码审查（子代理，只读）

- **执行**：（待 Phase 6——完成后回填本节）
- **范围**：本 track 全部 diff（b5abf72570…HEAD）+ 未提交解锁（#3003 5 文件，核对零入库）+ .planning 证据链一致性。
- **发现清单**：

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| （待回填） | | | | | |

## 审查 #3 · Standards / gate 合规审查（子代理，只读）

- **执行**：Phase 6（2026-12-28），只读；65 次工具调用；不触碰 `.build/`、不运行测试二进制、不读 CI/check 状态。产出 10 条 gate 对照表 + 25 条发现（1×P0、6×P1、8×P2、10×P3）。
- **范围**：GOAL 10 条完成 gate 逐条对照；AGENTS.md §1–§3；#3003 让位协议；oracle 不减弱（机械 set-diff）。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| F-01 | P0 | EVIDENCE:74-75,167；BASELINE:69-70；ledger:132-133 | `closed-as-passing` for m2/batch 基于子集正则——`'M2 Dialogs'` 跳过 Batch A/B（含 `minimumWidth>=500`），`'Batch (dialog\|run)'` 跳过两个 `[layout]` 用例 | 全覆盖复跑：batch **7/7 绿**（closed-as-passing 成立）；**m2 实红**（`M2 Batch B :550` → `0 >= 500`）→ 归因 #2928 迁移遗漏，产品修复 `SicnuUi::polishDialog(this,560)`（D-010），断言不动 | fixed |
| F-02 | P1 | .gitignore:1066-1067；allowlist.json | allowlist.json 被 md-only 白名单忽略 → 干净检出 gate-3 命令 exit 2 | `.gitignore` 追加 `!…/allowlist.json`（先例 `verify-chain-r4/*.sh`）；`git add -n` 实测可暂存；gate 3 复验 0/1（D-012） | fixed |
| F-03 | P1 | PR_BODY:30 | 预判 `local-gate --fast → exit 0`，EVIDENCE 零记录 | PR_BODY 改为「待运行，回填退出码」；Phase 5 实跑后回填 | fixed |
| F-04 | P1 | PR_BODY:29 vs EVIDENCE:154 | 预判 `failed=0` 而 attempt-2 未完成 | 改为「FAST_SUITE 结果待回填」占位；完成后以真实计数替换 | fixed |
| F-05 | P1 | EVIDENCE:149 | 「重建结果：（见下）」悬空，嵌入 lane 重建无记录 | 粘入 EMBED2_EXIT=0 + 6 个 Linking 行 + 夹具归档说明 | fixed |
| F-06 | P1 | EVIDENCE:166-167；BASELINE:72-73 | mission 记 4/4 但二进制 6 用例；obia 11/14 | 二进制全量：mission **6/6（123 断言）**、obia **14/14（120 断言）**；ledger/BASELINE 同步 | fixed |
| F-07 | P1 | test_build_wiring_drift.cpp Rule 3 | 放宽接受任意 `tests/<sub>/CMakeLists.txt`，注释"Rule 1 已要求可达"为假（Rule 1 只扫 src/）→ 孤儿目录可洗白未注册源 | 抽取 `reachable_cmakelists_dirs()`（Rule 1/3 共享 BFS）；Rule 3 只接受可达子目录；新增 mutation SECTION「仅当 subdir 被接入时接受」（孤儿红 / tests 接入绿 / 根接入绿 3 断言）；全量 12/12、96 断言 exit 0 | fixed |
| F-08 | P2 | EVIDENCE:87-90；DECISIONS | GOAL 要求 lab14「二选一并记录依据」无 D 条；三处交叉引用指向不含该裁决的编号 | 补 **D-011**（第三路径 = 不并入，依据 §6.e 前提不成立）；三处引用统一指向 D-011 | fixed |
| F-09 | P2 | BASELINE §3/§4 | §4 占位；§3 未粘原文 | §4 粘入命令来源 + 修复前错误原文 + 修复后 0 字节/rc=0；§3 追加两层 ld 原始错误行 | fixed |
| F-10 | P2 | EVIDENCE OUT_OF_SCOPE | 「暂无」但 §5 记两条范围外残余 | 新建 O-1…O-5 表（ADR 0219 缺、0213 撞号、3 条说明性） | fixed |
| F-11 | P2 | EVIDENCE:43-44,110 | RSS「待补」；两处陈旧占位 | RSS 标 **not-executed**（监视器 211 采样 RSS 字段全空——表达式缺陷，诚实标注）；load 峰值 22.12；两处占位关闭 | fixed |
| F-12 | P2 | EVIDENCE 全文 | 缺 `git status --porcelain` 粘贴与 rebase 记录 | 新增「git status --porcelain」节（每次提交后恒为 #3003 的 5 文件）；rebase 记录 Phase 7 回填 | fixed |
| F-13 | P2 | DECISIONS D-002 | 称「零重叠」但 `.gitignore` 与 #3002 同基各加 5 行于 EOF（后 rebase 者必冲突）；新 probe 用例消费 #3002 域内 `network_probe.h:78` 声明 | D-002 增补（见下）；Phase 7 rebase 冲突预案：`.gitignore` 冲突 = 两侧都保留（both hunks） | fixed |
| F-14 | P2 | EVIDENCE:133,163 | mutation 红→绿无命令；`-R 'build wiring drift'` 11/11 不含 mutation 用例 | 粘入二进制全量命令 + run1 exit 42 三 SECTION 红 + 终局 12/12 96 断言 | fixed |
| F-15 | P2 | EVIDENCE:48,52 | gate 2 要求"命令与输出粘入"，修复后仅摘要 | BASELINE §4 + EVIDENCE 粘入：`PROBE_AFTER_RC=0`、输出 0 字节、`rg` rc=1 | fixed |
| F-16 | P3 | BASELINE:72 | mission needle 原/新/依据未按 §2 三元组形式 | §2 行 4 重写为「原断言 / 新断言 / 依据」三元组 | fixed |
| F-17 | P3 | DECISIONS D-005 | 0 入站引用 | ledger 头注 + PLAN 引用 D-005 | fixed |
| F-18 | P3 | commit 167658e6b1 | 提交信息漏列两个文件（gdal_errors include、network_probe 新用例） | 不改写历史（无 force push）；EVIDENCE 注明 | justified |
| F-19 | P3 | PR_BODY:4 | no-CI 声明非字面 | 改为字面「未使用 CI，验收全部来自本地命令」 | fixed |
| F-20 | P3 | ledger:136 | 行 5 `fixed` 却带非空剩余缺口 | 改为 `fixed`（测试链接序；①归 #3003），缺口「无」 | fixed |
| F-21 | P3 | DECISIONS D-006；PR_BODY:23 | 未声明本地 gui 修复是与 #3003 **不同**的实现（功能等价；#3003 更稳健） | D-006 增补一句：①为不同实现、合并时以 #3003 版本为准 | fixed |
| F-22 | P3 | test_build_debt.py:773-776 | 豁免按 `source` 键，已登记源新增编译目标不告警 | 记入 OUT_OF_SCOPE O-5（超出 GOAL 范围） | justified |
| F-23 | P3 | test_build_wiring_drift.cpp:3153 | Rule 13 显式 moc 认可是目标级而非头级 | 与既有 AUTOMOC 粒度一致 | justified |
| F-24 | P3 | 6 处 hunk | 写范围清单之外的最小改动（WIN32 jsoncpp 行、3 处 drift include、INFO→toStdString、toUnicode 重载） | D-006 增补逐文件说明 | fixed |
| F-25 | P3 | EVIDENCE:134 | 「修复见下节」指向不含逐条的内容 | 粘入 3 条真实漂移修复（rule 10/11/12 各 file→rule） | fixed |

- **结论**：P0 1 条（已修复：item-1 从 closed-as-passing 改判为 fixed + 产品修复）；P1 6 条全部 fixed；gate 1 的 m2/batch/obia/mission 证据全部升级为全覆盖。审查者同时验证通过：gate 4/5/7/10、#3003 让位（4 个非 gui 文件 blob hash 与 #3003 逐字一致）、pi/** 与 src/processing/** 零 diff、无新依赖/选项/ADR、worktree 协议、首提交规则。
