# BASELINE — pi-sdk-1-10-and-fixture-sync

Captured: 2026-12-16（worktree `../exp-rs-pi-sdk-1-10-and-fixture-sync`，branch `zcode/pi-sdk-1-10-and-fixture-sync`）。宿主：Linux x86_64（CachyOS，git 2.56.1 族）。

## 1. git 基线

| 项 | 值 |
| --- | --- |
| `git fetch origin --prune` | exit 0 |
| `origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd`（GOAL 捕获基线 `239ce0303` 之后前移） |
| `git log --oneline 239ce0303..origin/master` | 60 个提交（#2512…#2541 区间合并；完整清单见本节末） |
| 其中触碰本 track 写范围的提交 | **0 个**（`git log --oneline 239ce0303..origin/master -- <write-scope pathspecs>` 输出为空） |
| worktree HEAD | `9af771a925` "Merge pull request #2541 from WindWang2/devin/1797434762-duplicate-claims" |
| 本地主仓 master | `9b8018da1c`（落后 origin/master，master 只读不动） |

60 提交全表（oneline）：`9af771a925`(merge #2541) `05297f9a9b` fix(state): reject duplicate claim paths `feb6ecfc12`(merge #2540) `6c951d4c28` fix(state): preserve fractional acquisition instants `adf636c02c`(merge #2539) `3a84b2db3d` fix(state): truncate canonical temporal refs `28d13f2ff8`(merge #2538) `5b702a7fc5` fix(state): source SAR modality inference `13cdf1214c`(merge #2537) `3bcc258315` test(science): align invalidation cache oracle `e1871864e7`(merge #2536) `a196b360e4` fix(science): bound zero capability limits `3342404037`(merge #2535) `555221928b` test(preflight): align fixture evidence contracts `44add0d2ff`(merge #2534) `aa3440c78c` fix(preflight): separate unmerged temporal scenes `53ea660f32`(merge #2533) `304a9955b2` fix(study): validate status accounting counts `2a4566aafa`(merge #2532) `73948baaf7` fix(study): reject negative legacy seeds `804683b8b2`(merge #2531) `4c52b7bbc3` fix(repair): distinguish invalid plans from tampering `e488f5b372`(merge #2530) `55e40a2ae0` fix(planner): reject multi-domain IR outputs `f7f8628a83`(merge #2529) `82505dda04` fix(planner): bound plan annotation arrays `9e5f75a94a`(merge #2528) `baa6586db2` fix(state): compare diff presence bits `10a6b6b628`(merge #2527) `968e12565c` fix(state): bound classifier sidecar arrays `6327c48155`(merge #2526) `87ffc132b8` fix(suitability): cap coarse temporal evidence `8d2d8c2ddb`(merge #2525) `34e448d6ef` fix(state): tolerate truncated band claims `b61f974cf5`(merge #2524) `2531d705c6` fix(recipes): deduplicate canonical lab aliases `1468d14c3d`(merge #2523) `85f3799a59` fix(contracts): report error source gaps `a817aa21ca`(merge #2522) `5f9aea6acd` test(planner): align unknown-domain oracle `37692f6868`(merge #2521) `8032685c1e` fix(planner): question unknown asset resolution `7f72b7c985`(merge #2520) `b06d01992e` fix(verify): compare wide grid counts safely `b1a440512e`(merge #2519) `b874282d72` fix(verification): reject empty provenance subjects `7cfe2be2de`(merge #2518) `2f35bdf053` fix(verification): judge nonfinite observations first `bade6ca01c`(merge #2517) `a2b953ec2a` fix(verification): explain dB domain consequences `370ddac562`(merge #2516) `8ea0070e33` fix(verification): reject wrong-typed relational references `c1e6defc28`(merge #2515) `34903cd7c8` fix(workflow): reject wrong-typed V1 params `4fd4911a7c`(merge #2514) `7604c42daf` fix(workflow): protect aliased IR2 input parameters `d06e1f0394`(merge #2513) `849c316a71` fix(workflow): generate safe repair adapter ids `1d90278137`(merge #2512) `6e06eb2465` fix(workflow): clamp restored run progress。全部为 workflow/state/planner/science 域，不触 Pi 面。

## 2. gh 登录态与开放 PR 文件级比对

- `gh auth status` → exit 0，已登录 `WindWang2`（Linux 主机，GOAL 中 PowerShell `$env:APPDATA` 步骤为 Windows 专用，本机不适用，记 DECISIONS D-002）。
- 对话开始时的首次 `gh pr list --state open` → `[]`（0 个）。
- Phase 0 子代理 #1 复核时（同日稍后）→ 1 个：**#2542** `devin/1797434909-cancel-notification` "fix(workflow): publish cancelling state"，files = `src/workflow/workflow_run_coordinator.cpp` + `tests/test_workflow_cancel.cpp`。
- 与本 track 写范围（`pi/product-runtime/**`、`scripts/prepare_pi_runtime.py`、`src/agent/runtime/pi_process.cpp`、`scripts/pi_p4_acceptance.py`、`tests/test_python_agent_gui_delivery.cpp`、`tests/test_pi_*`、`pi/exp-rs-spatial.ts`、`pi/test/**`、`pi/package.json`、`docs/…`）交集 = **∅**。无 PR 覆盖 Mission ≥ 50% → 继续。05-track（outputs-management-phase2）未开 PR，`pi/exp-rs-spatial.ts` 与 `pi/mcp_bridge.ts` 的重叠协调在 Phase 0 无需剔除文件（记 DECISIONS D-003）。

## 3. 上游差异盘点：三段 CHANGELOG（来源 = npm tarball 内 `CHANGELOG.md`，独立下载解包于 `/tmp/pi-1.10.0-audit/`，sha256 `a8b6f0e05aa30d86a01151faea1a5571b894783fb4c2aefc181005a119f2a7f4`）

### [1.9.0] - 2026-12-09（tag `v1.9.0 = 1a6ac0bd5f435e21e35f1f9314ac24765664820d`）

小节：New Features / Added / Changed / Fixed。**Breaking Changes 小节不存在（为空）。**

- Added：Google AI Ultra plan 登录（`/login google-ai-ultra`，Gemini 4 Hydrogen/Neon/Carbon 与 Gemini 3.5 Flash-Lite）（#12614）；`pi.getAllTools()` 报告每工具 `outputSchema`；codemode 脚本可调 `api(...)`（namespace 签名 / 按名查工具 / `{query, namespace?}` 搜索，紧凑 TypeScript 输出）；`/model` `/scoped-models` 显示并按 `rank` 匹配模型 `label`（#12926）。
- Changed：codemode 描述缩短约三分之一，引导先用 `api()` 查找；`codemode.inlineBudget` 默认 0（原 3000）；`codemode.mode` on 时只有解析为值的声明工具描述以 "resolves to" 结尾（每工具省约 13 token）；codemode 中大小写/标点变体名（`tools.Bash`、`tools.MCP__Docs__search`）改为调用唯一匹配工具并等待其 MCP server，而非 "Did you mean" 失败；`/model` `/llama` 标注 llama.cpp 模型来源 preset/models-dir/hf cache（#12926）。
- Fixed（产品相关）：`searchTools(query, { namespace })` 排名修复；MCP `direct` 暴露工具含 provider 拒绝的参数名（`$vectorSearch`）时全请求失败 → 改经 codemode 触达；llama.cpp `LLAMA_BASE_URL`-only 配置模型列表为空（#12096）；`ProviderModelConfig` 导出类型缺 `samplingParamsByThinkingLevel`/classifier `compat`（`pi.registerProvider()` 本就应用）；非法 `keybindings.json` 静默忽略 → 有报错（#12735）；`pi update` 对 `autoload: false` 项目包装另装副本（#12714）；stdio MCP server 的 wrapper/辅助进程比自行退出的 server 活得更久；MCP OAuth callback server 对非 URL 请求 target 抛异常 → 回 400。
- **产品面评估**：无 TUI/无 provider 直连/无 codemode（wrapper `noTools:"all"` + `excludeTools` 全禁 + loadout 断言）→ 全部 no-op。

### [1.9.1] - 2026-12-10（tag `v1.9.1 = 85d8aa1104042064da11f68c1f77cbd931dbb769`）

小节：New Features / Changed / Fixed。**Breaking Changes 小节不存在（为空）。**

- Changed：system prompt 新增 `model` section 命名当前模型（跟随切换；否则 Qwen4 35B A3B 约半数 agent 轮次跳过推理）；Radius 默认 `deepseek-v4.1-flash`，`balanced` 虚拟模型退役。
- Fixed：`/export` `/share` `--export` 会话头 token/cost 用量与 `/session` 一致（#12762/12763）；长 transcript resize/redraw 慢（framed 行宽测量每次回退 `Intl.Segmenter`）（#12869/12883）；Bun 全局安装的 `pi update` 重置 launcher shebang；stdio server launcher 退出后残留进程持握输出导致 pi 退出/`/reload`/禁用 server 挂死 → 约 2.5 秒放弃（#12749）；Windows 上经 wrapper（`cmd /c x.bat`、`npx`）启动的 MCP server 在 pi 退出时残留（#12749）。
- **产品面评估**：system prompt 变化影响 wrapper 的 system prompt 清洗边界（采集侧已按 sections 清洗 owned 路径，1.8.0 起 cwd 无条件嵌入；`model` section 为新增 section，清洗逻辑按 section 遍历不区分内容 → 无需改动，由既有测试覆盖）；其余为 TUI/MCP-server 生命周期路径，wrapper 不经过。

### [1.10.0] - 2026-12-11（tag `v1.10.0 = 23b38e60d3506a7fefc2b31db65e680f4d7a8350`）

小节：New Features / **Breaking Changes（非空，1 条）** / Added / Changed / Fixed。

- **Breaking Changes（GOAL 前提修正：1.10.0 并非"无 Breaking Changes 条目"）**，逐字：
  > The `codemode` tool's `reachesTools` returns no tools: its scripts wait for tools that are still coming through pending namespaces, so an extension that registers tools late from its `tool_call` handler no longer learns which tools a script names. Declare such tools' namespace with `pi.registerPendingNamespace()` instead
- **判定**：唯一 BC 触及 codemode 扩展 API（`reachesTools` 返回值语义）。产品 wrapper 完全禁用 codemode（`breaking-changes-1-8.test.mjs` 的 loadout/noTools/excludeTools 断言仍在）；桥接 `exp-rs-spatial.ts` 无 codemode 依赖 → **对产品面与桥接面均 no-op**。升级风险维持"低"，但 GOAL"三段均无 Breaking Changes 条目"的前提与事实不符，如实修正（DECISIONS D-006）。
- Added：**`pi.registerPendingNamespace(namespace, ready)` 与 `pi.getPendingNamespaces()`**（"declare a tool namespace whose tools are still coming, named `<namespace>__<tool>`; `ready` resolves once they are registered or rejects with why they will not come"）；GPT-6.3 Astra（`gpt-6.3-astra`）加入 openai/openai-codex providers（拒绝 reasoning effort none/minimal）。
- Changed：codemode 脚本不再在启动前等待可能触达的 MCP server——带 `codemode`/`deferred` 工具的 server 在连接而未注册工具期间是 pending namespace；启动 intro 移除；长 transcript 常规渲染提速（5 万行约 8ms vs 57ms）（#6665/12991）；非 ASCII 文本 wrap/truncate/overlay 合成跳过 `Intl.Segmenter` 提速（#6665/12990）。
- Fixed：模型切换后 system prompt `model` section 残留旧名（`before_agent_start` …）；llama.cpp thinking levels（`chat_template_caps.reasoning_effort_levels`）（#10702/12992/12994）；cache miss notice 在 cache warming 后错误归因模型切换（provider 返回 ID 与配置 ID 大小写/连字符不同，如 GitHub Copilot `claude-opus-5.5` 实为 `claude-opus-5-5`）（#13009/13024）；同一 `AGENTS.md` 经 symlink 或 Windows 大小写差异被重复注入 system prompt（#13004/12534/8116/13027）；Qwen Token Plan thinking toggle 模型（qwen3.8/DeepSeek V4/Kimi K3.1）把 `off` 变 `low`（#12996/13023）。
- **产品面评估**：wrapper 无 TUI/无 cache-warming（`cacheWarming:"off"` 门控）/system prompt 采集按 section 清洗 → 全部 no-op 或由既有测试覆盖。

## 4. `registerPendingNamespace` / `getPendingNamespaces` 签名（1.10.0 包内 `dist/core/extensions/types.d.ts`）

主定义（1358-1367 行，逐字）：

```ts
    /**
     * Declare a namespace whose tools are still coming, until `ready` settles, for example the tools of an MCP server
     * on its first connect: `ready` resolves once the tools are registered, or rejects with why they will not come. The
     * tools must be named `&lt;namespace.name&gt;__&lt;tool&gt;`. The `codemode` section lists the namespace as connecting while
     * none of its tools are there, and a codemode script may call its tools before they are registered: the call waits
     * for them, a minute at most. Declaring a name again replaces the earlier declaration.
     */
    registerPendingNamespace(namespace: ToolNamespace, ready: Promise&lt;unknown&gt;): void;
    /** The namespaces declared with {@link registerPendingNamespaces} that are still pending. */
    getPendingNamespaces(): PendingNamespace[];
```

`PendingNamespace`（455-464 行）：`{ namespace: ToolNamespace; ready: Promise&lt;void&gt; }`。`ToolNamespace`（437 行起）：`{ name: string; aliases?: readonly string[]; description?: string; instructions?: … }`（`name` 例：`mcp__docs`）。

实现（`dist/core/extensions/loader.js:355`）：`runtime.pendingNamespaces.set(namespace.name, entry)`，`ready.then(end, end)` settle 后自动移除；**注册时无工具名前缀校验**。

消费方（rg 全 dist）：仅 codemode（`dist/extensions/codemode/execute.js` + worker：脚本调用未注册工具时经 `pendingNamespaceOf(name, names)` 等待，`PENDING_WAIT_MS` 至多约 1 分钟）、MCP 扩展列表（`dist/extensions/mcp/index.js:1110`）。**匹配规则（`@earendil-works/pi-codemode@1.10.0` `dist/names.js:34`，逐字）**：

```js
export function pendingNamespaceOf(name, namespaces) {
    let found;
    for (const namespace of namespaces) {
        if (name.startsWith(`${namespace}__`) && namespace.length > (found?.length ?? -1))
            found = namespace;
    }
    return found;
}
```

→ 严格 `<namespace>__` 前缀匹配。桥接工具名（`mcp_bridge.ts:98` `piToolName`，**只读文件 → 05**）为 `"exprs_" + mcpName.replace(/[^a-zA-Z0-9_-]/g, "_")`（单下划线），如 `exprs_spatial_raster_inspect`。**结论**：本 track 内工具前缀不可改（`mcp_bridge.ts` 只读 + `tests/surface_diff_snapshot.json` 快照契约在范围外），声明 namespace `exprs` 可落在 1.10.0 的声明/查询/连接中展示与 ready 拒绝路径上，但 codemode 严格 `__` 等待对 `exprs_`（单下划线）工具名不触发——契约缺口如实记录（DECISIONS D-007），完整 codemode 等待语义以 `exprs__` 改名为前提，归 05 之后的协调。

## 5. 供应链值（npm registry，2026-12-16 查询）

| 项 | 值 |
| --- | --- |
| `dist-tags.latest` | `1.10.0` |
| `time` | 1.8.0 = 2026-12-03T12:40:45.354Z；1.9.0 = 2026-12-09T21:09:27.838Z；1.9.1 = 2026-12-10T21:52:16.716Z；1.10.0 = 2026-12-11T22:25:19.042Z |
| `gitHead`（1.10.0） | registry 元数据未发布（与 1.8.0 同）→ 版本锚定用上游 git tag：`v1.10.0 = 23b38e60d3506a7fefc2b31db65e680f4d7a8350`（`git ls-remote --tags`，对照 `v1.8.0 = 867444aa…`、`v1.9.0 = 1a6ac0bd…`、`v1.9.1 = 85d8aa11…`） |
| codeload 源归档 sha256（v1.10.0） | `1545d321b325bb6238df18be7bd8f0e28222265b500eccb22ea47ea564c9bafd`（已下载 `/tmp/pi-110-src/pi-1.10.0.tar.gz` 实测） |
| npm `dist.integrity`（1.10.0） | `sha512-9300XHCA+1ZeRH8QeDhA2JVKhDhRAtyUZ5/goIzDMy0dfmNH+K4/wtLZczrSy10KyULW3c2a6E8XLmHqr6rArg==` |
| `dist.tarball` | `https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.10.0.tgz` |
| tarball 实测 sha256 | `a8b6f0e05aa30d86a01151faea1a5571b894783fb4c2aefc181005a119f2a7f4`（仅本地核对用，非锁值） |
| SRI 复核 | 已下载 tarball raw 字节 sha512-base64 == registry `dist.integrity`（逐字一致） |
| `engines.node`（1.10.0） | `>=22.19.0`（**与 1.7.0/1.8.0 完全一致** → 无 Node 停止条件；产品钉定 Node 24.22.3 继续满足） |
| 1.10.0 dependencies（直接） | diff 8.0.4, jiti 2.7.0, yaml 2.9.0, chalk 6.0.0, ignore 7.0.8, semver 7.8.5, undici 8.12.4, typebox 1.3.27, minimatch 11.0.9, cross-spawn 7.1.2, highlight.js 10.7.3, quickjs-wasi 3.6.2, lovely-mermaid 0.3.3, brace-expansion 5.0.12, hosted-git-info 9.0.3, proper-lockfile 4.1.2, **@earendil-works/pi-ai 1.10.0, pi-mcp 1.10.0, pi-tui 1.10.0, pi-schema 1.10.0, pi-codemode 1.10.0, pi-agent-core 1.10.0**, @silvia-odwyer/photon-node 0.3.4 |
| 与 1.8.0 dependencies 对比 | 第三方（非 pi-*）依赖集合**逐包同版本**（16 包全同）→ 供应链变化面 = 6 个 pi-* 闭包自身 |
| Node 归档（linux-x64 24.22.3） | `node-v24.22.3-linux-x64.tar.gz` sha256 `061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2`（== `vendor/node/runtime.lock.json` 钉定值；已下载 `/tmp/pi-node-archive/`） |
| 本机 Node | v24.21.0（≥22.19.0，CLI e2e 可用） |

## 6. AuthContext 补丁锚点核对（1.10.0 tarball，`/tmp/pi-1.10.0-audit/unpacked/package`）

- **dist 锚点**：`dist/core/model-runtime.js` 4 个 before 锚点 + `dist/core/model-runtime.d.ts` 3 个 before 锚点，全部 `grep -cF` == **1**（恰好一次）。
- `dist/core/model-runtime.d.ts` sha256 = `9afd3e379b8fa12030075dbc6c983cc8652bd7c3a41ccd7e4d9e10b8c5017758` == 1.8.0 manifest `before_sha256` → **d.ts 与 1.8.0 逐字节相同**，其 before/after 哈希零改动。
- `dist/core/model-runtime.js` sha256 = `e1fda34a4e82e1062442b7bda82d8cf7d443cbf4a8a05d5d7a1b7bfa3111f0f5` ≠ 1.8.0 的 `0f05531e…` → **js 有上游变化**：manifest `before_sha256` 更新为上值；replacements 文本不变；`after_sha256` 在补丁应用后重算；`dist.patch` 统一 diff 对 1.10.0 上下文重新生成并更新 `dist_patch_sha256`。
- 源锚点：`packages/coding-agent/src/core/model-runtime.ts` @ v1.10.0 sha256 = `0ef67e915213660f47f1f795bd609067ba4537c963b36d849a24d7f3e0412fa3` ≠ 1.8.0 manifest `upstream_source_sha256 = 696c1d1a…` → **源文件有上游变化**：source patch 需在 1.10.0 源字节上验证应用（锚点上下文），`upstream_source_sha256`/`patched_source_sha256` 重算。
- `upstream_source_sha256`/`patched_source_sha256` 在仓库内无代码消费方（rg 零命中 tests/scripts）→ 纯评审元数据更新，无功能耦合。

## 7. 夹具硬编码盘点（主代理 rg + 子代理 #1 独立复核，双源一致）

### 命令 A（GOAL Phase 0 第 6 步，逐字）

```
scripts/pi_p4_acceptance.py:210:        "sdk": {"pi_version": "1.7.0", "node_version": "24.22.3"},
tests/test_python_agent_gui_delivery.cpp:684:      QStringLiteral( "vendor/pi/pi-1.7.0-runtime.lock.json" ),
tests/test_python_agent_gui_delivery.cpp:715:      { QStringLiteral( "pi_version" ), QStringLiteral( "1.7.0" ) },
tests/test_python_agent_gui_delivery.cpp:756:        { QStringLiteral( "pi_version" ), QStringLiteral( "1.7.0" ) },
tests/test_python_agent_gui_delivery.cpp:930:    metadata: { nodeVersion: '24.22.3', piVersion: '1.7.0', sdkReceiptSha256 },
tests/test_python_agent_gui_delivery.cpp:1240:      { QStringLiteral( "pi_version" ), QStringLiteral( "1.7.0" ) },
tests/test_python_agent_gui_delivery.cpp:1520:    { QStringLiteral( "pi_version" ), QStringLiteral( "1.7.0" ) },
```

`tests/test_pi_p4_real_model.py`、`scripts/pi_p5_release_probe.ps1`：存在但 0 命中。合计 **7 命中**（C++ 夹具 6 + Python 驱动报告字段 1），与 GOAL 前提一致，其中 `:684` 引用的 `vendor/pi/pi-1.7.0-runtime.lock.json` 已不存在（当前为 `pi-1.8.0-runtime.lock.json`）。

### 产品钉定常量与全部 1.8.0 字面量（Phase 1/2/3 同步清单）

| 位置 | 内容 | 处置 |
| --- | --- | --- |
| `pi/product-runtime/controlled-session.mjs:9` | `export const PI_VERSION = "1.8.0"` | → 1.10.0（唯一来源） |
| `pi/product-runtime/controlled-session.mjs:119,187` | 注释中 `1.8.0` 字面量 | 改写（gate 1 清零） |
| `pi/product-runtime/checkpoint.mjs:9` | `export const CHECKPOINT_PI_VERSION = "1.8.0"` | → 1.10.0 |
| `pi/product-runtime/checkpoint.mjs:3` | 注释 `1.8.0` | 改写（gate 1 清零） |
| `pi/product-runtime/protocol.mjs:68` | 注释 `1.8.0` | 改写（gate 1 清零） |
| `pi/product-runtime/main.mjs`、`checkpoint_migrate.mjs` | 0 命中 | 不动 |
| `src/agent/runtime/pi_process.cpp:265,:557` | receipt verify / handshake `"1.8.0"` | → 1.10.0（gate 1 的 4 命中源） |
| `src/agent/runtime/conversation_checkpoint_store.cpp:50-51` | `kPinnedPiVersion="1.8.0"` / `kLegacyPiVersion="1.7.0"`；:50 注释自述契约 "the pinned value must move together with src/agent/runtime/pi_process.cpp and the vendor lock"；:187 注释 1.7.0/1.8.0 | 常量两档移动 1.10.0/1.8.0（GOAL 列为 read-only，但该文件自身契约强制同步；1.8.0 track 同款先例 D-005 → 记 DECISIONS D-008） |
| `src/agent/runtime/pi_conversation_runtime.cpp:22` | `kPinnedPiVersion="1.8.0"` / `kLegacyPiVersion="1.7.0"`（注释：keep in step with store + pi_process） | 同步（:168 用 kPinnedPiVersion 比对 checkpoint piVersion，不动则 1.10.0 checkpoint 被拒） |
| `tests/test_pi_process.cpp` | 7 处 `1.8.0`（:95,:125,:145 夹具 JS ready/checkpoint 帧；:213,:235 receipt fixture；:735,:735/:770 断言） | 同步（`tests/test_pi_*` 在写范围） |
| `tests/test_conversation_checkpoint_store.cpp` | :42 默认参数、:327 注释、:349 断言 | 同步准入期望（范围外最小同步，1.8.0 track 先例 D-008） |
| `tests/test_pi_conversation_runtime.cpp` | 0 命中 | 不动 |
| `tests/test_r31_t02_gui.cpp` | :223 锁名 `pi-1.8.0-runtime.lock.json`、:253,:294,:465 版本 | 同步（守护测试钉死已删除锁名，不同步必红；1.8.0 track 先例 D-015） |
| `tests/test_python_agent_gui_delivery.cpp` | 6 处 `1.7.0` | **解耦**（Phase 2：单一来源读取） |
| `scripts/pi_p4_acceptance.py:210` | `"pi_version": "1.7.0"` | **解耦**（Phase 2） |
| `tests/test_pi_runtime_packaging.py:26,:29` | 锁名 + `assertEqual(pi["pi_version"], "1.8.0")` | 改为锁名 1.10.0 / 断言跟随单一来源（写范围） |
| `tests/test_pi_product_packaging.py` | 0 处版本字面量（经 `runtime.load_locks()` 动态读） | 不动 |
| `scripts/prepare_pi_runtime.py:81,:133` | 锁文件名两处 | → `pi-1.10.0-runtime.lock.json` |
| `pi/product-runtime/test/breaking-changes-1-8.test.mjs` | :67 `assert.equal(sdkPackage.version, "1.8.0")` 等 | 钉定断言 → 1.10.0（1.8.0 历史 BC 证明保留为不变量） |
| `pi/product-runtime/test/protocol.test.mjs` | :34,:79,:82,:129,:140,:314 | 同步 |
| `pi/product-runtime/test/checkpoint-protocol.test.mjs` | :18,:218 | 同步 |
| `pi/product-runtime/test/checkpoint-redaction.test.mjs` | :22 | 同步 |
| `pi/product-runtime/test/controlled-session.test.mjs` | :143,:170 注释（test/ 目录不被 gate 1 glob 覆盖） | 视准确性改写 |
| `pi/product-runtime/README.md:8,:125` | `1.8.0` 描述 | → 1.10.0 |
| `pi/README.md:7,:56,:70-72,:83` | 版本引用 | 现行钉定 → 1.10.0；历史"since 1.8.0"表述保留 |
| `pi/test/r41_c_e2e_pi_1_8.test.mjs`、`r41_c_session_dir.test.mjs` | `installedVersion === "1.8.0"` 钉定 | **保留为冻结 1.8.0 回归记录**（r40 先例 D-007）：devDependency 升 1.10.0 后诚实 skip，不删除不改断言 |
| `pi/package.json` devDependency | `1.8.0` | → `1.10.0` 精确版本 |
| `vendor/pi/README.md` | 锁名/版本引用 | → 1.10.0 |

## 8. Node 归档与构建环境

- `vendor/node/runtime.lock.json`：双平台钉定；本 track 在 Linux 宿主验证 → 用 `x86_64-unknown-linux-gnu` 条目（sha256 `061ec3e3…`，归档已就位）。Windows 归档条目不动。
- `build-logs/pi-vendor-cache/`（主仓）为空/不存在 → npm cache 从零构建（在线 prepare 时填充，随后 `--offline` 重建走同一缓存）。
- GOAL"Build entry"写 development preset `build-dev`：仓库 `CMakePresets.json` 在 Linux 上的开发 preset 实名待 Phase 4 configure 时核对（AGENTS.md 为 `linux-dev`）；configure exit code 一次记 EVIDENCE.md（D-009）。

## 9. 桥接 pending namespace 事实（Phase 3 设计输入）

- 1.10.0 ExtensionAPI：`registerPendingNamespace(namespace: ToolNamespace, ready: Promise<unknown>): void`；`getPendingNamespaces(): PendingNamespace[]`；`ToolNamespace = { name, aliases?, description?, instructions? }`。
- settle 语义：loader 存 map（key = namespace.name），`ready.then(end, end)` → resolve 或 reject 都把 entry 从 pending 表移除；重复声明同名替换前者。
- 消费方仅 codemode（等待约 1 分钟）+ MCP/连接列表展示；`pendingNamespaceOf` 严格 `<name>__` 前缀匹配（见 §4）。
- 桥接现状：`pi/exp-rs-spatial.ts` 无 `registerPendingNamespace` 引用（rg 0 命中）；工具注册在扩展 factory 内、spawn+handshake 之后；`session_shutdown` 时 `stopAllBridges()`；崩溃后懒重生由请求路径驱动，Pi 侧注册集保持 generation 1 不变（R25-C drift 机制守恒）。
- `tests/surface_diff_snapshot.json`（仓库根 tests/，范围外）存 MCP 侧原名；`piToolName` 映射在测试时应用（`pi/test/surface_snapshot.test.mjs:113-129`，pi/test 在写范围）。

## 10. 复核文档（Phase 0 第 4 步已读）

`review/PROMPT_DEFECTS.md` Part II（24 track × 24 维事实标准，L1/L2 约定与裁决规则）；`docs/agents/goal-template.md`（runbook + 存在性断言两命令原文）；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` §8（升级走专门 PR：锁/制品/SBOM/补丁/验收一次到位）与 §9（验收矩阵："SDK 与模型兼容 / 默认行为收口 / 依赖·许可"三行为 Phase 6 子代理 #3 核验基准）；`docs/development/pi-product-agent/implementation-ledger.md`（1.5.2→1.7.0→1.8.0 升级模式、AuthContext red/gred 流程、version admission table 两档移动惯例）；`.planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`「后续风险」（夹具 1.7.0 漂移预警原文 + O1-O4 范围外发现）；`.planning/pi-sdk-1-8-integration/PR_BODY.md`（Write-scope 声明先例：五项强耦合最小同步 + 测试逻辑零改动）与 BASELINE §5（引用面盘点模板）。
