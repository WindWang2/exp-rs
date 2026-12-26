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
