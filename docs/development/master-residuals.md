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

---

# GOAL 03 · 全量套件残余清零——13 项处置台账（foundation-residual-red-zero-202612）

> **用途**：#2996（fast-suite-green c 轮）移交的 5 个基线红目标 + 3 条范围外 P1 + #2883 行 6（lab14 preflight）+ #2883 行 3（mission wired 用例）+ #2991 遗留 5（network_probe loopback 用例），另随附 2 条 P2 清偿——共 13 行。
> **读法**：全部结论出自本机实测（无 CI 证据）；命令 + 退出码在 `.planning/foundation-residual-red-zero-202612/EVIDENCE.md`，归因与裁决在 `DECISIONS.md`（D-001…D-012），失败原文摘录在 `BASELINE.md` §2/§3。行内「复验」均指 worktree 根目录 `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<注册名>' -j1 --output-on-failure`。
> **基线漂移注记**：GOAL 撰写后 master 合入 #2994/#3000，①`libqgis_gui.so` 断链（PR #3003 标题缺陷，其文件归 #3003——本 track 以**本地未提交解锁**绕行，零提交 src/gui）；②`test_build_wiring_drift` 在 pristine 基线 221 条违例。两者按 GOAL 让位条款 + D-006 处置（②已随 item-7 修复）。
> **行口径**：主表 11 行 = item-1…11，另 2 行 P2 随附清偿（D-005）。
> **注册名注记**：本 track 的对话框/窗口/mission/probe 族测试按纯 TEST_CASE 名注册（无目标名前缀），`ctest -R '<目标名>'` 会空匹配且 exit 0（假绿）——下表命令一律使用真实注册名；GOAL gate 1 的字面命令同样受此影响，其等价执行见 EVIDENCE「过程注记」。

## 总表

| # | 项 | 基线 | 处置 | 状态 | 复验 | 剩余缺口 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `test_m2_dialog_stress`（`minimumWidth>=500`） | 红（`M2 Batch B :550` → `0 >= 500`；对话框 = `ProductImportDialog`） | #2928（`8e6efac529`）有意删除硬编码 `setMinimumWidth(560)`，但该对话框从未接入设计系统 `SicnuUi::polishDialog`（兄弟对话框均靠它兜底）→ 迁移遗漏；产品修复一行 `SicnuUi::polishDialog( this, 560 )`，断言逐字不动（D-010） | `fixed` | `-R '^M2 '` → 100%（5 用例；修复前 4/5） | 无 |
| 2 | `test_batch_processing_dialog`（2 败） | 红（#2996 记录，两个 `[layout]` 用例） | 当前基线态红未再现 | `closed-as-passing` | `-R '^Batch (dialog\|run\|algorithm\|RS) '` → 100%（7 用例，含两个 `[layout]`） | 无 |
| 3 | `test_edit_roi_semantics`（NoData 交集 1 败） | 红（exit 8：`validPixelCount 30≠12`、`band1 max 255≠169`） | 夹具双哨兵（255/1255）违反 GeoTIFF 单 GDAL_NODATA 约束（GDAL 警告实证）→ 共享 255 哨兵；产品 `RsRoiSemantics` 无缺陷，oracle 断言逐字保留 | `fixed`（夹具） | `-R '^test_edit_roi_semantics$'` → 100%（5/5 用例） | 无 |
| 4 | `test_mission_runtime_parity` needle（pi 源钉住） | 红（ts 默认清单尾部新增 `asset` 族） | 测试侧 needle 更新为 12 族含 `asset`（整串精确断言不变）；`pi/**` 归 track 06 不改 | `fixed`（测试侧） | 二进制全量 6/6（123 断言，含 `the mission family is wired into every surface`） | 无 |
| 5 | `test_obia_main_window` 链接失败 | 红（两层断链） | ①#3003 gui 缺陷：本地未提交解锁（零提交）；②归档序：`qgis_app_classify` 提为直接依赖置于 `test_fixture_dialog` 之前（`a1029d69d9` 引入的 GuiJobHandle/RsScanPool 用法） | `fixed`（测试链接序；①归 #3003） | 链接 exit 0 + 二进制全量 14/14（120 断言） | 无（①由 #3003 合入根治；本 track 零提交该文件） |
| 6 | `qgis_python.cpp:827` `Qt::ConvertInvalidToNull` | 编译探针 rc=1（2 错误） | `QStringConverterBase::Flag::ConvertInvalidToNull` + 显式指针/长度 `toUnicode` 重载（QtCore5Compat 语义逐字保留）；探针 rc=0 | `fixed` | `-fsyntax-only` 探针 exit 0（ci-full 真实编译命令） | 无 |
| 7 | `test_build_wiring_drift` Rule 11 / 13 判定缺陷 | pristine 基线 221 违例（含 #2994/#3000 漂移） | 门禁六缺陷修复（PARSE_ARGV erase+2 本体、__positional 别名、list(APPEND) 折叠、`$<TARGET_OBJECTS:>` 承载边、Rule 11 定义点归属、Rule 13 显式 moc）+ 3 真实漂移修复；3 个人造违规 SECTION 证明规则仍报错 | `fixed` | `-R 'build wiring drift'` → 11/11 绿；pristine 复测 exit 42/221 → 修复后 exit 0 | 无 |
| 8 | `test_build_debt.py` 无豁免机制 | 默认 exit 1（8 条双编源） | 7 条由 `test_fixture_python_host` 夹具清偿（debt 8→2）；`--allowlist`（schema + stale/dup/坏 JSON 退出码契约）落地，未登记债务仍 exit 1 | `fixed` | `--allowlist` exit 0 / 无参 exit 1 / PARTIAL→1 / `--json` 恒 0（8 分支实测） | `sicnu_algorithm_dialog.cpp`(2) 走书面豁免（seam 属后续 track） |
| 9 | lab14 preflight（3 required vs 1 executable） | drift（#2480 手工对齐被再生成覆盖） | 编译器侧裁决：`required_operators` 恒 = 可执行 operator 阶段，不再并入 `requiredOperatorIds`（D-011 依据）；再生成后 `--check` 0 drifted，15 artifacts 仅 lab14 变更 | `fixed` | `-R 'test_buildci_swarm_w6b_01'` → 23/23 绿（含 preflight 用例）；`-R 'Committed artifacts are drift-free'` → 绿 | 无 |
| 10 | mission family wired 用例（#2883 行 3） | 红（同 item-4 根因） | 同 item-4（needle 更新） | `fixed`（测试侧） | 同 item-4 复验 | 无 |
| 11 | `test_network_probe.cpp` 缺真 fetcher loopback 用例（#2991 遗留 5） | 缺用例 | 新增 `the production blocking fetcher fetches GetCapabilities over loopback`：worker 线程 `QTcpServer` 假 WMS-CAPS + `makeProductionCapabilitiesFetcher` 实抓 | `fixed` | 二进制全量 12/12（40 断言） | 无 |
| 12 | `execution_id.h` 头不自带 Qt 包含面（P2） | 线索修正 | `<QString>` 深度用于接口，GOAL 两路径均不适用；实际危害已被结构性解决（sicnu_processing PUBLIC Qt6::Core + 两测试消费者显式链） | `closed-as-passing` | 消费者编译面核查（EVIDENCE R7） | 无 |
| 13 | `test_gdal_errors.cpp` `QDir::current()`（P2） | 线索已失效 | master 现用 `QTemporaryDir`；仅删残留未使用 `#include <QDir>` | `closed-as-passing` | 二进制全量 8/8 ×2（15 断言） | 无 |

**open = 0**。子集正则注记：首轮 `-R 'M2 Dialogs'`（3/5）与 `-R 'ObiaMainWindow'`（11/14）为**子集匹配**（审查 #3 抓出 m2 子集恰好排除了失败用例），本表「复验」列已全部改为全覆盖命令。本节补充的两个清偿性产出（非清单行）：`test_fixture_python_host`（嵌入 lane 6 目标改链夹具，链接验证见 EVIDENCE R5）、mission parity 二进制首次在本机可编译（补 QJson/object_identity 包含面）。

---

# GOAL 02 · 全量快速套件最后一段——7 条处置台账（foundation-fast-suite-last-mile-202612）

> **用途**：#3016（foundation-residual-red-zero）收尾全量剩余的 7 条（#3016 PR_BODY「未通过」表全部行）+ 1 条随附清偿（`find_lupdate()` 环境错误契约）——共 8 行；另附基线全量暴露的 10 条范围外新红的归属登记（9 条 `deferred-owned-by-<owner>`、1 条 `closed-as-passing`；本 track 写范围之外未修复）。
> **收尾注记**：收尾全量在 `8251370945`+本 PR 上测得 **13259 / 13207 passed / 12 failed / 40 skipped**（核验 0 错位 / 0 漏跑 / 0 泄漏）；12 = 9 范围外红 + `module_registry` + `r23_e`（#3017/#3018 套件期间合入 → 活引用伪红）+ `ObiaMainWindow: busy admission…`（flaky：隔离 3/3 Passed）。随后 rebase 到 `8ef6a2daab`，定向复验：`module_registry` **Passed**（#3018 根治）、`r23_e` **Passed**、本 track gates 19/19、自测 20/20；9 条范围外红仍红 → 最终基点预期 fast-suite 失败集 = **9，全部范围外**。
> **读法**：全部结论出自本机实测（无 CI 证据）；命令 + 退出码在 `.planning/foundation-fast-suite-last-mile-202612/EVIDENCE.md`，裁决在 `DECISIONS.md`（D-1…D-12），失败原文在 `BASELINE.md` §2/§3。行内「复验」均指 rebase 后基点 `8251370945` 上的 worktree 根目录 `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<注册名>' -j1`。
> **基线注记**：基线全量在 `dec0e3d243` 测得（**13258 / 13201 passed / 17 failed / 40 skipped**；有效运行 = attempt-2[chunk 00–41] ⊕ attempt-3[chunk 42–66]，取证链见 EVIDENCE `FAST_SUITE`）。套件期间 #3002 合入，修复轮前 rebase 到 `8251370945`（D-10）；新基点上 17 条逐条**定向**复验，未再跑全量（收尾全量另记）。
> **注册名注记**：GOAL Completion gate 的字面命令 `ctest -R '^test_buildci_swarm_w6b_55$'` 与 `'^test_theme_selector_parity$'` 均为**空匹配 + exit 0（假绿）**——两者按 Catch2 TEST_CASE 名注册（`test_buildci_swarm_w6b_55::…`、`test_theme_selector_parity::Theme: …`）；本表命令一律为真实注册名（D-11）。

## 总表

| # | 项 | 基线 | 处置 | 状态 | 复验 | 剩余缺口 |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens`（source-pin） | 红（`:987` needle `statusOk( SicnuUi::Tokens::themeIsDark` 缺失） | #2993（`10d5063ba8`，晚于 needle 的 `23f3d7ae9f`）有意把令牌取色改为文件局部辅助函数以解 agent(L4)→app_shell(L5) 向上 include；实测 `llmDialogThemeIsDark` ≡ `themeIsDark`、8 个状态 RGB 与 `design_tokens.h` 逐值一致 → needle 更新为**双文件同步钉**（主题跟踪契约 + 4 个辅助函数在用 + 8 个 RGB 两侧同时存在；比旧单机制 needle 更强）（D-4） | `fixed-test` | `-R 'llm settings status colors'` → 2/2（与 #2 合跑）；整二进制 `^test_app_swarm_w4_21::` + `^test_mixed_swarm_w4_34::` → 120/120；突变：极性对调 → FAIL、仅改 `Dark::ok` → FAIL（点名）、对照改 `accentHover` → PASS | 无 |
| 2 | `test_mixed_swarm_w4_34::expression line edits validate for real…`（source-pin） | 红（`:34` needle `parserError() const { return true; }` 缺失） | #2908（`632f50d087`，晚于 needle 随文件引入的 `80ee411448`）有意以 `QgsExpression::hasParserError()` 真实现替换常真保守桩 → needle 改钉定义行 + `return exp.hasParserError();`；用例名尾段同步、前缀 `expression line edits validate` 保留（D-5） | `fixed-test` | 同 #1；突变：回退常真桩 → FAIL（7/8） | 无 |
| 3 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels`（登记表） | 红（`:301` `nonSlowLabels` 唯一违规 = `test_local_gate_semantics`） | `tests/CMakeLists.txt` 该 `add_test`（TIMEOUT 600）`LABELS FAST` → `LABELS SLOW`；fast suite 以 `-LE SLOW\|LONG_RUN\|tier=platform` 选取，该自测随之退出 fast 人口、由定向 gate 承担（D-7） | `fixed-registration` | `-R '^test_buildci_swarm_w6b_55::'` → **10/10**（含 #13118） | 无 |
| 4 | `test_xui02_theme_scaling_bypass`（棘轮基线） | 红（`rs_georef_flowchart_widget.cpp: stylesheet_font shrank 5 -> 2 — debt repaid!`） | 债务已由 `src/app/georeferencer/rs_georef_flowchart_widget.cpp` 的既有改动还清，基线未同步 → `tools/X-UI-02/baseline.json` 该条 5 → 2（仅下调；独立重数 = 2） | `fixed-test`（棘轮基线数据） | `-R '^test_xui02_theme_scaling_bypass$'` → 1/1；`check_theme_scaling_bypass.py` → `PASS — 27 baseline bypasses pinned, zero drift` | 无 |
| 5 | `test_local_gate_semantics`（门禁自测） | 红（`BAD pass path exits 0 (got 1)`，18/19） | #2990（`89161e7377`，晚于夹具）给 github 步加 fail-closed（#2975：`origin/master` 不可解析即 FAIL）；夹具沙箱非 git 仓库 → 必红。`scripts/local-gate.sh` 语义正确、**零触碰**；夹具补 `git init` + 基线提交 + `refs/remotes/origin/master` → HEAD（hooksPath 隔离）（D-6） | `fixed-fixture` | 直跑 `bash tests/test_local_gate_semantics.sh` → **19 passed / 0 failed**；`-R '^test_local_gate_semantics$'` → 1/1 | 无 |
| 6 | `module_registry`（库拆分登记） | 红（`rs_analysis_classification` / `rs_analysis_georef` / … `not in any module`） | #3000 系库拆分后的 `cmake/modules.json` 登记；`cmake/modules.json`、`cmake/SicnuDomains.cmake` 归 track 01（`zcode/module-registry-completeness-202612`） | `closed-as-passing`（原 `deferred-owned-by-module-registry-completeness-202612`；track 01 = #3018 于本 track 收尾期间合入） | rebase 到 `8ef6a2daab` 后 `-R '^module_registry$'` → **1/1 Passed**（4.58 s）；本 track 零触碰 `cmake/modules.json` | 无 |
| 7 | `ci_gate_scripts::test_model_lifecycle_without_locked_node_modules_is_not_executed`（期望过时） | 红（期望 `model-runtime-lifecycle: not-executed`，实际 `PASS (included per GOAL 05 WP C)`） | #2917 review round（`becc5873ff`）起门禁对**存在的** lifecycle 文件实跑；prerequisite 未满足由测试自身 `# SKIP reason=prerequisite-unmet` 标记报告为 `skipped`，`not-executed` 保留给文件缺失。夹具假 node 改为发 marker，断言改钉 `skipped` 并拒绝 `not-executed`；方法名同步（D-3） | `fixed-test` | `-R '^ci_gate_scripts$'` → 1/1；`python3 -m unittest tests.test_ci_gate_scripts` → Ran 13, OK | 无 |
| 8 | `check_translation_freshness.py` `find_lupdate()` 对 dangling `$LUPDATE` 抛 `FileNotFoundError`（随附，#2917 记录的 P3） | 复现：`LUPDATE=/nonexistent/lupdate … --repo-root .` → traceback，exit 1（契约 exit 2） | `$LUPDATE` 补与 `--lupdate` 参数同款的 `is_file()` 检查；dangling → `None` → 既有 "no lupdate binary found" exit 2 路径（D-8） | `fixed-source` | dangling → exit 2 无 traceback；有效 env → 0 PASS；未设 → 0 PASS（`unfinished=0, new=0`）；`--selftest` → PASS | `scripts/local-gate.sh:277` 注释仍写"no existence check"（注释级、零行为；该文件本 track 零触碰） |

**open = 0**。翻译新鲜度在本机基线 PASS（`unfinished=0, new messages=0`，24754 = 24754）→ 无条目可补、`.ts` 零触碰；#3014 记录的 4 条消息已由此前主干补译清偿。

## 范围外新红（基线全量暴露；已登记归属，本 track 写范围之外未修复）

> 这些行在基线清单（`summary.json` 17 条）内，但处置所需文件不在本 track 的 GOAL Write scope → 状态一律 `deferred-owned-by-<owner>`；owner = 被钉源 / 引入提交所在子系统（当前**无活跃 track**，已在 PR_BODY「未通过」表列为待分诊）。

| 用例 | 失败摘要 | 归属 | 状态 |
| --- | --- | --- | --- |
| `test_app_wave5_review2739_pins::wave5 #2725: data doctor export…` | `QFile out( filePath );` needle 缺失 | outputs-phase5（`3cd71d0665` 改 `data_doctor_dialog.cpp` 为 QSaveFile） | `deferred-owned-by-outputs-phase5` |
| `test_preflight::Dynamic estimates reflect actual working sets` | `est["basis"] == ""` | preflight（`5df691737a`） | `deferred-owned-by-preflight` |
| `test_download_center_restore::re-export never overwrites…` / `::cleanup removes only product-marked…` | `REQUIRE_FALSE( QFileInfo::exists(…) )` → `!true` | outputs-phase5（`3cd71d0665`） | `deferred-owned-by-outputs-phase5` |
| `D8 drift: derived sidecar fields match live descriptors` | `committed["capability"] != derived` | derived-data | `deferred-owned-by-derived-data` |
| `Exit path: GUI and MCP tails share the shutdown pair` | `countOf( je ) = 0`（钉 `src/app/main.cpp`） | app shell（`82e6254aaa`） | `deferred-owned-by-app-shell` |
| `perf observatory verify: O6 baselines before all runs` | `report.add(not added and ok_c,` needle 缺失 | scripts（`bfcdd5cb2a`） | `deferred-owned-by-scripts` |
| `test_processing_swarm_w4_42::W4-42 geometric transforms expose real conditioning` | `lambdaMax / lambdaMin` needle 缺失 | processing（`1bc4588754`） | `deferred-owned-by-processing` |
| `test_i18n_string_audit` | `band_tools.cpp=23 > file cap 20` | processing/i18n（`73b8b3657d`） | `deferred-owned-by-processing-i18n` |
| `r23_e_merge_registration_integrity` | 以活引用 `origin/master` 为基（lost = base − head）；套件期间 master 合入新注册（#3002 的 `test_verify_forwarding_removed`；收尾期间 #3017/#3018 的 `test_mcp_http_auth` 等），旧基点 HEAD 缺它们 → 报 lost | **非红**：两次 rebase 后均 `Passed`（最新 `8ef6a2daab` → 1/1） | `closed-as-passing` |
| `ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)` | 收尾全量 chunk 22 失败 1 次：`CHECK( startSegmentationTask(opts) == -1 )` → `1 == -1`，`[test error modal] Segmentation output is unreadable` | obia（flaky：隔离 3/3 Passed ~1.17 s、整二进制 11/11、基线通过） | `deferred-owned-by-obia`（flaky，待稳定化） |

# GOAL 03 · OCR 深审 P2/P3 —— agent/app/vendored 三张清单从未认领的 39 条（p2p3-inline-a-agent-app-vendored-202612）

分支基线 `origin/master = 08653f39d8`（2026-12-29，含 #3019）。内嵌清单 39 条逐一处置：

**fixed 12 / already-fixed 25 / wontfix-with-reason 1 / needs-product-track 1**（deferred 0；回归用例 `test_a1_w2` / `test_a2_w2` / `test_a3_w2`，用例名含清单编号）。

vendored（A3）仅加最小守卫；本 track 为 vendored 改动新增 `// exp-rs <编号>:` 标注约定（仓库原无约定）。

| # | 编号 | 位置 | 状态 | 处置 / 证据 |
|---|---|---|---|---|
| 1 | AG3-01-F05 | `src/agent/harness/tool_shortlist.cpp` | fixed | `test_a1_w2::AG3-01-F05`（行为级）。前一批（4251cf9ca7）只挡了非字符串元素；显式 `""` 经 `scoreCandidate` 的 `find("")` 仍全匹配。本 track 在 `boundedFilter` 单一收口点丢弃空白条目（同治 tags/families） |
| 2 | AG3-01-F06 | `src/agent/harness/context_checkpoint.cpp` | already-fixed | `test_a1_w2::AG3-01-F06`（行为级：object 型 path / string 型 revision → stale-by-construction，无 LogicError）。HEAD `stalenessReport` 已带 isObject/isString/isIntegral 守卫 |
| 3 | AG3-02-F02 | `src/agent_ops/task_center_executor.cpp` | already-fixed | `test_a1_w2::AG3-02-F02`（源契约钉 #2312 AG-13-F01 仲裁分支：row 消失后由 job snapshot 判 Succeeded/Cancelled/Failed，job 记录也消失才 TASK_NOT_FOUND） |
| 4 | AG3-02-F03 | `src/agent/spatial_tools/sample_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F03`（行为级：fields[] 含数字/对象元素 → typed INVALID_PARAMETER，无异常逃逸） |
| 5 | AG3-02-F04 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F04`（行为级：[700,500,600] 与 [500,500,600] → continuum_valid=false；严格递增对照为 true） |
| 6 | AG3-02-F05 | `src/agent/spatial_tools/spectral_spatial_tools.cpp` | already-fixed | `test_a1_w2::AG3-02-F05`（行为级：WAVELENGTH=0.66 + WAVELENGTH_UNITS=um → 660 nm） |
| 7 | AG3-02-F06 | `src/agent/runtime/agent_tool_host.cpp` | fixed | `test_a1_w2::AG3-02-F06`（源契约）。`spatial:raster_inspect` / `spatial:vector_inspect` 改经 QtConcurrent 下放（与 python-approval 快照同惯用法），结果文档逐字段不变；worker 异常转换为内联路径同款 `native_dispatch_error`；析构排空在途调用（libgdal exit-139 对等）。`asset:export` **不下放**——其 execute() 读主线程 DataManager/WorkspaceService；`geometric_registration` 本就走 dispatcher→TaskCenter |
| 8 | AG3-02-F07 | `src/agent/widgets/download_center_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F07`（源契约钉：16 MiB 字节上限 + schema fail-closed + 条数上限） |
| 9 | AG3-02-F08 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F08`（源契约钉：析构 waitForFinished 排空 thumbnail） |
| 10 | AG3-02-F09 | `src/agent/widgets/output_preview_widget.cpp` | already-fixed | `test_a1_w2::AG3-02-F09`（源契约钉：±inf 种子 + 非有限跳过） |
| 11 | AG3-02-F10 | `src/agent_ops/repair_approval.cpp` | already-fixed | `test_a1_w2::AG3-02-F10`（行为级：同参两次铸发 nonce 必异且均可通过 MAC 校验；熵源 getentropy） |
| 12 | AG3-02-F12 | `src/agent/tool_catalog/agent_tool_catalog.cpp` | fixed | `test_a1_w2::AG3-02-F12`（行为级：ANY-of 单调性 {optical} ⊆ {optical,sar}）。schema 文本与 host 层（AG3-02-F11 注释）均定义 ANY-of，仅 matcher 为 AND |
| 13 | UI3-02-F05 | `src/app/shell/workflow_session_controller.cpp` | already-fixed | `test_a2_w2::UI3-02-F05`（源契约钉：commit 失败 → failed/setFailed 早退，先于 success） |
| 14 | UI3-02-F06 | `src/app/qgsclipboard.cpp` | fixed | `test_a2_w2::UI3-02-F06`（源契约钉）。转换失败计数经 messageBar Warning 上报；#2316 的降级粘贴语义保留，不再静默错位 |
| 15 | UI3-02-F09 | `src/app/obia/rs_obia_operator_adapter.cpp` | already-fixed | `test_a2_w2::UI3-02-F09`（源契约钉：坏表头 / 截断行 / 非数值非有限 三类 typed error） |
| 16 | UI3-02-F12 | `src/app/main_window.cpp` | fixed | `test_a2_w2::UI3-02-F12`（源契约钉）。catalog 嵌入失败由 qWarning-only 改走 `notifyAutosaveIssue`（日志 + 通知中心） |
| 17 | UI3-02-F13 | `src/app/main_window.cpp` | needs-product-track | 读法 A = autosave 保持 GUI 线程同步（QgsProject::write 与 layer/provider 线程亲和，以停顿换一致性）；读法 B = 离线化（需 project-write 序列化器重构 + 线程亲和审计）。无法判定哪侧正确 → 两读法并存（DECISIONS D9） |
| 18 | UI3-02-F15 | `src/app/session/crash_record.cpp` | fixed | `test_a2_w2::UI3-02-F15`（行为级：40×2 KiB 通知 → 片段 < 32 KiB、嵌入后可解析、保留最新且有序）。字节截断改为条目级收缩，片段按构造良构 |
| 19 | UI3-02-F16 | `src/app/session/recovery_dialog.cpp` | fixed | `test_a2_w2::UI3-02-F16`（源契约钉）。copy-fail 与 publish-catch 两分支均检查 staged 清理结果，失败即 qWarning |
| 20 | UI3-02-F17 | `src/app/qgis_app_facade.cpp` | already-fixed | `test_a2_w2::UI3-02-F17`（源契约钉：rollBack 失败 → MessageBar Critical） |
| 21 | UI3-03-F02 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | `test_a2_w2::UI3-03-F02`（源契约钉）。`m_requestEpoch` → `shared_ptr<atomic>`：worker 按值捕获计数器、不再解引用 widget，消除 QPointer 检查后析构的 UAF 窗口；GUI 闭包判定不变 |
| 22 | UI3-03-F03 | `src/app/workbench/georef_dual_window.cpp` | fixed | `test_a2_w2::UI3-03-F03`（源契约钉）。每次 enable 重设 base/compare 层（重载图层后 swipe 显示新层而非悬垂旧层） |
| 23 | UI3-03-F04 | `src/app/workbench/classification_studio_widget.cpp` | wontfix-with-reason | `runMagicWandAt` 全仓仅 tests 调用（git grep：定义 + 头 + `tests/test_classification_studio_widget.cpp` 三处）；`.planning/issues-sweep-20261206/ledgers/W4-23.jsonl` 记其为留待接线的集成缝（拟接 main_window_view.cpp canvas 点击，非本 track 写范围）。删除 ~20 行死代码的收益 < 移除已记录集成缝的风险（DECISIONS D10） |
| 24 | UI3-03-F05 | `src/app/widgets/cross_section_widget.cpp` | fixed | `test_a2_w2::UI3-03-F05`（源契约钉）。采样数在 double 域封顶后再窄化，ceil > INT_MAX 不再 UB |
| 25 | UI3-03-F06 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | `test_a2_w2::UI3-03-F06`（源契约钉）。bbox floor/ceil 在 double 域 clamp 后再窄化 |
| 26 | VD-01-F01 | `src/core/pal/feature.cpp` | already-fixed | `test_a3_w2::VD-01-F01`（行为级，公开 PAL API）。清单路径（空 GEOS_POINT 注册到 Layer）在 HEAD 被 `Layer::registerFeature` 的 `GEOSisEmpty_r` 守卫挡住（096194d98c）；用例同时显示空点带 1 个 NaN 坐标（`getNumPoints()==1`），"空数组读 x[0]" 的 UB 前提对点不成立。本 track 初版加在 `createCandidates` 的守卫不触发该场景，已撤回（D20） |
| 27 | VD-01-F02 | `src/core/pal/geomfunction.cpp` | already-fixed | `test_a3_w2::VD-01-F02`（行为级：共线四边形 reorder 返回 false，无越界） |
| 28 | VD-02-F01 | `src/core/plugin_host.cpp` | already-fixed | `test_a3_w2::VD-02-F01`（源契约钉：同名即 reportPluginFailure + false，不覆盖属主条目） |
| 29 | VD-02-F02 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | `test_a3_w2::VD-02-F02`（源契约钉：PJ_TYPE_DERIVED_PROJECTED_CRS 的三处使用均在 `PROJ_VERSION ≥ 9.2` 条件内） |
| 30 | VD-02-F03 | `src/core/proj/qgscoordinatereferencesystem.cpp` | already-fixed | `test_a3_w2::VD-02-F03`（源契约钉：codesQueryFailed → 跳过该 authority，不删 tbl_srs） |
| 31 | VD-04-F01 | `src/core/qobjectuniqueptr.h` | already-fixed | `test_a3_w2::VD-04-F01`（行为级：reset/operator= 自赋值后对象存活、不 double delete） |
| 32 | VD-04-F02 | `src/core/qgis.h` | fixed | `test_a3_w2::VD-04-F02`（行为级）。前一批（test_core_swarm_w5_01 只钉 `1e19,-3` 的 long-long 域）未覆盖极负精度：`-INT_MIN` 一元取负 UB、`pow(10,巨值)=inf` 致 `0*inf=NaN` 输出 "nan"。本 track 在 double 域取负并封顶指数（exp-rs 标注）；precision ∈ [-300,-1] 输出逐位不变 |
| 33 | VD-05-F03 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | `test_a3_w2::VD-05-F03`（源契约钉：每条编辑路径恰一次 loadHtml——setUrl 内部加载则 stub 不加载；setHtml 不加载则 stub 加载）。指控与 096194d98c 之前的旧版相符 |
| 34 | VD-05-F04 | `src/gui/antigravity_codeeditor_stubs.cpp` | already-fixed | `test_a3_w2::VD-05-F04`（源契约钉：Manual/Url radio 槽尾部同步 enabled） |
| 35 | VD-07-F01 | `src/gui/vector/qgsvectorlayerproperties.cpp` | already-fixed | `test_a3_w2::VD-07-F01`（源契约钉："first style is not exempt" + 全样式 exists 避撞） |
| 36 | VD-09-F04 | `src/core/textrenderer/qgstextrenderer.cpp` | already-fixed | `test_a3_w2::VD-09-F04`（源契约钉：null clone → break，先于 startRender） |
| 37 | VD-09-F07 | `src/core/vectortile/qgsvectortileutils.cpp` | already-fixed | `test_a3_w2::VD-09-F07`（源契约钉：QUrl::resolved 相对解析） |
| 38 | VD-09-F08 | `src/gui/auth/qgsauthconfigedit.cpp` | already-fixed | `test_a3_w2::VD-09-F08`（源契约钉：disabled 分支 `if ( buttonBox )` 守卫） |
| 39 | VD-10-F05 | `src/gui/qgsexpressionbuilderwidget.cpp` | already-fixed | `test_a3_w2::VD-10-F05`（源契约钉：`write() != payload.size()` 短写校验） |

**open = 1**（UI3-02-F13，needs-product-track：两读法见 DECISIONS.md D9）。

备注：两处改判均由行为级用例驱动——VD-04-F02 由 already-fixed **改判 fixed**（HEAD 上复现 "nan"，前一批只挡住了 long-long cast 域的 UB）；VD-01-F01 由 fixed **改判 already-fixed**（清单路径已被前一批 `registerFeature` 守卫挡住，且空点带 1 个 NaN 坐标、UB 前提不成立）。
