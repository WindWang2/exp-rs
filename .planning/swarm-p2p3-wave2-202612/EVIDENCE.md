# EVIDENCE — swarm-p2p3-wave2-202612

Every capability claim = local command + exit code, or explicitly `not-executed`. No CI reads anywhere (hard rule).

## Phase 0 (2026-12-28)

| step | command | exit | result |
|---|---|---|---|
| fetch | `git fetch origin --prune` | 0 | `origin/master = dec0e3d243`（GOAL 快照 535b0b2ba 之后又合入 #3015/#3016 等,log 见 BASELINE.md） |
| auth | `gh auth status` | 0 | logged in as WindWang2 (keyring) |
| open PRs | `gh pr list --state open --limit 50 --json …` | 0 | 仅 #3002（100 文件）；#3015 已合入 |
| PR files | `gh pr view 3002 --json files --jq '.files[].path'` | 0 | 100 paths → `lists/pr3002-files.txt` |
| gists | `gh api gists/<id>` ×5（带认证） | 0×5 | engine 134365B / xcut 40817B / agent 11109B / app 10293B / vendored 10909B |
| vendored gist id | `gh issue view 2858 --json body -q .body` | 0 | `6729979495e649d92b98f21c3e9ed286` |
| wave1 PR bodies | `gh pr view 3004..3012 --json number,body` ×9 | 0×9 | 处置表 183 行 → 19 untouched / 3 out-of-universe / **161 disposed** → `lists/wave1-disposed.txt` |
| parse | `python3 /tmp/w2-scripts/build_worklist.py` | 0 | 463/125/26/28/26 全对齐;worklist 494 actionable + 13 deferred-3002 |
| shard | greedy fill（layer order） | 0 | `lists/shards.tsv` R2–R11 ×24 + R12×2;remainder 252 |
| gate9 pre-check | `grep -E "尽量|适当|必要时|合理|充分|酌情" …/GOAL.md \| grep -vc "grep -E"` | 0 | **0** ✓ |
| vendored 判定 | `git log --name-only --format= 6dd11772ce..origin/master -- src/core/ src/gui/ \| sort -u` | 0 | 2212 本地修改文件;14 条 actionable VD 全部 in-scope |
| review 读件 | goal-template 存在性断言节 :246+;PR3007/3008 处置表;#2880 PR_BODY 范式 | — | 完成 |

**Phase 0 step 8（本机基线定向运行）**：R2 基线见下方小节（Phase 0 时 origin/master=dec0e3d243；rebase 后基线为 08653f39d8，全量重建与定向复跑见 Phase 7）。

### Configure record

- Preset: `linux-dev`（D-2;GOAL 的 `build-dev` 不存在于 CMakePresets.json——preset 列表实测 `['base','linux-dev','win-dev','dev-default','offline-lab','ci-fast','ci-full','sanitizer-debug','release-package']`）。
- Configure exit code: 0（Phase 0 首次配置；rebase 后重新 `cmake --preset linux-dev` → exit 0，"Generating done (45.6s)"，见 Phase 6）
- CPU/RSS 采样：`ps`/`uptime` 可测 → 硬约束适用。

### R2 基线（src/data + src/runtime 定向目标）

Phase 0 在 dec0e3d243 上配置并构建 R2 邻域目标（`cmake --preset linux-dev` exit 0；`ninja -j2` 目标 test_data_w2_r2/test_runtime_w2_r2 邻域 exit 0；`ctest -j1` 定向 → 35/36，唯一非绿 `test_plugin_ui_schema_host` 为当时环境项，R3 起绿）。逐 lane 数字见各轮小节与 Phase 5。

### OUT_OF_SCOPE

- REMAINDER 252 条（processing 112 / operators 84 / cli 31 / scripts 21 / 杂项 4）：不在本封闭清单内，留 wave 3（`lists/shards.tsv` REMAINDER 行）。
- 写范围外残留（wontfix-with-reason + 路由）：`tools/**`（EN-32-F02，补丁见 EN-32-F02-PATCH.md）、`pi/**`（X-EN-03-F03 的 Pi bridge stop 裸 kill）、`.github/workflows/**`（X-BUILD-01-F03）、`cmake/**`（D-10 各条）、`scripts/local-gate.sh`（D-6：只执行不改）。
- 审查确认不改的预先存在项：build.cmd `:cache_line` 百分号插值；test_python_plugin_manager 固定等待；ensureGdalInit 无 profile 隔离（~40 条 lane 同模式）。

### 预算行

- 未触发：全程 -j2/ctest -j1；终版复验时 `uptime` load average 10.13 / 9.79 / 9.24（16 核 → 0.63× 核）、RSS 已用 12 / 62 G（19%），均未达降档阈值（1.5× 核 / 70%），详见 Phase 7「预算行复核」。

## Round log

| round | shard | items | verdicts | commit | evidence |
|---|---|---|---|---|---|
| R1 | 清单解析 + 分片 | — | — | d7ec5f12df / 47090fb191 | BASELINE.md、lists/ |
| R2 | src/data(20)+src/runtime(4) | 24 | fixed 16 · already-fixed 3 · wontfix-with-reason 3 · needs-product-track 2 | 344b70f250 | 见下节 R2（累计 24/255） |
| R3 | runtime(5)+sdk(7)+plugins(6)+providers(6) | 24 | fixed 11 · already-fixed 7 · not-reproduced 3 · wontfix-with-reason 3 | dc0f736b44 | 见下节 R3（累计 48/255） |
| R4 | providers(4)+python(15)+geospatial(5) | 24 | fixed 9 · already-fixed 7 · not-reproduced 1 · wontfix-with-reason 2 · needs-product-track 5 | 0e074fe850 | 见下节 R4（累计 72/255） |
| R5 | geospatial(24) | 24 | fixed 19 · already-fixed 1 · wontfix-with-reason 1 · needs-product-track 3 | 051d0e7487 | 见下节 R5（累计 96/255） |
| R6 | geospatial(16)+dataset(8) | 24 | fixed 15 · already-fixed 7 · wontfix-with-reason 2 | c84886a9f9 | 见下节 R6（累计 120/255） |
| R7 | dataset(7)+analysis(17) | 24 | fixed 21 · already-fixed 3 | 26a9a287c5 | 见下节 R7（累计 144/255） |
| R8 | analysis(9)+experiment(15) | 24 | fixed 16 · already-fixed 7 · wontfix-with-reason 1 | 1458481b7b | 见下节 R8（累计 168/255） |
| R9 | experiment(14)+study(2)+agent_ops(2)+agent(6) | 24 | fixed 10 · already-fixed 13 · not-reproduced 1 | ad1621cc7b | 见下节 R9（累计 192/255） |
| R10 | agent(1)+xcut(6)+app(8)+vendored(9) | 24 | fixed 8 · already-fixed 13 · wontfix-with-reason 1 · needs-product-track 2 | 6875d91d5c | 见下节 R10（累计 216/255） |
| R11 | vendored(5)+engine(11)+xcut(8) | 24 | fixed 15 · already-fixed 6 · wontfix-with-reason 3 | c2ab1a7989 | 见下节 R11（累计 240/255） |
| R12 | tools(1)+tests(1) | 2 | already-fixed 1 · wontfix-with-reason 1 | 81783d22a6（R12 尾片 + Phase 5 回归闭合） | 见下节 R12（累计 242/255） |
| R13 | #3002 合入后回清单的 13 条 | 13 | fixed 8 · already-fixed 3 · wontfix-with-reason 1 · needs-product-track 1 | 7da6c6a87f | 见下节 R13（累计 255/255） |


### R2 (src/data 20 + src/runtime 4) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-27-F14 | src/data/artifact_object_pool.cpp:420 | fixed | forgetExecution 传播 stepFailed/markTrash 失败;`test_data_w2_r2` "EN-27-F14"（DROP TABLE 后 forget=false） |
| EN-28-F01 | src/data/governance/governance_store.cpp:983-1017 | already-fixed | sqlite3_backup step/finish 双检（:1030-1033）+ saveStoreAs 失败即 close 不落部分索引（workspace_service.cpp:167-172）;中途失败由 SQLite backup 回滚保障；`rg -nF "sqlite3_backup" src/data/governance/governance_store.cpp@origin/master → L1027`；`git log -S"sqlite3_backup" origin/master -- src/data/governance/governance_store.cpp → 353be94a05（基线内）` |
| EN-28-F02 | src/data/governance/metadata_pipeline.cpp:223-236 | fixed | 读取失败(digest 空)→ ++failed,不再盖 verified/fresh 戳;`test_data_w2_r2` "EN-28-F02"（chmod 000 场景） |
| EN-28-F03 | src/data/execution_fingerprint.cpp:651-658 | fixed | pool 对象 msecs 改为实际 stat（artifact_object_pool.cpp:393 注释块）,避免 mtime 漂移后 pool serve 永久失配；回归用例 `test_data_w2_r2` "EN-28-F03: lookupExecution reports the pool file's current mtime, not the store snapshot"（test_data_w2_r2.cpp:350） |
| EN-28-F04 | src/data/execution_fingerprint.cpp:708-710 | fixed | storeExecution 驱逐 victim 时清其全部 path claims;`test_data_w2_r2` "EN-28-F04"（改前同序 store 会误删复活条目） |
| EN-28-F05 | src/data/derivation_record.cpp:400-408 | wontfix-with-reason | 纯域边界重构;lineage.valueDomain="temporal_collection" 已显式区分,改动触及持久化 lineage 契约,风险>收益 |
| EN-28-F06 | src/data/execution_fingerprint.cpp:747-767 | wontfix-with-reason | 持锁 put() 是吞吐债非缺陷;移锁外引入新并发面,无既有错误行为 |
| EN-29-F03 | src/data/providers/gdal_raster_source_provider.cpp:94 | fixed | importRemote 将 s3://→/vsis3/、gs://→/vsigs/ 规范化注册（import_center.cpp）;`test_data_w2_r2` "EN-29-F03" |
| EN-29-F04 | src/data/providers/virtual_raster_source_provider.cpp:1127-1145 | fixed | sweep 移至 GDALOpen 成功之后（失败不再破坏上一代中间文件）;静态序断言 `test_runtime_w2_r2` "EN-29-F04";运行时注入需 data→runtime 依赖反转,记 DECISIONS |
| EN-29-F05 | src/data/governance/retention_records.cpp:23 | fixed | fromJson 数值字段严格 isDouble+有限+≤2^53,否则 nullopt;`test_data_w2_r2` "EN-29-F05" |
| EN-29-F06 | src/data/governance/repro_bundle.cpp:175 | fixed | 清单场景不可达:exportBundle 对非空输出目录整体拒绝(repro_bundle.cpp:126-137 occupancy guard 先于任何拷贝);digest 命中守卫(isFile+size)已补强为纵深防御;`test_data_w2_r2` "EN-29-F06" 钉守卫契约；目标位仅信任 isFile+size 相符,否则删除重拷;目录占据→告警+引用退化;`test_data_w2_r2` "EN-29-F06"（两子案例） |
| EN-29-F07 | src/data/governance/workspace_validator.cpp:194 | fixed | orphanResults(maxDiagnostics+1) 封顶加载;随 "EN-29-F08" 用例同跑孤儿节；回归用例 `test_data_w2_r2` "EN-29-F07: the orphan scan is bounded by the diagnostic cap"（test_data_w2_r2.cpp:398） |
| EN-29-F08 | src/data/governance/workspace_validator.cpp:133 | fixed | datasets(0)/results(0) 全量扫描+stepFailed→store.scan_failed 告警;`test_data_w2_r2` "EN-29-F08"（502 数据集,第 502 个缺成员,改前漏报） |
| EN-29-F09 | src/data/governance/workspace_service.cpp:1026 | needs-product-track | 2s 正向完整性缓存窗口内的存储损坏:(a)保存失败关店 (b)照写并在 payload 标注 degraded——两种读法改变对外保存契约,待产品裁决 |
| EN-29-F10 | src/data/virtual_raster_recipe.cpp:263 | fixed | noDataFillValue 存在时必须 isDouble;`test_data_w2_r2` "EN-29-F10" |
| EN-29-F11 | src/data/import_session.cpp:379 | fixed | 删除 anyAdmissible 死变量;`test_data_w2_r2` "EN-29-F11" 契约钉 |
| X-DATA-01-F14 | src/data/execution_fingerprint.cpp:553-586 | wontfix-with-reason | size+mtime 是源码注释声明的刻意代理（:557-562）,逐字节哈希使缓存失效,同毫秒同长度篡改属带外破坏场景 |
| X-EN-06-F11 | src/data/execution_identity_bridge.cpp:137 | already-fixed | SessionEntry.probeStarted newer-wins（:63-68 注释引用本 id;store() :88-90 旧探测落败）；`rg -nF "probeStarted" src/data/execution_identity_bridge.cpp@origin/master → L65`；`git log -S"probeStarted" origin/master -- src/data/execution_identity_bridge.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F12 | src/data/providers/remote_source_cache.cpp:423 | already-fixed | decodedKey 先解码再比对（:424-433 注释引用本 id）；`rg -nF "X-EN-06-F12" src/data/providers/remote_source_cache.cpp@origin/master → L424`；`git log -S"X-EN-06-F12" origin/master -- src/data/providers/remote_source_cache.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F15 | src/data/source_descriptor.cpp:19 | needs-product-track | SourceKey 纳入 authConfigId 改变持久化去重身份:(a)按认证身份拆分（修正确性） (b)维持 URL 级去重（保连续性）——两种读法待产品裁决 |
| EN-20-F09 | src/runtime/chunk/resumable_tile_run.cpp:524 | fixed | sizing 门改 bufferElementCountChecked();`test_runtime_w2_r2` "EN-20-F09"（改前 runtime_error,改后 overflow_error 且拒绝包回绕） |
| EN-20-F10 | src/runtime/chunk/tile_checkpoint.h:83 | fixed | chunk 家族 FNV 基 1469598103934665603→标准 …6037（checkpoint/scratch/disk-tile 三文件+test_chunk_contract_11 oracle 同步）;`test_runtime_w2_r2` "EN-20-F10"（标准向量 0xaf63dc4c8601ec8c） |
| EN-21-F01 | src/runtime/observability/trace.cpp:285 | fixed | create_directories 走 pathFromUtf8 平台路径策略;`test_runtime_w2_r2` "EN-21-F01"（非 ASCII 目录写入） |
| EN-21-F06 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 删除 ModelSessionPool 拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06"（type_traits 静态断言） |

R2 小计：fixed 16 · already-fixed 3 · wontfix-with-reason 3 · needs-product-track 2 = 24。累计 24/255。

（每轮小节：`git status --porcelain` 全文 + 定向测试输出摘要 + 逐条处置。）

### R3 (runtime 5 + sdk 7 + plugins 6 + providers 6) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-21-F21 | src/runtime/gpu/gpu_plane.cpp:242-248 | fixed | VramRollback RAII 守卫(make_shared/push_back 抛出即回滚 VRAM);source-contract 钉 `test_runtime_w2_r2` "wave-2 source contracts" |
| EN-21-F22 | src/runtime/gpu/gpu_plane.cpp:215-221 | wontfix-with-reason | 源码注释(:216-218)声明 warm 槽位公平上限为刻意设计,回收路径是 evictStale;自动驱逐健康 warm 会话=策略变更 |
| EN-21-F23 | src/runtime/exec/execution_governor.cpp:227-231 | wontfix-with-reason | 源码注释(:224-226)"catch the ledger up…Do not re-admit" 为记账设计,deleter 对称扣减;瞬态超账有池容量上界 |
| EN-21-F24 | src/runtime/observability/observability_export.cpp:15-31 | fixed | =+-@\t\r 前缀字段引号+' 前缀保护;`test_observability_export` "EN-21-F24" |
| EN-38-F02 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 与 EN-21-F06 同位置,本轮已删除拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06" type traits |
| EN-22-F01 | src/sdk/exprs/plugin_index.cpp:72 | already-fixed | 现码 :73 pathFromUtf8、:84/:87/:100 pathToUtf8,窄编码缝已消除；`rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin/master → L73`；`git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plugin_index.cpp → 17f816c091（基线内）` |
| EN-22-F04 | src/sdk/exprs/plugin_discovery.cpp:65 | already-fixed | 缓存键 = size+FNV 内容指纹(:67-90),注释 :59-66 明文关闭同 tick 同长度伪造；`rg -nF "fingerprint" src/sdk/exprs/plugin_discovery.cpp@origin/master → L59`；`git log -S"fingerprint" origin/master -- src/sdk/exprs/plugin_discovery.cpp → ed21700989（基线内）` |
| EN-22-F08 | src/sdk/exprs/external_process.h:59 | fixed | effectiveTimeoutSeconds constexpr(≤0→3600),run() 两处调用点;`test_exprs_external_process` "EN-22-F08"；**审查注记(RV-2 §3)**：plugin_manifest 仍允许 timeout 0 = "使用默认（3600 s）"，与本修复一致，不是不一致（D-36） |
| EN-23-F02 | src/sdk/exprs/plugin_package.cpp:126-131 | fixed | 拷贝后 !output\|\|input.bad() 检查,截断文件不再伪装成功;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:188） |
| EN-23-F08 | src/sdk/exprs/plugin_registry.h:74 | fixed | setContributionSink/setHostProcessRuntime/hostProcessRuntime 移出内联,经 gRegistryMutex 加锁;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:192） |
| EN-23-F09 | src/sdk/exprs/plugin_ui_schema.cpp:127-131 | not-reproduced | 现码递归在 && 左侧,每个 child 都被校验;`test_plugin_ui_schema` "EN-23-F09" 双坏 child 完整性钉；**最小复现尝试**：按 gist 场景构造"组内两个 child 均失败"的 UI schema 走校验 → 当前代码两个坏 child 都被报出（递归在 && 左侧，短路不吞后续 child）：tests/test_plugin_ui_schema.cpp:317 "EN-23-F09: every child of a failing group is validated" 在当前代码通过；缺陷不在当前代码中 |
| X-EN-04-F05 | src/sdk/exprs/plugin_index.cpp:72,83,86,99 | already-fixed | 同 EN-22-F01；`rg -nF "pathFromUtf8" src/sdk/exprs/plugin_index.cpp@origin/master → L73`；`git log -S"pathFromUtf8" origin/master -- src/sdk/exprs/plugin_index.cpp → 17f816c091（基线内）` |
| EN-24-F02 | src/plugins/framework/plugin_runtime_host.cpp:588-590 | fixed | 传播 storePluginModelRuntimeFactory 的 first-owner 拒绝;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:198） |
| EN-24-F05 | src/plugins/framework/plugin_runtime_host.cpp:593-601 | fixed | return registerExecutor 结果;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:198） |
| EN-24-F06 | src/plugins/host/plugin_host_session.cpp:218-247 | wontfix-with-reason | Windows 分支;本 track 无 Windows 编译验证面;quota 失败即拒 spawn 在嵌套 job/老 OS 环境有误伤面,风险>收益,留 Windows-capable track |
| EN-39-F01 | src/plugins/framework/data_provider_registry.h:46-50 | already-fixed | #1449:find() 返回 shared_ptr 共有句柄(:46-50 注释),卸载竞态已闭；`rg -nF "1449" src/plugins/framework/data_provider_registry.h@origin/master → L50`；`git log -S"1449" origin/master -- src/plugins/framework/data_provider_registry.h → c8c463d228（基线内）` |
| X-EN-04-F04 | src/plugins/host/plugin_host_process_runtime.cpp:33-36 | already-fixed | #2783:GetModuleFileNameW 宽 API + 容量倍增至 32768；`rg -nF "GetModuleFileNameW" src/plugins/host/plugin_host_process_runtime.cpp@origin/master → L46`；`git log -S"GetModuleFileNameW" origin/master -- src/plugins/host/plugin_host_process_runtime.cpp → 39584c0c7f（基线内）` |
| X-EN-05-F06 | src/plugins/framework/plugin_ui_schema_host.cpp:89 | already-fixed | :93-110 注释引用本 id + try/catch 吸收 delegate 异常；`rg -nF "X-EN-05-F06" src/plugins/framework/plugin_ui_schema_host.cpp@origin/master → L93`；`git log -S"X-EN-05-F06" origin/master -- src/plugins/framework/plugin_ui_schema_host.cpp → 79cb150550（基线内）` |
| EN-19-F10 | src/providers/wms/qgswmscapabilities.cpp:44 | fixed | redactWmsUriForLog(:44/:69/:621 三处日志);source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:205） |
| EN-20-F03 | src/providers/wms/qgswmsprovider.cpp:4496 | not-reproduced | :4695-4699 forceRefresh 已按 scale+extent 双键失效；**最小复现尝试**：走读 `getLegendGraphic(scale, forceRefresh, visibleExtent)`（origin/master qgswmsprovider.cpp:4682-4699）：`forceRefresh |= mGetLegendGraphicScale != scale` 与 `|= mGetLegendGraphicExtent != mapExtent` 两个独立键，同 scale 不同 extent 必然重取 → gist 所述"按 scale 单键失效"不在当前代码中；`rg -nF "mGetLegendGraphicExtent != mapExtent" src/providers/wms/qgswmsprovider.cpp@origin/master → L4699` |
| EN-20-F04 | src/providers/wms/qgswmsprovider.cpp:1884-1898 | fixed | zmin/zmax clamp [0,30];source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:210） |
| EN-20-F05 | src/providers/wms/qgswmsprovider.cpp:4044 | not-reproduced | featuresMap 指针归局部 QgsGml/解析器所有,qgsgml.cpp:418-428 析构 delete;featureStore 为拷贝；**最小复现尝试**：走读 GetFeatureInfo 解析路径——featuresMap 由局部 QgsGml/解析器对象持有并在析构中释放（src/core/qgsgml.cpp，`rg -nF "featuresMap" src/core/qgsgml.cpp@origin/master` 命中），provider 侧 featureStore 为 QMap 值语义拷贝，无裸指针逃逸；每 feature 的 WKB 为一次性局部缓冲 → 无可复现的泄漏/悬垂 |
| EN-20-F06 | src/providers/wms/qgswmsprovider.cpp:4702 | already-fixed | X-EN-06-F13 跳数上界基建,redirectHopsInRequest ×7 处使用；`rg -nF "redirectHopsInRequest" src/providers/wms/qgswmsprovider.cpp@origin/master → L109`；`git log -S"redirectHopsInRequest" origin/master -- src/providers/wms/qgswmsprovider.cpp → 21d05d5afe（基线内）` |
| EN-20-F07 | src/providers/wms/qgswmsprovider.h:760 | fixed | recordError/recordCacheHit/recordCacheMiss/statForUri 全部走 sDataMutex;调用点更新;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 source contracts: error-propagation guards stay in place"（test_runtime_w2_r2.cpp:215） |

R3 小计：fixed 11 · already-fixed 7 · not-reproduced 3 · wontfix-with-reason 3 = 24。累计 48/255。

### R4 (providers 4 + python 15 + geospatial 5) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-20-F08 | src/providers/wms/qgsxyzconnection.cpp:75 | fixed | 去掉 static_cast<int> 截断,settings double 直载;source-contract 钉 `test_runtime_w2_r2` R4 组 |
| EN-20-F11 | src/providers/wms/qgswmsprovider.cpp:4731/5336 | needs-product-track | GetMap/GetTile/GetLegend/FeatureInfo 响应体无上限:(a) 每请求类固定字节帽(可能拒合法大图) (b) 按 w×h×4×slack 推导帽(需逐路径管线+abort 语义)——两种读法待产品裁决;capabilities 已有 receive 端帽可循 |
| X-EN-06-F13 | src/providers/wms/qgswmscapabilities.cpp:2673 | already-fixed | :2731-2752 kMaxHops=5 预算 + 自环拒绝 + 凭据不跨源转发("fresh URLs each time" 明文在注释)；`rg -nF "X-EN-06-F13" src/providers/wms/qgswmscapabilities.cpp@origin/master → L2721`；`git log -S"X-EN-06-F13" origin/master -- src/providers/wms/qgswmscapabilities.cpp → 21d05d5afe（基线内）` |
| X-EN-06-F14 | src/providers/wms/qgswmsprovider.cpp:4720/5336 | fixed | tiled handler 三个裸 URL 日志点(:5303/:5364/:5369)补 redactLocatorForDisplay;source-contract 钉；回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"（test_runtime_w2_r2.cpp:243） |
| EN-23-F01 | src/python/isolated/app_interface_bridge.cpp:195-210 | already-fixed | 混合 dtype 回退(:169-182)+逐带 elemSize(:210-213,#1917);misaligned 路径不可达；`rg -nF "elemSize" src/python/isolated/app_interface_bridge.cpp@origin/master → L170`；`git log -S"elemSize" origin/master -- src/python/isolated/app_interface_bridge.cpp → 7890ac3883（基线内）` |
| EN-23-F04 | src/python/isolated/python_ipc_server.cpp:263-287 | fixed | 无法解析的行→按 id 打捞/最旧 in-flight 兜底,typed -32700 立即失败;`test_python_plugin_manager` "EN-23-F04" |
| EN-23-F05 | src/python/isolated/python_worker_process.cpp:27-31 | fixed | stdout drain-and-discard + 计数器;`test_python_plugin_manager` "EN-23-F05"(2.4MB 噪声脚本) |
| EN-23-F06 | src/python/isolated/python_ipc_server.cpp:458-465 | already-fixed | worker 线程不再预读 hasClient,send marshalled 到 home 线程(:468-471 注释即 X-EN-05-F04 修复)；`rg -nF "hasClient" src/python/isolated/python_ipc_server.cpp@origin/master → L69`；`git log -S"hasClient" origin/master -- src/python/isolated/python_ipc_server.cpp → 9d87e65263（基线内）` |
| EN-23-F07 | src/python/isolated/python_worker_process.cpp:130-135 | needs-product-track | 同步 waitForStarted(500):(a) 保持同步契约(UI 卡 ≤500ms 有界) (b) async start API(改动全部调用方与崩溃恢复)——契约级改动待产品裁决 |
| EN-23-F10 | src/python/qgis_python.cpp:499-506 | needs-product-track | SICNU_EMBED_PYTHON=OFF 为默认;启用时仍在宿主 Py_Initialize 与"GUI 不嵌入"硬契约的张力:(a) opt-in lane 属白名单 (b) 移除嵌入路径——待产品裁决 |
| EN-24-F04 | src/python/sdk/exprs/plugin.py:143-149 | needs-product-track | 参数 maximum 缺失:插件侧 clamp vs host 侧 AlgorithmDescriptor 契约——两种读法待产品裁决 |
| EN-24-F08 | src/python/scripts/worker_daemon.py:721-739 | fixed | ui.test_register_action 门控 SICNU_WORKER_TEST_UI=1(spawn 白名单转发 + 测试置位);`test_python_plugin_manager` ui 用例保持绿 |
| EN-39-F04 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | std::call_once 幂等注册(:51-61,X-EN-05-F13 注释声明进程级所有为其设计)；`rg -nF "call_once" src/python/isolated/python_plugin_host.cpp@origin/master → L59`；`git log -S"call_once" origin/master -- src/python/isolated/python_plugin_host.cpp → 7b61e3d92d（基线内）` |
| EN-39-F05 | src/python/sicnu_python_console.cpp:21-23 | wontfix-with-reason | SICNU_EMBED_PYTHON=OFF 下不可本机编译验证;死状态清理属装饰性,盲改 off-lane 风险>收益,留 embedded-python track |
| EN-39-F06 | src/python/sicnu_python_runner.cpp:7-24 | wontfix-with-reason | 同上(off-lane 不可验证;诊断保留改动留 embedded-python track) |
| EN-39-F07 | src/python/sdk/exprs/models.py:16 | fixed | __init__.py 导入 model() 并入 __all__;本机 `python3 -I` 导入断言 exit 0；回归用例 `test_w2_r6` "EN-39-F07: the exprs package re-exports model() in __all__"（test_w2_r6.cpp:744） |
| X-EN-05-F13 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | 同 EN-39-F04(call_once 幂等注册)；`rg -nF "X-EN-05-F13" src/python/isolated/python_plugin_host.cpp@origin/master → L53`；`git log -S"X-EN-05-F13" origin/master -- src/python/isolated/python_plugin_host.cpp → 7b61e3d92d（基线内）` |
| X-EN-05-F04 | src/python/isolated/python_ipc_server.cpp:458 | already-fixed | :468-471 注释引用本 id；`rg -nF "X-EN-05-F04" src/python/isolated/python_ipc_server.cpp@origin/master → L468`；`git log -S"X-EN-05-F04" origin/master -- src/python/isolated/python_ipc_server.cpp → de17211a81（基线内）` |
| X-EN-05-F05 | src/python/isolated/python_ipc_server.cpp:576 | already-fixed | :578-584 注释引用本 id,快照改走互斥；`rg -nF "X-EN-05-F05" src/python/isolated/python_ipc_server.cpp@origin/master → L578`；`git log -S"X-EN-05-F05" origin/master -- src/python/isolated/python_ipc_server.cpp → de17211a81（基线内）` |
| EN-16-P3-1 | src/geospatial/fabric/mirror.cpp:390-414 | not-reproduced | steal 路径 :428-447 已有 aside 后内容复验 + no-replace 还原;"移走新 lock"被恢复路径闭合；**最小复现尝试**：走读 steal 分支（origin/master mirror.cpp:426-447）：aside 名含 breaking 标识，移走后复验内容，失败按 no-replace 还原——"后来的 waiter 移走新 lock"被 :430 的 aside + 复验闭合；`rg -nF "\.breaking\." src/geospatial/fabric/mirror.cpp@origin/master → L430` |
| EN-16-P3-10 | src/geospatial/cog/cog_remote.cpp:190-195 | needs-product-track | NetworkError 分类需 GDAL 错误类别管线(现 validateCog 一律 OpenFailed+details)——扩 taxonomy vs 维持现状待产品裁决 |
| EN-16-P3-11 | src/geospatial/catalog/asset_query.cpp:343 | fixed | 比较器 bInstant.ok→aInstant.ok;`test_io_catalog_query` "EN-16-P3-11"(改前 unparseable 排最前) |
| EN-16-P3-12 | src/geospatial/catalog/asset_query.cpp:145-175 | fixed | 全字段 isString/isBool/isNumeric 守卫→GeoError;`test_io_catalog_query` "EN-16-P3-12" |
| EN-16-P3-13 | src/geospatial/convert/raster_convert.cpp:196-205 等 3 处 | fixed | reservedStagedPathFor 前移至 options 分配前;source-contract 钉(3 处顺序断言)；回归用例 `test_runtime_w2_r2` "wave-2 R4 source contracts: conversion and WMS guards stay in place"（test_runtime_w2_r2.cpp:228） |

R4 小计：fixed 9 · already-fixed 7 · not-reproduced 1 · wontfix-with-reason 2 · needs-product-track 5 = 24。累计 72/255。

### R5 (geospatial 24) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-16-P3-2 | fabric/chunk_plan.cpp:178 | fixed | 删除只写不读的 timeIndices(两处);孤儿清理；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:789） |
| EN-16-P3-3 | fabric/chunk_plan.h:74-82 | fixed | CubeChunkShape::toJson 序列化 perDimension;roundtrip 钉见回归用例；回归用例 `test_io_fabric_multidim_11` "EN-16-P3-3: CubeChunkShape::toJson carries perDimension overrides"（test_io_fabric_multidim_11.cpp:408） |
| EN-16-P3-4 | fabric/catalog_service.h:67-75 | fixed | aliasPredicate 改 atomic_store/load(shared_ptr),并发读不再撕裂；回归用例 `test_w2_r6` "EN-16-P3-4: aliasing a cancel predicate while workers poll it stays well-defined"（test_w2_r6.cpp:664） |
| EN-16-P3-5 | doctor/data_doctor_batch.cpp:28-33 | fixed | cancelled-before-examined 的 findings 初始化为空 array；回归用例 `test_w2_r6` "EN-16-P3-5: a cancelled-before-examined doctor item still carries a findings array"（test_w2_r6.cpp:610） |
| EN-16-P3-6 | doctor/data_doctor.cpp:202-207 | fixed | 空路径走 finalizeDoctorReport 统一尾巴(remediation 形状一致)；回归用例 `test_io_doctor` "EN-16-P3-6: an empty-path report carries the shared remediation tail"（test_io_doctor.cpp:321） |
| EN-16-P3-7 | doctor/data_doctor.cpp:392 | fixed | 内联 palette/QA 启发替换为 resamplingCategoryFor(meta)==Categorical；**审查修正(RV-2 P1)**：分类器是数据集级，改为逐波段询问（`bandMeta.bands.assign(1, band)`），混合栅格只标记类别波段；行为用例 test_w2_r6::"EN-16-P3-7"（3 波段、仅 Band 2 带 Classification 角色 → 恰 1 条 finding）（D-27） |
| EN-16-P3-8 | cog/cog_batch.cpp:124-127 | fixed | worker lambda 整体 catch(...)(onProgress/外层谓词抛出不再 terminate;线程创建侧已由 X-EN-05-F07 修)；回归用例 `test_w2_r6` "EN-16-P3-8: a throwing COG batch progress callback does not terminate the process"（test_w2_r6.cpp:593） |
| EN-16-P3-9 | cog/cog_batch.cpp:33-41 | wontfix-with-reason | "phase-boundary budget" 已是设计粒度(:39 注释);GDAL 结构校验中加取消缝会碎化校验器,风险>收益 |
| EN-16-P3-14 | convert/raster_convert.cpp:307/335/343 | fixed | nodata join 改 %.17g formatDouble;单轴 resolution 改 typed 拒绝;-tr/-te 已有 %.17g(R29-T02)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:273） |
| EN-16-P3-15 | doctor/env_doctor.cpp:101-132 | fixed | 探针文件名加进程内 serial（`std::atomic` 计数，pid 不再唯一）；回归用例 `test_w2_r6` "EN-16-P3-15: concurrent environment probes never clean up each other's write probe"（test_w2_r6.cpp:626） |
| EN-17-F03 | io/finalize_manifest.cpp:58 | fixed | parseManifestDocument 捕 Json::Exception→(false,error);depth 上界已有(#2759)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:793） |
| EN-17-F04 | multidim/multidim_cube.cpp:66 | fixed | CF units 数字前缀 stod 捕 out_of_range→false(契约 instantsResolved=false)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:264） |
| EN-17-F05 | metadata/canonical_metadata.cpp:60 | fixed | parseDouble 增加 !isfinite 拒绝(nan/inf 不再进 toJson)；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:267） |
| EN-17-F06 | multidim/multidim_view.cpp:309 | fixed | rows×cols 改除法守卫,2^32×2^32 包回 0 不再绕过 64M 预算；回归用例 `test_runtime_w2_r2` "wave-2 R5 source contracts: geospatial guards stay in place"（test_runtime_w2_r2.cpp:270） |
| EN-17-F07 | fabric/virtual_cube.cpp:475 | needs-product-track | authid 非空=valid 丢 authority-less WKT:(a) CrsInfo 保留+语义比较 (b) 维持 authid 身份——待产品裁决 |
| EN-17-F08 | multidim/multidim_cube.cpp:242 | needs-product-track | descriptor toJson 原样 path 与 fromJson 往返依赖冲突:导出脱敏变体 vs 持久化保真——待产品裁决 |
| EN-17-F09 | products/cn_product_metadata.cpp:1565 | fixed | 裸相对名先 fs::absolute(经 pathFromUtf8)再 sibling 探测；回归用例 `test_w2_r6` "EN-17-F09: a bare relative image name finds its co-located RPC sibling"（test_w2_r6.cpp:726） |
| EN-17-F10 | formats/format_profiles.cpp:520 | fixed | GetNoDataValue 成功旗标改 ==1 判定(-1 哨兵不再误报 NoData 能力)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:797） |
| EN-18-F02 | raster/raster_reader.cpp:595-604 | fixed | readWindowResampled 零 band → typed InvalidArgument(front() UB 消除)；门禁 3 补用例 test_w2_r6::"EN-18-F02: a zero-band source is refused typed, never dereferenced"——实测零波段 VRT 在 `RasterReader::open` 即被 GDAL 拒绝（typed OpenFailed），空默认波段展开到不了 front()；readWindowResampled 内的守卫保留为纵深防御（若某 provider 报 bandCount==0 则 typed InvalidArgument）；用例断言两种拒绝之一，永不 UB |
| EN-18-F03 | products/product_registry.cpp:748-755 | fixed | catch 加宽到 std::exception(截断 manifest 的库异常也产出可用报告)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:801） |
| EN-18-F04 | remote/range_cache.cpp:1484-1509 | needs-product-track | 旧句柄跨 generation 的 Read/Seek_END 语义:(a) 旧句柄 typed 失败 (b) 带警告续用旧 size——生命周期契约待产品裁决 |
| EN-18-F05 | remote/remote_source_validator.cpp:93-96 | fixed | Content-Length/Range total 改 digit-only 守卫("-1" 包回 2^64-1 / "12junk" 前缀解析均拒)；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:807） |
| EN-18-F06 | products/sensor_profile.cpp:140-155 | fixed | cwd 走 pathToUtf8(UTF-8 全程);exe 探测/SICNU_SOURCE_DIR 定义两半属平台与构建配置(后者目录被排除),记入残余；回归用例 `test_w2_r6` "wave-2 review contracts: geospatial guards from the closure pass stay in place"（test_w2_r6.cpp:811） |
| EN-18-F07 | products/product_adapters.cpp:454-485 | already-fixed | X-EN-02-F07/X-IO-02-F09 修复在位(:458-462 注释即两 id:unparseable/non-finite/non-positive 使 scale 失效)；`rg -nF "unparseable" src/geospatial/products/product_adapters.cpp@origin/master → L460`；`git log -S"unparseable" origin/master -- src/geospatial/products/product_adapters.cpp → ae95f1e3b0（基线内）` |

R5 小计：fixed 19 · already-fixed 1 · wontfix-with-reason 1 · needs-product-track 3 = 24。累计 96/255。

## Commit map（rebase 到 08653f39d8 之后的 hash；track branch zcode/swarm-p2p3-wave2-202612）

| Commit | Round | Files | Note |
|---|---|---|---|
| 344b70f250（rebase 前 3a0747458c）| R2 | 19 (16 src + test_data_w2_r2.cpp + test_chunk_contract_11.cpp + CMakeLists partial) | tests/CMakeLists.txt staged with only the test_data_w2_r2 registration |
| dc0f736b44（rebase 前 d26d88be66）| R3 | 16 (13 src + 3 test files) | qgswmsprovider.cpp carries the R4 log-redaction/zmin-zmax edits (first-touch round) |
| 0e074fe850（rebase 前 f819749e1b）| R4 | 10 (8 src + 2 test files) | __init__.py is EN-39-F07's fix site (models.py row) |
| 051d0e7487（rebase 前 8e48386c99）| R5 | 20 (16 src + 3 test files + CMakeLists remainder) | test_runtime_w2_r2.cpp registered here as last-touching round |
| 7da6c6a87f | R13 + Phase 6 | 43（29 src + 13 test 文件 + `tools/sample_foundry.cpp` 回退；`tests/test_sample_fixtures.cpp` 随 EN-32-F02 回退）| 三审修复与门禁 3 补用例一并提交；`ctest -R '_w2_' -j1` → 69/69 |
| （Phase 7 文档提交）| P7 | 7（EVIDENCE / DECISIONS / REVIEW_LOG / PR_BODY + `EN-32-F02-PATCH.md` + `TRANSLATIONS-PATCH.md` + `docs/development/master-residuals.md`）| 本提交：Phase 7 证据、台账与 PR 正文；不含源码改动 |

Post-R5 `git status --porcelain` (source tree clean; only planning docs pending):

```
 M .planning/swarm-p2p3-wave2-202612/EVIDENCE.md
?? .planning/swarm-p2p3-wave2-202612/lists/{agent,app,engine,vendored,xcut}.md
```

Regression state at commit time (QT_QPA_PLATFORM=offscreen, ctest -j1):
`ctest -R "test_data_w2_r2|test_runtime_w2_r2|test_chunk_contract_11|test_observability_export|test_plugin_ui_schema|test_exprs_external_process|test_io_catalog_query|test_io_fabric_multidim_11|test_io_doctor"` → 35 passed / 36;唯一非绿 `test_plugin_ui_schema_host_NOT_BUILT` 为 sicnu_discover_tests 对未构建目标的 `_NOT_BUILT` 占位(插件 host 目标本配置未启用,非本 track 用例)。test_plugin_ui_schema 全套 9/9 cases 29 assertions 绿。

### R6 (geospatial 16 + dataset 8) — 逐条处置

状态汇总:15 fixed / 7 already-fixed / 2 wontfix-with-reason。

| Item | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-18-F08 | src/geospatial/raster/raster_reader.cpp readWindowResampled | fixed | 2^28 元素(2 GiB double)预算闸,超限抛 typed InvalidArgument(分配前拒绝);test_w2_r6::EN-18-F08 用稀疏 VRT(17000×17000×3=867M 元素)验证拒绝+预算内对照通过；**审查修正(RV-2 P3)**：预算拒绝类型改为 ResourceExhausted（资源条件而非参数错误——同一请求在预算更大的宿主可成功）；用例同步（D-32） |
| EN-18-F09 | src/geospatial/remote/remote_source_validator.cpp:529-548 | wontfix-with-reason | status=0+空 body+无 entity 头 = 本 GDAL/curl 栈上 bare-304 的实际形态(Qt 对纯 304 上报 0),真实 RFC-7232 往返 test_io_remote_validator.cpp:115 固化("The revalidation must have gone out as a conditional request…answered 304");真死连接触发 GeoError→Offline 分支(:503-513);Unchanged 路径不修改 identity |
| EN-19-F01 | src/geospatial/stac/publish/stac_item_writer.cpp:420 | fixed | 空摘要(打不开 staged 资产)→ 条目 skipped("cannot hash the staged asset"),不再以空 sha256 发布;Windows 窄路径半已在 R 之前修复(assetTarget 经 portable::pathFromUtf8 :314);source pin test_w2_r6 contract |
| EN-19-F02 | src/geospatial/stac/stac_mapper.cpp:220-229 | already-fixed | parseText 已走 sicnu::jsonio::parseBounded(深度 128/64MB,内部 catch Json::Exception),深嵌套 JSON 变 typed GeoError(#2759)；`rg -nF "parseText" src/geospatial/stac/stac_mapper.cpp@origin/master → L220`；`git log -S"parseText" origin/master -- src/geospatial/stac/stac_mapper.cpp → ae95f1e3b0（基线内）` |
| EN-19-F03 | src/geospatial/util/atomic_fs.cpp recoverFromJournalFile | fixed | fullyRecovered 闸:target 删除或 backup 还原失败 → 保留 journal+backups 并返回 false(可重试),不再"删 journal 返回 true";atomic_fs.h 契约文档同步;test_adversarial_m3 B06-iteration2 断言由 true→false(物理不变量不变:backup/journal 幸存、权限恢复后重试完成回滚),test_w2_r6 source pin；**审查修正(RV-2 P2)**：publishStagedGroup 原丢弃 recoverDatasetGroup 的失败结果，随后的 stale .bak 清理会删掉重试所需的旧副本 → 存在未提交 journal（回滚未完成）时拒绝发布（typed IoError），journal+backups 保留给重试（D-32） |
| EN-19-F04 | src/geospatial/util/atomic_fs.cpp sidecarsFor | already-fixed | 现实现按 stem+peer 扩展名生成:X.shp→X.shp.xml、X.tif→X.tfw 均正确(#2768 索引对齐重做已含),真实 sidecar 进入组事务；`rg -nF "sidecarsFor" src/geospatial/util/atomic_fs.cpp@origin/master → L397`；`git log -S"sidecarsFor" origin/master -- src/geospatial/util/atomic_fs.cpp → ae95f1e3b0（基线内）` |
| EN-19-F05 | src/geospatial/util/atomic_fs.cpp publishStagedFile | fixed | POSIX 同设备 rename 前补 fsyncFile(stagedPath)(数据先于改名落盘);EXDEV 回退本已 fsync;Windows 走 MOVEFILE_WRITE_THROUGH;source pin test_w2_r6 |
| EN-38-F03 | src/geospatial/remote/vsi_object_identity.cpp:64-87 | fixed | Content-Length 仅接受纯数字、完整消费、无溢出:"−1"(stoull 回绕)与"12junk"(前缀消费)均 hasSize=false；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:846） |
| EN-38-F05 | src/geospatial/multidim/multidim_view.h:101-108 | fixed | 注释改为真实契约(其余前导维固定为 0,非报错;实现 multidim_view.cpp:531-540 一直如此);source pin 断言旧句已删；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:857） |
| X-DATA-01-F15 | src/geospatial/util/atomic_fs.cpp:561-577 | wontfix-with-reason | 损坏 journal 删除是 in-code 文档化的 fail-open 决策(撕裂写=崩溃发生在 publish 前、无物可回滚;残留窗口由 .bak sweep/resurrection 覆盖),由 adversarial crash 契约 test_adversarial_m3("Deeply nested JSON…" :705+)固化;改 fail-close 会如注释所警示砖化所有撕裂写恢复 |
| X-EN-02-F07 | src/geospatial/products/product_adapters.cpp:498-511 | fixed | cloudy_pixel_percentage 补 isfinite 闸(boa_quantification 路径已带同款闸,in-code 注释已引 X-EN-02-F07)；回归用例 `test_w2_r6` "wave-2 R6 source contracts: atomic_fs / stac / vsi guards stay in place"（test_w2_r6.cpp:851） |
| X-EN-05-F03 | src/geospatial/remote/range_cache.cpp:1699-1728 | already-fixed | fetch owner 已有 catch(std::exception)+catch(...) → transportFailed → fetchInProgress 复位+notify_all(X-EN-05-F03 注释在位),等待者不再永久挂起；`rg -nF "X-EN-05-F03" src/geospatial/remote/range_cache.cpp@origin/master → L1713`；`git log -S"X-EN-05-F03" origin/master -- src/geospatial/remote/range_cache.cpp → 79cb150550（基线内）` |
| X-EN-05-F09 | src/geospatial/stac/stac_client.cpp:1155-1171 | already-fixed | emplace_back 已包 try/catch,线程创建失败降级串行(X-EN-05-F09 注释在位),不再 std::terminate；`rg -nF "X-EN-05-F09" src/geospatial/stac/stac_client.cpp@origin/master → L1158`；`git log -S"X-EN-05-F09" origin/master -- src/geospatial/stac/stac_client.cpp → 79cb150550（基线内）` |
| X-EN-06-F10 | src/geospatial/remote/range_cache.cpp:767-778 | already-fixed | 磁盘层 basis 已混入 credential:identityBasis(..., entry->credentialContext)(range_cache.cpp:777)且 range_cache_disk.cpp:323 拼 "cc="+credentialContext,双 principal 磁盘键隔离；`rg -nF "identityBasis" src/geospatial/remote/range_cache.cpp@origin/master → L767`；`git log -S"identityBasis" origin/master -- src/geospatial/remote/range_cache.cpp → 3faecd6624（基线内）` |
| X-IO-02-F01 | src/geospatial/remote/range_cache.cpp:1403-1427/1447-1471 | already-fixed | 两个 Read 重载 catch 内 CPLError(CE_Failure, CPLE_FileIO)+mError(X-IO-02-F01 注释在位),短读不再无声冒充 EOF；`rg -nF "X-IO-02-F01" src/geospatial/remote/range_cache.cpp@origin/master → L1405`；`git log -S"X-IO-02-F01" origin/master -- src/geospatial/remote/range_cache.cpp → 6e48e84dea（基线内）` |
| X-IO-02-F09 | src/geospatial/products/product_adapters.cpp:454-479 | already-fixed | 声明值不可解析/非有限/非正 → numericScale=0.0(下游=未声明),不再保留 10000 猜测值(in-code 注释已引 X-IO-02-F09)；`rg -nF "X-IO-02-F09" src/geospatial/products/product_adapters.cpp@origin/master → L462`；`git log -S"X-IO-02-F09" origin/master -- src/geospatial/products/product_adapters.cpp → 49f6b80257（基线内）` |
| EN-24-F07 | src/dataset/dataset_manifest.cpp strictNonNegativeInteger | fixed | 上限由 2^63 收紧到 2^53(JSON-safe 整数域:QJsonValue double 已在 >2^53 处舍入,9007199254740993 到手已是 …992,parse→commit 会固化被改数值);test_w2_r6::EN-24-F07(2^53+1 revision 被拒且诊断点名 revision) |
| EN-25-F02 | src/dataset/sample.cpp validateSample | fixed | Object 空 assetId、Polygon 空 wkt、Temporal 非法 timeUtc 拒绝;test_w2_r6::EN-25-F02 三拒绝+三正控 |
| EN-25-F03 | src/dataset/label_schema.cpp validate | fixed | 逐类补 code 非空 + validIdText(stable_id),与 fromJson 拒绝信息逐字一致(存→读闭环);test_w2_r6::EN-25-F03 精确断言两条拒绝文案+正控 |
| EN-25-F04 | src/dataset/leakage_audit.cpp exact_duplicate/hashKeyedCheck | fixed | 哈希键对检查逐对 consumePairBudget(crossSplitOnly 跳过不再免费),扫尾 return pairScanFailure(false);test_w2_r6::EN-25-F04:7000 同 scene 全 Train → dataset.leakage_pair_scan_cap 定时拒绝(原状 24.5M 次静默跳对),混合角色对照仍出 finding；**审查修正(RV-2 P1)**：首版把 crossSplitOnly 跳过的同侧对也计入预算 → 7000 同场景全 Train 的合法数据集被拒；现按 split 侧分区只枚举跨侧对（预算只计被检查的对，无 crossSplitOnly 仍全枚举受预算约束），用例重写：7000 同侧干净成功 / crossSplitOnly=false → leakage_pair_cap 拒 / 混合角色 100 findings / fold 2×10=100 findings（D-25） |
| EN-25-F05 | src/dataset/split.cpp SpatialBuffer | fixed | testRatio>0 且 floor→0 时 targetTest 提到 1(全不可定位样本仍走 #2729 Unassigned 路径);test_w2_r6::EN-25-F05(6 样本 0.15 → ≥1 Test) |
| EN-25-F06 | src/dataset/patch_generator.cpp Stratified | fixed | 精确期望发射量 Σ min(perClass, anchors) 预检,超 kDefaultMaxBatchPatches 拒(dataset.patch_budget_exceeded);test_w2_r6::EN-25-F06(100001 类×1 锚拒绝,2 类对照产出 2 patch) |
| EN-25-F07 | src/dataset/dataset_store_samples.cpp addSamples | fixed | Pair 载荷成员引用在 BEGIN IMMEDIATE 写锁内复查(批内引用放行),并发 removeSample 不再能在 promoter 检查与提交之间插入;test_w2_r6::EN-25-F07(悬空 pair 拒 dataset.sample_not_found;先成员后 pair 正控) |
| EN-25-F08 | src/dataset/dataset_quality.cpp labelQualityAudit | fixed | label.no_class 只由 sawClass 门控(空/短 classCodes 恰是本告警的场景),不再漏报成 Certified;test_w2_r6::EN-25-F08(空 classCodes 触发告警且推荐≠Certified;带类对照不告警) |

R6 回归(本地 QT_QPA_PLATFORM=offscreen, ctest -j1):
- `./test_w2_r6` → All tests passed (49 assertions in 10 test cases)
- dataset/raster 邻域:ctest -R "test_dataset_core|test_dataset_fingerprint_determinism|test_dataset_version_migration|test_dataset_e2e_examples|test_d19_dataset_foundry|test_io_raster_contract|test_io_fabric_locality_11|test_w2_r6" → 100% (32/32)
- atomic_fs/stac/adversarial 邻域:ctest -R "test_adversarial_m2|test_adversarial_m3|test_atomic_fs_caller_contract|test_io_atomic_failures|test_io_stac" → 100% (87/87)
- 契约变更披露:recoverDatasetGroup 返回值语义收紧(不完全回滚=false,journal/backup 保留可重试),test_adversarial_m3 B06-iteration2 断言随之更新;其余 86 个用例不动。


R6 小计：fixed 15 · already-fixed 7 · wontfix-with-reason 2 = 24。累计 120/255。
### R7 (dataset 7 + analysis 17) — 逐条处置

状态汇总:20 fixed / 4 already-fixed。

| Item | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-25-F09 | src/dataset/leakage_audit.cpp fromJson | fixed | audited_checks 逐名对照 kAllChecks(isKnownLeakageCheck),未知名拒绝 dataset.leakage_report_invalid;test_dataset_w2_r7::EN-25-F09(bogus 拒/诚实过) |
| EN-25-F10 | src/dataset/split.cpp fromJson | fixed | fold 域按方法条件化:fold 方法要求 0<=fold<foldCount(缺 key 的 -1 与 INT_MAX 均拒),非 fold 方法保持 -1 合法;test_dataset_w2_r7::EN-25-F10 四拒绝+域内正控；**审查修正(RV-2 P1)**：上界按族——k-fold 族 = foldCount，leave-one-{region,scene,year}-out 族 = assignment 数（原版把 6 场景的 fold 0..5 当越界拒绝，引擎自身输出读不回）；新增 test_dataset_w2_r7::"EN-25-F10: leave-one-out manifests number folds past foldCount"（D-24） |
| EN-25-F11 | src/dataset/split.cpp:1227 | fixed | 删除 QMap::keys() 后冗余 std::sort(死代码,R1/096-02 残留);source pin test_analysis_w2_r7 contract |
| EN-39-F03 | src/dataset/dataset_version.cpp:108 | already-fixed | SourceAssetRef/DatasetEntry 均为 defaulted ==(含 role),现 diff 对 role-only 变更返回 sourceAssetsChanged=true;探针 test_dataset_w2_r7::EN-39-F03 在当前 master 通过,清单所述缺陷不复现；`rg -nF "sourceAssetsChanged" src/dataset/dataset_version.cpp@origin/master → L45`；`git log -S"sourceAssetsChanged" origin/master -- src/dataset/dataset_version.cpp → e997b6bb3e（基线内）` |
| EN-39-F08 | src/dataset/dataset_store_splits.cpp leakageReportsForSplit | fixed | 损坏行计数 + qWarning dataset.leakage_report_corrupt_skipped(镜像 splitManifestsForVersion 的 corruptRows 高声子集契约);test_dataset_w2_r7::EN-39-F08(多连接 sqlite UPDATE 撕裂行 + qInstallMessageHandler 捕获警告) |
| X-DATA-01-F04 | src/dataset/dataset_store.cpp deleteDataset | already-fixed | 非 draft 检查已移入 BEGIN IMMEDIATE 写事务内(in-code 注释已引 X-DATA-01-F04,:561-570;本轮补 test_dataset_w2_r7 邻域回归覆盖)；`rg -nF "X-DATA-01-F04" src/dataset/dataset_store.cpp@origin/master → L559`；`git log -S"X-DATA-01-F04" origin/master -- src/dataset/dataset_store.cpp → 17f816c091（基线内）` |
| X-DATA-01-F16 | src/dataset/split.cpp fromJson | fixed | 重复 sample_id 域检查原已存在(本轮用例固化);fold 域完成(见 EN-25-F10)即本条引用区域的剩余缺口；回归用例 `test_dataset_w2_r7` "EN-25-F10: fold-method manifests keep their fold domain"（test_dataset_w2_r7.cpp:159） |
| EN-30-F03 | src/analysis/segmentation/rs_object_classify.cpp | fixed | 公共 classify 增 X.type()==CV_32F 闸(拒绝消息带 type);test_analysis_w2_r7::EN-30-F03(CV_64F/CV_32S 均拒) |
| EN-30-F04 | src/analysis/segmentation/rs_class_raster.cpp:468-495 | fixed | GDALPolygonize 前 CPLErrorReset,close 后 CPLGetLastErrorType()==CE_Failure → typed"vector flush failed on close(磁盘满/配额?)";source pin；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:436） |
| EN-30-F05 | rs_classification_pipeline.{h,cpp} + qgsclassificationmainwindow.cpp | fixed | SidecarData.readStatus(Loaded/Missing/Corrupt)+ 消费端改为按 resolved(main→.last-good)状态决策:Corrupt 拒绝、Missing 且无 backend 拒绝、Missing 有 backend 降级告警、主文件缺失但 .last-good 活着 → 正常加载(修复以 QFile::exists(主 sidecar) 预判导致的无缩放预测);source pin 双文件；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:442）+ 行为断言 `test_classification_pipeline`「只删主文件 → 正常加载并产出」（Phase 5 D-21b） |
| EN-30-F06 | src/analysis/classification/rs_class_order.cpp fromJsonArray | fixed | **审查修正(RV-1 P2 / RV-3)**：`static_cast<int>(1e300)` 在 int↔double 相等检查之前即 UB（浮点→int 越界转换不像整数窄化那样是模运算）→ 先在 double 域做 int 范围检查再转换（非有限同时被拒）；行为用例 test_analysis_w2_r7::"EN-30-F06: class ids beyond the int range are refused before the conversion"（1e300/3e9/2^31/-2^31-1/2.5 拒，2147483647 命中）（D-30） |
| EN-30-F07 | src/analysis/classification/rs_classifier_mlp.cpp | already-fixed | writeSoftmaxRow 逐元素 isfinite + 全非有限行退化为均匀先验;load 时全 NaN 模型 sanity probe 直接弃模型(:134-156);predict 非 finite 列 0 防护(#2738)；`rg -nF "writeSoftmaxRow" src/analysis/classification/rs_classifier_mlp.cpp@origin/master → L19`；`git log -S"writeSoftmaxRow" origin/master -- src/analysis/classification/rs_classifier_mlp.cpp → c5de1cfba8（基线内）` |
| EN-30-F08 | rs_cross_validation.cpp + rs_spatial_cross_validation.cpp | fixed | 聚类折叠计分:pVal==0(未分类,Hungarian 目标集按构造排除 class 0)不记入正确票——修前 class-0 数据可把未分类票记对;test_analysis_w2_r7::EN-30-F08/F09(修后两折 0.5/0.5,修前 1.0) |
| EN-30-F09 | src/analysis/classification/rs_spatial_cross_validation.cpp evaluate | fixed | evaluate 为 needsLabelRemap 后端在 train 侧做 Hungarian 探测建 remap(镜像 rs_cross_validation 纪律),无 remap → 全部按未分类;同上用例；回归用例 `test_analysis_w2_r7` "EN-30-F10: randomFolds refuses fewer samples than folds"（test_analysis_w2_r7.cpp:167） |
| EN-30-F10 | src/analysis/classification/rs_spatial_cross_validation.cpp randomFolds | fixed | y.rows<k 直接返回空(必然空 test 折,拒绝退化配置);类样本<k 告警(合法但降级,未分层 CV 语义);test_analysis_w2_r7::EN-30-F10 |
| EN-30-F11 | src/analysis/classification/rs_post_process.cpp declaredNodataLabel | fixed | 声明 NoData 须为精确整数(floor==v),1.5 不再截断为 1 排除合法类 1;test_analysis_w2_r7::EN-30-F11(类 1 波段存活) |
| EN-30-F12 | rs_post_process.cpp loadClassMetaData | fixed | .class.json classes 条目 id 非数值({}、{"id":"water"}、{"id":null})跳过,不再塌缩成幻影 class 0;test_analysis_w2_r7::EN-30-F12 |
| EN-30-F14 | rs_post_process.cpp saveLabelRaster/polygonize | fixed | 暂存路径进程唯一(CPLGetPID 后缀),并发写同一目标不再共写同一 .tmp~ 后由 rename 发布半写文件;source pin；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:456） |
| EN-30-F17 | src/analysis/segmentation/rs_roi_labeler.cpp | fixed | segMap 网格必须等于参考栅格网格(refW/refH 对照,否则 typed fail);source pin(运行时夹具重)；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:460） |
| EN-30-F18 | rs_roi_labeler.cpp | fixed | 训练多边形覆盖预算 1e8 像素(georeferenced 包围盒估算,先于 rasterize 的 QSet 物化),超限 typed fail;source pin；**审查修正(RV-2 P2/P3)**：估计改为 min(包围盒, 面积+周长 像素单位)——细长对角多边形不再被包围盒过度拒绝；非有限估计拒绝（`qulonglong(inf)` UB 消除）；新增行为用例 test_analysis_w2_r7::"EN-30-F18"（20000 m×20000 m @1 m → typed fail "budget"；同场景 8×16 多边形正常标注）（D-32） |
| EN-30-F19 | rs_training_data_extraction.cpp | fixed | class 值按字段声明类型读取(OFTInteger 直读;OFTReal 须精确整数;OFTString 须整串解析),非精确正整数值跳过并计数告警;几何重投影失败半失效已 fail-closed(#1461,transformFailed 告警在位);source pin；**审查修正(RV-2/RV-3 P1)**：补 OFTInteger64 分支（普通 SQL INTEGER 列读回即 Integer64，原分支遗漏 → 全部跳过）；行为用例 test_analysis_w2_r7::"EN-30-F19: class values are read per their declared field type"（D-26） |
| EN-30-F20 | rs_pixel_rasterizer.cpp | fixed | bbox 四角 finite 且 \\|v\\|<=1e9 预检后才 int cast(近奇异/大坐标不再 wrap 成可 clamp 的伪窗口,远处几何按"零覆盖成功"返回);source pin；**审查修正(RV-2 P3)**：有限角在 double 域夹取到 [-1, W]/[-1, H]（与栅格有重叠的巨大多边形不再被当"零覆盖"丢弃），仅非有限角按零覆盖返回；source pin（D-32）；回归用例 `test_analysis_w2_r7` "wave-2 R7 source contracts: analysis guards stay in place"（test_analysis_w2_r7.cpp:485） |
| EN-30-F21 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | 长度闸先行并删除 assert(Debug 构建不再对既定拒绝输入崩溃);test_gcp_transformer 11/11 + test_image_warper_errors 2/2 全绿 |
| EN-30-F22 | rs_post_process.cpp majorityFilter | fixed | kernelOdd 上限 1024(GUI spinbox 3..7 之外的公共 API 调用方不再能 O(H·W·k²) 挂死);test_analysis_w2_r7::EN-30-F22 |

R7 回归(本地 QT_QPA_PLATFORM=offscreen):
- ./tests/test_dataset_w2_r7 → All tests passed (21 assertions in 4 test cases)
- ./test_analysis_w2_r7 → All tests passed (44 assertions in 7 test cases)
- ctest -R "test_cross_validation|test_classification_pipeline|test_pixel_rasterizer|test_dataset_core|test_w2_r6|test_dataset_w2_r7|test_analysis_w2_r7|test_io_stac" → 100% (57/57)
- ./tests/test_gcp_transformer → 11/11;./tests/test_image_warper_errors → 2/2(直接运行,该二进制未注册 ctest)
- ninja sicnu_geo_rs 全量 app 链接通过(GUI sidecar 改动编译+链接验证)
- 构建事故披露:一次 `cmake -S . -B .` 重配生成出单行 /xome 路径损坏的 build.ninja(生成物一次性写坏,worktree 源码无该串,CMakeCache 干净);完整重配后消失,后续构建正常。


R7 小计：fixed 21 · already-fixed 3 = 24。累计 144/255。
### R8 (analysis 9 + experiment 15) — 逐条处置

状态汇总:16 fixed / 7 already-fixed / 1 wontfix-with-reason。

| Item | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-30-F23 | qgsgcptransformer.cpp updateParametersFromGcps | fixed | GCP 列表与 id 串改 std::vector<GDAL_GCP>/vector<QByteArray> RAII 所有,消除逐项 new char[20]/delete[](GDALCreate* 抛异常路径不再泄漏);source pin test_analysis_w2_r8 |
| EN-31-F04 | rs_simple_segmenter.cpp:379 | already-fixed | 三层防护在位:kernelSize<3 直接跳过平滑;quantize 的 X-EN-02-F02 范围闸(±FLT_MAX 差溢出为 inf → scale 0 → 中位 bin);:62-66 非 finite 掩零；`rg -nF "quantize" src/analysis/segmentation/rs_simple_segmenter.cpp@origin/master → L31`；`git log -S"quantize" origin/master -- src/analysis/segmentation/rs_simple_segmenter.cpp → 9e9f3e502e（基线内）` |
| EN-40-F01 | rs_segment_map.cpp float fallback | fixed | 上界改为严格小于 2^32 的最大 float 4294967040.0f(旧 static_cast<float>(UINT32_MAX)-1.0f 因舍入回到 2^32,恰好 2^32 的值漏进 UB cast);test_analysis_w2_r8::EN-40-F01(2^32 与 -3.0 → label 0,1/2 保留) |
| EN-40-F04 | rs_probability_calibration.cpp fromJson | fixed | platt a/b 与 isotonic x/y 逐元素 isDouble 闸(字符串/布尔/null 不再 toDouble→0.0 把全部概率压平成 0.5),非数值元素拒绝整模型;test_analysis_w2_r8::EN-40-F04 |
| EN-40-F05 | rs_pixel_window.cpp | fixed | 逆变换角点 finite 且 \\|v\\|<=1e9 预检后才 int cast(极小像素/极大画布不再 wrap 成可 clamp 伪窗口),拒绝时 valid=false;test_analysis_w2_r8::EN-40-F05；**审查修正(RV-2 P3)**：语义由"拒绝"细化为"double 域夹取"——覆盖整幅的极大范围得到 (0,0,W,H) 有效窗口，远离栅格的有限范围夹取后为空窗口，非有限角 valid=false；用例 test_analysis_w2_r8::EN-40-F05 同步（D-32） |
| X-EN-02-F02 | rs_simple_segmenter.cpp:364-379 | already-fixed | in-code 注释已引 X-EN-02-F02 的范围闸(非退化/有限 range 才计算 scale,否则全部中位 bin)；`rg -nF "X-EN-02-F02" src/analysis/segmentation/rs_simple_segmenter.cpp@origin/master → L364`；`git log -S"X-EN-02-F02" origin/master -- src/analysis/segmentation/rs_simple_segmenter.cpp → 49f6b80257（基线内）` |
| X-EN-04-F17 | rs_classification_project.cpp:52-60 | already-fixed | QSaveFile 原子保存(in-code 注释已引 X-EN-04-F17;short write cancelWriting)；`rg -nF "X-EN-04-F17" src/analysis/classification/rs_classification_project.cpp@origin/master → L55`；`git log -S"X-EN-04-F17" origin/master -- src/analysis/classification/rs_classification_project.cpp → 17f816c091（基线内）` |
| X-EN-04-F24 | rs_feature_scaler.cpp:103-107 | already-fixed | QSaveFile 原子保存(in-code 注释已引 X-EN-04-F24)；`rg -nF "X-EN-04-F24" src/analysis/classification/rs_feature_scaler.cpp@origin/master → L104`；`git log -S"X-EN-04-F24" origin/master -- src/analysis/classification/rs_feature_scaler.cpp → 17f816c091（基线内）` |
| X-IO-02-F11 | rs_classification_pipeline.cpp:637 | already-fixed | 监督 KMeans remap 异常 catch 已改为拒跑(in-code 注释已引 X-IO-02-F11:"refusing to publish raw cluster IDs");无监督原始簇 ID 合法路径不受影响；`rg -nF "X-IO-02-F11" src/analysis/classification/rs_classification_pipeline.cpp@origin/master → L639`；`git log -S"X-IO-02-F11" origin/master -- src/analysis/classification/rs_classification_pipeline.cpp → 6e48e84dea（基线内）` |
| EN-26-F04 | experiment/evidence.cpp:151-154 | already-fixed | hasEnvironment 以 toJson 的 fields/env_variables 内容判定(in-code 注释明确默认构造 RunEnvironment 场景)；`rg -nF "hasEnvironment" src/experiment/evidence.cpp@origin/master → L155`；`git log -S"hasEnvironment" origin/master -- src/experiment/evidence.cpp → 5eb403b3e7（基线内）` |
| EN-26-F05 | experiment/benchmark_compare.cpp | fixed | dataset/split pin 之后补 definitionDigest 相等闸(不同定义摘要 → incomparable + 原因);test_experiment_w2_r8::EN-26-F05 |
| EN-26-F06 | experiment/comparison_ext.cpp:330-340 | fixed | 支持度闸激活(threshold>0)时,-1(缺失族/类/类型无效)同样 insufficientSupport——有 f1 无 support 是"证据不足"而非"支持度达标";source pin；回归用例 `test_experiment_w2_r8` "EN-26-F06: absent support cannot pass an active support gate"（test_experiment_w2_r8.cpp:247） |
| EN-26-F07 | experiment/debugger/timeline_model.cpp:103 | fixed | matched_divergent 先于 matched_incomparable 判定(keep-FIRST:报告首要分歧决定条目种类,不可比较证据保留在 additional findings);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:200） |
| EN-26-F08 | experiment/bridge/lab_report_writers.cpp | fixed | 三件套重写改两阶段:全部 payload 先暂存 .tmp~ 并完整验证(write/flush/close),再逐一 rename(此前 .json 截断后 .md 失败会撕裂旧报告);test_lab_report 全套回归绿 + source pin；**审查修正(RV-3 P2 / RV-2 P2)**：第二阶段原 `QFile::remove` 后 rename（失败则报告消失）→ `atomic_fs::renameReplaceQuiet` 原地替换；暂存名改 `atomic_fs::reservedStagedPathFor`（pid+计数+熵，进程唯一）；恢复 `QIODevice::Text`（Windows 换行与单阶段写法一致）；r8 pin 同步更新（D-30） |
| EN-26-F09 | experiment/debugger/evidence_source.cpp:161 | fixed | uintValue >2^53 以精确十进制字符串保留(paramsHash 保持确定性且变为单射,不同参数不再塌缩为 identical);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:221） |
| EN-26-F10 | experiment/experiment_matrix.cpp:503-516 | already-fixed | Welford 在线累积(in-code 注释已引 EN-26-F10:两 1e308 不再产生 inf mean/NaN stddev/Pareto 逆转)；`rg -nF "EN-26-F10" src/experiment/experiment_matrix.cpp@origin/master → L505`；`git log -S"EN-26-F10" origin/master -- src/experiment/experiment_matrix.cpp → f6738d6ce3（基线内）` |
| EN-26-F11 | experiment/evaluation.cpp StableSum:847-870 | wontfix-with-reason | 饱和策略为文档化决策(注释引 R2 review P2:MSVC long double==double,t 溢出后继续 Neumaier 会以 -inf 污染补偿并产出 NaN;对真实越过 DBL_MAX 的求和,带符号 inf 即最近可表示值)。补偿"异号加权和回退"需任意精度,超 P2 范围 |
| EN-26-F12 | experiment/capsule/capsule_io.cpp loadCapsule | fixed | readAll() 前置 256 MiB 上限(超限 typed capsule.too_large),数据集尺寸的 .capsule 不再整读进内存;test_experiment_w2_r8::EN-26-F12(稀疏 257MB 文件即时构造) |
| EN-26-F13 | experiment/bridge/workflow_experiment_adapter.cpp enable | fixed | ensureExperiment 失败 → reset bridge + close store + 清空路径绑定(调用方换库路径重试不再被"already bound"卡死);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:225） |
| EN-26-F14 | experiment/benchmark_runner.cpp fromJson | fixed | seed<0 拒绝(experiment.benchmark_result_invalid),不再 -1 → 2^64-1;test_experiment_w2_r8::EN-26-F14；**审查修正(RV-2 P1)**：toJson 新增无损 `seed_hex`，fromJson 有 seed_hex 时以它为准（严格十六进制），裸负数（无 hex）仍拒 → ≥2^63 的 seed 可回程；用例补 0xFFFFFFFFFFFFFFFF 回程 / 去 hex 后拒 / "zz" 拒。契约注记：此前写出的 ≥2^63 无 seed_hex 的旧结果文件现被拒（与 gist 的 -1 场景在磁盘上不可区分）（D-28） |
| EN-26-F15 | experiment/benchmark_compare.cpp:114-118 | fixed | qFuzzyIsNull → delta.a == 0.0(头文件 a!=0 契约的精确语义;极小非零基线的相对差不再被标记 undefined);test_experiment_w2_r8::EN-26-F15 |
| EN-27-F03 | reproduction_bundle.cpp compareBundleWithRun | fixed | 指标比较前先比对身份 pin(algorithm id/version、dataset version/fingerprint、split id/fingerprint、config_hash=redacted 参数哈希),不同输入相同数值 → 命名警告而非 ok;source pin；回归用例 `test_experiment_evaluation` "portable bundle export refuses typed instead of stamping mode=portable"（test_experiment_evaluation.cpp:846） |
| EN-27-F04 | reproduction_bundle.cpp validateBundle | fixed | algorithmChecked 参与 Exact 判定(未接线 algorithm_available 钩子与 artifact 钩子同条款:unwired hooks never fabricate Exact);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:233） |
| EN-27-F05 | reproduction_bundle.cpp portable export | fixed | run artifact 缺失/符号链接/非常规文件逐项命名告警,哈希失败告警带角色与路径(静默省略主产物不再伪装完整);source pin；回归用例 `test_experiment_w2_r8` "wave-2 R8 source contracts: experiment guards stay in place"（test_experiment_w2_r8.cpp:237） |

R8 回归(本地 QT_QPA_PLATFORM=offscreen):
- ./tests/test_experiment_w2_r8 → All tests passed (33 assertions in 5 test cases)
- ./test_analysis_w2_r8 → All tests passed (27 assertions in 4 test cases)
- ctest -R "test_experiment_|test_d19_benchmark|test_evidence_seam|test_lab_report|test_analysis_w2_r7|test_analysis_w2_r8|test_experiment_w2_r8|test_gcp_transformer|test_r27_t05_experiment_integrity|test_mission_timeline|test_agent_ops_benchmark" → 40/40 实测全绿(仅 test_experiment_studio_{core,dock}_NOT_BUILT 占位未运行,门控目标)
- 构建事故披露:一次 ninja 在源已改后判"no work to do"(与 /xome 同族的配置扰动,时钟/依赖图错乱),测试暂打在旧目标上(F14 假通过/假崩溃);touch 源文件 + 强制重建后恢复,已在该轮测试中修正,不涉源码。


R8 小计：fixed 16 · already-fixed 7 · wontfix-with-reason 1 = 24。累计 168/255。
### R9 (experiment 16 + study 2 + agent 6) — 逐条处置

状态汇总:7 fixed / 16 already-fixed / 1 not-reproduced。

| Item | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-27-F06 | reproduction_bundle.cpp portable copy | fixed | copy 后对**副本**重哈希(copiedDigest),checksums/元数据绑定实际复制的字节;哈希失败删副本;源在导出窗口内被改 → 命名警告;size_bytes/copiedBytes 取副本实测值；**审查修正(RV-3 P2)**：元数据 `sha256` 原仍写拷贝前的源哈希 → `copiedDigestByRelPath.value(relPath, digest)` 钉住副本摘要；r9 pin 同步（D-30）；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:61） |
| EN-27-F07 | reproduction_bundle_import.cpp:453 | fixed | twin 查找上限 10 → 1000(仅取 id 的索引扫描;>10 同指纹运行时第 11 个之后的 twin 不再漏判)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:70） |
| EN-27-F08 | reproduction_bundle_import.cpp twin 比较 | fixed | 移除"无 result_fingerprint → twins.first() 幂等吞掉"分支:空指纹 bundle 只走指标比对面,证明相等才 already-present,否则安装为新 run(先警告说明降级)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:74） |
| EN-27-F09 | experiment/repeat_execution.cpp:155-168 | already-fixed | 损坏/消失 twin 已区分并如实命名(#1333 item 11 注释在位),扫描上限触发时显式警告"further identity twins may exist beyond the scanned page";两类都不能背书 verdict；`rg -nF "twinScanCapped" src/experiment/repeat_execution.cpp@origin/master → L96`；`git log -S"twinScanCapped" origin/master -- src/experiment/repeat_execution.cpp → a2684e0104（基线内）` |
| EN-27-F10 | experiment/run_bridge.cpp handleExecutionEvent | fixed | m_experimentId 目标闸移入 QMutexLocker 之后(与 setTargetExperiment/ensureExperiment 同锁;旧顺序在并发解绑时可凭过期目标过闸)；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:79） |
| EN-27-F11 | run_bridge.cpp RunPins::fromJson legacy seed | fixed | 遗留数值 seed 须精确非负整数(floor==raw;"seed":1.5 不再截断为 1);test_experiment_w2_r9::EN-27-F11(1.5/-2 拒,7/seed_hex 正控) |
| EN-27-F12 | replay_readiness.cpp addArtifactChecks | fixed | 未接线 artifactAvailable 钩子 → 存在性探降级为 Unknown(绝不 plain Ok;截断的产物无法凭存在性排除),BestEffort 天花板由既有 unknown 聚合保证；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:88） |
| EN-27-F13 | run_recorder.cpp start | fixed | Running 写入失败 → Created 行按 markFailed 证据形状写 Failed墓碑(metrics.error: experiment.run_start_unpersisted + 原始消息),不遗留幽灵半记录;原始存储错误仍驱动返回值；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:92） |
| EN-27-F15 | experiment_store.cpp promotion INSERT | fixed | 仅 SQLITE_CONSTRAINT(且非 CONSTRAINT_TRIGGER)报 promotion_conflict;IOERR/FULL/CORRUPT → experiment.store_write_failed + sqlite 消息(不再把磁盘满伪装成"内容冲突")；回归用例 `test_experiment_w2_r9` "wave-2 R9 source contracts: experiment guards stay in place"（test_experiment_w2_r9.cpp:96） |
| EN-39-F02 | debugger/snapshot_builder.cpp:92-105 | already-fixed | 证据缺失(Absent)降级为快照可建+警告;其余失败(含损坏 checkpoint 的 kCodeMalformedEvidence)按 fail-closed 硬错误拒快照并携带完整 typed diagnostics——证据损失绝不静默；`rg -nF "kCodeEvidenceAbsent" src/experiment/debugger/snapshot_builder.cpp@origin/master → L62`；`git log -S"kCodeEvidenceAbsent" origin/master -- src/experiment/debugger/snapshot_builder.cpp → 38f2d4036b（基线内）` |
| EN-39-F09 | capsule/capsule_diff.h 头注释 | fixed | 头文件身份段清单删去 software.revision、reported 段补 software,并注明与实现一致的 EN-39-F09 决策(平台事实=机器上下文非身份);test_experiment_w2_r9 source pin |
| X-DATA-01-F05 | bridge/lab_report_writers.cpp:655-703 | fixed | R8 的 EN-26-F08 两阶段暂存+rename 即本条引用区域(全 sibling 先落盘验证后统一发布);test_lab_report 回归绿 |
| X-DATA-01-F10 | reproduction_bundle_import.cpp:1088-1096 | already-fixed | renameReplaceQuiet 原子替换(in-code 注释已引 X-DATA-01-F10;remove-before-rename 已移除)；`rg -nF "X-DATA-01-F10" src/experiment/reproduction_bundle_import.cpp@origin/master → L1089`；`git log -S"X-DATA-01-F10" origin/master -- src/experiment/reproduction_bundle_import.cpp → 17f816c091（基线内）` |
| X-DATA-01-F13 | experiment_store.cpp:165-185 | already-fixed | schema probe fail-closed(in-code 注释已引 X-DATA-01-F13;区分 fresh DB 与 probe 失败)；`rg -nF "X-DATA-01-F13" src/experiment/experiment_store.cpp@origin/master → L165`；`git log -S"X-DATA-01-F13" origin/master -- src/experiment/experiment_store.cpp → adbd220218（基线内）` |
| X-DATA-01-F02 | study/bridge/study_execution_plane.cpp:153-166 | already-fixed | reservedStagedPathFor + renameReplaceQuiet(rename(2)/ReplaceFileW;旧目标在任何失败下幸存;in-code 注释描述了被替换的 remove-before-rename 危险)；`rg -nF "reservedStagedPathFor" src/study/bridge/study_execution_plane.cpp@origin/master → L151`；`git log -S"reservedStagedPathFor" origin/master -- src/study/bridge/study_execution_plane.cpp → aaead3ad28（基线内）` |
| X-EN-02-F04 | study/study_spatial.cpp:69-75 | already-fixed | 双域比较(in-code 注释已引 X-EN-02-F04;floor 保证整性后直接 double 比较,无窄化)；`rg -nF "X-EN-02-F04" src/study/study_spatial.cpp@origin/master → L71`；`git log -S"X-EN-02-F04" origin/master -- src/study/study_spatial.cpp → 49f6b80257（基线内）` |
| AG3-02-F02 | agent_ops/task_center_executor.cpp:253-264 | not-reproduced | 回退仅在上一轮询已观察到该 job 为 Succeeded 后触发;Clear Completed 只清除已完成行,job 引擎快照(Succeeded)与真值一致——回退答案与事实对齐,未发现错误路径；**最小复现尝试**：按 gist 场景推演——job 引擎先观察到 Succeeded → 用户 Clear Completed（仅清已完成行）→ 回退轮询得到 Succeeded 快照；回退答案与 job 真值一致，未发现把失败/运行中误判为成功的路径；无代码改动 |
| AG3-02-F10 | agent_ops/repair_approval.cpp:139-160 | already-fixed | OS 熵(getentropy/rand_s;in-code 注释已引 MinGW random_device 确定性 PRNG 问题)；`rg -nF "getentropy" src/agent_ops/repair_approval.cpp@origin/master → L145`；`git log -S"getentropy" origin/master -- src/agent_ops/repair_approval.cpp → 4251cf9ca7（基线内）` |
| AG3-01-F05 | agent/harness/tool_shortlist.cpp:60-75 | already-fixed | 非 string tags 丢弃(in-code 注释:"an empty tag matches every tool downstream")；`rg -nF "matches every tool downstream" src/agent/harness/tool_shortlist.cpp@origin/master → L69`；`git log -S"matches every tool downstream" origin/master -- src/agent/harness/tool_shortlist.cpp → 4251cf9ca7（基线内）` |
| AG3-01-F06 | agent/harness/context_checkpoint.cpp:462-476 | already-fixed | 嵌套字段类型闸(object path/string revision → stale-by-construction;in-code 注释在位)；`rg -nF "stale-by-construction" src/agent/harness/context_checkpoint.cpp@origin/master → L462`；`git log -S"stale-by-construction" origin/master -- src/agent/harness/context_checkpoint.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F03 | agent/spatial_tools/sample_tools.cpp:374-380 | already-fixed | fields[] 逐项 isString 闸 → typed INVALID_PARAMETER(in-code 注释在位)；`rg -nF "INVALID_PARAMETER" src/agent/spatial_tools/sample_tools.cpp@origin/master → L29`；`git log -S"INVALID_PARAMETER" origin/master -- src/agent/spatial_tools/sample_tools.cpp → 11262c966e（基线内）` |
| AG3-02-F07 | agent/widgets/download_center_widget.cpp:105-135 | already-fixed | 16 MiB 上限+entries 上限+QSaveFile 原子写(in-code 注释:"a corrupted/replaced/redirected file must not be slurped unbounded")；`rg -nF "QSaveFile" src/agent/widgets/download_center_widget.cpp@origin/master → L21`；`git log -S"QSaveFile" origin/master -- src/agent/widgets/download_center_widget.cpp → e01c8e1a5b（基线内）` |
| AG3-02-F08 | agent/widgets/output_preview_widget.cpp:169-180 | already-fixed | 析构 drain 全部 QFutureWatcher(防退出时 libgdal 崩溃;in-code 注释引 exit-139 实例)；`rg -nF "QFutureWatcher" src/agent/widgets/output_preview_widget.cpp@origin/master → L13`；`git log -S"QFutureWatcher" origin/master -- src/agent/widgets/output_preview_widget.cpp → 85f7d369ee（基线内）` |
| AG3-02-F09 | agent/widgets/output_preview_widget.cpp:93-107 | already-fixed | 拉伸范围以 ±infinity 中性种子+有限值扫描(首像素 NaN/Inf 不再毒化;in-code 注释在位)；`rg -nF "infinity" src/agent/widgets/output_preview_widget.cpp@origin/master → L98`；`git log -S"infinity" origin/master -- src/agent/widgets/output_preview_widget.cpp → 4251cf9ca7（基线内）` |

R9 回归(本地 QT_QPA_PLATFORM=offscreen):
- ./tests/test_experiment_w2_r9 → All tests passed (27 assertions in 2 test cases)
- ctest -R "test_experiment_|test_lab_report|test_w2_r6|test_dataset_w2_r7|test_analysis_w2_r7|test_dataset_w2_r8|test_experiment_w2_r8|test_analysis_w2_r8|test_experiment_w2_r9|test_d19|test_evidence_seam" → 43/43 实测全绿(仅 studio_core/foundry_chain/studio_dock 三个 _NOT_BUILT 门控占位)

### R10（agent 1 + xcut 6 + app 8 + vendored 9）— 逐条处置

| 编号 | 位置 | 状态 | 证据 |
|---|---|---|---|
| AG3-02-F12 | src/agent/tool_catalog/agent_tool_catalog.cpp searchTools | fixed | modalities 由 all-of 改为 ANY-of（anyMatched/break；meta_protocol_tools 自述即 "ANY-of alternative to modality"）；test_agent_tool_catalog::"modality facets are ANY-of"（optical+未知模态命中，仅未知模态不命中——facet 仍过滤） |
| X-EN-04-F01 | src/agent/harness/curriculum_catalog.cpp:133-134,205,215,231 | already-fixed | 路径全程 sicnu::portable::envUtf8/pathFromUtf8/pathToUtf8，无窄 getenv / fs::path(char*)；`rg -nF "envUtf8" src/agent/harness/curriculum_catalog.cpp@origin/master → L133`；`git log -S"envUtf8" origin/master -- src/agent/harness/curriculum_catalog.cpp → c6a32ec1bc（基线内）` |
| X-EN-04-F08 | src/agent/spatial_tools/notifications_tool.cpp:33-36 | already-fixed | `sicnu::portable::envUtf8("SICNU_MCP_WORKSPACE")`（in-code 注释 "UTF-8 end to end (X-EN-04-F08)"）；`rg -nF "X-EN-04-F08" src/agent/spatial_tools/notifications_tool.cpp@origin/master → L33`；`git log -S"X-EN-04-F08" origin/master -- src/agent/spatial_tools/notifications_tool.cpp → 17f816c091（基线内）` |
| X-EN-04-F16 | src/agent/spatial_tools/governance_tools.cpp:1468-1471 | already-fixed | `atomic_fs::renameReplaceQuiet(tempZip, …)` 原子替换（in-code 注释引 X-EN-04-F16）；`rg -nF "X-EN-04-F16" src/agent/spatial_tools/governance_tools.cpp@origin/master → L1468`；`git log -S"X-EN-04-F16" origin/master -- src/agent/spatial_tools/governance_tools.cpp → 17f816c091（基线内）` |
| X-EN-04-F26 | src/agent/tool_catalog/workspace_containment.h:225-262 | already-fixed | open-then-verify：先 open 取 fd，再 fstat + `/proc/self/fd/N` canonicalFilePath 对**已打开句柄**做包含性判定；符号链接在 open 与校验之间被换也无法让句柄指向外部文件；`rg -nF "canonicalFilePath" src/agent/tool_catalog/workspace_containment.h@origin/master → L61`；`git log -S"canonicalFilePath" origin/master -- src/agent/tool_catalog/workspace_containment.h → f9a7a6716e（基线内）` |
| UI3-02-F05 | src/app/shell/workflow_session_controller.cpp:963-972 | already-fixed | commitTaskOutput 失败 → `stepStatusChanged(targetStepId,"failed")` + 面板 setFailed + return，失败发布不再记为成功；`rg -nF "commitTaskOutput" src/app/shell/workflow_session_controller.cpp@origin/master → L809`；`git log -S"commitTaskOutput" origin/master -- src/app/shell/workflow_session_controller.cpp → 4ca23a8eb8（基线内）` |
| UI3-02-F06 | src/app/qgsclipboard.cpp:518-535 | needs-product-track | 两种读法：(a) 现契约 #2316/UI-02-F01——不可变换的单要素降级为未变换几何并继续粘贴其余（NothingHappened 惯用法），代价是静默空间错位；(b) 跳过该要素并告警，无错位但静默丢要素。哪侧正确是产品决定，改动即改对外契约 |
| UI3-02-F15 | src/app/session/crash_record.cpp buildLivePayload/publishLivePayload | fixed | 旧 `bytes.resize(kLivePayloadBytes - 1)` 按字节截断（切断 token，恢复读取器丢弃全部诊断）→ 按条目收缩，丢弃过条目即附 `,"truncated":true`，极值回落最小合法文档；发布接缝 else 分支同步去掉硬截断（D-17）；test_crash_record::"oversized live payload shrinks by entries, never by raw bytes"（片段加花括号可解析、幸存条目完整、64 KiB 原始片段发布后记录可解析且含标记） |
| UI3-02-F16 | src/app/session/recovery_dialog.cpp onDiscard；src/app/main_window.cpp clearAutosaveSidecar | fixed | "删除失败"腿原本未处理——两处 `clearSidecar()` 返回值均被丢弃（D-16）：Discard 失败 → 警告并保持对话框打开；保存后清理失败 → notifyAutosaveIssue（否则陈旧副本下次启动再被当作"恢复"）。test_recovery_dialog::"丢弃 that cannot delete the sidecar is refused"（撤销 sidecar 目录写权限复现）；只读/占用腿早已是 typed AutosaveWriteResult + onRecover try/catch（#2820） |
| UI3-02-F17 | src/app/qgis_app_facade.cpp:379-384 | already-fixed | `if ( !layer->rollBack() && mMessageBar ) pushMessage(Critical)`；`rg -nF "rollBack" src/app/qgis_app_facade.cpp@origin/master → L380`；`git log -S"rollBack" origin/master -- src/app/qgis_app_facade.cpp → f5ab18b3bd（基线内）` |
| UI3-03-F03 | src/app/workbench/georef_dual_window.cpp:548-567 | fixed | 图层绑定从"仅创建工具时"移入 `if (enabled)`——每次启用重绑定（Load Source/Reference 后 QPointer 指向新层）；test_app_w2_r10 pin（门为 `if (enabled) {` + `if (!mSwipeTool)`，无 `enabled && !mSwipeTool`） |
| UI3-03-F04 | src/app/workbench/classification_studio_widget.cpp:49-107,877 | needs-product-track | `rg runMagicWandAt` 生产零调用方（仅 tests/test_classification_studio_widget.cpp）。两种读法：(a) 魔棒保留为产品功能 → 先落生产调用方（地图工具）再谈像元预算/分块；(b) 死代码 → 删除公开槽（改变 widget 公开面）。是否保留功能属产品决定 |
| UI3-03-F05 | src/app/widgets/cross_section_widget.cpp:123-133 | fixed | `static_cast<int>(std::ceil(length))` 在 length > INT_MAX 时为 UB（浮点→整数越界，与整数窄化的取模语义无关；稀疏 VRT 可廉价声明 20 亿像素宽度）→ clamp 移入 double 域再转换，非有限值回落 2；test_app_w2_r10 pin；test_r27_t04_cross_section_async / test_app_swarm_w4_22 回归绿 |
| X-IO-01-F02 | src/app/session/crash_record.cpp:102-107,154,204,239,376 | already-fixed | readFileBounded + parseBounded 全链路（in-code 注释引 X-IO-01-F02）；`rg -nF "X-IO-01-F02" src/app/session/crash_record.cpp@origin/master → L102`；`git log -S"X-IO-01-F02" origin/master -- src/app/session/crash_record.cpp → 309231de73（基线内）` |
| X-UI-07-F05 | src/app/widgets/rs_scan_pool.cpp:45 | wontfix-with-reason | wontfix-with-reason（两审 RV-2/RV-3 共同否决首版修复）：首版把 `m_pool.waitForDone()` 改为 `waitForDone(10'000)`，但 `m_pool` 是值成员（rs_scan_pool.h:99），`~QThreadPool()` 紧随其后同样无限 join——有界等待名存实亡；更糟的是 10 s 后析构继续，先于线程池销毁的代际表与 `m_canceledMutex` 被释放，而卡死的 worker 仍在轮询 isStale()，恰好重现代码注释 :20-27 声称要防的退出期 UAF。已回退为原来的无限 join（既有行为：卡死的外部 I/O 仍可 wedge 进程退出）。真正有界需要把线程池移到泄漏/分离的所有者或让扫描在检查点可取消——前者改变进程退出语义，后者是 scan-pool 结构重构，风险大于收益（残留：进程退出可能被挂起的 GDAL 驱动/断开的网络挂载 wedge，与基线一致）；路由：scan-pool 所有者 track。原 pin 已删除 |
| VD-01-F01 | src/core/pal/feature.cpp createCandidates | fixed | `nbPoints < 1` 提前返回，消除空几何上的 `x[0]` 越界读；test_app_w2_r10 pin（守卫先于 createCandidatesOverPoint(x[0])）；**审查修正(RV-2 P3)**：GEOSGetNumCoordinates_r 出错返回 -1，`x.resize(-1)` 先于守卫 → `resize(std::max(nbPoints,0))`（D-32） |
| VD-01-F02 | src/core/pal/geomfunction.cpp:294 | already-fixed | `if ( convexHull.size() < 3 )` 先于 `pts[convexHull[2]]`；test_app_w2_r10 pin；`rg -nF "if ( convexHull.size() < 3 )" src/core/pal/geomfunction.cpp@origin/master → L295`；`git log -S"if ( convexHull.size() < 3 )" origin/master -- src/core/pal/geomfunction.cpp → 096194d98c（基线内）` |
| VD-02-F01 | src/core/plugin_host.cpp:246-254 | already-fixed | Python 插件与已加载插件同名 → reportPluginFailure + return false，不覆盖唯一属主条目；`rg -nF "reportPluginFailure" src/core/plugin_host.cpp@origin/master → L25`；`git log -S"reportPluginFailure" origin/master -- src/core/plugin_host.cpp → 2bf307293f（基线内）` |
| VD-02-F02 | src/core/proj/qgscoordinatereferencesystem.cpp:3272 | already-fixed | `PJ_TYPE_DERIVED_PROJECTED_CRS` 分支置于 PROJ ≥ 9.2 条件编译内；test_app_w2_r10 pin；`rg -nF "PJ_TYPE_DERIVED_PROJECTED_CRS" src/core/proj/qgscoordinatereferencesystem.cpp@origin/master → L1427`；`git log -S"PJ_TYPE_DERIVED_PROJECTED_CRS" origin/master -- src/core/proj/qgscoordinatereferencesystem.cpp → 6dd11772ce（基线内）` |
| VD-02-F03 | src/core/proj/qgscoordinatereferencesystem.cpp:2990-2992 | already-fixed | `codesQueryFailed` → 跳过 authority 同步而非清空列表；test_app_w2_r10 pin；`rg -nF "codesQueryFailed" src/core/proj/qgscoordinatereferencesystem.cpp@origin/master → L2992`；`git log -S"codesQueryFailed" origin/master -- src/core/proj/qgscoordinatereferencesystem.cpp → 096194d98c（基线内）` |
| VD-04-F01 | src/core/qobjectuniqueptr.h | fixed | QObjectParentUniquePtr::reset 自赋值守卫 `if ( p == mChild ) return;`（原实现先 delete 子对象再比较悬垂指针）；两个 reset 重载均带守卫，test_app_w2_r10 pin |
| VD-04-F02 | src/core/qgis.h qgsDoubleToString | fixed | 负 precision 在 double 域计算 `pow(10.0, -double(precision))`（`-precision` 在 INT_MIN 为有符号溢出 UB；inf 因子把有限输入格式化成 "nan"），roundFactor 非有限/非正回落 `'f',0`；test_core_swarm_w5_01::VD-04-F02（INT_MIN） |
| VD-09-F04 | src/core/textrenderer/qgstextrenderer.cpp:1342-1354 | already-fixed | `if ( !renderedSymbol ) break;`；test_app_w2_r10 pin；`rg -nF "renderedSymbol" src/core/textrenderer/qgstextrenderer.cpp@origin/master → L1139`；`git log -S"renderedSymbol" origin/master -- src/core/textrenderer/qgstextrenderer.cpp → 6dd11772ce（基线内）` |
| VD-09-F07 | src/core/vectortile/qgsvectortileutils.cpp:369-372 | already-fixed | sprite URL 按 RFC 3986 `url.resolved(sprite)` 解析；test_app_w2_r10 pin；`rg -nF ".resolved(" src/core/vectortile/qgsvectortileutils.cpp@origin/master → L376`；`git log -S".resolved(" origin/master -- src/core/vectortile/qgsvectortileutils.cpp → 8e628e862c（基线内）` |

R10 回归（本地 QT_QPA_PLATFORM=offscreen，`ninja -j2` 构建）：
- ./tests/test_crash_record → All tests passed (72 assertions in 6 test cases)
- ./tests/test_agent_tool_catalog → All tests passed (5452 assertions in 11 test cases)
- ./tests/test_core_swarm_w5_01 → All tests passed (193 assertions in 46 test cases)
- ./tests/test_recovery_dialog → All tests passed (62 assertions in 9 test cases)
- ./test_app_w2_r10 → All tests passed (41 assertions in 1 test case)
- 邻域：test_core_swarm_w5_04 (103/42)、test_r27_t04_cross_section_async (12/1)、test_app_swarm_w4_22 (146/25) 全绿
- test_app_swarm_w4_21 → 110/111：唯一失败 x-ag-01-p3-5 是 wave-1 的源码 pin，读取的是 `src/agent/llm_settings_dialog.cpp`（GOAL 硬排除文件，本 track 零改动）；该文件与 origin/master(dec0e3d243) 字节一致且 origin/master 版本同样不含被 pin 的 `statusOk( SicnuUi::Tokens::themeIsDark` → **基线既有漂移**（10d5063ba8 重构后未更新 pin），与本轮无关
- 构建事故记录：首次 `ninja -j2 …`（/tmp/w2-r10r11-build.log）在 tests/test_agent_tool_catalog.cpp:604 失败——我方 R10 新用例误用了不存在的 `registerBuiltins()`；改为 lane 既有 `registerCustomTool` 模式后重建通过

R10 小计：fixed 8 · already-fixed 13 · wontfix-with-reason 1 · needs-product-track 2 = 24。累计 216/255。

### R11（vendored 5 + engine 11 + xcut 8）— 逐条处置

| 编号 | 位置 | 状态 | 证据 |
|---|---|---|---|
| VD-05-F03 | src/gui/antigravity_codeeditor_stubs.cpp QgsLayoutHtmlWidget | fixed | setPageBreakDistance / setUserStylesheetEnabled 处理器里多余的默认参数 `loadHtml()`（绕过缓存重复抓取 URL）删除——vendored setter 内部已 recalculateFrameSizes / `loadHtml(true)`；htmlEditorChanged 的单次 load 保留（setHtml 仅存文本）；test_processing_w2_r11 pin（按 `->loadHtml(` 调用计） |
| VD-05-F04 | 同上 setGuiElementValues | fixed | 程序化 setChecked 只触发 toggled 不触发 clicked，模式切换处理器不运行 → 显式同步 mHtmlEditor / mUrlLineEdit / mFileToolButton 的 enabled（与两个 radio 处理器一致）；test_processing_w2_r11 pin；test_codeeditor_stubs 回归绿 |
| VD-07-F01 | src/gui/vector/qgsvectorlayerproperties.cpp:1066-1076 | already-fixed | 碰撞循环仅以 `stylesSelected.count() > 1` 为门，第一个样式不再豁免；`git log -S"the first style is not exempt"` → 096194d98c；test_processing_w2_r11 pin（函数体无 styleIndex 门） |
| VD-09-F08 | src/gui/auth/qgsauthconfigedit.cpp:37-44 | fixed | 生成的 Ui_QgsAuthConfigEdit 对 `buttonBox` 等指针无初始化（.build/linux-dev/src/ui/ui_qgsauthconfigedit.h:32 `QDialogButtonBox *buttonBox;`），disabled 分支的 `if ( buttonBox )` 读不定值 → 初始化列表加 `Ui::QgsAuthConfigEdit()` 值初始化基类（D-19）；test_processing_w2_r11 pin |
| VD-10-F05 | src/gui/qgsexpressionbuilderwidget.cpp exportUserExpressions_pressed | fixed | 短写检查（#2858）之上：`QFile` + 未检查的 `close()` → `QSaveFile` + `commit()` 门（flush 失败可见；失败/中断不留残缺 JSON 覆盖上次导出）；test_processing_w2_r11 pin |
| EN-06-F02 | src/processing/framework/provider_algorithm_adapter.cpp:421-445 | wontfix-with-reason | 见 D-12：vendored 基类 `QgsProcessingAlgorithm::postProcess` Q_ASSERT_X(mHasExecuted)（qgsprocessingalgorithm.cpp:880，仅 runPrepared :850 置位），prepare 失败/run 前取消调用 postProcess(false) 在 debug 构建中止（Q_ASSERT_X），release 构建下 Q_ASSERT_X 为空操作、调用即违反 vendored 前置条件（mHasExecuted 未置位）——两种构建都不是可依赖的清理路径；半 prepared 清理由实例析构 + context 临时层存储承担，run 后清理钩子（#1043）保持 vendored 允许的最大范围。契约注释写入 adapter；test_processing_w2_r11 pin |
| EN-06-F04 | src/processing/framework/output_retention.cpp archiveOutputs | fixed | 元数据未知的记录（sizeBytes<=0）原按 0 计入 2 GiB 预算 → stat 实际大小计入预算并在计划行报告（typed "budget" 拒绝不变；stat 只读，"预算前无盘效应"成立）；test_output_retention_archive::"archive sizes unknown-size records from disk in the plan" |
| EN-06-F06 | src/processing/framework/output_export.cpp exportFileNameFor / 转换重命名 | fixed | usedNames 键 ASCII 大小写折叠（foldNameKey/reserveName），`a.tif`+`A.tif` 的第二个被消歧而非静默覆盖；test_output_export_ocr_p1_2834::"export disambiguates case-folded name collisions"（大小写不敏感宿主上诚实跳过） |
| EN-06-F08 | src/processing/framework/output_committer.cpp commitImpl | fixed | 稳定路径存在而新 temp 缺失的 sidecar（.prj/.aux.xml 等）先移为 `.old` 并纳入 stagedOld/published：任何回滚路径恢复、成功后删除——旧 CRS/PAM 不再污染新数据；test_output_committer::"Re-commit to the same stable path drops stale sidecars" |
| EN-06-F09 | src/processing/framework/output_export.cpp:1312-1346 | fixed | Archived 记录在 ledger 无对应行时原直接落到 record.path 导出（跳过冷副本校验）→ typed "failed"（"archived record has no ledger entry — cold copy unresolvable"），与校验失败分支同契约；test_output_export_ocr_p1_2834::"archived record without a ledger row refuses to export"；**审查注记(RV-2 P3)**：调用方未传 archiveLedger（nullptr）时 Archived 记录仍走原始路径导出——gist 原文限定"传入了非空 archiveLedger 但无该行"，未传 ledger 表示调用方未要求冷副本校验（基线行为），不改（D-34） |
| EN-06-F10 | src/processing/framework/run_record.cpp numericText | fixed | 整数型 jsoncpp 值（isInt64/isUInt64）直接按 64 位打印，不再先过 asDouble()（9007199254740993 曾被打印成 9007199254740992，改写历史重跑参数）；test_run_record::"Parameter summary keeps >2^53 integers exact" |
| EN-08-F12 | gdal_tools gdal_dem / gdal_proximity / gdal_sieve / gdal_retile | fixed | gdal_grid 的 PIXEL_SIZE 域校验早已在位；dem 的 SCALE/ZFACTOR、proximity 的 MAX_DISTANCE 原被"跳过 flag 的门"兼作校验而静默丢弃非法值 → 显式抛错；sieve THRESHOLD 非数值/负数、retile 非正维度 → 抛错；test_processing_w2_r11 pin；test_gdal_tool_wrapper / test_processing_swarm_p2_cli / test_mixed_swarm_w4_78 / test_mixed_swarm_w1_39 回归绿；**审查修正(RV-2 P3)**：gdal_dem 的 SCALE/ZFACTOR 参数元数据 min 由 0.0 改为最小正 double，与"严格 > 0"的拒绝一致（D-32） |
| EN-08-F14 | native_raster_statistics.h:72-116；raster_statistics.cpp:88-106 | fixed | 两个报告写入器 `QFile` + 未检查 close → `QSaveFile` + `commit()` 门（短写/磁盘满可见）；HTML 标题 `layer->name().toHtmlEscaped()`；test_processing_w2_r11 pin |
| EN-08-F15 | generic_cli_algorithm.cpp:99-118,253-262,392-398 | fixed | MergedChannels → SeparateChannels（capturedStderr 不再恒空，diagnosticsTail 生效）；解析为空的 argv 元素跳过并告警；help HTML 对 JSON 文本的 name/description/displayName/body/command 全部 toHtmlEscaped；test_processing_w2_r11 pin；test_generic_cli_manifest 回归绿；**审查修正(RV-2 P2)**：只有"整个模板元素是单占位符"时空值才丢（字面 `""` 参数保留为空 argv 元素）；SeparateChannels 后 stderr 原只在失败时可见 → 循环内 stderr 实时 pushInfo + 日志（GDAL/OTB 进度不丢），captured 副本仍供失败诊断；r11 pin 同步（D-32） |
| EN-08-F16 | otb_lsms.cpp:31；otb_segmentation.cpp:105；otb_gray_level_cooccurrence_matrix.cpp | fixed | `-ranger` 由 'f',2 改 'g',15（0.01 网格吸附）；GLCM 校验 MIN<MAX（有限值）并点名两值；test_processing_w2_r11 pin |
| EN-08-F17 | raster_ndvi.cpp；band_math_algorithm.cpp；spectral_index_algorithm.cpp；native_hillshade.h；toolbox_raster_preflight.h | fixed | 见 D-18：`detail::GdalDatasetScope`（RAII）定义于 preflight 头一次，三份写入算法与两处 GDALOpen 探测复用，已处理路径 release() 保持 close→unlink 顺序；hillshade provider 改 `unique_ptr` 持有（reset() 保持 close→publish 顺序）；test_processing_w2_r11 pin（五站点无裸 GDALClose/delete） |
| X-BUILD-01-F03 | .github/workflows/ci.yml | wontfix-with-reason | 见 D-14：GOAL 硬约束 ci=none 且禁改 .github/workflows/**；该文件不在 #3002 文件表（lists/pr3002-files.txt 无 workflows 条目）；本地构建纪律由 -j2 保证 |
| X-EN-03-F02 | scripts/windows/build.cmd:176,202 | fixed | build_offline_bundle.cmd 已改环境变量传参，但 gist 点名的 build.cmd 两处仍把 `%LGDIR%` / `%BDIR%` 展开进 PowerShell 单引号字面量（失败日志汇总 / doctor --build-dir，路径含 `'` 即逸出注入）→ `set "R22_LOG_DIR=…"` / `set "R22_CACHE_DIR=…"` + `Join-Path $env:…`；test_processing_w2_r11 pin（两脚本所有 -Command 行无 `'%` / `%'`）。**Windows 脚本本机 not-executed**（Linux 宿主），仅静态核验 |
| X-EN-03-F03 | generic_cli / sar_unwrap_provider / local_worker_host；pi bridge | wontfix-with-reason | 见 D-15：在管面均已带进程树终止（generic_cli 取消/超时两分支 `containment.terminateTree(proc)`；sar_unwrap_provider.cpp:201-238 WorkerProcessGuard attach/armAfterStart/terminateTree；POSIX worker 新 session），唯一未闭合面是 Pi bridge stop() 的 `child.kill()`，位于 pi/**（本 run 禁改）→ 路由到持有 pi/** 的 track |
| X-EN-03-F04 | src/processing/framework/local_worker_pool.cpp:361-384 | already-fixed | retireWorker 无条件 `worker->guard.terminateTree( *worker->process )`（in-code 注释 "X-EN-03-F04: unconditional"）；terminateTree 对已退出 leader 清扫 pgid；test_processing_w2_r11 pin；`rg -nF "X-EN-03-F04" src/processing/framework/local_worker_pool.cpp@origin/master → L201`；`git log -S"X-EN-03-F04" origin/master -- src/processing/framework/local_worker_pool.cpp → de17211a81（基线内）` |
| X-BUILD-01-F04 | tests/test_classify_session_state.cpp:18-19；tests/CMakeLists.txt:8860-8874 | already-fixed | 见 D-13：文件已 include support/qsettings_redirect.h 且有 namespace 级 s_settingsRedirect（in-code 注释引 X-BUILD-01-F04）——审查行号已漂移；`rg -nF "X-BUILD-01-F04" tests/test_classify_session_state.cpp@origin/master → L13`；`git log -S"X-BUILD-01-F04" origin/master -- tests/test_classify_session_state.cpp → adbd220218（基线内）` |
| X-BUILD-01-F05 | tests/CMakeLists.txt:24191-24198 | already-fixed | `set_tests_properties(test_catch_forwarding PROPERTIES TIMEOUT 120)`（in-code 注释引 X-BUILD-01-F05）；该 -P 脚本内已无 execute_process；`rg -nF "X-BUILD-01-F05" tests/CMakeLists.txt@origin/master → L24265`；`git log -S"X-BUILD-01-F05" origin/master -- tests/CMakeLists.txt → 9c0fc44ccc（基线内）` |
| X-BUILD-01-F07 | tests/test_panel_persistence.cpp:49-64 | already-fixed | ensureApp() 设 pid 唯一 organization + `QStandardPaths::setTestModeEnabled(true)`（in-code 注释引 X-BUILD-01-F07）；`rg -nF "X-BUILD-01-F07" tests/test_panel_persistence.cpp@origin/master → L59`；`git log -S"X-BUILD-01-F07" origin/master -- tests/test_panel_persistence.cpp → ae06ffe6c1（基线内）` |
| X-BUILD-01-F08 | tests/CMakeLists.txt（原 :15815,15927） | already-fixed | `rg SICNU_FAULT_REGISTRY_SOURCE tests/ src/ cmake/` 仅剩 test_build_wiring_drift.cpp 的一处注释提及——该变量已不存在于 tests/CMakeLists.txt，"被编入测试"的前提消失 |

R11 回归（本地 QT_QPA_PLATFORM=offscreen，`ninja -j2` 构建，sicnu_geo_rs 一并重链通过）：
- ./test_processing_w2_r11 → All tests passed (111 assertions in 2 test cases)
- ./tests/test_output_export_ocr_p1_2834 → All tests passed (43 assertions in 3 test cases)
- ./tests/test_output_retention_archive → All tests passed (269 assertions in 22 test cases)
- ./tests/test_run_record → All tests passed (147 assertions in 9 test cases)
- ./tests/test_output_committer → All tests passed (131 assertions in 15 test cases)
- 邻域：test_provider_algorithm_adapter (52/5)、test_gdal_tool_wrapper (44/8)、test_generic_cli_manifest (40/4)、test_run_record_store (10131/11)、test_run_record_export (157/13)、test_output_export_convert (137/10)、test_output_export_split_resume (58/7)、test_output_retention (68/10)、test_output_archived_read (188/8)、test_export_archive (73/5)、test_processing_swarm_p2_cli (20/2)、test_mixed_swarm_w4_78 (170/19)、test_mixed_swarm_w1_39 (23/4)、test_codeeditor_stubs (22/2) 全绿
- 测试侧返工记录（均为夹具/pin 笔误，产品代码未因此改动）：lsms pin 空格与源文件风格不符；"no ledger entry" 用例的导出目标与源目录重叠被既有 InvalidDestination 防护正确拒绝（源移入子目录）；VD-05 pin 应按调用而非单词计（注释里也含 loadHtml）
- **R10 → R11 期间的三条更正**（详见 DECISIONS D-11/D-15/D-16 与 UI3-03-F05）：qgsvectorlayerproperties / qgsauthconfigedit 并非上游原样；X-EN-03-F03 不属 needs-product-track；UI3-02-F16 与 UI3-03-F05 并非 already-fixed / not-reproduced——四条均在核验原始文本与当前代码后改为 fixed / wontfix+路由，相应修复与测试已落地

R11 小计：fixed 15 · already-fixed 6 · wontfix-with-reason 3 = 24。累计 240/255。

### R12（尾片 2 条）— 逐条处置

| 编号 | 位置 | 状态 | 证据 |
|---|---|---|---|
| X-TE-01-F05 | tests/test_georef_window_rpc_mode.cpp ensureApp | already-fixed | cc7e16da51（已在基线内："xcut X-TE batch: test-trustworthiness findings … F05"）：ensureApp() 设 pid 唯一 organization + `QStandardPaths::setTestModeEnabled(true)`，面板经默认 QSettings 的写入落在 pid 专属 scratch 域（in-code 注释引 X-TE-01-F05）；`git merge-base --is-ancestor cc7e16da51 dec0e3d243` 退出码 0；`rg -nF "X-TE-01-F05" tests/test_georef_window_rpc_mode.cpp@origin/master → L38`；`git log -S"X-TE-01-F05" origin/master -- tests/test_georef_window_rpc_mode.cpp → cc7e16da51（基线内）` |
| EN-32-F02 | tools/sample_foundry.cpp verifyDirectory | wontfix-with-reason | wontfix-with-reason（写范围，D-23 更正 / RV-3 P1）：缺陷真实且本地可复现——伪造 manifest `files[].name` 为 `../<sibling>.tif`（或绝对路径），记录目录外文件的真实 bytes/sha256 并重算 `self_fingerprint` 后，`verifyDirectory` 返回 ok 且 `files_checked` 计入目录外文件（校验器为目录外文件背书）。修复落在 `tools/sample_foundry.cpp`，而 GOAL Write scope 不含 `tools/**`（仅 src/tests/scripts/examples/docs/data）→ 修复与对应用例一并回退，补丁与用例原文逐字保存于 `.planning/swarm-p2p3-wave2-202612/EN-32-F02-PATCH.md`（含复现步骤）；路由：持有 `tools/**` 的 track 按补丁直接应用（`isPlainManifestName` 守卫：非空、无分隔符、非 ./..、无盘符形式，否则整份 manifest 拒绝） |

R12 回归：./test_sample_fixtures → All tests passed (26147 assertions in 29 test cases)；`ctest --preset linux-dev -R '_w2_' -E '_NOT_BUILT' -j1` → 100% tests passed out of 53。


R9 小计：fixed 10 · already-fixed 13 · not-reproduced 1 = 24。累计 192/255。
### Phase 5 — 全量定向回归（本地 QT_QPA_PLATFORM=offscreen）

**门禁 `ctest -R '_w2_'`**：首跑 Total Tests 33，其中仅 10 条真实用例（test_w2_r6::），其余 23 条是旧 swarm track 的 `_NOT_BUILT` 门控占位——R2/R7–R11 的 9 条专属 lane 以裸用例名注册、不含 `_w2_`，门禁选不到（D-22）。补 `TEST_PREFIX "<lane>::"` 并重新 configure 后：52 条真实用例 → **100% tests passed**（9.47 s）；R8 lane 新增 EN-26-F06 行为用例后 53 条 → **100% tests passed**（11.20 s）。

**79 条已构建 lane 串行直跑**（每条二进制全部用例，等价 -j1；逐 lane 结果见下）：

- 74/79 全绿（含全部 `_w2_` 专属 lane 与各轮邻域 lane）。
- `test_teaching_fake_grader_cli` exit=2 —— 不是测试 lane，是供 test_teaching_admin_core 使用的假 CLI 夹具（直接运行打印用法退出），排除。
- `test_app_swarm_w4_21` 110/111 —— 唯一失败 x-ag-01-p3-5 是 wave-1 源码 pin，读取 `src/agent/llm_settings_dialog.cpp`（GOAL 硬排除文件，本 track 零改动，与 origin/master 字节一致且 origin/master 版本同样不含被 pin 文本）→ **基线既有漂移**，不属本 track。
- `test_experiment_swarm_w4_29` 21/22 → **本 track 回归（已修）**：R8 的 EN-26-F06 实现把"存在但无效"的 support 也标为 insufficientSupport，违反 wave-1 契约 F-S-experiment-01-06（无效值以 `invalid_support:` 备注披露、不触发门）。更正为仅标记**缺失**（D-20），补 5 子场景行为测试；复跑 22/22（151 断言）。
- `test_experiment_evaluation` 33/34 → **夹具对齐（D-21a）**：EN-27-F03 身份门要求 bundle 与 run 的 algorithm/dataset/split/params 指纹一致，而该用例的重放 run 未清空 datasetVersionId（被导出的 run 已清空）。对齐夹具并新增"数值相同但数据集绑定不同 → 不是复现（identity pins differ）"断言；复跑 34/34（615 断言）。
- `test_classification_pipeline` 24/26 → **夹具对齐（D-21b）**：EN-30-F05 使"主 sidecar 缺失但 `.last-good` 存活"正常加载（清单修复的本意），该用例只删主文件即断言 ModelSidecarMissing / Int32。对齐为同时删除 `.last-good`，并新增"只删主文件 → 正常加载并产出"断言；复跑 26/26（263 断言）。
- `test_sample_fixtures` 在首轮尚未构建（`_NOT_BUILT`）；R12 构建后 29/29。

修正后复跑：test_experiment_w2_r8 53 断言/6 用例、test_experiment_swarm_w4_29 151/22、test_experiment_evaluation 615/34、test_classification_pipeline 263/26、test_sample_fixtures 26147/29 全绿；sicnu_geo_rs 随 comparison_ext.cpp 变更重链通过。

**契约翻转声明**（与 R6 的 EN-19-F03 同类）：EN-26-F06 / EN-27-F03 / EN-30-F05 三条修复改变了既有被测行为；本 track 依据清单原文判定清单一侧正确（缺失 support 不能证明阈值达成；不同输入的相同指标不是复现；last-good 恢复不得被 QFile::exists 预判挡住），并保留 wave-1 已明确测试的 F-S-experiment-01-06 披露契约不变。若产品侧认为旧行为才是契约，这三条应改判 needs-product-track。

R12 小计：already-fixed 1 · wontfix-with-reason 1 = 2。累计 242/255。

### R13（#3002 合入后回清单的 13 条原 deferred-owned-by-3002）— 逐条处置

rebase 到 origin/master=08653f39d8（#3002/#3015/#3017/#3018/#3019 均已合入；`git merge-tree --write-tree` 预演：仅 `.gitignore` 冲突，两侧白名单均保留，与 #3018 的解法一致；12 个与 master 同改的文件自动合并且本 track 的 hunk 全部在位；`git diff --name-only origin/master -- .github` → 空）。处置基于 rebase 后的代码。

| 编号 | 位置 | 状态 | 证据 |
|---|---|---|---|
| AG3-02-F04 | src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 | already-fixed | 基线 continuum_valid 已含 `std::is_sorted` + `std::adjacent_find(...)==end()`（重复）+ `back()>front()` 三重判定——[500,700,600] 与重复波长均 false；`rg -nF "std::adjacent_find( wavelengthsNm" src/agent/spatial_tools/spectral_spatial_tools.cpp@origin/master → L267`；`git log -S"std::adjacent_find( wavelengthsNm" origin/master -- src/agent/spatial_tools/spectral_spatial_tools.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F05 | src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 | already-fixed | 基线按 WAVELENGTH_UNITS 换算（um/µm/micrometers/microns ×1000；m/meters/metres ×1e9），0.66 um → 660 nm；`rg -nF "WAVELENGTH_UNITS" src/agent/spatial_tools/spectral_spatial_tools.cpp@origin/master → L102`；`git log -S"WAVELENGTH_UNITS" origin/master -- src/agent/spatial_tools/spectral_spatial_tools.cpp → 4251cf9ca7（基线内）` |
| AG3-02-F06 | src/agent/runtime/agent_tool_host.cpp:859-867 | fixed | execute() 对 `spatial:raster_inspect` / `spatial:vector_inspect`（纯 GDAL 读取，不触碰 GUI 线程服务）改经 `QtConcurrent::run` 执行、`QFutureWatcher` 在 keeper 线程完成（与 python approval 快照同一模式）；`spatial:geometric_registration` 本就经 dispatcher/Task Center 异步。**残留声明**：`asset:export` / `asset:discard` 仍在 GUI 线程同步执行——它们驱动 AgentServices/DataManager（GUI 线程对象），移到 worker 需先解决其线程契约，路由到 outputs track。行为用例 test_agent_tool_host::"AG3-02-F06: raster inspect completes off the GUI thread and is delivered on it"（结果 success、bandCount=2、toolCompleted 在调用线程投递）+ test_app_w2_r10 R13 pin（QtConcurrent 路径位于同步路径之前）（D-35） |
| EN-30-F15 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 等待循环加墙钟预算 `kMaxRuntimeMs = 60*60*1000`（与 processing 层 otb_tool_wrapper.cpp:207 的 OTB 既有预算同一先例）→ 超时 `terminateTree` + typed "OTB Segmentation timed out after %1 s and was terminated."；`WorkerProcessGuard` 进程树 containment（attach/armAfterStart）；取消路径同样改为 terminateTree。**契约翻转**：超过 60 分钟的合法 OTB 分割此前会继续直至完成，现在被终止（与 processing 层 OTB 包装器一致）。本机无 otbcli（`which otbcli` 空）→ 不可行为验证；test_analysis_w2_r7 R7 pins（预算常量、超时文案、terminateTree、无 proc.kill()） |
| EN-40-F02 | src/analysis/segmentation/rs_otb_segmenter.cpp:197-212 | fixed | 同 EN-30-F15（同一处：进程树 containment + 60 分钟墙钟预算，死锁/卡 I/O/不退出的 OTB 以 typed 超时结束）；test_analysis_w2_r7 R7 pins |
| EN-30-F16 | src/analysis/segmentation/rs_otb_segmenter.cpp:266-277 | fixed | `relabelAllVoidSegments` 失败由"仅日志、best-effort、ok=true"改为 fail-closed：errorMessage "OTB segmentation succeeded but the void relabel pass failed …"，segMap 清空，ok=false——返回带 void 伪对象的图正是 void 契约（R5 NoData audit）所禁止的。**契约翻转**（清单明示）。test_analysis_w2_r7 R7 pin（含 "void relabel skipped" 文案已消失） |
| EN-40-F03 | src/analysis/segmentation/rs_multires_segmenter.cpp:399-400 | wontfix-with-reason | wontfix-with-reason：native multires 是整图区域合并算法（4 邻接、全局合并顺序），主要内存不是四个 Float32 波段缓冲（示例 1.6 GB）而是 pixelToNode + nodes + sum/sumSq（≈70 B/有效像素 ≈ 7 GB）；波段缓冲仅在初始化阶段读取，但所有权属公开 `segment(bands,…)` 契约的调用方，提前释放需改 API/所有权；分块流式重写会在接缝改变合并结果（数值变化 → 产品决策），typed 内存预算拒绝会把"慢但能算"变成失败（契约变化）。可扩展替代 = OTB 路径。路由：segmentation track |
| UI3-02-F09 | src/app/obia/rs_obia_main_window.cpp:1101 | fixed | 调用点原丢弃 `parseUncertaintyCsv` 的返回值 → 表头缺失/截断行/非数值的 sidecar 解析为空表且无提示（dock 显示"无不确定对象"）；现捕获 error：状态栏 10 s "Uncertainty sidecar ignored (%1)" + qWarning，分类结果本身不受影响（解析器校验为 wave-1 a1029d69d9 + test_app_swarm_w4_20 已覆盖）；test_app_w2_r10 R13 pin |
| UI3-02-F12 | src/app/main_window.cpp:502 | fixed | sidecar writeProject handler 捕获 `catalogEmbedded`/diagnostics；sidecar 写成功但目录未嵌入 → `notifyAutosaveIssue("The autosave copy was written WITHOUT the SICNU data catalog — recovery from it would lose datasets and labels: …")`（非模态：NotificationStore + qWarning，定时器路径不出模态框）；test_app_w2_r10 R13 pin |
| UI3-02-F13 | src/app/main_window.cpp:564 | needs-product-track | needs-product-track（两种读法）：(a) 维持现状——autosave 在 GUI 线程同步写、按配置间隔精确触发、超过 2 s 预算仅事后通知（大型/慢存储项目每个间隔冻结 UI 一次）；(b) 自适应退避——写耗时超过预算时把有效间隔拉长（冻结变少，但偏离用户配置的 intervalSec 契约）；(c) 后台快照写——不冻结，但 QgsProject::write 非线程安全，需要线程安全的项目快照设计。无法判定哪一侧正确：(b)/(c) 改变对外契约（配置间隔）或需架构投入；现状的"事后通知"已是基线行为。路由：session/autosave 产品 track |
| UI3-03-F02 | src/app/widgets/roi_statistics_widget.cpp:260,361 | fixed | worker 原在池线程解引用 `self->m_requestEpoch`（`!self` 检查与读取之间面板被销毁 = UAF；epoch 本身虽是 atomic）；改为 `std::shared_ptr<std::atomic<uint64_t>> m_requestEpoch`，worker 按值捕获、以 `epoch->load()` 判定，不再解引用 widget；`self` 仅在 GUI 线程回调中检查/使用；band checkpoint 处同一判定。test_app_w2_r10 R13 pin（header 共享状态、`epoch->load() != reqId`、worker 行不再含 `!self || *self->m_requestEpoch`） |
| UI3-03-F06 | src/app/widgets/roi_statistics_widget.cpp:314-317 | fixed | 原 `static_cast<int>(std::floor(pxMin))` 先转换再 clamp（远离栅格的超大坐标/极小像素 → 越界 double→int 为 UB，wrap 后的值再被 clamp）；改为 double 域先夹取到 [0, W]/[0, H] 再转换；非有限角点 → "ROI cannot be mapped into raster pixels."（GUI 线程回调）。test_app_w2_r10 R13 pin |
| X-IO-02-F03 | src/app/widgets/spectral_profile_widget.cpp:541 | already-fixed | 基线 `toLayerCrs` 对 CRS 变换失败返回 `std::nullopt`，两处调用点（:293-300、:595-601）直接返回不再按地图坐标取像素；`rg -nF "X-IO-02-F03" src/app/widgets/spectral_profile_widget.cpp@origin/master → L552`；`git log -S"X-IO-02-F03" origin/master -- src/app/widgets/spectral_profile_widget.cpp → 309231de73（基线内）` |

R13 小计：fixed 8 · already-fixed 3 · needs-product-track 1 · wontfix-with-reason 1 = 13。累计 255/255。小结：13 条 = fixed 8 / already-fixed 3 / needs-product-track 1 / wontfix-with-reason 1（EN-40-F03）；`open` = 0。行为用例：test_agent_tool_host（AG3-02-F06）；其余为 source pin（OTB 本机不可执行、GUI 窗口类不在快速 lane 内）。

### Phase 6 — 三审闭合（RV-1 / RV-2 / RV-3，均只读子代理）

逐条发现与处置见 `REVIEW_LOG.md`（gate 8：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0）。本节只记审查引起的产品代码/用例改动与决策落点。

**rebase**：`git fetch origin && git rebase origin/master`（08653f39d8：#3002/#3015/#3017/#3018/#3019 均已合入）。`git merge-tree --write-tree origin/master HEAD` 预演 exit 1，唯一冲突 `.gitignore`（两侧 track 白名单，按 #3018 同法两侧均保留）；14 个提交重放成功；12 个与 master 同改的文件（main_window.cpp、qgsclassificationmainwindow.cpp、output_committer.cpp、provider_algorithm_adapter.cpp、generic_cli_algorithm.cpp、native_hillshade.h、raster_ndvi.cpp、band_math_algorithm.cpp、spectral_index_algorithm.cpp、toolbox_raster_preflight.h、tests/CMakeLists.txt、test_python_plugin_manager.cpp）自动合并，track hunk 逐个核在位；`git diff --name-only origin/master -- .github` → 空。重新配置 `cmake --preset linux-dev` → exit 0（"Generating done (45.6s)"）。

**审查引起的产品代码改动**（均为本 track 自己修复的回归或补强）：

| 改动 | 来源 | 用例 |
|---|---|---|
| split.cpp fold 上界按族（leave-one-* = assignment 数） | RV-2 P1 | test_dataset_w2_r7 "EN-25-F10: leave-one-out manifests number folds past foldCount" |
| leakage_audit.cpp 只枚举跨侧对（预算计被检查的对） | RV-2 P1 | test_w2_r6 "EN-25-F04" 重写（干净成功 / pair_cap 拒 / 100+100 findings） |
| rs_training_data_extraction.cpp OFTInteger64 分支 | RV-2/RV-3 P1 | test_analysis_w2_r7 "EN-30-F19"（Integer64 读回类型断言等 3 节） |
| data_doctor.cpp 逐波段询问分类器 | RV-2 P1 | test_w2_r6 "EN-16-P3-7"（3 波段恰 1 条，"Band 2"） |
| benchmark_runner.cpp seed_hex 无损回程 | RV-2 P1 | test_experiment_w2_r8 "EN-26-F14" 扩展 |
| rs_scan_pool.cpp 回退有界等待 → X-UI-07-F05 改判 wontfix | RV-2/RV-3 P1 | 删除 r10 pin；文件与基线零差异 |
| tools/sample_foundry.cpp + test 回退 → EN-32-F02 改判 wontfix | RV-3 P0 | 补丁存 EN-32-F02-PATCH.md |
| reproduction_bundle.cpp 元数据 sha256 = 副本摘要 | RV-3 P2 | r9 pin |
| lab_report_writers.cpp renameReplaceQuiet / 唯一暂存名 / Text | RV-3/RV-2 P2 | r8 pin |
| rs_class_order.cpp double 域范围检查（EN-30-F06 → fixed） | RV-1 P2 / RV-3 | test_analysis_w2_r7 "EN-30-F06" |
| generic_cli_algorithm.cpp 字面 "" 保留 + stderr 实时转发 | RV-2 P2 | r11 pin |
| rs_roi_labeler.cpp 面积+周长估计、非有限拒绝 | RV-2 P2/P3 | test_analysis_w2_r7 "EN-30-F18"（行为） |
| atomic_fs.cpp publishStagedGroup 对未恢复 journal 拒绝发布 | RV-2 P2 | 既有 atomic_fs lanes 回归 |
| rs_pixel_rasterizer.cpp / rs_pixel_window.cpp double 域夹取 | RV-2 P3 | test_analysis_w2_r8 "EN-40-F05" 改为 (0,0,1000,1000) |
| raster_reader.cpp 读预算 ResourceExhausted | RV-2 P3 | test_w2_r6 "EN-18-F08" |
| gdal_dem.cpp 参数 min = 最小正 double | RV-2 P3 | test_gdal_tool_wrapper "EN-08-F12"（行为） |
| feature.cpp `resize(max(nbPoints,0))` | RV-2 P3 | 既有 r10 pin |
| rs_otb_segmenter.cpp 60 min 预算 + 树 containment + relabel fail-closed | R13 | test_analysis_w2_r7 R7 pins |
| agent_tool_host.cpp raster/vector inspect 异步 | R13 | test_agent_tool_host "AG3-02-F06"（行为）+ r10 R13 pin |
| rs_obia_main_window.cpp / main_window.cpp / roi_statistics_widget.{h,cpp} | R13 | r10 R13 pins |

**门禁 3 补用例**（17 条原无点名用例的 fixed）：行为用例 EN-28-F03（pool mtime）、EN-29-F07（孤儿上限）、EN-39-F07（python -I 导入 model/__all__）、EN-16-P3-5/7/8/15、EN-17-F09、EN-18-F02、EN-30-F18；并发 smoke + pin EN-16-P3-4；source pin EN-16-P3-2、EN-17-F03、EN-17-F10、EN-18-F03/F05/F06；EN-38-F02 与 X-DATA-01-F05 以标签/断言并入既有同区域用例。
### Phase 7 — 终版验证（源码定稿后的最终树；本节与随后写入的文档不改变任何门禁步的输入）

**重建**：三审修复后以目标名重建全部 lane 与 local-gate 目标（`cmake --build --preset linux-dev --target …`，-j2）：`[1/109] Linking CXX executable test_observability_export` 起 109 步，`BUILD_EXIT=0`。
红→绿对照实验（RV 4-t / 4-h）曾把 `split.cpp` / `data_doctor.cpp` / `leakage_audit.cpp` 临时换回修复前版本再还原，还原后 mtime 新于多数产物，故本次一次性重链全部目标，保证下列结果的二进制均来自最终源码。

**127 条 lane 串行直跑**（每条二进制全部用例，等价 `-j1`；环境与 ctest 注册一致：`QT_QPA_PLATFORM=offscreen`、`SICNU_SOURCE_DIR=<worktree>`）：**124/127 exit=0**；非零退出 3 条，逐条归因见下表。

| lane | exit | 结果 / 归因 |
|---|---|---|
| `cli_history_export_fixture` | 2 | 夹具而非测试 lane（供 test_cli_history_dispatch 使用，直接运行打印用法退出） |
| `test_dataset_quality_scale` | 42 | test cases:   3 \|   2 passed \| 1 failed assertions: 732 \| 731 passed \| 1 failed；基线既有红（RV 4-h）：`100k metadata catalog` :340 `REQUIRE(report.hasValue())`；对照实验把 `src/dataset/leakage_audit.cpp` 换回修复前版本重建 → 同一断言同样失败；`.planning/arch-debt-layer2-wrappers-and-direction-202612/EVIDENCE.md:103` 记录基线即红 |
| `test_workbench_full_shell_lifecycle` | 139 | test cases:   15 \|   14 passed \| 1 failed assertions: 1676 \| 1675 passed \| 1 failed；规范模式（ctest，每用例独立进程 + 注册环境）**15/15**：`ctest -R '^Full shell:'` → 14/14，`-R '^Dataset, experiment and run catalogs page'` → 1/1。直跑整二进制不是回归：(a) 进程内顺序依赖——失败用例 `a new project cannot export the previous experiment's runs` 单独运行 11/11 通过，仅在同进程先运行其它用例后失败于 `tests/test_workbench_full_shell_lifecycle.cpp:384`（`exportLabReport` 依赖进程级 `s_labRecorder`，`src/app/main_window_project.cpp:693`；本 track 对该文件 0 行改动，diff 未新增任何模态 UI）；(b) exit 139 是 `ALL TESTS PASSED` 之后静态析构期的 SIGSEGV（`libopencv_dnn` → `libnvidia-glcore`）——ctest 注册环境由 `cmake/SicnuTestEnv.cmake:358` 设 `OPENCV_VULKAN_RUNTIME=/nonexistent` 屏蔽 OpenCV DNN 的 Vulkan 后端，直跑缺少该变量；补上注册环境后崩溃消失（exit 42，14/15，仅剩 (a)） |

其余 124 条全部 exit=0（逐 lane 的 Catch2 摘要行：

<details><summary>exit=0 的 lane（124 条）</summary>


| lane | exit | Catch2 摘要 |
|---|---|---|
| `test_adversarial_m2` | 0 | All tests passed (1208 assertions in 8 test cases) |
| `test_adversarial_m3` | 0 | All tests passed (382 assertions in 6 test cases) |
| `test_adversarial_m5` | 0 | All tests passed (84 assertions in 4 test cases) |
| `test_agent_ops_benchmark_writer` | 0 | All tests passed (29 assertions in 3 test cases) |
| `test_agent_ops_core` | 0 | All tests passed (516 assertions in 49 test cases) |
| `test_agent_swarm_p2_data_platform` | 0 | All tests passed (30 assertions in 3 test cases) |
| `test_agent_swarm_w4_06` | 0 | All tests passed (68 assertions in 11 test cases) |
| `test_agent_tool_catalog` | 0 | All tests passed (5452 assertions in 11 test cases) |
| `test_agent_tool_host` | 0 | All tests passed (418 assertions in 12 test cases) |
| `test_analysis_swarm_w4_14` | 0 | All tests passed (25 assertions in 5 test cases) |
| `test_analysis_w2_r7` | 0 | All tests passed (128 assertions in 10 test cases) |
| `test_analysis_w2_r8` | 0 | All tests passed (32 assertions in 4 test cases) |
| `test_app_swarm_w1_12` | 0 | All tests passed (69 assertions in 11 test cases) |
| `test_app_swarm_w4_18` | 0 | All tests passed (27 assertions in 5 test cases) |
| `test_app_swarm_w4_22` | 0 | All tests passed (146 assertions in 25 test cases) |
| `test_app_w2_r10` | 0 | All tests passed (57 assertions in 2 test cases) |
| `test_asset_preview_service` | 0 | All tests passed (1424 assertions in 10 test cases) |
| `test_atomic_fs_caller_contract` | 0 | All tests passed (287 assertions in 18 test cases) |
| `test_atomic_wave8_sidecar_pairing` | 0 | All tests passed (12 assertions in 2 test cases) |
| `test_chunk_contract_11` | 0 | All tests passed (63 assertions in 10 test cases) |
| `test_classification_pipeline` | 0 | All tests passed (263 assertions in 26 test cases) |
| `test_classifier_mlp` | 0 | test cases:  5 \|  3 passed \| 2 skipped assertions: 27 \| 27 passed |
| `test_class_order` | 0 | All tests passed (29 assertions in 6 test cases) |
| `test_cli_history_dispatch` | 0 | All tests passed (170 assertions in 3 test cases) |
| `test_cn_product_families11` | 0 | All tests passed (768 assertions in 9 test cases) |
| `test_cn_product_fixtures` | 0 | All tests passed (282 assertions in 3 test cases) |
| `test_cn_products` | 0 | All tests passed (1720 assertions in 30 test cases) |
| `test_core_swarm_w5_01` | 0 | All tests passed (193 assertions in 46 test cases) |
| `test_crash_record` | 0 | All tests passed (72 assertions in 6 test cases) |
| `test_d19_benchmark` | 0 | All tests passed (97 assertions in 12 test cases) |
| `test_d19_foundry_benchmark_chain` | 0 | All tests passed (99 assertions in 3 test cases) |
| `test_data_doctor_batch` | 0 | All tests passed (178 assertions in 12 test cases) |
| `test_data_platform_surface` | 0 | All tests passed (220 assertions in 12 test cases) |
| `test_dataset_e2e_examples` | 0 | All tests passed (60 assertions in 4 test cases) |
| `test_dataset_w2_r7` | 0 | All tests passed (28 assertions in 5 test cases) |
| `test_data_swarm_w1_15` | 0 | All tests passed (67 assertions in 10 test cases) |
| `test_data_swarm_w4_28` | 0 | All tests passed (157 assertions in 19 test cases) |
| `test_data_w2_r2` | 0 | All tests passed (598 assertions in 11 test cases) |
| `test_e2e_open_issues` | 0 | All tests passed (485 assertions in 44 test cases) |
| `test_experiment_bridge_r4` | 0 | All tests passed (16 assertions in 3 test cases) |
| `test_experiment_evaluation` | 0 | All tests passed (615 assertions in 34 test cases) |
| `test_experiment_swarm_w4_29` | 0 | All tests passed (151 assertions in 22 test cases) |
| `test_experiment_w2_r8` | 0 | All tests passed (64 assertions in 6 test cases) |
| `test_experiment_w2_r9` | 0 | All tests passed (28 assertions in 2 test cases) |
| `test_exprs_external_process` | 0 | All tests passed (167 assertions in 16 test cases) |
| `test_gc_retention_plan` | 0 | All tests passed (78 assertions in 4 test cases) |
| `test_gdal_tool_wrapper` | 0 | All tests passed (54 assertions in 9 test cases) |
| `test_geospatial_swarm_w1_19` | 0 | All tests passed (106 assertions in 13 test cases) |
| `test_geospatial_swarm_w4_31` | 0 | All tests passed (55 assertions in 12 test cases) |
| `test_geospatial_swarm_w4_32` | 0 | All tests passed (113 assertions in 35 test cases) |
| `test_governance_ocr_p1_2849` | 0 | All tests passed (19 assertions in 2 test cases) |
| `test_io_atomic_failures` | 0 | All tests passed (99 assertions in 16 test cases) |
| `test_io_catalog_query` | 0 | All tests passed (59 assertions in 11 test cases) |
| `test_io_doctor` | 0 | All tests passed (63 assertions in 9 test cases) |
| `test_io_fabric_catalog` | 0 | All tests passed (103 assertions in 12 test cases) |
| `test_io_fabric_locality_11` | 0 | All tests passed (48 assertions in 6 test cases) |
| `test_io_fabric_multidim_11` | 0 | All tests passed (87 assertions in 7 test cases) |
| `test_io_fabric_operators` | 0 | All tests passed (82 assertions in 7 test cases) |
| `test_io_fabric_plan` | 0 | All tests passed (101 assertions in 9 test cases) |
| `test_io_fabric_scale` | 0 | All tests passed (40 assertions in 7 test cases) |
| `test_io_fidelity` | 0 | All tests passed (34 assertions in 4 test cases) |
| `test_io_grid_descriptor` | 0 | All tests passed (101 assertions in 7 test cases) |
| `test_io_paths` | 0 | All tests passed (97 assertions in 16 test cases) |
| `test_io_product_registry` | 0 | All tests passed (55 assertions in 9 test cases) |
| `test_io_products` | 0 | All tests passed (53 assertions in 6 test cases) |
| `test_known_answer_corpus_8` | 0 | All tests passed (194 assertions in 6 test cases) |
| `test_lab_offline_e2e` | 0 | All tests passed (81 assertions in 2 test cases) |
| `test_lab_report` | 0 | All tests passed (418 assertions in 18 test cases) |
| `test_lab_report_cli` | 0 | All tests passed (66 assertions in 4 test cases) |
| `test_leakage_audit_coverage` | 0 | All tests passed (281 assertions in 7 test cases) |
| `test_mixed_swarm_w1_16` | 0 | All tests passed (35 assertions in 5 test cases) |
| `test_mixed_swarm_w1_20` | 0 | All tests passed (36 assertions in 8 test cases) |
| `test_mixed_swarm_w4_30` | 0 | All tests passed (50 assertions in 15 test cases) |
| `test_mlops9_split` | 0 | All tests passed (497 assertions in 12 test cases) |
| `test_obia_operators` | 0 | All tests passed (183 assertions in 19 test cases) |
| `test_object_hierarchy` | 0 | All tests passed (310 assertions in 41 test cases) |
| `test_observability_export` | 0 | All tests passed (45 assertions in 8 test cases) |
| `test_otb_operators` | 0 | test cases:  17 \|  14 passed \| 3 skipped assertions: 179 \| 179 passed |
| `test_output_committer` | 0 | All tests passed (131 assertions in 15 test cases) |
| `test_output_export_ocr_p1_2834` | 0 | All tests passed (43 assertions in 3 test cases) |
| `test_output_retention_archive` | 0 | All tests passed (269 assertions in 22 test cases) |
| `test_pixel_rasterizer` | 0 | All tests passed (17 assertions in 6 test cases) |
| `test_pixel_window` | 0 | All tests passed (13 assertions in 3 test cases) |
| `test_platform7_library` | 0 | All tests passed (311 assertions in 19 test cases) |
| `test_plugin_ui_schema` | 0 | All tests passed (29 assertions in 9 test cases) |
| `test_processing_swarm_p2_cli` | 0 | All tests passed (20 assertions in 2 test cases) |
| `test_processing_swarm_w4_46` | 0 | All tests passed (65 assertions in 14 test cases) |
| `test_processing_w2_r11` | 0 | All tests passed (113 assertions in 2 test cases) |
| `test_r12b_e2e_durability` | 0 | All tests passed (463 assertions in 66 test cases) |
| `test_r14_D_durable_writes` | 0 | All tests passed (147 assertions in 11 test cases) |
| `test_r15_B_geodata_persistence` | 0 | All tests passed (8314 assertions in 20 test cases) |
| `test_r15_B_partition_metadata` | 0 | All tests passed (938 assertions in 6 test cases) |
| `test_r22_data_security_consistency` | 0 | All tests passed (94 assertions in 9 test cases) |
| `test_r24_b_leakage_bucket` | 0 | All tests passed (18 assertions in 2 test cases) |
| `test_r24_b_lineage_reattach` | 0 | All tests passed (118 assertions in 4 test cases) |
| `test_r26_workbench_roi_histogram` | 0 | All tests passed (34 assertions in 4 test cases) |
| `test_r28_t05_bundle_import_safety` | 0 | All tests passed (182 assertions in 7 test cases) |
| `test_r30_t01_sampling_budget` | 0 | All tests passed (752 assertions in 6 test cases) |
| `test_r30_t01_science_e2e` | 0 | All tests passed (1486 assertions in 4 test cases) |
| `test_r30_t07_gui` | 0 | All tests passed (406 assertions in 12 test cases) |
| `test_r33_t03_prefetch` | 0 | All tests passed (5161 assertions in 4 test cases) |
| `test_r33_t04_experiment_admission` | 0 | All tests passed (22 assertions in 3 test cases) |
| `test_recovery_dialog` | 0 | All tests passed (62 assertions in 9 test cases) |
| `test_roi_statistics_teardown_r4` | 0 | All tests passed (28 assertions in 3 test cases) |
| `test_roi_statistics_widget` | 0 | All tests passed (29 assertions in 1 test case) |
| `test_roi_tool_magicwand` | 0 | All tests passed (208 assertions in 2 test cases) |
| `test_rs_operators` | 0 | All tests passed (18841 assertions in 89 test cases) |
| `test_run_history_cross_project` | 0 | All tests passed (94 assertions in 8 test cases) |
| `test_run_history_dialog` | 0 | All tests passed (68 assertions in 4 test cases) |
| `test_run_record` | 0 | All tests passed (147 assertions in 9 test cases) |
| `test_run_record_export` | 0 | All tests passed (157 assertions in 13 test cases) |
| `test_run_record_store` | 0 | All tests passed (10131 assertions in 11 test cases) |
| `test_run_rerun` | 0 | All tests passed (33 assertions in 4 test cases) |
| `test_runtime_w2_r2` | 0 | All tests passed (49 assertions in 8 test cases) |
| `test_split_leakage` | 0 | All tests passed (706 assertions in 25 test cases) |
| `test_split_reproducibility` | 0 | All tests passed (491 assertions in 8 test cases) |
| `test_stac_cog_batch` | 0 | All tests passed (52 assertions in 9 test cases) |
| `test_study_e2e` | 0 | All tests passed (173 assertions in 2 test cases) |
| `test_swarm_fix_data` | 0 | All tests passed (131 assertions in 11 test cases) |
| `test_swarm_fix_experiment` | 0 | All tests passed (67 assertions in 7 test cases) |
| `test_theme_selector_parity` | 0 | All tests passed (129 assertions in 4 test cases) |
| `test_training_data_extraction` | 0 | All tests passed (924 assertions in 12 test cases) |
| `test_w2_r6` | 0 | All tests passed (147 assertions in 19 test cases) |
| `test_workspace_services` | 0 | All tests passed (462 assertions in 27 test cases) |

</details>

**`_w2_` 门禁（门禁 3，GOAL 原文命令，不加排除项）**：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -j1 -R '_w2_'` → `100% tests passed out of 69`；`Total Test time (real) =  33.12 sec`；`W2_LITERAL_EXIT=0`。

说明：此前一次同命令得到 75%（69/92），差额 23 条是 `test_core_swarm_w2_01..15` / `test_gui_swarm_w2_16..23` 的 `<target>_NOT_BUILT` 占位——其他 wave-2 track 的 lane 在本 build 目录从未构建（且被 D-37 清理），`catch_discover_tests` 对缺失的可执行文件登记占位。按目标名补建这 23 个 lane（22 步链接，`BUILD_EXIT=0`）后占位消失，原文命令即为 100%；全部 69 条均为本 track 的 `_w2_` 用例（每条 fixed 至少一条点名回归用例，见各轮处置表）。

#### local-gate（门禁 7）

命令：`bash scripts/local-gate.sh --fast`（原样执行；未改 `scripts/local-gate.sh`）。首轮与终版两轮：

- **首轮**（`/tmp/w2-scripts/local-gate-fast.log`，exit=1）：`ctest` 步 6 条红（`test_run_record_store` ×2、`test_cli_history_dispatch` ×3、`cli_history`），全部同一报错 `libsicnu_agent.so: file too short`。归因：`.ninja_log` 显示 gate 的 ctest 窗口（01:01:08–01:01:30）内，本代理前台执行的红→绿对照实验在 01:01:24–01:01:33 重链了 `libsicnu_agent.so`（`leakage_audit.cpp` 换回/还原各一次），测试进程加载到的是正在被重写的 .so。属自身并行重建造成的竞争，不是回归；安静树上复跑即绿。
- **终版 `--fast`**：GATE_EXIT=1；failed steps: translations；ctest：100% tests passed out of 60；Total Test time (real) =  44.48 sec
- **终版 `--fast --skip translations`**：GATE_EXIT=0；100% tests passed out of 60；Total Test time (real) =  43.84 sec

| step | `--fast` | `--fast --skip translations` |
|---|---|---|
| configure | PASS | PASS |
| build | PASS | PASS |
| ctest | PASS | PASS |
| node | PASS | PASS |
| translations | FAIL | SKIP |
| words | PASS | PASS |
| github | PASS | PASS |

node 步：`ℹ tests 159 ℹ pass 144 ℹ fail 0 ℹ skipped 15`（`model-runtime-lifecycle` 因前置 `SICNU_TEST_PI_NODE_MODULES` 未满足而 skipped——报告，不计失败）。


#### `translations` 步与 i18n 跟进（D-38）

- 14 条 "new untranslated message" 全部是本 track 新增的 `tr()` 字面量：逐条 `git grep -l -F "<前缀>" origin/master -- src` → 0 命中（origin/master = 08653f39d8）。GOAL 门禁 7 括注预设的"主干既有 4 条"在该基线上不存在。
- 受跟踪的 `resources/translations/sicnu_zh_CN.ts` 不在 Write scope（GOAL 第 7 行）→ 本 track 不改；`git status --porcelain -- resources` 为空。
- 等价补丁 `.planning/swarm-p2p3-wave2-202612/TRANSLATIONS-PATCH.md`：以项目同一 lupdate 调用（`-no-obsolete -locations none` + CMake `sicnu_i18n_update` 的 13 个目录）合并进 tracked .ts 的**临时副本**，`Found 24768 source text(s) (14 new and 24754 already existing)`；与 tracked .ts 的差异恰为 14 个新增 `<message>`、0 删除；附建议 zh_CN 译文。清单：

| # | context | source（截断） | 源位置 |
|---|---|---|---|
| 1 | QObject | Skipping argument that resolved to an empty value | `src/processing/providers/generic_cli/generic_cli_algorithm.cpp:275` |
| 2 | QObject | MIN must be a finite value strictly less than MAX (got MIN=%1, MAX=%2) | `src/processing/providers/otb_tools/algorithms/otb_gray_level_cooccurrence_matrix.cpp:65` |
| 3 | QObject | Cannot write output file: %1 (%2) | `src/processing/providers/qgis_algorithms/algorithms/native/native_raster_statistics.h:110`、`raster/raster_statistics.cpp:106` |
| 4 | QObject | OTB Segmentation timed out after %1 s and was terminated. | `src/analysis/segmentation/rs_otb_segmenter.cpp:224` |
| 5 | QObject | OTB segmentation succeeded but the void relabel pass failed (…) | `src/analysis/segmentation/rs_otb_segmenter.cpp:296` |
| 6 | QObject | SCALE must be a finite value greater than zero (got '%1') | `src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp:57` |
| 7 | QObject | ZFACTOR must be a finite value greater than zero (got '%1') | `src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp:65` |
| 8 | QObject | MAX_DISTANCE must be a finite value of zero or greater (got '%1') | `src/processing/providers/gdal_tools/algorithms/gdal_proximity.cpp:48` |
| 9 | QObject | THRESHOLD must be an integer of zero or greater (got '%1') | `src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp:37` |
| 10 | QgisDesktopWindow | The autosave copy was written WITHOUT the SICNU data catalog — … | `src/app/main_window.cpp:599` |
| 11 | QgisDesktopWindow | Failed to clear the autosave copy for %1 — it will be offered again at the next start | `src/app/main_window.cpp:616` |
| 12 | RoiStatisticsWidget | ROI cannot be mapped into raster pixels. | `src/app/widgets/roi_statistics_widget.cpp:330` |
| 13 | RsObiaMainWindow | Uncertainty sidecar ignored (%1) | `src/app/obia/rs_obia_main_window.cpp:1187` |
| 14 | sicnu::app::session::RecoveryDialog | Cannot discard the autosave copy: / %1 / It will be offered again at the next start. | `src/app/session/recovery_dialog.cpp:251` |

#### 门禁 7 的字面检查与存在性断言（`docs/agents/goal-template.md:246-256`）

- `git diff --name-only origin/master -- .github` → 无输出。
- `git diff --name-only origin/master` ∩ `OWNED_BY_OPEN_PR`（`lists/pr3002-files.txt`，100 路径）字面结果 **7 个文件**：`.gitignore`、`src/agent/runtime/agent_tool_host.cpp`、`src/analysis/segmentation/rs_otb_segmenter.cpp`、`src/app/classification/qgsclassificationmainwindow.cpp`、`src/app/main_window.cpp`、`src/app/obia/rs_obia_main_window.cpp`、`src/app/widgets/roi_statistics_widget.cpp`。`gh pr view`：#3002 MERGED 2026-12-29T02:28:39Z、#3015 MERGED 2026-12-28T14:40:33Z；`gh pr list --state open --limit 50` → **0 条**。按"开放 PR"集合复核：交集为 ∅（D-39）。
- 存在性断言 1（`.agents/skills/*/SKILL.md`，对 GOAL.md / goal-template / loop-template / command-vocabulary / .agents/AGENTS.md / CLAUDE.md；保留 `tr -d '\r'`）→ **输出为空**。
- 存在性断言 2（`docs/agents/*.md`、`review/*`、`.planning/<slug>/[A-Z_]+.md` 的反引号路径；`tr -d` 去掉 CR 与反引号）→ **输出为空**。
- 门禁 9：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → **0**。
- 门禁 6：EVIDENCE.md 全文不出现快速套件脚本名（`run_fast_` + `suite.py`，本行拆写以免自命中）；`grep -c` 计数 → 0。
- 门禁 8：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。
- `words` 步说明：`scripts/local-gate.sh:310` 把 `PLANNING_DIR` 硬编码为 `.planning/run-history-cross-project-and-bridge-sync-202612`（另一 track 的目录，本 worktree 不存在），故该步的 PASS 对本 track 是空转。以同一谓词扫描本 track：`grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/swarm-p2p3-wave2-202612/*.md | grep -vc "grep -E"` → **0**（修正了 EN-26-F06 行的一处措辞）；台账节同谓词 → 0。脚本在写范围外，未改。

#### 预算行复核

`uptime`（终版复验链启动时）：`load average: 10.13, 9.79, 9.24`（16 核 → 0.63× 核，未达 1.5× 阈值）；`free -g`：已用 12 / 62 G（19%，未达 70% 阈值）；全程 `-j2`、`ctest -j1`，未触发降档。宿主另有 3 个其他 worktree 的 `ninja -j2` 在跑（共享 16 核），本 track 未超出自身边界。磁盘：D-37 清理后 13–15G 可用（99%）。

**Phase 7 收尾期间的宿主事件（D-40）**：共享分区在写本节之后再次 100% 满（0 字节可用，来自其他 worktree 的构建），一次对 EVIDENCE.md 的写入在块边界被截断（135168 字节，尾部丢失）。处置：只在本 worktree 删除 3323 个不在保留集内的 `tests/CMakeFiles/test_*.dir` 对象目录（1605 MB，可再生；保留集 = 127 条 lane + local-gate 目标 + 23 条 `swarm_w2` lane，`Catch2*` 不动），`git checkout` 从 3da2b88bc5 恢复 EVIDENCE.md（134717 字节，完整），随后所有文档写入改为「临时文件 + rename」原子写。未做任何跨目录删除。

**宿主重启（2026-12-30 约 10:05）**：`/tmp` 随重启清空，本节引用的 `/tmp/w2-scripts/*.log`、`/tmp/local-gate-*-*.log` 原始日志已不存在；上文的数字均为重启前实际观测并已写入本文件。重启后分区仍为 100%，经用户指示清理了过期 worktree（记录在 `~/rs-studio-worktree-archive/removed-20261230/removed.tsv`）。
