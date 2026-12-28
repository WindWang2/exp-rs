# BASELINE — outputs-phase5-availability-and-restore-202612

Captured: 2026-12-28 · worktree `/home/kevin/projects/rs-studio/exp-rs-outputs-phase5-availability-and-restore-202612` · branch `zcode/outputs-phase5-availability-and-restore-202612` off `origin/master` = `12906c22f369301dbab64ea2630017aac7568027`.

## 0. Phase 0 步骤 1–3：git / gh 现状

- `git fetch origin --prune` → exit 0；`git rev-parse origin/master` = `12906c22f369301dbab64ea2630017aac7568027` — **与 GOAL baseline SHA 完全一致**；`git log --oneline 12906c22f..origin/master` → 空（零漂移）。
- `gh auth status` → Logged in to github.com account WindWang2 (keyring)，exit 0（Linux 宿主直接检查，无需 APPDATA workaround）。
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → **8 个开放 PR**（GOAL 记载的 0 已过时，按步骤 3 如实复核）：
  | PR | title | 与本 track write scope 的交集 |
  | --- | --- | --- |
  | #3009 | docs: ADR 0213 撞号处置… | `.gitignore`（+5，同类白名单条目） |
  | #3008 | fix(tests): tests-xcut-w1 | 无（src/gui、src/plugins/host、tests/*.cpp） |
  | #3007 | fix(operators): operators-w1 | 无 |
  | #3006 | fix(vendored): vendored-w1 | 无 |
  | #3005 | fix(processing): processing-w1 | 无（改 `src/processing/CMakeLists.txt`，本 track 只读） |
  | #3004 | fix(geospatial): swarm wave-1 | 无 |
  | #3003 | fix(build): master 红热修 | 无 |
  | #3002 | refactor: 架构债务第二层 | `.gitignore`（+5，同类白名单条目）；其余 src/cli、src/data 改动不在本 track write scope |
  - 无任何开放 PR 覆盖本 Mission ≥ 50%。重叠文件仅 `.gitignore`（#3009/#3002 各自追加自己的 track 白名单块；本 track 按惯例追加独立块，rebase 时按 resolving-merge-conflicts 技能处理）→ 记 DECISIONS D-2。
  - 附注：`src/agent/widgets/download_center_widget.*`、`results_panel_widget.*`、`src/processing/framework/output_*. {h,cpp}`、`src/cli/outputs_*. {h,cpp}`、`src/app/dialogs/data_doctor_dialog.cpp` 均不在任何开放 PR 的文件清单中。

## 1. 后端现状（Phase 0 步骤 5）

### 后端接缝（`src/processing/framework/output_crypto.h`）

- `:71-82` `enum class VaultError { None, BadFormat, UnsupportedVersion, BadHeader, NameUnsafe, BackendUnavailable, AuthFailed, IoError, TooLarge }`；`:78` `BackendUnavailable` 注释 "cipher backend (system openssl) not usable"；`:1661-1662` wire name `BACKEND_UNAVAILABLE`。
- `:147` `kDefaultBackend[] = "openssl-enc-aes-256-ctr"`；`:146` `kSchema = "sicnu.export-vault/1"`；`:136` `kDefaultIterations = 600000`。
- `:179-196` `class OutputCryptoBackend`：`name()` / `available()`（"probed once per process"）/ `encryptFile(plain, ct, encKey, nonce)` / `decryptFile(...)`；实现契约："The key MUST NOT reach argv, logs, or disk"。
- `:199` `makeDefaultCryptoBackend()` — 唯一后端工厂。

### 探测时机（`src/processing/framework/output_crypto.cpp`，独立子代理复核 + 主代理复核一致）

- `:1549-1559` `ProbeCache { probed, available }` + 进程级 `probeCache()` 静态缓存（"one `openssl version` per run"）。
- `:1561-1581` `OpenSslCliBackend::available()`：`std::system("openssl version >/dev/null 2>&1")`（POSIX）/ `>nul 2>nul`（Windows），exit 0 = 可用；缓存后不再重探。**探测只回答 bool，无任何"缺什么/版本多少"的诊断。**
- **packVault**：入口处即探（`:856-865`）— `makeDefaultCryptoBackend()` 后 `if (!backend->available())` → `BackendUnavailable`，此检查先于目录遍历（:878）、sha256 pass 1（:909）、`.building` 文件创建（:974-976）。
- **pack 中途仍可失败**：`:1017-1023` 每文件 `encryptFile` 错误 → `abortPack(BackendUnavailable, "cipher backend failed: …")`（发生在摘要计算与 `.building` 创建之后；`.building` 被回滚删除）；`runEnc` 在 `:1604-1605` 再次调 `available()`。即：openssl 存在但 `enc -aes-256-ctr` 不可用（过老版本等）时，用户在打包中途遇到失败。
- **unpackVault**：`:1222-1245` 读头之后探测（`:1243-1245`）；中途 `decryptFile` 失败按 IoError 分类（`:1330-1335`）。
- **verifyVault 不探测**：`:1108` `(void)backend; // verification needs no cipher, only MACs`。
- **ExportArchive::packDirectory 不加任何前置探测**（`export_archive.cpp:41-49` 仅转发 + fillTotals）。
- 子进程密钥交付：POSIX `runOpenSslWithKeyFd`（pipe fd + `-pass fd:N`，:1387-1469）；Windows 私有环境块（:1470-1546）。父进程环境永不携带密钥。

### 本机 `openssl`

`openssl version` → `OpenSSL 4.1.1 1 Dec 2026 (Library: OpenSSL 4.1.1 1 Dec 2026)`，位于 `/usr/sbin/openssl`（exit 0）。⇒ 本机**有** openssl：`--check-backend` 的"可用"路径真实可测；"不可用"路径按 Autonomy default 2 用伪造 PATH（空目录）制造。两条路径都可本地执行。

### 口令来源（保持不变）

`src/cli/outputs_crypto_commands.cpp`：`:45` `kPasswordEnv = "SICNU_EXPORT_VAULT_PASSWORD"`；`:179-240` `obtainPassword`：环境变量优先（空值视同未设置），否则交互无回显提示（POSIX termios / Windows _getch），pack 二次确认；非交互且无环境变量 → exit 6；空口令拒收（exit 6）。密钥永不进 argv（gate 5 既有纪律）。GUI 对话框：`src/app/dialogs/export_crypto_dialog.{h,cpp}`（内存传递）；唯一调用点 `src/app/main_window_docks.cpp:1015-1020`「窗口 → Encrypted Export Vault…」。

### 错误信息现状（本 track 要修的"不可用"提示）

`outputs_crypto_commands.cpp:108-120` `vaultFailure`：`BackendUnavailable` → exit 5，hint 固定字符串 `"install the system openssl tool or link an in-process crypto backend"`——不含探测结果、不含版本、不含不加密替代做法。

## 2. 下载中心与导出流程（Phase 0 步骤 6）

### 历史记录 schema（`src/agent/widgets/download_center_widget.{h,cpp}`）

- 存储：`sicnu.download-history/1`（`:30`），根 JSON `{schema, savedAtMs, entries[]}`；单条 entry 字段（`entryToJson` :70-84）：`finishedAtMs`、`destinationDir`、`manifestPath`、`fileCount`、`totalBytes`、`status`（"ok"|"partial"）、`assetIds[]`。
- 路径：`QStandardPaths::AppLocalDataLocation/download-history.json`，测试覆盖 `SICNU_DOWNLOAD_HISTORY`（`:37-43`）；≤500 条滚动（`:32`）；16 MiB 读取上限；外来 schema fail-closed 空历史。
- 动作（全量）：`recordExport`（由 results panel 的 `exportRecorded` 事件驱动）、`openTargetForRow`（QDesktopServices）、`rerunRow`（emit `rerunRequested(assetIds, destinationDir)`）、`copyManifestForRow`（剪贴板）、`reloadForTest`。**无校验、无清理、无恢复点语义**（`kind` 字段不存在）。

### 导出发布流程与中途失败残留（`src/processing/framework/output_export.cpp`）

- staging 目录：`<stagingRoot>/.exp-rs-export-<destName>`（唯一后缀防碰撞，`:1180-1223`；stagingRoot 默认目标父目录，可由 `ExportOptions::stagingRoot` 指定）。**`.exp-rs-export-` 前缀即本产品的 staging 标记。**
- 成功/普通取消：manifest.json 先写入 staging（`:1553`），随后 `fs::rename(staging, destDir)` 原子发布（`:1573-1597`）；非 split 取消 = ends `Partial`（已复制文件 + manifest 交付，`cancelled:` notes）。
- **失败（IoError/TooLarge 中途）**：`failOut`（`:1237-1243`）`fs::remove_all(staging)` — 目标目录永不出现半成品。
- **split 取消**：`:1563-1571` staging 树（含 manifest + 完整卷）**保留**供 `--resume`（目标目录不发布）→ 这就是"中断的导出目录"的实体；进程 crash 也可能留下无 manifest 的 staging 残留。
- 重跑（三期）：`agent_copilot_dock_widget.cpp:306-332` — 目标存在时派生同级 `<dest>-rerun-yyyyMMdd-HHmmss`（R2-4：永不覆盖）。续传状态仅存在于 split staging 目录本身（`options.resume`），**与下载中心历史未打通**（历史只记成功/部分成功的已发布目录）。
- 现成校验器：`verifyExportedTree(manifestPath)`（`output_export.h:258`）— 按 manifest 逐条 size+sha256 校验，WP C 直接复用。

### results panel / dock 接线

- `results_panel_widget.cpp:567-615` `onExportFinished`：InvalidDestination/IoError/TooLarge → 仅弹窗（不上历史）；Success/Partial → `emit exportFinished` + `emit exportRecorded(dest, manifestPath, copied, totalBytes, partial, assetIds)`（`:600-602`）。
- `agent_copilot_dock_widget.cpp:301-302` 连接 `exportRecorded → DownloadCenterWidget::recordExport`。`agent_copilot_dock_widget.{h,cpp}` **不在本 track write scope**。

## 3. 保留策略调用面（Phase 0 步骤 7）

- 评估入口：`evaluateRetention(records, rule, nowMs, dryRun=true)` → `RetentionPlan`（`output_retention.h:56-85`）：`candidates[] {record, action, reason}`、`kept/toArchive/toPurge/markedOrphaned`、`totalBytes`（全部非 committed/非 orphaned 活跃字节）、`quotaBytes`、`evaluatedAtMs`、`dryRun`。纯函数、O(n log n)、≤10k records、GOAL 预算 5 s。**评估器永不删除**；`toArchive` 计数器由评估器自增的只有 kept/toPurge/markedOrphaned。
- **全树调用面**：生产代码仅 `src/cli/outputs_commands.cpp:655`（`outputs purge --temp [--dry-run]`，无独立 `outputs retention` 子命令；子命令集 list/export/verify/purge/archive/restore/publish）；测试 `tests/test_output_retention.cpp`。MCP/governance 只用 archive ledger 符号；**Data Doctor 与任何 GUI 均不调用**（`data_doctor_dialog.cpp` 零匹配，甚至不 include output_retention）。
- 缺口：`RetentionPlan` 无 temp 专属 count/bytes 细分；无"自上次评估以来新增 temp"统计；无任何界面提示可回收空间。
- `data_doctor_dialog.cpp` 摘要组装：`deliverResult`（`:453-517`）— 计数于 `:459-474`，摘要串于 `:475-481`（`"%1 dataset(s): %2 completed, %3 cancelled, %4 timed out — %5 error(s), %6 warning(s)"`），`:482` `m_summaryLabel->setText`，`:510-514` 通知中心。可插入点：`:481` 之后追加一行。对话框**无 OutputRecord 快照**——需要新的数据源（`AgentServices` + `spatial_tools::collectOutputRecords`，src/app 链接 sicnu_agent，同 main_window_docks 先例）。

## 4. 决策所需事实的来源清单（Phase 0 步骤 8 — 已于本日取到）

| 候选 | 引用页面（官方） | 已核实事实 |
| --- | --- | --- |
| OpenSSL（进程内 libcrypto） | <https://openssl-library.org/source/license>（301 自 openssl.org/source/license.html） | "For the 3.0 release, and later releases derived from that, the Apache License v2 applies."（Apache-2.0，3.0+） |
| OpenSSL（vcpkg port） | <https://vcpkg.io/en/package/openssl> | port 存在；版本谱系 1.0.2o–3.6.x（页头 3.5.10）；描述 "general-purpose cryptography library" |
| libsodium | LICENSE: <https://github.com/jedisct1/libsodium/blob/master/LICENSE>；平台: <https://libsodium.gitbook.io/doc/installation> | ISC License（Frank Denis）；平台：Windows（MinGW/MSVC 2017-2026/vcpkg）、Linux/Unix、Android（AAR）、Apple 全系（xcframework）、WASM |
| Qt 6.8 密码原语面 | <https://doc.qt.io/qt-6.8/qpassworddigestor.html> | Qt 6.8 只有 PBKDF1/PBKDF2（QPasswordDigestor）+ HMAC（QMessageAuthenticationCode）+ 哈希；**无分组密码/AEAD**（后者为仓库本地事实 D-1/#2873，非供应商页面声明） |
| 包体增量（三候选） | — | **not-verified**（需真实构建测量，官方文档不发布二进制体积；本 track 不构建候选库） |
| OpenSSL 平台矩阵（官方单页） | — | **not-verified**（openssl-library.org 无平台矩阵单页；以 vcpkg port 存在性 + 系统工具普遍性为旁证，表格中如实标注） |

## 5. 测试与构建面

- CTest 家族（`tests/CMakeLists.txt`）：`test_output_crypto`（:2432-2444）、`test_export_archive`（:2470-2492）、`test_output_catalog`（:2354-2378）、`test_output_retention`（:2613-2635）+ `test_output_retention_archive`（:2643-2664）、`test_download_center`（qt_add_executable :2720-2739, AUTOMOC, TIMEOUT 300, `SICNU_DOWNLOAD_HISTORY` 覆盖惯例）、`cli_outputs_crypto`（python 驱动**真实** CLI :2506-2516，argv[1] = `$<TARGET_FILE:sicnu_geo_rs_cli>`）、`test_cli_outputs_crypto_dispatch`（:2521-2531）、`cli_outputs` 家族（fixture :11352-11400）。
- **CLI 二进制实际路径：`.build/<preset>/sicnu_geo_rs_cli`**（`src/cli/CMakeLists.txt:323-326` RUNTIME_OUTPUT_DIRECTORY=CMAKE_BINARY_DIR）——GOAL gate 1 写的 `build-dev/src/cli/sicnu_geo_rs_cli` 路径形不存在；preset `build-dev` 也不存在（`cmake --list-presets`：base/linux-dev/win-dev/dev-default/offline-lab/ci-fast/ci-full/sanitizer-debug/release-package）。⇒ 按 D-1（前 track D-8 先例）取 `linux-dev`，验收命令落在 `.build/linux-dev/sicnu_geo_rs_cli`。记 DECISIONS。
- `scripts/local-gate.sh --fast`：preset 钉死 linux-dev（:95-96）；configure → 仅构建受影响目标（默认表 :136，可 `--targets` 覆盖）→ `QT_QPA_PLATFORM=offscreen ctest -j1 -R "$TEST_REGEX"`（默认表 :169，可 `--tests` 覆盖）→ node 套件 → 翻译新鲜度 → 不可判定词检查（注意：其 `words` 步骤仍指向前一 track 的 planning 目录 ：310，对本 track 打印 not-executed ⇒ gate 9 的 GOAL.md grep 由本 track 自行执行并记档）→ .github 零 diff。退出码契约：0 = 全部通过；1 = 有失败；2 = 用法错误。
- 翻译：`resources/translations/sicnu_zh_CN.ts`（单文件）；下载中心三条既有字符串已带翻译（"Open destination folder"→打开目标文件夹 等，~line 1792-1804）。新 UI 字符串需补 `<message>` 条目。
- 结构化输出命名空间核查：`sicnu.crypto-backend-status`、`check-backend`、`checkBackend`、`restore-point`、`restorePoint` 全树 **0 命中**（全新接缝，无撞名）。
- `outputs` CLI dispatch：`cli_commands.cpp:3382-3394`（pack/unpack → `commandOutputsCrypto`，其余 → `commandOutputs`）；`--json/--json-lines/--quiet/--progress-json` 在 `commandOutputsCrypto:353-356` 统一剥除；`outputs` 帮助面 = `commandOutputs` usage 串（outputs_commands.cpp:135, 198-207）+ E-6 无参四元组。

## 6. Phase 0 结论

三项盘点完成且与 GOAL 的 Current state 表一致（除"open PRs 0"已更新为 8，见 §0）；`build-dev` 路径形按前例修正为 `linux-dev`/`.build/linux-dev/sicnu_geo_rs_cli`；本机 openssl 可用 ⇒ gate 1 的两种退出码均可本地产生（不可用用空目录 PATH 注入）。无 ≥50% Mission 重叠的开放 PR，track 继续。
