## feat(pi): 产品运行时 SDK 1.5.2 → 1.7.0、checkpoint 版本迁移与外部桥接对齐

Track: `zcode/pi-sdk-1-7-integration` · 基线 `origin/master@c728cf9a80` · 全部证据为本地验证（无 CI），逐条命令与退出码见 `.planning/pi-sdk-1-7-integration/EVIDENCE.md`。

### 动机

- **安全**：1.6.0 将 `undici` 升至 8.12.4（GHSA-mqg3-3v4r-cm32 等六条安全公告），产品网络栈随 SDK 闭包发布。
- **上游面**：1.7.0 删除 `enableInstallTelemetry` / `PI_TELEMETRY`，并以 `diagnostics` 返回 `models.json` 错误；1.6.1 以 `notices.*` 取代 `showCacheMissNotices`（产品零引用，无需迁移）。
- **语义**：升级后旧 1.5.2 检查点会被整体拒绝，而 P3 设计本意是"恢复只显示历史、不提交 prompt、不重放原生任务"——正确迁移是降级为 history-only，而非让新 SDK 加载旧会话树。

### 主要变更

1. **SDK 锁与补丁**（`vendor/pi`、`vendor/node`、`scripts/prepare_pi_runtime.py`）
   - `pi-1.7.0-runtime.lock.json`：上游 `v1.7.0 = fb0fe823…`，npm integrity `sha512-opRelA1oq…`，源码归档 sha256 `5b665fc6…`；闭包 123 包（undici 8.12.4 实证）。
   - AuthContext 补丁对 1.7.0 发行字节重生成：四个 dist 锚点逐字未动、d.ts 与 1.5.2 逐字节一致（patch 后哈希复用）、`source.patch` 哈希不变；manifest 全部 hash 重钉。
   - Node 维持 24.22.3（1.5.2→1.7.0 engines 均 ≥22.19.0）；新增官方 linux-x64 归档使同一 recipe 可在 Linux 构建宿主校验（Windows 仍是唯一发布目标；C++ verify 与 `SICNU_BUNDLE_PI` 不变）。
   - 离线重建 exit 0（16,167 文件全量收据校验）+ relocated smoke exit 0。
2. **Wrapper/宿主适配**（`pi/product-runtime/**`、`src/agent/runtime/pi_process.cpp`）
   - 四处置常量同步 1.7.0；`enableInstallTelemetry`/`PI_TELEMETRY` 全仓零引用（负例守卫改为断言遥测键不存在）。
   - 1.7.0 在系统提示 sections 无条件嵌入会话 cwd → 采集边界以 `sicnu-product-owned` 令牌清洗（与 `header.cwd` 契约一致）。
   - 设置诊断排空后拒绝会话（不"降级运行"）；`diagnostics()` 暴露有界快照。
3. **checkpoint 版本迁移**（`conversation_checkpoint_store.*`、`pi_conversation_runtime.*`、`agent_conversation_runtime.h`、`checkpoint_migrate.mjs`、Dock）
   - store 准入表：钉定 → full；1.5.2 → history-only（`restoreMode`/`migratedFrom`，旧落盘文件按 piVersion 派生）；更高 → `checkpoint-newer-than-runtime`；其它 → `checkpoint-unsupported-version`；拒绝不改写既有记录（SHA 不变有测试）。history-only 只绑定 `projectId`/`conversationId`：真实 1.5.2 记录携带的是 1.5.2 的 receipt/prompt/toolRevision（D-018，对抗审查 R2-1 修复），runtime 相关字段仅做结构校验，full 恢复保持严格五元绑定。
   - `checkpoint_migrate.mjs` 导出 `migrateCheckpoint`（准入策略由宿主提供，模块无历史版本字面量）：history-only 投影 + `droppedEntries`；篡改/越界按类型拒绝。8/8 Node 测试。
   - `restoreHistoryOnly` 只呈现历史：`startSession` 调用次数 = 0（spy 断言）、零模型请求；`startSession` 对 legacy 检查点以 `checkpoint_history_only` 拒绝（进程未创建）。Dock 三态文案双语（完整恢复 / 只读历史 / 版本拒绝，4 条新文案含 zh_CN 翻译）。
4. **外部桥接对齐 1.7.0**（`pi/test/r40_*`、`pi/README.md`、`docs/agent/pi-external-bridge.md`）
   - e2e：1.7.0 CLI（devDependency 精确钉定）加载真实扩展、经桥接驱动真实 `surface_mcp_host`，隔离 `PI_CODING_AGENT_DIR` + `--agent-dir`，用户级 `~/.pi` 快照前后一致，夹具模型仅回环。
   - `r40_c_agent_dir_isolation`：两种目录形态的隔离证明；`no_drift` 4/4。
   - knowledge 与算子目录抽查对齐（`capability-temporal.md` 归 #2242/#2247，本 track 不触碰）。

### 验证矩阵（本地，全部有命令+退出码）

| 验证 | 结果 |
| --- | --- |
| AuthContext red/green（gate 2） | 未补丁闭包 exit 1（ambient 授权）；补丁闭包 exit 0 |
| 离线重建 + smoke（gate 2） | exit 0 / exit 0 |
| Node/SDK 全套件（gate 3） | 53 + 9 = **62 项，0 失败 0 跳过**（staged Node 24.22.3；修复后终跑） |
| ctest（gate 3，C++ 三族） | **34/34，100% passed，0 skipped**（provisioned 环境：`SICNU_TEST_PI_NODE` + `SICNU_TEST_PI_PRODUCT_PREFIX`）；gate 原文的 literal regex 选择 0 项（用例按 `TEST_PREFIX` 注册为 `pi_process::` 等），等价命令为 `-R 'pi_process::\|pi_conversation::\|conversation_store::'`，两者均如实记录于 EVIDENCE Phase 5 |
| 打包测试（gate 4） | 25/25 OK |
| 已删除设置零引用 / diagnostics 测试（gate 5） | 0 / 3 |
| 迁移与准入夹具（gate 6） | migrate 9/9（含真实 legacy 绑定用例）；store `restoreMode==history-only && migratedFrom=="1.5.2"`、`checkpoint-newer-than-runtime`、SHA 不变、真实 1.5.2 runtime 事实可恢复且 pinned 异绑定仍拒绝；runtime `startSession==0` |
| 桥接（gate 7） | r40 e2e + isolation exit 0；`npm test` 0 失败；`no_drift` exit 0；`pi/README.md` 1.7.0 ≥1 |
| 审查（gate 8） | 三份独立审查写入 REVIEW_LOG.md：P0=0、P1=0；对抗审查 R2-1（真实 1.5.2 记录被五元绑定拒绝）与规范审查 R3-1/R3-2/R3-3 均已修复并回归（`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0） |

### 已声明的边界

- `checkpoint_migrate.mjs` 不进入已安装产品 payload（四文件 wrapper receipt 不变；`scripts/prepare_pi_product.py` 与 `pi_process.cpp` 的产品文件清单按 write scope 不改）；产品恢复路径以只读显示呈现 legacy 历史，迁移能力与类型化契约由 Node 模块及其套件承载。
- P4（真实模型）/ P5（可见 Windows 发布验收）按方案归属后续验收，不在本 PR 声明。
- Windows 目标的离线重建在 Linux 宿主上以 `--node-archive`（官方 linux-x64 归档）执行；win-x64 ZIP 路径与发布目标保持钉定，未在本宿主执行（not-executed，见 EVIDENCE）。

Do not merge. 未完成项：无（Completion gate 1–9 全部达成后才会建 PR；如有遗留将在此顶部列出）。
