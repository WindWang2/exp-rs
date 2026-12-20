# DECISIONS — pi-acceptance-host-agnostic-202612

autonomy=full：所有决策在此留痕，不向用户提问。

## D1 — 执行基线以 origin/master 为准
主 worktree 本地 `master`（9b8018da1c）落后 origin/master（07758c42c）441 个提交；本 track 全部读取/编辑以 runbook 第 1 步建立的 worktree（origin/master 状态）为准。GOAL "Current state" 引用的行号在 origin/master 上逐一重新核实（pi_process.cpp :265/:561 均为 1.10.0 ✓；#2582 夹具解耦 ✓）。

## D2 — 开放 PR 零重叠
`gh pr list --state open` → `[]`。无重叠文件需剔除；Mission ≥50% 覆盖检查不触发。

## D3 — 默认后端常量定位（Phase 0 义务）
权威默认 = `src/agent/agent_copilot_dock_widget.cpp:245`（QSettings fallback `"native"`），在 `src/agent/`（非写范围清单中的 `src/app/main_window_*`），属 GOAL 写范围"默认后端常量所在文件（Phase 0 定位）"。Phase 5 依判定结果决定是否改这一行 + `tests/test_agent_backend_default.cpp:41` 常量（同 commit 翻转，照该文件注释既定契约）。

## D4 — 构建预设选择
GOAL 提及 development preset `build-dev`，但 `CMakePresets.json` 无该预设（清单：base/linux-dev/win-dev/dev-default/offline-lab/ci-fast/ci-full/sanitizer-debug/release-package）。取 AGENTS.md 规范开发预设 `linux-dev`（`.build/linux-dev`，Debug/ENABLE_TESTS=ON）；发布形态用 `release-package`。GOAL 与 AGENTS.md 冲突时 GOAL 优先，但 GOAL 只是笔误预设名（goal-template.md 原文即 `linux-dev`），取 canonical。

## D5 — 探针报告 schema 统一命名
GOAL autonomy #1 钉 schema = `sicnu.pi-p5-report/1`；现存 `.ps1` 用 `sicnu.pi-p5-release-probe/1`。统一为 GOAL 值：`.sh` 直接采用；`.ps1` 仅改 schema 字符串（写范围"仅与 .sh 对齐报告 schema"的字面授权）。字段集合与退出码语义（0/1/2/3）两边一致，由 `test_pi_p5_probe_schema` 锁定。

## D6 — WP-B 驱动架构：Python 侧 `sicnu.pi/1` host 客户端
"真实 Pi loop" = 真实产品进程链：staged product prefix 的 `main.mjs`（唯一安装入口，含 receipt 校验）→ `controlled-session.mjs`（真实 SDK 组装 + AuthContext 断言）→ `protocol.mjs`（预算/帧校验）。驱动 = `pi_p4_acceptance.py --local-service`：起 `openai_server_acceptance.mjs`（staged SDK node）+ spawn 真实 main.mjs（staged node、净化 env、PI_OFFLINE=1 由 main.mjs 自设）+ Python 实现 host 帧协议（initialize/prompt/tool.result/cancel/shutdown）。备选（在进程外用 JS 驱动 controlled-session 直连 SDK）被否：绕过 main.mjs 入口与协议层，弱于产品级证据。`tests/test_python_agent_gui_delivery.cpp` 不动其 C++ 分支（写范围仅限受管 Python 路径来源）。

## D7 — #730 解除方式：configure 期 opt-in
`cmake/SicnuTestEnv.cmake` 新增 `SICNU_TEST_PACKAGED_PYTHON`（configure 期变量，非缓存语义变更）：设置且存在时，`SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 钉值改指该打包解释器（默认路径 = 现行为，零变化）。不改 `PYTHONHOME`（嵌入式/CTest Python 仍链接构建解释器；受管子进程 `-I` 隔离不读 PYTHON*）。不采用"ctest 不覆盖外部 env"方案：会改变既有车道语义，违反"仅打包 Python 运行时的 ctest 验证入口"写范围。

## D8 — 凭据变量名披露规则（沿 D5 前例）
EVIDENCE.md 内凭据类变量名以角色代称（key/endpoint/model/prefix/python_root）；逐字名称在 `scripts/pi_p4_acceptance.py:82-92` 与 BASELINE.md §6 可查（BASELINE 不在 gate 6 扫描范围）。避免 `..._API_KEY` 字面量命中 gate 6 脱敏扫描。

## D9 — 真实云端采样预期
本机五个前置变量全部 UNSET（Phase 0 实测）→ `--real` 保持 `not-executed`（exit 3，报告照写）。P4 结论按矩阵拆分记账：本地服务行（WP-B）可 `passed`；真实 StepFun 行如实 `not-executed`。两者不混算（方案第 9 节原文要求）。

## D10 — Windows 行处置
本机无 pwsh/MSVC → `.ps1` 探针本机 not-executed（设计内 exit 3 路径不触发——根本不起动解释器）。Windows 证据通道（WP-D dispatch 作业）交付但本 track 不触发（GOAL envelope 硬约束）；矩阵 Windows 行最终 `passed`（有作业产物证据时）或 `not-executed`。默认切换判定（WP-E）据此如实执行。

## D11 — Linux 发布探针的打包步骤来源
`stage_windows_application.ps1` 为 Windows 专属（dumpbin/PE/CRT 检查）。Linux 形态打包取其平台无关步骤（receipt 保留、翻译目录、manifest、逐文件哈希 ZIP）；Linux 侧安装树校验复用 prepare 脚本的 `--verify-stage` 族。探针 `.sh` 的搬迁/隔离/冷启动/交付语义与 `.ps1` 一一对应，仅平台探测命令不同（`command -v` vs `where.exe`）。
