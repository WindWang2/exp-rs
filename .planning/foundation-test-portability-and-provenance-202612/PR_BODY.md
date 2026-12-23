# test: 测试可移植层与 Windows 构建解锁、测试诚实性修复、运行历史 provenance 与导出/验证契约（OCR 深审未认领 P1，14 条）

> **未使用 CI，验收全部来自本地命令**（`QT_QPA_PLATFORM=offscreen` 下的 ctest 定向套件 + 预处理级扫描，证据见 `.planning/foundation-test-portability-and-provenance-202612/EVIDENCE.md`；每条能力断言对应本地命令 + 退出码）。全程未读取任何远端运行结果或 PR 检查状态；`git diff --name-only origin/master -- .github` 为空。

OCR 全项目深审（索引 #2861）中 14 条未认领 P1 + 两处 ADR 0213 已知偏差（D-08）在本 track 收口：**tests/ 在规范 Windows/MSVC 构建下可编译**（非 Windows 宿主以预处理级扫描 + 可移植层自测证明，`verified-on: static`），三条说谎的测试恢复为会失败的测试，运行历史记录真实提交面，导出与 resume 契约对非法输入类型化拒绝。

## P0 (out of scope)

（无——收尾前如发现范围外 P0 在此标注；当前为空。）

## Issue 处置表（14 行）

| Issue | 状态 | 修复 |
| --- | --- | --- |
| #2809 | fixed | `sicnu_test::pid()` 可移植层（`tests/support/sicnu_test_portability.h`）；三个 R18-E 目标 + 同根因 `test_r18_e_golden_loop` 迁移，`unistd.h` 移除 |
| #2810 | fixed | `test_r27_t04_export_atomic` 的 `unistd.h` include 移入既有 `#ifndef _WIN32` 守卫（geteuid 调用保持 POSIX-only 语义） |
| #2811 | fixed | `test_r29_t02_published_claim` 的 `::getpid()` 调用点迁移 `sicnu_test::pid()`，死守卫 include 块移除 |
| #2812 | fixed | `test_r31_t01_model_identity` 全局初始化器 `setenv` → `sicnu_test::setEnv`（`_putenv_s` 等价） |
| #2813 | fixed | 五个 session/runtime 目标（safe_mode / run_record_store / recent_projects / recovery_dialog / r35_t04_resume_store）全部迁移可移植层；partial 守卫补全 |
| #2814 | fixed | start_page 迁移 `sicnu_test::pid`；stac_cog_batch/validation 的 setenv/unsetenv 迁移 seam，POSIX socket fixture 重写为 QTcpServer（Qt6::Network）；spatial_notifications 迁移 seam |
| #2815 | fixed | STAC thumbnail 注入 fixture：合法文件名 `thumb_inject.png` + 恶意串后缀进 href（注入向量不变，Windows 不再创建非法文件名） |
| #2802 | fixed | `test_chunk_resume_11` Windows 分支改 `set "VAR=value"` 形式——引号不再进入环境变量值 |
| #2800 | fixed | `cli_data_doctor.py`：Windows 用 `CREATE_NEW_PROCESS_GROUP` + `CTRL_BREAK_EVENT`（接受 graceful exit-4 或 hard console-control 两种递送形态）；`finally` 保证 kill/wait 回收子进程 |
| #2803 | fixed | RPC Z-offset 期望轴按系数序 `[const, Lat, Lon, H]` 修正：高度项在 LINE 方程 → **Δlatitude = −5e-5、Δlongitude = 0**（issue 建议的 +5e-5 符号也错，依据 fixture 注释 "index 3 couples line to height" + GDAL bDstToSrc=FALSE 语义推导） |
| #2807 | fixed（对齐现行契约） | 断言改为现行 marshalling 契约：worker 线程调用成功、loopback 端点恰好收到 1 次请求、结果正确回传；生产代码未动 |
| #2833 | fixed | `test_cli_batch_manifest` 注册行加 `TEST_PREFIX "test_cli_batch_manifest::"`——12 个 `[cli_batch]` cases 的 CTest 名匹配 CI 选择正则；`ctest -N -R cli_batch_manifest` ≥ 12 |
| #2834 | fixed | `ExportStatus::SplitFormatConflict`（wire `EXPORT_SPLIT_FORMAT_CONFLICT`）：`splitSizeBytes>0 && format!=Native` 在导出入口类型化拒绝（NOTHING created）；CLI 早拒（ValidationFailure）+ 尾部状态映射；回归 `test_output_export_ocr_p1_2834` |
| #2795 | fixed | verification ladder 的 CTest resume 身份扩展：注册测试可执行文件（path+size+mtime，从 discovery `TEST_EXECUTABLE` 解析）+ 测试源码树内容 sha256；行为回归 `test_buildci_ocr_p1_2795`（stub ctest 四段场景：改源码+重建 → resume 必须重跑） |

（`open` 状态行数 = 0。）

## 相关 issue（非本 track 14 条）

| Issue | 状态 | 说明 |
| --- | --- | --- |
| #2837 | deferred（后续批次） | Phase 0 前提「在 #2864 清单内」过时：#2864 正文明确将 #2837 列入「未覆盖（后续批次）」。本 track 复核确认缺陷存在（`output_retention.cpp:614→667→691` archive 与 `:832→881→892` restore 均为先移动后提交 manifest/ledger；进程内 rollback 不覆盖崩溃窗口）。崩溃一致性 journal 属独立改动，未在本 track 半做（DECISIONS D-13） |
| #2849 | fixed（文档切片） | 正文修复（治理脱敏）由 #2866 认领；本 track 交付其知识切片：`pi/knowledge/spatial-algorithm-guide.md` 新增「Remote URLs can carry credentials」凭据形态节（X-Amz-Signature / SAS / userinfo 形态识别 + agent 处置规则），`docs/agent/tool-contracts.md` 风险类节互链 `docs/security/network-boundaries.md`（该文件随 #2866 落地） |
| #2801 / #2804 / #2805 | deferred-owned-by-2863 | 其目标文件（test_autosave_store / test_notification_store / test_model_manifest7 等）在开放 PR #2863 清单内，本 track 不改；扫描器以 `DEFAULT_EXCLUSIONS` 显式披露（含理由） |

## 变更清单

- **可移植层**：`tests/support/sicnu_test_portability.h`（新增，header-only，`sicnu_test` 命名空间：`pid` / `setEnv` / `unsetEnv` / `ScopedEnv`）+ 自测目标 `test_support_portability`；17 个测试文件迁移（逐文件清单见 BASELINE §5.1）；`scripts/dev/scan_posix_in_tests.py` 预处理级扫描（源码守卫分类 + CMake `if(NOT WIN32)` 门解析 + winsock 适配识别 + 显式排除表，输出 `unconditional_posix=0`）。
- **运行历史**：`WorkflowDefinition::surface`（闭词表，默认空）→ `task_center.cpp` 唯一写点消费 → CLI pipeline runner（含 resume）置 `cli`；`McpServer::start` 一处安装 store path provider。调度/优先级/审批零改动。
- **导出/验证**：`output_export.{h,cpp}` 新枚举与入口校验；`outputs_commands.cpp` CLI 双层拒绝；`verification_ladder.py` 身份扩展（行为回归配 stub ctest）。
- **文档**：ADR 0213 后续项一节闭合记录；CHANGELOG 条目；#2849 知识切片。

## 验证（本地，offscreen，无 CI）

- Configure：`cmake --preset linux-dev` → exit 0。
- 扫描：`python3 scripts/dev/scan_posix_in_tests.py --root tests` → exit 0，`unconditional_posix=0`（windows_gated_posix=9、macro_gated=4、deferred_owned_posix=2，逐文件清单 `--verbose`）——Windows 可编译性证据 `verified-on: static`。
- 六条 Completion gate 定向 ctest 套件 → 见 EVIDENCE.md Phase 5 节（含逐命令退出码）：gate 1/4/5/6 **100%**；gate 3 字面正则 4/5——唯一失败为 **master 既有缺陷**（`test_r31_t01_model_identity` 的 directed-unload 用例，master-revert 重建实证与本 track 无关，OUT_OF_SCOPE 记录供后续认领）；扩展正则（全部迁移目标 + 全部新回归）**100%（99/99）**。
- 资源约束：`CMAKE_BUILD_PARALLEL_LEVEL=2`、`-j2`、`CTEST_PARALLEL_LEVEL=1`，全程未超降级线（监控日志 `.build/build_resources.log`）。
- Windows 不适用登记：`test_buildci_ocr_p1_2795`（POSIX shell stub，BASELINE §9）。

## Review 重点

1. `task_center.cpp` 写点：`info.source = QString::fromStdString( def.surface )` —— 是否确为唯一 pipeline 步骤创建点（fused-chain 成员复用同一 info）。
2. ladder 身份扩展的绕过面：注册二进制 mtime 是否足以覆盖"重建"（源码内容哈希兜底"改了没重建"方向）。
3. `McpServer::start` provider 安装时机（`AgentServices::workspaceService()` 的接线顺序）。
4. #2807 测试改写的契约方向（保留的 inline 可用性断言）。
