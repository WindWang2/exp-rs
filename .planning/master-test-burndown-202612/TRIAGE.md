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


## #2883 合并后重和解（batch 17-18, 2026-12-26）

并行 PR `#2883`（Antigravity, 全量快速套件余留清零）与本战役**收敛重复修复**——
双方独立实破同一批根因：benchmark `#2785` 计数（对方语义更优：矩阵轴不掺
幽灵类）、output_export split 死分支、wms_provider 置空抢先、cli needs-value、
threaded loopback fixture（连 `#2846` QWaitCondition 归因都一致）、experiment
debugger 死守卫、r31 系列。合并策略：冲突面全取对方（master 权威），独有
价值存活：kmeans attempts 3→10（对方未触碰实现）、gdal_errors CWD 修复、
cbers B5-B8 领域裁决、crypto shim 死代码删除（对方仅退役 target）。

**合并态验证全绿**（offscreen, 12552 目标全量构建后）：
experiment_debugger 575/64、benchmark_r4 57/8、remote_probe 24/2、r31_t02
255/5、r31_t01 22/1、r35_t04 321/14、cn_product_fixtures 282/3、
runtime_pool_recovery 221/15、wiring_drift 85/12、gdal_errors 15/8、
cli_outputs_crypto 端到端全绿。rs:infer 单败为 `SICNU_SOURCE_DIR` 环境
变量假阳性（手动调用缺 ctest harness 注入），带变量重跑 28/1 绿。

**batch 18 增量**：macOS Tier-3 编译修复——`output_crypto.cpp` getentropy()
仅引 `<unistd.h>`，macOS 独占 `<sys/random.h>` 声明（master 预存缺陷，
`#2883` CI 实证）。上节"残余深水"1-4 项全部由 `#2883` 覆盖关闭；
唯一杂交事故为 test_experiment_debugger 测试体拼接不连贯，已整体取
`#2883` 连贯版。

**战役终态**：94 基线 = 修复实证 ~30 + `#2883` 收敛覆盖 ~40 + 核销候选
~24。剩余闸门：新鲜 master CI（核销确认）+ macOS leg（batch 18 修复
待 CI 实证）。

## 2026-12-26 深审 issue 战役段（第二波）

### 单点 issue：全部清零
#2884-#2915 区间全部 CLOSED（含并行流 #2916 收敛合并）。#2862 jsoncpp 已闭：
8 个无 pin 站点迁移 parseBounded，其余 30+ 站点实证已 pin stackLimit 合规。

### Ledger shard 处置账目
| shard | 总量 | 已处置 | 状态 |
|---|---|---|---|
| #2856 support | 7 | 7（5修+2已愈核实） | **CLOSED** |
| #2858 vendored | 26 | 15（12修+3已愈） | OPEN，剩 11（深上游/策略裁决类） |
| #2855 agent core | 26 | 8 修 | OPEN，剩 18（并发架构/契约深修） |
| #2857 app | 28 | 抽样 4 中 3 已愈——已修比例高，待全量核 | OPEN |
| #2854 engine | 463 | 未启动 | OPEN |
| #2859 tests | 191 | 前 test-debt 战役已大部处理（#2880） | OPEN 待核销 |
| #2860 xcut | 125 | 未启动 | OPEN |
| #2861 索引 | - | meta | OPEN |

### 关键观察
1. **已修比例高**：抽样显示 ledger 条目相当比例已被各前序战役治愈（support 2/7、vendored 3/15、app 3/4 抽样）——实际剩余质量远小于名义条数。
2. **并行流收敛 ×2**：#2883、#2916 两波同题并行实现均已合入 master 并 reconciled——合并策略=master 优先+独占修复重放，全部验证存活。
3. 修复模式分布：oracle 跟踪刻意演进 > 真生产缺陷 ≈ 加固碰撞。

### 剩余高价值线索
- vendored 残 11：zip 炸弹尺寸策略需裁决、vectortile 拖放契约、饼图 NaN 类别等
- agent 残 18：diagnose_run 并发 race、mtime digest TOCTOU、GUI 线程重 IO 架构项
- engine 463 未勘探——建议按文件热度分批
