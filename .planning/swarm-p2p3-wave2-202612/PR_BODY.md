# fix: OCR 深审 P2/P3 清单 wave 2 —— engine / xcut / agent / app / vendored 分片清偿（封闭清单）

## 概述

五张 OCR 深审 P2/P3 清单（engine #2854 / xcut #2860 / agent #2855 / app #2857 / vendored #2858）的第二波清偿，
按模块分片、封闭清单：`.planning/swarm-p2p3-wave2-202612/lists/shards.tsv` 的 R2–R13 共 **255 条**，
逐条对照当前 master 核实后全部给出封闭处置（fixed 148、already-fixed 71、wontfix-with-reason 18、needs-product-track 13、not-reproduced 5）。`open` 行数 = **0**。
证据逐条见 `.planning/swarm-p2p3-wave2-202612/EVIDENCE.md`（每轮一张处置表 + 运行结果），
无人值守决策见同目录 `DECISIONS.md`，三份独立只读审查见 `REVIEW_LOG.md`。

处置口径（GOAL 规则原文摘要）：`already-fixed` 附 `git log -S` / `rg` 证据；`not-reproduced` 附最小复现尝试；
`wontfix-with-reason` 理由具体到风险大于收益；`needs-product-track` 写明两种读法；写范围外路径（`.github/**`、`pi/**`）
的残留面 wontfix 并注明路由。

## 顶部声明

- **未使用 CI，验收全部来自本地命令**（命令与退出码见 EVIDENCE.md；全程未读取任何远端运行结果或 PR 检查状态）。
- **未处置分片声明（REMAINDER）**：252 条（src/processing 112、src/operators 84、src/cli 31、scripts 21、杂项 4）不在本封闭清单内，
  留待 wave 3；解析后的五张清单随 PR 提交于 `.planning/swarm-p2p3-wave2-202612/lists/*.md`（`shards.tsv` / `worklist.tsv` 等分片工作文件
  是本地工件——track 的 `.gitignore` 白名单只放行 markdown——其内容完整体现在下表与 EVIDENCE.md 的逐轮处置表）。
- **契约翻转声明（均依据清单原文判定，详见 EVIDENCE Phase 5 / Phase 6 / R13）**：
  1. EN-26-F06（缺失 support 不能证明阈值达成；"存在但无效"的 support 保持 wave-1 F-S-experiment-01-06 披露契约不变）、
     EN-27-F03（bundle 与 run 的身份指纹先于数值比较；pins 之前写出的旧 bundle 读为 "identity pins differ"）、
     EN-30-F05（主 sidecar 缺失而 `.last-good` 存活时正常加载；残留：无 model↔sidecar 绑定检查，与损坏主文件情形相同）。
  2. 审查后新增：EN-26-F14（toJson 新增 `seed_hex`；≥2^63 且无 seed_hex 的旧结果文件现被拒，与 gist 的 `-1` 场景在磁盘上不可区分）、
     EN-25-F04（crossSplitOnly 下同侧对不再枚举，预算只计被检查的对）、EN-25-F10（leave-one-* 的 fold 上界 = assignment 数）、
     EN-40-F05 / EN-30-F20（有限角在 double 域夹取，仅非有限拒绝——"拒绝"细化为"夹取"）、
     EN-18-F08（读预算拒绝类型 ResourceExhausted）、EN-19-F03（publishStagedGroup 对未恢复 journal 拒绝发布）。
  3. 未声明的数值/契约变化补全（RV-2 §3）：EN-08-F16 `-ranger` `'f',2`→`'g',15`（小数半径的分割结果变化）；EN-16-P3-14 nodata `%.17g`；
     EN-30-F08/F09 聚类 CV 精度；EN-25-F05 划分比例 floor→1（非零 testRatio 至少 1 个 test）；EN-20-F10 盘上 FNV 摘要（自愈：外来身份的 journal 被清、损坏 tile 重算）；
     AG3-02-F12 搜索 modality 为 ANY-of；EN-22-F08 timeout ≤0 → 3600 s（manifest 允许 0 = 默认）。
  4. R13：EN-30-F15 / EN-40-F02（OTB 分割 60 分钟墙钟预算，与 processing 层 OTB 包装器同一先例——超时的合法任务现被终止）、
     EN-30-F16（void relabel 失败由 best-effort 改 fail-closed）。
- **写范围回退声明**：EN-32-F02（`tools/sample_foundry.cpp` 路径穿越守卫）因 `tools/**` 不在 GOAL Write scope 而回退，补丁原文保存于
  `.planning/swarm-p2p3-wave2-202612/EN-32-F02-PATCH.md`，路由到持有 `tools/**` 的 track。
- **残留声明**：AG3-02-F06 的 `asset:export` / `asset:discard` 仍在 GUI 线程同步执行（驱动 GUI 线程对象 AgentServices/DataManager）；
  X-UI-07-F05 卡死的外部 I/O 仍可 wedge 进程退出（与基线一致）；EN-06-F09 未传 archiveLedger 时 Archived 记录走原始路径（基线行为）；
  `scripts/windows/build.cmd:214` 的 `:cache_line` 仍为百分号插值（预先存在、受控 token）。
- **i18n 跟进声明（D-38）**：本 PR 新增 14 条 `tr()` 字面量（逐条对 `origin/master` `git grep` 为 0 命中），受跟踪的
  `resources/translations/sicnu_zh_CN.ts` 不在本 track 的 Write scope，故**未**随 PR 刷新：`bash scripts/local-gate.sh --fast` 的
  `translations` 步因此 FAIL（`FRESHNESS GATE: FAIL (14 problem(s))`，其余 6 步 PASS，exit=1）；`--skip translations` → exit=0。
  等价 lupdate 补丁（同一 lupdate 调用合并进 tracked .ts 的临时副本生成；恰 14 个新增 `<message>`、0 删除；附建议 zh_CN 译文）见
  `.planning/swarm-p2p3-wave2-202612/TRANSLATIONS-PATCH.md`，由 i18n 所有者合入后 `check_translation_freshness.py` 即恢复 0。
- **Windows 脚本 not-executed**：`scripts/windows/build.cmd` 的 PowerShell 传参修复在本 Linux 宿主仅做静态 pin，未实际执行。
- **基线既有红**：`test_app_swarm_w4_21` 的 x-ag-01-p3-5 是 wave-1 源码 pin，读取 GOAL 硬排除文件 `src/agent/llm_settings_dialog.cpp`，
  origin/master 同样不含被 pin 文本；`test_dataset_quality_scale` 的 `100k metadata catalog` :340（`REQUIRE(report.hasValue())`）在基线即红，
  对照实验把 `leakage_audit.cpp` 换回修复前版本重建仍同一断言失败；两者均与本 PR 无关。
- **门禁 7 的字面交集（D-39）**：`git diff --name-only origin/master` ∩ `OWNED_BY_OPEN_PR` 表字面为 7 个文件（均在 `lists/pr3002-files.txt`）；
  #3002 / #3015 已于 2026-12-29T02:28:39Z / 2026-12-28T14:40:33Z 合入，建 PR 时 `gh pr list --state open` 为 0 条——
  按"开放 PR"集合复核交集为 ∅；7 个文件的 hunk 是 rebase 到含 #3002 的 08653f39d8 时的自动合并结果。
- **local-gate（终版树复跑）**：`bash scripts/local-gate.sh --fast` → exit=1（configure/build/ctest/node/words/github PASS，仅 translations FAIL）；
  `bash scripts/local-gate.sh --fast --skip translations` → exit=0（ctest 60/60）。分步摘要与首轮 ctest 竞争归因见 EVIDENCE.md「Phase 7」。

## 分条状态（255 行；GitHub 限制正文 65536 字符，过长证据行压缩为「回归用例 / rg·git 标记 + 描述开头」，完整单元格见 EVIDENCE.md 对应轮次节与 `docs/development/master-residuals.md` 的 wave-2 台账）

| 编号 | 级别 | 位置 | 状态 | 说明 / 证据 |
|---|---|---|---|---|
| EN-27-F14 | P2 | src/data/artifact_object_pool.cpp:420 | fixed | forgetExecution 传播 stepFailed/markTrash 失败;`test_data_w2_r2` "EN-27-F14"（DROP TABLE 后 forget=false） |
| EN-28-F01 | P2 | src/data/governance/governance_store.cpp:983-1017 | already-fixed | rg -nF "sqlite3_backup" src/data/governance/governance_stor…；git log -S"sqlite3_backup" origin/master -- src/data/govern…；sqlite3_backup step/finish 双检（:1030-1033）+ save… …（全文：EVIDENCE.md「R2」节） |
| EN-28-F02 | P2 | src/data/governance/metadata_pipeline.cpp:223-236 | fixed | 读取失败(digest 空)→ ++failed,不再盖 verified/fresh 戳;`test_data_w2_r2` "EN-28-F02"（chmod 000 场景） |
| EN-28-F03 | P2 | src/data/execution_fingerprint.cpp:651-658 | fixed | 回归用例 `test_data_w2_r2` "EN-28-F03: lookupExecution reports the pool file's current mtime, not t…"；pool 对象 msecs 改为实际 stat（artifact_object_pool.cp… …（全文：EVIDENCE.md「R2」节） |
| EN-28-F04 | P3 | src/data/execution_fingerprint.cpp:708-710 | fixed | storeExecution 驱逐 victim 时清其全部 path claims;`test_data_w2_r2` "EN-28-F04"（改前同序 store 会误删复活条目） |
| EN-28-F05 | P3 | src/data/derivation_record.cpp:400-408 | wontfix-with-reason | 纯域边界重构;lineage.valueDomain="temporal_collection" 已显式区分,改动触及持久化 lineage 契约,风险>收益 |
| EN-28-F06 | P3 | src/data/execution_fingerprint.cpp:747-767 | wontfix-with-reason | 持锁 put() 是吞吐债非缺陷;移锁外引入新并发面,无既有错误行为 |
| EN-29-F03 | P2 | src/data/providers/gdal_raster_source_provider.cpp:94 | fixed | importRemote 将 s3://→/vsis3/、gs://→/vsigs/ 规范化注册（import_center.cpp）;`test_data_w2_r2` "EN-29-F03" |
| EN-29-F04 | P2 | src/data/providers/virtual_raster_source_provider.cpp:1127-1145 | fixed | sweep 移至 GDALOpen 成功之后（失败不再破坏上一代中间文件）;静态序断言 `test_runtime_w2_r2` "EN-29-F04";运行时注入需 data→runtime 依赖反转,记 DECISIONS |
| EN-29-F05 | P2 | src/data/governance/retention_records.cpp:23 | fixed | fromJson 数值字段严格 isDouble+有限+≤2^53,否则 nullopt;`test_data_w2_r2` "EN-29-F05" |
| EN-29-F06 | P2 | src/data/governance/repro_bundle.cpp:175 | fixed | 回归用例 `test_data_w2_r2` "EN-29-F06"；清单场景不可达:exportBundle 对非空输出目录整体拒绝(repro_bundle.c… …（全文：EVIDENCE.md「R2」节） |
| EN-29-F07 | P2 | src/data/governance/workspace_validator.cpp:194 | fixed | 回归用例 `test_data_w2_r2` "EN-29-F07: the orphan scan is bounded by the diagnostic cap"；orphanResults(maxDiagnostics+1) 封顶加载;随 "EN-29-F… …（全文：EVIDENCE.md「R2」节） |
| EN-29-F08 | P2 | src/data/governance/workspace_validator.cpp:133 | fixed | datasets(0)/results(0) 全量扫描+stepFailed→store.scan_failed 告警;`test_data_w2_r2` "EN-29-F08"（502 数据集,第 502 个缺成员,改前漏报） |
| EN-29-F09 | P2 | src/data/governance/workspace_service.cpp:1026 | needs-product-track | 2s 正向完整性缓存窗口内的存储损坏:(a)保存失败关店 (b)照写并在 payload 标注 degraded——两种读法改变对外保存契约,待产品裁决 |
| EN-29-F10 | P2 | src/data/virtual_raster_recipe.cpp:263 | fixed | noDataFillValue 存在时必须 isDouble;`test_data_w2_r2` "EN-29-F10" |
| EN-29-F11 | P3 | src/data/import_session.cpp:379 | fixed | 删除 anyAdmissible 死变量;`test_data_w2_r2` "EN-29-F11" 契约钉 |
| X-DATA-01-F14 | P2 | src/data/execution_fingerprint.cpp:553-586 | wontfix-with-reason | size+mtime 是源码注释声明的刻意代理（:557-562）,逐字节哈希使缓存失效,同毫秒同长度篡改属带外破坏场景 |
| X-EN-06-F11 | P2 | src/data/execution_identity_bridge.cpp:137 | already-fixed | rg -nF "probeStarted" src/data/execution_identity_bridge.cp…；git log -S"probeStarted" origin/master -- src/data/executio…；SessionEntry.probeStarted newer-wins（:63-68 注释引… …（全文：EVIDENCE.md「R2」节） |
| X-EN-06-F12 | P2 | src/data/providers/remote_source_cache.cpp:423 | already-fixed | rg -nF "X-EN-06-F12" src/data/providers/remote_source_cache…；git log -S"X-EN-06-F12" origin/master -- src/data/providers…；decodedKey 先解码再比对（:424-433 注释引用本 id）；`rg -nF "X… …（全文：EVIDENCE.md「R2」节） |
| X-EN-06-F15 | P2 | src/data/source_descriptor.cpp:19 | needs-product-track | SourceKey 纳入 authConfigId 改变持久化去重身份:(a)按认证身份拆分（修正确性） (b)维持 URL 级去重（保连续性）——两种读法待产品裁决 |
| EN-20-F09 | P2 | src/runtime/chunk/resumable_tile_run.cpp:524 | fixed | sizing 门改 bufferElementCountChecked();`test_runtime_w2_r2` "EN-20-F09"（改前 runtime_error,改后 overflow_error 且拒绝包回绕） |
| EN-20-F10 | P3 | src/runtime/chunk/tile_checkpoint.h:83 | fixed | 回归用例 `test_runtime_w2_r2` "EN-20-F10"；chunk 家族 FNV 基 1469598103934665603→标准 …6037（che… …（全文：EVIDENCE.md「R2」节） |
| EN-21-F01 | P2 | src/runtime/observability/trace.cpp:285 | fixed | create_directories 走 pathFromUtf8 平台路径策略;`test_runtime_w2_r2` "EN-21-F01"（非 ASCII 目录写入） |
| EN-21-F06 | P3 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 删除 ModelSessionPool 拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06"（type_traits 静态断言） |
| EN-21-F21 | P3 | src/runtime/gpu/gpu_plane.cpp:242-248 | fixed | VramRollback RAII 守卫(make_shared/push_back 抛出即回滚 VRAM);source-contract 钉 `test_runtime_w2_r2` "wave-2 source contracts" |
| EN-21-F22 | P3 | src/runtime/gpu/gpu_plane.cpp:215-221 | wontfix-with-reason | 源码注释(:216-218)声明 warm 槽位公平上限为刻意设计,回收路径是 evictStale;自动驱逐健康 warm 会话=策略变更 |
| EN-21-F23 | P3 | src/runtime/exec/execution_governor.cpp:227-231 | wontfix-with-reason | 源码注释(:224-226)"catch the ledger up…Do not re-admit" 为记账设计,deleter 对称扣减;瞬态超账有池容量上界 |
| EN-21-F24 | P3 | src/runtime/observability/observability_export.cpp:15-31 | fixed | =+-@\t\r 前缀字段引号+' 前缀保护;`test_observability_export` "EN-21-F24" |
| EN-38-F02 | P2 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 与 EN-21-F06 同位置,本轮已删除拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06" type traits |
| EN-22-F01 | P2 | src/sdk/exprs/plugin_index.cpp:72 | already-fixed | rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin…；git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plu…；现码 :73 pathFromUtf8、:84/:87/:100 pathToUtf8,窄编码… …（全文：EVIDENCE.md「R3」节） |
| EN-22-F04 | P2 | src/sdk/exprs/plugin_discovery.cpp:65 | already-fixed | rg -nF "fingerprint" src/sdk/exprs/plugin_discovery.cpp@ori…；git log -S"fingerprint" origin/master -- src/sdk/exprs/plug…；缓存键 = size+FNV 内容指纹(:67-90),注释 :59-66 明文关闭同 tic… …（全文：EVIDENCE.md「R3」节） |
| EN-22-F08 | P3 | src/sdk/exprs/external_process.h:59 | fixed | 回归用例 `test_exprs_external_process` "EN-22-F08"；effectiveTimeoutSeconds constexpr(≤0→3600),run(… …（全文：EVIDENCE.md「R3」节） |
| EN-23-F02 | P2 | src/sdk/exprs/plugin_package.cpp:126-131 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；拷贝后 !output\\|\\|input.bad() 检查,截断文件不再伪装成功;source… …（全文：EVIDENCE.md「R3」节） |
| EN-23-F08 | P3 | src/sdk/exprs/plugin_registry.h:74 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；setContributionSink/setHostProcessRuntime/hostP… …（全文：EVIDENCE.md「R3」节） |
| EN-23-F09 | P3 | src/sdk/exprs/plugin_ui_schema.cpp:127-131 | not-reproduced | 现码递归在 && 左侧,每个 child 都被校验;`test_plugin_ui_schem… …（全文：EVIDENCE.md「R3」节） |
| X-EN-04-F05 | P2 | src/sdk/exprs/plugin_index.cpp:72,83,86,99 | already-fixed | rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin…；git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plu…；同 EN-22-F01；`rg -nF "pathFromUtf8" src/sdk/expr… …（全文：EVIDENCE.md「R3」节） |
| EN-24-F02 | P2 | src/plugins/framework/plugin_runtime_host.cpp:588-590 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；传播 storePluginModelRuntimeFactory 的 first-owner… …（全文：EVIDENCE.md「R3」节） |
| EN-24-F05 | P2 | src/plugins/framework/plugin_runtime_host.cpp:593-601 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；return registerExecutor 结果;source-contract 钉 …（全文：EVIDENCE.md「R3」节） |
| EN-24-F06 | P2 | src/plugins/host/plugin_host_session.cpp:218-247 | wontfix-with-reason | Windows 分支;本 track 无 Windows 编译验证面;quota 失败即拒 spawn 在嵌套 job/老 OS 环境有误伤面,风险>收益,留 Windows-capable track |
| EN-39-F01 | P2 | src/plugins/framework/data_provider_registry.h:46-50 | already-fixed | rg -nF "1449" src/plugins/framework/data_provider_registry.…；git log -S"1449" origin/master -- src/plugins/framework/dat…；#1449:find() 返回 shared_ptr 共有句柄(:46-50 注释),卸载竞态… …（全文：EVIDENCE.md「R3」节） |
| X-EN-04-F04 | P2 | src/plugins/host/plugin_host_process_runtime.cpp:33-36 | already-fixed | rg -nF "GetModuleFileNameW" src/plugins/host/plugin_host_pr…；git log -S"GetModuleFileNameW" origin/master -- src/plugins…；#2783:GetModuleFileNameW 宽 API + 容量倍增至 32768；`r… …（全文：EVIDENCE.md「R3」节） |
| X-EN-05-F06 | P2 | src/plugins/framework/plugin_ui_schema_host.cpp:89 | already-fixed | rg -nF "X-EN-05-F06" src/plugins/framework/plugin_ui_schema…；git log -S"X-EN-05-F06" origin/master -- src/plugins/framew…；:93-110 注释引用本 id + try/catch 吸收 delegate 异常；`rg… …（全文：EVIDENCE.md「R3」节） |
| EN-19-F10 | P2 | src/providers/wms/qgswmscapabilities.cpp:44 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；redactWmsUriForLog(:44/:69/:621 三处日志);source-co… …（全文：EVIDENCE.md「R3」节） |
| EN-20-F03 | P2 | src/providers/wms/qgswmsprovider.cpp:4496 | not-reproduced | :4695-4699 forceRefresh 已按 scale+extent 双键失效；**… …（全文：EVIDENCE.md「R3」节） |
| EN-20-F04 | P2 | src/providers/wms/qgswmsprovider.cpp:1884-1898 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；zmin/zmax clamp [0,30];source-contract 钉 …（全文：EVIDENCE.md「R3」节） |
| EN-20-F05 | P2 | src/providers/wms/qgswmsprovider.cpp:4044 | not-reproduced | featuresMap 指针归局部 QgsGml/解析器所有,qgsgml.cpp:418-4… …（全文：EVIDENCE.md「R3」节） |
| EN-20-F06 | P2 | src/providers/wms/qgswmsprovider.cpp:4702 | already-fixed | rg -nF "redirectHopsInRequest" src/providers/wms/qgswmsprov…；git log -S"redirectHopsInRequest" origin/master -- src/prov…；X-EN-06-F13 跳数上界基建,redirectHopsInRequest ×7 处使用… …（全文：EVIDENCE.md「R3」节） |
| EN-20-F07 | P2 | src/providers/wms/qgswmsprovider.h:760 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"；recordError/recordCacheHit/recordCacheMiss/stat… …（全文：EVIDENCE.md「R3」节） |
| EN-20-F08 | P2 | src/providers/wms/qgsxyzconnection.cpp:75 | fixed | 去掉 static_cast<int> 截断,settings double 直载;source-contract 钉 `test_runtime_w2_r2` R4 组 |
| EN-20-F11 | P2 | src/providers/wms/qgswmsprovider.cpp:4731/5336 | needs-product-track | GetMap/GetTile/GetLegend/FeatureInfo 响应体无上限:(a) 每请求类固定字节帽(可能拒合法大图) (b) 按 w×h×4×slack 推导帽(需逐路径管线+abort 语义)——两种读法待产品裁决;capabilities 已有 receive 端帽可循 |
| X-EN-06-F13 | P2 | src/providers/wms/qgswmscapabilities.cpp:2673 | already-fixed | rg -nF "X-EN-06-F13" src/providers/wms/qgswmscapabilities.c…；git log -S"X-EN-06-F13" origin/master -- src/providers/wms/…；:2731-2752 kMaxHops=5 预算 + 自环拒绝 + 凭据不跨源转发("fres… …（全文：EVIDENCE.md「R4」节） |
| X-EN-06-F14 | P2 | src/providers/wms/qgswmsprovider.cpp:4720/5336 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"；tiled handler 三个裸 URL 日志点(:5303/:5364/:5369)补 r… …（全文：EVIDENCE.md「R4」节） |
| EN-23-F01 | P2 | src/python/isolated/app_interface_bridge.cpp:195-210 | already-fixed | rg -nF "elemSize" src/python/isolated/app_interface_bridge.…；git log -S"elemSize" origin/master -- src/python/isolated/a…；混合 dtype 回退(:169-182)+逐带 elemSize(:210-213,#191… …（全文：EVIDENCE.md「R4」节） |
| EN-23-F04 | P2 | src/python/isolated/python_ipc_server.cpp:263-287 | fixed | 无法解析的行→按 id 打捞/最旧 in-flight 兜底,typed -32700 立即失败;`test_python_plugin_manager` "EN-23-F04" |
| EN-23-F05 | P2 | src/python/isolated/python_worker_process.cpp:27-31 | fixed | stdout drain-and-discard + 计数器;`test_python_plugin_manager` "EN-23-F05"(2.4MB 噪声脚本) |
| EN-23-F06 | P2 | src/python/isolated/python_ipc_server.cpp:458-465 | already-fixed | rg -nF "hasClient" src/python/isolated/python_ipc_server.cp…；git log -S"hasClient" origin/master -- src/python/isolated/…；worker 线程不再预读 hasClient,send marshalled 到 home… …（全文：EVIDENCE.md「R4」节） |
| EN-23-F07 | P2 | src/python/isolated/python_worker_process.cpp:130-135 | needs-product-track | 同步 waitForStarted(500):(a) 保持同步契约(UI 卡 ≤500ms 有界) (b) async start API(改动全部调用方与崩溃恢复)——契约级改动待产品裁决 |
| EN-23-F10 | P3 | src/python/qgis_python.cpp:499-506 | needs-product-track | SICNU_EMBED_PYTHON=OFF 为默认;启用时仍在宿主 Py_Initialize 与"GUI 不嵌入"硬契约的张力:(a) opt-in lane 属白名单 (b) 移除嵌入路径——待产品裁决 |
| EN-24-F04 | P2 | src/python/sdk/exprs/plugin.py:143-149 | needs-product-track | 参数 maximum 缺失:插件侧 clamp vs host 侧 AlgorithmDescriptor 契约——两种读法待产品裁决 |
| EN-24-F08 | P2 | src/python/scripts/worker_daemon.py:721-739 | fixed | ui.test_register_action 门控 SICNU_WORKER_TEST_UI=1(spawn 白名单转发 + 测试置位);`test_python_plugin_manager` ui 用例保持绿 |
| EN-39-F04 | P3 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | rg -nF "call_once" src/python/isolated/python_plugin_host.c…；git log -S"call_once" origin/master -- src/python/isolated/…；std::call_once 幂等注册(:51-61,X-EN-05-F13 注释声明进程级所… …（全文：EVIDENCE.md「R4」节） |
| EN-39-F05 | P3 | src/python/sicnu_python_console.cpp:21-23 | wontfix-with-reason | SICNU_EMBED_PYTHON=OFF 下不可本机编译验证;死状态清理属装饰性,盲改 off-lane 风险>收益,留 embedded-python track |
| EN-39-F06 | P3 | src/python/sicnu_python_runner.cpp:7-24 | wontfix-with-reason | 同上(off-lane 不可验证;诊断保留改动留 embedded-python track) |
| EN-39-F07 | P3 | src/python/sdk/exprs/models.py:16 | fixed | 回归用例 `test_w2_r6` "EN-39-F07: the exprs package re-exports model() in __all__"；__init__.py 导入 model() 并入 __all__;本机 `python3 -… …（全文：EVIDENCE.md「R4」节） |
| X-EN-05-F04 | P2 | src/python/isolated/python_ipc_server.cpp:458 | already-fixed | rg -nF "X-EN-05-F04" src/python/isolated/python_ipc_server.…；git log -S"X-EN-05-F04" origin/master -- src/python/isolate…；:468-471 注释引用本 id；`rg -nF "X-EN-05-F04" src/pyt… …（全文：EVIDENCE.md「R4」节） |
| X-EN-05-F05 | P2 | src/python/isolated/python_ipc_server.cpp:576 | already-fixed | rg -nF "X-EN-05-F05" src/python/isolated/python_ipc_server.…；git log -S"X-EN-05-F05" origin/master -- src/python/isolate…；:578-584 注释引用本 id,快照改走互斥；`rg -nF "X-EN-05-F05"… …（全文：EVIDENCE.md「R4」节） |
| X-EN-05-F13 | P3 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | rg -nF "X-EN-05-F13" src/python/isolated/python_plugin_host…；git log -S"X-EN-05-F13" origin/master -- src/python/isolate…；同 EN-39-F04(call_once 幂等注册)；`rg -nF "X-EN-05-F1… …（全文：EVIDENCE.md「R4」节） |
| EN-16-P3-1 | P3 | src/geospatial/fabric/mirror.cpp:390-414 | not-reproduced | steal 路径 :428-447 已有 aside 后内容复验 + no-replace 还… …（全文：EVIDENCE.md「R4」节） |
| EN-16-P3-10 | P3 | src/geospatial/cog/cog_remote.cpp:190-195 | needs-product-track | NetworkError 分类需 GDAL 错误类别管线(现 validateCog 一律 OpenFailed+details)——扩 taxonomy vs 维持现状待产品裁决 |
| EN-16-P3-11 | P3 | src/geospatial/catalog/asset_query.cpp:343 | fixed | 比较器 bInstant.ok→aInstant.ok;`test_io_catalog_query` "EN-16-P3-11"(改前 unparseable 排最前) |
| EN-16-P3-12 | P3 | src/geospatial/catalog/asset_query.cpp:145-175 | fixed | 全字段 isString/isBool/isNumeric 守卫→GeoError;`test_io_catalog_query` "EN-16-P3-12" |
| EN-16-P3-13 | P3 | src/geospatial/convert/raster_convert.cpp:196-205 等 3 处 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"；reservedStagedPathFor 前移至 options 分配前;source-co… …（全文：EVIDENCE.md「R4」节） |
| EN-16-P3-14 | P3 | convert/raster_convert.cpp:307/335/343 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"；nodata join 改 %.17g formatDouble;单轴 resolution… …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-15 | P3 | doctor/env_doctor.cpp:101-132 | fixed | 回归用例 `test_w2_r6` "EN-16-P3-15: concurrent environment probes never clean up each other's…"；探针文件名加进程内 serial（`std::atomic` 计数，pid 不再唯一） …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-2 | P3 | fabric/chunk_plan.cpp:178 | fixed | 删除只写不读的 timeIndices(两处);孤儿清理；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:789） |
| EN-16-P3-3 | P3 | fabric/chunk_plan.h:74-82 | fixed | 回归用例 `test_io_fabric_multidim_11` "EN-16-P3-3: CubeChunkShape::toJson carries perDimension overrides"；CubeChunkShape::toJson 序列化 perDimension;roundtr… …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-4 | P3 | fabric/catalog_service.h:67-75 | fixed | 回归用例 `test_w2_r6` "EN-16-P3-4: aliasing a cancel predicate while workers poll it stays wel…"；aliasPredicate 改 atomic_store/load(shared_ptr),… …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-5 | P3 | doctor/data_doctor_batch.cpp:28-33 | fixed | 回归用例 `test_w2_r6` "EN-16-P3-5: a cancelled-before-examined doctor item still carries a fin…"；cancelled-before-examined 的 findings 初始化为空 array …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-6 | P3 | doctor/data_doctor.cpp:202-207 | fixed | 回归用例 `test_io_doctor` "EN-16-P3-6: an empty-path report carries the shared remediation tail"；空路径走 finalizeDoctorReport 统一尾巴(remediation 形状一致) …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-7 | P3 | doctor/data_doctor.cpp:392 | fixed | 回归用例 `test_w2_r6` "EN-16-P3-7"；内联 palette/QA 启发替换为 resamplingCategoryFor(meta)… …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-8 | P3 | cog/cog_batch.cpp:124-127 | fixed | 回归用例 `test_w2_r6` "EN-16-P3-8: a throwing COG batch progress callback does not terminate t…"；worker lambda 整体 catch(...)(onProgress/外层谓词抛出不再… …（全文：EVIDENCE.md「R5」节） |
| EN-16-P3-9 | P3 | cog/cog_batch.cpp:33-41 | wontfix-with-reason | "phase-boundary budget" 已是设计粒度(:39 注释);GDAL 结构校验中加取消缝会碎化校验器,风险>收益 |
| EN-17-F03 | P2 | io/finalize_manifest.cpp:58 | fixed | 回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay i…"；parseManifestDocument 捕 Json::Exception→(false,… …（全文：EVIDENCE.md「R5」节） |
| EN-17-F04 | P2 | multidim/multidim_cube.cpp:66 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"；CF units 数字前缀 stod 捕 out_of_range→false(契约 inst… …（全文：EVIDENCE.md「R5」节） |
| EN-17-F05 | P2 | metadata/canonical_metadata.cpp:60 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"；parseDouble 增加 !isfinite 拒绝(nan/inf 不再进 toJson) …（全文：EVIDENCE.md「R5」节） |
| EN-17-F06 | P2 | multidim/multidim_view.cpp:309 | fixed | 回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"；rows×cols 改除法守卫,2^32×2^32 包回 0 不再绕过 64M 预算 …（全文：EVIDENCE.md「R5」节） |
| EN-17-F07 | P2 | fabric/virtual_cube.cpp:475 | needs-product-track | authid 非空=valid 丢 authority-less WKT:(a) CrsInfo 保留+语义比较 (b) 维持 authid 身份——待产品裁决 |
| EN-17-F08 | P2 | multidim/multidim_cube.cpp:242 | needs-product-track | descriptor toJson 原样 path 与 fromJson 往返依赖冲突:导出脱敏变体 vs 持久化保真——待产品裁决 |
| EN-17-F09 | P2 | products/cn_product_metadata.cpp:1565 | fixed | 回归用例 `test_w2_r6` "EN-17-F09: a bare relative image name finds its co-located RPC sibling"；裸相对名先 fs::absolute(经 pathFromUtf8)再 sibling 探测 …（全文：EVIDENCE.md「R5」节） |
| EN-17-F10 | P3 | formats/format_profiles.cpp:520 | fixed | 回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay i…"；GetNoDataValue 成功旗标改 ==1 判定(-1 哨兵不再误报 NoData 能力) …（全文：EVIDENCE.md「R5」节） |
| EN-18-F02 | P2 | raster/raster_reader.cpp:595-604 | fixed | 回归用例 `test_w2_r6` "EN-18-F02: a zero-band source is refused typed, never dereferenced"；readWindowResampled 零 band → typed InvalidArgum… …（全文：EVIDENCE.md「R5」节） |
| EN-18-F03 | P2 | products/product_registry.cpp:748-755 | fixed | 回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay i…"；catch 加宽到 std::exception(截断 manifest 的库异常也产出可用报… …（全文：EVIDENCE.md「R5」节） |
| EN-18-F04 | P2 | remote/range_cache.cpp:1484-1509 | needs-product-track | 旧句柄跨 generation 的 Read/Seek_END 语义:(a) 旧句柄 typed 失败 (b) 带警告续用旧 size——生命周期契约待产品裁决 |
| EN-18-F05 | P2 | remote/remote_source_validator.cpp:93-96 | fixed | 回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay i…"；Content-Length/Range total 改 digit-only 守卫("-1"… …（全文：EVIDENCE.md「R5」节） |
| EN-18-F06 | P2 | products/sensor_profile.cpp:140-155 | fixed | 回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay i…"；cwd 走 pathToUtf8(UTF-8 全程);exe 探测/SICNU_SOURCE_… …（全文：EVIDENCE.md「R5」节） |
| EN-18-F07 | P2 | products/product_adapters.cpp:454-485 | already-fixed | rg -nF "unparseable" src/geospatial/products/product_adapte…；git log -S"unparseable" origin/master -- src/geospatial/pro…；X-EN-02-F07/X-IO-02-F09 修复在位(:458-462 注释即两 id:u… …（全文：EVIDENCE.md「R5」节） |
| EN-18-F08 | P2 | src/geospatial/raster/raster_reader.cpp readWindowResampled | fixed | 回归用例 `test_w2_r6`；2^28 元素(2 GiB double)预算闸,超限抛 typed InvalidArgum… …（全文：EVIDENCE.md「R6」节） |
| EN-18-F09 | P2 | src/geospatial/remote/remote_source_validator.cpp:529-548 | wontfix-with-reason | status=0+空 body+无 entity 头 = 本 GDAL/curl 栈上 bar… …（全文：EVIDENCE.md「R6」节） |
| EN-19-F01 | P2 | src/geospatial/stac/publish/stac_item_writer.cpp:420 | fixed | 回归用例 `test_w2_r6`；空摘要(打不开 staged 资产)→ 条目 skipped("cannot hash the… …（全文：EVIDENCE.md「R6」节） |
| EN-19-F02 | P3 | src/geospatial/stac/stac_mapper.cpp:220-229 | already-fixed | rg -nF "parseText" src/geospatial/stac/stac_mapper.cpp@orig…；git log -S"parseText" origin/master -- src/geospatial/stac/…；parseText 已走 sicnu::jsonio::parseBounded(深度 128… …（全文：EVIDENCE.md「R6」节） |
| EN-19-F03 | P2 | src/geospatial/util/atomic_fs.cpp recoverFromJournalFile | fixed | 回归用例 `test_adversarial_m3`；fullyRecovered 闸:target 删除或 backup 还原失败 → 保留 jo… …（全文：EVIDENCE.md「R6」节） |
| EN-19-F04 | P2 | src/geospatial/util/atomic_fs.cpp sidecarsFor | already-fixed | rg -nF "sidecarsFor" src/geospatial/util/atomic_fs.cpp@orig…；git log -S"sidecarsFor" origin/master -- src/geospatial/uti…；现实现按 stem+peer 扩展名生成:X.shp→X.shp.xml、X.tif→X.tf… …（全文：EVIDENCE.md「R6」节） |
| EN-19-F05 | P2 | src/geospatial/util/atomic_fs.cpp publishStagedFile | fixed | POSIX 同设备 rename 前补 fsyncFile(stagedPath)(数据先于改名落盘);EXDEV 回退本已 fsync;Windows 走 MOVEFILE_WRITE_THROUGH;source pin test_w2_r6 |
| EN-38-F03 | P2 | src/geospatial/remote/vsi_object_identity.cpp:64-87 | fixed | 回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"；Content-Length 仅接受纯数字、完整消费、无溢出:"−1"(stoull 回绕)与… …（全文：EVIDENCE.md「R6」节） |
| EN-38-F05 | P3 | src/geospatial/multidim/multidim_view.h:101-108 | fixed | 回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"；注释改为真实契约(其余前导维固定为 0,非报错;实现 multidim_view.cpp:53… …（全文：EVIDENCE.md「R6」节） |
| X-DATA-01-F15 | P2 | src/geospatial/util/atomic_fs.cpp:561-577 | wontfix-with-reason | 损坏 journal 删除是 in-code 文档化的 fail-open 决策(撕裂写=崩溃… …（全文：EVIDENCE.md「R6」节） |
| X-EN-02-F07 | P2 | src/geospatial/products/product_adapters.cpp:498-511 | fixed | 回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"；cloudy_pixel_percentage 补 isfinite 闸(boa_quanti… …（全文：EVIDENCE.md「R6」节） |
| X-EN-05-F03 | P2 | src/geospatial/remote/range_cache.cpp:1699-1728 | already-fixed | rg -nF "X-EN-05-F03" src/geospatial/remote/range_cache.cpp@…；git log -S"X-EN-05-F03" origin/master -- src/geospatial/rem…；fetch owner 已有 catch(std::exception)+catch(...)… …（全文：EVIDENCE.md「R6」节） |
| X-EN-05-F09 | P2 | src/geospatial/stac/stac_client.cpp:1155-1171 | already-fixed | rg -nF "X-EN-05-F09" src/geospatial/stac/stac_client.cpp@or…；git log -S"X-EN-05-F09" origin/master -- src/geospatial/sta…；emplace_back 已包 try/catch,线程创建失败降级串行(X-EN-05-F0… …（全文：EVIDENCE.md「R6」节） |
| X-EN-06-F10 | P2 | src/geospatial/remote/range_cache.cpp:767-778 | already-fixed | rg -nF "identityBasis" src/geospatial/remote/range_cache.cp…；git log -S"identityBasis" origin/master -- src/geospatial/r…；磁盘层 basis 已混入 credential:identityBasis(..., ent… …（全文：EVIDENCE.md「R6」节） |
| X-IO-02-F01 | P2 | src/geospatial/remote/range_cache.cpp:1403-1427/1447-1471 | already-fixed | rg -nF "X-IO-02-F01" src/geospatial/remote/range_cache.cpp@…；git log -S"X-IO-02-F01" origin/master -- src/geospatial/rem…；两个 Read 重载 catch 内 CPLError(CE_Failure, CPLE_Fi… …（全文：EVIDENCE.md「R6」节） |
| X-IO-02-F09 | P2 | src/geospatial/products/product_adapters.cpp:454-479 | already-fixed | rg -nF "X-IO-02-F09" src/geospatial/products/product_adapte…；git log -S"X-IO-02-F09" origin/master -- src/geospatial/pro…；声明值不可解析/非有限/非正 → numericScale=0.0(下游=未声明),不再保留… …（全文：EVIDENCE.md「R6」节） |
| EN-24-F07 | P2 | src/dataset/dataset_manifest.cpp strictNonNegativeInteger | fixed | 回归用例 `test_w2_r6`；上限由 2^63 收紧到 2^53(JSON-safe 整数域:QJsonValue doub… …（全文：EVIDENCE.md「R6」节） |
| EN-25-F02 | P2 | src/dataset/sample.cpp validateSample | fixed | Object 空 assetId、Polygon 空 wkt、Temporal 非法 timeUtc 拒绝;test_w2_r6::EN-25-F02 三拒绝+三正控 |
| EN-25-F03 | P2 | src/dataset/label_schema.cpp validate | fixed | 逐类补 code 非空 + validIdText(stable_id),与 fromJson 拒绝信息逐字一致(存→读闭环);test_w2_r6::EN-25-F03 精确断言两条拒绝文案+正控 |
| EN-25-F04 | P2 | src/dataset/leakage_audit.cpp exact_duplicate/hashKeyedCheck | fixed | 回归用例 `test_w2_r6`；哈希键对检查逐对 consumePairBudget(crossSplitOnly 跳过不再免… …（全文：EVIDENCE.md「R6」节） |
| EN-25-F05 | P2 | src/dataset/split.cpp SpatialBuffer | fixed | testRatio>0 且 floor→0 时 targetTest 提到 1(全不可定位样本仍走 #2729 Unassigned 路径);test_w2_r6::EN-25-F05(6 样本 0.15 → ≥1 Test) |
| EN-25-F06 | P2 | src/dataset/patch_generator.cpp Stratified | fixed | 精确期望发射量 Σ min(perClass, anchors) 预检,超 kDefaultMaxBatchPatches 拒(dataset.patch_budget_exceeded);test_w2_r6::EN-25-F06(100001 类×1 锚拒绝,2 类对照产出 2 patch) |
| EN-25-F07 | P2 | src/dataset/dataset_store_samples.cpp addSamples | fixed | 回归用例 `test_w2_r6`；Pair 载荷成员引用在 BEGIN IMMEDIATE 写锁内复查(批内引用放行),并发 r… …（全文：EVIDENCE.md「R6」节） |
| EN-25-F08 | P2 | src/dataset/dataset_quality.cpp labelQualityAudit | fixed | label.no_class 只由 sawClass 门控(空/短 classCodes 恰是本告警的场景),不再漏报成 Certified;test_w2_r6::EN-25-F08(空 classCodes 触发告警且推荐≠Certified;带类对照不告警) |
| EN-25-F09 | P2 | src/dataset/leakage_audit.cpp fromJson | fixed | audited_checks 逐名对照 kAllChecks(isKnownLeakageCheck),未知名拒绝 dataset.leakage_report_invalid;test_dataset_w2_r7::EN-25-F09(bogus 拒/诚实过) |
| EN-25-F10 | P2 | src/dataset/split.cpp fromJson | fixed | 回归用例 `test_dataset_w2_r7` "EN-25-F10: leave-one-out manifests number folds past foldCount"；fold 域按方法条件化:fold 方法要求 0<=fold<foldCount(缺 key… …（全文：EVIDENCE.md「R7」节） |
| EN-25-F11 | P3 | src/dataset/split.cpp:1227 | fixed | 删除 QMap::keys() 后冗余 std::sort(死代码,R1/096-02 残留);source pin test_analysis_w2_r7 contract |
| EN-39-F03 | P2 | src/dataset/dataset_version.cpp:108 | already-fixed | rg -nF "sourceAssetsChanged" src/dataset/dataset_version.cp…；git log -S"sourceAssetsChanged" origin/master -- src/datase…；SourceAssetRef/DatasetEntry 均为 defaulted ==(含 r… …（全文：EVIDENCE.md「R7」节） |
| EN-39-F08 | P3 | src/dataset/dataset_store_splits.cpp leakageReportsForSplit | fixed | 回归用例 `test_dataset_w2_r7`；损坏行计数 + qWarning dataset.leakage_report_corrupt… …（全文：EVIDENCE.md「R7」节） |
| X-DATA-01-F04 | P2 | src/dataset/dataset_store.cpp deleteDataset | already-fixed | rg -nF "X-DATA-01-F04" src/dataset/dataset_store.cpp@origin…；git log -S"X-DATA-01-F04" origin/master -- src/dataset/data…；非 draft 检查已移入 BEGIN IMMEDIATE 写事务内(in-code 注释已引… …（全文：EVIDENCE.md「R7」节） |
| X-DATA-01-F16 | P2 | src/dataset/split.cpp fromJson | fixed | 回归用例 `test_dataset_w2_r7` "EN-25-F10: fold-method manifests keep their fold domain"；重复 sample_id 域检查原已存在(本轮用例固化);fold 域完成(见 EN-25-F… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F03 | P2 | src/analysis/segmentation/rs_object_classify.cpp | fixed | 公共 classify 增 X.type()==CV_32F 闸(拒绝消息带 type);test_analysis_w2_r7::EN-30-F03(CV_64F/CV_32S 均拒) |
| EN-30-F04 | P2 | src/analysis/segmentation/rs_class_raster.cpp:468-495 | fixed | 回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"；GDALPolygonize 前 CPLErrorReset,close 后 CPLGetLa… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F05 | P2 | rs_classification_pipeline.{h,cpp} + qgsclassificationmainwindow.cpp | fixed | 回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"；SidecarData.readStatus(Loaded/Missing/Corrupt)+… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F06 | P2 | src/analysis/classification/rs_class_order.cpp fromJsonArray | fixed | 回归用例 `test_analysis_w2_r7` "EN-30-F06: class ids beyond the int range are refused before the conver…"；**审查修正(RV-1 P2 / RV-3)**：`static_cast<int>(1e30… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F07 | P2 | src/analysis/classification/rs_classifier_mlp.cpp | already-fixed | rg -nF "writeSoftmaxRow" src/analysis/classification/rs_cla…；git log -S"writeSoftmaxRow" origin/master -- src/analysis/c…；writeSoftmaxRow 逐元素 isfinite + 全非有限行退化为均匀先验;loa… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F08 | P2 | rs_cross_validation.cpp + rs_spatial_cross_validation.cpp | fixed | 聚类折叠计分:pVal==0(未分类,Hungarian 目标集按构造排除 class 0)不记入正确票——修前 class-0 数据可把未分类票记对;test_analysis_w2_r7::EN-30-F08/F09(修后两折 0.5/0.5,修前 1.0) |
| EN-30-F09 | P2 | src/analysis/classification/rs_spatial_cross_validation.cpp evaluate | fixed | 回归用例 `test_analysis_w2_r7` "EN-30-F10: randomFolds refuses fewer samples than folds"；evaluate 为 needsLabelRemap 后端在 train 侧做 Hungari… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F10 | P2 | src/analysis/classification/rs_spatial_cross_validation.cpp randomFolds | fixed | y.rows<k 直接返回空(必然空 test 折,拒绝退化配置);类样本<k 告警(合法但降级,未分层 CV 语义);test_analysis_w2_r7::EN-30-F10 |
| EN-30-F11 | P2 | src/analysis/classification/rs_post_process.cpp declaredNodataLabel | fixed | 声明 NoData 须为精确整数(floor==v),1.5 不再截断为 1 排除合法类 1;test_analysis_w2_r7::EN-30-F11(类 1 波段存活) |
| EN-30-F12 | P2 | rs_post_process.cpp loadClassMetaData | fixed | .class.json classes 条目 id 非数值({}、{"id":"water"}、{"id":null})跳过,不再塌缩成幻影 class 0;test_analysis_w2_r7::EN-30-F12 |
| EN-30-F14 | P2 | rs_post_process.cpp saveLabelRaster/polygonize | fixed | 回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"；暂存路径进程唯一(CPLGetPID 后缀),并发写同一目标不再共写同一 .tmp~ 后由 r… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F17 | P2 | src/analysis/segmentation/rs_roi_labeler.cpp | fixed | 回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"；segMap 网格必须等于参考栅格网格(refW/refH 对照,否则 typed fail)… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F18 | P2 | rs_roi_labeler.cpp | fixed | 回归用例 `test_analysis_w2_r7` "EN-30-F18"；训练多边形覆盖预算 1e8 像素(georeferenced 包围盒估算,先于 rasteri… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F19 | P2 | rs_training_data_extraction.cpp | fixed | 回归用例 `test_analysis_w2_r7` "EN-30-F19: class values are read per their declared field type"；class 值按字段声明类型读取(OFTInteger 直读;OFTReal 须精确整数;OF… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F20 | P2 | rs_pixel_rasterizer.cpp | fixed | 回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"；bbox 四角 finite 且 \\\|v\\\|<=1e9 预检后才 int cast(近奇异… …（全文：EVIDENCE.md「R7」节） |
| EN-30-F21 | P2 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | 长度闸先行并删除 assert(Debug 构建不再对既定拒绝输入崩溃);test_gcp_transformer 11/11 + test_image_warper_errors 2/2 全绿 |
| EN-30-F22 | P2 | rs_post_process.cpp majorityFilter | fixed | kernelOdd 上限 1024(GUI spinbox 3..7 之外的公共 API 调用方不再能 O(H·W·k²) 挂死);test_analysis_w2_r7::EN-30-F22 |
| EN-30-F23 | P3 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | GCP 列表与 id 串改 std::vector<GDAL_GCP>/vector<QByteArray> RAII 所有,消除逐项 new char[20]/delete[](GDALCreate* 抛异常路径不再泄漏);source pin test_analysis_w2_r8 |
| EN-31-F04 | P2 | rs_simple_segmenter.cpp:379 | already-fixed | rg -nF "quantize" src/analysis/segmentation/rs_simple_segme…；git log -S"quantize" origin/master -- src/analysis/segmenta…；三层防护在位:kernelSize<3 直接跳过平滑;quantize 的 X-EN-02-F… …（全文：EVIDENCE.md「R8」节） |
| EN-40-F01 | P2 | rs_segment_map.cpp float fallback | fixed | 回归用例 `test_analysis_w2_r8`；上界改为严格小于 2^32 的最大 float 4294967040.0f(旧 static_… …（全文：EVIDENCE.md「R8」节） |
| EN-40-F04 | P2 | rs_probability_calibration.cpp fromJson | fixed | platt a/b 与 isotonic x/y 逐元素 isDouble 闸(字符串/布尔/null 不再 toDouble→0.0 把全部概率压平成 0.5),非数值元素拒绝整模型;test_analysis_w2_r8::EN-40-F04 |
| EN-40-F05 | P2 | rs_pixel_window.cpp | fixed | 回归用例 `test_analysis_w2_r8`；逆变换角点 finite 且 \\\|v\\\|<=1e9 预检后才 int cast(极小像素/… …（全文：EVIDENCE.md「R8」节） |
| X-EN-02-F02 | P2 | rs_simple_segmenter.cpp:364-379 | already-fixed | rg -nF "X-EN-02-F02" src/analysis/segmentation/rs_simple_se…；git log -S"X-EN-02-F02" origin/master -- src/analysis/segme…；in-code 注释已引 X-EN-02-F02 的范围闸(非退化/有限 range 才计算… …（全文：EVIDENCE.md「R8」节） |
| X-EN-04-F17 | P2 | rs_classification_project.cpp:52-60 | already-fixed | rg -nF "X-EN-04-F17" src/analysis/classification/rs_classif…；git log -S"X-EN-04-F17" origin/master -- src/analysis/class…；QSaveFile 原子保存(in-code 注释已引 X-EN-04-F17;short w… …（全文：EVIDENCE.md「R8」节） |
| X-EN-04-F24 | P3 | rs_feature_scaler.cpp:103-107 | already-fixed | rg -nF "X-EN-04-F24" src/analysis/classification/rs_feature…；git log -S"X-EN-04-F24" origin/master -- src/analysis/class…；QSaveFile 原子保存(in-code 注释已引 X-EN-04-F24)；`rg -n… …（全文：EVIDENCE.md「R8」节） |
| X-IO-02-F11 | P2 | rs_classification_pipeline.cpp:637 | already-fixed | rg -nF "X-IO-02-F11" src/analysis/classification/rs_classif…；git log -S"X-IO-02-F11" origin/master -- src/analysis/class…；监督 KMeans remap 异常 catch 已改为拒跑(in-code 注释已引 X-I… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F04 | P2 | experiment/evidence.cpp:151-154 | already-fixed | rg -nF "hasEnvironment" src/experiment/evidence.cpp@origin/…；git log -S"hasEnvironment" origin/master -- src/experiment/…；hasEnvironment 以 toJson 的 fields/env_variables… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F05 | P2 | experiment/benchmark_compare.cpp | fixed | dataset/split pin 之后补 definitionDigest 相等闸(不同定义摘要 → incomparable + 原因);test_experiment_w2_r8::EN-26-F05 |
| EN-26-F06 | P2 | experiment/comparison_ext.cpp:330-340 | fixed | 回归用例 `test_experiment_w2_r8` "EN-26-F06: absent support cannot pass an active support gate"；支持度闸激活(threshold>0)时,-1(缺失族/类/类型无效)同样 insuffici… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F07 | P2 | experiment/debugger/timeline_model.cpp:103 | fixed | 回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"；matched_divergent 先于 matched_incomparable 判定(ke… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F08 | P2 | experiment/bridge/lab_report_writers.cpp | fixed | 回归用例 `test_lab_report`；三件套重写改两阶段:全部 payload 先暂存 .tmp~ 并完整验证(write/flus… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F09 | P2 | experiment/debugger/evidence_source.cpp:161 | fixed | 回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"；uintValue >2^53 以精确十进制字符串保留(paramsHash 保持确定性且变为… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F10 | P2 | experiment/experiment_matrix.cpp:503-516 | already-fixed | rg -nF "EN-26-F10" src/experiment/experiment_matrix.cpp@ori…；git log -S"EN-26-F10" origin/master -- src/experiment/exper…；Welford 在线累积(in-code 注释已引 EN-26-F10:两 1e308 不再产… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F11 | P2 | experiment/evaluation.cpp StableSum:847-870 | wontfix-with-reason | 饱和策略为文档化决策(注释引 R2 review P2:MSVC long double==double,t 溢出后继续 Neumaier 会以 -inf 污染补偿并产出 NaN;对真实越过 DBL_MAX 的求和,带符号 inf 即最近可表示值)。补偿"异号加权和回退"需任意精度,超 P2 范围 |
| EN-26-F12 | P2 | experiment/capsule/capsule_io.cpp loadCapsule | fixed | readAll() 前置 256 MiB 上限(超限 typed capsule.too_large),数据集尺寸的 .capsule 不再整读进内存;test_experiment_w2_r8::EN-26-F12(稀疏 257MB 文件即时构造) |
| EN-26-F13 | P2 | experiment/bridge/workflow_experiment_adapter.cpp enable | fixed | 回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"；ensureExperiment 失败 → reset bridge + close stor… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F14 | P2 | experiment/benchmark_runner.cpp fromJson | fixed | 回归用例 `test_experiment_w2_r8`；seed<0 拒绝(experiment.benchmark_result_invalid),… …（全文：EVIDENCE.md「R8」节） |
| EN-26-F15 | P3 | experiment/benchmark_compare.cpp:114-118 | fixed | qFuzzyIsNull → delta.a == 0.0(头文件 a!=0 契约的精确语义;极小非零基线的相对差不再被标记 undefined);test_experiment_w2_r8::EN-26-F15 |
| EN-27-F03 | P2 | reproduction_bundle.cpp compareBundleWithRun | fixed | 回归用例 `test_experiment_evaluation` "portable bundle export refuses typed instead of stamping mode=portable"；指标比较前先比对身份 pin(algorithm id/version、dataset ver… …（全文：EVIDENCE.md「R8」节） |
| EN-27-F04 | P2 | reproduction_bundle.cpp validateBundle | fixed | 回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"；algorithmChecked 参与 Exact 判定(未接线 algorithm_avai… …（全文：EVIDENCE.md「R8」节） |
| EN-27-F05 | P2 | reproduction_bundle.cpp portable export | fixed | 回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"；run artifact 缺失/符号链接/非常规文件逐项命名告警,哈希失败告警带角色与路径(静… …（全文：EVIDENCE.md「R8」节） |
| EN-27-F06 | P2 | reproduction_bundle.cpp portable copy | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；copy 后对**副本**重哈希(copiedDigest),checksums/元数据绑定实… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F07 | P2 | reproduction_bundle_import.cpp:453 | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；twin 查找上限 10 → 1000(仅取 id 的索引扫描;>10 同指纹运行时第 11… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F08 | P2 | reproduction_bundle_import.cpp twin 比较 | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；移除"无 result_fingerprint → twins.first() 幂等吞掉"分支… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F09 | P2 | experiment/repeat_execution.cpp:155-168 | already-fixed | rg -nF "twinScanCapped" src/experiment/repeat_execution.cpp…；git log -S"twinScanCapped" origin/master -- src/experiment/…；损坏/消失 twin 已区分并如实命名(#1333 item 11 注释在位),扫描上限触发时… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F10 | P2 | experiment/run_bridge.cpp handleExecutionEvent | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；m_experimentId 目标闸移入 QMutexLocker 之后(与 setTarge… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F11 | P2 | run_bridge.cpp RunPins::fromJson legacy seed | fixed | 遗留数值 seed 须精确非负整数(floor==raw;"seed":1.5 不再截断为 1);test_experiment_w2_r9::EN-27-F11(1.5/-2 拒,7/seed_hex 正控) |
| EN-27-F12 | P2 | replay_readiness.cpp addArtifactChecks | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；未接线 artifactAvailable 钩子 → 存在性探降级为 Unknown(绝不 p… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F13 | P2 | run_recorder.cpp start | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；Running 写入失败 → Created 行按 markFailed 证据形状写 Fail… …（全文：EVIDENCE.md「R9」节） |
| EN-27-F15 | P3 | experiment_store.cpp promotion INSERT | fixed | 回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"；仅 SQLITE_CONSTRAINT(且非 CONSTRAINT_TRIGGER)报 pro… …（全文：EVIDENCE.md「R9」节） |
| EN-39-F02 | P2 | debugger/snapshot_builder.cpp:92-105 | already-fixed | rg -nF "kCodeEvidenceAbsent" src/experiment/debugger/snapsh…；git log -S"kCodeEvidenceAbsent" origin/master -- src/experi…；证据缺失(Absent)降级为快照可建+警告;其余失败(含损坏 checkpoint 的 kC… …（全文：EVIDENCE.md「R9」节） |
| EN-39-F09 | P3 | capsule/capsule_diff.h 头注释 | fixed | 头文件身份段清单删去 software.revision、reported 段补 software,并注明与实现一致的 EN-39-F09 决策(平台事实=机器上下文非身份);test_experiment_w2_r9 source pin |
| X-DATA-01-F05 | P2 | bridge/lab_report_writers.cpp:655-703 | fixed | R8 的 EN-26-F08 两阶段暂存+rename 即本条引用区域(全 sibling 先落盘验证后统一发布);test_lab_report 回归绿 |
| X-DATA-01-F10 | P2 | reproduction_bundle_import.cpp:1088-1096 | already-fixed | rg -nF "X-DATA-01-F10" src/experiment/reproduction_bundle_i…；git log -S"X-DATA-01-F10" origin/master -- src/experiment/r…；renameReplaceQuiet 原子替换(in-code 注释已引 X-DATA-01-… …（全文：EVIDENCE.md「R9」节） |
| X-DATA-01-F13 | P2 | experiment_store.cpp:165-185 | already-fixed | rg -nF "X-DATA-01-F13" src/experiment/experiment_store.cpp@…；git log -S"X-DATA-01-F13" origin/master -- src/experiment/e…；schema probe fail-closed(in-code 注释已引 X-DATA-01… …（全文：EVIDENCE.md「R9」节） |
| X-DATA-01-F02 | P2 | study/bridge/study_execution_plane.cpp:153-166 | already-fixed | rg -nF "reservedStagedPathFor" src/study/bridge/study_execu…；git log -S"reservedStagedPathFor" origin/master -- src/stud…；reservedStagedPathFor + renameReplaceQuiet(rena… …（全文：EVIDENCE.md「R9」节） |
| X-EN-02-F04 | P2 | study/study_spatial.cpp:69-75 | already-fixed | rg -nF "X-EN-02-F04" src/study/study_spatial.cpp@origin/mas…；git log -S"X-EN-02-F04" origin/master -- src/study/study_sp…；双域比较(in-code 注释已引 X-EN-02-F04;floor 保证整性后直接 dou… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F02 | P2 | agent_ops/task_center_executor.cpp:253-264 | not-reproduced | 回退仅在上一轮询已观察到该 job 为 Succeeded 后触发;Clear Complet… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F10 | P2 | agent_ops/repair_approval.cpp:139-160 | already-fixed | rg -nF "getentropy" src/agent_ops/repair_approval.cpp@origi…；git log -S"getentropy" origin/master -- src/agent_ops/repai…；OS 熵(getentropy/rand_s;in-code 注释已引 MinGW rando… …（全文：EVIDENCE.md「R9」节） |
| AG3-01-F05 | P2 | agent/harness/tool_shortlist.cpp:60-75 | already-fixed | rg -nF "matches every tool downstream" src/agent/harness/to…；git log -S"matches every tool downstream" origin/master --…；非 string tags 丢弃(in-code 注释:"an empty tag match… …（全文：EVIDENCE.md「R9」节） |
| AG3-01-F06 | P2 | agent/harness/context_checkpoint.cpp:462-476 | already-fixed | rg -nF "stale-by-construction" src/agent/harness/context_ch…；git log -S"stale-by-construction" origin/master -- src/agen…；嵌套字段类型闸(object path/string revision → stale-by-… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F03 | P2 | agent/spatial_tools/sample_tools.cpp:374-380 | already-fixed | rg -nF "INVALID_PARAMETER" src/agent/spatial_tools/sample_t…；git log -S"INVALID_PARAMETER" origin/master -- src/agent/sp…；fields[] 逐项 isString 闸 → typed INVALID_PARAMETE… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F07 | P2 | agent/widgets/download_center_widget.cpp:105-135 | already-fixed | rg -nF "QSaveFile" src/agent/widgets/download_center_widget…；git log -S"QSaveFile" origin/master -- src/agent/widgets/do…；16 MiB 上限+entries 上限+QSaveFile 原子写(in-code 注释:"… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F08 | P2 | agent/widgets/output_preview_widget.cpp:169-180 | already-fixed | rg -nF "QFutureWatcher" src/agent/widgets/output_preview_wi…；git log -S"QFutureWatcher" origin/master -- src/agent/widge…；析构 drain 全部 QFutureWatcher(防退出时 libgdal 崩溃;in-c… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F09 | P2 | agent/widgets/output_preview_widget.cpp:93-107 | already-fixed | rg -nF "infinity" src/agent/widgets/output_preview_widget.c…；git log -S"infinity" origin/master -- src/agent/widgets/out…；拉伸范围以 ±infinity 中性种子+有限值扫描(首像素 NaN/Inf 不再毒化;in-… …（全文：EVIDENCE.md「R9」节） |
| AG3-02-F12 | P2 | src/agent/tool_catalog/agent_tool_catalog.cpp searchTools | fixed | 回归用例 `test_agent_tool_catalog` "modality facets are ANY-of"；modalities 由 all-of 改为 ANY-of（anyMatched/break；… …（全文：EVIDENCE.md「R10」节） |
| X-EN-04-F01 | P2 | src/agent/harness/curriculum_catalog.cpp:133-134,205,215,231 | already-fixed | rg -nF "envUtf8" src/agent/harness/curriculum_catalog.cpp@o…；git log -S"envUtf8" origin/master -- src/agent/harness/curr…；路径全程 sicnu::portable::envUtf8/pathFromUtf8/path… …（全文：EVIDENCE.md「R10」节） |
| X-EN-04-F08 | P2 | src/agent/spatial_tools/notifications_tool.cpp:33-36 | already-fixed | rg -nF "X-EN-04-F08" src/agent/spatial_tools/notifications_…；git log -S"X-EN-04-F08" origin/master -- src/agent/spatial_…；`sicnu::portable::envUtf8("SICNU_MCP_WORKSPACE"… …（全文：EVIDENCE.md「R10」节） |
| X-EN-04-F16 | P2 | src/agent/spatial_tools/governance_tools.cpp:1468-1471 | already-fixed | rg -nF "X-EN-04-F16" src/agent/spatial_tools/governance_too…；git log -S"X-EN-04-F16" origin/master -- src/agent/spatial_…；`atomic_fs::renameReplaceQuiet(tempZip, …)` 原子替… …（全文：EVIDENCE.md「R10」节） |
| X-EN-04-F26 | P3 | src/agent/tool_catalog/workspace_containment.h:225-262 | already-fixed | rg -nF "canonicalFilePath" src/agent/tool_catalog/workspace…；git log -S"canonicalFilePath" origin/master -- src/agent/to…；open-then-verify：先 open 取 fd，再 fstat + `/proc/s… …（全文：EVIDENCE.md「R10」节） |
| UI3-02-F05 | P2 | src/app/shell/workflow_session_controller.cpp:963-972 | already-fixed | rg -nF "commitTaskOutput" src/app/shell/workflow_session_co…；git log -S"commitTaskOutput" origin/master -- src/app/shell…；commitTaskOutput 失败 → `stepStatusChanged(target… …（全文：EVIDENCE.md「R10」节） |
| UI3-02-F06 | P2 | src/app/qgsclipboard.cpp:518-535 | needs-product-track | 两种读法：(a) 现契约 #2316/UI-02-F01——不可变换的单要素降级为未变换几何并继续粘贴其余（NothingHappened 惯用法），代价是静默空间错位；(b) 跳过该要素并告警，无错位但静默丢要素。哪侧正确是产品决定，改动即改对外契约 |
| UI3-02-F15 | P2 | src/app/session/crash_record.cpp buildLivePayload/publishLivePayload | fixed | 回归用例 `test_crash_record` "oversized live payload shrinks by entries, never by raw bytes"；旧 `bytes.resize(kLivePayloadBytes - 1)` 按字节截断（切… …（全文：EVIDENCE.md「R10」节） |
| UI3-02-F16 | P2 | src/app/session/recovery_dialog.cpp onDiscard；src/app/main_window.cpp clearAutosaveSidecar | fixed | 回归用例 `test_recovery_dialog` "丢弃 that cannot delete the sidecar is refused"；"删除失败"腿原本未处理——两处 `clearSidecar()` 返回值均被丢弃（D-16）… …（全文：EVIDENCE.md「R10」节） |
| UI3-02-F17 | P2 | src/app/qgis_app_facade.cpp:379-384 | already-fixed | rg -nF "rollBack" src/app/qgis_app_facade.cpp@origin/master…；git log -S"rollBack" origin/master -- src/app/qgis_app_faca…；`if ( !layer->rollBack() && mMessageBar ) pushM… …（全文：EVIDENCE.md「R10」节） |
| UI3-03-F03 | P2 | src/app/workbench/georef_dual_window.cpp:548-567 | fixed | 回归用例 `test_app_w2_r10`；图层绑定从"仅创建工具时"移入 `if (enabled)`——每次启用重绑定（Load So… …（全文：EVIDENCE.md「R10」节） |
| UI3-03-F04 | P2 | src/app/workbench/classification_studio_widget.cpp:49-107,877 | needs-product-track | `rg runMagicWandAt` 生产零调用方（仅 tests/test_classif… …（全文：EVIDENCE.md「R10」节） |
| UI3-03-F05 | P2 | src/app/widgets/cross_section_widget.cpp:123-133 | fixed | 回归用例 `test_app_w2_r10`；`static_cast<int>(std::ceil(length))` 在 length… …（全文：EVIDENCE.md「R10」节） |
| X-IO-01-F02 | P2 | src/app/session/crash_record.cpp:102-107,154,204,239,376 | already-fixed | rg -nF "X-IO-01-F02" src/app/session/crash_record.cpp@origi…；git log -S"X-IO-01-F02" origin/master -- src/app/session/cr…；readFileBounded + parseBounded 全链路（in-code 注释引… …（全文：EVIDENCE.md「R10」节） |
| X-UI-07-F05 | P2 | src/app/widgets/rs_scan_pool.cpp:45 | wontfix-with-reason | wontfix-with-reason（两审 RV-2/RV-3 共同否决首版修复）：首版把… …（全文：EVIDENCE.md「R10」节） |
| VD-01-F01 | P2 | src/core/pal/feature.cpp createCandidates | fixed | 回归用例 `test_app_w2_r10`；`nbPoints < 1` 提前返回，消除空几何上的 `x[0]` 越界读；test_app… …（全文：EVIDENCE.md「R10」节） |
| VD-01-F02 | P2 | src/core/pal/geomfunction.cpp:294 | already-fixed | rg -nF "if ( convexHull.size() < 3 )" src/core/pal/geomfunc…；git log -S"if ( convexHull.size() < 3 )" origin/master -- s…；`if ( convexHull.size() < 3 )` 先于 `pts[convexHu… …（全文：EVIDENCE.md「R10」节） |
| VD-02-F01 | P2 | src/core/plugin_host.cpp:246-254 | already-fixed | rg -nF "reportPluginFailure" src/core/plugin_host.cpp@origi…；git log -S"reportPluginFailure" origin/master -- src/core/p…；Python 插件与已加载插件同名 → reportPluginFailure + retur… …（全文：EVIDENCE.md「R10」节） |
| VD-02-F02 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:3272 | already-fixed | rg -nF "PJ_TYPE_DERIVED_PROJECTED_CRS" src/core/proj/qgscoo…；git log -S"PJ_TYPE_DERIVED_PROJECTED_CRS" origin/master --…；`PJ_TYPE_DERIVED_PROJECTED_CRS` 分支置于 PROJ ≥ 9.2… …（全文：EVIDENCE.md「R10」节） |
| VD-02-F03 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:2990-2992 | already-fixed | rg -nF "codesQueryFailed" src/core/proj/qgscoordinaterefere…；git log -S"codesQueryFailed" origin/master -- src/core/proj…；`codesQueryFailed` → 跳过 authority 同步而非清空列表；test… …（全文：EVIDENCE.md「R10」节） |
| VD-04-F01 | P2 | src/core/qobjectuniqueptr.h | fixed | QObjectParentUniquePtr::reset 自赋值守卫 `if ( p == mChild ) return;`（原实现先 delete 子对象再比较悬垂指针）；两个 reset 重载均带守卫，test_app_w2_r10 pin |
| VD-04-F02 | P2 | src/core/qgis.h qgsDoubleToString | fixed | 回归用例 `test_core_swarm_w5_01`；负 precision 在 double 域计算 `pow(10.0, -double(pre… …（全文：EVIDENCE.md「R10」节） |
| VD-09-F04 | P2 | src/core/textrenderer/qgstextrenderer.cpp:1342-1354 | already-fixed | rg -nF "renderedSymbol" src/core/textrenderer/qgstextrender…；git log -S"renderedSymbol" origin/master -- src/core/textre…；`if ( !renderedSymbol ) break;`；test_app_w2_r10… …（全文：EVIDENCE.md「R10」节） |
| VD-09-F07 | P2 | src/core/vectortile/qgsvectortileutils.cpp:369-372 | already-fixed | rg -nF ".resolved(" src/core/vectortile/qgsvectortileutils.…；git log -S".resolved(" origin/master -- src/core/vectortile…；sprite URL 按 RFC 3986 `url.resolved(sprite)` 解析… …（全文：EVIDENCE.md「R10」节） |
| VD-05-F03 | P2 | src/gui/antigravity_codeeditor_stubs.cpp QgsLayoutHtmlWidget | fixed | 回归用例 `test_processing_w2_r11`；setPageBreakDistance / setUserStylesheetEnabled… …（全文：EVIDENCE.md「R11」节） |
| VD-05-F04 | P2 | 同上 setGuiElementValues | fixed | 回归用例 `test_processing_w2_r11`；程序化 setChecked 只触发 toggled 不触发 clicked，模式切换处理器不… …（全文：EVIDENCE.md「R11」节） |
| VD-07-F01 | P2 | src/gui/vector/qgsvectorlayerproperties.cpp:1066-1076 | already-fixed | git log -S"the first style is not exempt"` → 096194d98c；碰撞循环仅以 `stylesSelected.count() > 1` 为门，第一个样式不再豁… …（全文：EVIDENCE.md「R11」节） |
| VD-09-F08 | P2 | src/gui/auth/qgsauthconfigedit.cpp:37-44 | fixed | 回归用例 `test_processing_w2_r11`；生成的 Ui_QgsAuthConfigEdit 对 `buttonBox` 等指针无初始化（… …（全文：EVIDENCE.md「R11」节） |
| VD-10-F05 | P2 | src/gui/qgsexpressionbuilderwidget.cpp exportUserExpressions_pressed | fixed | 短写检查（#2858）之上：`QFile` + 未检查的 `close()` → `QSaveFile` + `commit()` 门（flush 失败可见；失败/中断不留残缺 JSON 覆盖上次导出）；test_processing_w2_r11 pin |
| EN-06-F02 | P2 | src/processing/framework/provider_algorithm_adapter.cpp:421-445 | wontfix-with-reason | 见 D-12：vendored 基类 `QgsProcessingAlgorithm::pos… …（全文：EVIDENCE.md「R11」节） |
| EN-06-F04 | P2 | src/processing/framework/output_retention.cpp archiveOutputs | fixed | 回归用例 `test_output_retention_archive` "archive sizes unknown-size records from disk in the plan"；元数据未知的记录（sizeBytes<=0）原按 0 计入 2 GiB 预算 → stat 实… …（全文：EVIDENCE.md「R11」节） |
| EN-06-F06 | P2 | src/processing/framework/output_export.cpp exportFileNameFor / 转换重命名 | fixed | 回归用例 `test_output_export_ocr_p1_2834` "export disambiguates case-folded name collisions"；usedNames 键 ASCII 大小写折叠（foldNameKey/reserveName… …（全文：EVIDENCE.md「R11」节） |
| EN-06-F08 | P2 | src/processing/framework/output_committer.cpp commitImpl | fixed | 回归用例 `test_output_committer` "Re-commit to the same stable path drops stale sidecars"；稳定路径存在而新 temp 缺失的 sidecar（.prj/.aux.xml 等）先移为 `… …（全文：EVIDENCE.md「R11」节） |
| EN-06-F09 | P2 | src/processing/framework/output_export.cpp:1312-1346 | fixed | 回归用例 `test_output_export_ocr_p1_2834` "archived record without a ledger row refuses to export"；Archived 记录在 ledger 无对应行时原直接落到 record.path 导出（跳… …（全文：EVIDENCE.md「R11」节） |
| EN-06-F10 | P2 | src/processing/framework/run_record.cpp numericText | fixed | 回归用例 `test_run_record` "Parameter summary keeps >2^53 integers exact"；整数型 jsoncpp 值（isInt64/isUInt64）直接按 64 位打印，不再先过… …（全文：EVIDENCE.md「R11」节） |
| EN-08-F12 | P3 | gdal_tools gdal_dem / gdal_proximity / gdal_sieve / gdal_retile | fixed | 回归用例 `test_processing_w2_r11`；gdal_grid 的 PIXEL_SIZE 域校验早已在位；dem 的 SCALE/ZFAC… …（全文：EVIDENCE.md「R11」节） |
| EN-08-F14 | P3 | native_raster_statistics.h:72-116；raster_statistics.cpp:88-106 | fixed | 两个报告写入器 `QFile` + 未检查 close → `QSaveFile` + `commit()` 门（短写/磁盘满可见）；HTML 标题 `layer->name().toHtmlEscaped()`；test_processing_w2_r11 pin |
| EN-08-F15 | P3 | generic_cli_algorithm.cpp:99-118,253-262,392-398 | fixed | 回归用例 `test_processing_w2_r11`；MergedChannels → SeparateChannels（capturedStder… …（全文：EVIDENCE.md「R11」节） |
| EN-08-F16 | P3 | otb_lsms.cpp:31；otb_segmentation.cpp:105；otb_gray_level_cooccurrence_matrix.cpp | fixed | `-ranger` 由 'f',2 改 'g',15（0.01 网格吸附）；GLCM 校验 MIN<MAX（有限值）并点名两值；test_processing_w2_r11 pin |
| EN-08-F17 | P3 | raster_ndvi.cpp；band_math_algorithm.cpp；spectral_index_algorithm.cpp；native_hillshade.h；toolbox_raster_preflight.h | fixed | 回归用例 `test_processing_w2_r11`；见 D-18：`detail::GdalDatasetScope`（RAII）定义于 pref… …（全文：EVIDENCE.md「R11」节） |
| X-BUILD-01-F03 | P3 | .github/workflows/ci.yml | wontfix-with-reason | 见 D-14：GOAL 硬约束 ci=none 且禁改 .github/workflows/**；该文件不在 #3002 文件表（lists/pr3002-files.txt 无 workflows 条目）；本地构建纪律由 -j2 保证 |
| X-EN-03-F02 | P2 | scripts/windows/build.cmd:176,202 | fixed | 回归用例 `test_processing_w2_r11`；build_offline_bundle.cmd 已改环境变量传参，但 gist 点名的 bu… …（全文：EVIDENCE.md「R11」节） |
| X-EN-03-F03 | P2 | generic_cli / sar_unwrap_provider / local_worker_host；pi bridge | wontfix-with-reason | 见 D-15：在管面均已带进程树终止（generic_cli 取消/超时两分支 `contai… …（全文：EVIDENCE.md「R11」节） |
| X-EN-03-F04 | P2 | src/processing/framework/local_worker_pool.cpp:361-384 | already-fixed | rg -nF "X-EN-03-F04" src/processing/framework/local_worker_…；git log -S"X-EN-03-F04" origin/master -- src/processing/fra…；retireWorker 无条件 `worker->guard.terminateTree(… …（全文：EVIDENCE.md「R11」节） |
| X-BUILD-01-F04 | P2 | tests/test_classify_session_state.cpp:18-19；tests/CMakeLists.txt:8860-8874 | already-fixed | rg -nF "X-BUILD-01-F04" tests/test_classify_session_state.c…；git log -S"X-BUILD-01-F04" origin/master -- tests/test_clas…；见 D-13：文件已 include support/qsettings_redirect.h… …（全文：EVIDENCE.md「R11」节） |
| X-BUILD-01-F05 | P2 | tests/CMakeLists.txt:24191-24198 | already-fixed | rg -nF "X-BUILD-01-F05" tests/CMakeLists.txt@origin/master…；git log -S"X-BUILD-01-F05" origin/master -- tests/CMakeList…；`set_tests_properties(test_catch_forwarding PRO… …（全文：EVIDENCE.md「R11」节） |
| X-BUILD-01-F07 | P3 | tests/test_panel_persistence.cpp:49-64 | already-fixed | rg -nF "X-BUILD-01-F07" tests/test_panel_persistence.cpp@or…；git log -S"X-BUILD-01-F07" origin/master -- tests/test_pane…；ensureApp() 设 pid 唯一 organization + `QStandardP… …（全文：EVIDENCE.md「R11」节） |
| X-BUILD-01-F08 | P3 | tests/CMakeLists.txt（原 :15815,15927） | already-fixed | `rg SICNU_FAULT_REGISTRY_SOURCE tests/ src/ cmake/` 仅剩 test_build_wiring_drift.cpp 的一处注释提及——该变量已不存在于 tests/CMakeLists.txt，"被编入测试"的前提消失 |
| X-TE-01-F05 | P2 | tests/test_georef_window_rpc_mode.cpp ensureApp | already-fixed | merge-base --is-ancestor cc7e16da51 dec0e3d243` 退出码 0；rg -nF "X-TE-01-F05" tests/test_georef_window_rpc_mode.cpp@…；cc7e16da51（已在基线内："xcut X-TE batch: test-trustwo… …（全文：EVIDENCE.md「R12」节） |
| EN-32-F02 | P2 | tools/sample_foundry.cpp verifyDirectory | wontfix-with-reason | wontfix-with-reason（写范围，D-23 更正 / RV-3 P1）：缺陷真实… …（全文：EVIDENCE.md「R12」节） |
| AG3-02-F04 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 | already-fixed | rg -nF "std::adjacent_find( wavelengthsNm" src/agent/spatia…；git log -S"std::adjacent_find( wavelengthsNm" origin/master…；基线 continuum_valid 已含 `std::is_sorted` + `std::… …（全文：EVIDENCE.md「R13」节） |
| AG3-02-F05 | P2 | src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 | already-fixed | rg -nF "WAVELENGTH_UNITS" src/agent/spatial_tools/spectral_…；git log -S"WAVELENGTH_UNITS" origin/master -- src/agent/spa…；基线按 WAVELENGTH_UNITS 换算（um/µm/micrometers/micro… …（全文：EVIDENCE.md「R13」节） |
| AG3-02-F06 | P2 | src/agent/runtime/agent_tool_host.cpp:859-867 | fixed | 回归用例 `test_agent_tool_host` "AG3-02-F06: raster inspect completes off the GUI thread and is delivere…"；execute() 对 `spatial:raster_inspect` / `spatial… …（全文：EVIDENCE.md「R13」节） |
| EN-30-F15 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 回归用例 `test_analysis_w2_r7`；等待循环加墙钟预算 `kMaxRuntimeMs = 60*60*1000`（与 proces… …（全文：EVIDENCE.md「R13」节） |
| EN-30-F16 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:266-277 | fixed | 回归用例 `test_analysis_w2_r7`；`relabelAllVoidSegments` 失败由"仅日志、best-effort、ok… …（全文：EVIDENCE.md「R13」节） |
| EN-40-F02 | P2 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 同 EN-30-F15（同一处：进程树 containment + 60 分钟墙钟预算，死锁/卡 I/O/不退出的 OTB 以 typed 超时结束）；test_analysis_w2_r7 R7 pins |
| EN-40-F03 | P2 | src/analysis/segmentation/rs_multires_segmenter.cpp:399-400 | wontfix-with-reason | wontfix-with-reason：native multires 是整图区域合并算法（4… …（全文：EVIDENCE.md「R13」节） |
| UI3-02-F09 | P2 | src/app/obia/rs_obia_main_window.cpp:1101 | fixed | 回归用例 `test_app_swarm_w4_20`；调用点原丢弃 `parseUncertaintyCsv` 的返回值 → 表头缺失/截断行/非数… …（全文：EVIDENCE.md「R13」节） |
| UI3-02-F12 | P2 | src/app/main_window.cpp:502 | fixed | 回归用例 `test_app_w2_r10`；sidecar writeProject handler 捕获 `catalogEmbedde… …（全文：EVIDENCE.md「R13」节） |
| UI3-02-F13 | P2 | src/app/main_window.cpp:564 | needs-product-track | needs-product-track（两种读法）：(a) 维持现状——autosave 在… …（全文：EVIDENCE.md「R13」节） |
| UI3-03-F02 | P2 | src/app/widgets/roi_statistics_widget.cpp:260,361 | fixed | 回归用例 `test_app_w2_r10`；worker 原在池线程解引用 `self->m_requestEpoch`（`!self`… …（全文：EVIDENCE.md「R13」节） |
| UI3-03-F06 | P2 | src/app/widgets/roi_statistics_widget.cpp:314-317 | fixed | 回归用例 `test_app_w2_r10`；原 `static_cast<int>(std::floor(pxMin))` 先转换再 cl… …（全文：EVIDENCE.md「R13」节） |
| X-IO-02-F03 | P2 | src/app/widgets/spectral_profile_widget.cpp:541 | already-fixed | rg -nF "X-IO-02-F03" src/app/widgets/spectral_profile_widge…；git log -S"X-IO-02-F03" origin/master -- src/app/widgets/sp…；基线 `toLayerCrs` 对 CRS 变换失败返回 `std::nullopt`，两处调… …（全文：EVIDENCE.md「R13」节） |
