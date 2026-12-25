# BASELINE — security-network-and-credentials-202612

Captured: 2026-12-24 · worktree `../exp-rs-security-network-and-credentials-202612` · branch `zcode/security-network-and-credentials-202612`

## 1. Baseline commit

- `origin/master` = `8de0c23f442541b1599363d40c254c8ed5978e65`（`8de0c23f44` "fix(ui): remove the dead #rsRibbonQat qss blocks re-added by outputs phase 4 (#2745)"）
- `git log --oneline 8de0c23f4..origin/master` → **empty**（fetch 后无新提交；GOAL 记录的 baseline 仍为最新 master）
- `git worktree add` exit 0（runbook 第 1 步完成）

## 2. gh auth（Phase 0 第 2 步）

- `gh auth status` → Logged in to github.com account WindWang2（Linux 宿主直接检查，无 APPDATA 问题）；GraphQL 偶发 `TLS handshake timeout` / `unexpected EOF`，按 GOAL 规则同命令重试 ≤ 3 次后全部成功。未读取任何 CI 运行/检查/队列状态。

## 3. Open PRs（Phase 0 第 3 步）

`gh pr list --state open --limit 50` → 2 个：

| PR | title | head → base | files |
| --- | --- | --- | --- |
| #2863 | fix: OCR 深审 P0 全部 14 项 + P1 首批 17 项 | `zcode/p0-batch-202612` → `master` | 56 |
| #2864 | fix: P1 批次 2 — 数据丢失事务化 + SSRF/凭据脱敏（#2850/#2842/#2840/#2841/#2836） | `zcode/p1-batch2-202612` → `zcode/p0-batch-202612`（栈式，基于 #2863） | 15 |

**未发现任何开放 PR 覆盖本 track Mission ≥ 50%**：#2864 明确暂缓 #2845–#2848（响应字节上限/流式化）与 #2843；本 track 的 11 条实施 issue 无一被开放 PR 认领或关闭（逐条 `gh issue view` 复核，全部 OPEN，见 §4）。

### OWNED_BY_OPEN_PR 表（本 track Write scope 与开放 PR 的交集）

| File | Owner PR | 本 track 规则 |
| --- | --- | --- |
| `src/providers/wms/qgswmscapabilities.cpp` | #2863（#2753/#2754/#2755 hunks） | 可改：仅 #2779（capabilities 字节上限）与 #2844（tile/legend redirect 认证）；capabilities redirect 站点**照抄 #2863 的 hunk**（#2753 与 #2844 同址同根因），冲突则 `deferred-owned-by-2863` |
| `src/app/display/network_probe.cpp` | #2864（#2842 SSRF gate） | **deferred-owned-by-2864**；#2846 的上限改在 parser 内实现（parse 侧收口，不改 probe 调用点） |
| `src/geospatial/remote/offline_gate.{h,cpp}` | #2864（新增 `isPrivateHostNonResolving`） | **read-only**；本 track 复用 master 已有的 `isPrivateHost()` |
| `src/geospatial/cog/cog_batch.cpp`、`src/geospatial/cog/cog_remote.cpp` | #2864（#2850 display() 脱敏） | **read-only**；不涉及本 track 修复 |
| `src/data/governance/repro_bundle.cpp` | #2864（#2836 staging/publish hunks） | 可改：仅 `inputs.json` 的 `locator` 脱敏行（#2849），与 #2864 的 staging hunks 不同区域 |
| `src/geospatial/fabric/mirror.cpp` | #2863 | **deferred-owned-by-2863**；master 上其 index key 已是 credential-stripped 形态（`fabricMirrorIndexKey` → `remoteIdentityUrlBasis`），无待修写入点 |
| `src/geospatial/fabric/catalog_service.cpp`、`src/geospatial/stac/stac_mapper.cpp` | #2863 | **read-only**；不涉及本 track 修复 |
| `src/geospatial/catalog/asset_query.cpp` | #2863 | 本 track 无需修改（catalog/** 为纯查询层，无 canonical source 持久化写点） |

### 开放 PR 已引入、本 track 必须复用的实现（Phase 0 第 3 步盘点）

1. **私网判定**：master 已有 `src/geospatial/remote/offline_gate.{h,cpp}` `isPrivateHost(hostOrUrl)`（literal loopback/RFC1918/link-local/cloud-metadata + well-known names；解析型）。#2864 在其上加 `isPrivateHostNonResolving()`（非解析变体，GUI 线程用）。本 track 复用 master 的 `isPrivateHost()`；safeRemoteRasterPath 内部已带"DNS-free 私网拒绝"。
2. **脱敏**：master 已有 `src/geospatial/util/resource_uri.{h,cpp}`：`ResourceUri::parse().display()`（结构化分支：RemoteHttp scheme+host+path 可读、userinfo→`user:***`/`***`、credential query value→`***`；VsiRemote 内嵌 URL 递归脱敏；其余种类走 `redactEmbeddedCredentials` 统一通道）。#2864 在 cog 报告用它。本 track 的 `sicnu::url::redact()` = 该实现的薄委托别名，不另起一套。
3. **同源重定向判定**：#2863 diff 在 `capabilitiesReplyFinished` 内联了 `effectivePort` lambda + `sameOrigin` 判定（scheme+host+effective port 全等）。本 track 在 tile/legend/identify 站点采用同一 idiom；capabilities 站点照抄 #2863 hunk。
4. **字节上限**：#2864 未引入通用字节上限实现（明确暂缓 #2845–#2848）→ 本 track 按上限默认值自建：capabilities/probe ≤ 8 MiB，`CPLHTTPFetchEx` 写回调（接收阶段）+ `QNetworkReply::setReadBufferSize` + `downloadProgress` 超限 abort。

## 4. 本 track 的 12 条 issue（11 实施 + 1 转移）

| Issue | 状态(Phase 0) | 一句话 | 位置(master 实测) | WP |
| --- | --- | --- | --- | --- |
| #2790 | OPEN，无人认领 | 嵌套 container 的 `/vsicurl/` 绕过 safe-open 私网门 | `src/data/providers/gdal_raster_source_provider.cpp:444-455`（httpLike 前缀判定） | A |
| #2791 | OPEN，无人认领 | `/vsicurl_streaming/` 原样交给只剥 `/vsicurl/` 的 `safeRemoteRasterPath()` | 同上 :446+；`src/geospatial/remote/safe_remote_open.cpp:67-68` | A |
| #2760 | OPEN，无人认领 | ops 会话通道信任 wire domain + 冻结 research 默认策略 | `src/agent_ops/operations_coordinator.cpp:83,89`、`operations_coordinator.h:96-98`、`ops_driver.cpp:322-324,372`、`session_surface.cpp:145,203`、recovery ctx :730,739 | A |
| #2778 | OPEN，无人认领 | CPL HTTP 响应完整接收+复制后才执行字节预算 | `src/geospatial/remote/http_fetch.cpp:223`(CPLHTTPFetch)、`:272-274`(assign)、`:283-289`(resize) | B |
| #2779 | OPEN，无人认领 | WMS GetCapabilities 成功/错误响应无字节上限 | `src/providers/wms/qgswmscapabilities.cpp:2760,2774`（readAll） | B |
| #2780 | OPEN，无人认领 | WMS-T 单值 time 无条件 `split('/')` 后 `.at(1)` 越界 | `src/providers/wms/qgswmsprovider.cpp:1364-1365,1452-1453` | B |
| #2781 | OPEN，无人认领 | WMTS 空 TileMatrixSet：`sample()` 空 `mNativeResolutions.at(0)`、`identify()` 未初始化 `prev` | `src/providers/wms/qgswmsprovider.cpp:646-653`(构造),`:3338`(sample),`:3567-3587`(identify) | B |
| #2846 | OPEN，无人认领（network_probe.cpp 部分归 #2864） | RemoteMap probe 全量缓冲后直接建 DOM，无字节/XML 复杂度上限 | `src/app/display/network_probe.cpp:199`(blockingGet),`:208`(body=content)；parser `remote_map_capabilities_parser.cpp` | B |
| #2776 | OPEN，无人认领 | `ProbeResult::toJson()` 的 `withoutUrlCredentials` 不覆盖 token-only userinfo 与签名 query | `src/geospatial/probe/probe.cpp:174-191`(helper),`:195-196`(调用) | C |
| #2844 | OPEN，无人认领（capabilities 站点 = #2753 → #2863 hunk） | manual redirect 跨源重复注入认证 | `qgswmscapabilities.cpp:2688`(capabilities→#2863)；`qgswmsprovider.cpp:4133`(identify),`:4958`(gettile),`:5316→startUrl`(legend)，getmap cache `:4702-4718` 无 auth 重注入 | C |
| #2849 | OPEN，无人认领 | presigned URL 原样持久化为 canonical source → SQLite + inputs.json | `src/data/governance/workspace_service.cpp:462-465`(SQLite)，`src/data/governance/repro_bundle.cpp:126`(inputs.json)；mirror.cpp index key 已脱敏 | C |
| #2847 | OPEN，**归 track 04**（read-only） | NativeConversationRuntime 无聚合字节上限 | `src/agent/runtime/native_conversation_runtime.{h,cpp}` 存在 | — |

（12 行处置表以本表为准进入 PR_BODY.md；状态词汇：`fixed` / `deferred-owned-by-<PR#>` / `deferred-track-04` / `not-reproduced`；`open` = 0。）

## 5. 接口盘点（Phase 0 第 5 步）

### 5.1 私网/方案校验入口及调用者

| 入口 | 文件 | 语义 | 本 track 调用者 |
| --- | --- | --- | --- |
| `offline::isPrivateHost()` | `src/geospatial/remote/offline_gate.{h,cpp}` | 解析型私网/元数据判定（accepts bare host / [host]:port / URLs） | gdal provider 门（已有）、safeRemoteRasterPath（已有） |
| `offline::isPrivateHostNonResolving()` | #2864 新增 | 非解析变体 | 本 track 不使用（gdal 门在 worker 线程、非 GUI；沿用解析型） |
| `remote::safeRemoteRasterPath()` | `src/geospatial/remote/safe_remote_open.{h,cpp}` | 剥 `/vsicurl/` → scheme 门(ResourceKind::RemoteHttp) → offline 门 → 私网门 → guarded transport 门 | gdal provider（#2791 修复点：streaming 前缀先剥） |
| `network_probe.cpp` 判定 | `src/app/display/network_probe.cpp`（#2864 加 scheme+私网门） | probe 事前拒绝 | read-only，不动 |
| `blockPrivateNetworks()` / `RemoteRangeCache::installed()` | offline_gate / range cache | policy 是否已挂 guarded path | gdal provider 门（已有分支） |

### 5.2 `httpFetch*` 实现与预算执行时点

- 实现：`src/geospatial/remote/http_fetch.cpp`（1019 行）+ `http_fetch.h`；`CPLHTTPFetch` 于 `:223`；`MAX_FILE_SIZE` option 先行但本构建对 plain-200 不可靠（文件内注释明示）；预算在 `:283-289` 于 `body.assign()`（全量复制）之后 `resize()`。
- 修复：改 `CPLHTTPFetchEx`（`/usr/include/cpl_http.h:89`，GDAL 3.13.4）+ `CPLHTTPFetchWriteFunc` 写回调：累计 ≥ budget 即截到 budget 并返回 0 中止传输 → 峰值内存 ≤ budget + 单 chunk。CPLHTTPSetFetchCallback 进程 hook（`process_network_policy.cpp:229-231`）位于 CPL 层之上（thread-local stack 先、进程回调次），`CPLHTTPFetchEx` 同样走该链，不绕过私网 hook。
- 调用者：`httpFetch` / `httpFetchJson`（io remote validator、probe_remote、cog_remote 等，git grep `httpFetch(` 见 `src/io/**`、`src/geospatial/remote/probe_remote.cpp`）。

### 5.3 QNetworkReply 使用点（`readyRead` / `readAll` / `blockingGet`）

- `readAll`：`src/providers/wms/qgswmscapabilities.cpp:2760,2774`（唯一 WMS capabilities readAll）；仓库内其余 readAll 不涉远程响应上限。
- `blockingGet`：`src/app/display/network_probe.cpp:199`（RemoteMap probe，read-only/deferred）。
- capabilities reply 连接点：`qgswmscapabilities.cpp:2639-2640`（finished + downloadProgress，DirectConnection + 阻塞 QEventLoop）；redirect 重建于 `:2719-2720`。#2779 修复缝：两处 reply 创建后 `setReadBufferSize(8 MiB)`；`capabilitiesReplyProgress` 超限 abort + typed error；finished 成功分支 Content-Length 预检。

### 5.4 ProbeResult 结构与 toJson 调用者

- `ProbeResult`：`src/geospatial/probe/probe.h`（path、displayPath、resourceKind、decidedBy、signature、format、product、isCog、diagnostics、metadata）；`toJson()` `probe.cpp:193-207`。
- 调用者：`io:probe` operator（`src/io/**`，git grep `probeResource|ProbeResult`）、CLI probe 输出、`src/geospatial/remote/probe_remote.cpp`。修复：`json["path"]`/`json["display_path"]` 改走 `sicnu::url::redact()`。

### 5.5 canonical source 写入点与 inputs.json 生成点

- 内存 locator：`ResolvedAssetSnapshot::source().canonicalSource`（消费方 ~30 处：mcp_server、spatial_tools、entity_resolver 等——功能性打开路径，**不改**）。
- 持久化汇点（修复对象）：① `src/data/governance/workspace_service.cpp:462-465` `governedRowForSnapshot` → `upsertAsset`（SQLite `source_key`/`canonical_source`）；② `src/data/governance/repro_bundle.cpp:126` `inputs.json` `locator`。
- `mirror.cpp`：index key 已走 `remoteIdentityUrlBasis`（credential-stripped）；文件归 #2863 → deferred。
- `catalog/**`：纯查询层，无持久化写点。

### 5.6 ops 会话通道 role/domain 与 course/labspec 策略安装点

- wire 入口：`ops_driver.cpp:322-324,372` 与 `session_surface.cpp:145,203`（缺省 domain → `"research"`，模型可控）。
- 门：`operations_coordinator.cpp:74-93` `gateLaunchAutonomy`（`ar.domain = request.domain`；`ar.role.clear()` 为 #2301 修复）→ `gateMutatingOp(deps.autonomyPolicy, ar)`（`autonomy_ops_gate.cpp:20-35`）。
- 冻结默认：`operations_coordinator.h:96-98` `Dependencies::autonomyPolicy{researchDefaultPolicy()}`（生产装配从不赋值）→ 已装 course 策略被绕过。`AutonomyPolicyHolder`（`src/agent/autonomy/autonomy_holder.{h,cpp}`）单例：`installCoursePolicy(Json)`、`effectivePolicy(extraLayers)`；src 内暂无生产安装调用（API 为宿主装配预留）。
- 同型缺陷传播：`operations_coordinator.cpp:728-739` RecoveryContext（`ctx.domain = request.domain`、`ctx.autonomyPolicy = mDeps.autonomyPolicy`）→ recovery_bridge 四个 gateMutatingOp 站点。
- 正确范式（复用）：`src/agent/harness/plan_tools.cpp:1040-1092` `decideToolExecutionImpl`（role 规范化+credential 校验、domain 宿主派生、`AutonomyPolicyHolder::effectivePolicy`）、`lab_copilot.cpp:100-119`（labspec 层叠加）。
- 既有测试注入 `deps.autonomyPolicy`（`test_agent_ops_core.cpp:300,1846` `restrictiveL0()`）→ 修复必须保持显式 deps 优先。

### 5.7 WMS/WMTS 缺陷现场（#2780/#2781/#2844）

- WMS-T time 拆分：`qgswmsprovider.cpp:1362-1366`（`addWmstParameters`）与 `:1450-1456`（`calculateWmtsTimeDimensionValue`）——两处 `time.split('/')` 后直接 `.at(0)/.at(1)`。
- WMTS 空 TileMatrixSet：构造 `setImageCrs` 路径 `:646-657`（`mNativeResolutions` 来自 `tileMatrices.keys()`；`:655-657` 仅查 layer/set 非空）；`sample()` `:3338` `mNativeResolutions.at(0)`；`identify()` `:3569-3587` `Q_ASSERT` + 未初始化 `prev`。
- #2844 redirect 站点：capabilities `qgswmscapabilities.cpp:2673-2741`（#2863 hunk 照抄）；identify `qgswmsprovider.cpp:4122-4133`（`setAuthorizationReply` 无条件）；gettile `:4952-4959`（`mAuth.setAuthorization` 无条件）；legend `:5316+` `startUrl(redirect.toUrl())`（内部 `:5268` 请求创建带 auth）；getmap cache `:4702-4718`（无 auth 重注入，不需改）。

### 5.8 测试夹具与注册

- loopback HTTP 夹具：`tests/support/http_range_server.{h,cpp}`（loopback-only、单连接、内存 payload、行为注入：Normal/NoRange/ServerError/Truncated/…）、`http_s3_server.h`、`http_stac_server.{h,cpp}`、`mini_cog_server.h`；QTcpServer 先例：`test_provider_http.cpp`、`test_project_context_remote_probe.cpp`。
- 测试注册：`tests/CMakeLists.txt`；新测试命名 `tests/test_<module>_ocr_p1_<issue#>.cpp`（CTest 同名）。

## 6. Issue 正文全文

（附录：12 条 issue 的正文 JSON 原文，见 §6.1–§6.12，由 `raw/issue_*.json` 程序化粘贴。）

### 6.1 issue #2790 [OPEN] [P1][engine] GdalRasterSourceProvider 的 safe-open 门只识别最外层 HTTP/VSI spelling；嵌套 container 中的 /vsicurl/ 在 policy-off library 路径绕过 priva…
labels: severity:P1, review-swarm-2026-12-23

## 摘要

GdalRasterSourceProvider 的 safe-open 门只识别最外层 HTTP/VSI spelling；嵌套 container 中的 `/vsicurl/` 在 policy-off library 路径绕过 private-host 检查并 raw GDALOpen，可形成 SSRF/内网探测。默认桌面/CLI 的进程 hook 缓解了该路径，故维持 P1。

## 位置

`src/data/providers/gdal_raster_source_provider.cpp:442`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V04）
- 根因分组：gdal-nested-vsi-safe-open-bypass

## 报告原文

### EN-29-F01 [P1][安全] src/data/providers/gdal_raster_source_provider.cpp:442

- 证据：`const bool httpLike =` 只匹配裸 http(s)、`/vsicurl/`、`/vsicurl_streaming/`；随后的 private-host 检查和 `safeRemoteRasterPath` 都在 `if ( httpLike )` 内。
- 触发路径：带 `QCoreApplication` 的嵌入方在 worker 线程注册 `providerKey=gdal`、`/vsizip//vsicurl/http://127.0.0.1:<port>/scene.zip`（或 `/vsitar/` 等 wrapper），且未启用进程 private-network policy。`isNetworkRasterSource()` 返回 true，但 `httpLike` 为 false，代码直接 `GDALOpen(openPath)`；内层 `/vsicurl/` 请求可到达私有地址。
- 问题：新增的 wrapper 识别只用于 offline/defer，safe-open 门仍只看最外层 spelling；library/policy-off 路径绕过本文件声明的“始终拒绝 private host”。
- 影响：SSRF/内网探测；默认 GUI/CLI 会安装 `/vsicurl/` process hook，因此该默认路径被缓解，这也是定为 P1 而非 P0 的原因。
- 建议：复用同一个解包函数得到最终 HTTP URL，对流式/wrapper spelling 统一做 private 检查；不能安全映射的复合 spelling 应 fail-closed，而不是 raw open。
- 测试盲区：`git grep` 只找到直接 `/vsicurl_streaming/` 的 process-policy 测试和 direct `safeRemoteRasterPath` 测试；没有 provider 层 nested wrapper + policy-off + private host 的行为测试。
- 置信度：中（代码路径已确认；未运行 GDAL 网络行为）
- provenance: first-party

---

来源：`reports/EN-29.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-29-F01 -->


### 6.2 issue #2791 [OPEN] [P1][engine] GdalRasterSourceProvider 将 /vsicurl_streaming/ 纳入 HTTP 分支，却原样交给只接受裸 URL 或 /vsicurl/ 的 safeRemoteRasterPath()，
labels: severity:P1, review-swarm-2026-12-23

## 摘要

GdalRasterSourceProvider 将 `/vsicurl_streaming/` 纳入 HTTP 分支，却原样交给只接受裸 URL 或 `/vsicurl/` 的 `safeRemoteRasterPath()`，导致合法公共 streaming 栅格在默认桌面/CLI 配置下稳定返回 `remote.open.scheme_refused`。

## 位置

`src/data/providers/gdal_raster_source_provider.cpp:446`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V04）
- 根因分组：gdal-streaming-safe-open-contract-mismatch

## 报告原文

### EN-29-F02 [P1][契约] src/data/providers/gdal_raster_source_provider.cpp:446

- 证据：`/vsicurl_streaming/` 被列入 `httpLike`，但随后把原始 `normalizedPath` 传给 `safeRemoteRasterPath()`；该函数只剥离 `/vsicurl/`（`safe_remote_open.cpp:67-68`）。
- 触发路径：默认 GUI/CLI（private-network policy 已启用）在 worker 线程注册 `/vsicurl_streaming/https://public.example/scene.tif`。
- 问题：`safeRemoteRasterPath()` 把 `/vsicurl_streaming/...` 当作非 HTTP scheme，返回默认 `SchemeRefused`；provider 在 `GDALOpen` 前返回 `remote.open.scheme_refused`。
- 影响：所有合法的公共 streaming VRT 栅格在默认桌面/CLI 配置下都无法解析，尽管 process policy 本身明确支持并包装 `/vsicurl_streaming/`。
- 建议：在调用 safe-open 前剥离 streaming 前缀，或扩展 safe-open 的正式输入契约并补测试；不要把它包含在 `httpLike` 后原样传递。
- 测试盲区：`git grep` 未见 `GdalRasterSourceProvider` + `/vsicurl_streaming/` + safe-open 的测试；现有测试只覆盖 datasource 分类和直接 `VSIFOpenL` policy。
- 置信度：高
- provenance: first-party

---

来源：`reports/EN-29.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-29-F02 -->


### 6.3 issue #2760 [OPEN] [P1][agent] ops 会话通道只清除了可伪造的 role，却仍信任模型可控的 domain，并绕过已安装的 course/labspec 有效策略；lab 学生改用 research/缺省 domain 即可通过自治门执行工作流
labels: severity:P1, review-swarm-2026-12-23

## 摘要

ops 会话通道只清除了可伪造的 role，却仍信任模型可控的 domain，并绕过已安装的 course/labspec 有效策略；lab 学生改用 research/缺省 domain 即可通过自治门执行工作流。

## 位置

`src/agent_ops/operations_coordinator.cpp:78-93`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V02）
- 根因分组：`ops-trusts-wire-domain`

## 报告原文

### AG3-02-F01 [P1][授权/安全] src/agent_ops/operations_coordinator.cpp:78-93

- 证据：
  ```cpp
  ar.domain = request.domain;
  ar.role.clear();
  const auto gate = gateMutatingOp(deps.autonomyPolicy, ar);
  ```
- 触发路径：MCP 客户端或模型调用 `scientific:agent_session`，`action=run`（或 `resume`）、`mode=execute_with_verify`，省略 `domain` 或传 `domain:"research"`。`OpsDriver::apply` 在 `ops_driver.cpp:322-324` 把缺省 domain 设为 `research`；生产装配 `productionAgentOpsDriver()` 从不给 `options.deps.autonomyPolicy` 赋值，因此 `operations_coordinator.h:96-98` 的冻结 `researchDefaultPolicy()` 被使用。已追到后续 `HarnessExecutor::begin` 直接启动工作流。
- 问题：本次修复只剥离了可伪造的 `role`，没有移除模型可控的 `domain`，也没有把已安装的 course/labspec 策略接入 ops 门。research 默认策略仍可放行执行。
- 影响：教学宿主中的 lab 学生可通过改走 ops 会话通道、省略/伪装 domain 绕过课程自治限制；旧 R2/X-AG-02-F01 的核心授权绕过仍在。
- 建议：ops 门使用宿主可信上下文派生 domain，并读取 `AutonomyPolicyHolder::effectivePolicy()` 与 labspec 层；或让该通道强制经过 `ExecutePlanTool` 单点门。
- 测试盲区：`tests/test_autonomy_gate.cpp` 只覆盖 holder 与 `ExecutePlanTool`；没有“安装限制性 course 策略后 scientific:agent_session 必须拒绝”的端到端用例。
- 置信度：高
- provenance: first-party

---

来源：`reports/AG3-02.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:AG3-02-F01 -->


### 6.4 issue #2778 [OPEN] [P1][engine] unguarded CPL HTTP 路径在完整接收并复制响应之后才执行字节预算，超大 plain 200 可在返回 ResourceExhausted/截断结果前耗尽进程内存。
labels: severity:P1, review-swarm-2026-12-23

## 摘要

unguarded CPL HTTP 路径在完整接收并复制响应之后才执行字节预算，超大 plain 200 可在返回 `ResourceExhausted`/截断结果前耗尽进程内存。位置：`src/geospatial/remote/http_fetch.cpp:224,270-287`。

## 位置

`src/geospatial/remote/http_fetch.cpp:224`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V03）
- 根因分组：http-budget-enforced-after-copy

## 报告原文

### EN-18-F01 [P1][资源上限][同类:15] src/geospatial/remote/http_fetch.cpp:224,270-287

- 证据：`CPLHTTPResult *result = CPLHTTPFetch( target.c_str(), optionKeys.data() );`；随后 `fetch.body.assign( bytes, bytes + result->nDataLen );`，最后才 `fetch.body.resize( ... budget ... )`。
- 触发路径：默认 `httpFetch`/`httpFetchJson`（未设置 `redirectGuard` 且进程 private-network policy 关闭）请求一个返回超大 plain 200 的 origin；文件头明确说明本构建的 CPL `MAX_FILE_SIZE` 对部分 plain 200 不可靠。
- 问题：响应字节预算只在 CPL 已完整接收并分配 `pabyData`、且本层又复制一份 `std::string` 之后才执行，无法限制峰值内存。
- 影响：大文件或恶意流式响应可在返回预算错误前耗尽进程内存并终止；声明的 8 MiB 默认上限不是内存安全边界。
- 建议：统一改用带 write callback 的 guarded libcurl 传输，或在 CPL 层使用可中断的流式写回调；`Content-Length` 超限应直接拒绝，未知长度边收边计量。
- 测试盲区：`tests/test_io_remote_validator.cpp:283-301` 只断言 8192 字节响应的最终截断/类型错误，没有验证超大或未知长度响应的峰值分配。
- 置信度：高
- provenance: first-party

---

来源：`reports/EN-18.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-18-F01 -->


### 6.5 issue #2779 [OPEN] [P1][engine] WMS GetCapabilities 成功/错误响应均无字节上限，readAll() 前已由 QNetworkReply 全量缓冲；恶意服务器可用超大响应耗尽宿主内存并终止进程。
labels: severity:P1, review-swarm-2026-12-23

## 摘要

WMS GetCapabilities 成功/错误响应均无字节上限，`readAll()` 前已由 QNetworkReply 全量缓冲；恶意服务器可用超大响应耗尽宿主内存并终止进程。`provenance: likely-upstream-qgis`。

## 位置

`src/providers/wms/qgswmscapabilities.cpp:2760`

## 复核

- 原级：P2
- 最终级：P1
- 复核结论：upgraded（批次 V12）
- 根因分组：wms-capabilities-unbounded-response

## 报告原文

### EN-19-F09 [P2][资源上限] src/providers/wms/qgswmscapabilities.cpp:2760,2774

- 证据：`mHttpCapabilitiesResponse = mCapabilitiesReply->readAll();` / `errorMessage = mCapabilitiesReply->readAll();`
- 触发路径：恶意或异常 WMS 服务器返回超大 GetCapabilities/错误响应；`QNetworkReply` 先缓存完整响应，`readAll()` 再复制一份，代码没有字节上限。
- 问题：远端响应体无界读入。
- 影响：内存耗尽导致应用卡死或崩溃。
- 建议：增量读取并设置硬上限，超限立即 abort；同时检查 `Content-Length` 与实际累计字节。
- 测试盲区：`git grep` 未发现 capabilities 响应大小上限测试。
- 置信度：高
- provenance: likely-upstream-qgis

---

来源：`reports/EN-19.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-19-F09 -->


### 6.6 issue #2780 [OPEN] [P1][engine] WMS-T 单值 time 被无条件按 start/end 拆分并读取第二段，导致合法时间 URI 在首次地图/要素/瓦片请求时越界。位置：src/providers/wms/qgswmsprovider.cpp:1362-1366,
labels: severity:P1, review-swarm-2026-12-23

## 摘要

WMS-T 单值 `time` 被无条件按 `start/end` 拆分并读取第二段，导致合法时间 URI 在首次地图/要素/瓦片请求时越界。位置：`src/providers/wms/qgswmsprovider.cpp:1362-1366,1450-1456`。

## 位置

`src/providers/wms/qgswmsprovider.cpp:1365`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V03）
- 根因分组：wmst-single-time-out-of-bounds

## 报告原文

### EN-20-F01 [P1][边界] src/providers/wms/qgswmsprovider.cpp:1365,1453

- 证据：`QStringList timeParts = time.split( '/' );` 后直接 `timeParts.at( 0 )` / `timeParts.at( 1 )`。
- 触发路径：加载一份合法 WMS-T capabilities，URI 使用单值时间（如 `type=wmst&time=2026-01-01T00:00:00Z`），保持 requested range 为 infinite；首次 GetMap、GetFeatureInfo 或 WMTS GetTile 会进入 `addWmstParameters()` / `calculateWmtsTimeDimensionValue()`。
- 问题：WMS-T 的 `time` 可以是单值，但代码无条件读取第二段；`QStringList::at(1)` 在单元素列表上越界。
- 影响：debug 构建断言中止；release 构建读取越界，可能崩溃或构造错误时间请求。
- 建议：先检查 `timeParts.size()`；单值令 `start = end`，两值才构造区间，其他形状返回明确错误。
- 测试盲区：`git grep -n -E 'type=wmst|time=' -- tests/test_remote_map* tests/test_*wms*` 无覆盖。
- 置信度：高
- provenance: likely-upstream-qgis

---

来源：`reports/EN-20.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-20-F01 -->


### 6.7 issue #2781 [OPEN] [P1][engine] WMTS 空 TileMatrixSet 未被构造阶段拒绝，sample() 直接访问空 mNativeResolutions，identify() 在 release 对空 map 使用未初始化 prev，导致正常识别/采样操作崩溃。
labels: severity:P1, review-swarm-2026-12-23

## 摘要

WMTS 空 TileMatrixSet 未被构造阶段拒绝，`sample()` 直接访问空 `mNativeResolutions`，`identify()` 在 release 对空 map 使用未初始化 `prev`，导致正常识别/采样操作崩溃。位置：`src/providers/wms/qgswmsprovider.cpp:635-657,3338,3567-3587`。

## 位置

`src/providers/wms/qgswmsprovider.cpp:3338`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V03）
- 根因分组：wmts-empty-matrix-set-unchecked

## 报告原文

### EN-20-F02 [P1][空输入] src/providers/wms/qgswmsprovider.cpp:3338,3567-3587

- 证据：`const double maximumNativeResolution = mNativeResolutions.at( 0 );`；WMTS identify 仅 `Q_ASSERT( !mTileMatrixSet->tileMatrices.isEmpty() )`，随后 `QMap<...>::const_iterator prev, it = m.constBegin();`，空 map 时执行 `it = prev;`。
- 触发路径：WMTS capabilities 含一个合法 `TileMatrixSet`（有 `SupportedCRS`、无 `TileMatrix`），Layer 引用该 set 并提供 BoundingBox/InfoFormat；provider 构造不会拒绝空矩阵集，用户对该图层执行 identify（或对 interpretation 图层执行 sample）。
- 问题：空 `mNativeResolutions` / 空 `tileMatrices` 未在运行时拒绝；identify 的 `prev` 未初始化即被解引用。
- 影响：一份异常 capabilities 即使可加载，也会在正常 identify/sample 操作中触发断言或 UB。
- 建议：`setImageCrs()` 拒绝空 `tileMatrices`；`sample()`/`identify()` 在 release 也显式检查空容器并返回错误。
- 测试盲区：`tests/test_remote_map_capabilities_parser.cpp` 仅注明 TileMatrixSet parsing deferred，没有空矩阵集的 provider 行为测试。
- 置信度：高
- provenance: likely-upstream-qgis

---

来源：`reports/EN-20.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-20-F02 -->


### 6.8 issue #2846 [OPEN] [P1][xcut] RemoteMap 注册 probe 用 blockingGet 完整缓冲 capabilities 后直接建 DOM，缺少响应字节和 XML 复杂度上限；位置为 src/app/display/network_probe.cpp:208
labels: severity:P1, review-swarm-2026-12-23

## 摘要

RemoteMap 注册 probe 用 blockingGet 完整缓冲 capabilities 后直接建 DOM，缺少响应字节和 XML 复杂度上限；位置为 `src/app/display/network_probe.cpp:208`。

## 位置

`src/app/display/network_probe.cpp:208`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V14）
- 根因分组：remote-map-probe-response-unbounded

## 报告原文

### X-EN-06-F05 [P1][资源上限] src/app/display/network_probe.cpp:208

- 证据：`response.body = reply.content();` / `QDomDocument doc; ... doc.setContent( xml, ... )`
- 触发路径：RemoteMap 注册 WMS/WMTS → `QgsNetworkAccessManager::blockingGet` 返回完整 `QgsNetworkReplyContent` → `parseWmsCapabilities`/`parseWmtsCapabilities` 对全量 body 建 DOM。
- 问题：第一方 probe 没有响应体上限，XML parser 前也没有大小/深度门；该路径还在 DataManager 注册调用链上同步执行。
- 影响：恶意 capabilities 可在 3 秒内推送巨量响应导致 OOM，并冻结 GUI。
- 建议：改用流式下载并设置硬字节上限；超限直接返回 typed error，XML 解析前再检查大小与嵌套深度。
- 测试盲区：`tests/test_network_probe.cpp` 只覆盖小 body/状态码；`test_remote_map_capabilities_parser.cpp` 只覆盖小型 XML。
- 置信度：高
- provenance: first-party

---

来源：`xcut/X-EN-06.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:X-EN-06-F05 -->


### 6.9 issue #2776 [OPEN] [P1][engine] ProbeResult::toJson() 输出未经完整脱敏的原始 path，token-only userinfo 和签名 query 会随成功的 io:probe/CLI 结果泄露。
labels: severity:P1, review-swarm-2026-12-23

## 摘要

`ProbeResult::toJson()` 输出未经完整脱敏的原始 `path`，token-only userinfo 和签名 query 会随成功的 `io:probe`/CLI 结果泄露。位置：`src/geospatial/probe/probe.cpp:176-196`。

## 位置

`src/geospatial/probe/probe.cpp:195`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V03）
- 根因分组：probe-incomplete-url-redaction

## 报告原文

### EN-17-F01 [P1][安全] src/geospatial/probe/probe.cpp:195

- 证据：`json["path"] = withoutUrlCredentials( path );`；辅助函数只在含 `user:password@` 时替换，token-only userinfo 与 query 直接原样返回。
- 触发路径：调用 `probeResource("https://token@example.com/scene.tif?X-Amz-Signature=SECRET")` 或等价的 `/vsicurl/` 地址，然后序列化 `ProbeResult`。即使 GDAL 打开失败，只要结果到达 `toJson()`，`path` 仍含 token/signature。
- 问题：`withoutUrlCredentials()` 只处理 `scheme://user:password@`，没有处理 `scheme://token@`、签名 query 或其他凭据 query；`display_path` 虽经 `ResourceUri::display()` 脱敏，原始 `path` 又绕回输出。
- 影响：访问令牌、临时签名 URL 进入工具/CLI JSON、日志或 journal，属于凭据泄露。
- 建议：复用 `ResourceUri::display()`/统一的 `redactEmbeddedCredentials()` 处理 URL 形态字符串，同时保留本地路径的原拼写；覆盖 token-only userinfo 与签名 query。
- 测试盲区：`tests/test_geospatial_swarm_p2_probe.cpp` 只断言 `bob:s3cret@` 一种密码形态；`git grep` 未发现 probe 对 token-only userinfo 或 `X-Amz-Signature` 的序列化断言。
- 置信度：高
- provenance: first-party

---

来源：`reports/EN-17.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:EN-17-F01 -->


### 6.10 issue #2844 [OPEN] [P1][xcut] WMS manual redirect 处理在跨源重建请求时重复注入原认证，导致 Basic/authcfg 凭据泄漏给重定向目标；位置为 src/providers/wms/qgswmscapabilities.cpp:2688。
labels: severity:P1, review-swarm-2026-12-23

## 摘要

WMS manual redirect 处理在跨源重建请求时重复注入原认证，导致 Basic/authcfg 凭据泄漏给重定向目标；位置为 `src/providers/wms/qgswmscapabilities.cpp:2688`。provenance: likely-upstream-qgis。

## 位置

`src/providers/wms/qgswmscapabilities.cpp:2688`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V14）
- 根因分组：wms-manual-redirect-reauth（与同址 EN-19-F06 同根因，合并时以本条为准）

## 报告原文

### X-EN-06-F03 [P1][安全] src/providers/wms/qgswmscapabilities.cpp:2688

- 证据：`QNetworkRequest request( toUrl );` / `mAuth.setAuthorization( request );` / `QNetworkRequest request( redirect.toUrl() ); ... mAuth.setAuthorization( request );`
- 触发路径：受害者使用 Basic 或 authcfg 认证的 WMS → 服务返回 302 到攻击者 host → capabilities、tiled tile 或 legend 的 manual redirect 处理创建新请求并重新调用 `setAuthorization`。
- 问题：没有比较 redirect 前后的 authority；`QgsAuthorizationSettings::setAuthorization` 会直接设置 `Authorization: Basic ...` 或由 auth manager 注入认证头。
- 影响：跨 host 重定向可窃取 WMS 凭据；legend 的 `startUrl` 对每个 redirect 目标重复认证，tile 同样重复认证。
- 建议：跨 authority 时剥离 `Authorization`、Cookie 和自定义认证头；只在原 origin 或明确允许的新 origin 重新认证。
- 测试盲区：仓库没有 WMS manual redirect 携带认证头的回归测试。
- 置信度：高
- provenance: first-party

---

来源：`xcut/X-EN-06.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:X-EN-06-F03 -->


### 6.11 issue #2849 [OPEN] [P1][xcut] 远程 COG 导入把 presigned URL 原样保存为 canonical source，并进一步写入治理 SQLite 和复现包 inputs.json，导致长期凭据泄漏；
labels: severity:P1, review-swarm-2026-12-23

## 摘要

远程 COG 导入把 presigned URL 原样保存为 canonical source，并进一步写入治理 SQLite 和复现包 `inputs.json`，导致长期凭据泄漏；位置为 `src/data/governance/workspace_service.cpp:464`。

## 位置

`src/data/governance/workspace_service.cpp:464`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V14）
- 根因分组：raw-signed-url-persistence（与 X-EN-06-F09 同属 raw URL 持久化根因，但 sink 不同）

## 报告原文

### X-EN-06-F08 [P1][凭据持久化] src/data/governance/workspace_service.cpp:464

- 证据：`row.sourceKey = providerKey + '|' + canonicalSource;` / `row.canonicalSource = snapshot.source().canonicalSource;` / `up.bind( 3, asset.canonicalSource );`
- 触发路径：用户导入带 `X-Amz-Signature`/token 的 HTTP COG（`ImportCenter::importRemote` 第 150 行）或从 STAC 加载安全路径 → `GdalRasterSourceProvider` 仅加 `/vsicurl/` 前缀，保留 query/userinfo → DataManager 原样保存 `canonicalSource` → WorkspaceService 写入 SQLite `source_key`、`canonical_source` 和 aliases → 复现包 `inputs.json` 再写 `locator`。
- 问题：`ResolvedAssetSnapshot::source()` 的注释承诺“非秘密 source description”，但实际持久化路径没有脱敏或秘密引用层。
- 影响：长期有效的签名 token 进入项目数据库、索引和可分享复现包，数据库/备份/包泄漏即凭据泄漏。
- 建议：把可显示/可持久化的逻辑 identity 与真实 secret locator 分离；secret 放 OS keychain/secure store，catalog 与 bundle 只保存脱敏 identity 或 authcfg 引用。
- 测试盲区：`tests/test_data_source_providers.cpp:422-456` 只检查 `authConfigId` 不进入结构元数据，没有检查 embedded URL query/userinfo；也没有 catalog/repro bundle secret 扫描。
- 置信度：高
- provenance: first-party

---

来源：`xcut/X-EN-06.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:X-EN-06-F08 -->


### 6.12 issue #2847 [OPEN] [P1][xcut] NativeConversationRuntime 对单次模型响应的 content/reasoning 无聚合字节上限，且仅有 inactivity timeout，恶意 SSE 流可造成 OOM 和永不完成；
labels: severity:P1, review-swarm-2026-12-23

## 摘要

NativeConversationRuntime 对单次模型响应的 content/reasoning 无聚合字节上限，且仅有 inactivity timeout，恶意 SSE 流可造成 OOM 和永不完成；位置为 `src/agent/runtime/native_conversation_runtime.cpp:38`。

## 位置

`src/agent/runtime/native_conversation_runtime.cpp:38`

## 复核

- 原级：P1
- 最终级：P1
- 复核结论：confirmed（批次 V14）
- 根因分组：llm-aggregate-response-unbounded

## 报告原文

### X-EN-06-F06 [P1][资源上限] src/agent/runtime/native_conversation_runtime.cpp:38

- 证据：`m_content += text;` / `m_reasoning += text;` / `payload.request.setTransferTimeout( configuredTransferTimeoutMs() );`
- 触发路径：NativeConversationRuntime 连接恶意或失陷的 OpenAI-compatible endpoint → endpoint 持续发送小于 8 MiB 的合法 SSE 行，且相邻到达间隔小于 120 秒 → `LlmStreamingClient` 的逐行/工具参数边界全部通过 → runtime 不断追加 content/reasoning。
- 问题：只有单行和工具参数上限，没有聚合响应字节上限，也没有整个请求的总时限；transfer timeout 是 inactivity timeout，持续小块流可永久延长。
- 影响：无界内存增长直至 OOM，模型请求永不结束。
- 建议：增加单次 response 的 content/reasoning 聚合字节上限和总 wall-clock deadline；超限 abort reply 并走 typed failure。
- 测试盲区：`tests/test_llm_streaming_client.cpp` 覆盖 oversized line、工具参数和 index 上限，没有聚合 content/reasoning 或总时限测试。
- 置信度：高
- provenance: first-party

---

来源：`xcut/X-EN-06.md` · 基线 `8de0c23f4` · 完整报告：https://gist.github.com/WindWang2/c2d40b0875cba8b670611cc20832f725
<!-- swarm-ocr-full-2026-12-23:X-EN-06-F06 -->

