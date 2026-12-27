# BASELINE — master-residual-deep-water-202612

- captured: 2026-12-26 晚（本地时间）；`origin/master` = `8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`
- `git log --oneline 8e5b6a368..origin/master` → **空**（基线自 GOAL 捕获以来零漂移）
- `gh auth status` → OK（WindWang2）；API 偶发 TLS timeout/EOF，重试后成功（GOAL 预案内）
- **时点说明**：到「定向复现」为止的各节是 2026-12-26 裁决时点（#2883 合入前）的快照，原样保留；#2883 合入后的重基线、#2882 的现状与重验结果见文末 **「B. 重基线」**。现状以 `docs/development/master-residuals.md` 为准。

## 开放 PR 清单（执行时点实测）

| PR | branch | author | head | created | files | title |
| --- | --- | --- | --- | --- | --- | --- |
| #2882 | zcode/master-test-burndown-202612 | WindWang2（Devin 生成） | `ac436ba469` | 11:30Z | 29（GOAL 快照时 22） | fix: master 测试烧平批次 1-2（27/94 失败处置） |
| #2883 | zcode/foundation-fast-suite-green-202612c | WindWang2 | `03d14188ea` | 14:50Z | 57 | test: 全量快速套件余留 54 条清零 + 上游回归与语义裁决（#2865） |

**与 GOAL 基线的漂移**：GOAL 记录 open PRs = 1 且 `-202612c` "启动后无 PR"；执行时 `-202612c` 已建出 #2883（14:50Z），且 #2882 扩容（22 → 29 文件，新增 `src/cli/outputs_crypto_commands.{h,cpp}`、`tests/test_rs_operators.cpp`、`tests/test_project_context_remote_probe.cpp`、`tests/cli_outputs_crypto.py`、`tests/test_gdal_errors.cpp` 等）。

## OWNED_BY_OPEN_PR

### #2882 全量 29 文件

```
.gitignore
.planning/master-test-burndown-202612/TRIAGE.md
src/cli/cli_commands.cpp
src/cli/outputs_crypto_commands.cpp        ← R1 shim 本体（整块退役）
src/cli/outputs_crypto_commands.h          ← R1
src/experiment/benchmark_runner.cpp        ← R6（truthLabelSet 读法）
src/experiment/debugger/first_divergence.cpp ← R2（守卫改动）
src/processing/framework/output_export.cpp
src/providers/wms/qgswmsprovider.cpp       ← R8（删整段 malformed-TMS 块）
tests/CMakeLists.txt                       ← R1 shim target 删除 + test_mcp_http_bridge AUTOMOC ON
tests/cli_outputs_crypto.py                ← R1（改打真 CLI）
tests/surface_diff_snapshot.json
tests/test_cn_products.cpp
tests/test_conversation_fork_export.cpp
tests/test_conversation_list.cpp
tests/test_experiment_debugger.cpp         ← R2（Slice D 期 "equivalent"）
tests/test_gdal_errors.cpp
tests/test_geospatial_swarm_p2_probe.cpp
tests/test_geospatial_swarm_w4_33.cpp
tests/test_io_remote_range.cpp
tests/test_mixed_swarm_w4_23.cpp
tests/test_mixed_swarm_w4_38.cpp
tests/test_platform7_library.cpp
tests/test_project_context_remote_probe.cpp ← R3（仅 opt-in，case2 未修）
tests/test_r31_t01_model_identity.cpp      ← R4（定向 release 打 sessionB 读法）
tests/test_r35_t04_resume_store.cpp
tests/test_rs_operators.cpp                ← （PPI/NBR，未触 kmeans）
tests/test_runtime_pool_recovery_r5.cpp
tests/test_scripts_ocr_p1_2796.cpp
```

### #2883 与本 Mission 交集（全量 57 文件中的相关子集）

```
src/cli/cli_commands.cpp                          ← WFC-3
src/experiment/benchmark_runner.cpp               ← R6（truth-only 词表 D-010）
src/experiment/debugger/first_divergence.cpp      ← R2（incomplete 分支重构 #2786）
src/geospatial/remote/http_fetch.cpp / offline_gate.{h,cpp}   ← （R3 邻域）
src/providers/wms/qgswmsprovider.cpp              ← R8（保留块、删置空行）
tests/CMakeLists.txt
tests/cli_outputs_crypto.py
tests/fixtures/cn_products/golden/cbers4_mux_inpe.json  ← R7（B1–B4 → B5–B8）
tests/test_cn_products.cpp
tests/test_experiment_debugger.cpp                ← R2（Slice D 改 digest-less 期 "incomplete"）
tests/test_project_context_remote_probe.cpp       ← R3（LoopbackWmsServer 线程化 + static-init opt-in）
tests/test_r31_t01_model_identity.cpp             ← R4（providerTraits 权威读法）
tests/test_rs_operators.cpp                       ← R5（kmeans fixture 4→8 点 + 精确 oracle）
tests/test_platform7_library.cpp
（其余 43 文件与本 Mission 无交集：agent/gui/processing/swarm 族等）
```

## 作战图 TRIAGE.md 全文（自 `gh pr diff 2882` 新增文件提取，逐字）

```markdown
# Master 测试烧平作战图（94 失败 / 基线 33dbcba457 CI 12-25）

## A. 已修待核销（hotfix #2881 + 本分支首笔）
- #452/#453 adversarial_m3、#8004 atomic_fs_caller_contract — #2881 journal 语义修复
- #2994-3001 GdalErrorHandler ×5 — 本分支 qtemporarydir fixture 修复（待编译验证）

## B. 派生数据漂移门禁（~19，机械再生成）
#5349 lab docs / #7174 help phantom / #7190 contract snapshot / #7544 artifacts drift /
#7573-7575 build wiring ×3 / #7893 shell help / #7898 ref pages / #8145 D8 sidecar /
#8710 scheduler allowlist / #8984+#9005 contract snapshots / #9140 mission surfaces /
#9754 labs compile / schema_drift_scan / test_i18n_string_audit / test_xui02_theme /
environment stamping / test_buildci_w6b_55 tier labels / #6560 QSS
→ playbook: docs/development/derived-data.md（生成器再生成，禁手改；顺序依赖在档）
→ 大部分需构建产物（sicnu_geo_rs_cli / contract_inventory / 测试二进制）

## C. runtime_pool_recovery_r5 ×12 — 进程恢复时序族
疑似本战役进程组 containment 改动改变恢复行为。需实证复现后逐案归因。

## D. 本战役行为变更的契约回潮（高度疑似，逐条 adjudicate）
- #5506 WMS redirect — 疑 F13 跳数上限改变测试期望
- #5504 WMTS TileMatrixSet — 疑 X-EN-06 簇
- #5510/5511 presigned signature governance — 疑 F12 凭据剥离过界（剥了该保留的签名?）
- #4697 PPI NoData / #4707 spectral dup bands / #4720 kmeans scale — 疑数值守卫过严拒绝合法输入
- test_operators recode palette / test_output_export split non-native — 同上
- test_geospatial probe ×2 / test_io probe — 疑凭据/私网守卫链
- WFC-3 CLI flags — 疑 #2878 接线改动

## E. 语义深水（需裁决级分析）
- EXP-4 ignoreLabels：#2785 未匹配可评估行计错误 vs EXP-4 预测侧忽略豁免整行——契约两读
- classification promotion ×4 / Slice C/D digest ×2 / r31_t02 checkpoint / r32_t05_dock ×2
- #2270/2271 provider typed errors / session journal strict / r18B live worker
- #6189 ProjectContext probe / test_catch_forwarding / python_sdk_unit / r27_t03

## F. 环境敏感（预存张力，可能 wontfix-environment）
- io_range_cache ×3 / io_remote_range — 私网守卫 vs 测试 harness（战役内已证预存）
- #5924 cn_fixtures golden / #5884 cn_products registry — 待实证

## 执行顺序
1. 构建完成后批量重跑全 94 → 核销 A + 确认真实残余（预期合并已灭部分）
2. B 族按 playbook 再生成（最高密度机械修复）
3. D 族逐条：diff 测试期望 vs 战役行为变更意图——测试更新或修复收敛，逐案记录
4. C 族实证复现归因
5. E 族深水逐案

## 实证重跑结果（test-debt 树≈master 内容，12-26）

### 本地全绿（核销候选，待新鲜 CI 确认）
- adversarial_m3 382/6 ✅（hotfix 生效）
- wms_redirect_ocr_p1_2844 20/3 ✅（#5506 环境性或已愈）
- governance_ocr_p1_2849 16/2 ✅（#5510/5511）
- agent_swarm_w4_13 92/15 ✅（session journal strict）
- cli_batch_manifest 129/12 ✅（#6766）

### 已修复并验证
- r35_t04_resume_store 321/14 ✅（runKey 命名空间测试陈旧，batch1 提交）
- runtime_pool_recovery SIGKILL 单例 ✅（#2838 env whitelist 阻断 fixture 变量；inherit opt-in 修复，全族验证中）

### 实证为真待修
- EXP-4 ignoreLabels（语义深水：#2785 vs EXP-4 契约两读，已分析待裁决）
- output_export_ocr_p1_2834 ×3 / experiment_debugger Slice C/D ×2 / wms_provider_2781 ×1
- surface_snapshot ×3（rs:ace schema 漂移——按 playbook 再生成+diff 审查，待构建产物）
- test_operators_swarm_p2_misc / geospatial_p2_probe / geospatial_w4_33（二进制空输出——待查构建或崩溃）

## 收官验证（batch2 后）
- runtime_pool_recovery_r5 全族 221/15 ✅（12 连败一根因：#2838 env whitelist）
- output_export_ocr_p1_2834 28/1 ✅（合并残留双守卫死代码）
- WFC-3 hash-budget+bytes 双站 ✅


## 批次 3 实证波（光谱/wms/swarm/benchmark/promotion）

### 已修复并推送
- **PPI sentinel（#4697）**：fixture 本质零方差与 `#2370` 正当守卫冲突——fixture 引入微方差 [9.9,10.1]，断言收紧为分量区间证明。实证绿
- **NBR 4-band degenerate（#4707）**：解析器刻意重设计（positionalFallbackBand 注释：无槽位返回 0 强制声明，clamp 是退化比率陷阱），测试 oracle 更新至 out-of-range。实证绿
- **wms_provider_ocr_p1_2781**：前置守卫将空 tileMatrixSet 置 null 使通用错误抢先、typed #2781 分支成死代码——删前置置空。实证绿

### 已归因待修（移交线索）
- **kmeans scale（#4720，test_rs_operators.cpp:4718）**：zs 分组未旋转 = z-scoring 未生效。算子侧 scaler.fit+transform+cfg.scaler 三件套齐全（rs_kmeans_operator.cpp:344-370），断点在 pipeline 预测路径是否应用 cfg.scaler——查 rs_classification_pipeline.cpp tile 预测段
- **promotion ×4（test_platform7_library）**：全部 `promoted.has_value()==false`——promoter 系统性拒绝。强嫌疑：战役 dataset_store F13 fail-closed 波及 schema 探测。查 sample_promotion.cpp 拒绝路径
- **benchmark_r4（#1582 家族，与 EXP-4 同根）**：predictions_with_unknown_predicted_label 计 0（应 1）、matched 计 2（应 1）、unmatched_truth 计 3（应 4）——#2785 计数逻辑在全家族系统性失真。与 EXP-4 ignoreLabels 语义深水同一裁决点
- **mixed_w4_23**：source-pin 测试找 "Json::CharReaderBuilder"——战役 JSON 迁移（nlohmann/sicnu::jsonio）后 oracle 陈旧。pin 更新至新原语
- **mixed_w4_38**：source-pin 找 `required.push_back("interference")`——schema 构造风格演进。同上
- **r31_t01**：cachedSessionCount 2 vs 1 + directed reload 身份未换——模型注册表真回归嫌疑（归因到 modularize-project 合并流？）

### 方法论教训
- 审计/测试陈旧率高：多族 oracle 指向已被刻意重设计的行为（resolver、zero-variance），核销 = oracle 更新非生产修复
- 实证树快速通道价值持续：test_rs_operators 大二进制构建 ~10min 一波


## 批次 4/5 与派生数据核销波

### 已修复推送
- **mixed_w4_23/38 source-pin**：oracle 跟踪刻意重设计（parseBounded 原语 #2862、interference 非 schema-required #2771）——实证绿 106/12 + 75/4
- **promotion ×4**：`#2865` 刻意加固要求 ModelAssisted 注记带非空 generation_config——fixture 陈旧，补 promotion pipeline 参数为诚实配置。**单 fixture 修复治愈全部 4 例**，311 断言/19 例绿

### 重大核销：派生数据族全 FRESH
合并后 master 本地全量检查：`scientific-recipes/algorithm-meta/contract-snapshots/help-surface/labs-docs` 等**全部 FRESH**。旧基线 ~19 个派生漂移门禁失败系 pre-merge 漂移，`#2877` 再同步已治愈——待新鲜 CI 确认即可核销。注意 checker 的 "family shrank/unlistable" 报告在构建树过渡态下可瞬态假阳性，重跑即消。

### kmeans scale（#4720）调查排除清单
- ✅ scaler.fit/transform 实现正确（population std，kMinStd 兜底）
- ✅ pipeline tile 预测应用 cfg.scaler（rs_classification_pipeline.cpp:1211）
- ✅ maxSamples=0 语义 = 全像素
- ❓ 残余嫌疑：cv::kmeans 迭代+even-row 确定性 seeding 的局部最优——z 空间全局最优 {A,C}/{B,D} 但 Lloyd 迭代不保证全局。需后端 seeding 轨迹分析，非机械修复


## 批次 6：快照再生 + cn_products oracle

### 已修复推送
- **surface_snapshot ×3**：再生 diff 纯 `#2771` 契约（target 出 required）——合法表面演进，再生即正义。18151 断言/7 例绿
- **cn_products fwhm**：W2b-03 诚实移除伪造 FWHM（公布值实为光谱范围宽度）——oracle 反转为记录缺失。1720 断言/30 例全绿

### 领域裁决待决（移交）
- **cn_fixtures cbers4_mux_inpe**：fixture XML 真实产品编号 bands 1-4，W2b-03 将注册表纠正为官方编号 B5-B8——两者皆"真"但解析契约断裂。架构上 WFI note 已预见此 mismatch（"unresolved ids degrade to unknown, never guesses"）。正确解可能是乘积本地编号→官方 band 的别名解析层，属特性工作非测试修复。需 INPE 文档裁定官方编号真相
- 同族 WFI 编号问题可能连坐


## 实证分拣终波（本地全量构建完成后权威数据）

### 核销候选（本地全绿，待新鲜 CI 确认）
- **test_io_range_cache**：334 断言/39 例全绿——CI 失败疑环境性（私网守卫/harness 张力）
- 派生数据全族（前波结论）：`#2877` 已治愈

### 实证为真待修（按线索充分度排序）
1. **build wiring drift ×3**（test_build_wiring_drift）：
   - embed-companion：`cli_outputs_crypto_shim` 故意自供 CliIO 定义不链 cli_commands.cpp（文档化架构，`#2878` 后真 CLI 已接管 pack/unpack 但 shim 作为 command-body contract 保留）——gate 需原则性豁免或 shim 退役裁决
   - test-TU-includes 与 Q_OBJECT-moc 两项未勘，疑 `#2876` modularize 真漂移
2. **experiment_debugger ×2**：Slice C `#2786` digest-less pipelines 应判 incomplete（gapNamed false）；Slice D `#2787` operator group verdict 同族——比较/裁决逻辑契约断裂
3. **project_context_remote_probe**：WMS 探针 AssetState 7（错误态）vs Ready，structure invalid——与战役 X-EN-06 WMS 改动族（凭据/重定向/缓存）时间交叠，**战役 collateral 嫌疑最高**
4. **test_io_remote_range×1 / geospatial_w4_33×1 / p2_probe×1**：实证复现未勘
5. **r31_t01**：模型注册表 cachedSessionCount 2vs1 + directed reload 身份未换——真回归
6. **kmeans scale**：TRIAGE 前文排除清单，残余嫌疑 cv::kmeans seeding 局部最优
7. **EXP-4/benchmark_r4**：`#2785` 计数语义裁决点（ unmatched 行计错误 vs 预测侧忽略豁免）——契约决策前置
8. **cn_fixtures cbers**：INPE 产品编号 1-4 vs 官方 B5-B8 领域裁决

### 构建树陷阱移交
- 部分测试二进制输出在构建根 `.build/linux-dev/` 而非 `tests/` 子目录（io_range_cache/io_remote_range/geospatial 族）——批跑前用 `fd` 定位


## remote_probe 精确 narrowing（战役外 `#2842/#2846` 交互）

- **已修复**：两例补 `SICNU_REMOTEMAP_ALLOW_PRIVATE=1` opt-in（`#2842` SSRF 守卫刻意阻断 loopback，测试 fixture 正属被拦形态）。第一例（stub fetcher 接线证明）因此转绿——隔离与全量运行均绿
- **残余**：第二例（production path 实况 loopback fetch）从 Error(7) 推进到 **Offline(5)**——过了守卫但 QgsBlockingCapabilitiesFetcher 实况抓取无 HTTP status。排除清单：代理环境无、LoopbackWmsServer fixture 健康、qgsblockingnetworkrequest 近期仅 dead-store 清理、test_network_probe 单元族全绿但**无一例用真 blocking fetcher 打 loopback**——实况抓取路径无单元覆盖。残余嫌疑：`#2846` byte-budget feedback 接线（downloadProgress lambda 取消语义）、Qt setTransferTimeout 与 vendored blocking 实现交互、QgsSettings 代理残留
- **移交建议**：最小复现 = 写一只用真 QgsBlockingCapabilitiesFetcher 打 loopback 的单元测试，在 test_network_probe 里跑——若绿则问题在 ProjectContext 集成路径，若红则 `#2846` 接线本体


## io_remote_range 深 narrowing（强线索移交）

- 失败现象：probe.httpStatus 既非 200 亦非 0；fixture 服务器日志 `[SRV] 404 for path ` ——**路径为空**
- 已排除：ResourceUri::parse/canonical 对 `http://127.0.0.1:PORT/fixture.tif` 完全正确（最小探针实证：kind=4 host/path/query 无误）；循环重定向守卫/probe_remote 逻辑表面正确
- 空路径的含义：请求行出现两个连续空格（`GET  HTTP/1.1`）或 fixture 读到不完整请求头。两个待查方向：(a) httpFetch 内 host-pinning CURLOPT_RESOLVE 与 URL 重写交互（`#2778/#2848` curl 迁移后）；(b) fixture server 的读取在 curl 8.x 分段发送下吞掉首段——若 (b) 则 fixture 本身需 tolerance 修复
- 最小复现资产：`/tmp/uriprobe.cpp` 模式（g++ 直链 libsicnu_geospatial.a）可秒级验证任何 URL 处理假设
- 注：CI 与本地同败 = 真断裂非环境


## 收官状态（批次 7-9 后）

### 本波已推送修复
- batch7：remote_probe 两例 opt-in `#2842` 私网守卫（case1 全绿，case2 过守卫残余 Offline 已 narrowing）
- batch8：p2_probe `#776` 脱敏格式 pin + w4_33 CPL 退役 pin（25 例全绿）
- batch9：**io_remote_range 根因实破**——传输层判别实验证明 probe 健康，oracle 系 CPL 时代遗物：curl 迁移后 probe 发诚实 Range 请求，fixture 正确回 206 而非 200。7 例全绿

### 94 基线最终处置账目
- **修复实证绿**：~30 例（runtime_pool×12、gdal×5、r35×3、output_export×3、adversarial×3、WFC-3、光谱×2、wms_provider、w4_23/38、promotion×4、surface_snapshot×3、cn_products、remote_probe 部分、io_remote_range、p2_probe、w4_33）
- **核销候选**：~24（派生数据全族 ~19 + io_range_cache + wms_redirect 等本地全绿族）
- **残余真失败**：~15 见下

### 残余深水移交（全部有 narrowing）
1. **build wiring drift ×3**：shim 自供给模式需 gate 豁免机制（meta-test 改造+kill-test 连坐，复杂）；另两项（TU-includes/moc）疑 `#2876` modularize 真漂移未勘
2. **experiment_debugger ×2**：`#2786/#2787` verdict 契约（incomplete 判定断裂）
3. **remote_probe case2**：过守卫后实况 fetch Offline——最小复现方案在案（真 fetcher 打 loopback 单元测试）
4. **r31_t01**：模型注册表真回归（cachedSessionCount/身份）
5. **kmeans scale**：cv::kmeans seeding 局部最优深水
6. **EXP-4/benchmark_r4**：`#2785` 计数语义裁决点（需契约决策非编码）
7. **cn_fixtures cbers**：INPE 编号领域裁决
8. **wms_provider_ocr残余？**：已修 typed refusal——新鲜 CI 确认

### 方法论新增
- **判别实验模式**：当测试/fixture/传输三层纠缠时，用最小独立 binary 打正常服务器二分（本次证明传输健康→锁定 oracle）——`g++ 直链 libsicnu_geospatial.a -lcurl -ljsoncpp -lgdal` 秒级构建
- oracle 陈旧率持续高企：本波 4/5 修复为 oracle 跟踪刻意演进而非生产缺陷
```

## #2865 关键记录（`gh issue view 2865 --comments` 摘录）

> 补充第三例（同源：上游语义冲突，与批次工作无关）：
> 3. `test_experiment_benchmark_r4`：`benchmark coverage record names every skip reason` 用例 4 断言失败 —— `matched_samples` 2≠1、`predictions_with_unknown_predicted_label` 0≠1、accuracy 0.333≠0.5。
> **根因分析**：上游 commit `831f8d6006`（同时引入了该测试）在构建 label vocabulary 时将 **prediction 侧标签并入** `labelSet`（benchmark_runner.cpp:380-386）。……两种语义必错其一：若 vocabulary 应含 prediction 并集（sklearn 风格）：测试断言错误；若 unknown-predicted-label 应 skip + 计数（测试固化的契约）：词汇并集逻辑错误。倾向后者（schema 词表不应被模型的臆造类别稀释），但这是语义决策，需要上游仲裁。

> Additional pre-existing failures …: test_r31_t01_model_identity cachedSessionCount 2==1 (2 assertions) …

> 追加预存失败归因 …: test_cn_products gf1_pms `hasFwhmNm` … 与 test_cn_product_fixtures cbers4_mux_inpe.xml B1 band lookup nullptr。两者均属 band registry/fixture 数据不同步领域 …

## 覆盖度矩阵（tripwire 证据；2026-12-26 裁决时点快照，hunk 级明细见 DECISIONS.md D-003/D-005）

| 项 | master 线索（TRIAGE 移交原文） | #2882 | #2883 | 剩余缺口 |
| --- | --- | --- | --- | --- |
| R1a shim embed-companion | gate 需豁免或退役裁决 | **退役**（删 shim 块 + CMakeLists target + 测试打真 CLI）＝GOAL 默认 | **退役（同内容同向）** | 无 |
| R1b test-TU-includes | 疑 #2876 真漂移，未勘 | **修复**（三个 offender 各补 `#include <QJsonValue>`） | **修复（同点位）** | 无（Rule-12 忠实移植实测 offender = 3：test_conversation_fork_export / test_conversation_list / test_scripts_ocr_p1_2796） |
| R1c Q_OBJECT-moc | 疑 #2876 真漂移，未勘 | **修复**（3 个 embedder 补 AUTOMOC ON：test_mcp_http_bridge / test_log_panel / test_r22_workbench_log_tagfilter——对抗审查 Rule-13 全仓普查确认为完备集合） | **修复（同 3 处）** | 无 |
| R2 Slice C #2786 | digest-less → incomplete | 守卫改动（同向） | **重构 incomplete 分支** | 无 |
| R2 Slice D #2787 | operator group verdict | 期 "equivalent"（stamped digests 保留） | 期 "incomplete"（digest-less） | 无（但两 PR 对立，需合并裁决） |
| R3 remote_probe case2 | Offline(5)，真 fetcher 无覆盖 | 仅 opt-in | **LoopbackWmsServer 线程化（根因）+ opt-in** | 无 |
| R4 r31_t01 | cachedSessionCount/身份 | oracle：定向 release 打 sessionB | oracle：providerTraits 组装 | 无（两 PR 读法不同） |
| R5 kmeans scale | cv::kmeans seeding 局部最优 | — | **fixture 重设计 + 精确 oracle** | 无 |
| R6 benchmark 词表 | #2785 语义裁决 | truthLabelSet 修正（宽轴） | **truth-only 词表（D-010 裁决）+ no_overlap 重定义** | ADR 未建（两 PR 均未落 docs/adr） |
| R7 cn_fixtures cbers | INPE 1–4 vs 官方 B5–B8 | — | **golden 更新 B5–B8（oracle 路线）** | 别名解析层未做（读法之一） |
| R8 wms 残余 | typed refusal 已修待复核 | 删整段拒绝块 | 保留块删置空行 | 无（两法互斥，需合并裁决） |

覆盖合计 = **8/8 项全覆盖（≈100%）→ tripwire（GOAL Phase 0 第 3 步）触发 → 停止，写收尾报告，不建 PR**。

## 定向复现（Phase 0 第 6 步，本机构建 @ 8e5b6a368）

环境：worktree `../exp-rs-master-residual-deep-water-202612`，configure `cmake --preset linux-dev` exit 0，构建 `cmake --build --preset linux-dev -j 2 --target <9 目标>` **exit 0**（2026-12-26 23:22 → 12-27 00:1x，`/tmp/goal02/build.log`）。运行：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<family>' -j1`。原始日志 `/tmp/goal02/repro-*.log`。

**注册机制勘误**：`sicnu_add_test` 目标经 `catch_discover_tests(PRE_TEST)` 且 `TEST_PREFIX` 为空 → CTest 用例名为裸 Catch2 名（如 `Slice C: …`），按目标名 `-R 'test_experiment_debugger'` 过滤得 0 匹配（GOAL gate 2 的正则按目标名书写，实际须按用例名/前缀过滤；又一处 GOAL 文本与仓库机制的偏差，同 D-001 preset 名）。

| 项 | 过滤式 | 结果（exit 8 = 有失败） | 失败断言原文（摘要） |
| --- | --- | --- | --- |
| R1 | `'build wiring drift\|wiring oracle rules'` | 12 例 3 红（exit 8），623 s | ① #1014 embed-companion：`embedded outputs_crypto_commands.cpp uses cli_commands.h but its body …`（shim 自供给）② #1015 TU-includes：`test TU uses QJsonValue without including <QJsonValue>：test_scripts_ocr_p1_2796 / test_conversation_fork_export / test_conversation_list`（3 处，与主代理 Rule-12 词法移植逐字一致）③ #1016 Q_OBJECT-moc：`rs_empty_state_widget.cpp touches a Q_OBJECT metaobject but test_log_panel / test_r22_workbench_log_tagfilter has AUTOMOC off…`＋`mcp_http_bridge.cpp … test_mcp_http_bridge`（3 embedder，与对抗审查 Rule-13 普查一致）；其余 9 例含 mutation 契约全绿 |
| R2 | `'Slice C\|Slice D'` | 19 例 2 红 | `test_experiment_debugger.cpp:718: REQUIRE(gapNamed)` → false（#2786）；`:1085: REQUIRE(withProfile->verdict == "incomplete")` 失败（#2787） |
| R3a 单元族 | `'QgisNetworkProbe\|probe refuses\|probe still'` | **11/11 全绿（exit 0）** | 印证 TRIAGE："test_network_probe 单元族全绿但无一例用真 blocking fetcher 打 loopback"——实况路径无单元覆盖 |
| R3b case2 | `'ProjectContext'` | 2 例 1 红 | `test_project_context_remote_probe.cpp:285: CHECK(wmsSnapshot->state() == AssetState::Ready)` → `7 == 2`（Error 态）；`:289 structure valid` → false；layerNames 空。case1（stub 接线证明）绿 |
| R4 | `'R31-T01'` | 1 红 | `test_r31_t01_model_identity.cpp:192: CHECK(registry.cachedSessionCount() == 1)` → `2 == 1`；`:195 CHECK(directedReloadA.get() != reloadA.get())` → 同一指针（身份未换）。**与 http_provider.cpp:411 契约失配的源码级归因见台账 R4** |
| R5 | `'kmeans scale'` | 1 红 | `test_rs_operators.cpp:4708: REQUIRE(zs[1] == zs[3])` → `1.0f == 2.0f`（z 空间分组未旋转——cv::kmeans 局部最优签名） |
| R6 | `'test_experiment_benchmark_r4'` | 8 例 1 红 | `test_experiment_benchmark_r4.cpp:269 matched_samples` → `2 == 1`；`:274 predictions_with_unknown_predicted_label` → `0 == 1`；`:279 unmatched_truth_rows` → `3 == 4`；`:285 OA≠0.5`——与 #2865 评论一逐字吻合 |
| R7 | `'cn_fixtures'` | 3 例 1 红 | `test_cn_product_fixtures.cpp:337: REQUIRE(band != nullptr)` → nullptr（fixture `cbers4_mux_inpe.xml` band `B1`） |
| R8 | `'TileMatrixSet without tile matrices'` | 1 红 | `test_wms_provider_ocr_p1_2781.cpp:81: CHECK(summary.contains("tile matrices"))` → false；actual summary = **"Tile layer or tile matrix set not found"**（通用错误抢先——master 确未修，#2781 typed 分支死代码与 #2883 诊断一致） |

**核销候选检查**：8 项无一"本机通过"——不存在 `closed-as-passing` 项。R3a 的全绿属"单元族本就无该覆盖"而非核销（TRIAGE 原文语义）。

## 移交清单（2026-12-26 时点记录；已被台账「接手清单」取代，保留以供追溯）

1. **#2882 × #2883 五处语义对立**（DECISIONS.md D-005）：两 PR 后合者必须先裁决 R2-SliceD verdict、R6 矩阵轴形状、R8 拒绝块形状、R4 身份读法，并注意 #2882 的 R3 opt-in 不修 case2 根因（Offline 残余）。
2. **R6 ADR 缺口（本 Mission 唯一实质剩余物）**：两 PR 都没有落 `docs/adr/` 台账；#2883 的 D-010 是其 planning 目录内的决策记录。**无论哪个 PR 合入，接手者都应补写 benchmark 词表 ADR 固化 truth-only 语义**（若采 #2883 读法）。ADR 编号实况（Phase 0 `ls docs/adr`）：最高 0218；**0213 撞号**（`0213-run-history-record.md` 与 `0213-session-resilience.md`，AGENTS.md 的 README 映射未覆盖此新增撞号）；**0215、0216 空号**——取号时先补撞号登记或取第一个空号 0215。
3. **R7 读法分歧**：#2883 选"注册表官方编号权威、fixture oracle 更新"；GOAL 默认倾向"别名解析层（未知降级 unknown，绝不猜测）"。若 INPE 官方文档裁决最终可得，别名层仍是更诚实的终态；在此之前 fixture-oracle 路线可接受（TRIAGE 批次 6 已裁决注册表侧 W2b-03 纠正为真）。
4. **合并序建议**：#2883（14:50Z，语义裁决型，覆盖面大）与 #2882（11:30Z，处置账目型）冲突面 ≥ 10 文件（且已见同点位独立修复：R1b 的三处 include 两 PR 各自添加）。无论谁先合，另一方必须 rebase 并按 D-005 逐点裁决，禁止机械取侧。
5. **R3 机制勘误（对 TRIAGE narrowing 的修正）**：master 源码复核（`src/core/network/qgsblockingnetworkrequest.cpp:241-300`）证明主线程 blocking fetch 停在 `authRequestBufferNotEmpty.wait()`（QWaitCondition，不泵主线程事件环；`QEventLoop` 在下载线程内）——主线程 `QTcpServer` 永不 accept，故 Offline。TRIAGE 线索怀疑的 `#2846`（b3d04a206e，仅改 `network_probe.cpp` 字节预算）是**错归因**。#2883 的 fixture 线程化针对的正是真机制。

---

## B. 重基线（#2883 合入后；2026-12-27）

### 事实

- `git fetch origin --prune` → `origin/master` = `343362fdc4`；`8e5b6a3688..origin/master` 含 `9117f5d06d Merge pull request #2883`，其后另有 swarm 修复 PR（#2916、#2954）。241 个文件变更（`src` 172，其中头文件 3）。
- open PRs（`gh pr list --state open`）：**#2882** `zcode/master-test-burndown-202612`；#2917 `zcode/local-gate-green-202612`（GOAL 所指的 01 track，仍未合入）；#2984 `devin/swarm-fix-i18n-zh-cn-context`。
- **#2882 现状**（2026-12-27 读取时点）：`git fetch origin pull/2882/head:refs/remotes/origin/pr-2882` → head `d66d3f01f3`；`git merge-base origin/master origin/pr-2882` = `c1025a7d6b`（在 #2883 合并**之后**）；`git merge-tree --write-tree origin/master origin/pr-2882` → **exit 0（对当前 master 零冲突）**；`git diff origin/master...origin/pr-2882` = 52 文件。**复现提示**：`origin/pr-2882` 是本 track 建的本地临时 ref，不是远端分支，会被 `git fetch --prune` 剪除（实测已被剪除）；接手者请用 `git fetch origin pull/2882/head` 重新取 head，或直接用提交 `d66d3f01f3`。
- 其 reconciliation 自述（`git show origin/pr-2882:.planning/master-test-burndown-202612/TRIAGE.md`「#2883 合并后重和解」节，逐字）：

  > 并行 PR `#2883`（Antigravity, 全量快速套件余留清零）与本战役**收敛重复修复**——双方独立实破同一批根因：benchmark `#2785` 计数（对方语义更优：矩阵轴不掺幽灵类）、output_export split 死分支、wms_provider 置空抢先、cli needs-value、threaded loopback fixture（连 `#2846` QWaitCondition 归因都一致）、experiment debugger 死守卫、r31 系列。合并策略：冲突面全取对方（master 权威），独有价值存活：kmeans attempts 3→10（对方未触碰实现）、gdal_errors CWD 修复、cbers B5-B8 领域裁决、crypto shim 死代码删除（对方仅退役 target）。
  >
  > **合并态验证全绿**（offscreen, 12552 目标全量构建后）：experiment_debugger 575/64、benchmark_r4 57/8、remote_probe 24/2、r31_t02 255/5、r31_t01 22/1、r35_t04 321/14、cn_product_fixtures 282/3、runtime_pool_recovery 221/15、wiring_drift 85/12、gdal_errors 15/8、cli_outputs_crypto 端到端全绿。rs:infer 单败为 `SICNU_SOURCE_DIR` 环境变量假阳性（手动调用缺 ctest harness 注入），带变量重跑 28/1 绿。

  （注：该清单不含 `test_rs_operators`——#2882 的 `attempts=10` 与 #2883 的 8 点夹具叠加后 AG5-1 是否仍绿，由本 track 的判别实验补证，见 D-009。）

### #2882 对 8 项的剩余增量（相对当前 master；取自 `git diff origin/master...origin/pr-2882`）

| 项 | 增量 | 性质 |
| --- | --- | --- |
| R1a | `src/cli/outputs_crypto_commands.cpp` 净删 126 行：`SICNU_CLI_CRYPTO_SHIM` 块（`:375-493`，119 行）+ 块前注释；并改写 `outputs_crypto_commands.h:7` 注释 | 死代码清理（#2883 只删了 CMake target） |
| R2 | `first_divergence.cpp` 入口 5 行注释 | 无逻辑 |
| R5 | `src/analysis/classification/rs_classifier_kmeans.cpp`：`kKMeansAttempts` 3→10 | **生产侧**；注释按旧 4 点夹具论证 |
| R7 | `cbers4_mux_inpe.xml` `<bands>1,2,3,4</bands>`→`5,6,7,8`；golden `declared_band_ids` B1–B4→B5–B8 | 夹具整体对齐官方编号 |
| R1b / R1c / R3 / R4 / R6 / R8 | 无（与 master 相同） | — |

### 重验（B 时点；与 A 同式、逐家族用例名相同）

| 项 | 过滤式 | A `8e5b6a3688` | B `343362fdc4` |
| --- | --- | --- | --- |
| R1 | `'build wiring drift\|wiring oracle rules'` | 12 例 3 红 | **12/12 绿**（613.6 s） |
| R2 | `'Slice C\|Slice D'` | 19 例 2 红 | **19/19 绿** |
| R3a 单元族 | `'QgisNetworkProbe\|probe refuses\|probe still'` | 11/11 绿 | **11/11 绿** |
| R3b | `'ProjectContext'` | 2 例 1 红 | **2/2 绿** |
| R4 | A `'R31-T01'`；B `'R31-T01\|directed unload'`（两式匹配同一例） | 1 红 | **1/1 绿** |
| R5 | `'kmeans scale'` | 1 红 | **1/1 绿** |
| R6 | `'test_experiment_benchmark_r4'` | 8 例 1 红 | **8/8 绿** |
| R7 | `'cn_fixtures'` | 3 例 1 红 | **3/3 绿** |
| R8 | `'TileMatrixSet without tile matrices'` | 1 红 | **1/1 绿** |

R5 判别实验（`kKMeansAttempts` 3 → 10 叠加 8 点夹具）：`RS kmeans` ×2 与 `KMeans` ×4 在 3 / 10 / 还原 3 三组下均全绿（D-009；`REPRO_LOGS.md` B.2）。逐例结果表见 `REPRO_LOGS.md`。

### 与本分支的兼容性

`git merge-tree --write-tree origin/master HEAD` → exit 0；`git merge-tree --write-tree HEAD origin/pr-2882`（即 #2882 head `d66d3f01f3`）→ exit 0。`.gitignore` 白名单块放在 `lab-spec-data-driven` 条目之后（文件中部），与 #2882 的尾部追加零重叠（D-007）。
