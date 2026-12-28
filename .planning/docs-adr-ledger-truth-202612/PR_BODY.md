# docs: ADR 0213 撞号处置、track 决策迁入 ADR 与索引/运行时文档同步

> **未使用 CI，验收全部来自本地命令。** 本 PR 不读取任何 workflow 运行结果或 PR 检查状态；下文每条结论都对应 `.planning/docs-adr-ledger-truth-202612/EVIDENCE.md` 里的一条本地命令与退出码。**不要合并**（按 GOAL：仅创建 PR）。

## 做了什么

ADR 台账三类账的收口（背景见 `.planning/docs-adr-ledger-truth-202612/GOAL.md` Mission 与 `.planning/master-residual-deep-water-202612/PR_BODY.md` #2991「遗留」第 1、2 条）：

| 工作包 | 内容 | 关键证据 |
| --- | --- | --- |
| **A** 检查脚本 | `scripts/dev/check_adr_ledger.py`（纯标准库）：编号唯一 / Complete index 完整 / README 相对链接可达三检，`--json`，违规退出 1。**在改动前的基线上如实报 `duplicates=1 index_missing=6`（exit 1）**，处置后转绿 | EVIDENCE Phase 1 |
| **B** 0213 撞号处置 | `0213-session-resilience.md` → **`0219-session-resilience.md`**（slug 不变，头部 `Renumbered from 0213`；保留原号的 `0213-run-history-record.md` 在 12-21 批量合入的 master 合并提交序中早 4 分钟（#2742 23:02:05 早于 #2744 23:06:02 +08:00，gh mergedAt 同秒不可分）→ 先入者留原号；字母序回退 r < s 落点相同。GOAL 基线的"12-25 09:45/09:52"陈述与证据矛盾，已在审查中如实废弃——详见 REVIEW_LOG 与 DECISIONS D-02）；README 映射行 + 第二批 dedup 说明；引用更新 4 文件（session-resilience.md、ui-architecture.md、CHANGELOG.md、master-residuals.md） | EVIDENCE Phase 2；gate 2/3 |
| **C** 决策迁入 ADR | 新 **ADR 0220**（benchmark 词表）与 **ADR 0221**（atomic_fs 撕裂 journal 优雅恢复）；README「Complete index」补齐 0212–0221（导语重写，删除已失效的 "generated 2026-12-09 / Numbering is unique" 占位断言；0215/0216 标注预留未用） | EVIDENCE Phase 3；gate 1/4/5 |
| **D** 运行时文档同步 | 根 `AGENTS.md` §4 ADR 注记改写：两次 dedup 史、0215/0216 预留未用、当前最高号 **0221** / 下一个可用号 **0222**（与 `ls docs/adr` 实况一致）、`check_adr_ledger.py` 指针 | EVIDENCE Phase 4；gate 6 |

## 新 ADR 清单

| ADR | 内容（一句话） | 出处 |
| --- | --- | --- |
| `0219-session-resilience.md` | （重编号，非新文）会话韧性七决策；头部注明 `Renumbered from 0213` | 原 #2744 |
| `0220-benchmark-label-vocabulary.md` | benchmark 覆盖词表以 truth 侧为权威（prediction 侧未知标签 skip+计数不扩轴）、缺失分母用精确 `missingEvaluable`、`benchmark_no_overlap` 按样本 ID 重叠判定 | #2883（`.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010/D-030、PR_BODY「语义裁决」#1） |
| `0221-atomic-journal-graceful-recovery.md` | `atomic_fs` 撕裂/腐坏 journal 优雅丢弃而非 fail-closed（journal 先于发布落盘+fsync，解析失败即证明崩溃在发布前；`.bak` sweep 覆盖残余窗口；写者侧 `.tmp`+fsync+原子 rename 加固） | #2881（上游裁定 `3e6c377442`）+ #2883 D-048/D-051 |

## 无需 ADR 的决策及理由

| 决策 | 出处 | 理由 |
| --- | --- | --- |
| 输出先写 staging 再原子发布（staging dir + single rename、目标必须不存在、≤500 items、manifest `sicnu.stac-publish/1`） | #2869 / security track | **已被 ADR 0214 §5 明文记录**（GOAL 0220 号 ADR 的写入条件不成立）；DECISIONS D-04 |
| 依赖倒置钩子（`registerStacArchiveColdCopyVerifier`）、`platform/radiometric_vocabulary.h` 抽取等 | #2993 | 解环的**机制**而非带取舍的裁决 |
| catalog STAC item 区间重叠语义 | #2869（#2775） | 缺陷修复恢复既定契约，测试钉死 |
| 注册表无权威 FWHM 即 `hasFwhmNm=false`（D-020）、脱敏掩码细节（D-054） | #2883 | 既有契约的对齐与实现细节（归属 ADR 0157/0201 域与 ADR 0213-run-history scrubbing 决策） |

## 待合入后再记录

| 决策 | 现状 | 触发条件 |
| --- | --- | --- |
| 51 模块注册表 / 按模块构建 / configure-time 校验（`cmake/modules.json`） | #2876 与 Phase 0–7（#2993–#3001）已合入，但 epic 仍在开放 **#3002** 中演进（模块图、包含方向门禁）；现状由 `docs/repo-layout.md`、`docs/architecture/module-map.md`、`AGENTS.md` §4 记录 | #3002 合入、epic 收口后若仍有"为什么"缺口再补 ADR（Autonomy default 2：在途决策不写 ADR） |

## 让位与偏差声明（如实）

1. **ADR 0218「后续：中间层移除」段让位**：开放 PR **#3002**（架构债务第二层）持有 `docs/adr/0218-single-digest-and-verify-core.md` 且其 WP D 本身追加该段 → 本 PR 零改动该文件（`git diff origin/master -- docs/adr/0218-…` 为空）。
2. **gate 3b 读法**：字面 `git grep '0213-session-resilience.md' -- docs …` 恰剩 **1 命中 = README 映射行本身**——映射行的定义就是记录旧名→新名（gate 3 第一句要求它存在）；映射锚之外 0 命中。
3. **gate 6 落点**：GOAL 基线把根 `AGENTS.md` 误记为 `CLAUDE.md`/`.agents/AGENTS.md`——两者在 origin/master 上是纯指针 shim（各自声明 "Edit `AGENTS.md`, not this file"），含 ADR 注记的权威文件是根 `AGENTS.md`；注记改在其实际所在处，shim 零改动，避免把必然过期的最高号复制三份（X-DOC-01-F01）。
4. **OUT_OF_SCOPE**（下个代码 track 顺带，本 PR 按 gate 7 保持 `src tests cmake pi` 零 diff）：`src/app/session/recent_projects.cpp:133` 与 `tests/test_recent_projects.cpp:202` 的裸编号注释 `(ADR 0213)` 语义上指会话韧性 ADR，重编号后应读作 0219——纯注释指针，零运行时影响。

## 范围与验证声明

- `git diff --name-only origin/master -- .github` → 空；`git diff --stat origin/master -- src tests cmake pi` → 空。本 PR 无编译单元改动，未执行构建与测试（runbook 明示不跑 `local-gate.sh`）；Autonomy default 2 的"测试文件名常量"分支未触发（`tests/`、`scripts/` 中无断言 ADR 文件名的契约，基线 grep 0 命中）。
- 完成门禁 1–9 逐条实测见 `EVIDENCE.md` Phase 5 表（含两处字面-实质偏差的如实声明）；`python scripts/dev/check_adr_ledger.py --json` → `duplicates=0 index_missing=0 broken_links=0`（exit 0，`numbered_files: 203`）。
- 三份独立只读审查（#1 基线复算 / #2 对抗 / #3 Standards-Spec）入 `REVIEW_LOG.md`：共 **18 项发现（P0 = 0；P1 = 5、P2 = 4、P3 = 9），全部 fixed or justified，开放 P0/P1 = 0**。要点：审查 #2/#3 的 P1（master-residuals 接手清单残留、GOAL 合入时间陈述与证据矛盾）已按修正后事实改写六处并在正确事实（first-parent 合并提交序）下维持落点；审查 #1 的 P1（BASELINE §5 残留旧依据）随之清零。
- 规划七件套齐备：`.planning/docs-adr-ledger-truth-202612/{GOAL,BASELINE,DECISIONS,EVIDENCE,PLAN,REVIEW_LOG,PR_BODY}.md`。
