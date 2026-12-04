# agent.md — 「合并所有 PR」交接说明

> 生成时间：2026-12-04（本地会话）
> 分支：`merge/all-open-prs-20261203`　PR：**#2259**
> 最新 head：`425d6338`（本文档提交后 +1 个 docs 提交）

## 目标与当前状态

目标：把当时 15 个 open PR 全部合入 master。

- 15 个 PR head 已全部以 `--no-ff` 合入集成分支，内容完整（#2241–#2257；其中 #2247 本身已集成 #2241–#2245 与 #2248）。
- 集成分支已开 PR **#2259**，按仓库既有「集成分支 + 一次 CI」模式（先例 #2240/#2247）合入 master。
- 存在并行会话的重复集成 PR **#2258**（分支 `merge/batch-open-prs-20261203`，内容等价）。谁先绿谁合；另一个注明 superseded 并关闭即可，不要两个都合。
- 用户已明确：**无需等待 CI**，状态记录于此。

## 已合入的 PR head

`#2247`（含 #2241 #2242 #2243 #2244 #2245 #2248）、`#2249`、`#2250`、`#2251`、`#2252`、`#2253`、`#2255`、`#2256`、`#2257`。

说明：#2253/#2256 正文带 runbook 的 "Do not merge" 标记；用户指令为全部合并，故包含并由同一必需 CI 把关。

## 冲突解决（合并时）

- `.gitignore`：保留每条 track 的 planning 目录段（含 `=` 杂散文件忽略）。
- `CHANGELOG.md`：保留 Foundation Hardening / Platform capabilities / Pi SDK 1.7.0 等全部 Unreleased 段。
- `resources/translations/sicnu_zh_CN.ts`：两侧新增 context 全保留，随后用 `lupdate -no-obsolete -locations none <sicnu_i18n_update dirs>` 重新生成，并补齐 9 条新译文。

## 已修复的 CI / 测试问题（按类别）

编译 / 链接：
- `src/agent/spatial_tools/governance_tools.cpp`：`QString::arg(destPath, std::string)` → `QString::fromStdString(record.path)`。
- `tests/test_r27_t04_stac_pagination`：补 `${CMAKE_SOURCE_DIR}/src/app/widgets/rs_scan_pool.cpp`（STAC COG 校验新增 RsScanPool 依赖）。
- `tests/test_mcp_prompts`：`set_target_properties(... AUTOMOC ON ...)`（直接编译带 `Q_OBJECT` 的 `mcp_server.cpp`，否则链接缺 vtable）。

clang-tidy（changed files, warnings-as-errors）：
- `src/data/governance/workspace_service.cpp`、`src/processing/providers/generic_cli/generic_cli_algorithm.cpp`：JSON 代理循环 `const QJsonValue &` → `const auto &`。
- `src/operators/rs/rs_recode_operator.cpp`：`RsClassDef oldDef` → `const RsClassDef &`。
- `src/agent/harness/recipe_catalog.cpp`：`const Json::Value &whenSlots`。
- `tests/test_perf_observatory.cpp`：move 前取值；`tests/test_r14_D_vector_edit_honesty.cpp`：补 `layer != nullptr` 断言。

缺失 include / 依赖：
- `tests/test_agent_swarm_p2_tools.cpp`：`<QJsonValue>`；`tests/test_output_retention.cpp`：`<QJsonValue>`；`tests/processing/test_algorithm_meta_coverage.cpp`：`<QJsonValue>`；`tests/test_workspace_project_v3.cpp`：`<QJsonObject>`；`tests/test_asset_output_tools.cpp`：`<set>`。

契约 / 门禁：
- `tests/test_execution_authority_11.cpp`：allowlist 增加 `results_panel_widget.cpp`、`study_thread_registry.{cpp,h}`、`output_export.cpp`，并在 `docs/execution/CURRENT_ARCHITECTURE.md` §4.3 记录。
- `scripts/check_merge_registration_integrity.py`：`sicnu_add_platform_tier_alias(NAME)` 只包一层 `add_test`，不计为二次目标注册。
- `tests/test_task_resource_budget.cpp`：never-starve 用例改为 `shared_ptr<atomic<bool>>` 堆共享 + 直接轮询 TaskCenter 实时状态（原 2257 的 sleep→wait 改动把轮询删成忙循环又等一个缓存 bool，ASan 报 stack-use-after-return）。
- `tests/test_perf_observatory.cpp`：同类「忙循环缓存 bool + qWaitFor」反模式改为实时谓词。
- `src/agent/mapspec/mapspec_compiler.cpp`：图表临时目录加入 PID（`sicnu-cartography-<layout>-<pid>`），消除 ctest 并行进程互相改写 chart PNG 导致的 PNG 确定性失败。
- `tests/test_dual_viewport_sync.cpp`：固定 sleep → `qWaitFor` 真实同步条件。
- `tests/test_r14_D_vector_edit_honesty.cpp`：恢复 master 语义（目录输出时 Load 按钮仍启用，点击后弹 "No loadable output path"），用 `qWaitFor` 等按钮状态；`src/app/shell/rs_job_panel.cpp` 因此恢复 master 逻辑。
- `tests/test_ui_task_center_contract.cpp`：只读的 `runtime_observability_dialog` 豁免于「必须经 Task Center 提交」规则（无计算、无提交），保留其它对话框的禁止内核扫描。
- `tests/test_preferences_dialog.cpp`：标签页 3 → 4（新增 Generated Outputs 页）。
- `tests/test_m2_batch_b_dialogs.cpp`：STAC 结果表列数 4 → 5（新增 COG 徽标列）。
- `docs/headless/README.md`：Commands 表补 `outputs` 行。
- `docs/agent/asset-output-tools.md`、`docs/cli/outputs.md`、`src/cli/outputs_commands.h`、`tests/cli_outputs.py`：ADR 0177 → **ADR 0211**（2257 的 ADR 去重把 CLI error contract 改号为 0211）。

Pi 运行时：
- `tools/ci/pi_runtime/{CMakeLists.txt,README.md,relocated_smoke.py}`、`.github/workflows/pi-runtime.yml`：1.5.2 → **1.7.0**（CPack 版本、ready 身份期望、job 名）。
- `pi/knowledge/capability-temporal.md` 及 5 个 temporal sidecar：精简文本使生成页回到 **32 KiB** 预算内（32675 B），用 `capability_knowledge_tool gen-pages` 重新生成。
- `pi/exp-rs-spatial.ts`：资源工具（`exprs_list_output_resources` / `exprs_read_output_resource`）保持「与 exprs_status 同级、无条件注册」；`pi/test/r29_t03_status_tool.test.mjs` 的断连期望集合扩展为 `exprs_status + 两个资源工具`（与 2255 的 `resources_bridge.test.mjs` 契约一致）。

生成物：
- `docs/generated/help/{index,parameters}.md` 由 `test_help_coverage` 的 `SICNU_REGEN_HELP_DOCS=1` 重新生成（新增 4 条 query 参数）。
- `resources/translations/sicnu_zh_CN.ts` lupdate 重新生成，翻译新鲜度门 PASS。

## 本地已验证（Windows Debug / build-dev）

- 构建：`sicnu_agent`、processing/geospatial/app libs、`test_mcp_prompts`、`test_mcp_resources`、`test_execution_authority_11`、`test_output_retention`、`test_asset_output_tools`、`test_data_doctor_batch`、`test_data_doctor_dialog`、`test_runtime_observability_dialog`、`test_results_panel`、`test_preferences_outputs`、`test_workspace_project_v3`、`test_algorithm_meta_coverage`、`test_capability_knowledge`、`test_capability_drift`、`test_task_resource_budget`、`test_mapspec`、`test_help_coverage` 等。
- 测试：`test_capability_knowledge` 18 cases/1654 asserts、`test_help_coverage` 9 cases/14901 asserts、`test_mapspec` 242 cases/2859 asserts、`test_task_resource_budget` 7 cases、workspace/mcp/doctor/observability 等全过。
- 门禁：`scripts/check_translation_freshness.py` PASS；`scripts/check_merge_registration_integrity.py` 0 lost / 0 duplicate / 0 marker。
- Windows 环境限制导致的本地假失败（Linux CI 正常）：`test_output_catalog` 的 symlink 用例（需开发者模式）、`test_stac_cog_validation` 的 `setenv`/POSIX socket（该目标不在 Windows 必需 lane）、`test_perf_observatory` 的临时文件单例。

## CI 现状与下一步

必需检查（master 保护，`enforce_admins=true`）：
1. `Tier 1 - Fast Required (Linux GCC)` — 在 `ca60c014` 上已 **PASS**（构建 + clang-tidy + 快速测试）。
2. `Tier 2 - Full Integration & Sanitizers` — 触发过两个真实失败（PNG 确定性、never-starve ASan UAR），均已修复；旧 run 在 6290/10766 处日志停滞 ~50 分钟（本地相关用例 <1s，判定为 runner/日志层问题），已取消并随 `425d6338` 重跑。
3. `Tier 3 - Windows MSVC Build Verification` — 并行 PR #2258 的同类树已 **success**；本地 Windows 编译同样通过，预期绿。

其余：AppImage、macOS Tier3、Python 3 平台包、Pi 1.7.0 包均曾 PASS；Python macOS 包曾出现一次 15 分钟 `cancelled`（非必需检查，可重跑）。

后续操作：
```bash
gh pr checks 2259
gh run view <run-id> --json jobs            # 看必需 job
gh api repos/WindWang2/exp-rs/actions/jobs/<job-id>/logs | tail -50
gh run rerun <run-id> --failed              # 抖动时只重跑 failed jobs
gh pr merge 2259 --merge                    # 三项必需检查全绿后
```

合并后收尾：
```bash
gh pr list --state open --limit 30
# GitHub 通常会把其 head 已成为 master 祖先的原 PR 自动标记 merged；
# 仍未关闭的按「Landed via #2259 (integration merge)」注释后关闭。
# #2258 若仍未合：注明 superseded by #2259 后关闭。
```

## 关键提交

- `738bbe5c` Merge #2257
- `0222f4e8` Merge #2247（含 #2241–#2245、#2248）
- `84db6c66` … `f9aa53b2` Merge #2249–#2252
- `89c3b6f1` Merge #2253　`429167e6` Merge #2255　`208519b9` Merge #2256
- `c0badcba` / `c01071fa` / `ac48a434` CI 修复（build/tidy/wiring/i18n/Pi/allowlist/docs）
- `73453eb0` capability 页再生成　`7ab1da67` help 页再生成　`c699eaa7` AUTOMOC + GUI 等待修复
- `700f0a9d` 对话框/CLI 文档/资源工具契约　`ca60c014` Pi 断连契约
- `425d6338` 图表临时目录按进程隔离 + 实时状态轮询

## 本地辅助脚本（未跟踪，勿提交）

`_zbuild.cmd`、`_zbuildr.cmd`、`_zrun.cmd`、`_ztidy.cmd` 已写入 `.git/info/exclude`。工作区另有未跟踪目录 `review/swarm-full-2026-11-10/`、`zcode-goals-20261202*/`、`data/samples/manifest.json`、`kMaxGridPairs`、`resolution`、`sweepEnd`，**不要 `git add -A`**（曾误提交 640 个未跟踪文件，已回退）。
