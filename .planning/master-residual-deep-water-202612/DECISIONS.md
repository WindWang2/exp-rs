# DECISIONS — master-residual-deep-water-202612

> 本文件按 GOAL Operating envelope 记录全部已取决策（autonomy=full：不提问，选项与默认值落盘于此）。

## D-001 · 构建 preset 名称订正

- **事实**：GOAL「Build entry」写 "development preset `build-dev`"；`CMakePresets.json` 中不存在 `build-dev`。全部 development preset 名：`linux-dev` / `win-dev` / `dev-default` / `offline-lab` / `ci-fast` / `ci-full` / `sanitizer-debug` / `release-package`（configure+build+test 三段同名）。
- **选项**：(a) 按 GOAL 字面找 `build-dev` → 不存在，必然失败；(b) 用 `linux-dev`；(c) 用 `dev-default`。
- **取默认**：(b) `linux-dev` —— AGENTS.md §2 的 Quick Commands 与 presets 双重指认，binaryDir `.build/linux-dev` 与 `.gitignore` 约定一致。
- **证据**：`grep '"name"' CMakePresets.json`（10 configure / 8 build / 6 test 行，无 `build-dev`）。

## D-002 · 基线快照漂移：open PRs 1 → 2

- **事实**：GOAL「Baseline captured」记录 open PRs = 1（#2882）、且断言 `foundation-fast-suite-green-202612c` "启动后无 PR"。执行时实测（2026-12-26 晚）：**open PRs = 2** ——
  - #2882 `zcode/master-test-burndown-202612`（Devin，head `ac436ba469`，created 11:30Z，**29 个文件**，较 GOAL 快照的 22 个新增：`src/cli/outputs_crypto_commands.{h,cpp}`、`tests/test_rs_operators.cpp`、`tests/test_project_context_remote_probe.cpp`、`tests/cli_outputs_crypto.py` 等）；
  - #2883 `zcode/foundation-fast-suite-green-202612c`（head `03d14188ea`，created 14:50Z，**57 个文件**）—— GOAL 断言"无 PR"的第三条清零 track 已建出 PR，正文宣称 #2865 六组闭环。
- **处置**：按 GOAL Phase 0 第 3 步对两个 PR 同样做文件级比对与 hunk 级归因（不扩展为对新 track 的追责）；tripwire 判定见 D-003。
- **证据**：`/tmp` 摘录已固化到 BASELINE.md「开放 PR 清单」表；`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（首呼 TLS handshake timeout，重试 1 次成功，符合 GOAL 预案）。

## D-003 · Tripwire 判定（2026-12-26 裁决时点）：#2882+#2883 合计覆盖 Mission ≈ 100% ≥ 50% → 停止

- **规则**：GOAL Phase 0 第 3 步："若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。"
- **覆盖度账目**（hunk 级证据，全部来自 `gh pr diff 2882` / `gh pr diff 2883` 的逐文件切片，全文索引见 BASELINE.md「覆盖度矩阵」）：

| 项 | #2882 | #2883 | 覆盖判定 |
| --- | --- | --- | --- |
| R1 build wiring ×3 | shim 整块退役（删 `SICNU_CLI_CRYPTO_SHIM` + CMakeLists 删 target + 测试改打真 `sicnu_geo_rs_cli`）；Rule-13 全仓普查的无 AUTOMOC moc-needing embedder 恰 3 个（test_mcp_http_bridge / test_log_panel / test_r22_workbench_log_tagfilter）全部补 `AUTOMOC ON`；Rule-12 的 3 个 offender 各补 `#include <QJsonValue>` | **同内容同向全做**（shim 退役 + AUTOMOC + includes，独立推导、点位一致，合并无冲突） | **3/3 子项被两 PR 各自覆盖** |
| R2 debugger ×2 | `first_divergence.cpp` 去 `outputsVerifiablyEqual` 入场守卫；Slice D 期 "equivalent"（保留 stamped digests） | `first_divergence.cpp` 重构 incomplete 分支（#2786）；Slice D 改 digest-less 期 "incomplete" | **覆盖（两 PR 语义对立，见 D-005）** |
| R3 remote_probe case2 | 仅补 `qputenv` 私网 opt-in（case2 Offline 未修） | `LoopbackWmsServer` 迁独立 QThread（根因：#2846 后 blocking fetcher 卡主线程 QWaitCondition，主线程 QTcpServer 永不 accept）+ static-init opt-in | **#2883 覆盖（根因+修复）** |
| R4 r31_t01 | 测试改为向 sessionB 定向 release（opaque qHash 身份读法） | 测试改用 `registry.providerTraits("http")->loadContractIdentity(modelA)`（provider traits 权威读法；该 API 在 master 已存在） | **覆盖（均为 oracle 路线，两 PR 读法不同）** |
| R5 kmeans scale | 未触碰 kmeans | fixture 4→8 点重设计 + 精确划分 oracle（"对 cv::kmeans seed=42/attempts=3 数值验证"）＝GOAL 默认"记录稳定输出"变体 | **#2883 覆盖** |
| R6 benchmark 词表 | 保留 prediction 并集矩阵轴，`truthLabelSet` 前置捕获使 unknown 分支可达；`missingPredictions := missingEvaluable` | truth-only 词表（D-010 裁决：prediction 类不扩轴，unknown 一律 skip 计数）；no_overlap 门改按 sample-ID 重叠 | **覆盖（两 PR 两种计数实现并存）** |
| R7 cn_fixtures cbers | 未触碰 | golden `cbers4_mux_inpe.json` band_roles B1–B4 → B5–B8（官方编号权威、fixture oracle 更新路线；消费方正是 R7 的 `test_cn_product_fixtures`） | **#2883 覆盖（oracle 路线，非别名层）** |
| R8 wms 复核 | 删除整段 malformed-TMS 拒绝块 | 保留拒绝块、仅删 `mTileMatrixSet = nullptr` 行 | **覆盖（两法冲突，见 D-005）** |

- **判定**：8 项全部被实质处置（含 R1 全部 3 个子项）；仅余辅助缺口（R6 的 ADR 文档两 PR 均未落台账、R7 的别名层替代读法被放弃）→ 合计 ≈100% ≥ 50% → **tripwire 触发**。
- **选项**：(a) 无视 tripwire 照常做完 8 项 → 与 GOAL 硬规则冲突，且必然与两个 PR 大面积冲突（两 PR 已在相同点位各自修复，第三方再落笔只会加重三方冲突）；(b) 只做"剩余辅助缺口"（补 ADR）→ ADR 断言的语义载体（benchmark_runner 实现）尚在未合入的 PR 中且两 PR 语义互斥，先行固化反而制造伪权威；(c) 停止 + 写收尾报告 + 不建 PR（GOAL 明文路径）。
- **取默认**：(c)。剩余缺口以移交清单（BASELINE.md）交付。

## D-004 · 停止路径的执行口径（时点记录：2026-12-27 00:3x；"不 push、不建 PR"一条已被 D-007 取代）

- Phase 0 的「本机定向复现」属"必做，不得跳过"，且收尾报告的说服力取决于 master 实况 → **已完成**：9 个测试目标定向构建 exit 0；8 项在 `8e5b6a3688` 上**全部复现为真失败**（8/8，无核销候选），命令、退出码、断言原文见 BASELINE.md「定向复现」与 REPRO_LOGS.md A 节。（对抗审查 P1 的整改：本条曾误用完成时态超前于证据，复现完成后才改为"已完成"。）
- 收尾产物：`.planning/master-residual-deep-water-202612/` 全套（含本文件）+ 台账 `docs/development/master-residuals.md`，先落本地提交；~~不 push、不建 PR~~ → 用户指示改为 docs-only PR（D-007）。
- worktree 与分支保留不删（AGENTS.md 红线：无 force remove）。
- 台账状态词表的偏离说明：GOAL 集合为 {fixed, adjudicated-and-fixed, deferred-owned-by-2882, deferred-qgis-vendored, wontfix-environment, closed-as-passing}。停止路径首版对由 #2883 承载的项用了扩展记号 `deferred-owned-by-2883`（GOAL 快照时 #2883 尚不存在，见 D-002）；重写后（D-006）台账只使用 GOAL 集合内的词。

## D-005 · #2882 与 #2883 的语义对立（时点记录：2026-12-26 晚的合并序风险；已于 #2883 合入后由 #2882 的 reconciliation 消解，见 D-006）

两 PR 当时对同族文件给出**互斥读法**，后合者必须裁决而非机械 rebase：

1. **R2 Slice D（#2787 契约）**：#2882 期 "equivalent"（operator-group 规则接受 + stamped digests，规则接受记为 additionalFindings）；#2883 期 "incomplete"（digest-less 拒绝 + "verified-equal output" gap，规则接受永不替代输出校验）。两版对**同一测试用例**要求相反 verdict。
2. **R6 benchmark 计数**：#2882 = 预测类仍并入矩阵轴（宽轴），unknown 分支以 `truthLabelSet` 前置捕获修正；#2883 = truth-only 窄轴，预测类完全不入轴。两版都让 `predictions_with_unknown_predicted_label` 可达、都改传 `missingEvaluable`，但矩阵形状与 2865 记录的 "matched 2→1" 断言满足路径不同。
3. **R8 malformed-TMS（#2781）**：#2882 = 删除整段前置拒绝块；#2883 = 保留块、仅删 `mTileMatrixSet = nullptr` 置空。**严重度修订（REVIEW_LOG 自查 1）**：两法都汇入 master 下游既有的 "declares no tile matrices" typed 拒绝，测试断言（`error().summary().contains("tile matrices")`）在两法下均应满足——冲突是"重复守卫去留"的代码形状之争，非语义对立；但 hunk 层面互斥，rebase 时仍需手工取舍。
4. **R4 身份读法**：#2882 = credential 分支 qHash 指纹 → 定向 release 改打 sessionB；#2883 = 经 `providerTraits().loadContractIdentity` 组装（cred-strip 契约权威）。两版测试期望不同但都可自洽。
5. **R3**：#2882 只补 opt-in（case2 依旧 Offline）；#2883 修根因（fixture 线程化）。若 #2882 先合，case2 仍红，#2883 的 fixture 重做仍需落地。

## D-006 · 状态变化与重基线（2026-12-27）：#2883 已合入，#2882 已收敛 → 台账按实测重写

- **事实**（均为本地命令，明细见 BASELINE.md「B. 重基线」）：
  - `origin/master` = `343362fdc4`，含 `9117f5d06d Merge pull request #2883`。
  - #2882 已 rebase 到含 #2883 的 master 之上（head `d66d3f01f3`，merge-base `c1025a7d6b`），`git merge-tree` 对当前 master 零冲突；其对 8 项的剩余增量只有 4 处（R1a 删死 shim 块、R2 注释、R5 `kKMeansAttempts` 3→10、R7 夹具编号对齐 B5–B8）。
  - 在 `343362fdc4` 上重验：8 项**全部转绿**（R1 12/12、R2 19/19、R3b 2/2、R4 1/1、R5 1/1、R6 8/8、R7 3/3、R8 1/1；单元族 R3a 11/11），逐家族用例名与 A 时点相同。
- **推论**：D-005 的"五处语义对立"已由 #2882 的 reconciliation 消解（冲突面全取 master 版本——其自述如此，且其剩余 diff 已不含 `benchmark_runner.cpp` / `qgswmsprovider.cpp` / 各测试文件，本地核实）。
- **tripwire 复核**：#2882 仍开放且覆盖 Mission ≥ 50% → "不实现、只交台账与证据"的立场不变。
- **台账状态的改写规则**：A 时点的扩展记号（`deferred-owned-by-2883` 等）废止。实测绿 → `fixed`，R6 为 `adjudicated-and-fixed`（语义裁决 + 实现）；仍由 #2882 承载的死块清理 → `deferred-owned-by-2882`。全部落在 GOAL 的状态词表内。
- **ADR 编号的说法更正**：A 时点写"取第一个空号 0215"。新 master 的 AGENTS.md 已改为"以 `ls docs/adr` 为准、取最高号之后的下一个号"→ 应为 **0219**（最高 0218）；0215/0216 虽空但不回填。另登记：AGENTS.md 仍称"每个编号唯一"，而 0213 实有两个文件（范围外，EVIDENCE `OUT_OF_SCOPE`）。

## D-007 · 用户指示：改为 docs-only PR（2026-12-27）

- **谁 / 何时 / 原话**：用户，2026-12-27，在被告知"未 push、未建 PR"及两个可选方向之后，回复"要把台账和证据推上去"。
- **取默认**：push + `gh pr create`；内容限于台账 / 证据 / 规划文件——**不含任何源码、测试、数据改动**。
- **由此必做**：
  1. rebase 到当前 master：`.gitignore` 尾部追加与 #2883 已合入的尾部追加相撞（`git rebase origin/master` 实测冲突于 `.gitignore`，仅此一处）。解法：把本 track 的白名单块放到 `lab-spec-data-driven` 条目之后（文件中部），与 #2882 的尾部追加及后续任何 track 零重叠——`git merge-tree --write-tree` 对 `origin/master` 与 #2882 head 均 exit 0。
  2. 在新 master 上重验 8 项：台账若仍写"由 #2883 承载"则推送即失真（#2883 已合入）。
- **PR 标题不沿用 runbook 第 7 步的固定文案**：该文案为"master 残余 8 项深水收口 —— …"，而本 PR 不含修复；改用如实描述的 `test(docs): …`（格式仍为 goal-template 的 `<type>(<scope>): <summary>`）。

## D-008 · local-gate 的调用口径

- **事实**（读 `scripts/local-gate.sh`）：`--fast` 默认构建 run-history 一族的 11 个目标，默认测试正则 `DEFAULT_TESTS` 亦为该族；`words` 步骤硬编码查找 `.planning/run-history-cross-project-and-bridge-sync-202612`（本 worktree 无该目录 → 该步打印 not-executed，不改退出码）。脚本为只读（GOAL Read-only）。
- **选项**：(a) 原样跑默认目标族——构建 11 个与本 PR 无关的目标（含 CLI 与 MCP host）并跑其测试族；(b) 用脚本自带的 `--targets` / `--tests` 覆盖为本 track 实测过的 9 个目标与 8 项的用例正则；(c) 跳过 local-gate。
- **取默认**：(b)。依据：脚本头注释写明 `--targets` 即"overrides the affected-target list"，且"GOAL wording: build the AFFECTED targets, not the whole graph"；本 PR 无受影响的构建输入，与本 track 证据相关的是那 9 个目标。(c) 违反 runbook 第 5 步。
- node / translations 两步先原样执行；若因 01（#2917）未合入而失败，如实记录并补一次 `--skip node,translations` 的结果。

## D-009 · R5 判别实验：#2882 的 attempts=10 × #2883 的 8 点夹具

- **动机**：#2882 剩余增量把 `kKMeansAttempts` 3→10，其代码注释论证的是**旧 4 点夹具**；master 上现役的是 #2883 的 8 点夹具，其 oracle 注明"按 seed=42 / attempts=3 数值验证"。#2882 的作战图列出的合并态验证家族不含 `test_rs_operators`——叠加后 AG5-1 是否仍绿无人交代。
- **方法**（全部在 worktree 内、事后还原）：在 `343362fdc4` 上临时把常量改为 10 → 重建 `test_rs_operators` 与 `test_classifier_kmeans` → 跑 `-R 'RS kmeans'`（2 例）与 `-R 'KMeans'`（4 例）→ `git checkout -- <file>` 还原 → 重建 → 复跑。
- **结果**：attempts=3 基线 2/2 + 4/4 绿；attempts=10 **2/2 + 4/4 绿**；还原后 2/2 + 4/4 绿；`git status --porcelain` 无源码改动。
- **结论**：#2882 的 R5 增量与已合入的 oracle 兼容，该叠加风险排除。AG5-1 的 oracle 仍是对求解器行为的数值录制（seeding 未动）——保留为 R5 的长期注记。
- **未覆盖（not-executed）**：其余引用 kmeans 的测试二进制（`test_classification_pipeline`、`test_obia_operators` 等，共 14 个未构建目标）在 attempts=10 下的表现；#2882 合入前应由其作者自行验证。
