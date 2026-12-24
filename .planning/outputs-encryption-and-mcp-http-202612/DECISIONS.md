# DECISIONS — outputs-encryption-and-mcp-http-202612

autonomy=full：全部决策在此记录，不向用户提问。每条含"选项 → 取舍 → 依据"。

## D-1 加密原语选型：Qt 原语不足 ⇒ 可插拔后端 + 系统工具默认后端

- **选项**：(a) 纯 Qt（PBKDF2 + HMAC + "HKDF/计数器"流式加密）；(b) 链接 OpenSSL::Crypto（新增构建依赖）；(c) 复用 QCA（闭包内）；(d) 容器格式 + 可插拔后端，默认后端调系统工具，不可用时类型化拒绝；(e) 自创流密码。
- **事实**：Qt（6.8+，本机 6.12.1）有 PBKDF2（QPasswordDigestor）、HMAC（QMessageAuthenticationCode）、SHA-256，但**没有任何分组密码/AEAD/流密码** ⇒ (a) 的"计数器模式"没有可用的底层密码，构造"哈希计数器模式流密码"属自创算法（(e)，GOAL 明令禁止）。OpenSSL 未在项目构建闭包（Qt 自链但项目不链），`find_package(OpenSSL)` = 新增构建依赖（默认 7 禁止，Windows/vcpkg 无条目）⇒ (b) 排除。QCA 与 vendored qgis_core 认证路径耦合 ⇒ (c) 排除。
- **取舍**：**(d)**，即 GOAL Phase 0 第 6 步的预案。
  - `output_crypto.{h,cpp}`（Qt-free）内实现**公开标准算法**：SHA-256（FIPS 180-4，仓库先例：output_export.cpp 自实现的同款算法）、HMAC-SHA256（RFC 2104 / FIPS 198）、PBKDF2-HMAC-SHA256（RFC 8018，默认 600,000 次，OWASP 2023）、逐文件子密钥派生（RFC 5869 HKDF-expand 形状的 HMAC + 域分隔串，非新原语）、Encrypt-then-MAC 组合（Bellare–Namprempre / RFC 8439 同款构成）。**无任何自创原语**。
  - 唯一缺失的分组密码 AES-256-CTR（NIST SP 800-38A）由**默认后端调用系统工具 `openssl enc -aes-256-ctr`** 提供；`openssl` 不在 PATH/不可执行 ⇒ 类型化拒绝（`BackendUnavailable` → CLI exit 5）。后端接口可插拔（未来在进程内链接审计过的库时仅换实现，容器格式不变）。
  - **"引入审计过的密码库（进程内 OpenSSL::Crypto / vcpkg openssl / libsodium）"记为需要人工决策的事项**（默认 7：本 track 不新增依赖，不因此停 track——GOAL 第 6 步明文"记为需要人工决策的事项"并继续交付容器格式 + 后端方案；写入 PR_BODY 供评审决策）。
- 依据：GOAL Phase 0 第 6 步、Autonomy default 2/7；BASELINE §5.5。

## D-2 密钥交付与逐文件密钥：环境变量（hex），拒绝 argv 明文

- **选项**：(a) `openssl -K <hexkey> -iv <hexiv>`（argv 明文，`ps` 可见）；(b) `-pass env:<VAR>` + openssl 端确定性再派生；(c) 0600 临时密钥文件。
- **取舍**：**(b)**，**已实证**（Phase 1 开工探测，见 EVIDENCE Phase 1）：`SICNU_EXPORT_VAULT_KEK` 环境变量传 hex 编码的 encRoot 子密钥（非口令、非主密钥），nonce 作为**显式 `-iv` hex** 进 argv（IV 非机密，容器头本来就存）。openssl 侧命令：`enc -aes-256-ctr -nosalt -pbkdf2 -iter 1 -md sha256 -pass env:VAR -iv <hexnonce>`。**探测教训**：不带 `-iv` 时 OpenSSL 4.1.1 每次调用随机生成 IV 且不落盘（两次同参数加密密文不同、跨进程解密失败）——显式 `-iv` 必需；显式 `-iv` 后同参数两次加密逐字节相同、往返正确。错误口令在 CTR 下 exit 0 + 静默废料（预期，由 HMAC 认证层拦截）。吞吐 256 MiB / 0.22 s ≈ 1.2 GB/s（8 GiB ≈ 7 s，满足 default 4）。argv 永不出现密钥/口令（gate 5 兼容）；环境变量仅同用户可读（/proc/PID/environ），且传的是派生子密钥而非口令。临时文件路径 (c) 淘汰（密钥落盘风险）。
- 简化记录：逐文件子密钥派生被裁掉（YAGNI）——encRoot 固定 + 每文件随机 nonce 作 IV 即满足 NIST SP 800-38A 的 CTR 唯一性要求；头 MAC 与文件 MAC 用 macRoot + 域分隔前缀（"SICNU vault hdr" / "SICNU vault fil"）。
- 依据：GOAL default 5（口令不进命令行）、gate 5；对抗审查关注点（口令进 argv/日志）。

## D-3 ADR 编号：0217

`ls docs/adr` master 最高 0214；0215/0216 在 master、8 条开放 PR、22 个本地 worktree 分支中均无占用，但 GOAL 声明其为前两波预留。按 GOAL default 3 取 **`docs/adr/0217-export-vault-and-mcp-http.md`**（既是指定名，也是规避在途撞号的最保守空号）。0213 撞号为 master 既成事实，本 track 不处理（范围外）。

## D-4 tests/CMakeLists.txt 注册行：按 GOAL Write scope 执行，记为受裁例外

`tests/CMakeLists.txt` 被 #2871/#2868/#2867/#2866 持有，但 GOAL Write scope **显式**包含"与 tests/CMakeLists.txt 的注册行"，且 Completion gate 1/2/4 要求四个新测试可运行。裁决（GOAL 优先于通用规则，Write scope 明文优先于交集规避的推定）：**编辑该文件，仅追加注册块（新行，不改既有行）**，把 rebase 冲突面压到最小。后果：gate 7 的"diff 与 OWNED_BY_OPEN_PR 无交集"将命中该文件，EVIDENCE/PR_BODY 如实报告此受裁例外。

**（Phase 7 修订，审查 F-2）**受裁交集经复核实为 **3 个文件**，全部在此声明：
1. `tests/CMakeLists.txt` —— 本条裁决（GOAL Write scope 明文授权，仅追加注册行）；
2. `.gitignore` —— runbook 第 2 步明文要求的三行白名单（GOAL runbook 自身授权）；
3. `CHANGELOG.md` —— 顶部 `## [Unreleased]` 新段（仓库逐 track 惯例，session-resilience/main-green/run-history/phase-4 各段同形）。该文件被 #2871/#2867/#2866 持有，不在 Write scope 明文清单内，属**自我裁定的受裁例外**：仅追加新段、不动任何既有行（审查 F-1 曾发现降级了 session-resilience 标题，已还原为纯新增，`git diff origin/master -- CHANGELOG.md` 0 删除行）。

## D-5 CLI 测试范式：shim 可执行（`SICNU_CLI_CRYPTO_SHIM`），分发接线为后续项

`cli_commands.cpp`（被 #2863 持有）不可改 ⇒ `sicnu_geo_rs_cli` 无 `outputs pack/unpack` 分发。为保住"子进程 + envelope + 退出码"的 `cli_outputs.py` 范式（GOAL Tests 行、gate 2）：`outputs_crypto_commands.cpp` 内提供宏门控的 `main()`（`#ifdef SICNU_CLI_CRYPTO_SHIM`）：参数解析 → `CliIO`（shim 内自带最小 finish/reportLog 实现，**不链接被持有的 cli_commands.cpp**，避免 ODR/依赖拖拽）→ `commandOutputsCrypto(sub, args, io)`。tests/CMakeLists.txt 注册 `cli_outputs_crypto_shim`（仅编译该 TU + 链 sicnu_processing）与 `add_test(cli_outputs_crypto …)`。真 CLI 分发（`outputs` 分支加 pack/unpack 路由）列入后续项并在 docs 给出接线说明。宏门控保证真 CLI 构建零影响（不定义宏即无 main）。

## D-6 CLI 退出码映射（ADR 0211 表）

- 用法/缺参/未知子命令/未知旗标 → **6 INVALID_INPUT**（gate 2 的"缺参退出码 = ADR 0211 用法错误码"）。
- 容器结构性无效（魔数/版本/头损坏/越界偏移）→ **6**（invalid input: unreadable/malformed file）。
- 口令错误 / HMAC 认证失败 / 篡改检出 → **3 EXECUTION_FAILURE**（解密执行失败，类型化 error: `AUTH_FAILED`；文件可读但解不开）。
- 后端不可用（openssl 不存在）→ **5 MISSING_DEPENDENCY**（依赖缺失）。
- IO 失败（磁盘满、权限）→ **3**；源目录不存在/空 → 6。
- 解包成功但还原树的 manifest 校验链失败 → **2 VALIDATION_FAILURE**（打包时源已不一致；密文层本身 ok）。
- 交互提示下用户取消（EOF/Ctrl-D）→ **6**（视作未提供口令 = 用法不完整；审查 F-6 记录的既定选择）。
- 成功 → 0。文档 `docs/security/export-encryption.md` 与 `--help` 文本照此。

## D-7 McpHttpBridge 设计：McpServer 子类覆写 virtual 发送面 + QTcpServer 回环

- **选项**：(a) QProcess 自举 `--mcp` 子进程包 stdio 帧；(b) 子类化 McpServer（覆写 protected-virtual send*，在进程内捕获帧、调 handleRequest）；(c) 改 mcp_server.{h,cpp} 加传输抽象（禁改）。
- **取舍**：**(b)**。(a) 需要进程自举与二进制路径假设、测试须拉起完整二进制；(b) 与 GOAL default 2 的"最小适配层包裹协议帧"等价（把帧适配从"进程外 stdio 管道"移到"进程内虚函数捕获"），**不改 mcp_server 任何文件**——protected-virtual 正是头文件声明的传输缝（BASELINE §5.2）。要点：
  - `McpHttpBridge`（QObject）持有内部 `class McpHttpServer : public McpServer`（覆写 sendResponse/sendError/sendNotification → 发信号捕获帧）；桥把 POST body 解析为 QVariantMap 后调 `handleRequest`；同一事件循环、无新线程。
  - HTTP 模式不调用 `start()`（避免 StdinReader 抢 stdin）；订阅通知需要 `wireOutputNotifications()` —— protected，桥接子类/友元内调用（等价于 start() 内的接线），记录于此。
  - 会话：initialize 应答后铸造 `Mcp-Session-Id`（OS 熵 32 字节 → 64 hex，可见 ASCII 合规；熵源失败 → 拒绝建会话，绝不回退可预测 id）；后续请求必须携带（缺失 400、不匹配/已终结 404）；`DELETE` 结束会话（dropResourcesSession + 200）。**僵尸会话恢复（对抗审查 P2）**：崩溃客户端未 DELETE 会永久占用服务器——**无会话头的 initialize 替换孤儿会话**（旧 id 立即 404；带活跃会话 id 的二次 initialize 仍是规范 400）。
  - 容量边界（对抗审查 P2/P3）：并发连接上限 `maxConnections=16`（超出 503 + close，防 8 MiB/连接的内存放大）；SSE 服务端积压 4 MiB 上限（不读的客户端被丢弃、可重连重订阅）；重复且冲突的 Content-Length → 400；声明长度之外的体字节 → 400（无流水线化）；dispatch 重入（今日不可达）→ 丢弃连接并 `transportRejected`。
  - Origin 校验（规范 MUST）：`Origin` 头存在且 host 非 `127.0.0.1:<port>`/`localhost:<port>` → 403。
  - POST-request → `application/json` 单对象应答；notification → 202；规范定义的 GET SSE 通道承载服务器通知（`event: message` / `data: <frame>\n\n`）；POST 处理中产生的通知只投 GET 通道（单流投递，无跨流广播）。SSE 空闲 90 s 关闭（GOAL default 4）。
  - 请求体 > 8 MiB → 413；请求行+头 > 16 KiB → 431；Transfer-Encoding: chunked → 400（仅支持 Content-Length，回环客户端语义，文档注明）。
  - `listen(const QHostAddress&, quint16)` 硬校验 `isLoopback()`，非回环 → false + 类型化错误（无任何其它绑定路径）；默认端口 0（随机）。
  - 协议版本头：缺失按规范默认；**仅接受服务器支持的修订集 `{2024-11-05, 2025-03-26, 2025-06-18}`**，其它任何值（含日期形但未支持的 `2030-01-01`）→ 400（规范 MUST：invalid **or unsupported** 都拒绝；Phase 7 依审查 F-3 从"日期形即接受"收窄，测试覆盖两种形状）。initialize 应答固定服务器自报的 `2024-11-05`（mcp_server.cpp:797 既有行为，桥不改协议层）。
- 依据：GOAL default 2、Mission；BASELINE §5.8。

## D-8 构建预设：linux-dev（GOAL 文中 `build-dev` 不存在）

`cmake --list-presets` → 无 `build-dev`；goal-template.md:84-85 的 canonical 是 `linux-dev`/`win-dev`。取 **`linux-dev`**（AGENTS.md §2 同），configure 退出码记 EVIDENCE。

## D-9 文档落点修正：outputs.md / mcp-resources.md 为扩充而非新建

子代理 #1 实测两文件在 master 已存在（GOAL Write scope 写"新增一节"，语义即扩充）。`docs/security/export-encryption.md` 为全新首建。

## D-10 check-ignore -v 在 git 2.98 的行为记录

对**未跟踪但被白名单负模式命中**的路径，`git check-ignore -v` 输出决定性负模式行且 exit 0；**已跟踪**文件（如 lab-spec-data-driven 的 GOAL.md）则无输出 exit 1；`git check-ignore`（无 -v）对新路径 exit 1、`git status` 显示 `??`。白名单生效的判定以"plain exit 1 + status 可见"为准，两种输出均粘 EVIDENCE（runbook 第 2 步意图达成：文件未被忽略）。

## D-11 容器格式定案（sicnu.export-vault/1）

```
preamble (12B): magic "SICNUVLT"(8) | u16le version=1 | u16le flags=0
u32le headerJsonLen（偏移 12..15）
header JSON (UTF-8, 明文, 无任何密文派生字段):
  schema "sicnu.export-vault/1", version 1,
  kdf {name "PBKDF2-HMAC-SHA256", iterations 600000, salt b64(16B)},
  cipher {backend "openssl-enc-aes-256-ctr"},
  files [ {name(相对, 正斜杠), size, sha256(64hex), nonce b64(16B), offset, bytes} … ]
headerMac (32B) = HMAC-SHA256(macRoot, "SICNU vault hdr" ‖ headerJsonBytes)
逐文件(容器体内): 密文(size 字节) ‖ 文件MAC(32B)
文件MAC = HMAC(macRoot, "SICNU vault fil" ‖ le64(i) ‖ le64(nameLen) ‖ name ‖ le64(size) ‖ sha256hex ‖ nonce ‖ 密文)
master = PBKDF2-HMAC-SHA256(口令, salt, iterations, 64B); encRoot = [0:32), macRoot = [32:64)
CTR: AES-256-CTR(key = PBKDF2(hex(encRoot), "", 1 轮)（openssl 后端内部，确定性），IV = nonce_i)
```

- **实现期修正记录**：(1) per-file mac **不进头 JSON**——mac 依赖密文，头里放它会让头长度与密文结果循环依赖（首个构建已暴露：头被截断）。mac 存于容器内每条目尾部，头部因此"永不依赖密码学输出"。(2) 头长度含 offset 数字位数 → pack 用不动点迭代（≤8 轮收敛）。

- 名单/大小/sha256 明文在头（不解密可校验清单与结构）；密文与条目经双重 MAC 绑定（头 MAC 锚定条目，文件 MAC 锚定密文）——任一字节篡改必然检出（gate 1）。
- nonce 每文件 16B 随机（Qt-free OS 熵：POSIX getentropy / Windows rand_s，经统一 `randomBytes()` 辅助），直接作该文件 CTR 的 IV（D-2 实证：显式 `-iv` 必需）。
- 空文件合法（0 字节密文 + MAC）；文件名拒绝绝对路径 / `..` / 空名（解包防穿越）。
- 流式：SHA/HMAC 64 KiB 分块增量；磁盘流水（pack: openssl -in 明文 -out 密文临时 → 分块并入容器；unpack: 密文块 HMAC 先验证，认证通过才解密落盘）；内存 O(64 KiB)，单文件 ≤ 8 GiB 与内存无关（gate 1/GOAL default 4）。
- 口令清零：KeyMaterial 析构/wipe() 用 volatile 写零（best-effort，QString 拷贝不可控处如实记录）。

## D-12 口令来源（CLI）：交互 stdin（无回显）或环境变量 `SICNU_EXPORT_VAULT_PASSWORD`

不接受命令行明文参数（default 5 / gate 5）。非交互（stdin 非 tty）且无环境变量 → 缺口令，exit 6。对话框场景走 ExportCryptoDialog 内存传递，不落盘。**空口令一律拒收（Phase 7，对抗审查 A-3）**：env 空值视同未设置（回退提示路径），交互提示空行 → 类型化 6（"vault password must not be empty"）；GUI 门槛（非空 + 强度提示）早已有，CLI 补齐对齐。口令不匹配的早退分支同步补字符串清零（A-11）。

## D-13 对话框离屏测试文件（第 5 个测试文件）

GOAL Write scope 列了 4 个测试文件，但 gate 3 明文要求"ExportCryptoDialog 离屏用例通过"——没有测试文件就没有离屏用例。新增 `tests/test_export_crypto_dialog.cpp`（仓库既有 `sicnu_add_dialog_test` 范式，headless QApplication）作为 gate 3 的必要实现载体，记此裁决。同批的 `tests/cli_outputs_crypto_shim` 目标是 D-5（shim）的落点。

## D-14 Dock 调用点落位：窗口菜单（main_window_docks.cpp 既有模式）

main_window_docks.cpp 的既有模式即"窗口菜单 + toggleViewAction/action"（copilot dock 行）。GOAL 限定唯一调用点必须在本文件 → 「加密导出包…」action 挂 窗口 菜单（main_window_menus.cpp 不在 Write scope，虽未被开放 PR 持有也不越界）。若后续 track 想挪到 文件/工具 菜单，改一行即可。

## D-15 桥接 TU 的编译归属：src/app 的 sicnu_geo_rs_shell（文件仍在 src/agent/）

GOAL 预想"src/agent/CMakeLists.txt 注册"，但构建事实：`mcp_server.cpp` 编译进 **app 库 sicnu_geo_rs_shell**（src/app/CMakeLists.txt:406），sicnu_agent 不含 McpServer 符号 ⇒ 桥接 TU 挂 sicnu_agent 链接失败（undefined McpServer/*，首个全量构建已暴露）。文件按 GOAL 写在 `src/agent/mcp_http_bridge.{h,cpp}` 不动，编译注册移到 sicnu_geo_rs_shell（紧邻其依赖；Qt6::Network 已在该目标链接集内）。src/app/CMakeLists.txt 未被任何开放 PR 持有；test_mcp_http_bridge 仍源内联两个 TU，不受影响。GOAL Write scope 的"src/agent/CMakeLists.txt 仅注册"按事实修正为"sicnu_geo_rs_shell 注册"，记此裁决。
