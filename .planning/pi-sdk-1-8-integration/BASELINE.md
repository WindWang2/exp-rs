# BASELINE — pi-sdk-1-8-integration

Captured: 2026-12-09 (worktree `../exp-rs-pi-sdk-1-8-integration`, branch `zcode/pi-sdk-1-8-integration`).

## 1. git 基线

| 项 | 值 |
| --- | --- |
| `git fetch origin --prune` | exit 0 |
| `origin/master` | `2ce21996d416994d94479ea8ad93ab0e94719a1a`（= GOAL 基线 `2ce21996`） |
| `git log --oneline 2ce21996..origin/master` | （空输出 — 基线后无新提交） |
| worktree HEAD | `2ce21996d4` "Merge pull request #2261 from WindWang2/track/issues-all-20261206" |
| gh 登录态 | `gh auth status` exit 0，已登录 `WindWang2`（Linux 主机，无需 GOAL 中的 PowerShell APPDATA 步骤） |

## 2. 开放 PR 文件级比对（Write scope 交集）

`gh pr view <N> --json files --jq '.files[].path'`（2026-12-09，三 PR 均 OPEN）：

| PR | 标题 | 与本文 Write scope 交集 |
| --- | --- | --- |
| #2262 | fix: continue the swarm-review sweep (phase 2, 8 clusters + WIP handoff) | **无交集**（GOAL 所述"含 pi/mcp_bridge.ts"与实际不符，见 DECISIONS D-001） |
| #2263 | fix: continue the W1 sweep (W1-01/02, 16, 17, 25, 32, 34 — 32 findings) | `pi/mcp_bridge.ts`（另触 `tests/CMakeLists.txt`，非本文 Write scope，但本 track 不新增 C++ 测试目标即可避开） |
| #2264 | fix(geospatial): dispose cluster W1-18 (18 findings) | 无交集 |

结论：无任何开放 PR 覆盖本文 Mission ≥ 50% → 继续。重叠处置：`pi/mcp_bridge.ts` 只改 1.8.0 相关段；rebase 触发点按 #2263 合入（D-001）。

## 3. 1.8.0 CHANGELOG 全文（与产品相关段，逐字）

来源：npm tarball `pi-coding-agent-1.8.0.tgz` 内 `CHANGELOG.md` `## [1.8.0] - 2026-12-03`（下载到 `/tmp/pi18-download/`，sha256 见 §4）。

### New Features

- **MCP 2026-07-28**: Pi speaks the stateless MCP revision with servers that reject `initialize`, or with any server when `"protocol": "2026-07-28"` is set.
- **mcp.json schema**: Add `"$schema": "https://pi.dev/schemas/mcp.schema.json"` to `mcp.json` for editor validation and completion.
- **Unloaded llama.cpp models in `/model`**: router autoloads models; `/model` lists models from the Hugging Face cache and `--models-dir`, not only presets.
- **OpenRouter `/images` models**: Codemode image generation supports OpenRouter image models served only on `POST /images`.
- **`pi.appendUsage()`**: Extensions can record model usage that the session's messages do not carry, such as a subagent's; the footer's cost and session stats count it.

### Breaking Changes

- `getShellConfig()` returns `commandTransport: "env"` for Git Bash and other `bash.exe` on Windows, except WSL launchers: the command goes in the environment variable named by the new `SHELL_COMMAND_ENV_VAR` export, not after `args`. Extensions that spawn the shell from `getShellConfig()` must set that variable; appending the command to `args` fails with an error (#12340)
- `SessionManager.open(path)` without `sessionDir` now creates new sessions (`/new`, `/fork`, `/clone`) in the default directory of the session's cwd instead of the opened file's folder. Pass the folder as `sessionDir` to keep the old behavior. `usesDefaultSessionDir()` now says whether a custom session directory was given, rather than comparing folders
- Renamed OpenRouter's chat-completions image API from `openrouter-images` to `openrouter-chat-images`; `openrouter-images` now means OpenRouter's `POST /images` endpoint. Custom `models.json` entries with `"api": "openrouter-images"` for chat-completions image models must switch to `openrouter-chat-images`. Image models saved in the model store by pi 1.7.0 are migrated on load

### Added（节选与产品相关）

- `SessionManager.getCustomSessionDir()`, the custom session directory (`--session-dir`, `PI_CODING_AGENT_SESSION_DIR` or the `sessionDir` setting), or `undefined` for default storage
- MCP `2026-07-28`, the stateless revision. Pi still starts every connection with `initialize`, so existing servers work as before. Servers that reject `initialize` are spoken to with `2026-07-28` …
- `pi.appendUsage()` so extensions can record model usage that the session's messages do not carry, such as a subagent's (#12654)
- Published a JSON schema for `mcp.json`: `"$schema": "https://pi.dev/schemas/mcp.schema.json"` (#12563)

### Changed（安全相关，进 notices/SBOM 影响面）

- Updated `cross-spawn` to 7.1.2 for GHSA-ghv9-86vm-4v8m (command injection when spawning batch files through `cmd.exe` on Windows)…
- Updated `minimatch` to 11.0.9 for GHSA-cf2h-pxjq-68xw, GHSA-hqmv-qgp3-jx75 and GHSA-c859-jr93-m5j4 …

### Fixed（对产品 wrapper 语义相关）

- Fixed a session resumed with another working directory … Opening a session no longer creates its session directory; it is created when the first session file is written. …（与 Breaking Change 2 同族，见研究记录表）
- 其余 Fixed 项为 TUI/provider/codemode 局部修复，产品 wrapper 不经过这些代码路径（无 TUI、无 provider 直连、无 codemode——`noTools:"all"` + `excludeTools` 全禁）。

## 4. 供应链值（npm registry，2026-12-09 查询）

| 项 | 值 |
| --- | --- |
| `dist-tags.latest` | `1.8.0`（另一 tag：`legacy-node20 = 0.74.2`） |
| `time["1.8.0"]` | `2026-12-03T12:40:45.354Z` |
| `gitHead`（1.8.0） | 未随 registry 元数据发布（`npm view … gitHead` 无该字段）→ 版本锚定用上游 git tag（下行） |
| 上游 tag `v1.8.0` | `867444aa64f64a5dd69efe74a620530fa5fd37ea`（`git ls-remote --tags https://github.com/earendil-works/pi.git`；对照 `v1.7.0 = fb0fe823539f6d04850f6e34748c01f01f212e1f` 与现行锁一致） |
| codeload 源归档 sha256（v1.8.0） | `56f1db29619537decce07e6c8603d0791142e2c4b094caed02bc886eb98d58fc` |
| npm `dist.integrity`（1.8.0） | `sha512-0ZsEDc+/Gl/ag6TNpPGecIWfC0DGsaVJonAT/8erGfBbSBwd8y/MQHZ+27uKT6SdWRsNjORQgcOz+dBILLep5g==` |
| npm `dist.tarball` | `https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.8.0.tgz` |
| tarball 实测 sha256 | `32b0ba6dc151a4ca3ef46384e7a62835df5a785f74f81ba0cf11d7be2a5db6bc`（仅本地核对用，非锁值） |
| `engines.node`（1.8.0） | `>=22.19.0`（**与 1.7.0 完全一致** → 无 Node 停止条件；产品钉定 Node 24.22.3 继续满足） |
| `@earendil-works/pi-schema@1.8.0` integrity | `sha512-RMqRvlbCUIhTDBd9Jlqpyr2Yn07cDncq0CGGeworZP3Ic/MvEspEnK6zbu+KtCzIO5jfVJ3JJqDFICUXOi7QYg==` |
| 1.8.0 dependencies（直接） | diff 8.0.4, jiti 2.7.0, yaml 2.9.0, chalk 6.0.0, ignore 7.0.8, semver 7.8.5, undici 8.12.4, typebox 1.3.27, minimatch 11.0.9, cross-spawn 7.1.2, highlight.js 10.7.3, quickjs-wasi 3.6.2, lovely-mermaid 0.3.3, brace-expansion 5.0.12, hosted-git-info 9.0.3, proper-lockfile 4.1.2, **@earendil-works/pi-ai 1.8.0, pi-mcp 1.8.0, pi-tui 1.8.0, pi-schema 1.8.0（新）, pi-codemode 1.8.0, pi-agent-core 1.8.0**, @silvia-odwyer/photon-node 0.3.4 |
| 本机 Node | v24.21.0（≥22.19.0，满足 CLI e2e 用） |

## 5. 产品引用面盘点（rg 扫描，主代理 + 子代理 #1 双重核对）

破坏性变更 API 在产品仓（`pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime`）：

| Pattern | 命中 |
| --- | --- |
| `SessionManager\.open` | **0**（wrapper 仅 `SessionManager.inMemory(cwd)`：`controlled-session.mjs:117-118`；`checkpoint.mjs:427-434` 亦仅 `inMemory`；会话经 `createAgentSession({sessionManager,…})` 装配，`controlled-session.mjs:161-174`） |
| `getShellConfig` | **0**（Shell 由 `noTools:"all"` + `excludeTools:[...EXCLUDED_TOOLS]`（含 `bash`/`powershell`/`read`/`write`/`edit`/`grep`/`find`/`ls`/`codemode`/`tool_search`/`mcp__*`，`controlled-session.mjs:9-13`）+ 启动后 loadout 硬断言（`controlled-session.mjs:191-196`）三重禁用；扩展在产品路径从不加载（`emptyResources()`，:44-46,167）） |
| `appendUsage` | **0**（Phase 3 新接入） |
| `openrouter-images` | **0**（产品无 OpenRouter 引用） |
| `sessionDir` | **0**（`pi/ src/ scripts/` 范围；仅 `tests/test_workflow_run_lock_r4.cpp` 无关命中） |

### 版本钉定字面量清单（子代理 #1 A4 节，逐处 file:line）

**运行时常量（必须同步）**：
- `pi/product-runtime/controlled-session.mjs:9` — `export const PI_VERSION = "1.7.0";`
- `pi/product-runtime/checkpoint.mjs:9` — `export const CHECKPOINT_PI_VERSION = "1.7.0";`
- `src/agent/runtime/pi_conversation_runtime.cpp:22` — `kPinnedPiVersion = "1.7.0"`（:23 `kLegacyPiVersion = "1.5.2"`）
- `src/agent/runtime/conversation_checkpoint_store.cpp:50` — `kPinnedPiVersion = "1.7.0"`（:51 `kLegacyPiVersion = "1.5.2"`；:45-46 注释规定 pinned 值须与 `pi_process.cpp` 与 vendor lock 同步移动）
- `src/agent/runtime/pi_process.cpp:265`（receipt `pi_version`）与 `:557`（handshake `piVersion`）；:266 钉定 `node_version` "24.22.3"（**不变**）
- `pi/package.json:11` — devDependency `1.7.0`
- `vendor/pi/package.json:8-9` — `pi-ai`/`pi-coding-agent` `1.7.0`
- `vendor/pi/pi-1.7.0-runtime.lock.json` — 文件名 + `pi_version` + source commit/integrity
- `vendor/pi/patches/manifest.json:5,8` — `version`/tarball URL
- `scripts/prepare_pi_runtime.py:81,133` — 锁文件名字面量

**生成物（重新生成，不手改）**：`pi/package-lock.json`、`vendor/pi/package-lock.json`

**测试夹具（随常量同步）**：`tests/test_pi_runtime_packaging.py`（:26,29,229,232,245,247,249,270,271,287,288）；`pi/product-runtime/test/protocol.test.mjs`（:34,79,82,129,140,314）；`pi/product-runtime/test/checkpoint-protocol.test.mjs`（:18,218）；`pi/product-runtime/test/checkpoint-redaction.test.mjs`（:22）；`pi/test/r40_c_e2e_pi_1_7.test.mjs`、`r40_c_agent_dir_isolation.test.mjs`（保留为 1.7.0 历史记录，不删）

**纯文档**：`pi/README.md`、`vendor/pi/README.md`、`vendor/pi/patches/README.md`、`pi/product-runtime/README.md` 及注释若干

## 6. review/ 发现核对

- GOAL 所引 `review/swarm-full-2026-11-10/FINAL_REPORT.md` **不存在**（`review/` 实有 `DEEP_REVIEW_R2.md`、`findings/pi.md`、`DEDUPE.md`、`PROMPT_DEFECTS.md` 等）→ 改读实际文件（D-002）。
- **F-PI-1**（pi 桥失步后不拆流）：缓解在位（`mcp_bridge.ts:193-200` 坏行丢弃+后续行续消费）— 不提交，本 track 不动该段。
- **F-PI-2**（startup-deadline 回移）：已双侧落地（`mcp_bridge.ts:142` + `exp-rs-spatial.ts:176`）— 不提交。
- `review/PROMPT_DEFECTS.md` Part II：18 条事实标准约定（L1/L2/L3）→ Phase 7 子代理 #3 的核对面。
- `docs/agents/goal-template.md` "存在性断言"节两条命令已取得（runbook 步骤 6 用）。

## 7. 方案与台账要点（已读）

- `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` §8：升级以专门 PR 更新锁、制品、SBOM、补丁和验收；§9 验收矩阵（"SDK 与模型兼容 / 默认行为收口 / 依赖·许可"三行 = Phase 7 子代理 #3 核对面）。
- `docs/development/pi-product-agent/implementation-ledger.md`：#2256（1.5.2→1.7.0）台账 — AuthContext red/green 方法（未补丁闭包诱饵环境授权内置 OpenAI = 红；补丁闭包 0 ambient、注入 resolver 被用 = 绿）、checkpoint 准入表设计、桥接 e2e 模式（`r40_c_e2e_pi_1_7.test.mjs` 隔离 agent dir + 真实 surface_mcp_host + 用户级 `~/.pi` 快照前后一致）。
- `docs/research/2026-11-15-vendored-pi-agent-upstream.md`：P0 缺口 = ModelRuntime 未透传 AuthContext（本 track 在 1.8.0 上重做 red/green 的补丁对象：`packages/coding-agent/src/core/model-runtime.ts` / `dist/core/model-runtime.{js,d.ts}`）。

## 8. 1.8.0 dist 表面核对（子代理 #1 C 节，逐字 file:line）

- `dist/core/session-manager.d.ts:395` — `static open(path: string, sessionDir?: string, cwdOverride?: string)`；doc（:391-393）明确省略 `sessionDir` 时新会话落 `~/.pi/agent/sessions/<encoded-cwd>/`。
- `dist/core/session-manager.d.ts:259` `getCustomSessionDir()`；`:261` `usesDefaultSessionDir()`。
- `pi.appendUsage`：`dist/core/extensions/types.d.ts:1330` `appendUsage(record: UsageRecord): void`；`UsageRecord` :1631；`SessionManager.appendUsage(kind, provider, model, usage, note?)` `dist/core/session-manager.d.ts:285`（impl `.js:905`）。
- Shell：`dist/utils/shell.d.ts:4-8` `commandTransport?: "argv" | "stdin" | "env"`、`SHELL_COMMAND_ENV_VAR = "PI_BASH_COMMAND"`；impl `dist/utils/shell.js:31,33` Git Bash/bash.exe → `commandTransport: "env"`。
- OpenRouter 改名：`dist/core/remote-catalog-provider.js:150-161` 1.7.0 模型存储迁移映射。
- checkpoint 侧：产品 `pi/product-runtime/checkpoint.mjs:296-304` 已预校验 `usage` entry 形状（`["kind","provider","model","usage"], ["note"]`）→ appendUsage 落 session entry 后 checkpoint 兼容。

## 9. 子代理 #1 裁决汇总

1. CONFIRMED — BC2（SessionManager.open）对产品 wrapper 为 no-op（无调用、无 sessionDir）。
2. CONFIRMED — BC1（getShellConfig）对产品 wrapper 为 no-op（三重禁用 + 0 引用）。
3. CONFIRMED — BC3（openrouter-images）与新增 API 触及 0 处既有代码。
4. NOT-FOUND — 仓内无任何 1.8.0 痕迹；升级面 = §5 钉定清单。
5. CONFIRMED — 1.8.0 dist 导出全部声称 API；appendUsage 有清晰接入缝（B 节：`protocol.mjs:279-353` → `pi_process.cpp:524` usage 帧字段白名单 → `pi_conversation_runtime.cpp:355-360` → `conversation_metrics.cpp:31-134`）。
