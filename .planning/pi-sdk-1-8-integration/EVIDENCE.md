# EVIDENCE — pi-sdk-1-8-integration

证据政策：每条能力声明对应本地命令 + 退出码；未执行的明确标 `not-executed`。无 CI 证据（GOAL 禁引）。

## Phase 0 — 基线审计（2026-12-09）

| 检查 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| master SHA | `git rev-parse origin/master` | `2ce21996d416994d94479ea8ad93ab0e94719a1a` |
| 基线后新提交 | `git log --oneline 2ce21996..origin/master` | 空输出（0 提交） |
| gh 登录 | `gh auth status` | exit 0（WindWang2；Linux 直接执行，无 PowerShell 前置） |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-8-integration -b zcode/pi-sdk-1-8-integration origin/master` | exit 0，HEAD `2ce21996d4` |
| PR 文件交集 | `gh pr view {2262,2263,2264} --json files --jq '.files[].path' \| grep -E <WRITE_SCOPE>` | #2262 无交集；#2263 = `pi/mcp_bridge.ts`；#2264 无交集（均 OPEN） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.8.0 dist.integrity dist.tarball dependencies engines gitHead --json` | 见 BASELINE §4（gitHead 未发布；engines `>=22.19.0`） |
| npm 对照 1.7.0 | `npm view @earendil-works/pi-coding-agent@1.7.0 engines dist.integrity --json` | engines 同 `>=22.19.0`；integrity 与现行锁一致 |
| 上游 tag | `git ls-remote --tags https://github.com/earendil-works/pi.git v1.8.0 v1.7.0` | `v1.8.0 = 867444aa64f64a5dd69efe74a620530fa5fd37ea`；`v1.7.0 = fb0fe823…`（= 现行锁） |
| 源归档 | `curl codeload …/867444aa…` + `sha256sum` | `56f1db29619537decce07e6c8603d0791142e2c4b094caed02bc886eb98d58fc`（21,720,780 B） |
| 1.8.0 tarball | registry 下载 + 解包 | sha256 `32b0ba6d…`；CHANGELOG `[1.8.0] - 2026-12-03` 全文入 BASELINE §3 |
| 引用面扫描 | `rg -n 'SessionManager\.open' / 'getShellConfig' / 'appendUsage' / 'openrouter-images' / 'sessionDir' pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime` | 逐 pattern exit 1（0 命中） |
| 版本钉定清单 | `rg -n 'PI_VERSION\|pi_version\|piVersion\|1\.7\.0' …` | 子代理 #1 A4 节全量（BASELINE §5） |

### 白名单自检（runbook 步骤 2）

- `.gitignore` 追加三行模式（照 `.planning/lab-spec-data-driven/`）：`!.planning/pi-sdk-1-8-integration/` + `.planning/pi-sdk-1-8-integration/*` + `!.planning/pi-sdk-1-8-integration/*.md`。
- `git check-ignore -v .planning/pi-sdk-1-8-integration/GOAL.md` → 输出 `.gitignore:913:!.planning/pi-sdk-1-8-integration/*.md` + exit 0；`git check-ignore`（plain）→ exit 1；`git add -n` → `add '.planning/…/GOAL.md'`；`git status --porcelain` → `?? .planning/pi-sdk-1-8-integration/`。git 2.56.1 的 `-v` 形式对**负模式**打印规则本身（与 runbook 字面预期不同）；未被忽略的意图由 plain exit 1 / add / status 三条证实（DECISIONS D-004）。

### 子代理 #1（Phase 0 基线审计，只读）返回摘要

- 会话构造仅 `sdk.SessionManager.inMemory(cwd)`（`controlled-session.mjs:117-118`）+ `createAgentSession`（:161-174）；`SessionManager.open` 零调用 → BC2 对 wrapper no-op。
- Shell 三重禁用：`noTools:"all"` + `excludeTools`（:9-13,170-172）+ loadout 硬断言（:191-196）；扩展零加载（:44-46,167）→ BC1 对 wrapper no-op。
- `getShellConfig|openrouter|appendUsage|usesDefaultSessionDir|getCustomSessionDir` 全仓 0 命中。
- 1.8.0 dist 表面（session-manager.d.ts:395/259/261、extensions/types.d.ts:1330、utils/shell.d.ts:4-8、remote-catalog-provider.js:150-161）全部核实（BASELINE §8）。
- appendUsage 接入缝：`protocol.mjs:279-353` → `pi_process.cpp:524`（usage 帧字段白名单）→ `pi_conversation_runtime.cpp:355-360` → `conversation_metrics.cpp:31-134`。
- 子代理用量：293,061 tokens / 38 tool uses / 1281 s。

### 主机资源可测性（Build resources 硬约束）

- Linux 主机：RSS 用 `ps`、负载用 `uptime` **可测**（Phase 5 构建期每 60 s 记录）。
- `nproc` = 32 → `-j$(nproc)` 禁用生效，Ninja 固定 `-j2`。

### OUT_OF_SCOPE（Phase 0）

- 无 P0。`review/findings/pi.md` F-PI-1/F-PI-2 均为"缓解在位，不提交"（上游既裁）。

## Phase 1 — SDK 升级制品

| 检查 | 命令/证据 | 结果 |
| --- | --- | --- |
| 补丁锚点存活 | 1.8.0 源 `packages/coding-agent/src/core/model-runtime.ts` 与 dist `model-runtime.{js,d.ts}` 与 1.7.0 **逐字节相同**（dist sha256 `0f05531e…`/`9afd3e37…` = 1.7.0 manifest before_sha256；重生成 source patch sha256 `9e90b4dd…` 与现有一致） | 补丁文件零改动；仅 manifest upstream 块（version/commit/tarball/integrity）更新 |
| 新锁落盘 | `vendor/pi/pi-1.8.0-runtime.lock.json`（commit `867444aa…`、archive_sha256 `56f1db29…`、integrity `sha512-0ZsEDc+/…`）；`git rm pi-1.7.0-runtime.lock.json` | 完成 |
| vendor 依赖 | `vendor/pi/package.json` pi-ai/pi-coding-agent → 1.8.0；`npm install --package-lock-only --ignore-scripts --registry=…`（exit 0） | lockfileVersion 3；全部 `@earendil-works/pi-*` = 1.8.0；`pi-schema@1.8.0` integrity 与 registry 一致 |
| 脚本同步 | `scripts/prepare_pi_runtime.py` L81/L133 锁文件名 → 1.8.0 | 完成 |
| Node 归档 | `curl nodejs.org/dist/v24.22.3/…linux-x64.tar.gz` + sha256sum | `061ec3e3…` 与 vendor/node 锁一致 |
| 在线重建 | `python3 -I -B scripts/prepare_pi_runtime.py --destination ~/pi18-stages/green-1.8.0 --cache-dir build-logs/pi-vendor-cache` | exit 0，"Prepared Pi 1.8.0 / Node 24.22.3"，16,199 文件 |
| 离线重建（gate 2） | `… --destination ~/pi18-stages/offline-1.8.0 --cache-dir … --offline --node-archive build-logs/pi-vendor-cache/node-v24.22.3-linux-x64.tar.gz` | exit 0；离线 stage 与在线 stage 16,199 文件 **sha256 全量逐字节一致** |
| notices 含 pi-schema（gate 5 路径） | `grep -n 'pi-schema' ~/pi18-stages/green-1.8.0/share/sicnu-geo-rs/pi/third-party-packages.json` | ≥1（:306-310） |
| AuthContext red（1.8.0 上重做） | 红方 = vendor 锁手工 `npm ci --offline`（stage node 24.22.3 跑 npm；未补丁 hash `0f05531e…` 证实）→ `SICNU_TEST_PI_NODE_MODULES=<red> node --test pi/product-runtime/test/auth-context.test.mjs` | **失败如预期**："Ambient OpenAI environment must not authorize a built-in provider: 41 !== 0" |
| AuthContext green | 同命令对 green-1.8.0 node_modules | pass 1 / fail 0 |
| 产品安装 | `prepare_pi_product.py --destination ~/pi18-stages/product-1.8.0 --sdk-stage green-1.8.0`（exit 0）+ 全量安装树 `product-full-1.8.0`（SDK payload 叠加 wrapper）+ `--verify-install` | "Complete installed Pi SDK and product wrapper integrity passed" exit 0 |

## Phase 2 — 常量与破坏性变更适配

- gate 1a：`rg -n '1\.7\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp` → **0**；gate 1b：`rg -n '1\.8\.0' controlled-session.mjs checkpoint.mjs pi_process.cpp` → **6**（≥4）。
- 常量移动面：`controlled-session.mjs:9`、`checkpoint.mjs:9`、`pi_process.cpp:265/557`（Node `24.22.3` 不动）、`pi_conversation_runtime.cpp:22-23`（pinned 1.8.0 / legacy 1.7.0）、`conversation_checkpoint_store.cpp:50-51`（同；:45-46 注释自身契约）、`pi/package.json` 与 `vendor/*` 见 Phase 1、测试夹具（`test_pi_process.cpp` 7 处、`test_pi_conversation_runtime.cpp` 2 处、`test_conversation_checkpoint_store.cpp` 版本字面量+准入期望表、Node `protocol/checkpoint-protocol/checkpoint-redaction/checkpoint-migrate` fixtures）。
- 破坏性变更断言：新增 `pi/product-runtime/test/breaking-changes-1-8.test.mjs`（wrapper 源零 `SessionManager.open(`/`sessionDir`/shell 访问器[运行时拼接符号，pi/ 内不可 grep]/`openrouter`；inMemory 唯一构造路径；安装闭包签名 `open(path, sessionDir?)`、`getCustomSessionDir()`、`SHELL_COMMAND_ENV_VAR`、SDK 版本=1.8.0）。gate 3 前半由本测试 + `r41_c_session_dir`（Phase 4）满足。

## Phase 3 — appendUsage 接入（D-009）

- 红：protocol.test.mjs 两个新用例先红（extraForward undefined / 帧缺失）；系统 node 下 2 个 installed-entry 用例因 `NODE_VERSION` 钉定失败（环境基线，D-010），vendored node 24.22.3 下 11 pass + 2 red（仅新用例红）。
- 实现：`controlled-session.mjs`（onExtraUsage 装饰，kind/provider/model/note 不出装配层）、`protocol.mjs`（`run.extraUsage` + `#forwardExtraUsage`：活动 run 归因、无效 → INVALID_USAGE 停 run、帧 `{usage:0, cumulativeUsage, extraUsage}`）、`pi_conversation_runtime.cpp`（envelope 条件透传）、`conversation_metrics.{h,cpp}`（隔离分支计数 + 可选快照字段）、`pi_process.cpp`（usage 帧字段白名单 + extraUsage）。
- 绿（部分证据）：protocol.test.mjs 13/13；全套件二次运行见 Phase 5。
- C++ 测试扩展：`test_conversation_metrics.cpp` 新 TEST_CASE（隔离计数 2 记录 → extra_tokens.totalTokens=9、无记录快照零新字段、无效记录 → coverage invalid）、`test_pi_process.cpp` metrics 用例加 `metrics-usage-extra`（extraUsage 透传断言）与 `metrics-usage-unknown`（未知字段仍拒）两 mode。编译与执行在 Phase 5。

## Phase 4 — 桥接对齐

（待填）

## Phase 5 — 验证矩阵

（待填）

## Phase 6 — 研究记录/台账

（待填）

## Phase 7 — 交叉复核

（待填）

## Phase 8 — 修复

（待填）

## Phase 9 — rebase/PR

（待填）

## 存在性断言（runbook 步骤 6，最后提交前执行）

（待填）
