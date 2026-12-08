# feat(pi): 产品运行时 SDK 1.7.0 → 1.8.0、破坏性变更适配与外部桥接对齐

## Summary

产品运行时 SDK `@earendil-works/pi-coding-agent` 1.7.0 → 1.8.0 一次到位：

- **WP A（SDK 升级制品）**：`vendor/pi/pi-1.8.0-runtime.lock.json`（上游 tag `v1.8.0 = 867444aa…`、源归档 sha256 `56f1db29…`、npm integrity `sha512-0ZsEDc+/…`）替换 1.7.0 锁；`patches/manifest.json` 仅 upstream 块（版本/commit/tarball/integrity）更新——AuthContext 补丁锚点在 1.8.0 的 source 与 dist 字节与 1.7.0 **逐字节相同**，补丁文件与其哈希零改动；`vendor/pi/package{,-lock}.json` 全部 `pi-*` 1.8.0（含 `pi-schema@1.8.0`）；`prepare_pi_runtime.py` 锁名同步。离线重建 exit 0，离线 stage 与在线 stage 16,199 文件 sha256 全量一致；notices 含 `pi-schema`；AuthContext red/green 在 1.8.0 上重做（未补丁闭包诱饵环境下授权 41 个 ambient 内置模型 = 红；补丁闭包 0 ambient = 绿）。
- **WP B（破坏性变更适配）**：三处 1.8.0 破坏性变更逐项核对，对产品 wrapper 全部 no-op 并有断言（`breaking-changes-1-8.test.mjs`）：会话构造仅 `SessionManager.inMemory`（`open(path, sessionDir?)` 零调用）；shell 三重禁用（`noTools:"all"` + `excludeTools` + loadout 断言，`SHELL_COMMAND_ENV_VAR` 零引用）；OpenRouter 零引用。钉定版本字面量全量同步：`PI_VERSION`/`pi_process.cpp` 收据+握手、`kPinnedPiVersion=1.8.0`/`kLegacyPiVersion=1.7.0` 两档准入（checkpoint store 与 runtime），Node 24.22.3 不动（1.8.0 engines 与 1.7.0 同为 `>=22.19.0`）。
- **pi.appendUsage() 接入（1.8.0 新 API）**：wrapper 装饰 `sessionManager.appendUsage`，记录以 usage 帧可选 `extraUsage` 字段透传（仅 5 键整数 usage；kind/provider/model/note 不出装配层）。隔离而非信任：extra 计入 `extra_usage_reports`/`extra_tokens` 独立字段、不并入既有 totals/reports，未使用时快照与 1.8.0 前逐字段一致；不可归因于活动 run 的记录丢弃、无效记录以 `INVALID_USAGE` 停 run；不计入 TOKEN 预算。传输层白名单 + 深度校验（extraUsage 必须恰为 `{usage:<5 键整数映射>}`），metrics 层双重防御。
- **WP C（外部桥接对齐）**：`pi/` devDependency → 1.8.0；桥接 e2e 在隔离 `PI_CODING_AGENT_DIR`（HOME 重定向 + 用户级 `~/.pi` 零写入断言）下用真实 1.8.0 CLI 完成（`pi/test/r41_c_e2e_pi_1_8.test.mjs`、`r41_c_session_dir.test.mjs`）；`pi/README.md` 新增 `mcp.json` `$schema` 节（MCP `2026-07-28` revision）；`docs/agent/pi-external-bridge.md` 与研究记录 `docs/research/2026-12-08-pi-1-8-upstream.md` 落盘。

## Tests

- Node/SDK 全套件（vendored stage node 24.22.3）：**tests 66 / pass 66 / fail 0 / skipped 0**（文档定稿后复跑）。
- Python 打包：**25/25 OK**。
- C++（offscreen，1.8.0 stage 供给，0 skip）：ctest `pi_process::|pi_conversation::|conversation_store::|Conversation metrics` → **100% passed out of 40**（47.7 s；套件按 `TEST_PREFIX` 注册 per-case 名，GOAL 字面 `-R 'test_pi_process|…'` 选 0 条为已知语义，见 EVIDENCE Phase 5 与 1.7.0 track 先例）。
- 桥接：r41 两测试 **2/2 pass，0 skip，exit 0**（真实 1.8.0 CLI + 真实 `surface_mcp_host`，隔离 agent dir）；`npm test`（pi/）→ **exit 0，105 tests / 104 pass / 0 fail / 1 诚实 skip**（`E3-B production host` NOT_EXECUTED：生产 app 二进制不在本 track 构建范围）；`no_drift` **4/4**。
- 全部证据为本地命令 + 退出码（EVIDENCE.md）；无 CI 证据（本 GOAL 禁引）。

## Write-scope 声明（字面清单之外的最小改动）

按 GOAL 决策记录（`.planning/pi-sdk-1-8-integration/DECISIONS.md`），以下改动超出字面 Write scope，均为钉定版本移动的强耦合最小同步，测试逻辑零改动：

1. `src/agent/runtime/conversation_checkpoint_store.cpp` — `kPinnedPiVersion/kLegacyPiVersion` 常量移动（该文件 :45 注释自身契约要求与 pi_process.cpp/vendor lock 同步；D-005）。
2. `tests/test_conversation_checkpoint_store.cpp` — 版本字面量与准入期望表同步（1.8.0=pinned full、1.7.0=legacy history-only、1.5.2 降档 unsupported；D-008）。
3. `tests/test_conversation_metrics.cpp` — 新增 1 个 TEST_CASE 覆盖新 `extra_usage_reports`/`extra_tokens` 隔离字段（实现文件在 Write scope，其新行为需 C++ 回归保护；D-013）。
4. `tests/test_r31_t02_gui.cpp` — recipe 锁名 + 4 处版本字面量同步（原断言钉死已删除的 1.7.0 锁与 1.7.0 receipts，不同步则升级后该守护测试必红；D-015）。
5. `docs/development/pi-product-agent/implementation-ledger.md` — 追加 1.8.0 升级节（台账惯例，与 1.7.0 节同格式）。

另有 D-014：D-009 原前提（"SDK 不内部调用 appendUsage"）经审查修正——1.8.0 cache-warmer 有内部调用，wrapper 以 `cacheWarming:"off"` 门控；即便开启，cache_warm 用量归入 `extraUsage` 仍是正确分类而非双计。

## 未完成项清单

无。1.8.0 升级完整落地；P4/P5（真实模型验收、Windows 可见发布验收）按方案归属后续 track，不在本升级声明范围内。
