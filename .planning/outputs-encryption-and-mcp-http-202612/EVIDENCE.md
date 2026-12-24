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

（待填）

## Phase 3（WP C — ExportCryptoDialog）

（待填）

## Phase 4（WP D — McpHttpBridge）

（待填）

## Phase 5（文档 + 认证）

（待填）

## Phase 6（交叉复核）

（待填）

## Phase 7（修复 + Rebase + PR）

（待填）
