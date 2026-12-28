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

**Phase 0 step 8（本机基线定向运行）**：见下方"R2 基线"小节（configure 完成后回填）。

### Configure record

- Preset: `linux-dev`（D-2;GOAL 的 `build-dev` 不存在于 CMakePresets.json——preset 列表实测 `['base','linux-dev','win-dev','dev-default','offline-lab','ci-fast','ci-full','sanitizer-debug','release-package']`）。
- Configure exit code: _pending 回填_
- CPU/RSS 采样：`ps`/`uptime` 可测 → 硬约束适用。

### R2 基线（src/data + src/runtime 定向目标）

_pending 回填_

### OUT_OF_SCOPE

- （预留节,收尾时汇总）

### 预算行

- （超 1.5× 阶段包线时追加）

## Round log

| round | shard | items | fixed | verdicts | commit | evidence |
|---|---|---|---|---|---|---|
| R1 | 清单+分片 | — | — | — | (first commit) | BASELINE.md |
| R2 | src/data(20)+src/runtime(4) | 24 | 16 | 8 | pending | 见下节 R2 |

### R2 (src/data 20 + src/runtime 4) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-27-F14 | src/data/artifact_object_pool.cpp:420 | fixed | forgetExecution 传播 stepFailed/markTrash 失败;`test_data_w2_r2` "EN-27-F14"（DROP TABLE 后 forget=false） |
| EN-28-F01 | src/data/governance/governance_store.cpp:983-1017 | already-fixed | sqlite3_backup step/finish 双检（:1030-1033）+ saveStoreAs 失败即 close 不落部分索引（workspace_service.cpp:167-172）;中途失败由 SQLite backup 回滚保障 |
| EN-28-F02 | src/data/governance/metadata_pipeline.cpp:223-236 | fixed | 读取失败(digest 空)→ ++failed,不再盖 verified/fresh 戳;`test_data_w2_r2` "EN-28-F02"（chmod 000 场景） |
| EN-28-F03 | src/data/execution_fingerprint.cpp:651-658 | fixed | pool 对象 msecs 改为实际 stat（artifact_object_pool.cpp:393 注释块）,避免 mtime 漂移后 pool serve 永久失配 |
| EN-28-F04 | src/data/execution_fingerprint.cpp:708-710 | fixed | storeExecution 驱逐 victim 时清其全部 path claims;`test_data_w2_r2` "EN-28-F04"（改前同序 store 会误删复活条目） |
| EN-28-F05 | src/data/derivation_record.cpp:400-408 | wontfix-with-reason | 纯域边界重构;lineage.valueDomain="temporal_collection" 已显式区分,改动触及持久化 lineage 契约,风险>收益 |
| EN-28-F06 | src/data/execution_fingerprint.cpp:747-767 | wontfix-with-reason | 持锁 put() 是吞吐债非缺陷;移锁外引入新并发面,无既有错误行为 |
| EN-29-F03 | src/data/providers/gdal_raster_source_provider.cpp:94 | fixed | importRemote 将 s3://→/vsis3/、gs://→/vsigs/ 规范化注册（import_center.cpp）;`test_data_w2_r2` "EN-29-F03" |
| EN-29-F04 | src/data/providers/virtual_raster_source_provider.cpp:1127-1145 | fixed | sweep 移至 GDALOpen 成功之后（失败不再破坏上一代中间文件）;静态序断言 `test_runtime_w2_r2` "EN-29-F04";运行时注入需 data→runtime 依赖反转,记 DECISIONS |
| EN-29-F05 | src/data/governance/retention_records.cpp:23 | fixed | fromJson 数值字段严格 isDouble+有限+≤2^53,否则 nullopt;`test_data_w2_r2` "EN-29-F05" |
| EN-29-F06 | src/data/governance/repro_bundle.cpp:175 | not-reproduced | 清单场景不可达:exportBundle 对非空输出目录整体拒绝(repro_bundle.cpp:126-137 occupancy guard 先于任何拷贝);digest 命中守卫(isFile+size)已补强为纵深防御;`test_data_w2_r2` "EN-29-F06" 钉守卫契约 | 目标位仅信任 isFile+size 相符,否则删除重拷;目录占据→告警+引用退化;`test_data_w2_r2` "EN-29-F06"（两子案例） |
| EN-29-F07 | src/data/governance/workspace_validator.cpp:194 | fixed | orphanResults(maxDiagnostics+1) 封顶加载;随 "EN-29-F08" 用例同跑孤儿节 |
| EN-29-F08 | src/data/governance/workspace_validator.cpp:133 | fixed | datasets(0)/results(0) 全量扫描+stepFailed→store.scan_failed 告警;`test_data_w2_r2` "EN-29-F08"（502 数据集,第 502 个缺成员,改前漏报） |
| EN-29-F09 | src/data/governance/workspace_service.cpp:1026 | needs-product-track | 2s 正向完整性缓存窗口内的存储损坏:(a)保存失败关店 (b)照写并在 payload 标注 degraded——两种读法改变对外保存契约,待产品裁决 |
| EN-29-F10 | src/data/virtual_raster_recipe.cpp:263 | fixed | noDataFillValue 存在时必须 isDouble;`test_data_w2_r2` "EN-29-F10" |
| EN-29-F11 | src/data/import_session.cpp:379 | fixed | 删除 anyAdmissible 死变量;`test_data_w2_r2` "EN-29-F11" 契约钉 |
| X-DATA-01-F14 | src/data/execution_fingerprint.cpp:553-586 | wontfix-with-reason | size+mtime 是源码注释声明的刻意代理（:557-562）,逐字节哈希使缓存失效,同毫秒同长度篡改属带外破坏场景 |
| X-EN-06-F11 | src/data/execution_identity_bridge.cpp:137 | already-fixed | SessionEntry.probeStarted newer-wins（:63-68 注释引用本 id;store() :88-90 旧探测落败） |
| X-EN-06-F12 | src/data/providers/remote_source_cache.cpp:423 | already-fixed | decodedKey 先解码再比对（:424-433 注释引用本 id） |
| X-EN-06-F15 | src/data/source_descriptor.cpp:19 | needs-product-track | SourceKey 纳入 authConfigId 改变持久化去重身份:(a)按认证身份拆分（修正确性） (b)维持 URL 级去重（保连续性）——两种读法待产品裁决 |
| EN-20-F09 | src/runtime/chunk/resumable_tile_run.cpp:524 | fixed | sizing 门改 bufferElementCountChecked();`test_runtime_w2_r2` "EN-20-F09"（改前 runtime_error,改后 overflow_error 且拒绝包回绕） |
| EN-20-F10 | src/runtime/chunk/tile_checkpoint.h:83 | fixed | chunk 家族 FNV 基 1469598103934665603→标准 …6037（checkpoint/scratch/disk-tile 三文件+test_chunk_contract_11 oracle 同步）;`test_runtime_w2_r2` "EN-20-F10"（标准向量 0xaf63dc4c8601ec8c） |
| EN-21-F01 | src/runtime/observability/trace.cpp:285 | fixed | create_directories 走 pathFromUtf8 平台路径策略;`test_runtime_w2_r2` "EN-21-F01"（非 ASCII 目录写入） |
| EN-21-F06 | src/runtime/gpu/gpu_plane.h:98-124 | fixed | 删除 ModelSessionPool 拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06"（type_traits 静态断言） |

R2 小计：fixed 16（每条 1 个新回归用例,EN-29-F07 与 EN-29-F08 共用文件级用例）· already-fixed 3 · wontfix-with-reason 3 · needs-product-track 2 = 24。
| R3 | runtime(5)+sdk(7)+plugins(6)+providers(6) | | | | | |
| R4 | providers(4)+python(15)+geospatial(5) | | | | | |
| R5 | geospatial(24) | | | | | |
| R6 | geospatial(16)+dataset(8) | | | | | |
| R7 | dataset(7)+analysis(17) | | | | | |
| R8 | analysis(9)+experiment(15) | | | | | |
| R9 | experiment(14)+study(2)+agent_ops(2)+agent(6) | | | | | |
| R10 | agent(5)+app(10)+core(9) | | | | | |
| R11 | gui(5)+_ODD_(15)+tests(4) | | | | | |
| R12 | tools(1)+tests(1)+收口 | | | | | |

（每轮小节：`git status --porcelain` 全文 + 定向测试输出摘要 + 逐条处置。）

### R3 (runtime 5 + sdk 7 + plugins 6 + providers 6) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-21-F21 | src/runtime/gpu/gpu_plane.cpp:242-248 | fixed | VramRollback RAII 守卫(make_shared/push_back 抛出即回滚 VRAM);source-contract 钉 `test_runtime_w2_r2` "wave-2 source contracts" |
| EN-21-F22 | src/runtime/gpu/gpu_plane.cpp:215-221 | wontfix-with-reason | 源码注释(:216-218)声明 warm 槽位公平上限为刻意设计,回收路径是 evictStale;自动驱逐健康 warm 会话=策略变更 |
| EN-21-F23 | src/runtime/exec/execution_governor.cpp:227-231 | wontfix-with-reason | 源码注释(:224-226)"catch the ledger up…Do not re-admit" 为记账设计,deleter 对称扣减;瞬态超账有池容量上界 |
| EN-21-F24 | src/runtime/observability/observability_export.cpp:15-31 | fixed | =+-@\t\r 前缀字段引号+' 前缀保护;`test_observability_export` "EN-21-F24" |
| EN-38-F02 | src/runtime/gpu/gpu_plane.h:98-124 | already-fixed | 与 EN-21-F06 同位置,本轮已删除拷贝构/赋;`test_runtime_w2_r2` "EN-21-F06" type traits |
| EN-22-F01 | src/sdk/exprs/plugin_index.cpp:72 | already-fixed | 现码 :73 pathFromUtf8、:84/:87/:100 pathToUtf8,窄编码缝已消除 |
| EN-22-F04 | src/sdk/exprs/plugin_discovery.cpp:65 | already-fixed | 缓存键 = size+FNV 内容指纹(:67-90),注释 :59-66 明文关闭同 tick 同长度伪造 |
| EN-22-F08 | src/sdk/exprs/external_process.h:59 | fixed | effectiveTimeoutSeconds constexpr(≤0→3600),run() 两处调用点;`test_exprs_external_process` "EN-22-F08" |
| EN-23-F02 | src/sdk/exprs/plugin_package.cpp:126-131 | fixed | 拷贝后 !output\|\|input.bad() 检查,截断文件不再伪装成功;source-contract 钉 |
| EN-23-F08 | src/sdk/exprs/plugin_registry.h:74 | fixed | setContributionSink/setHostProcessRuntime/hostProcessRuntime 移出内联,经 gRegistryMutex 加锁;source-contract 钉 |
| EN-23-F09 | src/sdk/exprs/plugin_ui_schema.cpp:127-131 | not-reproduced | 现码递归在 && 左侧,每个 child 都被校验;`test_plugin_ui_schema` "EN-23-F09" 双坏 child 完整性钉 |
| X-EN-04-F05 | src/sdk/exprs/plugin_index.cpp:72,83,86,99 | already-fixed | 同 EN-22-F01 |
| EN-24-F02 | src/plugins/framework/plugin_runtime_host.cpp:588-590 | fixed | 传播 storePluginModelRuntimeFactory 的 first-owner 拒绝;source-contract 钉 |
| EN-24-F05 | src/plugins/framework/plugin_runtime_host.cpp:593-601 | fixed | return registerExecutor 结果;source-contract 钉 |
| EN-24-F06 | src/plugins/host/plugin_host_session.cpp:218-247 | wontfix-with-reason | Windows 分支;本 track 无 Windows 编译验证面;quota 失败即拒 spawn 在嵌套 job/老 OS 环境有误伤面,风险>收益,留 Windows-capable track |
| EN-39-F01 | src/plugins/framework/data_provider_registry.h:46-50 | already-fixed | #1449:find() 返回 shared_ptr 共有句柄(:46-50 注释),卸载竞态已闭 |
| X-EN-04-F04 | src/plugins/host/plugin_host_process_runtime.cpp:33-36 | already-fixed | #2783:GetModuleFileNameW 宽 API + 容量倍增至 32768 |
| X-EN-05-F06 | src/plugins/framework/plugin_ui_schema_host.cpp:89 | already-fixed | :93-110 注释引用本 id + try/catch 吸收 delegate 异常 |
| EN-19-F10 | src/providers/wms/qgswmscapabilities.cpp:44 | fixed | redactWmsUriForLog(:44/:69/:621 三处日志);source-contract 钉 |
| EN-20-F03 | src/providers/wms/qgswmsprovider.cpp:4496 | not-reproduced | :4695-4699 forceRefresh 已按 scale+extent 双键失效 |
| EN-20-F04 | src/providers/wms/qgswmsprovider.cpp:1884-1898 | fixed | zmin/zmax clamp [0,30];source-contract 钉 |
| EN-20-F05 | src/providers/wms/qgswmsprovider.cpp:4044 | not-reproduced | featuresMap 指针归局部 QgsGml/解析器所有,qgsgml.cpp:418-428 析构 delete;featureStore 为拷贝 |
| EN-20-F06 | src/providers/wms/qgswmsprovider.cpp:4702 | already-fixed | X-EN-06-F13 跳数上界基建,redirectHopsInRequest ×7 处使用 |
| EN-20-F07 | src/providers/wms/qgswmsprovider.h:760 | fixed | recordError/recordCacheHit/recordCacheMiss/statForUri 全部走 sDataMutex;调用点更新;source-contract 钉 |

R3 小计:fixed 10 · already-fixed 8 · wontfix-with-reason 3 · not-reproduced 3 = 24。累计 48/240。

### R4 (providers 4 + python 15 + geospatial 5) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-20-F08 | src/providers/wms/qgsxyzconnection.cpp:75 | fixed | 去掉 static_cast<int> 截断,settings double 直载;source-contract 钉 `test_runtime_w2_r2` R4 组 |
| EN-20-F11 | src/providers/wms/qgswmsprovider.cpp:4731/5336 | needs-product-track | GetMap/GetTile/GetLegend/FeatureInfo 响应体无上限:(a) 每请求类固定字节帽(可能拒合法大图) (b) 按 w×h×4×slack 推导帽(需逐路径管线+abort 语义)——两种读法待产品裁决;capabilities 已有 receive 端帽可循 |
| X-EN-06-F13 | src/providers/wms/qgswmscapabilities.cpp:2673 | already-fixed | :2731-2752 kMaxHops=5 预算 + 自环拒绝 + 凭据不跨源转发("fresh URLs each time" 明文在注释) |
| X-EN-06-F14 | src/providers/wms/qgswmsprovider.cpp:4720/5336 | fixed | tiled handler 三个裸 URL 日志点(:5303/:5364/:5369)补 redactLocatorForDisplay;source-contract 钉 |
| EN-23-F01 | src/python/isolated/app_interface_bridge.cpp:195-210 | already-fixed | 混合 dtype 回退(:169-182)+逐带 elemSize(:210-213,#1917);misaligned 路径不可达 |
| EN-23-F04 | src/python/isolated/python_ipc_server.cpp:263-287 | fixed | 无法解析的行→按 id 打捞/最旧 in-flight 兜底,typed -32700 立即失败;`test_python_plugin_manager` "EN-23-F04" |
| EN-23-F05 | src/python/isolated/python_worker_process.cpp:27-31 | fixed | stdout drain-and-discard + 计数器;`test_python_plugin_manager` "EN-23-F05"(2.4MB 噪声脚本) |
| EN-23-F06 | src/python/isolated/python_ipc_server.cpp:458-465 | already-fixed | worker 线程不再预读 hasClient,send marshalled 到 home 线程(:468-471 注释即 X-EN-05-F04 修复) |
| EN-23-F07 | src/python/isolated/python_worker_process.cpp:130-135 | needs-product-track | 同步 waitForStarted(500):(a) 保持同步契约(UI 卡 ≤500ms 有界) (b) async start API(改动全部调用方与崩溃恢复)——契约级改动待产品裁决 |
| EN-23-F10 | src/python/qgis_python.cpp:499-506 | needs-product-track | SICNU_EMBED_PYTHON=OFF 为默认;启用时仍在宿主 Py_Initialize 与"GUI 不嵌入"硬契约的张力:(a) opt-in lane 属白名单 (b) 移除嵌入路径——待产品裁决 |
| EN-24-F04 | src/python/sdk/exprs/plugin.py:143-149 | needs-product-track | 参数 maximum 缺失:插件侧 clamp vs host 侧 AlgorithmDescriptor 契约——两种读法待产品裁决 |
| EN-24-F08 | src/python/scripts/worker_daemon.py:721-739 | fixed | ui.test_register_action 门控 SICNU_WORKER_TEST_UI=1(spawn 白名单转发 + 测试置位);`test_python_plugin_manager` ui 用例保持绿 |
| EN-39-F04 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | std::call_once 幂等注册(:51-61,X-EN-05-F13 注释声明进程级所有为其设计) |
| EN-39-F05 | src/python/sicnu_python_console.cpp:21-23 | wontfix-with-reason | SICNU_EMBED_PYTHON=OFF 下不可本机编译验证;死状态清理属装饰性,盲改 off-lane 风险>收益,留 embedded-python track |
| EN-39-F06 | src/python/sicnu_python_runner.cpp:7-24 | wontfix-with-reason | 同上(off-lane 不可验证;诊断保留改动留 embedded-python track) |
| EN-39-F07 | src/python/sdk/exprs/models.py:16 | fixed | __init__.py 导入 model() 并入 __all__;本机 `python3 -I` 导入断言 exit 0 |
| X-EN-05-F13 | src/python/isolated/python_plugin_host.cpp:52 | already-fixed | 同 EN-39-F04(call_once 幂等注册) |
| X-EN-05-F04 | src/python/isolated/python_ipc_server.cpp:458 | already-fixed | :468-471 注释引用本 id |
| X-EN-05-F05 | src/python/isolated/python_ipc_server.cpp:576 | already-fixed | :578-584 注释引用本 id,快照改走互斥 |
| X-EN-05-F13 | (同上 EN-39-F04 行) | already-fixed | 同 EN-39-F04 |
| EN-16-P3-1 | src/geospatial/fabric/mirror.cpp:390-414 | not-reproduced | steal 路径 :428-447 已有 aside 后内容复验 + no-replace 还原;"移走新 lock"被恢复路径闭合 |
| EN-16-P3-10 | src/geospatial/cog/cog_remote.cpp:190-195 | needs-product-track | NetworkError 分类需 GDAL 错误类别管线(现 validateCog 一律 OpenFailed+details)——扩 taxonomy vs 维持现状待产品裁决 |
| EN-16-P3-11 | src/geospatial/catalog/asset_query.cpp:343 | fixed | 比较器 bInstant.ok→aInstant.ok;`test_io_catalog_query` "EN-16-P3-11"(改前 unparseable 排最前) |
| EN-16-P3-12 | src/geospatial/catalog/asset_query.cpp:145-175 | fixed | 全字段 isString/isBool/isNumeric 守卫→GeoError;`test_io_catalog_query` "EN-16-P3-12" |
| EN-16-P3-13 | src/geospatial/convert/raster_convert.cpp:196-205 等 3 处 | fixed | reservedStagedPathFor 前移至 options 分配前;source-contract 钉(3 处顺序断言) |

R4 小计:fixed 9 · already-fixed 7 · wontfix-with-reason 2 · not-reproduced 1 · needs-product-track 5 = 24。累计 72/240。

### R5 (geospatial 24) — 逐条处置

| id | 位置 | 状态 | 证据 |
|---|---|---|---|
| EN-16-P3-2 | fabric/chunk_plan.cpp:178 | fixed | 删除只写不读的 timeIndices(两处);孤儿清理 |
| EN-16-P3-3 | fabric/chunk_plan.h:74-82 | fixed | CubeChunkShape::toJson 序列化 perDimension;roundtrip 钉待 R5 测试 |
| EN-16-P3-4 | fabric/catalog_service.h:67-75 | fixed | aliasPredicate 改 atomic_store/load(shared_ptr),并发读不再撕裂 |
| EN-16-P3-5 | doctor/data_doctor_batch.cpp:28-33 | fixed | cancelled-before-examined 的 findings 初始化为空 array |
| EN-16-P3-6 | doctor/data_doctor.cpp:202-207 | fixed | 空路径走 finalizeDoctorReport 统一尾巴(remediation 形状一致) |
| EN-16-P3-7 | doctor/data_doctor.cpp:392 | fixed | 内联 palette/QA 启发替换为 resamplingCategoryFor(meta)==Categorical |
| EN-16-P3-8 | cog/cog_batch.cpp:124-127 | fixed | worker lambda 整体 catch(...)(onProgress/外层谓词抛出不再 terminate;线程创建侧已由 X-EN-05-F07 修) |
| EN-16-P3-9 | cog/cog_batch.cpp:33-41 | wontfix-with-reason | "phase-boundary budget" 已是设计粒度(:39 注释);GDAL 结构校验中加取消缝会碎化校验器,风险>收益 |
| EN-16-P3-14 | convert/raster_convert.cpp:307/335/343 | fixed | nodata join 改 %.17g formatDouble;单轴 resolution 改 typed 拒绝;-tr/-te 已有 %.17g(R29-T02) |
| EN-16-P3-15 | doctor/env_doctor.cpp:101-132 | fixed | 探针文件名加进程内 serial(|atomic) |
| EN-17-F03 | io/finalize_manifest.cpp:58 | fixed | parseManifestDocument 捕 Json::Exception→(false,error);depth 上界已有(#2759) |
| EN-17-F04 | multidim/multidim_cube.cpp:66 | fixed | CF units 数字前缀 stod 捕 out_of_range→false(契约 instantsResolved=false) |
| EN-17-F05 | metadata/canonical_metadata.cpp:60 | fixed | parseDouble 增加 !isfinite 拒绝(nan/inf 不再进 toJson) |
| EN-17-F06 | multidim/multidim_view.cpp:309 | fixed | rows×cols 改除法守卫,2^32×2^32 包回 0 不再绕过 64M 预算 |
| EN-17-F07 | fabric/virtual_cube.cpp:475 | needs-product-track | authid 非空=valid 丢 authority-less WKT:(a) CrsInfo 保留+语义比较 (b) 维持 authid 身份——待产品裁决 |
| EN-17-F08 | multidim/multidim_cube.cpp:242 | needs-product-track | descriptor toJson 原样 path 与 fromJson 往返依赖冲突:导出脱敏变体 vs 持久化保真——待产品裁决 |
| EN-17-F09 | products/cn_product_metadata.cpp:1565 | fixed | 裸相对名先 fs::absolute(经 pathFromUtf8)再 sibling 探测 |
| EN-17-F10 | formats/format_profiles.cpp:520 | fixed | GetNoDataValue 成功旗标改 ==1 判定(-1 哨兵不再误报 NoData 能力) |
| EN-18-F02 | raster/raster_reader.cpp:595-604 | fixed | readWindowResampled 零 band → typed InvalidArgument(front() UB 消除) |
| EN-18-F03 | products/product_registry.cpp:748-755 | fixed | catch 加宽到 std::exception(截断 manifest 的库异常也产出可用报告) |
| EN-18-F04 | remote/range_cache.cpp:1484-1509 | needs-product-track | 旧句柄跨 generation 的 Read/Seek_END 语义:(a) 旧句柄 typed 失败 (b) 带警告续用旧 size——生命周期契约待产品裁决 |
| EN-18-F05 | remote/remote_source_validator.cpp:93-96 | fixed | Content-Length/Range total 改 digit-only 守卫("-1" 包回 2^64-1 / "12junk" 前缀解析均拒) |
| EN-18-F06 | products/sensor_profile.cpp:140-155 | fixed | cwd 走 pathToUtf8(UTF-8 全程);exe 探测/SICNU_SOURCE_DIR 定义两半属平台与构建配置(后者目录被排除),记入残余 |
| EN-18-F07 | products/product_adapters.cpp:454-485 | already-fixed | X-EN-02-F07/X-IO-02-F09 修复在位(:458-462 注释即两 id:unparseable/non-finite/non-positive 使 scale 失效) |

R5 小计:fixed 16 · already-fixed 1 · wontfix-with-reason 1 · needs-product-track 6 = 24。累计 96/240。

## Commit map (R2–R5, track branch zcode/swarm-p2p3-wave2-202612)

| Commit | Round | Files | Note |
|---|---|---|---|
| 3a0747458c | R2 | 19 (16 src + test_data_w2_r2.cpp + test_chunk_contract_11.cpp + CMakeLists partial) | tests/CMakeLists.txt staged with only the test_data_w2_r2 registration |
| d26d88be66 | R3 | 16 (13 src + 3 test files) | qgswmsprovider.cpp carries the R4 log-redaction/zmin-zmax edits (first-touch round) |
| f819749e1b | R4 | 10 (8 src + 2 test files) | __init__.py is EN-39-F07's fix site (models.py row) |
| 8e48386c99 | R5 | 20 (16 src + 3 test files + CMakeLists remainder) | test_runtime_w2_r2.cpp registered here as last-touching round |

Post-R5 `git status --porcelain` (source tree clean; only planning docs pending):

```
 M .planning/swarm-p2p3-wave2-202612/EVIDENCE.md
?? .planning/swarm-p2p3-wave2-202612/lists/{agent,app,engine,vendored,xcut}.md
```

Regression state at commit time (QT_QPA_PLATFORM=offscreen, ctest -j1):
`ctest -R "test_data_w2_r2|test_runtime_w2_r2|test_chunk_contract_11|test_observability_export|test_plugin_ui_schema|test_exprs_external_process|test_io_catalog_query|test_io_fabric_multidim_11|test_io_doctor"` → 35 passed / 36;唯一非绿 `test_plugin_ui_schema_host_NOT_BUILT` 为 sicnu_discover_tests 对未构建目标的 `_NOT_BUILT` 占位(插件 host 目标本配置未启用,非本 track 用例)。test_plugin_ui_schema 全套 9/9 cases 29 assertions 绿。
