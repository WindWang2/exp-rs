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
| R7 cn_fixtures CBERS | 红 | 绿 | `fixed`（oracle 路线） | #2883 | 夹具编号对齐 B5–B8 | 已按 ADR 0224 #13 裁决（别名层已实现：`cn_product_metadata` 常量别名表，未知编号降级 unknown） |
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
- **剩余缺口（已按 ADR 0224 #13 裁决收口）**："产品本地编号 → 官方波段"的别名解析层已实现——`cn_product_metadata` 侧常量别名表（MUX 1–4→B5–B8、WFI 1–4→B13–B16，位置对应、来源注明 INPE 文档、可随官方文档修订），未知编号不进表、降级 reported "unknown" note，绝不猜测；`isAliasRow` 保证注册表回退 band 清单只含官方行。用例 test_contract_rulings_w1_geo（cn-band-aliases）。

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

---

## wave 2 · OCR 深审 P2/P3 清单封闭清偿（`swarm-p2p3-wave2-202612`）

> **范围**：五张清单按模块分片的 R2–R13 共 255 条，全部封闭处置（fixed 148、already-fixed 71、wontfix-with-reason 18、needs-product-track 13、not-reproduced 5；`open` = 0）。逐条证据（命令、用例名、提交）在 `.planning/swarm-p2p3-wave2-202612/EVIDENCE.md`；本文只登记 id · 状态 · 证据指针。
> **未处置**：REMAINDER 252 条（processing 112 / operators 84 / cli 31 / scripts 21 / 杂项 4）留 wave 3。
> **复验命令**：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R '_w2_'`（终版树实测 100% / 69 条；只按目标名构建的 build 目录会多出未构建 lane 的 `<target>_NOT_BUILT` 占位，届时可加 `-E '_NOT_BUILT'`）。

| 编号 | 级别 | 位置 | 状态 | 证据 |
|---|---|---|---|---|
| EN-27-F14 | P2 | src/data/artifact_object_pool.cpp:420 | fixed | forgetExecution 传播 stepFailed/markTrash 失败;`test_data_w2_r2` "EN-27-F14"（DROP TABLE 后 forget=false） |
| EN-28-F01 | P2 | src/data/governance/governance_store.cpp:983-1017 | already-fixed | sqlite3_backup step/finish 双检（:1030-1033）+ saveStoreAs 失败即 close 不落部分索引（workspace_service.cpp:167-172）;中途失败由 SQLite backup 回滚保障；`rg -nF "sqlite3_backup" src/data/governance/governance_store.cpp@origin/master → L1027`；`git log -S"sqlite3_backup" origin/master -- src/data/governance/governance_store.cpp → 353be94a05（基线内）` |
| EN-28-F02 | P2 | src/data/governance/metadata_pipeline.cpp:223-236 | fixed | 读取失败(digest 空)→ ++failed,不再盖 verified/fresh 戳;`test_data_w2_r2` "EN-28-F02"（chmod 000 场景） |
| EN-28-F03 | P2 | src/data/execution_fingerprint.cpp:651-658 | fixed | pool 对象 msecs 改为实际 stat（artifact_object_pool.cpp:393 注释块）,避免 mtime 漂移后 pool serve 永久失配；回归用例 `test_data_w2_r2` "EN-28-F03: lookupExecution reports the pool file's current mtime, not the store snapshot"（test_data_w2_r2.cpp:350） |
| EN-28-F04 | P3 | src/data/execution_fingerprint.cpp:708-710 | fixed | storeExecution 驱逐 victim 时清其全部 path claims;`test_data_w2_r2` "EN-28-F04"（改前同序 store 会误删复活条目） |
| EN-28-F05 | P3 | src/data/derivation_record.cpp:400-408 | wontfix-with-reason | 纯域边界重构;lineage.valueDomain="temporal_collection" 已显式区分,改动触及持久化 lineage 契约,风险>收益 |
| EN-28-F06 | P3 | src/data/execution_fingerprint.cpp:747-767 | wontfix-with-reason | 持锁 put() 是吞吐债非缺陷;移锁外引入新并发面,无既有错误行为 |
| EN-29-F03 | P2 | src/data/providers/gdal_raster_source_provider.cpp:94 | fixed | importRemote 将 s3://→/vsis3/、gs://→/vsigs/ 规范化注册（import_center.cpp）;`test_data_w2_r2` "EN-29-F03" |
| EN-29-F04 | P2 | src/data/providers/virtual_raster_source_provider.cpp:1127-1145 | fixed | sweep 移至 GDALOpen 成功之后（失败不再破坏上一代中间文件）;静态序断言 `test_runtime_w2_r2` "EN-29-F04";运行时注入需 data→runtime 依赖反转,记 DECISIONS |
| EN-29-F05 | P2 | src/data/governance/retention_records.cpp:23 | fixed | fromJson 数值字段严格 isDouble+有限+≤2^53,否则 nullopt;`test_data_w2_r2` "EN-29-F05" |
| EN-29-F06 | P2 | src/data/governance/repro_bundle.cpp:175 | fixed | 清单场景不可达:exportBundle 对非空输出目录整体拒绝(repro_bundle.cpp:126-137 occupancy guard 先于任何拷贝);digest 命中守卫(isFile+size)已补强为纵深防御;`test_data_w2_r2` "EN-29-F06" 钉守卫契约；目标位仅信任 isFile+size 相符,否则删除重拷;目录占据→告警+引用退化;`test_data_w2_r2` "EN-29-F06"（两子案例） |
| EN-29-F07 | P2 | src/data/governance/workspace_validator.cpp:194 | fixed | orphanResults(maxDiagnostics+1) 封顶加载;随 "EN-29-F08" 用例同跑孤儿节；回归用例 `test_data_w2_r2` "EN-29-F07: the orphan scan is bounded by the diagnostic cap"（test_data_w2_r2.cpp:398） |
| EN-29-F08 | P2 | src/data/governance/workspace_validator.cpp:133 | fixed | datasets(0)/results(0) 全量扫描+stepFailed→store.scan_failed 告警;`test_data_w2_r2` "EN-29-F08"（502 数据集,第 502 个缺成员,改前漏报） |
| EN-29-F09 | P2 | src/data/governance/workspace_service.cpp:1026 | ruled-adr-0224 | 2s 正向完整性缓存窗口内的存储损坏:(a)保存失败关店 (b)照写并在 payload 标注 degraded——两种读法改变对外保存契约。**裁决 (ADR 0224 #1)：(a)**——live 快照失败/节扫描不完整时保存拒绝（lastSaveFailure 按原因分型并携带"重建索引"提示）并关店；部分文档不进降级守卫缓存。用例 test_contract_rulings_w1_data |
| EN-29-F10 | P2 | src/data/virtual_raster_recipe.cpp:263 | fixed | noDataFillValue 存在时必须 isDouble;`test_data_w2_r2` "EN-29-F10" |
| EN-29-F11 | P3 | src/data/import_session.cpp:379 | fixed | 删除 anyAdmissible 死变量;`test_data_w2_r2` "EN-29-F11" 契约钉 |
| X-DATA-01-F14 | P2 | src/data/execution_fingerprint.cpp:553-586 | wontfix-with-reason | size+mtime 是源码注释声明的刻意代理（:557-562）,逐字节哈希使缓存失效,同毫秒同长度篡改属带外破坏场景 |
| X-EN-06-F11 | P2 | src/data/execution_identity_bridge.cpp:137 | already-fixed | SessionEntry.probeStarted newer-wins（:63-68 注释引用本 id;store() :88-90 旧探测落败）；`rg -nF "probeStarted" src/data/execution_identity_bridge.cpp@origin/master → L65`；`git log -S"probeStarted" origin/master -- src/data/execution_identity_bridge.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F12 | P2 | src/data/providers/remote_source_cache.cpp:423 | already-fixed | decodedKey 先解码再比对（:424-433 注释引用本 id）；`rg -nF "X-EN-06-F12" src/data/providers/remote_source_cache.cpp@origin/master → L424`；`git log -S"X-EN-06-F12" origin/master -- src/data/providers/remote_source_cache.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F15 | P2 | src/data/source_descriptor.cpp:19 | ruled-adr-0224 | SourceKey 纳入 authConfigId 改变持久化去重身份:(a)按认证身份拆分（修正确性） (b)维持 URL 级去重（保连续性）。**裁决 (ADR 0224 #2)：条件式 (a)**——仅当 authConfigId 非空时纳入身份；无认证描述符身份逐字节不变（零迁移），有认证的按认证身份拆分；sourceKeyOf 同步镜像。用例 test_contract_rulings_w1_data |
| EN-20-F09 | P2 | src/runtime/chunk/resumable_tile_run.cpp:524 | fixed | sizing 门改 bufferElementCountChecked();`test_runtime_w2_r2` "EN-20-F09"（改前 runtime_error,改后 overflow_error 且拒绝包回绕） |
| EN-20-F10 | P3 | src/runtime/chunk/tile_checkpoint.h:83 | fixed | chunk 家族 FNV 基 1469598103934665603→标准 …6037（checkpoint/scratch/disk-tile 三文件+test_chunk_contract_11 oracle 同步）;`test_runtime_w2_r2` "EN-20-F10"（标准向量 0xaf63dc4c8601ec8c） |
| EN-21-F01 | P2 | src/runtime/observability/trace.cpp:285 | fixed | create_directories 走 pathFromUtf8 平台路径策略;`test_runtime_w2_r2` "EN-21-F01"（非 ASCII 目录写入） |
| EN-21-F06 | P3 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 删除 ModelSessionPool 拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06"（type_traits 静态断言） |
| EN-21-F21 | P3 | src/runtime/gpu/gpu_plane.cpp:242-248 | fixed | VramRollback RAII 守卫(make_shared/push_back 抛出即回滚 VRAM);source-contract 钉 `test_runtime_w2_r2` "wave-2 source contracts" |
| EN-21-F22 | P3 | src/runtime/gpu/gpu_plane.cpp:215-221 | wontfix-with-reason | 源码注释(:216-218)声明 warm 槽位公平上限为刻意设计,回收路径是 evictStale;自动驱逐健康 warm 会话=策略变更 |
| EN-21-F23 | P3 | src/runtime/exec/execution_governor.cpp:227-231 | wontfix-with-reason | 源码注释(:224-226)"catch the ledger up…Do not re-admit" 为记账设计,deleter 对称扣减;瞬态超账有池容量上界 |
| EN-21-F24 | P3 | src/runtime/observability/observability_export.cpp:15-31 | fixed | =+-@\t\r 前缀字段引号+' 前缀保护;`test_observability_export` "EN-21-F24" |
| EN-38-F02 | P2 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 与 EN-21-F06 同位置,本轮已删除拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06" type traits |
| EN-22-F01 | P2 | src/sdk/exprs/plugin_index.cpp:72 | already-fixed | 现码 :73 pathFromUtf8、:84/:87/:100 pathToUtf8,窄编码缝已消除；`rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin/master → L73`；`git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plugin_index.cpp → 17f816c091（基线内）` |
| EN-22-F04 | P2 | src/sdk/exprs/plugin_discovery.cpp:65 | already-fixed | 缓存键 = size+FNV 内容指纹(:67-90),注释 :59-66 明文关闭同 tick 同长度伪造；`rg -nF "fingerprint" src/sdk/exprs/plugin_discovery.cpp@origin/master → L59`；`git log -S"fingerprint" origin/master -- src/sdk/exprs/plugin_discovery.cpp → ed21700989（基线内）` |
| EN-22-F08 | P3 | src/sdk/exprs/external_process.h:59 | fixed | effectiveTimeoutSeconds constexpr(≤0→3600),run() 两处调用点;`test_exprs_external_process` "EN-22-F08"；**审查注记(RV-2 §3)**：plugin_manifest 仍允许 timeout 0 = "使用默认（3600 s）"，与本修复一致，不是不一致（D-36） |
| EN-23-F02 | P2 | src/sdk/exprs/plugin_package.cpp:126-131 | fixed | 拷贝后 !output\\|\\|input.bad() 检查,截断文件不再伪装成功;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:188） |
| EN-23-F08 | P3 | src/sdk/exprs/plugin_registry.h:74 | fixed | setContributionSink/setHostProcessRuntime/hostProcessRuntime 移出内联,经 gRegistryMutex 加锁;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:192） |
| EN-23-F09 | P3 | src/sdk/exprs/plugin_ui_schema.cpp:127-131 | not-reproduced | 现码递归在 && 左侧,每个 child 都被校验;`test_plugin_ui_schema` "EN-23-F09" 双坏 child 完整性钉；**最小复现尝试**：按 gist 场景构造"组内两个 child 均失败"的 UI schema 走校验 → 当前代码两个坏 child 都被报出（递归在 && 左侧，短路不吞后续 child）：tests/test_plugin_ui_schema.cpp:317 "EN-23-F09: every child of a failing group is validated" 在当前代码通过；缺陷不在当前代码中 |
| X-EN-04-F05 | P2 | src/sdk/exprs/plugin_index.cpp:72,83,86,99 | already-fixed | 同 EN-22-F01；`rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin/master → L73`；`git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plugin_index.cpp → 17f816c091（基线内）` |
| EN-24-F02 | P2 | src/plugins/framework/plugin_runtime_host.cpp:588-590 | fixed | 传播 storePluginModelRuntimeFactory 的 first-owner 拒绝;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:198） |
| EN-24-F05 | P2 | src/plugins/framework/plugin_runtime_host.cpp:593-601 | fixed | return registerExecutor 结果;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:198） |
| EN-24-F06 | P2 | src/plugins/host/plugin_host_session.cpp:218-247 | wontfix-with-reason | Windows 分支;本 track 无 Windows 编译验证面;quota 失败即拒 spawn 在嵌套 job/老 OS 环境有误伤面,风险>收益,留 Windows-capable track |
| EN-39-F01 | P2 | src/plugins/framework/data_provider_registry.h:46-50 | already-fixed | #1449:find() 返回 shared_ptr 共有句柄(:46-50 注释),卸载竞态已闭；`rg -nF "1449" src/plugins/framework/data_provider_registry.h@origin/master → L50`；`git log -S"1449" origin/master -- src/plugins/framework/data_provider_registry.h → c8c463d228（基线内）` |
| X-EN-04-F04 | P2 | src/plugins/host/plugin_host_process_runtime.cpp:33-36 | already-fixed | #2783:GetModuleFileNameW 宽 API + 容量倍增至 32768；`rg -nF "GetModuleFileNameW" src/plugins/host/plugin_host_process_runtime.cpp@origin/master → L46`；`git log -S"GetModuleFileNameW" origin/master -- src/plugins/host/plugin_host_process_runtime.cpp → 39584c0c7f（基线内）` |
| X-EN-05-F06 | P2 | src/plugins/framework/plugin_ui_schema_host.cpp:89 | already-fixed | :93-110 注释引用本 id + try/catch 吸收 delegate 异常；`rg -nF "X-EN-05-F06" src/plugins/framework/plugin_ui_schema_host.cpp@origin/master → L93`；`git log -S"X-EN-05-F06" origin/master -- src/plugins/framework/plugin_ui_schema_host.cpp → 79cb150550（基线内）` |
| EN-19-F10 | P2 | src/providers/wms/qgswmscapabilities.cpp:44 | fixed | redactWmsUriForLog(:44/:69/:621 三处日志);source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:205） |
| EN-20-F03 | P2 | src/providers/wms/qgswmsprovider.cpp:4496 | not-reproduced | :4695-4699 forceRefresh 已按 scale+extent 双键失效；**最小复现尝试**：走读 `getLegendGraphic(scale, forceRefresh, visibleExtent)`（origin/master qgswmsprovider.cpp:4682-4699）：`forceRefresh \|= mGetLegendGraphicScale != scale` 与 `\|= mGetLegendGraphicExtent != mapExtent` 两个独立键，同 scale 不同 extent 必然重取 → gist 所述"按 scale 单键失效"不在当前代码中；`rg -nF "mGetLegendGraphicExtent != mapExtent" src/providers/wms/qgswmsprovider.cpp@origin/master → L4699` |
| EN-20-F04 | P2 | src/providers/wms/qgswmsprovider.cpp:1884-1898 | fixed | zmin/zmax clamp [0,30];source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:210） |
| EN-20-F05 | P2 | src/providers/wms/qgswmsprovider.cpp:4044 | not-reproduced | featuresMap 指针归局部 QgsGml/解析器所有,qgsgml.cpp:418-428 析构 delete;featureStore 为拷贝；**最小复现尝试**：走读 GetFeatureInfo 解析路径——featuresMap 由局部 QgsGml/解析器对象持有并在析构中释放（src/core/qgsgml.cpp，`rg -nF "featuresMap" src/core/qgsgml.cpp@origin/master` 命中），provider 侧 featureStore 为 QMap 值语义拷贝，无裸指针逃逸；每 feature 的 WKB 为一次性局部缓冲 → 无可复现的泄漏/悬垂 |
| EN-20-F06 | P2 | src/providers/wms/qgswmsprovider.cpp:4702 | already-fixed | X-EN-06-F13 跳数上界基建,redirectHopsInRequest ×7 处使用；`rg -nF "redirectHopsInRequest" src/providers/wms/qgswmsprovider.cpp@origin/master → L109`；`git log -S"redirectHopsInRequest" origin/master -- src/providers/wms/qgswmsprovider.cpp → 21d05d5afe（基线内）` |
| EN-20-F07 | P2 | src/providers/wms/qgswmsprovider.h:760 | fixed | recordError/recordCacheHit/recordCacheMiss/statForUri 全部走 sDataMutex;调用点更新;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:215） |
| EN-20-F08 | P2 | src/providers/wms/qgsxyzconnection.cpp:75 | fixed | 去掉 static_cast<int> 截断,settings double 直载;source-contract 钉 `test_runtime_w2_r2` R4 组 |
| EN-20-F11 | P2 | src/providers/wms/qgswmsprovider.cpp:4731/5336 | ruled-adr-0224 | GetMap/GetTile/GetLegend/FeatureInfo 响应体无上限:(a) 每请求类固定字节帽 (b) 按 w×h×4×slack 推导帽。**裁决 (ADR 0224 #3)（对 #2845 后的现状收口）**——GetMap 取 (b)（w×h×4×2 推导，floor 256 MiB，abort）；FeatureInfo 取 (a)（新增 64 MiB receive 帽+abort，覆盖 redirect hop）；GetLegend 固定帽（a，既有）；GetTile receive 帽在共享 core 管理器（本 track 范围外，记后续）。用例 test_contract_rulings_w1_wms |
| X-EN-06-F13 | P2 | src/providers/wms/qgswmscapabilities.cpp:2673 | already-fixed | :2731-2752 kMaxHops=5 预算 + 自环拒绝 + 凭据不跨源转发("fresh URLs each time" 明文在注释)；`rg -nF "X-EN-06-F13" src/providers/wms/qgswmscapabilities.cpp@origin/master → L2721`；`git log -S"X-EN-06-F13" origin/master -- src/providers/wms/qgswmscapabilities.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F14 | P2 | src/providers/wms/qgswmsprovider.cpp:4720/5336 | fixed | tiled handler 三个裸 URL 日志点(:5303/:5364/:5369)补 redactLocatorForDisplay;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"（test_runtime_w2_r2.cpp:243） |
| EN-23-F01 | P2 | src/python/isolated/app_interface_bridge.cpp:195-210 | already-fixed | 混合 dtype 回退(:169-182)+逐带 elemSize(:210-213,#1917);misaligned 路径不可达；`rg -nF "elemSize" src/python/isolated/app_interface_bridge.cpp@origin/master → L170`；`git log -S"elemSize" origin/master -- src/python/isolated/app_interface_bridge.cpp → 7890ac3883（基线内）` |
| EN-23-F04 | P2 | src/python/isolated/python_ipc_server.cpp:263-287 | fixed | 无法解析的行→按 id 打捞/最旧 in-flight 兜底,typed -32700 立即失败;`test_python_plugin_manager` "EN-23-F04" |
| EN-23-F05 | P2 | src/python/isolated/python_worker_process.cpp:27-31 | fixed | stdout drain-and-discard + 计数器;`test_python_plugin_manager` "EN-23-F05"(2.4MB 噪声脚本) |
| EN-23-F06 | P2 | src/python/isolated/python_ipc_server.cpp:458-465 | already-fixed | worker 线程不再预读 hasClient,send marshalled 到 home 线程(:468-471 注释即 X-EN-05-F04 修复)；`rg -nF "hasClient" src/python/isolated/python_ipc_server.cpp@origin/master → L69`；`git log -S"hasClient" origin/master -- src/python/isolated/python_ipc_server.cpp → 9d87e65263（基线内）` |
| EN-23-F07 | P2 | src/python/isolated/python_worker_process.cpp:130-135 | ruled-adr-0224 | 同步 waitForStarted(500):(a) 保持同步契约 (b) async start API。**裁决 (ADR 0224 #4)：(a)**——同步契约保留（kStartWaitMs 命名边界），每次尝试记录类型化结果（lastStartOutcome：Started/SpawnFailed/Timeout）。用例 test_contract_rulings_w1_python |
| EN-23-F10 | P3 | src/python/qgis_python.cpp:499-506 | ruled-adr-0224 | SICNU_EMBED_PYTHON=OFF 为默认;启用时仍在宿主 Py_Initialize 与"GUI 不嵌入"硬契约的张力:(a) opt-in lane 属白名单 (b) 移除嵌入路径。**裁决 (ADR 0224 #5)：(a)**——opt-in 通道保留并列为显式白名单例外；新增符号门禁（默认构建宿主可执行文件 nm 检索 Py_Initialize 必须 0 命中，test_contract_rulings_w1_python::EN-23-F10_python_embed_symbol_gate） |
| EN-24-F04 | P2 | src/python/sdk/exprs/plugin.py:143-149 | ruled-adr-0224 | 参数 maximum 缺失:插件侧 clamp vs host 侧 AlgorithmDescriptor 契约。**裁决 (ADR 0224 #6)：host 侧契约优先**——描述符声明界（schema minimum/maximum）在插件执行边界先校验，越界以类型化错误拒绝；插件 clamp 保留为纵深。用例 test_contract_rulings_w1_python（EN-24-F04） |
| EN-24-F08 | P2 | src/python/scripts/worker_daemon.py:721-739 | fixed | ui.test_register_action 门控 SICNU_WORKER_TEST_UI=1(spawn 白名单转发 + 测试置位);`test_python_plugin_manager` ui 用例保持绿 |
| EN-39-F04 | P3 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | std::call_once 幂等注册(:51-61,X-EN-05-F13 注释声明进程级所有为其设计)；`rg -nF "call_once" src/python/isolated/python_plugin_host.cpp@origin/master → L59`；`git log -S"call_once" origin/master -- src/python/isolated/python_plugin_host.cpp → 7b61e3d92d（基线内）` |
| EN-39-F05 | P3 | src/python/sicnu_python_console.cpp:21-23 | wontfix-with-reason | SICNU_EMBED_PYTHON=OFF 下不可本机编译验证;死状态清理属装饰性,盲改 off-lane 风险>收益,留 embedded-python track |
| EN-39-F06 | P3 | src/python/sicnu_python_runner.cpp:7-24 | wontfix-with-reason | 同上(off-lane 不可验证;诊断保留改动留 embedded-python track) |
| EN-39-F07 | P3 | src/python/sdk/exprs/models.py:16 | fixed | __init__.py 导入 model() 并入 __all__;本机 `python3 -I` 导入断言 exit 0；回归用例 `test_w2_r6` "EN-39-F07: the exprs package re-exports model() in __all__"（test_w2_r6.cpp:744） |
| X-EN-05-F04 | P2 | src/python/isolated/python_ipc_server.cpp:458 | already-fixed | :468-471 注释引用本 id；`rg -nF "X-EN-05-F04" src/python/isolated/python_ipc_server.cpp@origin/master → L468`；`git log -S"X-EN-05-F04" origin/master -- src/python/isolated/python_ipc_server.cpp → de17211a81（基线内）` |
| X-EN-05-F05 | P2 | src/python/isolated/python_ipc_server.cpp:576 | already-fixed | :578-584 注释引用本 id,快照改走互斥；`rg -nF "X-EN-05-F05" src/python/isolated/python_ipc_server.cpp@origin/master → L578`；`git log -S"X-EN-05-F05" origin/master -- src/python/isolated/python_ipc_server.cpp → de17211a81（基线内）` |
| X-EN-05-F13 | P3 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | 同 EN-39-F04(call_once 幂等注册)；`rg -nF "X-EN-05-F13" src/python/isolated/python_plugin_host.cpp@origin/master → L53`；`git log -S"X-EN-05-F13" origin/master -- src/python/isolated/python_plugin_host.cpp → 7b61e3d92d（基线内）` |
| EN-16-P3-1 | P3 | src/geospatial/fabric/mirror.cpp:390-414 | not-reproduced | steal 路径 :428-447 已有 aside 后内容复验 + no-replace 还原;"移走新 lock"被恢复路径闭合；**最小复现尝试**：走读 steal 分支（origin/master mirror.cpp:426-447）：aside 名含 breaking 标识，移走后复验内容，失败按 no-replace 还原——"后来的 waiter 移走新 lock"被 :430 的 aside + 复验闭合；`rg -nF "\.breaking\." src/geospatial/fabric/mirror.cpp@origin/master → L430` |
| EN-16-P3-10 | P3 | src/geospatial/cog/cog_remote.cpp:190-195 | ruled-adr-0224 | NetworkError 分类需 GDAL 错误类别管线(现 validateCog 一律 OpenFailed+details)。**裁决 (ADR 0224 #7)：扩 taxonomy**——open 阶段失败按类型化重探测分类（64 KiB ranged GET，同预算同策略；不读 GDAL 错误文本——`/vsicurl/` 路径名会被误当传输证据）：传输类失败/HTTP 错误 → 徽章 honest 化为 unreachable；可达源上的结构失败保持 OpenFailed→fail。用例 test_contract_rulings_w1_geo（EN-16-P3-10 传输用例 + 可达源负例） |
| EN-16-P3-11 | P3 | src/geospatial/catalog/asset_query.cpp:343 | fixed | 比较器 bInstant.ok→aInstant.ok;`test_io_catalog_query` "EN-16-P3-11"(改前 unparseable 排最前) |
| EN-16-P3-12 | P3 | src/geospatial/catalog/asset_query.cpp:145-175 | fixed | 全字段 isString/isBool/isNumeric 守卫→GeoError;`test_io_catalog_query` "EN-16-P3-12" |
| EN-16-P3-13 | P3 | src/geospatial/convert/raster_convert.cpp:196-205 等 3 处 | fixed | reservedStagedPathFor 前移至 options 分配前;source-contract 钉(3 处顺序断言)；回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"（test_runtime_w2_r2.cpp:228） |
| EN-16-P3-14 | P3 | convert/raster_convert.cpp:307/335/343 | fixed | nodata join 改 %.17g formatDouble;单轴 resolution 改 typed 拒绝;-tr/-te 已有 %.17g(R29-T02)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:273） |
| EN-16-P3-15 | P3 | doctor/env_doctor.cpp:101-132 | fixed | 探针文件名加进程内 serial（`std::atomic` 计数，pid 不再唯一）；回归用例 `test_w2_r6` "EN-16-P3-15: concurrent environment probes never clean up each other's write probe"（test_w2_r6.cpp:626） |
| EN-16-P3-2 | P3 | fabric/chunk_plan.cpp:178 | fixed | 删除只写不读的 timeIndices(两处);孤儿清理；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:789） |
| EN-16-P3-3 | P3 | fabric/chunk_plan.h:74-82 | fixed | CubeChunkShape::toJson 序列化 perDimension;roundtrip 钉见回归用例；回归用例 `test_io_fabric_multidim_11` "EN-16-P3-3: CubeChunkShape::toJson carries perDimension overrides"（test_io_fabric_multidim_11.cpp:408） |
| EN-16-P3-4 | P3 | fabric/catalog_service.h:67-75 | fixed | aliasPredicate 改 atomic_store/load(shared_ptr),并发读不再撕裂；回归用例 `test_w2_r6` "EN-16-P3-4: aliasing a cancel predicate while workers poll it stays well-defined"（test_w2_r6.cpp:664） |
| EN-16-P3-5 | P3 | doctor/data_doctor_batch.cpp:28-33 | fixed | cancelled-before-examined 的 findings 初始化为空 array；回归用例 `test_w2_r6` "EN-16-P3-5: a cancelled-before-examined doctor item still carries a findings array"（test_w2_r6.cpp:610） |
| EN-16-P3-6 | P3 | doctor/data_doctor.cpp:202-207 | fixed | 空路径走 finalizeDoctorReport 统一尾巴(remediation 形状一致)；回归用例 `test_io_doctor` "EN-16-P3-6: an empty-path report carries the shared remediation tail"（test_io_doctor.cpp:321） |
| EN-16-P3-7 | P3 | doctor/data_doctor.cpp:392 | fixed | 内联 palette/QA 启发替换为 resamplingCategoryFor(meta)==Categorical；**审查修正(RV-2 P1)**：分类器是数据集级，改为逐波段询问（`bandMeta.bands.assign(1, band)`），混合栅格只标记类别波段；行为用例 test_w2_r6::"EN-16-P3-7"（3 波段、仅 Band 2 带 Classification 角色 → 恰 1 条 finding）（D-27） |
| EN-16-P3-8 | P3 | cog/cog_batch.cpp:124-127 | fixed | worker lambda 整体 catch(...)(onProgress/外层谓词抛出不再 terminate;线程创建侧已由 X-EN-05-F07 修)；回归用例 `test_w2_r6` "EN-16-P3-8: a throwing COG batch progress callback does not terminate the process"（test_w2_r6.cpp:593） |
| EN-16-P3-9 | P3 | cog/cog_batch.cpp:33-41 | wontfix-with-reason | "phase-boundary budget" 已是设计粒度(:39 注释);GDAL 结构校验中加取消缝会碎化校验器,风险>收益 |
| EN-17-F03 | P2 | io/finalize_manifest.cpp:58 | fixed | parseManifestDocument 捕 Json::Exception→(false,error);depth 上界已有(#2759)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:793） |
| EN-17-F04 | P2 | multidim/multidim_cube.cpp:66 | fixed | CF units 数字前缀 stod 捕 out_of_range→false(契约 instantsResolved=false)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:264） |
| EN-17-F05 | P2 | metadata/canonical_metadata.cpp:60 | fixed | parseDouble 增加 !isfinite 拒绝(nan/inf 不再进 toJson)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:267） |
| EN-17-F06 | P2 | multidim/multidim_view.cpp:309 | fixed | rows×cols 改除法守卫,2^32×2^32 包回 0 不再绕过 64M 预算；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:270） |
| EN-17-F07 | P2 | fabric/virtual_cube.cpp:475 | ruled-adr-0224 | authid 非空=valid 丢 authority-less WKT:(a) CrsInfo 保留+语义比较 (b) 维持 authid 身份。**裁决 (ADR 0224 #8)：(a)**——authority-less WKT 参与协商（语义键：有权威比 authid、无权威 WKT 以自身文本为身份），cube 保持 valid 且 CrsInfo 保留 WKT；labelled/unlabelled 混合集合类型化拒绝（等价无权威即猜测）。用例 test_contract_rulings_w1_geo（EN-17-F07） |
| EN-17-F08 | P2 | multidim/multidim_cube.cpp:242 | ruled-adr-0224 | descriptor toJson 原样 path 与 fromJson 往返依赖冲突:导出脱敏变体 vs 持久化保真。**裁决 (ADR 0224 #9)**——toJson 保持原样 path（往返保真，workspace/temporal-seam 契约不变）；新增显式脱敏导出变体 toExportJson()（仅 path 换 ResourceUri display 形态）。用例 test_contract_rulings_w1_geo（EN-17-F08） |
| EN-17-F09 | P2 | products/cn_product_metadata.cpp:1565 | fixed | 裸相对名先 fs::absolute(经 pathFromUtf8)再 sibling 探测；回归用例 `test_w2_r6` "EN-17-F09: a bare relative image name finds its co-located RPC sibling"（test_w2_r6.cpp:726） |
| EN-17-F10 | P3 | formats/format_profiles.cpp:520 | fixed | GetNoDataValue 成功旗标改 ==1 判定(-1 哨兵不再误报 NoData 能力)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:797） |
| EN-18-F02 | P2 | raster/raster_reader.cpp:595-604 | fixed | readWindowResampled 零 band → typed InvalidArgument(front() UB 消除)；门禁 3 补用例 test_w2_r6::"EN-18-F02: a zero-band source is refused typed, never dereferenced"——实测零波段 VRT 在 `RasterReader::open` 即被 GDAL 拒绝（typed OpenFailed），空默认波段展开到不了 front()；readWindowResampled 内的守卫保留为纵深防御（若某 provider 报 bandCount==0 则 typed InvalidArgument）；用例断言两种拒绝之一，永不 UB |
| EN-18-F03 | P2 | products/product_registry.cpp:748-755 | fixed | catch 加宽到 std::exception(截断 manifest 的库异常也产出可用报告)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:801） |
| EN-18-F04 | P2 | remote/range_cache.cpp:1484-1509 | ruled-adr-0224 | 旧句柄跨 generation 的 Read/Seek_END 语义:(a) 旧句柄 typed 失败 (b) 带警告续用旧 size。**裁决 (ADR 0224 #10)：(a)（锁定 size 危险面）**——latched size 属于被取代 generation 的句柄 Read/Seek_END 返回类型化失败（CPLError/GeoError(NetworkError)）；未锁 size 的句柄保留有界 adoption/restart（既有测试契约不变）。用例 test_contract_rulings_w1_geo（EN-18-F04） |
| EN-18-F05 | P2 | remote/remote_source_validator.cpp:93-96 | fixed | Content-Length/Range total 改 digit-only 守卫("-1" 包回 2^64-1 / "12junk" 前缀解析均拒)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:807） |
| EN-18-F06 | P2 | products/sensor_profile.cpp:140-155 | fixed | cwd 走 pathToUtf8(UTF-8 全程);exe 探测/SICNU_SOURCE_DIR 定义两半属平台与构建配置(后者目录被排除),记入残余；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:811） |
| EN-18-F07 | P2 | products/product_adapters.cpp:454-485 | already-fixed | X-EN-02-F07/X-IO-02-F09 修复在位(:458-462 注释即两 id:unparseable/non-finite/non-positive 使 scale 失效)；`rg -nF "unparseable" src/geospatial/products/product_adapters.cpp@origin/master → L460`；`git log -S"unparseable" origin/master -- src/geospatial/products/product_adapters.cpp → ae95f1e3b0（基线内）` |
| EN-18-F08 | P2 | src/geospatial/raster/raster_reader.cpp readWindowResampled | fixed | 2^28 元素(2 GiB double)预算闸,超限抛 typed InvalidArgument(分配前拒绝);test_w2_r6::EN-18-F08 用稀疏 VRT(17000×17000×3=867M 元素)验证拒绝+预算内对照通过；**审查修正(RV-2 P3)**：预算拒绝类型改为 ResourceExhausted（资源条件而非参数错误——同一请求在预算更大的宿主可成功）；用例同步（D-32） |
| EN-18-F09 | P2 | src/geospatial/remote/remote_source_validator.cpp:529-548 | wontfix-with-reason | status=0+空 body+无 entity 头 = 本 GDAL/curl 栈上 bare-304 的实际形态(Qt 对纯 304 上报 0),真实 RFC-7232 往返 test_io_remote_validator.cpp:115 固化("The revalidation must have gone out as a conditional request…answered 304");真死连接触发 GeoError→Offline 分支(:503-513);Unchanged 路径不修改 identity |
| EN-19-F01 | P2 | src/geospatial/stac/publish/stac_item_writer.cpp:420 | fixed | 空摘要(打不开 staged 资产)→ 条目 skipped("cannot hash the staged asset"),不再以空 sha256 发布;Windows 窄路径半已在 R 之前修复(assetTarget 经 portable::pathFromUtf8 :314);source pin test_w2_r6 contract |
| EN-19-F02 | P3 | src/geospatial/stac/stac_mapper.cpp:220-229 | already-fixed | parseText 已走 sicnu::jsonio::parseBounded(深度 128/64MB,内部 catch Json::Exception),深嵌套 JSON 变 typed GeoError(#2759)；`rg -nF "parseText" src/geospatial/stac/stac_mapper.cpp@origin/master → L220`；`git log -S"parseText" origin/master -- src/geospatial/stac/stac_mapper.cpp → ae95f1e3b0（基线内）` |
| EN-19-F03 | P2 | src/geospatial/util/atomic_fs.cpp recoverFromJournalFile | fixed | fullyRecovered 闸:target 删除或 backup 还原失败 → 保留 journal+backups 并返回 false(可重试),不再"删 journal 返回 true";atomic_fs.h 契约文档同步;test_adversarial_m3 B06-iteration2 断言由 true→false(物理不变量不变:backup/journal 幸存、权限恢复后重试完成回滚),test_w2_r6 source pin；**审查修正(RV-2 P2)**：publishStagedGroup 原丢弃 recoverDatasetGroup 的失败结果，随后的 stale .bak 清理会删掉重试所需的旧副本 → 存在未提交 journal（回滚未完成）时拒绝发布（typed IoError），journal+backups 保留给重试（D-32） |
| EN-19-F04 | P2 | src/geospatial/util/atomic_fs.cpp sidecarsFor | already-fixed | 现实现按 stem+peer 扩展名生成:X.shp→X.shp.xml、X.tif→X.tfw 均正确(#2768 索引对齐重做已含),真实 sidecar 进入组事务；`rg -nF "sidecarsFor" src/geospatial/util/atomic_fs.cpp@origin/master → L397`；`git log -S"sidecarsFor" origin/master -- src/geospatial/util/atomic_fs.cpp → ae95f1e3b0（基线内）` |
| EN-19-F05 | P2 | src/geospatial/util/atomic_fs.cpp publishStagedFile | fixed | POSIX 同设备 rename 前补 fsyncFile(stagedPath)(数据先于改名落盘);EXDEV 回退本已 fsync;Windows 走 MOVEFILE_WRITE_THROUGH;source pin test_w2_r6 |
| EN-38-F03 | P2 | src/geospatial/remote/vsi_object_identity.cpp:64-87 | fixed | Content-Length 仅接受纯数字、完整消费、无溢出:"−1"(stoull 回绕)与"12junk"(前缀消费)均 hasSize=false；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:846） |
| EN-38-F05 | P3 | src/geospatial/multidim/multidim_view.h:101-108 | fixed | 注释改为真实契约(其余前导维固定为 0,非报错;实现 multidim_view.cpp:531-540 一直如此);source pin 断言旧句已删；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:857） |
| X-DATA-01-F15 | P2 | src/geospatial/util/atomic_fs.cpp:561-577 | wontfix-with-reason | 损坏 journal 删除是 in-code 文档化的 fail-open 决策(撕裂写=崩溃发生在 publish 前、无物可回滚;残留窗口由 .bak sweep/resurrection 覆盖),由 adversarial crash 契约 test_adversarial_m3("Deeply nested JSON…" :705+)固化;改 fail-close 会如注释所警示砖化所有撕裂写恢复 |
| X-EN-02-F07 | P2 | src/geospatial/products/product_adapters.cpp:498-511 | fixed | cloudy_pixel_percentage 补 isfinite 闸(boa_quantification 路径已带同款闸,in-code 注释已引 X-EN-02-F07)；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:851） |
| X-EN-05-F03 | P2 | src/geospatial/remote/range_cache.cpp:1699-1728 | already-fixed | fetch owner 已有 catch(std::exception)+catch(...) → transportFailed → fetchInProgress 复位+notify_all(X-EN-05-F03 注释在位),等待者不再永久挂起；`rg -nF "X-EN-05-F03" src/geospatial/remote/range_cache.cpp@origin/master → L1713`；`git log -S"X-EN-05-F03" origin/master -- src/geospatial/remote/range_cache.cpp → 79cb150550（基线内）` |
| X-EN-05-F09 | P2 | src/geospatial/stac/stac_client.cpp:1155-1171 | already-fixed | emplace_back 已包 try/catch,线程创建失败降级串行(X-EN-05-F09 注释在位),不再 std::terminate；`rg -nF "X-EN-05-F09" src/geospatial/stac/stac_client.cpp@origin/master → L1158`；`git log -S"X-EN-05-F09" origin/master -- src/geospatial/stac/stac_client.cpp → 79cb150550（基线内）` |
| X-EN-06-F10 | P2 | src/geospatial/remote/range_cache.cpp:767-778 | already-fixed | 磁盘层 basis 已混入 credential:identityBasis(..., entry->credentialContext)(range_cache.cpp:777)且 range_cache_disk.cpp:323 拼 "cc="+credentialContext,双 principal 磁盘键隔离；`rg -nF "identityBasis" src/geospatial/remote/range_cache.cpp@origin/master → L767`；`git log -S"identityBasis" origin/master -- src/geospatial/remote/range_cache.cpp → 3faecd6624（基线内）` |
| X-IO-02-F01 | P2 | src/geospatial/remote/range_cache.cpp:1403-1427/1447-1471 | already-fixed | 两个 Read 重载 catch 内 CPLError(CE_Failure, CPLE_FileIO)+mError(X-IO-02-F01 注释在位),短读不再无声冒充 EOF；`rg -nF "X-IO-02-F01" src/geospatial/remote/range_cache.cpp@origin/master → L1405`；`git log -S"X-IO-02-F01" origin/master -- src/geospatial/remote/range_cache.cpp → 6e48e84dea（基线内）` |
| X-IO-02-F09 | P2 | src/geospatial/products/product_adapters.cpp:454-479 | already-fixed | 声明值不可解析/非有限/非正 → numericScale=0.0(下游=未声明),不再保留 10000 猜测值(in-code 注释已引 X-IO-02-F09)；`rg -nF "X-IO-02-F09" src/geospatial/products/product_adapters.cpp@origin/master → L462`；`git log -S"X-IO-02-F09" origin/master -- src/geospatial/products/product_adapters.cpp → 49f6b80257（基线内）` |
| EN-24-F07 | P2 | src/dataset/dataset_manifest.cpp strictNonNegativeInteger | fixed | 上限由 2^63 收紧到 2^53(JSON-safe 整数域:QJsonValue double 已在 >2^53 处舍入,9007199254740993 到手已是 …992,parse→commit 会固化被改数值);test_w2_r6::EN-24-F07(2^53+1 revision 被拒且诊断点名 revision) |
| EN-25-F02 | P2 | src/dataset/sample.cpp validateSample | fixed | Object 空 assetId、Polygon 空 wkt、Temporal 非法 timeUtc 拒绝;test_w2_r6::EN-25-F02 三拒绝+三正控 |
| EN-25-F03 | P2 | src/dataset/label_schema.cpp validate | fixed | 逐类补 code 非空 + validIdText(stable_id),与 fromJson 拒绝信息逐字一致(存→读闭环);test_w2_r6::EN-25-F03 精确断言两条拒绝文案+正控 |
| EN-25-F04 | P2 | src/dataset/leakage_audit.cpp exact_duplicate/hashKeyedCheck | fixed | 哈希键对检查逐对 consumePairBudget(crossSplitOnly 跳过不再免费),扫尾 return pairScanFailure(false);test_w2_r6::EN-25-F04:7000 同 scene 全 Train → dataset.leakage_pair_scan_cap 定时拒绝(原状 24.5M 次静默跳对),混合角色对照仍出 finding；**审查修正(RV-2 P1)**：首版把 crossSplitOnly 跳过的同侧对也计入预算 → 7000 同场景全 Train 的合法数据集被拒；现按 split 侧分区只枚举跨侧对（预算只计被检查的对，无 crossSplitOnly 仍全枚举受预算约束），用例重写：7000 同侧干净成功 / crossSplitOnly=false → leakage_pair_cap 拒 / 混合角色 100 findings / fold 2×10=100 findings（D-25） |
| EN-25-F05 | P2 | src/dataset/split.cpp SpatialBuffer | fixed | testRatio>0 且 floor→0 时 targetTest 提到 1(全不可定位样本仍走 #2729 Unassigned 路径);test_w2_r6::EN-25-F05(6 样本 0.15 → ≥1 Test) |
| EN-25-F06 | P2 | src/dataset/patch_generator.cpp Stratified | fixed | 精确期望发射量 Σ min(perClass, anchors) 预检,超 kDefaultMaxBatchPatches 拒(dataset.patch_budget_exceeded);test_w2_r6::EN-25-F06(100001 类×1 锚拒绝,2 类对照产出 2 patch) |
| EN-25-F07 | P2 | src/dataset/dataset_store_samples.cpp addSamples | fixed | Pair 载荷成员引用在 BEGIN IMMEDIATE 写锁内复查(批内引用放行),并发 removeSample 不再能在 promoter 检查与提交之间插入;test_w2_r6::EN-25-F07(悬空 pair 拒 dataset.sample_not_found;先成员后 pair 正控) |
| EN-25-F08 | P2 | src/dataset/dataset_quality.cpp labelQualityAudit | fixed | label.no_class 只由 sawClass 门控(空/短 classCodes 恰是本告警的场景),不再漏报成 Certified;test_w2_r6::EN-25-F08(空 classCodes 触发告警且推荐≠Certified;带类对照不告警) |
| EN-25-F09 | P2 | src/dataset/leakage_audit.cpp fromJson | fixed | audited_checks 逐名对照 kAllChecks(isKnownLeakageCheck),未知名拒绝 dataset.leakage_report_invalid;test_dataset_w2_r7::EN-25-F09(bogus 拒/诚实过) |
| EN-25-F10 | P2 | src/dataset/split.cpp fromJson | fixed | fold 域按方法条件化:fold 方法要求 0<=fold<foldCount(缺 key 的 -1 与 INT_MAX 均拒),非 fold 方法保持 -1 合法;test_dataset_w2_r7::EN-25-F10 四拒绝+域内正控；**审查修正(RV-2 P1)**：上界按族——k-fold 族 = foldCount，leave-one-{region,scene,year}-out 族 = assignment 数（原版把 6 场景的 fold 0..5 当越界拒绝，引擎自身输出读不回）；新增 test_dataset_w2_r7::"EN-25-F10: leave-one-out manifests number folds past foldCount"（D-24） |
| EN-25-F11 | P3 | src/dataset/split.cpp:1227 | fixed | 删除 QMap::keys() 后冗余 std::sort(死代码,R1/096-02 残留);source pin test_analysis_w2_r7 contract |
| EN-39-F03 | P2 | src/dataset/dataset_version.cpp:108 | already-fixed | SourceAssetRef/DatasetEntry 均为 defaulted ==(含 role),现 diff 对 role-only 变更返回 sourceAssetsChanged=true;探针 test_dataset_w2_r7::EN-39-F03 在当前 master 通过,清单所述缺陷不复现；`rg -nF "sourceAssetsChanged" src/dataset/dataset_version.cpp@origin/master → L45`；`git log -S"sourceAssetsChanged" origin/master -- src/dataset/dataset_version.cpp → e997b6bb3e（基线内）` |
| EN-39-F08 | P3 | src/dataset/dataset_store_splits.cpp leakageReportsForSplit | fixed | 损坏行计数 + qWarning dataset.leakage_report_corrupt_skipped(镜像 splitManifestsForVersion 的 corruptRows 高声子集契约);test_dataset_w2_r7::EN-39-F08(多连接 sqlite UPDATE 撕裂行 + qInstallMessageHandler 捕获警告) |
| X-DATA-01-F04 | P2 | src/dataset/dataset_store.cpp deleteDataset | already-fixed | 非 draft 检查已移入 BEGIN IMMEDIATE 写事务内(in-code 注释已引 X-DATA-01-F04,:561-570;本轮补 test_dataset_w2_r7 邻域回归覆盖)；`rg -nF "X-DATA-01-F04" src/dataset/dataset_store.cpp@origin/master → L559`；`git log -S"X-DATA-01-F04" origin/master -- src/dataset/dataset_store.cpp → 17f816c091（基线内）` |
| X-DATA-01-F16 | P2 | src/dataset/split.cpp fromJson | fixed | 重复 sample_id 域检查原已存在(本轮用例固化);fold 域完成(见 EN-25-F10)即本条引用区域的剩余缺口；回归用例 `test_dataset_w2_r7` "EN-25-F10: fold-method manifests keep their fold domain"（test_dataset_w2_r7.cpp:159） |
| EN-30-F03 | P2 | src/analysis/segmentation/rs_object_classify.cpp | fixed | 公共 classify 增 X.type()==CV_32F 闸(拒绝消息带 type);test_analysis_w2_r7::EN-30-F03(CV_64F/CV_32S 均拒) |
| EN-30-F04 | P2 | src/analysis/segmentation/rs_class_raster.cpp:468-495 | fixed | GDALPolygonize 前 CPLErrorReset,close 后 CPLGetLastErrorType()==CE_Failure → typed"vector flush failed on close(磁盘满/配额?)";source pin；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:436） |
| EN-30-F05 | P2 | rs_classification_pipeline.{h,cpp} + qgsclassificationmainwindow.cpp | fixed | SidecarData.readStatus(Loaded/Missing/Corrupt)+ 消费端改为按 resolved(main→.last-good)状态决策:Corrupt 拒绝、Missing 且无 backend 拒绝、Missing 有 backend 降级告警、主文件缺失但 .last-good 活着 → 正常加载(修复以 QFile::exists(主 sidecar) 预判导致的无缩放预测);source pin 双文件；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:442）+ 行为断言 `test_classification_pipeline`「只删主文件 → 正常加载并产出」（Phase 5 D-21b） |
| EN-30-F06 | P2 | src/analysis/classification/rs_class_order.cpp fromJsonArray | fixed | **审查修正(RV-1 P2 / RV-3)**：`static_cast<int>(1e300)` 在 int↔double 相等检查之前即 UB（浮点→int 越界转换不像整数窄化那样是模运算）→ 先在 double 域做 int 范围检查再转换（非有限同时被拒）；行为用例 test_analysis_w2_r7::"EN-30-F06: class ids beyond the int range are refused before the conversion"（1e300/3e9/2^31/-2^31-1/2.5 拒，2147483647 命中）（D-30） |
| EN-30-F07 | P2 | src/analysis/classification/rs_classifier_mlp.cpp | already-fixed | writeSoftmaxRow 逐元素 isfinite + 全非有限行退化为均匀先验;load 时全 NaN 模型 sanity probe 直接弃模型(:134-156);predict 非 finite 列 0 防护(#2738)；`rg -nF "writeSoftmaxRow" src/analysis/classification/rs_classifier_mlp.cpp@origin/master → L19`；`git log -S"writeSoftmaxRow" origin/master -- src/analysis/classification/rs_classifier_mlp.cpp → c5de1cfba8（基线内）` |
| EN-30-F08 | P2 | rs_cross_validation.cpp + rs_spatial_cross_validation.cpp | fixed | 聚类折叠计分:pVal==0(未分类,Hungarian 目标集按构造排除 class 0)不记入正确票——修前 class-0 数据可把未分类票记对;test_analysis_w2_r7::EN-30-F08/F09(修后两折 0.5/0.5,修前 1.0) |
| EN-30-F09 | P2 | src/analysis/classification/rs_spatial_cross_validation.cpp evaluate | fixed | evaluate 为 needsLabelRemap 后端在 train 侧做 Hungarian 探测建 remap(镜像 rs_cross_validation 纪律),无 remap → 全部按未分类;同上用例；回归用例 `test_analysis_w2_r7` "EN-30-F10: randomFolds refuses fewer samples than folds"（test_analysis_w2_r7.cpp:167） |
| EN-30-F10 | P2 | src/analysis/classification/rs_spatial_cross_validation.cpp randomFolds | fixed | y.rows<k 直接返回空(必然空 test 折,拒绝退化配置);类样本<k 告警(合法但降级,未分层 CV 语义);test_analysis_w2_r7::EN-30-F10 |
| EN-30-F11 | P2 | src/analysis/classification/rs_post_process.cpp declaredNodataLabel | fixed | 声明 NoData 须为精确整数(floor==v),1.5 不再截断为 1 排除合法类 1;test_analysis_w2_r7::EN-30-F11(类 1 波段存活) |
| EN-30-F12 | P2 | rs_post_process.cpp loadClassMetaData | fixed | .class.json classes 条目 id 非数值({}、{"id":"water"}、{"id":null})跳过,不再塌缩成幻影 class 0;test_analysis_w2_r7::EN-30-F12 |
| EN-30-F14 | P2 | rs_post_process.cpp saveLabelRaster/polygonize | fixed | 暂存路径进程唯一(CPLGetPID 后缀),并发写同一目标不再共写同一 .tmp~ 后由 rename 发布半写文件;source pin；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:456） |
| EN-30-F17 | P2 | src/analysis/segmentation/rs_roi_labeler.cpp | fixed | segMap 网格必须等于参考栅格网格(refW/refH 对照,否则 typed fail);source pin(运行时夹具重)；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:460） |
| EN-30-F18 | P2 | rs_roi_labeler.cpp | fixed | 训练多边形覆盖预算 1e8 像素(georeferenced 包围盒估算,先于 rasterize 的 QSet 物化),超限 typed fail;source pin；**审查修正(RV-2 P2/P3)**：估计改为 min(包围盒, 面积+周长 像素单位)——细长对角多边形不再被包围盒过度拒绝；非有限估计拒绝（`qulonglong(inf)` UB 消除）；新增行为用例 test_analysis_w2_r7::"EN-30-F18"（20000 m×20000 m @1 m → typed fail "budget"；同场景 8×16 多边形正常标注）（D-32） |
| EN-30-F19 | P2 | rs_training_data_extraction.cpp | fixed | class 值按字段声明类型读取(OFTInteger 直读;OFTReal 须精确整数;OFTString 须整串解析),非精确正整数值跳过并计数告警;几何重投影失败半失效已 fail-closed(#1461,transformFailed 告警在位);source pin；**审查修正(RV-2/RV-3 P1)**：补 OFTInteger64 分支（普通 SQL INTEGER 列读回即 Integer64，原分支遗漏 → 全部跳过）；行为用例 test_analysis_w2_r7::"EN-30-F19: class values are read per their declared field type"（D-26） |
| EN-30-F20 | P2 | rs_pixel_rasterizer.cpp | fixed | bbox 四角 finite 且 \\\|v\\\|<=1e9 预检后才 int cast(近奇异/大坐标不再 wrap 成可 clamp 的伪窗口,远处几何按"零覆盖成功"返回);source pin；**审查修正(RV-2 P3)**：有限角在 double 域夹取到 [-1, W]/[-1, H]（与栅格有重叠的巨大多边形不再被当"零覆盖"丢弃），仅非有限角按零覆盖返回；source pin（D-32）；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:485） |
| EN-30-F21 | P2 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | 长度闸先行并删除 assert(Debug 构建不再对既定拒绝输入崩溃);test_gcp_transformer 11/11 + test_image_warper_errors 2/2 全绿 |
| EN-30-F22 | P2 | rs_post_process.cpp majorityFilter | fixed | kernelOdd 上限 1024(GUI spinbox 3..7 之外的公共 API 调用方不再能 O(H·W·k²) 挂死);test_analysis_w2_r7::EN-30-F22 |
| EN-30-F23 | P3 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | GCP 列表与 id 串改 std::vector<GDAL_GCP>/vector<QByteArray> RAII 所有,消除逐项 new char[20]/delete[](GDALCreate* 抛异常路径不再泄漏);source pin test_analysis_w2_r8 |
| EN-31-F04 | P2 | rs_simple_segmenter.cpp:379 | already-fixed | 三层防护在位:kernelSize<3 直接跳过平滑;quantize 的 X-EN-02-F02 范围闸(±FLT_MAX 差溢出为 inf → scale 0 → 中位 bin);:62-66 非 finite 掩零；`rg -nF "quantize" src/analysis/segmentation/rs_simple_segmenter.cpp@origin/master → L31`；`git log -S"quantize" origin/master -- src/analysis/segmentation/rs_simple_segmenter.cpp → 9e9f3e502e（基线内）` |
| EN-40-F01 | P2 | rs_segment_map.cpp float fallback | fixed | 上界改为严格小于 2^32 的最大 float 4294967040.0f(旧 static_cast<float>(UINT32_MAX)-1.0f 因舍入回到 2^32,恰好 2^32 的值漏进 UB cast);test_analysis_w2_r8::EN-40-F01(2^32 与 -3.0 → label 0,1/2 保留) |
| EN-40-F04 | P2 | rs_probability_calibration.cpp fromJson | fixed | platt a/b 与 isotonic x/y 逐元素 isDouble 闸(字符串/布尔/null 不再 toDouble→0.0 把全部概率压平成 0.5),非数值元素拒绝整模型;test_analysis_w2_r8::EN-40-F04 |
| EN-40-F05 | P2 | rs_pixel_window.cpp | fixed | 逆变换角点 finite 且 \\\|v\\\|<=1e9 预检后才 int cast(极小像素/极大画布不再 wrap 成可 clamp 伪窗口),拒绝时 valid=false;test_analysis_w2_r8::EN-40-F05；**审查修正(RV-2 P3)**：语义由"拒绝"细化为"double 域夹取"——覆盖整幅的极大范围得到 (0,0,W,H) 有效窗口，远离栅格的有限范围夹取后为空窗口，非有限角 valid=false；用例 test_analysis_w2_r8::EN-40-F05 同步（D-32） |
| X-EN-02-F02 | P2 | rs_simple_segmenter.cpp:364-379 | already-fixed | in-code 注释已引 X-EN-02-F02 的范围闸(非退化/有限 range 才计算 scale,否则全部中位 bin)；`rg -nF "X-EN-02-F02" src/analysis/segmentation/rs_simple_segmenter.cpp@origin/master → L364`；`git log -S"X-EN-02-F02" origin/master -- src/analysis/segmentation/rs_simple_segmenter.cpp → 49f6b80257（基线内）` |
| X-EN-04-F17 | P2 | rs_classification_project.cpp:52-60 | already-fixed | QSaveFile 原子保存(in-code 注释已引 X-EN-04-F17;short write cancelWriting)；`rg -nF "X-EN-04-F17" src/analysis/classification/rs_classification_project.cpp@origin/master → L55`；`git log -S"X-EN-04-F17" origin/master -- src/analysis/classification/rs_classification_project.cpp → 17f816c091（基线内）` |
| X-EN-04-F24 | P3 | rs_feature_scaler.cpp:103-107 | already-fixed | QSaveFile 原子保存(in-code 注释已引 X-EN-04-F24)；`rg -nF "X-EN-04-F24" src/analysis/classification/rs_feature_scaler.cpp@origin/master → L104`；`git log -S"X-EN-04-F24" origin/master -- src/analysis/classification/rs_feature_scaler.cpp → 17f816c091（基线内）` |
| X-IO-02-F11 | P2 | rs_classification_pipeline.cpp:637 | already-fixed | 监督 KMeans remap 异常 catch 已改为拒跑(in-code 注释已引 X-IO-02-F11:"refusing to publish raw cluster IDs");无监督原始簇 ID 合法路径不受影响；`rg -nF "X-IO-02-F11" src/analysis/classification/rs_classification_pipeline.cpp@origin/master → L639`；`git log -S"X-IO-02-F11" origin/master -- src/analysis/classification/rs_classification_pipeline.cpp → 6e48e84dea（基线内）` |
| EN-26-F04 | P2 | experiment/evidence.cpp:151-154 | already-fixed | hasEnvironment 以 toJson 的 fields/env_variables 内容判定(in-code 注释明确默认构造 RunEnvironment 场景)；`rg -nF "hasEnvironment" src/experiment/evidence.cpp@origin/master → L155`；`git log -S"hasEnvironment" origin/master -- src/experiment/evidence.cpp → 5eb403b3e7（基线内）` |
| EN-26-F05 | P2 | experiment/benchmark_compare.cpp | fixed | dataset/split pin 之后补 definitionDigest 相等闸(不同定义摘要 → incomparable + 原因);test_experiment_w2_r8::EN-26-F05 |
| EN-26-F06 | P2 | experiment/comparison_ext.cpp:330-340 | fixed | 支持度闸激活(threshold>0)时,-1(缺失族/类/类型无效)同样 insufficientSupport——有 f1 无 support 是"证据不足"而非"支持度达标";source pin；回归用例 `test_experiment_w2_r8` "EN-26-F06: absent support cannot pass an active support gate"（test_experiment_w2_r8.cpp:247） |
| EN-26-F07 | P2 | experiment/debugger/timeline_model.cpp:103 | fixed | matched_divergent 先于 matched_incomparable 判定(keep-FIRST:报告首要分歧决定条目种类,不可比较证据保留在 additional findings);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:200） |
| EN-26-F08 | P2 | experiment/bridge/lab_report_writers.cpp | fixed | 三件套重写改两阶段:全部 payload 先暂存 .tmp~ 并完整验证(write/flush/close),再逐一 rename(此前 .json 截断后 .md 失败会撕裂旧报告);test_lab_report 全套回归绿 + source pin；**审查修正(RV-3 P2 / RV-2 P2)**：第二阶段原 `QFile::remove` 后 rename（失败则报告消失）→ `atomic_fs::renameReplaceQuiet` 原地替换；暂存名改 `atomic_fs::reservedStagedPathFor`（pid+计数+熵，进程唯一）；恢复 `QIODevice::Text`（Windows 换行与单阶段写法一致）；r8 pin 同步更新（D-30） |
| EN-26-F09 | P2 | experiment/debugger/evidence_source.cpp:161 | fixed | uintValue >2^53 以精确十进制字符串保留(paramsHash 保持确定性且变为单射,不同参数不再塌缩为 identical);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:221） |
| EN-26-F10 | P2 | experiment/experiment_matrix.cpp:503-516 | already-fixed | Welford 在线累积(in-code 注释已引 EN-26-F10:两 1e308 不再产生 inf mean/NaN stddev/Pareto 逆转)；`rg -nF "EN-26-F10" src/experiment/experiment_matrix.cpp@origin/master → L505`；`git log -S"EN-26-F10" origin/master -- src/experiment/experiment_matrix.cpp → f6738d6ce3（基线内）` |
| EN-26-F11 | P2 | experiment/evaluation.cpp StableSum:847-870 | wontfix-with-reason | 饱和策略为文档化决策(注释引 R2 review P2:MSVC long double==double,t 溢出后继续 Neumaier 会以 -inf 污染补偿并产出 NaN;对真实越过 DBL_MAX 的求和,带符号 inf 即最近可表示值)。补偿"异号加权和回退"需任意精度,超 P2 范围 |
| EN-26-F12 | P2 | experiment/capsule/capsule_io.cpp loadCapsule | fixed | readAll() 前置 256 MiB 上限(超限 typed capsule.too_large),数据集尺寸的 .capsule 不再整读进内存;test_experiment_w2_r8::EN-26-F12(稀疏 257MB 文件即时构造) |
| EN-26-F13 | P2 | experiment/bridge/workflow_experiment_adapter.cpp enable | fixed | ensureExperiment 失败 → reset bridge + close store + 清空路径绑定(调用方换库路径重试不再被"already bound"卡死);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:225） |
| EN-26-F14 | P2 | experiment/benchmark_runner.cpp fromJson | fixed | seed<0 拒绝(experiment.benchmark_result_invalid),不再 -1 → 2^64-1;test_experiment_w2_r8::EN-26-F14；**审查修正(RV-2 P1)**：toJson 新增无损 `seed_hex`，fromJson 有 seed_hex 时以它为准（严格十六进制），裸负数（无 hex）仍拒 → ≥2^63 的 seed 可回程；用例补 0xFFFFFFFFFFFFFFFF 回程 / 去 hex 后拒 / "zz" 拒。契约注记：此前写出的 ≥2^63 无 seed_hex 的旧结果文件现被拒（与 gist 的 -1 场景在磁盘上不可区分）（D-28） |
| EN-26-F15 | P3 | experiment/benchmark_compare.cpp:114-118 | fixed | qFuzzyIsNull → delta.a == 0.0(头文件 a!=0 契约的精确语义;极小非零基线的相对差不再被标记 undefined);test_experiment_w2_r8::EN-26-F15 |
| EN-27-F03 | P2 | reproduction_bundle.cpp compareBundleWithRun | fixed | 指标比较前先比对身份 pin(algorithm id/version、dataset version/fingerprint、split id/fingerprint、config_hash=redacted 参数哈希),不同输入相同数值 → 命名警告而非 ok;source pin；回归用例 `test_experiment_evaluation` "portable bundle export refuses typed instead of stamping mode=portable"（test_experiment_evaluation.cpp:846） |
| EN-27-F04 | P2 | reproduction_bundle.cpp validateBundle | fixed | algorithmChecked 参与 Exact 判定(未接线 algorithm_available 钩子与 artifact 钩子同条款:unwired hooks never fabricate Exact);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:233） |
| EN-27-F05 | P2 | reproduction_bundle.cpp portable export | fixed | run artifact 缺失/符号链接/非常规文件逐项命名告警,哈希失败告警带角色与路径(静默省略主产物不再伪装完整);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:237） |
| EN-27-F06 | P2 | reproduction_bundle.cpp portable copy | fixed | copy 后对**副本**重哈希(copiedDigest),checksums/元数据绑定实际复制的字节;哈希失败删副本;源在导出窗口内被改 → 命名警告;size_bytes/copiedBytes 取副本实测值；**审查修正(RV-3 P2)**：元数据 `sha256` 原仍写拷贝前的源哈希 → `copiedDigestByRelPath.value(relPath, digest)` 钉住副本摘要；r9 pin 同步（D-30）；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:61） |
| EN-27-F07 | P2 | reproduction_bundle_import.cpp:453 | fixed | twin 查找上限 10 → 1000(仅取 id 的索引扫描;>10 同指纹运行时第 11 个之后的 twin 不再漏判)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:70） |
| EN-27-F08 | P2 | reproduction_bundle_import.cpp twin 比较 | fixed | 移除"无 result_fingerprint → twins.first() 幂等吞掉"分支:空指纹 bundle 只走指标比对面,证明相等才 already-present,否则安装为新 run(先警告说明降级)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:74） |
| EN-27-F09 | P2 | experiment/repeat_execution.cpp:155-168 | already-fixed | 损坏/消失 twin 已区分并如实命名(#1333 item 11 注释在位),扫描上限触发时显式警告"further identity twins may exist beyond the scanned page";两类都不能背书 verdict；`rg -nF "twinScanCapped" src/experiment/repeat_execution.cpp@origin/master → L96`；`git log -S"twinScanCapped" origin/master -- src/experiment/repeat_execution.cpp → a2684e0104（基线内）` |
| EN-27-F10 | P2 | experiment/run_bridge.cpp handleExecutionEvent | fixed | m_experimentId 目标闸移入 QMutexLocker 之后(与 setTargetExperiment/ensureExperiment 同锁;旧顺序在并发解绑时可凭过期目标过闸)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:79） |
| EN-27-F11 | P2 | run_bridge.cpp RunPins::fromJson legacy seed | fixed | 遗留数值 seed 须精确非负整数(floor==raw;"seed":1.5 不再截断为 1);test_experiment_w2_r9::EN-27-F11(1.5/-2 拒,7/seed_hex 正控) |
| EN-27-F12 | P2 | replay_readiness.cpp addArtifactChecks | fixed | 未接线 artifactAvailable 钩子 → 存在性探降级为 Unknown(绝不 plain Ok;截断的产物无法凭存在性排除),BestEffort 天花板由既有 unknown 聚合保证；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:88） |
| EN-27-F13 | P2 | run_recorder.cpp start | fixed | Running 写入失败 → Created 行按 markFailed 证据形状写 Failed墓碑(metrics.error: experiment.run_start_unpersisted + 原始消息),不遗留幽灵半记录;原始存储错误仍驱动返回值；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:92） |
| EN-27-F15 | P3 | experiment_store.cpp promotion INSERT | fixed | 仅 SQLITE_CONSTRAINT(且非 CONSTRAINT_TRIGGER)报 promotion_conflict;IOERR/FULL/CORRUPT → experiment.store_write_failed + sqlite 消息(不再把磁盘满伪装成"内容冲突")；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:96） |
| EN-39-F02 | P2 | debugger/snapshot_builder.cpp:92-105 | already-fixed | 证据缺失(Absent)降级为快照可建+警告;其余失败(含损坏 checkpoint 的 kCodeMalformedEvidence)按 fail-closed 硬错误拒快照并携带完整 typed diagnostics——证据损失绝不静默；`rg -nF "kCodeEvidenceAbsent" src/experiment/debugger/snapshot_builder.cpp@origin/master → L62`；`git log -S"kCodeEvidenceAbsent" origin/master -- src/experiment/debugger/snapshot_builder.cpp → 38f2d4036b（基线内）` |
| EN-39-F09 | P3 | capsule/capsule_diff.h 头注释 | fixed | 头文件身份段清单删去 software.revision、reported 段补 software,并注明与实现一致的 EN-39-F09 决策(平台事实=机器上下文非身份);test_experiment_w2_r9 source pin |
| X-DATA-01-F05 | P2 | bridge/lab_report_writers.cpp:655-703 | fixed | R8 的 EN-26-F08 两阶段暂存+rename 即本条引用区域(全 sibling 先落盘验证后统一发布);test_lab_report 回归绿 |
| X-DATA-01-F10 | P2 | reproduction_bundle_import.cpp:1088-1096 | already-fixed | renameReplaceQuiet 原子替换(in-code 注释已引 X-DATA-01-F10;remove-before-rename 已移除)；`rg -nF "X-DATA-01-F10" src/experiment/reproduction_bundle_import.cpp@origin/master → L1089`；`git log -S"X-DATA-01-F10" origin/master -- src/experiment/reproduction_bundle_import.cpp → 17f816c091（基线内）` |
| X-DATA-01-F13 | P2 | experiment_store.cpp:165-185 | already-fixed | schema probe fail-closed(in-code 注释已引 X-DATA-01-F13;区分 fresh DB 与 probe 失败)；`rg -nF "X-DATA-01-F13" src/experiment/experiment_store.cpp@origin/master → L165`；`git log -S"X-DATA-01-F13" origin/master -- src/experiment/experiment_store.cpp → adbd220218（基线内）` |
| X-DATA-01-F02 | P2 | study/bridge/study_execution_plane.cpp:153-166 | already-fixed | reservedStagedPathFor + renameReplaceQuiet(rename(2)/ReplaceFileW;旧目标在任何失败下幸存;in-code 注释描述了被替换的 remove-before-rename 危险)；`rg -nF "reservedStagedPathFor" src/study/bridge/study_execution_plane.cpp@origin/master → L151`；`git log -S"reservedStagedPathFor" origin/master -- src/study/bridge/study_execution_plane.cpp → aaead3ad28（基线内）` |
| X-EN-02-F04 | P2 | study/study_spatial.cpp:69-75 | already-fixed | 双域比较(in-code 注释已引 X-EN-02-F04;floor 保证整性后直接 double 比较,无窄化)；`rg -nF "X-EN-02-F04" src/study/study_spatial.cpp@origin/master → L71`；`git log -S"X-EN-02-F04" origin/master -- src/study/study_spatial.cpp → 49f6b80257（基线内）` |
| AG3-02-F02 | P2 | agent_ops/task_center_executor.cpp:253-264 | not-reproduced | 回退仅在上一轮询已观察到该 job 为 Succeeded 后触发;Clear Completed 只清除已完成行,job 引擎快照(Succeeded)与真值一致——回退答案与事实对齐,未发现错误路径；**最小复现尝试**：按 gist 场景推演——job 引擎先观察到 Succeeded → 用户 Clear Completed（仅清已完成行）→ 回退轮询得到 Succeeded 快照；回退答案与 job 真值一致，未发现把失败/运行中误判为成功的路径；无代码改动 |
| AG3-02-F10 | P2 | agent_ops/repair_approval.cpp:139-160 | already-fixed | OS 熵(getentropy/rand_s;in-code 注释已引 MinGW random_device 确定性 PRNG 问题)；`rg -nF "getentropy" src/agent_ops/repair_approval.cpp@origin/master → L145`；`git log -S"getentropy" origin/master -- src/agent_ops/repair_approval.cpp → 4251cf9ca7（基线内）` |
| AG3-01-F05 | P2 | agent/harness/tool_shortlist.cpp:60-75 | already-fixed | 非 string tags 丢弃(in-code 注释:"an empty tag matches every tool downstream")；`rg -nF "matches every tool downstream" src/agent/harness/tool_shortlist.cpp@origin/master → L69`；`git log -S"matches every tool downstream" origin/master -- src/agent/harness/tool_shortlist.cpp → 4251cf9ca7（基线内）` |
| AG3-01-F06 | P2 | agent/harness/context_checkpoint.cpp:462-476 | already-fixed | 嵌套字段类型闸(object path/string revision → stale-by-construction;in-code 注释在位)；`rg -nF "stale-by-construction" src/agent/harness/context_checkpoint.cpp@origin/master → L462`；`git log -S"stale-by-construction" origin/master -- src/agent/harness/context_checkpoint.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F03 | P2 | agent/spatial_tools/sample_tools.cpp:374-380 | already-fixed | fields[] 逐项 isString 闸 → typed INVALID_PARAMETER(in-code 注释在位)；`rg -nF "INVALID_PARAMETER" src/agent/spatial_tools/sample_tools.cpp@origin/master → L29`；`git log -S"INVALID_PARAMETER" origin/master -- src/agent/spatial_tools/sample_tools.cpp → 11262c966e（基线内）` |
| AG3-02-F07 | P2 | agent/widgets/download_center_widget.cpp:105-135 | already-fixed | 16 MiB 上限+entries 上限+QSaveFile 原子写(in-code 注释:"a corrupted/replaced/redirected file must not be slurped unbounded")；`rg -nF "QSaveFile" src/agent/widgets/download_center_widget.cpp@origin/master → L21`；`git log -S"QSaveFile" origin/master -- src/agent/widgets/download_center_widget.cpp → e01c8e1a5b（基线内）` |
| AG3-02-F08 | P2 | agent/widgets/output_preview_widget.cpp:169-180 | already-fixed | 析构 drain 全部 QFutureWatcher(防退出时 libgdal 崩溃;in-code 注释引 exit-139 实例)；`rg -nF "QFutureWatcher" src/agent/widgets/output_preview_widget.cpp@origin/master → L13`；`git log -S"QFutureWatcher" origin/master -- src/agent/widgets/output_preview_widget.cpp → 85f7d369ee（基线内）` |
| AG3-02-F09 | P2 | agent/widgets/output_preview_widget.cpp:93-107 | already-fixed | 拉伸范围以 ±infinity 中性种子+有限值扫描(首像素 NaN/Inf 不再毒化;in-code 注释在位)；`rg -nF "infinity" src/agent/widgets/output_preview_widget.cpp@origin/master → L98`；`git log -S"infinity" origin/master -- src/agent/widgets/output_preview_widget.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F12 | P2 | src/agent/tool_catalog/agent_tool_catalog.cpp searchTools | fixed | modalities 由 all-of 改为 ANY-of（anyMatched/break；meta_protocol_tools 自述即 "ANY-of alternative to modality"）；test_agent_tool_catalog::"modality facets are ANY-of"（optical+未知模态命中，仅未知模态不命中——facet 仍过滤） |
| X-EN-04-F01 | P2 | src/agent/harness/curriculum_catalog.cpp:133-134,205,215,231 | already-fixed | 路径全程 sicnu::portable::envUtf8/pathFromUtf8/pathToUtf8，无窄 getenv / fs::path(char*)；`rg -nF "envUtf8" src/agent/harness/curriculum_catalog.cpp@origin/master → L133`；`git log -S"envUtf8" origin/master -- src/agent/harness/curriculum_catalog.cpp → c6a32ec1bc（基线内）` |
| X-EN-04-F08 | P2 | src/agent/spatial_tools/notifications_tool.cpp:33-36 | already-fixed | `sicnu::portable::envUtf8("SICNU_MCP_WORKSPACE")`（in-code 注释 "UTF-8 end to end (X-EN-04-F08)"）；`rg -nF "X-EN-04-F08" src/agent/spatial_tools/notifications_tool.cpp@origin/master → L33`；`git log -S"X-EN-04-F08" origin/master -- src/agent/spatial_tools/notifications_tool.cpp → 17f816c091（基线内）` |
| X-EN-04-F16 | P2 | src/agent/spatial_tools/governance_tools.cpp:1468-1471 | already-fixed | `atomic_fs::renameReplaceQuiet(tempZip, …)` 原子替换（in-code 注释引 X-EN-04-F16）；`rg -nF "X-EN-04-F16" src/agent/spatial_tools/governance_tools.cpp@origin/master → L1468`；`git log -S"X-EN-04-F16" origin/master -- src/agent/spatial_tools/governance_tools.cpp → 17f816c091（基线内）` |
| X-EN-04-F26 | P3 | src/agent/tool_catalog/workspace_containment.h:225-262 | already-fixed | open-then-verify：先 open 取 fd，再 fstat + `/proc/self/fd/N` canonicalFilePath 对**已打开句柄**做包含性判定；符号链接在 open 与校验之间被换也无法让句柄指向外部文件；`rg -nF "canonicalFilePath" src/agent/tool_catalog/workspace_containment.h@origin/master → L61`；`git log -S"canonicalFilePath" origin/master -- src/agent/tool_catalog/workspace_containment.h → f9a7a6716e（基线内）` |
| UI3-02-F05 | P2 | src/app/shell/workflow_session_controller.cpp:963-972 | already-fixed | commitTaskOutput 失败 → `stepStatusChanged(targetStepId,"failed")` + 面板 setFailed + return，失败发布不再记为成功；`rg -nF "commitTaskOutput" src/app/shell/workflow_session_controller.cpp@origin/master → L809`；`git log -S"commitTaskOutput" origin/master -- src/app/shell/workflow_session_controller.cpp → 4ca23a8eb8（基线内）` |
| UI3-02-F06 | P2 | src/app/qgsclipboard.cpp:518-535 | ruled-adr-0224 | 两种读法：(a) 现契约 #2316/UI-02-F01——降级为未变换几何并继续；(b) 跳过该要素并告警。**裁决 (ADR 0224 #11)：(b)**——不可变换要素被跳过（绝不静默写入错误坐标系），跳过数量经 message bar 与 message log 报告；剪贴板保留完整源集；#2316/UI-02-F01 惯用法文档同步更新（docs/ui-architecture.md §14.1）。用例 test_contract_rulings_w1_app（UI3-02-F06） |
| UI3-02-F15 | P2 | src/app/session/crash_record.cpp buildLivePayload/publishLivePayload | fixed | 旧 `bytes.resize(kLivePayloadBytes - 1)` 按字节截断（切断 token，恢复读取器丢弃全部诊断）→ 按条目收缩，丢弃过条目即附 `,"truncated":true`，极值回落最小合法文档；发布接缝 else 分支同步去掉硬截断（D-17）；test_crash_record::"oversized live payload shrinks by entries, never by raw bytes"（片段加花括号可解析、幸存条目完整、64 KiB 原始片段发布后记录可解析且含标记） |
| UI3-02-F16 | P2 | src/app/session/recovery_dialog.cpp onDiscard；src/app/main_window.cpp clearAutosaveSidecar | fixed | "删除失败"腿原本未处理——两处 `clearSidecar()` 返回值均被丢弃（D-16）：Discard 失败 → 警告并保持对话框打开；保存后清理失败 → notifyAutosaveIssue（否则陈旧副本下次启动再被当作"恢复"）。test_recovery_dialog::"丢弃 that cannot delete the sidecar is refused"（撤销 sidecar 目录写权限复现）；只读/占用腿早已是 typed AutosaveWriteResult + onRecover try/catch（#2820） |
| UI3-02-F17 | P2 | src/app/qgis_app_facade.cpp:379-384 | already-fixed | `if ( !layer->rollBack() && mMessageBar ) pushMessage(Critical)`；`rg -nF "rollBack" src/app/qgis_app_facade.cpp@origin/master → L380`；`git log -S"rollBack" origin/master -- src/app/qgis_app_facade.cpp → f5ab18b3bd（基线内）` |
| UI3-03-F03 | P2 | src/app/workbench/georef_dual_window.cpp:548-567 | fixed | 图层绑定从"仅创建工具时"移入 `if (enabled)`——每次启用重绑定（Load Source/Reference 后 QPointer 指向新层）；test_app_w2_r10 pin（门为 `if (enabled) {` + `if (!mSwipeTool)`，无 `enabled && !mSwipeTool`） |
| UI3-03-F04 | P2 | src/app/workbench/classification_studio_widget.cpp:49-107,877 | fixed | 魔棒已按读法 (a) 落地为产品功能（teaching-magic-wand-and-background-export-202612 track）：生长核心抽为 `sicnu::analysis::growMagicWandRegion`（Qt-free，像元预算 / 分块读取 / 进度 / 取消），widget 槽改为薄封装；生产调用方 = `RsMagicWandTool` 地图工具（点击 → 任务中心后台生长 → 回填工作台 ROI），命令 `classification.magic_wand` 双菜单入口，用户手册（中/英）各有一节；`tests/test_magic_wand_core.cpp`（含重构前输出逐像元夹具）、`tests/test_magic_wand_map_tool.cpp` 钉语义 |
| UI3-03-F05 | P2 | src/app/widgets/cross_section_widget.cpp:123-133 | fixed | `static_cast<int>(std::ceil(length))` 在 length > INT_MAX 时为 UB（浮点→整数越界，与整数窄化的取模语义无关；稀疏 VRT 可廉价声明 20 亿像素宽度）→ clamp 移入 double 域再转换，非有限值回落 2；test_app_w2_r10 pin；test_r27_t04_cross_section_async / test_app_swarm_w4_22 回归绿 |
| X-IO-01-F02 | P2 | src/app/session/crash_record.cpp:102-107,154,204,239,376 | already-fixed | readFileBounded + parseBounded 全链路（in-code 注释引 X-IO-01-F02）；`rg -nF "X-IO-01-F02" src/app/session/crash_record.cpp@origin/master → L102`；`git log -S"X-IO-01-F02" origin/master -- src/app/session/crash_record.cpp → 309231de73（基线内）` |
| X-UI-07-F05 | P2 | src/app/widgets/rs_scan_pool.cpp:45 | wontfix-with-reason | wontfix-with-reason（两审 RV-2/RV-3 共同否决首版修复）：首版把 `m_pool.waitForDone()` 改为 `waitForDone(10'000)`，但 `m_pool` 是值成员（rs_scan_pool.h:99），`~QThreadPool()` 紧随其后同样无限 join——有界等待名存实亡；更糟的是 10 s 后析构继续，先于线程池销毁的代际表与 `m_canceledMutex` 被释放，而卡死的 worker 仍在轮询 isStale()，恰好重现代码注释 :20-27 声称要防的退出期 UAF。已回退为原来的无限 join（既有行为：卡死的外部 I/O 仍可 wedge 进程退出）。真正有界需要把线程池移到泄漏/分离的所有者或让扫描在检查点可取消——前者改变进程退出语义，后者是 scan-pool 结构重构，风险大于收益（残留：进程退出可能被挂起的 GDAL 驱动/断开的网络挂载 wedge，与基线一致）；路由：scan-pool 所有者 track。原 pin 已删除 |
| VD-01-F01 | P2 | src/core/pal/feature.cpp createCandidates | fixed | `nbPoints < 1` 提前返回，消除空几何上的 `x[0]` 越界读；test_app_w2_r10 pin（守卫先于 createCandidatesOverPoint(x[0])）；**审查修正(RV-2 P3)**：GEOSGetNumCoordinates_r 出错返回 -1，`x.resize(-1)` 先于守卫 → `resize(std::max(nbPoints,0))`（D-32） |
| VD-01-F02 | P2 | src/core/pal/geomfunction.cpp:294 | already-fixed | `if ( convexHull.size() < 3 )` 先于 `pts[convexHull[2]]`；test_app_w2_r10 pin；`rg -nF "if ( convexHull.size() < 3 )" src/core/pal/geomfunction.cpp@origin/master → L295`；`git log -S"if ( convexHull.size() < 3 )" origin/master -- src/core/pal/geomfunction.cpp → 096194d98c（基线内）` |
| VD-02-F01 | P2 | src/core/plugin_host.cpp:246-254 | already-fixed | Python 插件与已加载插件同名 → reportPluginFailure + return false，不覆盖唯一属主条目；`rg -nF "reportPluginFailure" src/core/plugin_host.cpp@origin/master → L25`；`git log -S"reportPluginFailure" origin/master -- src/core/plugin_host.cpp → 2bf307293f（基线内）` |
| VD-02-F02 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:3272 | already-fixed | `PJ_TYPE_DERIVED_PROJECTED_CRS` 分支置于 PROJ ≥ 9.2 条件编译内；test_app_w2_r10 pin；`rg -nF "PJ_TYPE_DERIVED_PROJECTED_CRS" src/core/proj/qgscoordinatereferencesystem.cpp@origin/master → L1427`；`git log -S"PJ_TYPE_DERIVED_PROJECTED_CRS" origin/master -- src/core/proj/qgscoordinatereferencesystem.cpp → 6dd11772ce（基线内）` |
| VD-02-F03 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:2990-2992 | already-fixed | `codesQueryFailed` → 跳过 authority 同步而非清空列表；test_app_w2_r10 pin；`rg -nF "codesQueryFailed" src/core/proj/qgscoordinatereferencesystem.cpp@origin/master → L2992`；`git log -S"codesQueryFailed" origin/master -- src/core/proj/qgscoordinatereferencesystem.cpp → 096194d98c（基线内）` |
| VD-04-F01 | P2 | src/core/qobjectuniqueptr.h | fixed | QObjectParentUniquePtr::reset 自赋值守卫 `if ( p == mChild ) return;`（原实现先 delete 子对象再比较悬垂指针）；两个 reset 重载均带守卫，test_app_w2_r10 pin |
| VD-04-F02 | P2 | src/core/qgis.h qgsDoubleToString | fixed | 负 precision 在 double 域计算 `pow(10.0, -double(precision))`（`-precision` 在 INT_MIN 为有符号溢出 UB；inf 因子把有限输入格式化成 "nan"），roundFactor 非有限/非正回落 `'f',0`；test_core_swarm_w5_01::VD-04-F02（INT_MIN） |
| VD-09-F04 | P2 | src/core/textrenderer/qgstextrenderer.cpp:1342-1354 | already-fixed | `if ( !renderedSymbol ) break;`；test_app_w2_r10 pin；`rg -nF "renderedSymbol" src/core/textrenderer/qgstextrenderer.cpp@origin/master → L1139`；`git log -S"renderedSymbol" origin/master -- src/core/textrenderer/qgstextrenderer.cpp → 6dd11772ce（基线内）` |
| VD-09-F07 | P2 | src/core/vectortile/qgsvectortileutils.cpp:369-372 | already-fixed | sprite URL 按 RFC 3986 `url.resolved(sprite)` 解析；test_app_w2_r10 pin；`rg -nF ".resolved(" src/core/vectortile/qgsvectortileutils.cpp@origin/master → L376`；`git log -S".resolved(" origin/master -- src/core/vectortile/qgsvectortileutils.cpp → 8e628e862c（基线内）` |
| VD-05-F03 | P2 | src/gui/antigravity_codeeditor_stubs.cpp QgsLayoutHtmlWidget | fixed | setPageBreakDistance / setUserStylesheetEnabled 处理器里多余的默认参数 `loadHtml()`（绕过缓存重复抓取 URL）删除——vendored setter 内部已 recalculateFrameSizes / `loadHtml(true)`；htmlEditorChanged 的单次 load 保留（setHtml 仅存文本）；test_processing_w2_r11 pin（按 `->loadHtml(` 调用计） |
| VD-05-F04 | P2 | 同上 setGuiElementValues | fixed | 程序化 setChecked 只触发 toggled 不触发 clicked，模式切换处理器不运行 → 显式同步 mHtmlEditor / mUrlLineEdit / mFileToolButton 的 enabled（与两个 radio 处理器一致）；test_processing_w2_r11 pin；test_codeeditor_stubs 回归绿 |
| VD-07-F01 | P2 | src/gui/vector/qgsvectorlayerproperties.cpp:1066-1076 | already-fixed | 碰撞循环仅以 `stylesSelected.count() > 1` 为门，第一个样式不再豁免；`git log -S"the first style is not exempt"` → 096194d98c；test_processing_w2_r11 pin（函数体无 styleIndex 门） |
| VD-07-F03 | P2 | src/gui/raster/qgsrasterlayerproperties.cpp:423-431 | fixed | 直方图页复活（#2858 曾按已知限制关闭）：新建 QPainter 实现 `RsRasterHistogramWidget`（`src/gui/raster/rsrasterhistogramwidget.{h,cpp}`，QtConcurrent 后台统计 + 取消，palette 角色绘图），属性对话框构造进 `mHistogramStackedWidget`；Qwt 版 `qgsrasterhistogramwidget.{h,cpp}` 与桩 TU 的该类定义一并删除，`libqgis_gui` 无 Qwt NEEDED/未定义符号（`nm -C -D`）；test_raster_histogram_page 12/12（含 NoData 排除、统计=提供方=独立 oracle、图层移除/对话框销毁安全、0ms 定时器、明暗主题绘制） |
| VD-09-F08 | P2 | src/gui/auth/qgsauthconfigedit.cpp:37-44 | fixed | 生成的 Ui_QgsAuthConfigEdit 对 `buttonBox` 等指针无初始化（.build/linux-dev/src/ui/ui_qgsauthconfigedit.h:32 `QDialogButtonBox *buttonBox;`），disabled 分支的 `if ( buttonBox )` 读不定值 → 初始化列表加 `Ui::QgsAuthConfigEdit()` 值初始化基类（D-19）；test_processing_w2_r11 pin |
| VD-10-F05 | P2 | src/gui/qgsexpressionbuilderwidget.cpp exportUserExpressions_pressed | fixed | 短写检查（#2858）之上：`QFile` + 未检查的 `close()` → `QSaveFile` + `commit()` 门（flush 失败可见；失败/中断不留残缺 JSON 覆盖上次导出）；test_processing_w2_r11 pin |
| EN-06-F02 | P2 | src/processing/framework/provider_algorithm_adapter.cpp:421-445 | wontfix-with-reason | 见 D-12：vendored 基类 `QgsProcessingAlgorithm::postProcess` Q_ASSERT_X(mHasExecuted)（qgsprocessingalgorithm.cpp:880，仅 runPrepared :850 置位），prepare 失败/run 前取消调用 postProcess(false) 在 debug 构建中止（Q_ASSERT_X），release 构建下 Q_ASSERT_X 为空操作、调用即违反 vendored 前置条件（mHasExecuted 未置位）——两种构建都不是可依赖的清理路径；半 prepared 清理由实例析构 + context 临时层存储承担，run 后清理钩子（#1043）保持 vendored 允许的最大范围。契约注释写入 adapter；test_processing_w2_r11 pin |
| EN-06-F04 | P2 | src/processing/framework/output_retention.cpp archiveOutputs | fixed | 元数据未知的记录（sizeBytes<=0）原按 0 计入 2 GiB 预算 → stat 实际大小计入预算并在计划行报告（typed "budget" 拒绝不变；stat 只读，"预算前无盘效应"成立）；test_output_retention_archive::"archive sizes unknown-size records from disk in the plan" |
| EN-06-F06 | P2 | src/processing/framework/output_export.cpp exportFileNameFor / 转换重命名 | fixed | usedNames 键 ASCII 大小写折叠（foldNameKey/reserveName），`a.tif`+`A.tif` 的第二个被消歧而非静默覆盖；test_output_export_ocr_p1_2834::"export disambiguates case-folded name collisions"（大小写不敏感宿主上诚实跳过） |
| EN-06-F08 | P2 | src/processing/framework/output_committer.cpp commitImpl | fixed | 稳定路径存在而新 temp 缺失的 sidecar（.prj/.aux.xml 等）先移为 `.old` 并纳入 stagedOld/published：任何回滚路径恢复、成功后删除——旧 CRS/PAM 不再污染新数据；test_output_committer::"Re-commit to the same stable path drops stale sidecars" |
| EN-06-F09 | P2 | src/processing/framework/output_export.cpp:1312-1346 | fixed | Archived 记录在 ledger 无对应行时原直接落到 record.path 导出（跳过冷副本校验）→ typed "failed"（"archived record has no ledger entry — cold copy unresolvable"），与校验失败分支同契约；test_output_export_ocr_p1_2834::"archived record without a ledger row refuses to export"；**审查注记(RV-2 P3)**：调用方未传 archiveLedger（nullptr）时 Archived 记录仍走原始路径导出——gist 原文限定"传入了非空 archiveLedger 但无该行"，未传 ledger 表示调用方未要求冷副本校验（基线行为），不改（D-34） |
| EN-06-F10 | P2 | src/processing/framework/run_record.cpp numericText | fixed | 整数型 jsoncpp 值（isInt64/isUInt64）直接按 64 位打印，不再先过 asDouble()（9007199254740993 曾被打印成 9007199254740992，改写历史重跑参数）；test_run_record::"Parameter summary keeps >2^53 integers exact" |
| EN-08-F12 | P3 | gdal_tools gdal_dem / gdal_proximity / gdal_sieve / gdal_retile | fixed | gdal_grid 的 PIXEL_SIZE 域校验早已在位；dem 的 SCALE/ZFACTOR、proximity 的 MAX_DISTANCE 原被"跳过 flag 的门"兼作校验而静默丢弃非法值 → 显式抛错；sieve THRESHOLD 非数值/负数、retile 非正维度 → 抛错；test_processing_w2_r11 pin；test_gdal_tool_wrapper / test_processing_swarm_p2_cli / test_mixed_swarm_w4_78 / test_mixed_swarm_w1_39 回归绿；**审查修正(RV-2 P3)**：gdal_dem 的 SCALE/ZFACTOR 参数元数据 min 由 0.0 改为最小正 double，与"严格 > 0"的拒绝一致（D-32） |
| EN-08-F14 | P3 | native_raster_statistics.h:72-116；raster_statistics.cpp:88-106 | fixed | 两个报告写入器 `QFile` + 未检查 close → `QSaveFile` + `commit()` 门（短写/磁盘满可见）；HTML 标题 `layer->name().toHtmlEscaped()`；test_processing_w2_r11 pin |
| EN-08-F15 | P3 | generic_cli_algorithm.cpp:99-118,253-262,392-398 | fixed | MergedChannels → SeparateChannels（capturedStderr 不再恒空，diagnosticsTail 生效）；解析为空的 argv 元素跳过并告警；help HTML 对 JSON 文本的 name/description/displayName/body/command 全部 toHtmlEscaped；test_processing_w2_r11 pin；test_generic_cli_manifest 回归绿；**审查修正(RV-2 P2)**：只有"整个模板元素是单占位符"时空值才丢（字面 `""` 参数保留为空 argv 元素）；SeparateChannels 后 stderr 原只在失败时可见 → 循环内 stderr 实时 pushInfo + 日志（GDAL/OTB 进度不丢），captured 副本仍供失败诊断；r11 pin 同步（D-32） |
| EN-08-F16 | P3 | otb_lsms.cpp:31；otb_segmentation.cpp:105；otb_gray_level_cooccurrence_matrix.cpp | fixed | `-ranger` 由 'f',2 改 'g',15（0.01 网格吸附）；GLCM 校验 MIN<MAX（有限值）并点名两值；test_processing_w2_r11 pin |
| EN-08-F17 | P3 | raster_ndvi.cpp；band_math_algorithm.cpp；spectral_index_algorithm.cpp；native_hillshade.h；toolbox_raster_preflight.h | fixed | 见 D-18：`detail::GdalDatasetScope`（RAII）定义于 preflight 头一次，三份写入算法与两处 GDALOpen 探测复用，已处理路径 release() 保持 close→unlink 顺序；hillshade provider 改 `unique_ptr` 持有（reset() 保持 close→publish 顺序）；test_processing_w2_r11 pin（五站点无裸 GDALClose/delete） |
| X-BUILD-01-F03 | P3 | .github/workflows/ci.yml | wontfix-with-reason | 见 D-14：GOAL 硬约束 ci=none 且禁改 .github/workflows/**；该文件不在 #3002 文件表（lists/pr3002-files.txt 无 workflows 条目）；本地构建纪律由 -j2 保证 |
| X-EN-03-F02 | P2 | scripts/windows/build.cmd:176,202 | fixed | build_offline_bundle.cmd 已改环境变量传参，但 gist 点名的 build.cmd 两处仍把 `%LGDIR%` / `%BDIR%` 展开进 PowerShell 单引号字面量（失败日志汇总 / doctor --build-dir，路径含 `'` 即逸出注入）→ `set "R22_LOG_DIR=…"` / `set "R22_CACHE_DIR=…"` + `Join-Path $env:…`；test_processing_w2_r11 pin（两脚本所有 -Command 行无 `'%` / `%'`）。**Windows 脚本本机 not-executed**（Linux 宿主），仅静态核验 |
| X-EN-03-F03 | P2 | generic_cli / sar_unwrap_provider / local_worker_host；pi bridge | wontfix-with-reason | 见 D-15：在管面均已带进程树终止（generic_cli 取消/超时两分支 `containment.terminateTree(proc)`；sar_unwrap_provider.cpp:201-238 WorkerProcessGuard attach/armAfterStart/terminateTree；POSIX worker 新 session），唯一未闭合面是 Pi bridge stop() 的 `child.kill()`，位于 pi/**（本 run 禁改）→ 路由到持有 pi/** 的 track |
| X-EN-03-F04 | P2 | src/processing/framework/local_worker_pool.cpp:361-384 | already-fixed | retireWorker 无条件 `worker->guard.terminateTree( *worker->process )`（in-code 注释 "X-EN-03-F04: unconditional"）；terminateTree 对已退出 leader 清扫 pgid；test_processing_w2_r11 pin；`rg -nF "X-EN-03-F04" src/processing/framework/local_worker_pool.cpp@origin/master → L201`；`git log -S"X-EN-03-F04" origin/master -- src/processing/framework/local_worker_pool.cpp → de17211a81（基线内）` |
| X-BUILD-01-F04 | P2 | tests/test_classify_session_state.cpp:18-19；tests/CMakeLists.txt:8860-8874 | already-fixed | 见 D-13：文件已 include support/qsettings_redirect.h 且有 namespace 级 s_settingsRedirect（in-code 注释引 X-BUILD-01-F04）——审查行号已漂移；`rg -nF "X-BUILD-01-F04" tests/test_classify_session_state.cpp@origin/master → L13`；`git log -S"X-BUILD-01-F04" origin/master -- tests/test_classify_session_state.cpp → adbd220218（基线内）` |
| X-BUILD-01-F05 | P2 | tests/CMakeLists.txt:24191-24198 | already-fixed | `set_tests_properties(test_catch_forwarding PROPERTIES TIMEOUT 120)`（in-code 注释引 X-BUILD-01-F05）；该 -P 脚本内已无 execute_process；`rg -nF "X-BUILD-01-F05" tests/CMakeLists.txt@origin/master → L24265`；`git log -S"X-BUILD-01-F05" origin/master -- tests/CMakeLists.txt → 9c0fc44ccc（基线内）` |
| X-BUILD-01-F07 | P3 | tests/test_panel_persistence.cpp:49-64 | already-fixed | ensureApp() 设 pid 唯一 organization + `QStandardPaths::setTestModeEnabled(true)`（in-code 注释引 X-BUILD-01-F07）；`rg -nF "X-BUILD-01-F07" tests/test_panel_persistence.cpp@origin/master → L59`；`git log -S"X-BUILD-01-F07" origin/master -- tests/test_panel_persistence.cpp → ae06ffe6c1（基线内）` |
| X-BUILD-01-F08 | P3 | tests/CMakeLists.txt（原 :15815,15927） | already-fixed | `rg SICNU_FAULT_REGISTRY_SOURCE tests/ src/ cmake/` 仅剩 test_build_wiring_drift.cpp 的一处注释提及——该变量已不存在于 tests/CMakeLists.txt，"被编入测试"的前提消失 |
| X-TE-01-F05 | P2 | tests/test_georef_window_rpc_mode.cpp ensureApp | already-fixed | cc7e16da51（已在基线内："xcut X-TE batch: test-trustworthiness findings … F05"）：ensureApp() 设 pid 唯一 organization + `QStandardPaths::setTestModeEnabled(true)`，面板经默认 QSettings 的写入落在 pid 专属 scratch 域（in-code 注释引 X-TE-01-F05）；`git merge-base --is-ancestor cc7e16da51 dec0e3d243` 退出码 0；`rg -nF "X-TE-01-F05" tests/test_georef_window_rpc_mode.cpp@origin/master → L38`；`git log -S"X-TE-01-F05" origin/master -- tests/test_georef_window_rpc_mode.cpp → cc7e16da51（基线内）` |
| EN-32-F02 | P2 | tools/sample_foundry.cpp verifyDirectory | wontfix-with-reason | wontfix-with-reason（写范围，D-23 更正 / RV-3 P1）：缺陷真实且本地可复现——伪造 manifest `files[].name` 为 `../<sibling>.tif`（或绝对路径），记录目录外文件的真实 bytes/sha256 并重算 `self_fingerprint` 后，`verifyDirectory` 返回 ok 且 `files_checked` 计入目录外文件（校验器为目录外文件背书）。修复落在 `tools/sample_foundry.cpp`，而 GOAL Write scope 不含 `tools/**`（仅 src/tests/scripts/examples/docs/data）→ 修复与对应用例一并回退，补丁与用例原文逐字保存于 `.planning/swarm-p2p3-wave2-202612/EN-32-F02-PATCH.md`（含复现步骤）；路由：持有 `tools/**` 的 track 按补丁直接应用（`isPlainManifestName` 守卫：非空、无分隔符、非 ./..、无盘符形式，否则整份 manifest 拒绝） |
| AG3-02-F04 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 | already-fixed | 基线 continuum_valid 已含 `std::is_sorted` + `std::adjacent_find(...)==end()`（重复）+ `back()>front()` 三重判定——[500,700,600] 与重复波长均 false；`rg -nF "std::adjacent_find( wavelengthsNm" src/agent/spatial_tools/spectral_spatial_tools.cpp@origin/master → L267`；`git log -S"std::adjacent_find( wavelengthsNm" origin/master -- src/agent/spatial_tools/spectral_spatial_tools.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F05 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 | already-fixed | 基线按 WAVELENGTH_UNITS 换算（um/µm/micrometers/microns ×1000；m/meters/metres ×1e9），0.66 um → 660 nm；`rg -nF "WAVELENGTH_UNITS" src/agent/spatial_tools/spectral_spatial_tools.cpp@origin/master → L102`；`git log -S"WAVELENGTH_UNITS" origin/master -- src/agent/spatial_tools/spectral_spatial_tools.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F06 | P2 | src/agent/runtime/agent_tool_host.cpp:859-867 | fixed | execute() 对 `spatial:raster_inspect` / `spatial:vector_inspect`（纯 GDAL 读取，不触碰 GUI 线程服务）改经 `QtConcurrent::run` 执行、`QFutureWatcher` 在 keeper 线程完成（与 python approval 快照同一模式）；`spatial:geometric_registration` 本就经 dispatcher/Task Center 异步。**残留声明**：`asset:export` / `asset:discard` 仍在 GUI 线程同步执行——它们驱动 AgentServices/DataManager（GUI 线程对象），移到 worker 需先解决其线程契约，路由到 outputs track。行为用例 test_agent_tool_host::"AG3-02-F06: raster inspect completes off the GUI thread and is delivered on it"（结果 success、bandCount=2、toolCompleted 在调用线程投递）+ test_app_w2_r10 R13 pin（QtConcurrent 路径位于同步路径之前）（D-35） |
| EN-30-F15 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 等待循环加墙钟预算 `kMaxRuntimeMs = 60*60*1000`（与 processing 层 otb_tool_wrapper.cpp:207 的 OTB 既有预算同一先例）→ 超时 `terminateTree` + typed "OTB Segmentation timed out after %1 s and was terminated."；`WorkerProcessGuard` 进程树 containment（attach/armAfterStart）；取消路径同样改为 terminateTree。**契约翻转**：超过 60 分钟的合法 OTB 分割此前会继续直至完成，现在被终止（与 processing 层 OTB 包装器一致）。本机无 otbcli（`which otbcli` 空）→ 不可行为验证；test_analysis_w2_r7 R7 pins（预算常量、超时文案、terminateTree、无 proc.kill()） |
| EN-30-F16 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:266-277 | fixed | `relabelAllVoidSegments` 失败由"仅日志、best-effort、ok=true"改为 fail-closed：errorMessage "OTB segmentation succeeded but the void relabel pass failed …"，segMap 清空，ok=false——返回带 void 伪对象的图正是 void 契约（R5 NoData audit）所禁止的。**契约翻转**（清单明示）。test_analysis_w2_r7 R7 pin（含 "void relabel skipped" 文案已消失） |
| EN-40-F02 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 同 EN-30-F15（同一处：进程树 containment + 60 分钟墙钟预算，死锁/卡 I/O/不退出的 OTB 以 typed 超时结束）；test_analysis_w2_r7 R7 pins |
| EN-40-F03 | P2 | src/analysis/segmentation/rs_multires_segmenter.cpp:399-400 | wontfix-with-reason | wontfix-with-reason：native multires 是整图区域合并算法（4 邻接、全局合并顺序），主要内存不是四个 Float32 波段缓冲（示例 1.6 GB）而是 pixelToNode + nodes + sum/sumSq（≈70 B/有效像素 ≈ 7 GB）；波段缓冲仅在初始化阶段读取，但所有权属公开 `segment(bands,…)` 契约的调用方，提前释放需改 API/所有权；分块流式重写会在接缝改变合并结果（数值变化 → 产品决策），typed 内存预算拒绝会把"慢但能算"变成失败（契约变化）。可扩展替代 = OTB 路径。路由：segmentation track |
| UI3-02-F09 | P2 | src/app/obia/rs_obia_main_window.cpp:1101 | fixed | 调用点原丢弃 `parseUncertaintyCsv` 的返回值 → 表头缺失/截断行/非数值的 sidecar 解析为空表且无提示（dock 显示"无不确定对象"）；现捕获 error：状态栏 10 s "Uncertainty sidecar ignored (%1)" + qWarning，分类结果本身不受影响（解析器校验为 wave-1 a1029d69d9 + test_app_swarm_w4_20 已覆盖）；test_app_w2_r10 R13 pin |
| UI3-02-F12 | P2 | src/app/main_window.cpp:502 | fixed | sidecar writeProject handler 捕获 `catalogEmbedded`/diagnostics；sidecar 写成功但目录未嵌入 → `notifyAutosaveIssue("The autosave copy was written WITHOUT the SICNU data catalog — recovery from it would lose datasets and labels: …")`（非模态：NotificationStore + qWarning，定时器路径不出模态框）；test_app_w2_r10 R13 pin |
| UI3-02-F13 | P2 | src/app/main_window.cpp:564 | ruled-adr-0224 | （三种读法）(a) 维持现状（超 2 s 预算仅事后通知）；(b) 自适应退避；(c) 后台快照写（需线程安全的项目快照设计）。**裁决 (ADR 0224 #12)：(b) 有界**——超预算写把有效间隔拉长（×2 步进，硬上限 8×配置值且不低于配置值），连续两次预算内完成回到配置值；每次偏离/回归均通知用户；配置键契约不变。(c) 记后续 track（线程安全项目快照设计）。用例 test_contract_rulings_w1_app（UI3-02-F13）。**已落地 (ADR 0226, track autosave-background-write-202701)**：界面线程只承担序列化加一次快速本地暂存写（暂存文件在系统临时目录、强制绝对路径并回滚 Path/Absolute 入口），慢速落盘与 marker 后发布在 AutosaveWriter 工作线程；在途合并、关闭冲洗（≤ 5 s，超时回退改动前同步写 writeAutosaveSidecarSync）；等价性差异清单与恢复路径断言见 ADR 0226 与 test_autosave_background；线程安全项目快照设计仍为后续项 |
| UI3-03-F02 | P2 | src/app/widgets/roi_statistics_widget.cpp:260,361 | fixed | worker 原在池线程解引用 `self->m_requestEpoch`（`!self` 检查与读取之间面板被销毁 = UAF；epoch 本身虽是 atomic）；改为 `std::shared_ptr<std::atomic<uint64_t>> m_requestEpoch`，worker 按值捕获、以 `epoch->load()` 判定，不再解引用 widget；`self` 仅在 GUI 线程回调中检查/使用；band checkpoint 处同一判定。test_app_w2_r10 R13 pin（header 共享状态、`epoch->load() != reqId`、worker 行不再含 `!self \|\| *self->m_requestEpoch`） |
| UI3-03-F06 | P2 | src/app/widgets/roi_statistics_widget.cpp:314-317 | fixed | 原 `static_cast<int>(std::floor(pxMin))` 先转换再 clamp（远离栅格的超大坐标/极小像素 → 越界 double→int 为 UB，wrap 后的值再被 clamp）；改为 double 域先夹取到 [0, W]/[0, H] 再转换；非有限角点 → "ROI cannot be mapped into raster pixels."（GUI 线程回调）。test_app_w2_r10 R13 pin |
| X-IO-02-F03 | P2 | src/app/widgets/spectral_profile_widget.cpp:541 | already-fixed | 基线 `toLayerCrs` 对 CRS 变换失败返回 `std::nullopt`，两处调用点（:293-300、:595-601）直接返回不再按地图坐标取像素；`rg -nF "X-IO-02-F03" src/app/widgets/spectral_profile_widget.cpp@origin/master → L552`；`git log -S"X-IO-02-F03" origin/master -- src/app/widgets/spectral_profile_widget.cpp → 309231de73（基线内）` |

**本 track 新登记的残留（非清单条目）**：

| 项 | 现象 | 归属 | 状态 |
|---|---|---|---|
| i18n：wave-2 新增 14 条 `tr()` 消息 | `resources/translations/sicnu_zh_CN.ts` 不在本 track Write scope，`check_translation_freshness.py` 对本 PR 报 14 条 new untranslated；等价 lupdate 补丁（含建议 zh_CN）在 `.planning/swarm-p2p3-wave2-202612/TRANSLATIONS-PATCH.md` | i18n（GOAL 门禁 7 括注：归 02） | `deferred-owned-by-i18n` |
| `scripts/local-gate.sh:310` | `words` 步把 `PLANNING_DIR` 硬编码为 `.planning/run-history-cross-project-and-bridge-sync-202612`，其他 track 上空转 PASS（本 track 以同一谓词自查 → 0） | scripts | `deferred-owned-by-scripts` |
| `test_dataset_quality_scale` · `100k metadata catalog` :340 | `REQUIRE(report.hasValue())` 基线即红；把 `leakage_audit.cpp` 换回修复前版本重建仍同一断言失败 | dataset（基线） | `baseline-red` |
| `test_app_swarm_w4_21` · x-ag-01-p3-5 | wave-1 源码 pin 读取 GOAL 硬排除文件 `src/agent/llm_settings_dialog.cpp`，origin/master 同样不含被 pin 文本 | wave-1（基线） | `baseline-red` |
| `test_workbench_full_shell_lifecycle` 单进程整跑 | 用例 `a new project cannot export the previous experiment's runs` 仅在同进程先运行其它用例后失败（`exportLabReport` 的进程级 `s_labRecorder`，`src/app/main_window_project.cpp:693`）；规范 ctest 模式 15/15。另：缺少注册环境 `OPENCV_VULKAN_RUNTIME=/nonexistent`（`cmake/SicnuTestEnv.cmake:358`）直跑时，进程在静态析构期 SIGSEGV（`libopencv_dnn` → `libnvidia-glcore`） | app tests（预先存在） | `deferred-owned-by-app-tests` |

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
| 14 | UI3-02-F06 | `src/app/qgsclipboard.cpp` | fixed | `test_a2_w2::UI3-02-F06`（源契约钉）。转换失败计数经 messageBar Warning 上报；#2316 的降级粘贴语义保留，不再静默错位 |（**superseded by ADR 0224 #11**：读法 B 已实现）
| 15 | UI3-02-F09 | `src/app/obia/rs_obia_operator_adapter.cpp` | already-fixed | `test_a2_w2::UI3-02-F09`（源契约钉：坏表头 / 截断行 / 非数值非有限 三类 typed error） |
| 16 | UI3-02-F12 | `src/app/main_window.cpp` | fixed | `test_a2_w2::UI3-02-F12`（源契约钉）。catalog 嵌入失败由 qWarning-only 改走 `notifyAutosaveIssue`（日志 + 通知中心） |
| 17 | UI3-02-F13 | `src/app/main_window.cpp` | needs-product-track | 读法 A = autosave 保持 GUI 线程同步（QgsProject::write 与 layer/provider 线程亲和，以停顿换一致性）；读法 B = 离线化（需 project-write 序列化器重构 + 线程亲和审计）。无法判定哪侧正确 → 两读法并存（DECISIONS D9） |（**superseded by ADR 0224 #12**：有界自适应退避已实现）
| 18 | UI3-02-F15 | `src/app/session/crash_record.cpp` | fixed | `test_a2_w2::UI3-02-F15`（行为级：40×2 KiB 通知 → 片段 < 32 KiB、嵌入后可解析、保留最新且有序）。字节截断改为条目级收缩，片段按构造良构 |
| 19 | UI3-02-F16 | `src/app/session/recovery_dialog.cpp` | fixed | `test_a2_w2::UI3-02-F16`（源契约钉）。copy-fail 与 publish-catch 两分支均检查 staged 清理结果，失败即 qWarning |
| 20 | UI3-02-F17 | `src/app/qgis_app_facade.cpp` | already-fixed | `test_a2_w2::UI3-02-F17`（源契约钉：rollBack 失败 → MessageBar Critical） |
| 21 | UI3-03-F02 | `src/app/widgets/roi_statistics_widget.cpp` | fixed | `test_a2_w2::UI3-03-F02`（源契约钉）。`m_requestEpoch` → `shared_ptr<atomic>`：worker 按值捕获计数器、不再解引用 widget，消除 QPointer 检查后析构的 UAF 窗口；GUI 闭包判定不变 |
| 22 | UI3-03-F03 | `src/app/workbench/georef_dual_window.cpp` | fixed | `test_a2_w2::UI3-03-F03`（源契约钉）。每次 enable 重设 base/compare 层（重载图层后 swipe 显示新层而非悬垂旧层） |
| 23 | UI3-03-F04 | `src/app/workbench/classification_studio_widget.cpp` | fixed (superseded) | wontfix 裁决已被产品功能落地取代（teaching-magic-wand-and-background-export-202612 track）：原"留待接线的集成缝"（拟接 main_window_view.cpp canvas 点击）已按该接线方案实现——`RsMagicWandTool` 经命令 `classification.magic_wand` 接入画布点击，生长核心 `sicnu::analysis::growMagicWandRegion` 带像元预算 / 分块读取 / 进度 / 取消；主表 UI3-03-F04 行改记 fixed，功能与语义夹具见 `tests/test_magic_wand_core.cpp` / `tests/test_magic_wand_map_tool.cpp` |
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

**open = 0**（UI3-02-F13 已按 ADR 0224 #12 裁决：有界自适应退避；后台快照写部分已由 ADR 0226 落地；历史两读法见 DECISIONS.md D9）。

备注：两处改判均由行为级用例驱动——VD-04-F02 由 already-fixed **改判 fixed**（HEAD 上复现 "nan"，前一批只挡住了 long-long cast 域的 UB）；VD-01-F01 由 fixed **改判 already-fixed**（清单路径已被前一批 `registerFeature` 守卫挡住，且空点带 1 个 NaN 坐标、UB 前提不成立）。

## GOAL 02 · fast-suite-last-nine-202612：#3019 移交九条 + #3002 §6 基础设施三条（全部收口，open = 0）

> track `zcode/fast-suite-last-nine-202612`（基点 `08653f39d8`）。九条全部有处置（`fixed-test` ×6、`fixed-source` ×2、`fixed-derived` ×1），零 deferred；基础设施三条收口（I1 `fixed-source`、I2 `fixed-fixture`、I3 `fixed-registration`）。下表接 #3019 节的「范围外新红」——其中九行在此收口，另一行（`r23_e_merge_registration_integrity`）维持 `closed-as-passing`。

| 用例 | 处置 | 根因 / 修改 | 验证 |
| --- | --- | --- | --- |
| `wave5 #2725: data doctor export…` | `fixed-test` | `13300e82aa`（#3011，UI3-01-F05/F06/F07；#3019 移交所记 `3cd71d0665`/#3013 为误归）的 QSaveFile 原子交付契约（X-EN-04）落 needle；+`cancelWriting`/`commit` 两点收紧 | 突变检查（回退→失败→还原→通过）+ 定向绿 |
| `Dynamic estimates reflect actual working sets` | `fixed-test` | EN-10-F16（#3007）tile-streaming 契约：256/256/1048576，estimator 不按 method 分支 | 定向绿（288 assertions） |
| `re-export never overwrites…` / `cleanup removes only product-marked…` | **`fixed-source`** | `exportDirectoryIsFullyOurs` 用 `QFileInfo::dir()`（父目录）算 manifest 相对路径 → manifest 自判外来 → 完全自有目录永不替换/清理（#3013 WP C；其回归因 D-16 未运行） | `info.dir()` → `QDir( dir )`；176 assertions 全绿 |
| `D8 drift: derived sidecar fields…` | `fixed-derived` | EN-10-F15 limitation 行未同步 sidecar；`capability_knowledge_tool gen-meta` 再生成（1 文件 +1 行） | 定向绿（684 assertions） |
| `Exit path: GUI and MCP tails…` | `fixed-test` | X-UI-07-F03（#3011）fail-closed 形态落 needle（`shutdown() > 0`），`>=2` 不变 | 突变检查 + 定向绿 |
| `perf observatory verify: O6…` | `fixed-test` | EN-31-F09（#3012）`not added and not mutated and ok_c` + `run_pollution` 机制钉 | 突变检查 + 定向绿 |
| `W4-42 geometric transforms…` | `fixed-test` | EN-01-F02（#3005）新契约：相似/刚性中性 1 + affine `std::max(kappa, kappaY)`（实现字符串两枚）；两枚在修复前源码亦存在（Translation 分支），故加双侧钉：本用例修复前的两枚旧 needle（`lambdaMax / lambdaMin`、`centered source second moments`）钉为**不存在**，且 `result.conditionNumber = 1.0;` 出现 ≥ 2 次（真回退即三条全红） | 突变检查（真回退 `1bc4588754^`）+ 定向绿 |
| `test_i18n_string_audit` | `fixed-source` | band_tools 三条中文消息英文化（cap 20 未动；processing 层惯例；tr 需触碰写范围外 .ts 故弃） | audit `GATE PASS`（1034）；freshness 0 new/0 unfinished |
| `ObiaMainWindow: busy admission… (_ocr_p1_2818)` | `fixed-test` | admission 竞态（QtConcurrent 全局池 in-flight 窗口时长不定）：QSemaphore 占位门闩确定性排队（queued `isRunning()=1` 实证）；无 sleep/RUN_SERIAL/产品改动 | 隔离 10/10 + 整二进制 5/5 |

| 债 | 处置 | 验证 |
| --- | --- | --- |
| I1 发现并发写坏 | `SicnuCatchAddTests.cmake`：file(LOCK) 侧车锁（fcntl：持有者死亡内核释放，残留锁文件惰性）；upstream 写入重定向到无人 include 的 scratch，印章追加后一次 rename 发布；锁超时响亮降级；占位路径同原子发布。并发回归 `test_catch_discovery_concurrency`（LABELS SLOW）：串行基线 + 20 轮 × 2 并发 `ctest -N`，断言双侧 exit 0、清单与基线逐字相同、恰好再生成全部注册表 | 终版 20 轮 × 30 发现点（2031 用例）PASS，123 秒；`kill -9` 持锁者后取锁立即成功；超时降级仅告警不中断 ctest |
| I2 `__pycache__` 落源码树 | `PYTHONDONTWRITEBYTECODE=set:1` 入 `SicnuTestEnv.cmake` `_mods`（birth-stamp 携带）；写入者 = `test_data_swarm_w4_02` importlib exec | 直跑负样本（产 .pyc）+ ctest 环境零残留；`test ! -d` exit 0 |
| I3 faultlab 发现无名 | 登记缺 house 惯例 `TEST_PREFIX` → 补 `test_faultlab_params_r8::` | `-R 'test_faultlab_params_r8::'` = 5（前 0）；运行 5/5 |

防复发（工作包 D）：`scripts/dev/check_source_pin_impact.py` 从 `tests/**/*.cpp` 的路径字面量（`#include` 行除外）运行时派生"被钉文件 → 钉它的测试"，变更集 = 工作树 ∪ 自 merge-base 的已提交变更，经 `ctest -N --show-only=json-v1` 解析成 ctest 用例；`local-gate.sh` 的 ctest 步把命中的钉住测试并入 `-R`（未构建者以 `<exe>_NOT_BUILT` 占位 fail-closed；检查器失败则撤销 ctest PASS；显式 `--tests` 保持整体覆盖）。单测 `tests/test_source_pin_impact.py`（26 例）。该检查在本 track 自身 diff 上拦下一次真漂移（`test_buildcitests_swarm_w6b_17` 钉住的占位写路径被 I1 改动，已在合并前 `fixed-test`）。范围外登记：static-lane（w2b/w4 系 `sicnu_add_buildci_static_test`）普遍缺 `TEST_PREFIX`，属系统性现状，留待专项（不在本 track 写范围）。

## wave 3 · 横切与 processing / operators 从未被提及的 43 条（`p2p3-inline-c-xcut-and-processing-202612`）

> **范围**：横切清单（#2860）31 条 + engine 清单（#2854）`EN-05` 6 条 + `EN-14` 6 条——即"从未出现在 2026-12-20 以来任何已合入 PR 正文"234 条中由本 track 认领的部分（`X-BUILD-01-F06` 位于 `.github/**` 按 No-CI 硬规则不在清单）。全部封闭处置（**fixed 11、already-fixed 31、not-reproduced 1；deferred 0、needs-product-track 0**）。逐条证据在 `.planning/p2p3-inline-c-xcut-and-processing-202612/EVIDENCE.md`；本文只登记 id · 状态 · 证据指针。
> **复验命令**：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R 'test_c1_w3::|test_c1a_w3::|test_c1b_w3::|test_c2_w3::|test_c3_w3::'` + 既有落点 `test_output_committer` / `test_preflight::` / `test_fused_chain`（直跑）/ `test_provider_http` / `test_device_planner` / `test_detection_nms_10` / `test_r15_C_detection_decode` / `test_cli_batch_manifest::` / `test_schema_validator::` / `test_harness_error`（X-DOC 用例）。
> **契约变化声明**：EN-14-F05 的 exact-dedup 键由 llround(v*100) 量化改为位模式精确键（仅合并位相同的 box；量化碰撞但并非相同的 box 回归 NMS 的 IoU 裁决）——EN-14-F03 的 timeout 预算转换改 64 位（INT_MAX 不再坍缩为 ~2 s）。

| 编号 | 级别 | 位置 | 状态 | 证据 |
|---|---|---|---|---|
| X-BUILD-01-F02 | P2 | cmake/SicnuTestEnv.cmake:6-11 | already-fixed | 3.22 守卫 + 双入口 `_sicnu_require_test_env_cmake_version()`（:63/:372）fail-closed；test_c1a_w3::X-BUILD-01-F02（source pin）+ test_buildci_swarm_w6b_21 既有行为 pin |
| X-DATA-01-F03 | P2 | src/processing/framework/output_committer.cpp:475-490 | fixed | test_c1_w3::X-DATA-01-F03 + X-EN-04-F12 heal 用例（先红 `REQUIRE( healed )`←reconcile_missing → 修复后绿）：reconcilePublishedImpl 先试 `<stable>.old` 自愈；负控（无 .old → reconcile_missing）不变 |
| X-DATA-01-F11 | P2 | src/processing/framework/output_export.cpp:732-748 | already-fixed | verifyExportedTree 检查 .pgw 伴随文件（ae06ffe6c1）；test_c1a_w3::X-DATA-01-F11 行为级（删 .pgw → 非空错误含 "world file"） |
| X-DATA-01-F12 | P2 | src/processing/framework/output_export.cpp:1246-1250 | already-fixed | 非 resume staging = `.exp-rs-export-<uniqueSuffix>`（5fdae98c7a）；test_c1a_w3::X-DATA-01-F12（source contract：唯一后缀 + resume symlink_status 守卫） |
| X-DOC-01-F05 | P2 | src/agent/harness/harness_error.cpp:295-317 | already-fixed | 单一映射家 cliExitCodeForSessionRefusal（NO_SESSION→2 / SEAMS_UNAVAILABLE→5）；test_harness_error X-DOC-01-F05 用例 |
| X-EN-01-F01 | P2 | src/operators/runtime/tile_inference_engine.cpp:342-352 | fixed | 预算分支改走 failMorphology（不再绕过 → .morph~ + 句柄不再泄漏）；test_c1b_w3::X-EN-01-F01（source contract：`failMorphology(` + InvalidInputData + "raster width" 三连串；修复前 origin/master 该处为裸 throw → pin 红） |
| X-EN-02-F01 | P2 | src/processing/algorithms/sar/sar_complex.cpp:191-200 | already-fixed | 64-bit 网格算术 + INT_MAX 拒绝（49f6b80257）；test_c1a_w3::X-EN-02-F01（source pin；phase-filter 经共享 ComplexBandTileStream 同修） |
| X-EN-02-F05 | P2 | src/operators/rs/rs_zonal_stats_operator.cpp:156-165 | already-fixed | 整数性守卫拒绝分数 band（49f6b80257）；test_c1b_w3::X-EN-02-F05 行为级（bands=[1.9]→typed InvalidParameter；正控 [1,2] 通过） |
| X-EN-02-F06 | P2 | src/operators/rs/rs_feature_select_operator.cpp:162-175 | already-fixed | 整数性守卫（同批次）；test_c1b_w3::X-EN-02-F06 行为级（indices=[1.9]→typed TypeMismatch） |
| X-EN-03-F10 | P3 | gdal_grid.cpp:139-143; gdal_rasterize.cpp:153-157 | not-reproduced | 清单描述上游即截断（仅存 `[已知:R1/150-14 同类新站点]` 指针，缺陷单不可考）；最小复现尝试：HEAD 与审查期基线（c801535631）站点核对 + 全部 10 个 gdal/ogr wrapper 的 EXTRA 处理横向一致、EXTENT/PIXEL_SIZE 校验硬化在位（EN-08-F12 批次）→ 站点无缺陷可复现（DECISIONS D6） |
| X-EN-04-F02 | P2 | src/processing/framework/algorithm_preflight.cpp:107,355 | already-fixed | 双探针分支 `fs::exists(pathFromUtf8(...))`；test_c1a_w3::X-EN-04-F02（source pin 双串） |
| X-EN-04-F03 | P2 | src/cli/data_doctor_commands.cpp:176-178 | already-fixed | `pathFromUtf8(outPath…)`（17f816c091，带编号注释）；test_c1a_w3::X-EN-04-F03（source pin） |
| X-EN-04-F10 | P2 | src/processing/framework/output_retention.cpp:651,789 | already-fixed | coldDir 经 `absolutePathUtf8`+`pathFromUtf8` 全链；test_c1a_w3::X-EN-04-F10（source pin 三串） |
| X-EN-04-F12 | P2 | src/processing/framework/output_committer.cpp:475-490 | fixed | 与 X-DATA-01-F03 同点一修（reconcile 自愈 .old）；test_c1_w3 同名 heal 用例 |
| X-EN-04-F14 | P2 | src/processing/framework/task_center.cpp:5558-5566 | already-fixed | renameReplaceQuiet 单次原子替换（17f816c091，带编号注释）；test_c1a_w3::X-EN-04-F14（source contract：renameReplaceQuiet + Windows fallback 缺席） |
| X-EN-04-F15 | P2 | src/processing/framework/output_catalog.cpp:326-347 | already-fixed | writeFileAtomic 唯一 staging（17f816c091，带编号注释）；test_c1a_w3::X-EN-04-F15 行为级（同 index 二次保存→true、新 reader 读到新内容） |
| X-EN-04-F19 | P2 | src/processing/features/feature_cube.cpp:122-137 | already-fixed | QSaveFile stage+commit（17f816c091，带编号注释）；test_c1a_w3::X-EN-04-F19 + EN-05-F06（source pin） |
| X-EN-04-F21 | P2 | src/operators/rs/rs_mnf_operator.cpp:266-283 | already-fixed | QSaveFile 原子 artifact 写（17f816c091，带编号注释）；test_c1a_w3::X-EN-04-F21（source pin：QSaveFile + cancelWriting + commit） |
| X-EN-04-F25 | P3 | src/processing/framework/output_retention.cpp:575-591,825-880 | already-fixed | 回滚自愈走原子恢复 + rollbackFailed 类型化（同批次，带编号注释）；test_c1a_w3::X-EN-04-F25（source pin） |
| X-EN-05-F01 | P2 | src/processing/framework/task_center.cpp:521-530 | fixed | shutdown() 在引擎关闭前 `setListener({})` 撤下裸-this listener（被放弃 worker 迟到记录不再打进已析构中心）；test_c2_w3::X-EN-05-F01 行为级（shutdown 后装测试 listener → 释放卡死 executor → 迟到记录投递到新 listener；修复前旧 listener 消费记录） |
| X-EN-05-F02 | P2 | src/cli/cli_commands.cpp（runBounded/PT_RESTART/PT_REVOKE） | fixed | ScopedBoundedProbe 全生命周期计数（含 detach 尾段）+ 两处 unload 前排水 30 s；超时则跳过 unload 并如实判 PT_RESTART/PT_REVOKE 失败；test_c1a_w3::X-EN-05-F02 + X-UI-07-F04（source contract：计数器 + 两处排水 + SKIPPED 判负）；无插件 kit 无法驱动端到端（注明） |
| X-EN-05-F10 | P2 | src/teaching_admin/batch_assessment.cpp:848-866 | already-fixed | try/catch + 串行兜底 + 全 join（79cb150550，带编号注释）；test_c1a_w3::X-EN-05-F10（source pin） |
| X-EN-05-F12 | P3 | src/processing/framework/run_record_store.cpp:196-200 | already-fixed | 锁内复制/锁外调用（7b61e3d92d，带编号注释）；test_c1a_w3::X-EN-05-F12（source pin） |
| X-EN-05-F14 | P3 | src/faultlab/util/canonical_json.cpp:117-140 | already-fixed | atomic 重试 + CAS（6f56fc5650，带编号注释）；test_c1a_w3::X-EN-05-F14（source pin） |
| X-EN-05-F15 | P3 | src/processing/algorithms/spectral_library_scale.cpp:134-147 | already-fixed | 局部 Stats + StatsCopyOut（bac78de879）；test_c1a_w3::X-EN-05-F15（source pin：`Stats *outStats) const`） |
| X-IO-01-F05 | P2 | src/operators/rs/rs_temporal_extract_regions_operator.cpp:55-77 | already-fixed | 有界 read(64MiB+1) + parseBounded(128, 64MiB)（309231de73，带编号注释）；test_c1b_w3::X-IO-01-F05 行为级（65 MiB→"64 MiB" typed；300 深嵌套→typed JSON 错误） |
| X-IO-01-F07 | P2 | src/processing/tools/cli_tool_discovery.cpp:157-176 | already-fixed | 解析失败 qWarning 点名文件 + 256 KiB 上界（309231de73，带编号注释）；test_c1a_w3::X-IO-01-F07（source pin） |
| X-IO-02-F04 | P2 | src/cli/cli_batch_runner.cpp:235-239 | already-fixed | 空 tasks 数组 fail（49f6b80257，带编号注释）；test_cli_batch_manifest::X-IO-02-F04 行为级 + 既有 "empty" 表项 |
| X-IO-02-F05 | P2 | src/processing/framework/schema_validator.cpp:113-121 | already-fixed | minItems/maxItems 基数检查（6e48e84dea，带编号注释）；既有 pin `test_schema_validator::validateParameters enforces array cardinality … (X-IO-02-F05)` 通过 |
| X-IO-02-F08 | P2 | src/processing/providers/qgis_algorithms/algorithms/native/native_clip.h:84-94 | already-fixed | 变换失败→throw QgsProcessingException（309231de73，带编号注释）；test_c1a_w3::X-IO-02-F08（source contract：`refusing to publish a partial clip`） |
| X-UI-07-F04 | P2 | src/cli/cli_commands.cpp（runBounded/unload 两处） | fixed | 与 X-EN-05-F02 同点一修（排水门 + SKIPPED 判负）；test_c1a_w3 同名 pin |
| EN-05-F02 | P2 | src/processing/framework/algorithm_preflight.cpp:455-560 | fixed | preflight 镜像 runtime 阶梯全序：missing_crs(XOR)/axis_orientation/rotation/pixel_size/origin/extent（相对 1e-9）；test_c2_w3::EN-05-F02（先红 orientation 缺席 → 修复后 4 断言全绿）；test_preflight:: 11/11 无回归（含 R10-A/PR-4 语义 CRS 用例） |
| EN-05-F03 | P2 | src/processing/framework/fused_chain.cpp:118-131 | fixed | makeNdviStage 对显式 offset（非数值或 ≠0）拒绝融合→未融合路径按 explicit-param 优先级执行；offset=0/无 offset 仍融合；test_c2_w3::EN-05-F03（先红 stepIds 空 → 修复后绿 + 两正控）；test_fused_chain 直跑 66 断言/4 用例无回归（位等价用例） |
| EN-05-F04 | P2 | src/processing/algorithms/terrain_analysis.cpp:817-842 | already-fixed | 逐像素有效性门 #2094（无 E/W 或 N/S 证据→valid=0）；test_c2_w3::EN-05-F04 行为级（3×3 中心有效/邻域 nodata → 输出 nodata） |
| EN-05-F05 | P2 | src/processing/features/feature_cube.cpp:344-357 | already-fixed | #2759 parseBounded（128 深度钉 + 64 MiB）catch std::exception → typed false；test_c2_w3::EN-05-F05 行为级（300 深嵌套 sidecar → false + "invalid"，无异常逃逸） |
| EN-05-F06 | P2 | src/processing/features/feature_cube.cpp:122-137 | already-fixed | 与 X-EN-04-F19 同点（QSaveFile 失败保留旧 sidecar）；test_c2_w3::EN-05-F06 + test_c1a_w3::X-EN-04-F19（source pin） |
| EN-05-F07 | P2 | src/processing/framework/algorithm_meta_store.cpp:318-352 | already-fixed | 导出经 writeFileAtomic→pathFromUtf8（UTF-8 全链）；test_c2_w3::EN-05-F07（source pin：writeFileAtomic + pathFromUtf8(targetPath)） |
| EN-14-F02 | P2 | src/operators/runtime/device_planner.cpp:120-138 | fixed | capacity 未强制（0）时 projected > INT_MAX → typed 拒绝（账本不再 int 回绕；拒绝路径恢复先前预留）；test_c3_w3::EN-14-F02（先红：第二次 INT_MAX 被吞 + 账本变负 → 修复后绿：typed 拒绝 + INT_MAX 占满后任何正预留被拒 + 精确释放）；test_device_planner 直跑 87 断言/11 用例无回归 |
| EN-14-F03 | P2 | src/operators/runtime/http_provider.cpp:185-193 | fixed | 预算换算 64-bit + int 顶夹取（INT_MAX 不再溢出为 ~2 s）；test_provider_http EN-14-F03 行为级（延时 2.5 s 响应在 INT_MAX 预算下到达；修复前算术坍缩为 2 s 必超时——红证据为 origin/master 溢出式）；test_provider_http 全套 10/10 无回归 |
| EN-14-F04 | P2 | src/operators/rs/rs_zonal_stats_operator.cpp:154-165 | already-fixed | 同 X-EN-02-F05 整数性守卫；test_c1b_w3 同名用例（用例名同时携带两清单编号） |
| EN-14-F05 | P2 | src/operators/runtime/detection_postprocess.cpp:230-250 | fixed | exact-dedup 键改位模式精确键（-0.0f 归一；非有限/越界仍拒）；量化碰撞不再误并；test_c3_w3::EN-14-F05（先红 2 box 并 1 → 修复后 2 box 存活 + 位等仍并 1）；test_detection_nms_10 / test_r15_C_detection_decode 全绿无回归 |
| EN-14-F06 | P3 | src/operators/runtime/inference_plan.{h,cpp} | already-fixed | fedChannels/batchWorkingSetMiB 按 R31-T01 WP17 与引擎同一准入口径计算并序列化（准入权威单一归属引擎 estimateExecution 的 long-double fed-channels 数学）；test_c3_w3::EN-14-F06（source contract 双侧） |
| EN-14-F07 | P3 | src/operators/runtime/http_provider.cpp:403-425 | already-fixed | R30-T02 loadContractIdentity 钉 url(+userinfo 指纹)/timeout/max_body；test_c3_w3::EN-14-F07（source contract） |

> 本 wave 共 43 行（上表）；测试目标新增 `test_c1_w3` / `test_c1a_w3` / `test_c1b_w3` / `test_c2_w3` / `test_c3_w3`，既有目标新增用例 `test_harness_error`(X-DOC-01-F05)、`test_cli_batch_manifest`(X-IO-02-F04)、`test_provider_http`(EN-14-F03)。

## wave 4 · #3050 / #3051 未经编译合入的落地验证与修复（`landing-verify-uncompiled-merges-202701`）

> **范围**：2027-01-01 20:46 / 21:06 合入的 #3050（真实 diff 153 文件——GitHub files API 在 100 处截断）与 #3051（4 文件）的落地验证。合并前基点 `96a3e27ff^1` = `bf9990b1`（空构建树 configure exit 0、基点闭包构建 exit 0——合入前主干是绿的）。逐条证据在 `.planning/landing-verify-uncompiled-merges-202701/EVIDENCE.md`。
> **复验命令**：受影响目标 = `python3 scripts/dev/affected_targets.py --since 96a3e27ff^1 --build .build/linux-dev`（终版 137 个）；构建 `cmake --build --preset linux-dev --target <133> -- -j2`（exit 0）；测试逐目标 `ctest -N -R '<用例名交替>'` + 定向运行（49 个测试目标全部裁决，见 EVIDENCE R3 终表 + R3 补充：**45 pass · 2 fixed · 2 assertion-updated · 0 baseline-red · 0 timeout**）。
> **附带发现**：#3050 正文自称"没有新增或修改任何测试"，真实 diff 含 **12 个测试源文件（+255 行）**——这批测试自身也是未经编译/运行即合入的；其中 2 个在其自身并入时即红（下表 Sentinel-3 与 mcp 探针两行）。

| 项 | 现象 | 根因 | 状态 | 修复 |
|---|---|---|---|---|
| slots 宏冲突 ×2 TU | `raster_calculator.cpp:162` / `band_math_algorithm.cpp:148`：`std::vector<BandSlot> slots;` → "没有声明任何东西 [-fpermissive]" 级联 3 错误 ×2 | 局部变量名 `slots` 被 Qt `slots` 宏（展开为空）擦除；#3050 新代码从未编译 | fixed（`3d67e4c61d`） | 变量重命名 `bandSlots`（行为零变化） |
| Sentinel-3 元数据 | `test_io_product_registry::Sentinel-3 SAFE, DIMAP and VIIRS…`：platform/SENTINEL-3、sensor/SENTINEL-3、level/''（期望 SENTINEL-3A/OLCI/L1） | `Sentinel3Adapter::enumerate` 把 xfdumanifest.xml 路径传给 readSentinel3，而元数据从**包名**派生——manifest 文件名不含这些字段 | fixed（`c68daabd0f`） | 改传包根 `root`；11/11 绿 |
| mcp overflow probe 竞态 | `test_mcp_http_network_posture::per-origin connection slots…` 3/3 确定性红（bf9990b1 3/3 绿；半分定位 #3050） | #3050 把 overflowProbe 从内核级 POSIX socket 改写为 QTcpSocket（"MSVC 可移植"），重新引入该测试注释明示规避的事件序竞态；不在 #3050 正文任何意图内 | fixed（`c68daabd0f`，还原 96a3e27ff^1 逐字版本） | 11/11 绿 |
| W4-47 band-math 源钉失效 | `test_processing_swarm_w4_47` 红：needle `loadedBands` 在 HEAD 0 命中 | #3050 用 BandSlot 向量替换计数器而未更新 #3023 的源码钉 | assertion-updated（同 `c68daabd0f`） | needle → `loaded.insert( bandIndex )` + `allReferencedPresent`（同一"先失败不静默"契约的新家）；16/16 绿 |
| 翻译门禁主干即红 | `check_translation_freshness.py` exit 1（21 问题：3 stale + 18 新未翻译） | #3036/#3043 起累积的 37 条 tr() 串未进 .ts（checker 对 stale 仅 WARN） | fixed（`7491ded9c5` + canonical `-no-obsolete` sweep） | lupdate 再生成 + 37 条 zh_CN 填译；checker exit 0；`test_i18n` 3/3 绿 |
| 分层标签漂移 | 187 条登记显式 `TIMEOUT ≥ 300` 却落默认 FAST（SLOW = minutes-scale 的词表被违反） | 历次登记只写 TIMEOUT 未写 LABELS | fixed（`876f565f6d` + `99860ca9e7` + `a32c32865e`） | 184 字面 + 2 helper/参数化（w2_r6、w4 循环 ×23）+ 1 set_tests_properties 别名（platform_tier ×5）补/改 `LABELS SLOW`；行级审计 252 处显式 TIMEOUT≥300 残留 0 |

> 门禁自举（防复发）：`scripts/dev/affected_targets.py`（改动文件 → compile_commands.json file→output→目标名；头文件经 `ninja -t deps` 反查；新注册测试目标经 CMake 文本兜底；派生失败 → 门禁构建步 FAIL，绝不静默回退默认清单——这正是放行 #3050/#3051 的洞）。拦截实验：故意编不过的测试目标在无 `--targets` 时被派生进构建并使门禁 exit 1；`compile_commands.json` 不可读时构建步 FAIL 且带原因。单测 `tests/test_affected_targets.py`（14 例）+ 门禁语义自测扩展（29 例）。本 wave 共 6 行（上表）。复核轮修正：集合 S 经三次勘误定版 157 文件 / 137 目标（GitHub files API 在 100 处截断；真实 diff 含 12 个测试源文件 +255 行——与 #3050 正文"没有新增或修改任何测试"矛盾）。

## 主干认证 2027-01

> track `zcode/master-full-suite-certification-202701`（worktree `../exp-rs-master-full-suite-certification-202701`）。基点 `origin/master` = `5dcd616996`（2027-01-01；GOAL 文基线 `6d6d8ddb9` 后 +4：#3052、#3053）。**未使用 CI，验收全部来自本地命令**（`.planning/master-full-suite-certification-202701/EVIDENCE.md`）。

### 构建与发现期

- 空构建树 `cmake --preset linux-dev` exit 0（5:09）；`cmake --build --preset linux-dev` 探针 exit 1（37:07）：唯一天败 TU `raster_calculator.cpp`（Qt `slots` 宏吞变量名，由 #3050 `90181ed25c` 引入；同批 01 已写同款修复）。按用户「继续」指示在 track 分支逐字复用 01 同款两 TU 修复（`slots`→`bandSlots`，raster_calculator.cpp + band_math_algorithm.cpp）→ 续跑构建 exit 0（1:30:37；累计 127.7 min ≤ 180 min 包线）。#3054 合入后 master 已含同款 rename。
- 发现期：13,665 用例、`_NOT_BUILT` 0、重名 1 对（`Stage vocabulary is closed` ×2：test_context_checkpoint / test_recipe_validator 缺 `TEST_PREFIX`）→ `fixed-registration` 补前缀 → 重名 0；标签 FAST 13,509 / SLOW 118 / LONG_RUN 5 / tier=platform 6；快速套件人口 13,536（68 块）。
- rebase 序列：`579f062b28`（#3054/#3055/#3056）→ 复证运行期间 master 前进到 `72375aab77`（#3057 01 track 合入 + #3058 mcp-http track 合入）→ 终态 rebase；每次 rebase 后增量重建 exit 0（26:37 / 23:17）。

### 认证运行 #1（独占，基点 `5dcd616996` + track 提交）

`python3 scripts/dev/run_fast_suite.py`（68 块，`-j1`）：**13,536 total / 13,459 passed / 37 failed / 40 skipped / 0 not run**；0 killed；5735.7 s（95.6 min）；独占（运行前 `pgrep ctest/ninja/cmake` 全空；运行后 ctest 空，ninja/cmake 命中经 `/proc/<pid>/cwd` 核实属另一 track worktree、不在本树）；名单 vs 实名 68 块 **0 错位 / 0 缺失 / 0 泄漏**（独立核验脚本，problems=0）。

37 条失败处置（全文清单：`.planning/master-full-suite-certification-202701/BASELINE.md`；逐条：PR_BODY）：

| 处置 | 条数 | 条目 |
| --- | --- | --- |
| closed-as-passing | 8 | 簇 A 7 条 SIGSEGV（`agent_tool_catalog.cpp.o` 构建产物单字节翻转 `48 89 d6`→`58 89 d6`：`mov %rdx,%rsi` 变 `pop %rax`+32 位截断；重编+relink 后 7/7 通过）；#37 base-drift（rebase 后通过） |
| flaky-contained | 1 | #13 EN-20-F11（认证时宿主加载超 8 MiB slack；隔离 5/5 + 整二进制 5/5 通过，`.build/logs/flaky-en20f11-5x5.txt`；源码零改动） |
| fixed-test | 20 | 簇 B 6 条 mission runtime（#3053 新契约 "empty project XML does not adopt .last-good"：改传非空 doc + 每测试空 doc 钉 + 新增 1 用例）；#1 io_products（#3050 Sentinel-3 识别）；#3 range cache 界 4→5 块（#3050 块整存）；#5 fabric prefetch（夹具 blockSize=4096 + 预算 oracle）；#18 geometric（#3052 `envelope(trustworthy,…)`）；#19 scheduler allowlist（4 文件补入）；#20 chunked parity（#3050 `resumeStateBase` 强制 Resumable）；#25 result_open 钉（#3053 带守卫 lambda）；#26/#27 OPS-R1-2（#3050 staged create → `FileNotWritable`）；#28–31 already_published（#3050 默认 Pipeline → 显式 `executionMode="resumable"`）；#34 spectral curves（#3050/UI3-01-F12 NaN） |
| fixed-source | 2 | #24 `referenceInputSchemaProps` `refs` schema 补 `"items":{"type":"array"}`（嵌套数组被 registry 校验器拒）；#4 `mirror.cpp` `g_verifiedChunks` 键改纳秒 mtime（同秒同尺寸篡改绕过 sha256 复验） |
| fixed-fixture | 1 | #12 gdal_null_band `/vsimem`→`QTemporaryDir`（#3050 staged create 不支持 /vsimem） |
| fixed-derived | 2 | #15/#21 census snapshot 再生成（`contract_inventory --census-out`，197 条，`--census-check` exit 0） |
| deferred-owned-by-3057 | 3 | #2 test_io_product_registry（Sentinel-3 platform）、#8 test_mcp_http_network_posture、#35 test_processing_swarm_w4_47（均落在 #3057 文件；#3057 随后合入） |

突变检查：10 项（M1–M9b），每条 fixed-test 均有"源码临时回退/突变 → 测试失败 → 还原 → 通过"记录（EVIDENCE「突变检查记录」）。定向复证：处置后 37 条选择（`ctest -N -R` = 37 匹配）→ 34/37 通过（剩 3 条 deferred-3057）。

### 复证全量 #2（独占，基点 `579f062b28` + track 提交）

**13,557 total / 13,509 passed / 8 failed / 40 skipped / 0 not run**；0 killed；5452.8 s（90.9 min）；独占（前后 pgrep 全空）。8 条失败：
- 3 条 deferred-3057（#2/#8/#35——#3057 随后合入）。
- `D8 drift: derived sidecar fields match live descriptors` + `knowledge_drift::knowledge pages document only schema-declared parameters (#2317)`（2 条）：#24 schema 修复后的机械派生漂移 → `capability_knowledge_tool gen-meta`（157 sidecars，9 变更）+ `gen-pages`（3 页）再生成（fixed-derived）。
- `Classification: merge rollback keeps class definitions (source contract, #1746)`：#3056 新增 `Post-processing failed: … is not a valid layer` 消息使 `indexOf("Post-processing failed:")` 取到新消息处（距 pending merge 1690）；钉精确到失败分支消息 `Post-processing failed: %1`（fixed-test；距离 434 < 600）。
- `environment stamping is structural and the target-scan finaliser stays last`：#3055 的 `test_raster_histogram_page` 注册追加在 finaliser 后；master 已由 `d9bb0d257b`（mcp-http track out-of-scope）修正 → rebase 后自愈（closed-as-passing）。
- `r23_e_merge_registration_integrity`：复证运行期间 master 前进（#3057 新增 `test_affected_targets`、#3058 新增 `test_mcp_http_headless_execution`）→ base-drift；rebase 后通过（closed-as-passing）。

### 终态（`72375aab77`）与后续起点

终态 rebase `72375aab77` 后增量重建 exit 0（23:17.58）；定向复验 41 条选择（37 原失败 + 4 条复证新红；`ctest -N -R` = 41 匹配）→ **41/41 通过（100%，158.99 s）**。本 track 全量快速套件已用满两次（认证 #1 + 复证 #2），按 GOAL 不再做第三次全量。

**此后各 track 的已知红权威起点**：终态 `origin/master` = `72375aab77` 上仅做了 41 条定向复验（37 原失败 + 4 复证新红，41/41 通过），**未在终态跑全量**（本 track 全量上限两次已用满）；最近一次全量在 `579f062b28`（复证 #2：13,557 / 13,509 passed / 8 failed / 40 skipped / 0 not run，其中 8 条已全部处置/归属）。注意 cert1 基点 `5dcd616996` 早于运行时 master（#3054/#3055/#3056 已先合入 `579f062b28`）——#37 的 base-drift 由此而来，已被 rebase+复证覆盖。
