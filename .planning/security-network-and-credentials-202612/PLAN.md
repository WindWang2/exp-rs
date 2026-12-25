# PLAN — security-network-and-credentials-202612

四个工作包按序执行；每个工作包 = 复现（红）→ 修复（绿）→ 定向 ctest → commit → rebase origin/master。

## WP A — SSRF 与信任边界（#2790 #2791 #2760）

1. **#2790+#2791（同一修复缝，两个独立回归用例）** `src/data/providers/gdal_raster_source_provider.cpp:439-484`
   - 新增文件内 unwrap 助手：循环剥离 `/vsizip/ /vsitar/ /vsigzip/ /vs7z/ /vsirar/` 与 `/vsicurl/ /vsicurl_streaming/` 前缀，得到最内层 http(s) URL 与外层 wrapper 前缀串（复用 `isNetworkRasterSource` 的前缀集合语义，深度上限 8）。
   - 门逻辑改为：unwrap 后的 inner URL 做 `isPrivateHost`（修 #2790：嵌套写法不再绕过）；policy engaged 时 `/vsicurl_streaming/` 剥前缀后传裸 URL 给 `safeRemoteRasterPath`（修 #2791）；嵌套 composite 经 inner URL 通过 safe-open 校验后以 `外层wrapper + safe.path` 重建 openPath；无法安全映射的复合写法 fail-closed（`remote.open.scheme_refused` 语义 + typed diagnostic）。
   - 测试 `tests/test_data_providers_ocr_p1_2790.cpp`（policy-off 嵌套 vsicurl 私网 → 拒绝）、`tests/test_data_providers_ocr_p1_2791.cpp`（streaming 公网 → 非 scheme_refused；streaming 私网 → 拒绝）。
2. **#2760** `src/agent_ops/operations_coordinator.{h,cpp}`
   - `gateLaunchAutonomy`：policy 解析 = 显式注入的 `deps.autonomyPolicy` 优先（字段判空 `!hasLevel && !hasMaxLevel && mode.empty() && overrides.empty() && source.empty()` 区分未设置），否则 `AutonomyPolicyHolder::instance().effectivePolicy({})`；`ar.domain` 固定宿主可信 `"research"`（wire domain 不再进入门；role 清空保持）。RecoveryContext 构造（:728-739）同规则（ctx.domain 固定、ctx.autonomyPolicy 同解析）。
   - ops 通道无受信 lab 绑定 → labspec 层不可达，course 层承载教学限制（DECISIONS.md 记录）。
   - 测试 `tests/test_agent_ops_ocr_p1_2760.cpp`：安装限制性 course 策略后 wire domain=research/lab/缺省 均拒绝；无安装策略 research 兼容放行；显式 deps 注入 restrictiveL0 仍拒绝（既有契约）。

## WP B — 响应上限与越界（#2778 #2779 #2780 #2781 #2846）

1. **#2778** `src/geospatial/remote/http_fetch.cpp`：`CPLHTTPFetch` → `CPLHTTPFetchEx` + 写回调（累计 ≥ budget 截断并返回 0 中止；恰等于 budget 仍记 truncated，保持既有头契约）；保留既有错误分类/头解析路径。测试 `tests/test_io_remote_ocr_p1_2778.cpp` 用 `tests/support/http_range_server.h` loopback 提供超预算响应，断言 body ≤ budget、truncated、typed 错误/截断语义、且只连 127.0.0.1。
2. **#2779** `src/providers/wms/qgswmscapabilities.cpp`：两处 reply 创建后 `setReadBufferSize(kMaxCapabilitiesResponseBytes=8MiB)`；`capabilitiesReplyProgress` 超限 abort + 成员标志；finished 错误分支输出 typed 上限消息；成功分支 Content-Length 预检。capabilities redirect 站点照抄 #2863 的 #2753 hunk（sameOrigin）。测试 `tests/test_wms_capabilities_ocr_p1_2779.cpp`：QTcpServer loopback 脚本化超大/正常 capabilities。
3. **#2780** `qgswmsprovider.cpp:1363-1366,1451-1454`：size 检查；1 段 → start=end；2 段 → 区间；其它 → 警告 + 保持 infinite。测试 `tests/test_wms_provider_ocr_p1_2780.cpp`（单值 time 不越界、区间语义不变）。
4. **#2781** `qgswmsprovider.cpp:653-657,3338,3566-3587`：构造阶段拒绝空 `tileMatrices`（appendError + return false）；`sample()` 空 `mNativeResolutions` → `*ok=false` 返回；`identify()` release 显式空检查 → typed 失败结果。测试 `tests/test_wms_provider_ocr_p1_2781.cpp`。
5. **#2846** `src/app/display/remote_map_capabilities_parser.{h,cpp}`（network_probe.cpp deferred）：parse 前 body > 8 MiB → valid=false；prolog 含 `<!DOCTYPE`/ENTITY → valid=false（防实体爆炸）；parse 后深度 > 64 → valid=false。测试 `tests/test_remote_map_parser_ocr_p1_2846.cpp`（纯 XML 夹具）。

## WP C — 凭据与路径脱敏（#2776 #2844 #2849）

1. **`sicnu::url::redact()`** 新文件 `src/geospatial/util/url_redaction.{h,cpp}`：`return ResourceUri::parse( value ).display();`（复用 #2864 已用实现，单一来源）。接入 CMake（geospatial util 目标）。
2. **#2776** `probe.cpp:195-196`：`withoutUrlCredentials` 删除，两字段改 `sicnu::url::redact()`。测试 `tests/test_geospatial_probe_ocr_p1_2776.cpp`：金丝雀 token-only userinfo / `X-Amz-Signature` / `sig=` 不出现在 toJson。
3. **#2844** `qgswmscapabilities.cpp`（#2863 hunk 照抄 = capabilities 站点）+ `qgswmsprovider.cpp` 三站点（identify :4122-4134、gettile :4952-4957 与 retry :5165、legend startUrl :5267/:5316）：同 #2863 的 effectivePort+sameOrigin idiom，跨源不注入认证 + log。测试 `tests/test_wms_redirect_ocr_p1_2844.cpp`：loopback 302 跨 port 重定向 → 第二请求无 Authorization；同源控制组 → 保留。
4. **#2849** `workspace_service.cpp:462-465`（sourceKey + canonicalSource 写 SQLite 前 redact）、`repro_bundle.cpp:126`（inputs.json locator redact）；本地路径 redact 为恒等（display() 契约）。测试 `tests/test_governance_ocr_p1_2849.cpp`：金丝雀签名 URL 经 mirrorSnapshot/导出后 SQLite 行与 inputs.json 均不含签名值。

## WP D — 文档与收尾

- `docs/security/network-boundaries.md`：入口 × 策略 × 上限表（≥6 入口：gdal safe-open、httpFetch、WMS capabilities、WMS redirect、RemoteMap probe（引 #2864）、WMTS 解析、governance 持久化脱敏）；历史凭据检测与清理命令（SQLite 查询 + inputs.json grep）；既有放行开关清单（SICNU_HTTP_ALLOW_PRIVATE 等）。
- CHANGELOG 条目；issue 处置表 12 行 → PR_BODY.md。

## 验证与收口

- 每个 WP：`QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(...)' -j1` 全绿 + 触及模块的既有定向测试（防回归）。
- 全量：configure exit code、build、受影响 test families。
- Phase 6：三只读子代理审查 → REVIEW_LOG.md；Phase 7：rebase + push + `gh pr create`（runbook 逐字）。
