# REVIEW_LOG — outputs-mcp-http-sessions-auth-202612

三份独立审查的结论登记表。P0/P1 = 0、P2/P3 fixed or justified 是 Completion gate 9。
审查对象：`git diff 8251370945...HEAD`（3 提交，rebase 后）+ 主代理对每条发现的独立核实。
子代理均为只读；每条的处置由主代理实施并以 Phase 5 的本地命令为证。

## RV-1 · 子代理 #1 基线审计（Phase 0，只读）

- 范围：`McpServer` seam 与实例状态、桥实现要点、既有测试覆盖、开放 PR 交集。
- 结论：全文并入 BASELINE §2/§3/§1；无缺陷发现（事实性盘点）。判定"共享实例不安全"被 D-1 采纳；Phase 2 实测进一步否决了"回收池"（取消表生命周期，D-1 修订）。
- P0/P1：0。

## RV-2 · 子代理 #2 对抗安全审查（Phase 6，只读；9 个攻击面逐项核验）

审查覆盖：鉴权绕过形状（头拼写/大小写/重复/obs-fold/HTTP 1.0/chunked/各方法/各路径的校验顺序）、常量时间声明、令牌泄漏面（服务端/入口/客户端）、绑定守卫绕过、多会话路由与回收、每会话全新实例、非回环下的 Origin、入口、Pi 桥。**P0 = 0，P1 = 0。**

| id | 严重度 | 标题 | 处置 |
| --- | --- | --- | --- |
| RV2-F1 | P2 | `listen()` 重入在 "already listening" 拒绝前清空 `m_auth`：令牌文件被轮换/删除后再次调用，活跃的非回环监听器变为无鉴权；完整的轮换文件 = 热加载 | **fixed**（D-12）：容量校验 → isListening 拒绝 → 令牌载入局部变量 → 守卫 → bind → 成功后才提交；`test_mcp_http_bridge`"a second listen() never reloads or clears the token" |
| RV2-F2 | P2 | Pi 桥不校验令牌文件：内部 CR/LF/NUL 使 `fetch` 抛 `TypeError`，消息带完整 `Bearer <secret>`，流入工具错误与 `console.error` | **fixed**（D-10）：客户端在读取时施加与服务端相同的字节契约（可见 ASCII、≥16 字节），违反即 typed 配置错误、只含路径；r47 "the client applies the server's byte contract" |
| RV2-F3 | P2 | 主实例 `activateTransport()` 早于 `setServerSetup`，DataManager 输出中继从未接上 → 会话 1 与 2..N 能力不对称（基线既有缺陷） | **fixed**（D-13）：`setServerSetup` 末尾重跑 `activateTransport()`（`UniqueConnection` 幂等） |
| RV2-F4 | P3 | `--mcp-http-token-file ""` 静默关闭鉴权 | **fixed**（D-10）：空路径、set-but-empty 变量、双来源均为用法错误；`test_mcp_http_entry` 两条 e2e |
| RV2-F5 | P3 | 无每客户端会话上限：N 个崩溃的已鉴权客户端占满表直至回收 | **justified**（D-16）：D-7 设计后果，多会话需显式开启；记入 PR 后续项 |
| RV2-F6 | P3 | 非回环姿态：pre-auth 16 槽/30 s 连接 DoS、401 无节流 | **justified**（D-16）："开启网络访问"的加固项，记入 PR 后续项与 network-boundaries 章节 |
| RV2-N1 | NOTE | Origin-before-Auth 的 403/401 oracle（公开白名单，无秘密）；431/503 pre-auth 可达 | **justified**：无秘密泄漏；顺序为 D-3 既定（Origin 是规范 MUST 的首道防线） |
| RV2-N2 | NOTE | `setOptions` 在 listen 后对上限字段实时生效（仅进程内宿主） | **justified**：既有 API 语义（头文件 :95-96 写明 "options are read live"），入口不调用 |
| RV2-N3 | NOTE | 休眠主实例保留 TaskCenter 槽，孤儿任务的迟到进度逐帧 `transportRejected` | **justified**：仅日志噪声；一个实例有界 |

审查逐项 HOLDS 的面（不再重复）：鉴权门先于 `MCP-Protocol-Version`/Content-Length/chunked/方法路由/路径检查；重复头计数一致；`parseBearer` 不读秘密；`tokenMatches` 循环次数只由长度决定；服务端/入口零日志调用；`listen()` 单一 bind 路径、主机名不解析；会话路由全部精确查找；帧按发射实例路由；`dispatching` 标记保护在途会话；`session` 指针在 dispatch 后不再解引用；非主实例为桥子对象由 `~QObject` 回收；503 在铸造/建实例之前；`redirect: "error"` 使令牌不可被转发到重定向目标。

## RV-3 · 子代理 #3 Standards/Spec 审查（Phase 6，只读；两轴）

**Standards 轴：无文档化标准的硬性违反；下列均为 P3 判断项。Spec 轴：P0 = 0，P1 = 0。**

| id | 轴 | 严重度 | 标题 | 处置 |
| --- | --- | --- | --- | --- |
| RV3-S1 | Standards | P3 | 注册行落在 `src/app/CMakeLists.txt` 与 fixture 而非 GOAL 点名的 `src/agent/CMakeLists.txt`；HEAD 无 DECISIONS 条目 | **fixed**（D-15 + PR_BODY 写范围声明） |
| RV3-S2 | Standards | P3 | `test_mcp_http_auth` 在 Windows 整体不注册 | **justified**（D-16） |
| RV3-S3 | Standards | P3 | 注释矛盾：`:612` "Dispatch is fully synchronous" vs 嵌套事件循环注释 | **fixed**（D-11 重写该注释，陈述真实情形） |
| RV3-S4 | Standards | P3 | YAGNI：仅测试使用的 `setToken`；`Options::host` 入口从不设置（绑定地址两种表示） | **fixed**（D-10/D-12）：`setToken` 私有化、生产路径经 `installToken`；删除 `listen(const QString&)` 重载，`listen(port, error)` 用 `Options::host`，入口设置之 |
| RV3-S5 | Standards | P3 | 墙钟空闲记账；Windows ANSI 路径 API；预处理器缩进 | **fixed**（QElapsedTimer、列首 `#if`）/ **justified**（ANSI API，D-16） |
| RV3-S6 | Standards | P3 | 重复代码：`writeTokenFile` ×2、HTTP 辅助、`Authorization` 展开 ×2 | **justified**（D-16：测试文件自包含惯例；DELETE 头形状为 r45 桩断言的既有 wire） |
| RV3-S7 | Standards | P3 | HEAD 上 EVIDENCE/PR_BODY 为占位；WP A/B/C 同一提交 | **fixed**：EVIDENCE/PR_BODY 于 Phase 5 填全；提交分组记 D-9 |
| RV3-P1 | Spec | P2 | 服务端缺环境变量令牌来源（Mission / Autonomy #2 / #5 明文） | **fixed**（D-10）：`SICNU_MCP_HTTP_TOKEN` + 字节契约；`test_mcp_http_entry` env e2e（单来源、双来源拒绝、set-but-empty 拒绝、过短拒绝） |
| RV3-P2 | Spec | P2 | 跨会话重叠请求被中止而非隔离（WP B "互不串扰"） | **fixed**（D-11）：延迟处理 + 嵌套循环用例 |
| RV3-P3 | Spec | P3 | `listen()` 在 already-listening 守卫前重载/关闭鉴权 | **fixed**（同 RV2-F1） |
| RV3-P4 | Spec | P3 | 过期 id 的 GET/DELETE → 400 既有判定，多会话下不一致且未记录 | **justified**（D-14：逐字一致优先，记录于 DECISIONS） |
| RV3-P5 | Spec | P3 | network-boundaries "新增一节"被缩减为一行 + R4 | **fixed**：新增 "MCP HTTP transport (inbound listener — entry 16)" 章节（威胁模型 / 默认姿态 / 开启网络访问必做项），Track 列改为 track 名 |
| RV3-P6 | Spec | P3 | 门禁 2 "诊断包"子句未测；`sessions.cpp:348` 空断言 | **fixed**：`test_mcp_http_bridge` 新增 `redactText` 用例（Bearer 行与 `SICNU_MCP_HTTP_TOKEN=` 行均脱敏）；空断言删除，改为真实断言（满员时既有会话仍 200） |
| RV3-P7 | Spec | P3 | ADR §6 "same file contract" 言过其实（客户端只查非空） | **fixed**（D-10）：客户端施加同一契约；ADR §6 与 pi README 改写为实际行为 |
| RV3-P8 | Spec | P3 | `server()` 直接注入的宿主在孤儿替换后失去接线 | **justified**（D-16：入口已用钩子；头文件写明 fail-closed；仅桥自身测试使用该路径） |
| RV3-P9 | Spec | P3 | HEAD 上门禁 8/9 证据缺失 | **fixed**：Phase 5 填 EVIDENCE、本文件 |
| RV3-P10 | Spec | P3 | scope creep 未记录项（见 (b)） | **fixed**：`listen(QString)` 重载已删除（RV3-S4）；其余（`setServerSetup`、`Session::dispatching`、QHash、`kMaxHeaderBytes` 迁移）审查确认均有 DECISIONS 依据 |

主代理在审查之外自查发现并修复：原"非回环 + 令牌可绑"用例真实绑定 `0.0.0.0`（共享宿主上短暂暴露监听面），改为 RFC 5737/3849 文档地址验证守卫（D-16）。

## Gate 9 自检

`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 目标 0（Phase 5 实测记录于 EVIDENCE）。
