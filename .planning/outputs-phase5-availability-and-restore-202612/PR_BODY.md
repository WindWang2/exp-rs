# 产物管理五期 —— 加密导出的后端探测、下载中心恢复点与可回收产物提示

> **未使用 CI，验收全部来自本地命令**（本仓库 track 纪律）：每条能力声明对应
> `.planning/outputs-phase5-availability-and-restore-202612/EVIDENCE.md` 中的本地命令 + 退出码；
> 未执行项在 EVIDENCE 中明确标注 `not-executed`。

## 概览（GOAL 05 五期 · 三个工作包面 + 文档）

继续产物管理四期留下的三处"已交付但不够可用"：

1. **加密导出的后端可用性（WP A）** —— 新增 `outputs pack --check-backend`：不接触任何用户数据，stdout 输出 `sicnu.crypto-backend-status/1` JSON（后端名 / 是否可用 / 缺失项 / 工具版本 / 三条可执行的下一步），退出码 0（可用）/ 5（`MISSING_DEPENDENCY`）。打包/解包因后端失败时，错误四元组的 hint 升级为同一探测结果 + 三条下一步（不再是"装个 openssl 就行"的笼统提示）。探测与诊断改进只落在 `output_crypto` 的现有后端接缝上——**不新增任何加密后端实现、不改容器格式**。
2. **恢复点记录（WP B）** —— `output_export` 的导出流程新增 `RestorePointEvent` 钩子（Qt-free，ExportOptions 回调，零成本缺省）：导出开始（running）/ 完成（ok|partial）/ 中断（failed|cancelled）三个时点触发。下载中心新增实例无关的静态记录器把事件落进 `sicnu.download-history/1`（追加 `kind: restore-point` 字段，向后兼容——旧文档无该键，旧记录视为普通导出）。
3. **下载中心恢复点视图（WP C）** —— 「恢复点 / Restore points」视图 + 三个动作：**校验既有导出**（复用 `verifyExportedTree` 的 size+sha256 链）、**重新导出到同一目标**（目标 100% 是本产品导出物——manifest 可解析且每个文件都在清单内——才原位替换；存在任何清单之外的文件/symbolic link 一律不覆盖，改走 dock 既有的时间戳同级目录路径并提示）、**清理中断的导出**（只删 `.exp-rs-export-*` 产品标记目录；带 manifest 的还要求内容全在清单内；外来目录拒绝并提示"该目录不是由导出创建"）。
4. **可回收产物提示与决策事实（WP D）** —— Data Doctor 体检摘要新增一行「Recoverable temp products: N item(s) / X MiB / 可回收的临时产物」（复用 `output_retention` 评估入口，纯 dry-run，≤5 s 预算，超时如实显示）；`output_retention` 新增结构化输出（temp 统计 + "自上次评估以来新增 temp"delta + `sicnu.retention-eval-state/1` sidecar）；`docs/security/export-encryption.md` 新增**「后端可用性与决策所需事实」**一节——加密后端选型（进程内 OpenSSL / vcpkg openssl / libsodium / 维持现状）的许可证、平台覆盖、包体增量、Qt 6.8 关系逐项列表，每行要么带官方文档链接，要么如实标注 `not-verified`，把 #2873 D-1 的人工决策所需事实备齐。

**不新增第三方依赖、不改 `.github`、不触碰 `pi/` `vendor/` `cmake/`（gate 7 有零 diff 断言）。**

## 变更清单

| 文件 | 内容 |
| --- | --- |
| `src/processing/framework/output_crypto.{h,cpp}` | `CryptoBackendStatus` + `probeCryptoBackend()`（诊断探测，不经加密路径缓存）；（收尾时补 commit 级明细） |
| `src/cli/outputs_crypto_commands.{h,cpp}`* | `--check-backend` 子功能 + `vaultFailure` hint 升级（*仅 .cpp 实际改动） |
| `src/processing/framework/output_export.{h,cpp}` | `RestorePointEvent` + `ExportOptions::onRestorePoint` 钩子（导出主体零逻辑改动，公共函数变薄包装） |
| `src/agent/widgets/download_center_widget.{h,cpp}` | kind/error 字段、静态/实例恢复点记录器、恢复点视图 + 三动作、showEvent 重载 |
| `src/agent/widgets/results_panel_widget.cpp` | 唯一改动点：导出启动接缝安装恢复点钩子（DECISIONS D-4） |
| `src/processing/framework/output_retention.{h,cpp}` | `RetentionTempStats` / `RetentionEvalDelta` / `RetentionEvalState` + 三个纯函数与 sidecar 存取 |
| `src/app/dialogs/data_doctor_dialog.cpp` | 摘要追加可回收临时产物行（池任务内计算、GUI 线程折叠进摘要） |
| `tests/test_output_crypto_backend_probe.cpp`（新） | 探测：可用路径 / 空-目录假 PATH 不可用路径 / 不读缓存 |
| `tests/test_download_center_restore.cpp`（新） | 三种结局恢复点记录 + 校验/重导出/清理视图契约（gate 3/4） |
| `tests/cli_outputs_crypto.py`（扩展） | `--check-backend` 11 项契约 check |
| `tests/test_output_export_convert.cpp`（受裁追加） | gate 3 的 Qt-free 载体：恢复点钩子三种结局用例（DECISIONS D-8/D-16） |
| `tests/test_output_retention.cpp`、`tests/test_data_doctor_dialog.cpp`（受裁追加） | WP-D 统计/delta/sidecar 用例；Doctor 摘要 hint 用例（DECISIONS D-8） |
| `tests/CMakeLists.txt` | 仅追加两个注册块（test_output_crypto_backend_probe / test_download_center_restore） |
| `resources/translations/sicnu_zh_CN.ts` | 新字符串 zh_CN 条目（DownloadCenterWidget 17 / DataDoctorDialog 5 / QObject 11） |
| `docs/cli/outputs.md`、`docs/agent/output-retention.md`、`docs/security/export-encryption.md` | `--check-backend` 节；结构化输出/提示节；「后端可用性与决策所需事实」 |

## 验收证据（摘要 — 全文见 EVIDENCE.md）

**重要 — master 红缺陷（D-16）**：本 track 开发期间，`origin/master`（`12906c22f`）上存在两个先行缺陷（均由开放 PR #3003 修复、其持有文件在本 track 只读/让位）：`libqgis_gui.so` moc 符号多重定义，以及 `src/plugins/host/plugin_host_proxies.cpp` 的 RSOperator 不完整类型。**stash A/B 实证**：清空本 track 全部改动后纯 master 重建同一目标，同一链接失败（EVIDENCE「master 红缺陷记录」）。传导面：一切传递依赖 qgis_gui 的目标——包括 `sicnu_geo_rs_cli` 本身与三个 GUI 测试二进制——在本 track 内无法链接。**合并 #3003 后，本 PR 的被阻塞验证项即可运行**（回归用例已全部就位）。

### Completion gate 逐条状态（证据命令见 EVIDENCE）

| Gate | 状态 | 证据 |
| --- | --- | --- |
| 1 `--check-backend` 退出码/JSON + probe 测试 | **cTest 半边 ✅ 3/3**（可用/假 PATH 不可用/不读缓存）；CLI 半边 **blocked-by-master-defect**（CLI 二进制无法链接；命令体已直接编译验证） | EVIDENCE Phase 1 |
| 2 口令/环境变量不泄漏 | ✅ **CLEAN** — 对抗审查逐行确认（变量名出现但值零泄漏；诊断输出无 env 值/用户路径/密钥材料） | REVIEW_LOG 表 2-7 |
| 3 恢复点三结局记录 | ✅ **18/18**（`test_output_export_convert` Qt-free 载体：completed/failed/cancelled 各触发 started+ending，cancelled 断言 staging 保留）+ `test_download_center_restore`（kind 映射全链）**blocked** | EVIDENCE Phase 2/3 |
| 4 恢复点视图 | **blocked-by-master-defect**（用例已就位：校验通过/缺文件、外来不覆盖/本产品替换/symlink 不替换、清理删标记/拒外来/新鲜窗口/隐藏文件） | REVIEW_LOG 2-1..2-3 修复行 |
| 5 Data Doctor 提示 + 文档 | 文档 ✅（`rg 决策所需事实` ≥1 命中、表格逐行带官方来源或 not-verified）；离屏用例 **blocked**（断言已写入 test_data_doctor_dialog.cpp） | EVIDENCE Phase 4 |
| 6 既有能力不受影响 | ✅ Qt-free 家族全绿（crypto 3/3、export 18/18、retention 31/31、archived-read 8/8、crypto+archive+catalog 合计 84 exit 0）；`cli_outputs*` 与 `local-gate --fast` **blocked**（默认目标集传递依赖 qgis_gui） | EVIDENCE Phase 1-5 |
| 7 PR_BODY 声明 + 零 diff | ✅ 未使用 CI 声明（本文件顶部）；后续项节含两项 GOAL 指名项；`.github`/`vendor pi cmake` 零 diff | EVIDENCE Phase 5 |
| 8 三份独立审查 P0/P1=0 | ✅ #1 基线审计（并入 BASELINE）、#2 对抗（P0=0 P1=3→fixed）、#3 标准（P0=0 P1=1→fixed）；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → **0** | REVIEW_LOG |
| 9 不可判定词 | ✅ grep → **0** | EVIDENCE Phase 5 |

### 全部本地验证清单（退出码级）

- `cmake --preset linux-dev` → exit 0；11 个 Qt-free 测试目标构建 → exit 0（0 errors）。
- `ctest -R test_output_crypto_backend_probe -j1` → 100%（3/3）；`-R "test_output_export"` → 100%（18/18）；`-R "test_output_retention"` → 100%（31/31）；`-R "test_output_crypto|test_export_archive|test_output_catalog|test_output_retention"` → exit 0（84 tests）；`-R test_output_archived_read` → 100%（8/8）。
- 5 个 GUI 侧 TU 经提取的原始编译命令直接编译 → 0 errors（ninja 依赖图被 master 缺陷截断的替代验证）。
- 存在性断言两条 → 0 MISSING；gate 8/9 grep → 0。
- `bash scripts/local-gate.sh --fast` → 逐字运行结果见 EVIDENCE Phase 7（失败于 D-16 缺陷的默认目标传递依赖；失败目标与本 track 变更无交集，A/B 实证在案）。

## 决策记录

全部决策（`build-dev`→`linux-dev` 修正、开放 PR 交叠、恢复点 schema、导出并加密入口落点、重导出/清理的安全判定序列、D-16 master 红缺陷处置、D-8 受裁例外清单等）见
`.planning/outputs-phase5-availability-and-restore-202612/DECISIONS.md`（D-1…D-14、D-15 占位、D-16）。

## 后续项（不在本 PR）

- **进程内审计密码库引入**（OpenSSL::Crypto / vcpkg openssl / libsodium）——#2873 D-1 人工决策项；本 PR 已把决策所需事实表备齐于 `docs/security/export-encryption.md`「后端可用性与决策所需事实」，决策本身留给维护者。
- **MCP HTTP 的多会话与鉴权**——`src/agent/mcp_http_bridge.{h,cpp}` / `mcp_server.cpp` 本 track 只读，未触碰。
- `outputs purge --temp` CLI JSON 的 delta 块（DECISIONS D-13 Phase 6 修订：`outputs_commands.cpp` 不在本 track write scope；delta 现经 Data Doctor 评估状态链消费）。
- `--check-backend` 的"裸文档替代 envelope"偏差在 `docs/headless/README.md`（只读）中的对齐说明（ADR 0211 契约文档下次可写时补记一行；本 track 已在 docs/cli/outputs.md 与 DECISIONS D-6 文档化）。

## P0 (out of scope)

- **master 红缺陷（D-16，P0 级环境阻断）**：`libqgis_gui.so` moc 多重定义 + `src/plugins/host/plugin_host_proxies.cpp` RSOperator 不完整类型——两者在纯 `origin/master`（`12906c22f`）上即复现（stash A/B 实证），修复由开放 PR #3003 持有（`src/gui/CMakeLists.txt`、`src/plugins/host/*`——本 track 只读/让位）。传导面：所有传递依赖 qgis_gui 的目标（含 `sicnu_geo_rs_cli` 与三个 GUI 测试二进制）无法链接；本 PR 的 gate 1(CLI 半边)/3(kind 映射)/4/5(离屏用例)/6(cli_outputs、local-gate) 因此标 blocked。**建议：#3003 合入后在本 PR 上重跑 EVIDENCE「master 红缺陷记录」所列的被阻塞集。**

## 阅读顺序建议

GOAL → BASELINE（三项盘点）→ DECISIONS（D-3/D-4/D-10/D-11 的安全判定序列）→ REVIEW_LOG（三份独立审查）→ EVIDENCE（每条声明的本地命令 + 退出码）。
