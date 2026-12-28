# PLAN — outputs-phase5-availability-and-restore-202612

执行序：Phase 0（已完成，见 BASELINE）→ 1..7。每个工作包：先写失败用例（tdd 技能）→ 实现 → 目标化 ctest → commit → rebase origin/master。

## 工作包 A — 后端可用性探测（Phase 1）

1. `tests/test_output_crypto_backend_probe.cpp`（新，Catch2，Qt-free，同 test_output_crypto 配方）：
   - `probe-backend-available`：真 PATH 下 `probeCryptoBackend()` → `available==true`、`backend=="openssl-enc-aes-256-ctr"`、`missing` 为空、`next_steps` 三条。
   - `probe-backend-missing-fake-path`：`setenv("PATH", <空目录>)` 后 probe → `available==false`、`missing` 非空且不含用户路径/口令。
   - JSON 形状（用 jsoncpp 组装的函数级断言，字段 backend/available/missing/next_steps/schema）。
2. `output_crypto.h/.cpp`：新增 `struct CryptoBackendStatus` + `probeCryptoBackend(OutputCryptoBackend* = nullptr)`（探测+诊断，不改容器格式、不加后端）；`available()` 布尔保持；诊断含缺失原因（PATH 解析失败 / 工具缺失）与版本行（`openssl version` 捕获，≤1 行）。探测不接触用户数据。
3. `src/cli/outputs_crypto_commands.cpp`：`outputs pack --check-backend` — 在参数校验前短路；stdout JSON `sicnu.crypto-backend-status/1`；exit 0/5。`vaultFailure` 的 BackendUnavailable hint 升级为"探测结果 + 三种下一步"。
4. `tests/cli_outputs_crypto.py` 扩展：`--check-backend` 退出码 0/5 + JSON 字段 + PATH="" 不可用分支 + 口令/环境变量值不出现于输出。
5. `tests/CMakeLists.txt`：注册 `test_output_crypto_backend_probe`（Qt-free 配方，仅追加注册块）。

## 工作包 B — 恢复点记录钩子（Phase 2）

1. `output_export.h`：`struct RestorePointEvent { enum class Phase { Started, Completed, Interrupted }; … destinationDir, manifestPath, status, fileCount, totalBytes, finishedAtMs, error }`；`ExportOptions::onRestorePoint`（std::function，默认空 → 零成本）。
2. `output_export.cpp`：三个时点触发 — 开始（验证通过后）；完成（Success/Partial 发布后，含 manifestPath）；失败/取消（failOut / cancelled 分支，含状态 failed|cancelled|partial）。Qt-free、回调内不做 IO 假设（文档注明工作线程调用）。
3. `download_center_widget.h/.cpp`：entry 增 `kind`（缺省 = 普通导出，向后兼容）；静态 `appendRestorePointRecord(...)`（无实例写 store，SICNU_DOWNLOAD_HISTORY 尊重，≤500 滚动）；实例方法 `recordRestorePoint(...)`。
4. `results_panel_widget.cpp`：唯一改动点 = 导出启动接缝（launchExport 的 ExportOptions 组装处）安装 `onRestorePoint` → 静态 appendRestorePoint（工作线程安全：仅文件 IO + 单导出门禁 m_exportRunning）。记 DECISIONS D-4（"导出并加密"入口的落点解释）。
5. 测试（落在 `tests/test_download_center_restore.cpp`，gate 3 的 `test_download_center` 家族）：三种结局（成功/失败/取消）各写一条 `kind: restore-point` 记录 + store 往返。

## 工作包 C — 下载中心恢复点视图（Phase 3）

1. `download_center_widget.h/.cpp`：
   - 视图：tab/切换钮「恢复点 / Restore points」，行 = kind==restore-point 记录（running 且无后继 → 中断）。
   - 动作：校验（`verifyExportedTree(manifestPath)` 复用，≤60s/1000 文件量级）；重新导出到同一目标（评估目标：manifest 解析+外来文件扫描 → 全本产品 → 先删后发 rerunRequested(同路径)；有外来 → 不删，发 rerunRequested 并提示新时间戳子目录）；清理中断导出（候选 = 目标父目录下 `.exp-rs-export-*` staging：有标记即本产品；含 manifest 时要求全部文件在清单内，否则拒绝该目录；无标记无 manifest → 拒绝"该目录不是由导出创建"）。symlink 不跟随（remove_all 语义：unlink 不穿透）。
   - 新信号仅经既有 rerunRequested 路径驱动导出（无第二导出实现；dock 不可写）。
2. `tests/test_download_center_restore.cpp`（qt_add_executable 配方同 test_download_center）：校验通过/缺文件；重导出外来不覆盖、本产品替换；清理删标记目录、拒外来目录；符号链接不跟随。
3. `tests/CMakeLists.txt` 注册行。

## 工作包 D — 可回收产物提示与文档（Phase 4）

1. `output_retention.h/.cpp`：`struct RetentionEvalDelta { sinceMs, newTempCount, newTempBytes }` + 评估入口附带 temp 细分（tempCount/tempBytes/可回收 bytes）+ `loadRetentionEvalState/saveRetentionEvalState`（sidecar `sicnu.retention-eval-state/1`，路径沿用 archive ledger 的 store 邻接惯例）；结构化 JSON 输出函数。
2. `data_doctor_dialog.cpp`：deliverResult 摘要追加一行「可回收的临时产物：N 个 / X MiB」；数据源 = AgentServices + collectOutputRecords（src/app→sicnu_agent 既有链接方向）；计算放 examine 的池任务内，≤5 s（超时显示"评估超时"）。
3. `docs/security/export-encryption.md` 新增「后端可用性与决策所需事实」一节（表格逐行带来源链接或 not-verified）；`docs/cli/outputs.md` 补 `--check-backend`；`docs/agent/output-retention.md` 补评估状态/新增统计。
4. 离屏用例：`tests/test_data_doctor_dialog.cpp` 扩展一个摘要断言用例（gate 5；该文件不在 write scope 清单但 gate 明文要求 ⇒ 记受裁例外，照 D-4 先例仅追加用例）。

## Phase 5 — 收口

翻译条目（sicnu_zh_CN.ts 追加）；全部目标化 ctest 家族；存在性断言两条；`bash scripts/local-gate.sh --fast` → 0。

## Phase 6 — 交叉复核（3 只读子代理，名额：#1 已用于 Phase 0 审计；#2 对抗审查；#3 标准/规范审查）

## Phase 7 — 修复 + rebase + push + PR（runbook 6-7，不 merge、不读 CI）
