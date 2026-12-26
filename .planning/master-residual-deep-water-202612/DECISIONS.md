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

## D-003 · Tripwire 判定：#2882+#2883 合计覆盖 Mission ≈ 96% ≥ 50% → 停止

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

## D-004 · 停止路径的执行口径

- Phase 0 的「本机定向复现」属"必做，不得跳过"，且收尾报告的说服力取决于 master 实况 → **执行中**（9 个测试目标定向构建进行中；ctest 输出回填 BASELINE/EVIDENCE 后本项才算完成——对抗审查 P1 的整改：原句误用完成时态，tripwire 判定本身不依赖复现输出，其证据是 hunk + 源码级复核）。
- 收尾产物：`.planning/master-residual-deep-water-202612/` 全套（含本文件）+ 台账 `docs/development/master-residuals.md`（8 项处置 + 移交指针）在**本地分支**提交；**不 push、不建 PR**（push 属 runbook 第 6 步，与建 PR 绑定；tripwire 路径无此授权，对外动作默认不做）。
- worktree 与分支保留不删（AGENTS.md 红线：无 force remove）；GOAL 的 Completion gate 第 2/7/8 条在停止路径下**不适用**（无修复产物、无 PR），如实记入 EVIDENCE.md。
- 未来接手指针：等 #2882 / #2883 之一合入 → rebase 本分支 → R1-TU-includes 移交项 + 两 PR 未覆盖缝隙核对（BASELINE.md「移交清单」）。

## D-005 · #2882 与 #2883 的语义对立（合并序风险，登记给上游）

两 PR 对同族文件给出**互斥读法**，后合者必须裁决而非机械 rebase：

1. **R2 Slice D（#2787 契约）**：#2882 期 "equivalent"（operator-group 规则接受 + stamped digests，规则接受记为 additionalFindings）；#2883 期 "incomplete"（digest-less 拒绝 + "verified-equal output" gap，规则接受永不替代输出校验）。两版对**同一测试用例**要求相反 verdict。
2. **R6 benchmark 计数**：#2882 = 预测类仍并入矩阵轴（宽轴），unknown 分支以 `truthLabelSet` 前置捕获修正；#2883 = truth-only 窄轴，预测类完全不入轴。两版都让 `predictions_with_unknown_predicted_label` 可达、都改传 `missingEvaluable`，但矩阵形状与 2865 记录的 "matched 2→1" 断言满足路径不同。
3. **R8 malformed-TMS（#2781）**：#2882 = 删除整段前置拒绝块；#2883 = 保留块、仅删 `mTileMatrixSet = nullptr` 置空。**严重度修订（REVIEW_LOG 自查 1）**：两法都汇入 master 下游既有的 "declares no tile matrices" typed 拒绝，测试断言（`error().summary().contains("tile matrices")`）在两法下均应满足——冲突是"重复守卫去留"的代码形状之争，非语义对立；但 hunk 层面互斥，rebase 时仍需手工取舍。
4. **R4 身份读法**：#2882 = credential 分支 qHash 指纹 → 定向 release 改打 sessionB；#2883 = 经 `providerTraits().loadContractIdentity` 组装（cred-strip 契约权威）。两版测试期望不同但都可自洽。
5. **R3**：#2882 只补 opt-in（case2 依旧 Offline）；#2883 修根因（fixture 线程化）。若 #2882 先合，case2 仍红，#2883 的 fixture 重做仍需落地。
