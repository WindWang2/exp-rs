# Master 测试残余深水——8 项处置台账（master-residual-deep-water-202612）

> **用途**：master 测试烧平（TRIAGE 基线 94 失败）最后的 8 项"残余深水"的处置台账。任何人接手，从此处继续。
> **基线**：`origin/master` = `8e5b6a368`（2026-12-26）。作战图：`.planning/master-test-burndown-202612/TRIAGE.md`（经 PR #2882）。
> **本台账的由来（重要）**：track `master-residual-deep-water-202612` 于 Phase 0 触发其 GOAL 的 tripwire——执行时点 open PRs = 2：**#2882**（`zcode/master-test-burndown-202612`，29 文件）与 **#2883**（`zcode/foundation-fast-suite-green-202612c`，57 文件），两者合计对 8 项 **100% 实质覆盖**（hunk 级证据：该 track `.planning/master-residual-deep-water-202612/BASELINE.md`「覆盖度矩阵」）。按 GOAL 明文（"某开放 PR 覆盖 Mission ≥ 50% → 停止，写收尾报告，不建 PR"），本 track 未实现任何修复，只做了**基线复现 + 源码级归因复核 + 覆盖度审计**。故各项"处置状态"记为 `deferred-owned-by-<PR>`（属主 PR 合入后转为其自报状态）；与 GOAL 状态词表的偏离及理由见其 DECISIONS.md D-004。
> **合并序警告**：#2882 与 #2883 冲突面 ≥ 10 文件，且在 R2-SliceD / R6 矩阵轴 / R8 拒绝块 / R4 身份读法上**语义互斥**（五处对立的逐条分析：同目录 DECISIONS.md D-005）。后合者必须先裁决、禁止机械取侧。

---

## R1 · build wiring drift ×3（`test_build_wiring_drift`）

- **现象**：三条 gate 红——embed-companion（shim）、test-TU-includes、Q_OBJECT-moc。
- **根因**：
  1. *shim*：`cli_outputs_crypto_commands.cpp` 携带 `SICNU_CLI_CRYPTO_SHIM` 块（自供 `CliIO` 定义、不链 `cli_commands.cpp`），系 #2863 文件占用期的过渡架构；#2878 后真 CLI 已接线（`wiring-debts-202612` PR_BODY 记录：真实 CLI 源列表已含该文件），shim 失去存在理由。
  2. *Q_OBJECT-moc*：`test_mcp_http_bridge` 直接编译含 Q_OBJECT 的 `src/agent` 源，但 target 未显式 `AUTOMOC ON`——gate 的 Rule 13 读 per-target 证据，全局 automoc 默认不被计入。
  3. *test-TU-includes*：gate Rule 12 的 15 类 CI-breaker Qt 类表扫描 tests/**.cpp；offender 实测 3 处（本 track 以与 gate 同语义的词法移植独立复核）：`test_conversation_fork_export.cpp` / `test_conversation_list.cpp` / `test_scripts_ocr_p1_2796.cpp` 均用 `QJsonValue` 而无直 include——#2876 modularize 搬迁后的真漂移。
- **处置**：`deferred-owned-by-2882/2883`（**两 PR 各自全覆盖三子项**，同向无冲突，后合者 rebase 时取任一侧即可）：删 shim 块 + `tests/CMakeLists.txt` 删 `cli_outputs_crypto_shim` target + `cli_outputs_crypto.py` 改打真 `sicnu_geo_rs_cli`；Rule-13 全仓普查的无 AUTOMOC moc-needing embedder 恰 3 个（test_mcp_http_bridge / test_log_panel / test_r22_workbench_log_tagfilter）全部补 `AUTOMOC ON`；Rule-12 的 3 个 offender（test_conversation_fork_export / test_conversation_list / test_scripts_ocr_p1_2796）各补 `#include <QJsonValue>`。
- **验证**：master 时点复现输出 → track BASELINE.md「定向复现」R1 节。

## R2 · experiment_debugger Slice C/D ×2（`test_experiment_debugger`）

- **现象**：Slice C（#2786：digest-less 管道应判 incomplete）与 Slice D（#2787：operator-group verdict 同族）断言失败。
- **根因**（源码级复核一致）：`first_divergence.cpp` 的入场守卫把 `outputsVerifiablyEqual` 当前置条件——空/未知模式 digest 下该函数返回 false，导致守卫整体不命中，"incomplete + 具名 gap"分支成为死代码，digest-less 对落入对齐游走并产出契约不认识的 gap 文案。
- **处置**：`deferred-owned-by-2883`（production 重构：守卫只看身份文档一致 + 双方证据在场；`!outputsVerifiable` → incomplete；digest 可比但不等 → 落入游走找首个分歧步）。**注意**：#2882 对同一族给出了互斥读法（Slice D 期 "equivalent"，规则接受记 additionalFindings）——两 PR 对同一用例要求相反 verdict，合并时必须裁决（D-005 §1）。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R2 节。

## R3 · remote_probe case2（`test_project_context_remote_probe`）

- **现象**：过 #2842 私网守卫后，production path 实况 loopback fetch 得 `Offline(5)` 而非 `Ready`。
- **根因**（**本 track 源码级实锤，并修正 TRIAGE 的错归因**）：vendored `src/core/network/qgsblockingnetworkrequest.cpp:241-300`——主线程发起的 blocking fetch 把下载挪到 `DownloaderThread`，主线程本体停在 `authRequestBufferNotEmpty.wait(&waitConditionMutex)`（QWaitCondition，除 auth 消费外不泵主线程事件环；247 行的 `QEventLoop` 在下载线程内）。主线程 `QTcpServer` 因此永不 `newConnection` → 无响应 → Offline。TRIAGE 线索怀疑的 `#2846`（b3d04a206e）实际只改 `src/app/display/network_probe.cpp` 的字节预算，与 blocking 机制无关——**错归因**。
- **处置**：`deferred-owned-by-2883`：`LoopbackWmsServer` 迁独立 QThread（自带事件环）+ static-init 期 `qputenv(SICNU_REMOTEMAP_ALLOW_PRIVATE=1)`（守卫的 static latch 需在首个 probe 前生效）。#2882 仅补 opt-in，**不修 case2 根因**（若 #2882 先合，case2 仍红）。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R3 节；机制证据 `qgsblockingnetworkrequest.cpp:241-300`。

## R4 · r31_t01 模型身份（`test_r31_t01_model_identity`）

- **现象**：`cachedSessionCount` 2 vs 1；directed reload 身份未换。
- **根因**（**本 track 源码级实锤，非注册表回归**）：`src/operators/runtime/http_provider.cpp:411` 的 `loadContractIdentity` 契约——URL 带 userinfo 时剥离明文并折入 `|u:<qHash>` 指纹（同函数注释明言"endpoints differing only in userinfo must not share a session"）。测试用 `http://user:secret@127.0.0.1:PORT`（`test_r31_t01_model_identity.cpp:162`）却手拼 `|load:` + 无 userinfo 的 `serverA.url() + "|t:5000|b:8"`（:190）→ `release()` 打在不存在的键上 → 计数不降。issue #2865 评论二的"真回归"归因同样不成立。
- **处置**：`deferred-owned-by-2883`（测试经 `registry.providerTraits("http")->loadContractIdentity(modelA)` 组装权威身份；该 API master 已有）。#2882 给出另一自洽读法（定向 release 改打无 userinfo 的 sessionB）——合并时二选一（D-005 §4）。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R4 节。

## R5 · kmeans scale（`test_rs_operators` — `RS kmeans scale=false…(AG5-1)`）

- **现象**：z-score 空间的分组未按预期旋转（TRIAGE 排除清单已排除 scaler 实现与 pipeline 应用点：`rs_classification_pipeline.cpp:1211` 确认应用 `cfg.scaler`）。
- **根因**：4 点夹具在 z 空间的"全局最优 {A,C}/{B,D}"是解析结论；`cv::kmeans` 的确定性 seeding + Lloyd 迭代不保证到达全局最优，落入局部最优 → 断言失败。属"求解器可达性"而非缩放缺陷。
- **处置**：`deferred-owned-by-2883`：夹具重设计（4→8 点，两空间均严格无平局且对 `cv::kmeans` seed=42/attempts=3 数值可达）+ 精确划分 oracle（canonical 0/1 重标，pin 全部共簇关系，比原 5 条成对断言更严——非恒真放宽，符合 GOAL"记录稳定输出"变体）。**oracle 的经验性标注（对抗审查 P2）**：expectRaw/expectZs 是对求解器行为的数值录制而非解析证明（生产 seeding 未动，`rs_classifier_kmeans.cpp:22-33`）；合并后首跑若红，按"重录稳定输出"处置，勿放宽断言。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R5 节。

## R6 · EXP-4 / benchmark_r4 词表语义（`test_experiment_benchmark_r4`）

- **现象**：`benchmark coverage record names every skip reason`：`matched_samples` 2≠1、`predictions_with_unknown_predicted_label` 0≠1、accuracy 0.333≠0.5（issue #2865 评论一）。
- **根因**：上游 `831f8d6006` 构建 label 词表时把 prediction 侧类并入 `labelSet`（`benchmark_runner.cpp:380-386`）→ unknown-predicted-label 分支永远不可达（死代码），与同一提交固化的测试契约矛盾。语义两读必错其一（#2865："倾向后者…需要上游仲裁"）。
- **裁决**（与既有契约一致侧）：**truth 词表为权威**；预测侧未知类不得稀释矩阵轴——skip + 计入 `predictions_with_unknown_predicted_label`。依据：测试固化契约 + #2865 记录倾向 + EXP-4/evaluation.h 的分母豁免体系。
- **处置**：`deferred-owned-by-2883`（production 落地：词表 truth-only、unknown 一律 skip 计数、`no_overlap` 门改按 sample-ID 重叠、`missingPredictions := missingEvaluable`——其 D-010 决策记录）。#2882 给出宽轴变体（`truthLabelSet` 前置捕获，预测类仍入轴）——两实现互斥，合并时裁决（D-005 §2）。
- **剩余缺口（本 track 移交的核心增量）**：**两 PR 均未落 ADR 台账**。接手者须补写 benchmark 词表 ADR（固化 truth-only 语义）。编号实况：最高 0218；**0213 撞号**（`0213-run-history-record.md` / `0213-session-resilience.md`，需按 AGENTS.md 的 README 映射流程处理）；**0215、0216 空号**。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R6 节。

## R7 · cn_fixtures CBERS 波段编号（`test_cn_product_fixtures`）

- **现象**：`cbers4_mux_inpe` 用例 B1 band lookup nullptr。
- **根因**：fixture XML（INPE 真实产品）本地波段编号 1–4，注册表经 W2b-03 纠正为官方编号 B5–B8——两侧皆"真"，解析契约断裂（`data/products/sensor_profiles/cbers.json` 的 MUX 段 vs `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json`）。
- **处置**：`deferred-owned-by-2883`（golden 更新 B1–B4 → B5–B8，即"注册表官方编号权威"的 oracle 路线）。**备选读法保留**：GOAL 默认倾向"产品本地编号 → 官方波段"的别名解析层（原则：未知编号降级 unknown、绝不猜测，`cn_product_metadata` WFI note 同款）；若 INPE 官方文档最终可得，别名层仍是更诚实终态——在此之前 oracle 路线可接受（TRIAGE 批次 6 已裁决注册表侧纠正为真）。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R7 节。

## R8 · wms_provider_ocr 残余（`test_wms_provider_ocr_p1_2781`）

- **现象**：#2781 typed refusal 分支死代码（前置置空 `mTileMatrixSet = nullptr` 使通用错误抢先）。
- **处置**：`deferred-owned-by-2882/2883`（两 PR 互斥修法：#2882 删整段 malformed-TMS 拒绝块；#2883 保留块、仅删置空行使 typed 分支可达）。合并时按 D-005 §3 裁决哪个与 `test_wms_provider_ocr_p1_2781` 的 typed 断言一致。
- **验证**：master 复现输出 → BASELINE.md「定向复现」R8 节。

---

## 后续接手清单（合并后动作）

1. 等 #2882 / #2883 之一合入 → `git fetch && git rebase origin/master` → 按上述各项跑定向测试（`ctest -R '<family>' -j1`，`QT_QPA_PLATFORM=offscreen`）核对属主 PR 的实现确实全绿；另一方 rebase 时按 DECISIONS.md D-005 五点裁决。
2. 补写 R6 的 benchmark 词表 ADR（编号见 R6 节）；把 0213 撞号按 AGENTS.md 流程登记进 `docs/adr/README.md` 映射。
3. 若采 R7 的 oracle 路线：在 `needs-domain-ruling` 下登记"INPE 官方编号文档"为别名层的触发条件。
4. 本 track 本地分支 `zcode/master-residual-deep-water-202612`（worktree `../exp-rs-master-residual-deep-water-202612`）保留全部基线证据；未 push、未建 PR（tripwire 路径，EVIDENCE.md 有全程命令流水）。
