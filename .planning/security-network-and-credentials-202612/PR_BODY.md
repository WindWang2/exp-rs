# fix(security): 网络边界与凭据收口 —— SSRF 信任边界、响应接收上限、URL 脱敏（OCR 深审未认领 P1，12 条）

> **未使用 CI，验收全部来自本地命令**（`QT_QPA_PLATFORM=offscreen` 下的 ctest 定向套件，证据见 `.planning/security-network-and-credentials-202612/EVIDENCE.md`；每条能力断言对应本地命令 + 退出码）。全程未读取任何远端运行结果或 PR 检查状态；`git diff --name-only origin/master -- .github` 为空。

OCR 全项目深审（索引 #2861）把网络边界问题集中在横切簇；开放 PR #2863/#2864 认领了其中 6 条后仍有 12 条留在主干。本 PR 收口其中 11 条并转移 1 条（#2847 归 track 04，`src/agent/runtime/native_conversation_runtime.*` 本 PR 未触碰）。

## P0 (out of scope)

（无——收尾前如发现范围外 P0 在此标注；当前为空。）

## Issue 处置表（12 行）

| Issue | 状态 | 修复 |
| --- | --- | --- |
| #2790 | fixed | GDAL safe-open 门改为对 unwrap 后的最内层 http(s) URL 判私网——嵌套 `/vsizip//vsicurl/http://…` 在 policy-off library 路径不再绕过（loopback 监听器证据：master 真实拨号 5 次连接，修复后 0 次 + `remote.open.private_target` 拒绝）。Phase 6 加固：`/vsicurl?url=` option-form 同样剥出载荷判私网；超过 unwrap 深度界的复合写法 fail-closed 拒绝（`remote.open.unwrap_depth_exceeded`），不再 raw-open |
| #2791 | fixed | `/vsicurl_streaming/` 在进入 safe-open 契约前规范化为裸 URL——公共 streaming 栅格不再 `scheme_refused`；guarded 分支以 `外层 wrapper + safe.path` 重建 openPath |
| #2760 | fixed | ops 会话通道的自治门不再信任 wire domain（固定宿主可信 research 面），policy 解析 = 显式注入 deps 优先、未设置时回落 `AutonomyPolicyHolder::effectivePolicy`——已安装的 course 策略绑定该通道；RecoveryContext 同规则（recovery_bridge 四个门站点随之收敛） |
| #2778 | fixed | CPL 路径改 `CPLHTTPFetchEx` + 流式写回调：预算在传输中生效（累计到预算即截断并中止），峰值内存 ≤ 预算 + 单 chunk；恰等于预算仍记 truncated（既有头契约保持） |
| #2779 | fixed | WMS GetCapabilities 接收阶段 8 MiB 上限：reply read buffer 封顶 + `downloadProgress` 超限 abort（typed limit 错误）+ 宣告 Content-Length 超限直接拒绝；成功与错误响应都受同一边界 |
| #2780 | fixed | WMS-T 单值 time 不再越界：`split('/')` 后按 size 判别，单值令 start==end（GetMap 请求 TIME 输出单时刻） |
| #2781 | fixed | WMTS 空 TileMatrixSet 构造阶段拒绝（typed error → provider invalid）；`sample()`/`identify()` 另有 release 显式空检查（typed 失败/NaN+ok=false），不再依赖 debug-only Q_ASSERT |
| #2846 | fixed（parse 侧） | RemoteMap capabilities 解析三重门：body ≤ 8 MiB、DOCTYPE/ENTITY 拒绝（XML bomb 形态）、DOM 深度 ≤ 64（迭代检查）。blockingGet 接收阶段的字节上限落在 `network_probe.cpp` → `deferred-owned-by-2864`（该文件在 #2864 清单内） |
| #2776 | fixed | `ProbeResult::toJson()` 的 path/display_path 走 `sicnu::url::redact()`：token-only userinfo 与签名 query 被掩蔽，URL 保持可读，本地路径原样 |
| #2844 | fixed | manual redirect 仅同源携带认证：capabilities 站点照抄 #2863 的 #2753 hunk（同根因收敛）；identify、gettile + retry、legend startUrl 全部锚**原始 authority**（capabilities=mBaseUrl、identify=请求携带并跨跳传播的原始 URL、tile=TileUrl 属性、legend=mInitialUrl）按同一 `wmsRedirectSameOrigin` idiom——两跳链（origin→attacker→attacker/x）的第二跳不再回放凭据（Phase 6 加固，红证据=Basic 头回放）；跨源跳转无认证放行 + log |
| #2849 | fixed | `sicnu::url::redact()` 接入治理持久化：SQLite 行（source_key/canonical_source）与复现包 `inputs.json` locator 均为脱敏形态（确定性 → 去重语义保留；本地路径恒等）。历史已存凭据不做迁移，`docs/security/network-boundaries.md` 给检测与清理命令 |
| #2847 | deferred-track-04 | 原生会话运行时聚合字节上限归 track 04（`src/agent/runtime/native_conversation_runtime.*` 本 PR 未触碰） |

（`open` 状态行数 = 0。#2846 的"接收阶段半边"与 #2844 的 capabilities 站点分别按 GOAL 的 deferred/adopt 规则记为 #2864/#2863 所有；#2846 本身由 parse 侧三重门实质修复。）

## 变更清单（CHANGELOG）

**新增**
- `src/geospatial/util/url_redaction.{h,cpp}`：`sicnu::url::redact()` —— 唯一 URL 脱敏入口（薄委托 `ResourceUri::display()`，复用 #2864 在 #2850 已用的实现，不另起一套）。
- `docs/security/network-boundaries.md`：15 个网络入口 × 策略 × 上限表、进程级防线、既有放行开关清单、历史凭据检测/清理 SQL 与命令、已知残留。
- 回归测试 11 个二进制（Catch2，CTest 名含 `_ocr_p1_<issue>`）：`test_data_providers_ocr_p1_2790/2791`、`test_agent_ops_ocr_p1_2760`、`test_io_remote_ocr_p1_2778`、`test_wms_capabilities_ocr_p1_2779`、`test_wms_provider_ocr_p1_2780/2781`、`test_remote_map_parser_ocr_p1_2846`、`test_geospatial_probe_ocr_p1_2776`、`test_wms_redirect_ocr_p1_2844`、`test_governance_ocr_p1_2849`。网络类测试全部使用 loopback 本地夹具（随机端口/脚本化响应），不访问任何真实端点（公网侧仅 RFC 5737 TEST-NET 字面量与纯字符串 RFC 2606 example.com，均不拨号，延续仓库既有夹具惯例）。

**修改**
- `src/data/providers/gdal_raster_source_provider.cpp`：unwrap 助手 + 门重写（#2790/#2791）。
- `src/agent_ops/operations_coordinator.cpp`：`effectiveOpsAutonomyPolicy` + `kTrustedOpsDomain`，launch 门与 RecoveryContext 两处（#2760）。
- `src/geospatial/remote/http_fetch.cpp`：`cplBodySink` + `CPLHTTPFetchEx`（#2778）。
- `src/providers/wms/qgswmscapabilities.{h,cpp}`：capabilities 字节上限 + sameOrigin hunk 照抄（#2779/#2844）。
- `src/providers/wms/qgswmsprovider.cpp`：WMS-T time 守卫 ×2、空 TileMatrixSet 三重守卫、`wmsRedirectSameOrigin` 助手 + identify/gettile/retry/legend 四站点（#2780/#2781/#2844）。
- `src/app/display/remote_map_capabilities_parser.cpp`：parse 三重门（#2846）。
- `src/geospatial/probe/probe.cpp`：toJson 走 redact（#2776）。
- `src/data/governance/workspace_service.cpp`、`repro_bundle.cpp`：持久化脱敏（#2849）。

## 验证（本机，QT_QPA_PLATFORM=offscreen，无 CI）

- configure exit 0；build `-j2`（与两个并发 track 共享 16 核宿主，load/RSS 阈值未触发降档）。
- 每条 issue 的失败→通过记录见 EVIDENCE.md（#2790 的 red 含 loopback 监听器计数 5→0 的直接 SSRF 证据；#2780 的 red 是 master 源码下 `QList<QString>::at` 断言 SIGABRT 的崩溃栈）。
- 分包 gate（Phase 6 加固轮后终态）：`ctest -R '_ocr_p1_(2790|2791|2760)'` → 8/8；`ctest -R '_ocr_p1_(2778|2779|2780|2781|2846)'` → 9/9；`ctest -R '_ocr_p1_(2776|2844|2849)'` → 5/5。
- Phase 6 交叉评审（对抗 + 规范，只读子代理，记录见 REVIEW_LOG.md）：原始报告 P0=0/P1=5/P2=9，处置后残余 **P0=0 P1=0** —— 4 个 SSRF/凭据类 P1 全部代码修复并带红→绿回归（option-form `/vsicurl?url=` 绕过、unwrap 深度界穿透、`/vsirangecache/` 双重包装、两跳链重定向凭据回放），CHANGELOG 前提错误 P1 以条目补齐修复。
- 回归锚：`ctest -R "test_data_source_providers|test_io_remote_validator"` 27/27（WP A 时）；WP C 后受影响模块既有套件（governance/probe/remote/wms/redact/http/parser 关键词、已构建 43 条）→ 43/43。

## 与开放 PR 的重叠

- `qgswmscapabilities.cpp`（#2863 清单）：capabilities redirect 站点照抄其 #2753 hunk（同根因 #2844）；其余 hunk（#2754/#2755/#2753）不与本 PR 改动区重叠，冲突按 take-theirs 收敛。
- `network_probe.cpp` / `offline_gate.*` / `cog_*.cpp`（#2864 清单）：read-only，未触碰；#2846 的接收阶段半边与 #2850 的脱敏由其所有。
- `mirror.cpp`（#2863 清单）：未触碰；其 index key 已是 credential-stripped 形态。

## 已知残留（如实声明）

- `docs/security/network-boundaries.md` 「Known residuals」：R1 policy-off 路径 check-then-fetch 再绑定窗口（guarded transport 有 DNS pinning）；R2 入口 1/2 的私网拒绝**无** `SICNU_ALLOW_PRIVATE_NETWORK` 逃生门（有意无条件，改变它是非目标）；R3 深度门在 DOM 构建后运行（界 consumer 遍历，不界 parser 内存）。
- P1-3 的端到端判别受 loopback-only 约束（公共目标不可本地服务）：修复以代码审查 + 契约守卫 case 保障，测试注释如实声明。

## Reviewer 指引

1. `docs/security/network-boundaries.md` 是行为契约总表（15 入口），逐条对照代码最省时。
2. 脱敏唯一性：`git grep -n -i -E 'redact|scrub|sanitize' -- src/geospatial/util src/geospatial/remote src/geospatial/probe src/io src/data/providers` —— URL 脱敏调用点均经 `sicnu::url::redact()` 或 `ResourceUri::display()`。
3. #2760 的政策语义变化（wire domain 被忽略）在 DECISIONS.md D-005 有完整推导与兼容性分析。

Generated-by: zcode agent track `security-network-and-credentials-202612`（非 Devin/非 CI）
