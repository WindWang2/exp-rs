# DECISIONS — security-network-and-credentials-202612

Autonomy=full：所有"选项 vs 取定默认"记录于此，不询问用户。

## D-001 处置表 12 行的构成（Phase 0）

- **观察**：GOAL 三组共列出 11 条实施 issue（3+5+3），而"认领 12 条/处置表 12 行"出现于多处；第 12 条为 #2847，GOAL 同时明示"#2847 归 04"且列入 read-only。
- **取定**：处置表 12 行 = 11 条本 track 实施 + #2847（状态 `deferred-track-04`）。满足 gate 6"12 行、每行恰一状态、open=0"。

## D-002 开放 PR 认领核验结论（Phase 0 第 3 步）

- 12 条 issue 逐条 `gh issue view`：全部 OPEN、无任何 PR/issue 认领标记；#2863 文件清单 56 项、#2864 15 项，与 11 条实施 issue 的修复文件无一整体重叠。
- #2864 PR 正文明确暂缓 "#2845–#2848 响应字节上限/流式化" → #2777x 簇（#2778/#2779/#2846）无冲突。
- GOAL 的 Current-state 表把 #2843/#2845/#2848 列为"已被认领"，与 #2864 实际正文（明确暂缓）不符；这三条不在本 track 清单内，维持无人认领状态，不影响本 track。
- **无开放 PR 覆盖本 Mission ≥ 50%** → 不触发停止条款。

## D-003 #2844 与 #2753 的同址关系

- #2844 正文自注"与同址 EN-19-F06 同根因，合并时以本条为准"；EN-19-F06 = #2753，已由 #2863 修复 **capabilities 单个汇点**（effectivePort+sameOrigin 内联 idiom）。
- **取定**：本 track 在 `qgswmscapabilities.cpp` 照抄 #2863 的 hunk（文本一致 → rebase 收敛或 take-theirs）；#2844 剩余汇点（qgswmsprovider.cpp 的 identify :4122-4134、gettile :4952-4957 与 retry :5165、legend startUrl）按同一 idiom 修复；getmap cache 汇点（:4702-4711）无认证重注入，不需改。

## D-004 #2760 的修复点在 src/agent_ops 而非 src/agent/autonomy

- GOAL Write scope 写 `src/agent/autonomy/**`，但 issue 引用缺陷现场为 `src/agent_ops/operations_coordinator.cpp:78-93`。src/agent_ops 不在 read-only 清单。
- **取定**：修改 `operations_coordinator.{h,cpp}`（gate + RecoveryContext 两处）；`src/agent/autonomy/**` 不改（holder/decision API 已满足需要）。

## D-005 #2760 policy 解析顺序与 domain 取值

- **约束**：既有测试显式注入 `deps.autonomyPolicy=restrictiveL0()`（test_agent_ops_core.cpp:300,1846）必须继续生效；生产装配从不设置该字段（= 默认构造值/researchDefaultPolicy）。
- **取定**：字段"未设置"判定 = `!hasLevel && !hasMaxLevel && mode.empty() && overrides.empty() && source.empty()`（与默认构造逐字段等价；无 operator== 亦可判定）；未设置 → `AutonomyPolicyHolder::effectivePolicy({})`（course 层，已装教学策略生效）；显式设置 → 按注入值（宿主可信 seam，与 approvalClock 注释同一信任模型）。
- **domain**：ops 通道无受信 lab 绑定（无 labId 字段），wire domain 一律忽略，门内固定宿主可信 `"research"`（对齐 harness `decideToolExecutionImpl` 的"不可信调用方留在 research 面"惯例）。学生经 ops 通道的执行拒绝由已装 course 策略的 level/mode 上限达成。wire=lab 的旧行为（rule2 拒绝）随 wire 忽略而消失——该行为本就是 issue 指认的伪防线（改 claim research 即绕过）。
- **labspec 层**：ops 请求不带受信 labId，labspec 层在此通道不可达；course 层承载教学限制。备选（给 OpsRunRequest 增加宿主注入 labId）属新接口面，超出最小修复，不做。

## D-006 #2846 的实现缝与 network_probe.cpp 的 deferred 边界

- **约束**：network_probe.cpp 在 #2864 清单 → read-only/deferred；接收阶段字节上限（blockingGet 全量缓冲）无法在该文件外修复。
- **取定**：在 `remote_map_capabilities_parser.{h,cpp}`（本 track write scope）实现 parse 侧三重门：body ≤ 8 MiB、prolog 无 DOCTYPE/ENTITY（防实体爆炸）、DOM 深度 ≤ 64；`network_probe.cpp` 的接收阶段上限标 `deferred-owned-by-2864`（处置表注记）。`remote_map_uri.h` 无需改动（常量放 parser 头文件）。

## D-007 脱敏助手形态

- **取定**：`sicnu::url::redact()` = `ResourceUri::parse(value).display()` 的薄委托（新文件 url_redaction.{h,cpp}，Qt-free，进既有 geospatial util 目标）。不复制 redactQuery/redactUserinfo（source of truth 保持在 resource_uri.cpp，#2864 的 cog 修复同源）。
- sourceKey/canonicalSource 持久化统一走 redact()（display 形态对签名 query 值 → `***`，两个 presigned URL 的 redact 形态相同 → 治理去重语义保留）。备选 `remoteIdentityUrlBasis`（drop 键+host 小写）不取：其文件不在 write scope 且会改变 sourceKey 形态语义。

## D-008 #2778 的传输 API

- **取定**：`CPLHTTPFetchEx`（/usr/include/cpl_http.h:89，GDAL 3.13.4）+ `CPLHTTPFetchWriteFunc` 写回调，累计 ≥ budget 时截到 budget 并返回 0 中止（curl 语义 abort）。恰等于 budget 记 truncated（保持既有"exactly-budget = truncated"头契约）。Content-Length 预检不经 CPL（无 header 回调面），接收阶段计量等价满足内存上界；文件头注释明示 MAX_FILE_SIZE 不可靠，故保留其传参但以写回调为硬边界。进程私网 hook（CPLHTTPSetFetchCallback）位于同链（thread-local stack → 进程回调），Ex 变体不绕过。

## D-009 新增头文件与重复 idiom

- sameOrigin/effectivePort idiom 在 `qgswmscapabilities.cpp`（照抄 #2863 内联形态）与 `qgswmsprovider.cpp`（同 idiom 文件内 static）各一份，不新建共享头（write scope 未列 `src/providers/wms/qgswms*.h` 新文件；文本重复 ~15 行换取 rebase 安全）。
- gdal provider 的 unwrap 助手为文件内 anonymous namespace 函数（isNetworkRasterSource 同模式）。

## D-010 #2779 的超限信号路径

- `setReadBufferSize(8 MiB)` 使 Qt 停止读取（内存上界），但超限时 reply 可能永不 finished → 以 `capabilitiesReplyProgress`（bytesReceived > cap → abort + 成员标志）作为主动信号；finished 错误分支按标志输出 typed "capabilities response exceeds … limit" 消息；成功分支 Content-Length 预检同样 typed 拒绝。错误响应分支（text/plain readAll :2774）受同一 read buffer 上界约束。

## D-011 不修复项（scope 外）

- WMS getmap/legend 图片响应 readAll（qgswmsprovider.cpp:4731,5336）属 #2845（无人认领、非本 track 清单）→ 不动，记 docs。
- `asset_query.cpp:485-489`（STAC href 进 query record）属 #2863 文件 → deferred-owned-by-2863。
- `governance_store.cpp`/`workspace_catalog.cpp` 的 SQLite 列读回（LIKE-search/projection/display）消费的是 workspace_service 写入的行值，写入侧脱敏后自然收敛，不改读侧。
- 历史 SQLite/项目内已存凭据：不做迁移（autonomy default 2），文档给检测/清理命令。

## D-012 #2780 的第二处站点（calculateWmtsTimeDimensionValue）与测试范围

- 两处同形修复（addWmstParameters :1363 与 calculateWmtsTimeDimensionValue :1456）均已加 size 守卫。
- 回归测试走 addWmstParameters 全链路（内存 capabilities + loopback GetMap 捕获请求）；第二处位于 WMTS tile 路径（需完整 WMTS tile layer 夹具），由同一守卫模式覆盖，测试范围记 PR_BODY。复现成本与该守卫的对称性使单一端到端用例满足"每条 issue 至少一个失败→通过用例"。

## D-013 #2779 修复落在 qgswmscapabilities.cpp + 头文件

- GOAL Write scope 把 #2779 映射到 qgswmsprovider.cpp，但 issue 正文的现场是 qgswmscapabilities.cpp:2760,2774（QgsWmsCapabilitiesDownload 是 capabilities 下载的唯一实现，provider 文件里没有该路径）——GOAL 的文件映射是笔误。按 autonomy default 1（"各 issue 的验收以其正文为准"）在 capabilities 文件修复。
- 进度标志需要 `bool mResponseTooLarge` 成员 → 触及 qgswmscapabilities.h（同模块头文件；两文件都在 #2863 清单内 → rebase 冲突按 take-theirs/合并处理，见 D-003）。

## D-014 CHANGELOG 形态

- 仓库根没有 CHANGELOG.md（历史 track 亦无）；WP D 的 "CHANGELOG" 交付物落为 PR_BODY.md 的结构化变更清单（按 issue 分组的 Summary/改动文件/验证）。

## D-015 red→green 协议的执行形态

- #2790/#2791/#2760：标准顺序（红→修复→绿）。#2760 的红由后台构建（未修复源码）产生。
- WP B/C 的八条：因共享构建队列（sicnu_agent_ops 链触发 qgis_core 全量编译，~1716 步，多 track 并发 -j2），实现先于测试构建落盘；red 证据用一次集中 sweep 产生：`git stash push`（8 个修复源文件）→ 构建全部新测试二进制 → 跑红 → `stash pop` → 重建 → 跑绿。这保证每条 issue 都有真实的失败→通过迁移记录，只是红/绿的构建批次合并。
- #2778 的 red 依赖 issue 正文断言"CPL MAX_FILE_SIZE 对 plain-200 不可靠"；若本机 GDAL 3.13.4 恰好强制了 MAX_FILE_SIZE，则 red 不成立 → 按 autonomy default 2 记录最小复现尝试与 `not-reproduced (on this GDAL)` 标注，修复保留为纵深防御，PR_BODY 如实声明。

## D-012（补充）#2780 回归测试的最终形态

- 全栈形态定型：内存 capabilities（占位符替换后经 parseResponse 注入 loopback
  地址——替换必须发生在 parseResponse 输入上，QDomDocument 侧替换不生效，这是
  首轮 0 连接假象的根因）+ CapturingMapServer（随机端口，捕获首个 GET 查询并回
  1×1 PNG）+ **主线程** `provider.block()`。draw() 对主线程只是 QgsDebugError
  警告（qgswmsprovider.cpp:858），且 QgsWmsProvider 无
  QGIS_PROTECT_QOBJECT_THREAD_ACCESS 守卫；handler 的嵌套事件循环
  （ExcludeUserInputEvents 不屏蔽 socket 事件）服务 loopback，无需工作线程与
  自旋等待。RED = master 代码 SIGABRT（`QList<QString>::at` qlist.h:522 断言）。
- TIME 断言经 QUrl 正规解析 + `QUrl::fromPercentEncoding` 还原（QUrlQuery 把
  输入 query 当已解码形态，`%3A` 不会被 queryItemValue 还原）。

## D-016 WP B/C 提交拆分的物理形态

- 三份文件（qgswmscapabilities.cpp、qgswmsprovider.cpp、tests/CMakeLists.txt）
  同时承载 B 与 C 的 hunk。拆分方式：B 提交用内容标记过滤 hunk（git apply
  --cached）；qgswmscapabilities.cpp 因 #2779 字节上限与 #2844 same-origin
  守卫同函数交错、无法按 hunk 拆开 → **该文件整文件随 WP B**（含 capabilities
  站点 same-origin 守卫）；provider 侧 4 处守卫与 #2844 回归测试仍随 WP C。
  两个提交各自可构建并各过其 gate 正则（B: 9/9；C: 4/4 + B 复跑 9/9）。
  PR 级别的 issue→WP 归组不受影响，PR_BODY 变更清单按文件如实标注。

## D-017（Phase 6 规范评审 P1/P2 修订）

- **P1-1 CHANGELOG 前提纠错**：D-014 断言"仓库根没有 CHANGELOG.md"是错的——
  origin/master 有 tracked CHANGELOG.md（2502 行，各 track 以前置
  `## [Unreleased] - <track>` 块收录）。已按 sibling 格式前置本 track 块
  （37 行：11 条修复 + #2847 转移 + docs/security 契约 + 回归套件）。
- **P2-2 D-005 谓词漂移声明**：shipped 代码（operations_coordinator.cpp
  effectiveOpsAutonomyPolicy）按字段逐项对比 `researchDefaultPolicy()`
  判定"未修改默认"，而非 D-005 草案的全空字段谓词 —— shipped 形态才正确
  （`Dependencies::autonomyPolicy` 默认即 researchDefaultPolicy()，全空谓词
  会把它误判为"显式设置"）。以代码注释为准，D-005 记录为被取代。
  同理 PLAN WP-A 的 wrapper 前缀清单（/vs7z/ /vsirar/）被 shipped 集合
  （/vsizip/ /vsitar/ /vsigzip/ /vsirangecache/，与 isNetworkRasterSource
  一致）取代。
- **P2-4 PR_BODY 措辞**：公网字面量补充 RFC 2606 example.com（纯字符串、
  无拨号） alongside RFC 5737 TEST-NET。

## D-018 对抗评审 P1 的处置取舍（Phase 6）

- **P1-1/P1-2（SSRF 门绕过）**：修复方向 = unwrap 语义扩展（option-form 剥
  `url=` 参数、深度穷尽 → fail-closed 拒绝），不新增配置面；`/vsicurl?` 同时
  进 `isNetworkRasterSource`（offline 门/deferral 同步覆盖）。offline_gate.cpp
  （#2864 只读）的 `isRemoteTarget` 未动 —— resolve() 的 offline 拒绝经
  `|| isNetworkRasterSource(...)` 旁路已覆盖。
- **P1-3（双重包装回归）**：修复 = 剔除 `/vsirangecache/` 的外层重组装记录
  （guarded path 的 safe.path 自带该包装）。可判别性限制如实声明：公共目标
  不能在 loopback-only 宿主服务、loopback 目标被（更先执行的）私网拒绝遮蔽
  —— 测试落为契约守卫，端到端判别残留记 docs R 节。
- **P1-4（锚点漂移）**：三站点统一锚"原始 authority"：capabilities 用
  `mBaseUrl`（既有成员）；identify 用 `QNetworkRequest::User` 属性携带并跨跳
  传播（与 TileUrl 传播同惯用法，不加类成员）；tile hop 用在 scope 内的
  `TileUrl` 属性（空则回落 reply url —— 初次请求恒设该属性，回落仅为健壮性）。
  两跳链红证据 = 攻击者第二跳 Authorization 回放，修复后 0 凭据。
- **P2-5**：needle 按各自长度比较（修复保留为纵深防御正确性）；行为化显红
  被 Qt 拒绝畸形 XML 遮蔽 —— 测试记为契约钉，不虚构 red。
- **P2-6/7/9**：均不扩代码面 —— 深度门语义/DNS 表述/逃生门缺口走
  docs/security/network-boundaries.md 修订 + residuals R1–R3；私网拒绝保持
  无条件（#2790 的 contract 本意），不给入口 1/2 加开关（非本 track 目标）。
