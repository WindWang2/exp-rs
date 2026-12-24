# EVIDENCE — outputs-encryption-and-mcp-http-202612

政策：每条能力断言映射到本地命令 + 退出码，或显式标注 not-executed。不读取任何 CI/PR 检查状态。

## Phase 0（2026-12-25）

### 基线与远端

- `git fetch origin --prune` → exit 0。
- `git rev-parse origin/master` → `8de0c23f442541b1599363d40c254c8ed5978e65`；`git log --oneline 8de0c23f44..origin/master` → 空（无漂移）。
- `gh auth status` → Logged in (WindWang2, keyring), exit 0。未执行任何 `gh run` / `gh pr checks` / 检查状态读取（硬规则）。
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → exit 0；8 条 PR，并集 335 文件；相关交集见 BASELINE §3。

### 缺口复核（子代理 #1 全部复跑，exit 1 = 0 文件）

- `git grep -l -i -E 'encrypt|cipher|aes|ChaCha' origin/master -- src/processing/framework/output_export.cpp src/processing/framework/output_export.h src/cli/outputs_commands.cpp` → 0 文件。
- `git grep -l -i -E 'streamable|--mcp-http|mcp_http|McpHttp|QHttpServer' origin/master -- src/agent src/cli` → 0 文件。
- `git grep -l QTcpServer origin/master -- src` → 0 文件。
- 修正记录：GOAL 现状表"`QMessageAuthenticationCode` 在 export_manifest.cpp 等"实为 `QCryptographicHash` 用法；仓库 HMAC 用法为 0（BASELINE §5.4）。不影响 Mission（缺口结论成立）。

### 加密原语与 Qt（宿主实测）

- `qmake6 -query QT_VERSION` → 6.12.1；`/usr/include/qt6/QtNetwork/QPasswordDigestor` 存在；QHttpServer 头/包不存在。
- 项目 CMake/vcpkg.json OpenSSL 显式引用 0 条；Qt 缓存 `QT_FEATURE_openssl_linked=ON`；系统 OpenSSL 4.1.1 头存在但未入构建闭包。
- `output_export.cpp:243-380` 自实现 SHA-256（仓库先例）。

### worktree / 白名单自检（runbook 1-2）

- `git worktree add ../exp-rs-outputs-encryption-and-mcp-http-202612 -b zcode/outputs-encryption-and-mcp-http-202612 origin/master` → exit 0。
- `.gitignore` 追加三行白名单（lab-spec-data-driven 三行模式）。
- `git check-ignore -v .planning/outputs-encryption-and-mcp-http-202612/GOAL.md` → 输出 `.gitignore:983:!.planning/outputs-encryption-and-mcp-http-202612/*.md  .planning/outputs-encryption-and-mcp-http-202612/GOAL.md`，exit 0（git 2.98 对未跟踪路径打印决定性负模式——见 DECISIONS D-10）。
- `git check-ignore .planning/outputs-encryption-and-mcp-http-202612/GOAL.md`（无 -v）→ 无输出，**exit 1**（未被忽略 ✓）；`git status --porcelain` → `?? .planning/outputs-encryption-and-mcp-http-202612/`（可见 ✓）。对照已跟踪文件 `git check-ignore -v .planning/lab-spec-data-driven/GOAL.md` → 无输出 exit 1（ tracked 文件行为）。白名单生效判定成立。
- 首次 commit：`c75f5331ff chore(planning): track branch + GOAL.md archive …`（含 .gitignore + GOAL.md）。

### 不可判定词自检（gate 9 预核验）

- `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-encryption-and-mcp-http-202612/GOAL.md | grep -vc "grep -E"` → **0** ✓

### 预算记账（Phase 0）

- 时间戳：2026-12-25；工具调用 ≈ 20；触及文件：.gitignore + .planning/*（6 个规划文件）；子代理 #1（read-only，45 次工具调用）。
- 包线 22M tokens：正常范围内。

## OUT_OF_SCOPE（发现记录）

- CLI 分发接线（cli_commands.cpp，#2863）、入口接线（main.cpp --mcp-http，#2870）。
- Pi 桥接 MCP HTTP 客户端（→ 05 track）。
- 网络传输鉴权/多会话（回环单会话之外的形态）。
- 进程内审计密码库引入（DECISIONS D-1 人工决策项）。
- docs/adr/0213 撞号既成事实（master 既有，不处理）。
- tests/CMakeLists.txt 受裁交集（DECISIONS D-4；gate 7 如实报告）。

## Phase 1（WP A — OutputCrypto）

### 后端实证（DECISIONS D-2 探测，2026-12-25）

- `openssl version` → OpenSSL 4.1.1；`enc -aes-256-ctr -nosalt -pbkdf2 -iter 1 -md sha256 -pass env:VAR` + 显式 `-iv` → 往返 exit 0、同参数两次加密逐字节相同；**不带 `-iv` 时 IV 随机且不落盘**（两次密文不同、跨进程解密失败）——显式 `-iv` 必需，nonce 即 IV。
- 错误口令解密 exit 0 + 静默废料（CTR 无内建完整性）→ 由 HMAC 认证层拦截（EtM 设计成立）。
- 吞吐：256 MiB / 0.22 s ≈ 1.2 GB/s（8 GiB ≈ 7 s）。

### 构建

- `cmake --preset linux-dev` → exit 0（首次 configure 39.6 s；警告为既有 SQLite/ author warnings，非本 track 引入）。
- `cmake --build --preset linux-dev --target test_output_crypto` → exit 0（最终态；中间红均为 TDD 循环内诊断，见下）。

### TDD 循环记录（红→绿）

1. SHA-256 向量：百万 'a' 期望串**测试侧写错**（把 FIPS 另一条 448-bit 向量的尾串接错）；Python hashlib 真值 `cdc76e5c…c7112cd0` 与实现输出一致 → 改测试。其余 3 条向量一次通过。
2. PBKDF2 向量：40 字节向量的期望串**测试侧写错**；Python `hashlib.pbkdf2_hmac` 真值与实现输出一致 → 改测试。c=1/2/4096 与多块路径通过。
3. HMAC RFC 4231（case 1/2/6 + 流式分片）一次通过（midstate 缓存实现）。
4. 容器布局错位：实现侧 `kPreambleBytes=16` 与实际布局 12+4 不一致（读端取到 JSON 首字节当长度）→ 修常量。
5. base64 解码不容忍第二个 `=`（mac/salt 全部解码失败 → BAD_HEADER）→ 重写解码器（dataChars 计数）。
6. 头 JSON 长度循环依赖：offset 数字进位改变头长，首个 pack 用第一轮长度写前缀 → 头截断；且 mac 依赖密文 → **格式修正：mac 移出 JSON、入容器条目尾部；offsets 不动点迭代（≤8 轮）**（DECISIONS D-11 已更新）。
7. `readHeader` 未把解析结果拷给 out 参 → 修。
8. structure 测试截断量 100B 落入头区（小容器）→ 改 30B 只截条目区。
9. 测试硬编码 size 34 → 实际 36 → 改 strlen。
10. SecureBytes move 测试在 wipe 后 move（donor 已空）→ 改测试逻辑。

### 终态门禁（gate 1）

- `cd .build/linux-dev && QT_QPA_PLATFORM=offscreen ctest -R "test_output_crypto" -j1` → **100% tests passed out of 16**（exit 0）。覆盖：FIPS 180-4 / RFC 4231 / RFC 8018 发布向量、往返（混合树+嵌套+空文件+UTF-8 名）、错误口令 typed AUTH_FAILED、六区域单字节篡改逐一检出、截断/坏魔数/坏版本 typed、拒绝覆盖/缺失源目录、空目录、symlink 跳过且不跟随、头声明 KDF 参数被兑现、后端不可用 typed BackendUnavailable、后端名不匹配拒 unpack、默认后端探测可用、SecureBytes 清零/禁拷贝、64 MiB 大文件 RSS 增量 < 64 MiB + 摘要一致。

### 口令派生计时（GOAL default 4：≤ 1 s）

- 同一代码 -O0：2751 ms（bulk-padding 优化后；优化前 3198 ms）；**-O2：549 ms ✓**。测试守卫：NDEBUG 构建断言 < 2500 ms，Debug 构建断言 < 8000 ms（注释说明 1 s 预算属优化构建）。
- 测试内 Debug 计时实测 ~3.2 s（-g1 -O0，共享 16 核宿主）。

### git status --porcelain（WP A commit 前，完整输出）

```
 M .planning/outputs-encryption-and-mcp-http-202612/DECISIONS.md
 M .planning/outputs-encryption-and-mcp-http-202612/EVIDENCE.md
 M src/processing/CMakeLists.txt
 M tests/CMakeLists.txt
?? src/processing/framework/output_crypto.h
?? src/processing/framework/output_crypto.cpp
?? tests/test_output_crypto.cpp
```

### 预算记账（Phase 1）

- 工具调用 ≈ 40；触及文件：output_crypto.{h,cpp}、test_output_crypto.cpp、两个 CMakeLists、DECISIONS/EVIDENCE。
- 包线 84M：正常范围内。

## Phase 2（WP B — ExportArchive + CLI）

### 构建

- `cmake --build --preset linux-dev --target test_export_archive` → exit 0。
- TDD 红绿：manifest 链断言失败 → 根因 `verifyExportedTree` 契约为"空串=成功"，编排层归一化为 "ok" → 修 → 绿。

### 门禁（gate 2 前半）

- `QT_QPA_PLATFORM=offscreen ctest -R "^test_export_archive" -j1` → **100% tests passed out of 4**（exit 0）：manifest 链回接（verdict ok）、篡改过的 manifest 链如实上报（vault 仍 ok、verdict 非.ok 且含文件名）、verify/list 透传 typed 结果与合计、无 manifest 目录打包（manifestChecked=false）。
- `cli_outputs_crypto`（python 子进程套件）与 shim 目标：**100% tests passed out of 1**（31 项子断言全 ok，exit 0）。构建期修复三例：(1) shim 目标缺 `src/sdk` include（exprs/exit_codes.h）→ 注册补路径；(2) shim main 参数求值顺序 + argv 索引双重错误（std::move 先于 takeFirst 求值 → sub 空；循环自 i=2 起跳过 argv[1] → sub 吞掉首个实参）→ hoist sub + 循环自 i=1；(3) 测试断言错位——`--json` 模式错误走 envelope 的 error_details（E-3/E-5 code 断言），四元组 stderr 断言改在非 json 文本模式验证（含 `[E-3:EXECUTION_FAILURE]` 前缀与 openssl 提示）。门禁要点：缺参 → exit 6 ✓、错误口令 → exit 3（json envelope + 文本四元组双模式）✓、PATH="" 后端缺失 → exit 5 ✓、manifest 链失败 → exit 2 ✓、口令不出现在 argv/stdout/stderr ✓。
- gate 2 汇总：`QT_QPA_PLATFORM=offscreen ctest -R "test_export_archive|cli_outputs_crypto" -j1` → 两个族全部 100% passed。

## Phase 3（WP C — ExportCryptoDialog）

- 代码：`src/app/dialogs/export_crypto_dialog.{h,cpp}`（runPack 纯函数化、按钮侧反馈；objectName 测试缝）；`src/app/main_window_docks.cpp` 单一调用点（照本文件既有 窗口菜单+toggleViewAction 模式，加「加密导出包…」action）；`src/app/CMakeLists.txt` 注册两行。
- 测试注册：`sicnu_add_dialog_test(test_export_crypto_dialog …)`（仓库既有的离屏对话框测试函数）。
- 翻译：`/usr/lib/qt6/bin/lupdate -no-obsolete -locations none …`（与 scripts/check_translation_freshness.py 相同调用）→ `sicnu_zh_CN.ts` +21 条；补 zh_CN 翻译并移除 unfinished 属性 → **FRESHNESS GATE: PASS (unfinished=0, new messages=0)**，exit 0。
- **门禁（gate 3）**：`QT_QPA_PLATFORM=offscreen ctest -R "^test_export_crypto_dialog" -j1` → **100% tests passed out of 1**（强度提示 弱/强 更新、不匹配禁用 Pack、runPack 真实打包（entryCount=1、vault 落盘）、缺源目录 typed IoError、done() 后双口令字段清空）。构建期修复两例：done() protected → 测试子类 closeForTest() 缝；sicnu_add_dialog_test 需 TEST_PREFIX（D15 前缀机制）。日志检查：`grep -i 'password' export_crypto_dialog.cpp | grep -cE "qDebug|qWarning|qInfo|qCritical"` → **0** ✓。翻译门禁 PASS（见 Phase 5）。

## Phase 4（WP D — McpHttpBridge）

- 代码：`src/agent/mcp_http_bridge.{h,cpp}`（HttpServer = McpServer 子类覆写 protected-virtual send*；QTcpServer 仅回环；会话/Origin/上限/SSE 全语义）。
- **编译归属修正（DECISIONS D-15）**：`mcp_server.cpp` 编译进 app 库 sicnu_geo_rs_shell（src/app/CMakeLists.txt:406），sicnu_agent 无 McpServer 符号 ⇒ 桥接 TU 改挂 sicnu_geo_rs_shell（文件仍在 src/agent/）。
- 测试注册：test_mcp_http_bridge（镜像 test_mcp_server 注册块 + 桥 TU + Qt6::Network，TEST_PREFIX D15 前缀）。
- TDD 红绿（全量构建期暴露）：include 路径 agent/ 前缀；listen(0,&err) 重载歧义 → 显式 LocalHost；Catch2 matcher 需 std::string；**close() 双重删除**（abort 同步触发 disconnected 处理器已 delete）→ 驱动式清理；**陈旧会话 400→404**（规范 MUST）→ hasSessionHeader 优先判定；431 补"完整头块超限"分支；413 测试改为声明 Content-Length 但不传输（同强制点，避开 RST 竞态）；SSE 等待谓词内累积读取（processEvents 驱动同线程两端）。
- **门禁（gate 4）**：`QT_QPA_PLATFORM=offscreen ctest -R "^test_mcp_http_bridge" -j1` → **100% tests passed out of 7**（exit 0）：initialize（200 + Mcp-Session-Id + protocolVersion）与 tools/list 往返、notifications/initialized 202、会话规则（缺失 400/未知 404/二次 initialize 400）、DELETE 后旧会话 404、真实 resources/subscribe → notifyOutputEvent → SSE `event: message` 通知、第二 SSE 流 503、8 MiB 上限 413、非回环绑定（10.0.0.5 与 AnyIPv4）类型化拒绝、未知端点 404、parse error 400（-32700）、恶意 Origin 403、超限头 431、坏协议版本头 400。

## Phase 5（文档 + 认证）

- `docs/security/export-encryption.md`（新）：格式、标准算法表、后端理由、口令纪律、退出码映射、与 manifest 链关系。
- `docs/adr/0217-export-vault-and-mcp-http.md`（新）：六条决策 + 后果（含人工决策项：进程内审计密码库）。
- `docs/cli/outputs.md`：新增「加密导出包」一节 + Tests 段补两族。
- `docs/agent/mcp-resources.md`：新增「HTTP 传输」一节；OUT_OF_SCOPE 原两条勾销/收敛表述。
- `CHANGELOG.md`：顶部 [Unreleased] 段。
- 存在性断言两条命令：Phase 7 末尾执行。

## Phase 6（交叉复核）

- 子代理 #3（Standards/Spec，read-only）：完成，发现 F-1..F-10（详见 REVIEW_LOG.md），结论"两处 P1 均为声明/文档层面，修复后 gate 8 可满足"。
- 子代理 #2（对抗审查，read-only）：完成，**P0 = 0，P1 = 0；P2 × 6，P3 × 16**（正式报告汇总；与 F-1..F-10 无重叠），正面确认项与 22 项处置见 REVIEW_LOG.md 台账。

## Phase 7（修复 + Rebase + PR）

### 审查发现修复（F-1..F-10）

- **F-1**：CHANGELOG.md 的 session-resilience 标题还原为 `##`；复核 `git diff origin/master -- CHANGELOG.md | grep -c '^-[^-]'` → **0**（纯新增）。
- **F-2**：BASELINE §3 补 `CHANGELOG.md`/`.gitignore` 两行受裁声明；DECISIONS D-4 增补三文件修订段。
- **F-3（代码）**：`isDateLikeVersion` → `isSupportedProtocolVersion`（接受集 `{2024-11-05, 2025-03-26, 2025-06-18}`）；测试补两断言（受支持 `2025-03-26` → 200；日期形未支持 `2030-01-01` → 400）；D-7、docs/agent/mcp-resources.md 同步。测试修正记录：首版新断言误用 initialize 探测版本门——wrongPath 的 simplePost 本身已成功 initialize（mcp_server 忽略 params）铸造会话，且带会话头的二次 initialize 被规范拒绝；改为复用该活跃会话 + `ping` 探测（版本门在头解析期，先于会话/方法分发，badVersion 400 归属无歧义）。
- **F-4（代码）**：dispatch 外的 response/error 帧 → 丢弃 + `transportRejected` 信号（原实现写入 SSE 流）。
- **F-5**：docs/agent/mcp-resources.md HTTP 节补"HTTP edge behavior"段（chunked 400 / 第二 SSE 流 503 / 协议版本 400 / 405 Allow）。
- **F-6/F-7**：DECISIONS D-6 补 prompt-cancel → 6 与 manifest 链失败 → 2 两行。
- **F-8（代码）**：405 响应补 `Allow: POST, GET, DELETE` 头。
- **F-9**：Phase 7 提交信息与 EVIDENCE 记录同步（本节即记录）。
- **F-10**：存在性断言两条命令原文补录（见上文存在性断言节）。

### gate 4 复跑（代码修复后）

- `cmake --build --preset linux-dev --target test_mcp_http_bridge` → exit 0（error 计数 0）。
- `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "^test_mcp_http_bridge" -j1` → **7/7 PASS**（transport errors 用例断言数 8 → 10，含新协议门两断言）。
- `cmake --build --preset linux-dev --target sicnu_geo_rs` → **exit 0**（error 计数 0；桥接 TU 修复后产品目标重编通过）。

### 对抗审查（审查 #2）修复（Phase 7 第二批）

**P2 × 6 全修（代码）：**

- **A-1/A-2 临时文件**：pack 的 per-file 密文 scratch 改不可预测名（`scratchToken()` = 8B OS 熵 hex）；vault 输出改 `<vault>.<hex>.building` 临时名终态 `fs::rename` 原子落位（既有路径含预置 symlink 仍被开头的 `exists` 检查类型化拒绝——测试断言"拒绝且受害文件无损"；legacy `.part-N` 预置 link 不再被触碰——测试断言"打包成功且受害文件无损"）；unpack 的 ct/plain scratch 全部移入**解包时新建的 destDir**（同 fs → EXDEV 消除；目录新建 → 无法预置；不可预测名 → 无法竞争）。
- **A-3 空口令**：CLI 交互提示空行 → 类型化 6 INVALID_INPUT；mismatch 早退分支补 `secureWipeString`（A-11 同修）。
- **A-4 连接上限**：`Options.maxConnections = 16`；超出 503 + close（overflow 连接注册走正常 disconnected 清理路径——初版 `deleteLater` 会在 flush 前销毁 socket 丢弃排队 503，测试暴露后改为注册式）；新增公共 `setOptions()`（A-9 同修）。
- **A-5 僵尸会话**：**无会话头的 initialize 替换孤儿会话**（transportRejected 记因 + endSession + 重新铸造；旧 id 立即 404）；带活跃 id 的二次 initialize 仍 400（既有测试保持）。
- **A-6 sendError id**：桥覆写镜像基类语义（缺失抑制 -32700/-32600 除外 / 显式 null 存活 / 合法 id 回显）。

**P3 处置（16 项：11 修 + 4 justified + 1 并入）：**iterations 上限 `kMaxIterations=10M`（读头后派生前类型化拒绝 + pack 侧同拒 + 两条测试）；mintSessionId 熵失败 → 空 → 500 拒绝；chunked 400 补测试；重复冲突 Content-Length → 400；声明长度外体字节 → 400（无流水线化）；SSE 背压 4 MiB → 丢流 + transportRejected；dispatch 重入守卫（m_dispatching 时丢连接）；重名条目 BadHeader；offset 边界改减法安全式；abortPack 后端失败分支补 scratch 清理；TOCTOU/KEK-env-PATH/kill 残留/QString 残差成文于 `docs/security/export-encryption.md`「残差与威胁模型边界」节；A-18（QString 临时副本）、A-19（定长 MAC 无长度泄漏）、A-22 尾注 windowsQuote（QProcess 直传参不走 shell）justified。

**cap 测试 TDD 记录**：初版断言 503 未达——fprintf 探针链定位为**测试侧竞态**：cap 路径在 accept 即刻应答并 close，快于共享事件循环观察到客户端自身 Connected 状态，helper 的 connected 门饿死（服务端 write 212B state=3 toWrite=0 实证送达）。改直驱探针 socket（QTcpSocket pre-connect 写入自动排队）后绿。qWarning 探针被测试宿主消息处理器吞掉 → fprintf(stderr) 直写才可见（记录备查）。

**终态门禁**：`cmake --build --preset linux-dev --target test_output_crypto test_export_archive cli_outputs_crypto_shim test_mcp_http_bridge` → exit 0（error 0）；`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "^test_output_crypto|^test_export_archive|^test_mcp_http_bridge|cli_outputs_crypto" -j1` → **100% tests passed out of 32**（exit 0；crypto 16→18、archive 4、bridge 7→9、CLI 套件 1，real 149.65 s）。

## Phase 5 补充 · gate 6 回归（一至四期不受影响）

- `QT_QPA_PLATFORM=offscreen ctest -R 'test_output_catalog|test_output_export|cli_outputs' -j1` → **100% tests passed out of 48**（exit 0）：test_output_catalog / test_output_catalog_index / test_output_export_convert / test_output_export_split_resume / cli_outputs_fixture_setup / cli_outputs / cli_outputs_publish / cli_outputs_split / cli_outputs_archive 全部通过。无既有失败需要归属标注。
- 构建补充：sicnu_geo_rs_cli 与 cli_outputs_fixture 目标 exit 0。

## 存在性断言（runbook 第 5 步，两条）

- 断言 1（.agents/skills 路径存在性）：输出空 → **PASS**。
- 断言 2（docs/agents、review、.planning 引用存在性）：输出空 → **PASS**。
- 命令原文（审查 F-10 应要求补录；`<本 GOAL.md>` = `.planning/outputs-encryption-and-mcp-http-202612/GOAL.md`）：

```bash
for f in .planning/outputs-encryption-and-mcp-http-202612/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
# → （空输出），判据：无 MISSING 行

grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  .planning/outputs-encryption-and-mcp-http-202612/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
# → （空输出），判据：无 MISSING 行
```

- 规范原文与判定标准见 docs/agents/goal-template.md「存在性断言」节（runbook 第 6 步的实现）。

## 产品构建验证（dock 调用点编译）

- `cmake --build --preset linux-dev --target sicnu_geo_rs` → **exit 0**（498 目标全量，含 sicnu_geo_rs_shell 静态库重编）：main_window_docks.cpp 的「加密导出包…」调用点与 dialogs/export_crypto_dialog.cpp 在产品目标内编译链接通过。构建期零 error。

## gate 9 预核验

- `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-encryption-and-mcp-http-202612/GOAL.md | grep -vc "grep -E"` → **0** ✓

## Phase 7（修复 + Rebase + PR）

（待填——审查发现修复后追加）

## 终态（runbook 第 7-8 步）

- 提交序列（rebase 后基于 origin/master 8de0c23f44，无漂移）：`c75f5331ff` → `b40115ddf5` → `b4019fcb93` → `0b834043bd` → `081de0283e` → `927a370372`（Phase 7 修复，16 文件 +637/-70）。
- `git push -u origin zcode/outputs-encryption-and-mcp-http-202612` → exit 0（新分支，无 hook/BLOCKED 错误，未重试）。
- `gh pr create --base master --head zcode/outputs-encryption-and-mcp-http-202612 --title "feat: 口令保护的导出包（sicnu.export-vault/1）与 MCP Streamable HTTP 传输（本地回环）" --body-file .planning/outputs-encryption-and-mcp-http-202612/PR_BODY.md` → **PR https://github.com/WindWang2/exp-rs/pull/2873**。
- Do not merge。未执行任何 `gh run` / `gh pr checks` / 检查状态读取（硬规则）。
