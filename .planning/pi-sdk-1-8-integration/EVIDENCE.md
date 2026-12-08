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

（待填）

## Phase 2 — 常量与破坏性变更适配

（待填）

## Phase 3 — appendUsage 接入

（待填）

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
