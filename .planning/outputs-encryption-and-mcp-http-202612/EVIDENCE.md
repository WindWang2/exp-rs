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

（进行中，见下方追加）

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
