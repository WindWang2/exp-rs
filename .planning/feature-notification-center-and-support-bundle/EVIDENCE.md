# EVIDENCE — feature-notification-center-and-support-bundle

约定：每条能力声明对应"本地命令 + 退出码"；未执行的明确标 `not-executed`。无 CI 证据。

## Phase 0 — 基线审计（2026-12-16）

| 步骤 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| fetch + 基线 | `git fetch origin --prune && git rev-parse origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd`；exit 0 |
| 新提交 | `git log --oneline 239ce0303..origin/master` | 60 commits（science/state/workflow/preflight fix 族）；`git diff --stat 239ce0303..origin/master -- <写范围>` → 空（不触碰本 track 写范围） |
| gh 登录态 | `gh auth status` | logged in `WindWang2`；exit 0（Linux，无需 APPDATA 步骤） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 第 1 次 GraphQL TLS timeout；第 2 次重试 → `[]`（0 个开放 PR）；exit 0 |
| review 轨迹 | `ls review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | 不存在 → UNDETERMINED（review/ 仅 findings/operators.md、findings/pi.md；无 UI 状态栏/线程发现可用） |
| ADR 0211 | `docs/adr/0211-…` + `docs/headless/README.md` 退出码表 | 已读；0-7 表粘入 BASELINE.md |
| 必读文档 | `docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、一期/二期 PR_BODY、`conversation_metrics.h`、`env_doctor.h`、`workspace_service.h` | 已读/盘点中（子代理 #1） |
| worktree | `git worktree add ../exp-rs-feature-notification-center-and-support-bundle -b zcode/… origin/master` | exit 0；HEAD = 9af771a925 |
| gitignore 白名单 | 追加三行模式 + `git check-ignore -v .planning/…/GOAL.md` | `-v` 显示否定模式；plain `git check-ignore` → 无输出 exit 1（未忽略）✓ |
| configure | `cmake --preset linux-dev`（worktree 内，`CMAKE_BUILD_PARALLEL_LEVEL=2`） | 见下方 Configure 小节（后台运行中） |

## Configure 记录（EVIDENCE 硬约束：记录一次）

- 预设：`linux-dev`（GOAL 写 `build-dev` 不存在 → D-001）
- 命令：`cmake --preset linux-dev` · 退出码：**0**（`Generating done (41.8s)`；build 目录 `.build/linux-dev`）
- 资源约束：`CMAKE_BUILD_PARALLEL_LEVEL=2` 已设；构建期 60 s load/RSS 采样
- 基线构建（预热 ccache + 工具链验证）：`cmake --build --preset linux-dev -j2` 分两段后台执行
  - 第一段至 `[2809/11180]` 失败（**exit 1**）：`sicnu_agent.so`（`--no-undefined`）报 `NotificationsTool` vtable 未定义。根因 = **过期 configure**：`notifications_tool.cpp` 的 TU 列表是构建启动后才写入 src/agent/CMakeLists.txt 的，ninja 中途不重跑 cmake——同库 `spatial_tool.cpp.o` 已含注册代码而链接行缺工具 TU。非代码缺陷（R2-1 修复后的 include 等源改动均被正常编译）
  - 第二段：重跑 `cmake --build --preset linux-dev -j2` → ninja 先重新 configure（收齐全部 CMake 改动：工具 TU、Qt6::Concurrent、4 个新测试目标、cli_doctor_bundle 注册）→ 增量继续，结果见下方 Phase 6 小节

## Phase 6 — 构建迭代与资源决策（2026-12-17）

构建分轮迭代（增量，均含前置修复）：
- build3：`sicnu_agent.so` vtable 失败（过期 configure 残余，重配置解决）
- build4：2 个真实编译错误（均为 Phase 8 补丁自引入）→ 修：`setStorePathProvider` 被 `protected:` 划出 public；`main_window_docks.cpp` 对 `RetentionPlan` 成员访问只见前向声明 → 补 include。另发现 1 处**无关 TU gcc ICE**（qvariant.h 段错误，`qgis_app_obia`）
- build5/6：QString→std::string 转换缺失（`staging.path()`）；`pkill -f ninja` 自匹配杀死 shell（退出 2，非构建失败）
- build7：`test_spatial_notifications_tool.cpp` `const auto tool` 调非 const `execute()` → 改栈上非 const 对象
- build8：**编译器/链接器段错误 ×3**（gcc ICE ×2 + ld SIGSEGV ×1，`test_crs` 链接，均不在我的 TU）
- 资源观测：`free -m` 已用 15.6G/64G，**交换分区已用 17.3G**（压力史），load 2.1~3.1。按 GOAL 硬约束"RSS > 70% 或 load > 1.5×cores 时降 -j1"触发条件结合 ICE 症状 → **降档 `-j1`**（build9 起）
- 已记录的资源采样（60 s 间隔）：load 3.0→5.9 区间（另一进程影响），全程未见 RSS > 70%

## 资源采样（构建期，60 s 间隔）

_待构建启动。_

## Phase 1（部分证据，构建恢复后补全）

- `test_notification_store` 定向构建：`cmake --build --preset linux-dev --target test_notification_store -j2` → **exit 0**
- `QT_QPA_PLATFORM=offscreen ./…/test_notification_store` → **All tests passed（689 assertions / 11 test cases）**（四类来源 round-trip、schema 七字段、250 ms 合并窗口、确认/全部确认(beforeMs)/清空、1000 上限滚动（最旧已确认先逐出）、全未确认溢出、重开持久化、内存回退 + open 失败回退、筛选组合、单例、0=now 契约）
- TDD 记录：红（3 失败）→ 根因均为**测试侧**（created=0 撞上 "0=now" 契约、rows[1] 断言错位、acknowledgeAll 边界含 C）→ 修测试 → 全绿；实现零改动即通过 red 复核
- 资源采样：load 3.0→5.9 区间（另一进程影响），构建统一 `-j2`，未触发 RSS 70% 降档条件

## Phase 7 — 交叉复核（2026-12-17）

- 子代理 #2（对抗审查）完成：20 项发现（P0×2 / P1×2 / P2×6 / P3×10）→ REVIEW_LOG.md 表 R2
- 子代理 #3（Standards/Spec）完成：13 项发现（P1×3 / P2×4 / P3×6）+ Completion gate 预审（gate 4 实测 7 ≤ 15 PASS、gate 9 实测 0 PASS）→ REVIEW_LOG.md 表 R3
- 三份子代理名额全部使用（#1 基线 + #2 对抗 + #3 规范），零兜底

## Phase 8 — 复核发现修复

代码修复（详见 REVIEW_LOG 处置列）：脱敏规则重排/增强（bearer 先行、userinfo、escape-aware、复数键、home 转义形态、crc32 magic static、gitdir 守卫）、存储合并守卫/有界累加/step 检查/ack 统一/前向容忍探针、工具路径对齐 main.cpp + mkpath + 出口脱敏 + limit 校验、面板 show/hide 门控 + QtConcurrent 异步收集 + provider-close、CLI 日志源接线 + version + stagingFailure、文档/翻译/README 命令表。

复验自纠：endpoint 新替换串初版 `$1$4$5` 误保留 host → 修正 `$1<endpoint>$5` + 断言同步（REVIEW_LOG 主代理内联复核节）。

补插测试：脱敏 5 类新形态金丝雀（Bearer 顺序/userinfo/postgresql/JSON 转义/复数数组）、存储合并守卫 2 用例 + 累加 1 用例、工具非 integral limit 2 用例。

## Phase 6 — 门禁证据（rebase 后最终复跑，2026-12-17）

全量门禁族 `ctest -R 'test_notification_store|test_notification_center_dialog|test_diagnostics_bundle_redaction|test_spatial_notifications_tool|test_runtime_observability|test_data_doctor|test_output_retention|test_theme_selector_parity|cli_doctor_bundle|test_cli_command_surface' -j1` → **100% tests passed out of 65**（FAST 64 + SLOW 1，17.9 s）。

| gate | 命令 | 结果 |
| --- | --- | --- |
| 1 | `rg -n 'NotificationCenterDock' src/app/main_window_docks.cpp` | 命中 2 处（objectName + findChild）✓ |
| 1 | `ctest -R 'test_notification_store\|test_notification_center_dialog' -j1` | 全过（13 + 5 用例）✓ |
| 2 | `ctest -R test_diagnostics_bundle_redaction -j1` | 88 断言 6 用例全过（金丝雀密钥/令牌/用户目录/endpoint 均不出现在 zip 任一成员）✓ |
| 2 | `ctest -R cli_doctor_bundle -j1` | 全过（含缺 `--out` → exit 6 四元组）✓ |
| 3 | `ctest -R test_spatial_notifications_tool -j1` | 33 断言 4 用例全过 ✓ |
| 3 | `rg -n 'spatial:notifications' src/agent/harness/tool_taxonomy.cpp` | 命中（context/read）✓ |
| 4 | `git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` | **7 ≤ 15** ✓ |
| 5 | `ctest -R 'test_runtime_observability\|test_data_doctor\|test_output_retention' -j1` | 32/32 全过 ✓ |
| 6 | `ctest -R test_theme_selector_parity -j1` | 全过 ✓ |
| 6 | `python scripts/check_translation_freshness.py --repo-root .` | 基线 FAIL（21 problems，~236 条 GeorefDualWindow 等他模块债，master worktree 复现）；**本 track 四 context（NotificationCenterDialog/DataDoctorDialog/QgisDesktopWindow/RuntimeObservabilityDialog）缺失数 = 0**（31 条新身份全译）。基线债不在本 track 写范围（仅 *.ts 允许改，其他模块源码不可触碰）→ 记 OUT_OF_SCOPE，本 track 无新增未译身份 |
| 7 | PR_BODY.md 含"未完成工作包"节 | 有（无未完成项）✓ |
| 8 | `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` | 0（两表状态列无 open）✓ |
| 9 | GOAL.md 不可判定词 | 0 ✓ |

### 构建期异常记录（环境，非代码）
- gcc ICE ×3 + ld SIGSEGV ×N（`test_processing_swarm_w1_*` 系列、`test_crs` 等无关目标，均不在本 track TU）；按硬约束降档 `-j1`（交换分区 17.3G 压力史）。所有受影响目标单独重试即过；段错误残留的空二进制/半截 `*_tests.cmake` 已逐个清理重链，最终 ctest 注册完整。
- 对话框测试 merge 语义断言、CLI `--out` 值守卫、`--json` 剥离三处真实缺陷已在迭代中修复并复跑确认。

### 存在性断言（runbook 第 6 步）
- 命令 1（skills）：输出为空 = PASS
- 命令 2（docs/planning refs）：输出为空 = PASS

### git status --porcelain（各 Phase 提交后）
- Phase 1+2（WP-A）commit `01b09fde5c`：提交前 ` M src/app/notification_store.* …`（见上）；提交后仅余 WP-B/C/D 未暂存文件
- Phase 3+4（WP-B）commit `817fc93e4e`：提交前 ` M src/app/diagnostics_bundle.* …`
- Phase 5（WP-C）commit `87cf209241`：提交前 ` M src/agent/…`
- Phase 6+7+8+9（tests/docs/planning）commit `e15828b184` 前 tests/docs 已随前序 commit 入库；最终 `git status --porcelain` = **空（clean）**

## OUT_OF_SCOPE（范围外发现）

- **翻译新鲜度基线债**：master 基线即有 ~236 条未译身份（GeorefDualWindow、其他模块），freshness 脚本基线 FAIL。本 track 仅新增 31 条且全译，不替其他模块补译（写范围外源码不可触碰）。已在 EVIDENCE gate 6 行说明。
- retention 源的 GUI dry-run 产品面（写范围外）；Data Doctor 摘要 provider 注册（面板摘要供给，留后续 track）。
- `mcp_server.cpp`、Dock 副驾驶文件交 05（未触碰）。
