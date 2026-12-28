# Master 测试残余深水——8 项处置台账（master-residual-deep-water-202612）

> **用途**：master 测试烧平（作战图基线 94 条失败）最后归并出的 8 项"残余深水"的处置台账。任何人接手，从此处继续。
> **读法**：每一项都有两个**本机实测**的时点——A = `8e5b6a3688`（2026-12-27 凌晨实测，取自 12-26 的 master；#2883 合入前，8/8 红）与 B = `343362fdc4`（2026-12-27，#2883 合入后，8/8 绿）。原始输出摘录在 `.planning/master-residual-deep-water-202612/REPRO_LOGS.md`。
> **行号口径**：「现象（A）」里的行号出自 A 时点的失败输出——那些测试文件其后被 #2883 改过，在当前工作树对不上；其余各节的"文件:行"均指 B 时点的工作树。
> **状态词表**：`fixed` / `adjudicated-and-fixed` / `deferred-owned-by-2882` / `deferred-qgis-vendored` / `wontfix-environment` / `closed-as-passing`（下文只用前三种）。

## 总表

| 项 | A `8e5b6a3688` | B `343362fdc4` | 状态 | 由谁合入 | #2882（仍开放）合入后会再改 | 剩余缺口 |
| --- | --- | --- | --- | --- | --- | --- |
| R1a shim / embed-companion | 红 | 绿 | `fixed`；死块清理 `deferred-owned-by-2882` | #2883 | 删源码里的死 shim 块 | 死块与过时头注释仍在 master |
| R1b test-TU-includes | 红（1 例，3 处 offender） | 绿 | `fixed` | #2883 | — | — |
| R1c Q_OBJECT-moc | 红（1 例，3 个 embedder） | 绿 | `fixed` | #2883 | — | — |
| R2 debugger Slice C/D | 红 ×2 | 绿 | `fixed` | #2883 | 仅注释 | — |
| R3 remote_probe case2 | 红 | 绿 | `fixed` | #2883 | — | 实况 fetch 仅集成测试覆盖 |
| R4 r31_t01 身份 | 红 | 绿 | `fixed`（测试侧） | #2883 | — | — |
| R5 kmeans scale | 红 | 绿 | `fixed`（夹具 + oracle） | #2883 | 生产侧 `attempts` 3→10 | oracle 是数值录制 |
| R6 benchmark 词表 | 红 | 绿 | `adjudicated-and-fixed` | #2883 | — | **ADR 未落** |
| R7 cn_fixtures CBERS | 红 | 绿 | `fixed`（oracle 路线） | #2883 | 夹具编号对齐 B5–B8 | 别名层读法未实现 |
| R8 wms typed refusal | 红 | 绿 | `fixed` | #2883 | — | — |

实测命令（A、B 同式；仅 R4 的正则在 B 加宽为等价的 `'R31-T01\|directed unload'`）：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<家族正则>' -j1`。B 时点各家族用例名与 A 逐家族相同。

---

## R1 · build wiring drift ×3（`test_build_wiring_drift`）

- **现象**（A）：12 例 3 红——embed-companion（`embedded outputs_crypto_commands.cpp uses cli_commands.h but its body …`）、test-TU-includes（3 处 `QJsonValue` 无直 include）、Q_OBJECT-moc（3 个 embedder `AUTOMOC off`）。
- **根因**：
  1. *shim*：测试专用 target `cli_outputs_crypto_shim` 以 `SICNU_CLI_CRYPTO_SHIM` 编译 `outputs_crypto_commands.cpp`，自供 `CliIO` 定义而不链 `cli_commands.cpp`——Rule 11（companion 配对）无法满足。真 CLI 接线（#2878）之后 shim 已无存在理由。
  2. *Q_OBJECT-moc*：直接编译含 Q_OBJECT 生产源的目标未显式 `AUTOMOC ON`；gate 的 Rule 13 读 per-target 证据。
  3. *test-TU-includes*：Rule 12 的 15 类 CI-breaker Qt 类表；offender 恰 3 处（#2876 modularize 之后的真漂移）。
- **处置**（#2883，已在 master）：
  - shim target 删除；`cli_outputs_crypto.py` 改打真 `sicnu_geo_rs_cli`（`tests/CMakeLists.txt:2287`）；另加 C++ 分发契约测试 `test_cli_outputs_crypto_dispatch`（`tests/CMakeLists.txt:2302`）。
  - `tests/test_conversation_fork_export.cpp:21`、`tests/test_conversation_list.cpp:19`、`tests/test_scripts_ocr_p1_2796.cpp:18` 各补 `#include <QJsonValue>`。
  - `tests/CMakeLists.txt:4233`（`test_mcp_http_bridge`）、`:6873`（`test_log_panel`）、`:19454`（`test_r22_workbench_log_tagfilter`）补 `AUTOMOC ON`。
- **实测**（B）：12/12 绿（`REPRO_LOGS.md` B.1 `post-R1.log`）。
- **#2882 合入后**：`src/cli/outputs_crypto_commands.cpp` 净删 126 行——`#ifdef SICNU_CLI_CRYPTO_SHIM` 块（`:375-493`，共 119 行）连同块前的过渡期注释；并改写 `outputs_crypto_commands.h:7` 仍指向该块的注释。
- **剩余缺口**：死块与过时头注释在 master 上；gate 已绿（不再有目标以该宏编译此文件），本 track 的判断：属清理性债务，无行为影响。

## R2 · experiment_debugger Slice C/D ×2（`test_experiment_debugger`）

- **现象**（A）：`test_experiment_debugger.cpp:718 REQUIRE( gapNamed )` → false（Slice C，#2786）；`:1085` verdict ≠ `"incomplete"`（Slice D，#2787）。
- **根因**：`analyzeImpl` 的入场守卫含 `outputsVerifiablyEqual`；空 / 未知模式 digest 下它返回 false，守卫整体不命中，"incomplete + 具名 gap"分支成为死代码。
- **处置**（#2883）：`src/experiment/debugger/first_divergence.cpp:309-355`——守卫只看身份文档一致 + 双方 step 证据在场；digest 不可验证 → `incomplete`；可比且全等 → `identical`；可比但不等 → 落入对齐游走。测试 `tests/test_experiment_debugger.cpp:695`（Slice C）、`:1037`（Slice D）。
- **实测**（B）：19/19 绿。
- **#2882 合入后**：`first_divergence.cpp` 入口处多 5 行解释性注释，无逻辑变化。两 PR 此前对 Slice D 的相反读法（"equivalent" vs "incomplete"）已由 #2882 的 reconciliation 取 master 版本。
- **剩余缺口**：无。

## R3 · remote_probe case2（`test_project_context_remote_probe`）

- **现象**（A）：case2（production path）`test_project_context_remote_probe.cpp:285 CHECK( state == AssetState::Ready )` → `7 == 2`；structure invalid；layerNames 空。
- **根因**：主线程发起的 blocking fetch 把下载放到工作线程，主线程本体停在 `authRequestBufferNotEmpty.wait()`（`src/core/network/qgsblockingnetworkrequest.cpp:288`；`QEventLoop` 在下载线程内，`:247`）——主线程上的 `QTcpServer` 永不 accept → Offline。**勘误**：作战图原线索怀疑 `#2846`（b3d04a206e）为错归因，该提交只改 `network_probe.cpp` 的字节预算。
- **处置**（#2883）：`tests/test_project_context_remote_probe.cpp:157-249`——`LoopbackWmsServer` 迁到独立 `QThread`（自带事件环）；`SICNU_REMOTEMAP_ALLOW_PRIVATE=1` 在 static-init 期设置（#2842 守卫的 function-local static latch 需在首个 probe 前生效）。
- **实测**（B）：2/2 绿（case1、case2）。`test_network_probe` 单元族 11/11 绿（A、B 相同——该族始终全绿）。
- **#2882 合入后**：无变化。
- **剩余缺口**：实况抓取路径（真 `QgsBlockingCapabilitiesFetcher` 打 loopback）只由 case2 这条集成测试覆盖；`test_network_probe` 的 11 例仍全为 stub fetcher。原 GOAL 设想的独立最小复现单测无人编写——case2 转绿后不再是阻塞项，记为观察。

## R4 · r31_t01 模型身份（`test_r31_t01_model_identity`）

- **现象**（A）：`test_r31_t01_model_identity.cpp:192 CHECK( cachedSessionCount() == 1 )` → `2 == 1`；`:195` directed reload 返回同一指针。
- **根因**：**不是注册表回归**。`src/operators/runtime/http_provider.cpp:411` 的 `loadContractIdentity` 在 URL 带 userinfo 时剥离明文并折入 `|u:<qHash>` 指纹（`:418-420`）；测试用 `http://user:secret@…` 却手拼不含该段的身份 → `release()` 打在不存在的键上。
- **处置**（#2883，测试侧）：`tests/test_r31_t01_model_identity.cpp:196-198` 经 `registry.providerTraits("http")->loadContractIdentity( modelA )` 组装身份。生产契约未动。
- **实测**（B）：1/1 绿。
- **#2882 合入后**：无变化（其"改打 sessionB"的读法已放弃）。
- **剩余缺口**：无。

## R5 · kmeans scale（`test_rs_operators` — `RS kmeans scale=false … (AG5-1)`）

- **现象**（A）：`test_rs_operators.cpp:4708 REQUIRE( zs[1] == zs[3] )` → `1.0f == 2.0f`。
- **根因**：旧 4 点夹具在 z 空间的全局最优 {A,C}/{B,D} 不是 `cv::kmeans` 在固定 seeding、`attempts=3` 下可达的解（落入局部最优）；不是缩放实现缺陷（scaler 与 pipeline 应用点均已排除）。
- **处置**（#2883）：`tests/test_rs_operators.cpp:4668-4723`——夹具重设计为 8 点，oracle 换成精确划分（`:4716-4717`，canonical 0/1 重标，pin 全部共簇关系）。生产 seeding 未动（`src/analysis/classification/rs_classifier_kmeans.cpp:24`，`attempts=3`）。
- **实测**（B）：1/1 绿。
- **#2882 合入后**：生产侧 `kKMeansAttempts` 3→10。其代码注释按**旧 4 点夹具**论证，而 master 现役的是 8 点夹具——本 track 做了判别实验（`REPRO_LOGS.md` B.2；决策 D-009）：在 `343362fdc4` 上叠加 `attempts=10`，`RS kmeans`（2 例）与 `KMeans`（`test_classifier_kmeans`，4 例）均绿，还原后亦绿。**兼容**。
- **剩余缺口**：AG5-1 的 oracle 是对求解器行为的数值录制而非解析证明；seeding / attempts / OpenCV 版本若变，按"重录稳定输出"处置，勿放宽断言。其余引用 kmeans 的测试二进制（`test_classification_pipeline`、`test_obia_operators` 等）在 `attempts=10` 下**未实测**。

## R6 · EXP-4 / benchmark_r4 词表语义（`test_experiment_benchmark_r4`）

- **现象**（A）：`benchmark coverage record names every skip reason …`（`tests/test_experiment_benchmark_r4.cpp:222`）4 处失败——`matched_samples 2≠1`、`predictions_with_unknown_predicted_label 0≠1`、`unmatched_truth_rows 3≠4`、OA≠0.5。
- **根因**：构建 label 词表时把 prediction 侧类并入 `labelSet`，unknown-predicted-label 分支成为死代码，与同一提交固化的测试契约矛盾（issue #2865："两种语义必错其一"）。
- **裁决**：**truth 词表为权威**——prediction 侧未知类不扩矩阵轴，skip 并计数。记录在 `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010（词表）；EXP-4 一致性见同文件 D-030。
- **处置**（#2883）：`src/experiment/benchmark_runner.cpp:378`（删 prediction 侧注入）、`:490-494`（`no_overlap` 改按 sample-ID 重叠判定）、`:553`（`missingPredictions := missingEvaluable`）。
- **实测**（B）：8/8 绿。
- **#2882 合入后**：无变化（其"宽轴 + `truthLabelSet` 前置捕获"读法已放弃）。
- **已处置（2026-12-27，`zcode/docs-adr-ledger-truth-202612`）**：裁决已落 `docs/adr/0220-benchmark-label-vocabulary.md`（truth 词表权威 + `missingEvaluable` 分母 + `no_overlap` 按样本 ID 判定，转述 D-010/D-030）；同 track 另落 `docs/adr/0221-atomic-journal-graceful-recovery.md`（#2881 撕裂 journal 优雅恢复裁决）并消除 0213 撞号——会话韧性 ADR 重编号为 `0219-session-resilience.md`（映射收录进 `docs/adr/README.md`）。编号唯一性与索引完整性可用 `python scripts/dev/check_adr_ledger.py` 验证；编号以 `ls docs/adr` 为准。

## R7 · cn_fixtures CBERS 波段编号（`test_cn_product_fixtures`）

- **现象**（A）：`test_cn_product_fixtures.cpp:337 REQUIRE( band != nullptr )` → nullptr（fixture `cbers4_mux_inpe.xml`，band `B1`）。
- **根因**：夹具同时存在两套"真"编号——产品本地编号 1–4（XML `<bands>`、golden `declared_band_ids`）与注册表经 W2b-03 纠正后的官方编号 B5–B8；golden 的 `band_roles` 原按本地编号书写，在注册表里查不到。
- **处置**（#2883，oracle 路线）：`tests/fixtures/cn_products/golden/cbers4_mux_inpe.json:24` 的 `band_roles` 改为 B5–B8。
- **实测**（B）：3/3 绿。
- **#2882 合入后**：`tests/fixtures/cn_products/cbers4_mux_inpe.xml:16` `<bands>1,2,3,4</bands>` → `5,6,7,8`；golden `:20` `declared_band_ids` B1–B4 → B5–B8（夹具整体对齐官方编号）。
- **剩余缺口**："产品本地编号 → 官方波段"的别名解析层（未知编号降级 unknown、绝不猜测——`cn_product_metadata` 的 WFI note 同款原则）未实现，交 `needs-domain-ruling`（需 INPE 官方文档裁定真实产品的编号形态）。本 track 的判断（非事实）：#2882 的改号使夹具不再覆盖"产品本地编号"这一形态；若官方文档确认真实产品用 1–4，别名层仍是更诚实的终态。

## R8 · wms_provider typed refusal（`test_wms_provider_ocr_p1_2781`）

- **现象**（A）：`test_wms_provider_ocr_p1_2781.cpp:81 CHECK( summary.contains( "tile matrices" ) )` → false；实际摘要为 `Tile layer or tile matrix set not found`。
- **根因**：前置守卫把空 `tileMatrices` 的 `mTileMatrixSet` 置空，使通用错误抢先，#2781 的 typed 拒绝（`src/providers/wms/qgswmsprovider.cpp:813`）成为死代码。
- **处置**（#2883）：`src/providers/wms/qgswmsprovider.cpp:772-781`——保留守卫、删除置空一行。
- **实测**（B）：1/1 绿。
- **#2882 合入后**：无变化。
- **剩余缺口**：无。

---

## 接手清单

1. **R6 的 ADR**：已落 `docs/adr/0220-benchmark-label-vocabulary.md`（2026-12-27，`zcode/docs-adr-ledger-truth-202612`）——truth-only 词表语义固化，正文引用 D-010 / D-030 / D-058 与 `test_experiment_benchmark_r4.cpp:222`；不再无主。
2. **#2882 合入时**：台账总表的三格（R1a 死块、R5 attempts、R7 夹具编号）随之改写；R5 需由其作者补跑其余引用 kmeans 的测试二进制。
3. **0213 撞号**：已处置（2026-12-27，同 track）——会话韧性 ADR 重编号为 `0219-session-resilience.md`，映射入 `docs/adr/README.md`；编号唯一性与索引完整性可运行 `python scripts/dev/check_adr_ledger.py` 验证。
4. **R3 观察**：实况 fetch 的单元级最小复现（`tests/test_network_probe.cpp` 内"真 fetcher 打 loopback"一例）仍无人编写。

## 由来的说明

本 track 的 GOAL 原定亲手收口这 8 项。Phase 0 的开放 PR 比对发现两个开放 PR（#2882、#2883）已合计覆盖全部 8 项，触发 GOAL 的 tripwire（覆盖 ≥ 50% → 停止实现、只交基线与台账）；随后 #2883 合入，#2882 rebase 到其上并收敛。本 track 因此**未改动任何源码、测试或数据**，交付的是：两个时点的本机实测证据、覆盖度审计、决策与审查记录（`.planning/master-residual-deep-water-202612/`），以及本台账。作战图原文见 `.planning/master-test-burndown-202612/TRIAGE.md`（随 #2882 分发）；其 `ac436ba469` 时点全文与 #2883 合入后的 reconciliation 段落已固化在本 track 的 `BASELINE.md`。
