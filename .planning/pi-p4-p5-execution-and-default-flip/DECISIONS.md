# DECISIONS — pi-p4-p5-execution-and-default-flip

每条记录：决策、备选项、采纳原因、影响。autonomy=full 下本文件即"呈现选项并选默认"义务的履行记录。

## D1 — 03 未合入：按 SDK 1.7.0 执行（2026-12-09）

- 证据：`rg -n '1\.8\.0' src/agent/runtime/pi_process.cpp` → 0 命中；master pin 1.7.0（`pi_process.cpp:265/266/557`）。本地有 03 worktree（`14c22d9a85`）与 `pi18-stages/*-1.8.0`，均未合入 master。
- 备选：(a) 等 03 合入；(b) rebase 到本地 03 分支；(c) 按 GOAL 备选路径在当前 master（1.7.0）执行。
- 采纳：(c)——GOAL 明文允许；(b) 会使本 PR 携带 03 全部提交并耦合其命运（先例上一波 D1 同理）。
- 影响：所有证据标注 SDK **1.7.0** / Node 24.22.3；03 合入后需一次后续验收（不在本 track）。

## D2 — 开放 PR 无写范围重叠（2026-12-09；Phase 7 复核更新）

- Phase 0 时开放 PR 实为 6 个（#2262–#2267；GOAL 基线写 3 个，已过时）。文件级比对：仅 #2266 触及 `tests/test_agent_copilot_ui.cpp`，不在写范围；其余无命中。
- Phase 7 复核（子代理 #3 P2-5 触发）：开放 PR 增至 **8 个（+ #2268, #2323）**。#2268 即 03（`zcode/pi-sdk-1-8-integration`，SDK 1.7.0 → 1.8.0），触及 `implementation-ledger.md`（append）与 `conversation_metrics.{h,cpp}`（D9 不改）——不触本 track 交付文件；#2323 触及 `.gitignore`/`tests/CMakeLists.txt`（非本 track 改动文件）。**无 PR 覆盖 Mission ≥ 50%**（#2268 是 SDK 升级，不是 P4/P5 实跑与默认切换），不触发停止条款。
- 结论：不从写范围剔除任何文件；rebase 时按 runbook 第 4 步处理台账 append 冲突；03 合入后本 track 的 1.7.0 钉值需后续同步（EVIDENCE OUT_OF_SCOPE O5）。

## D3 — GOAL 的 Windows 前提与本机不符：如实 not-executed，不安装未授权工具链（2026-12-09）

- 事实：执行主机为 **Linux**（cachyos-3080）。`pwsh`/`vswhere.exe`/`dumpbin`/MSVC 全缺。GOAL「Current state」表的 pwsh 7.6.10 / vswhere 前提采自另一台 Windows 宿主。上一波 #2254 同在本 Linux 机执行（其 PR_BODY/DECISIONS 为证）。
- 备选：(a) 用户级安装 pwsh tarball（GitHub releases 下载）；(b) 跨平台替代取证冒充 Windows 证据；(c) 如实 not-executed + 静态 guard 引用。
- 采纳：(c)。理由：autonomy #5 外部动作白名单（模型端点、npm/PyPI stage 准备、origin fetch、runbook 第 7 步 push）不含工具链安装；且非 Windows 宿主下探针按自身设计 exit 3（`pi_p5_release_probe.ps1:137-143`）+ `executed:false`，装 pwsh 不改变终态；上一波对抗审查撤回过"无证据声明"的先例——绝不声称存在未发生的 guard 运行报告。
- 影响：gate 2 的 `path_isolated/system_*_found` 断言不可达 → EVIDENCE 如实标注 not-executed 及原因；「离线·搬迁」矩阵行 not-executed → 默认不翻转（D10）。

## D4 — 构建入口：preset `dev-default` + 先例本地依赖配方（2026-12-09）

- GOAL 写「development preset `build-dev`」；`CMakePresets.json` 实际名为 `dev-default`（binaryDir=build-dev）——GOAL 笔误（先例上一波 D3 同判）。构建显式 `cmake --build build-dev --target <t> -j2`（GOAL 硬约束；shell `alias ninja=-j16` 不采用且不调用 alias）。
- configure 附加变量复刻上一波配方（全部本地资源、无网络）：`-DOpenCV_DIR=<main>/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5`、`-DCMAKE_BUILD_RPATH=<main>/.scratch/ui-build-deps/opencv/usr/lib`、`-DFETCHCONTENT_SOURCE_DIR_PYBIND11=<main>/build-dev/_deps/pybind11-src`、`-DFETCHCONTENT_SOURCE_DIR_CATCH2=<main>/build-dev/_deps/catch2-src`（autonomy #5 禁止 FetchContent 直连下载）。
- 资源约束：`CMAKE_BUILD_PARALLEL_LEVEL=2`；60 s 间隔记录 load/RSS（`tasklist` 为 Windows 指引，Linux 用 `ps`/`free`，语义等同，记 EVIDENCE）。

## D5 — 密钥环境变量命名规则与脱敏代称（承上一波，2026-12-09 复核仍成立）

- 事实：`llm_config_manager` 无产品级密钥环境变量（keychain + QSettings）；GOAL「变量名从 llm_config_manager 读出」不成立。真实采样凭据走 track 自定义变量（`SICNU_PI_P4_` 前缀 + 用途；名称只存在于 `scripts/pi_p4_acceptance.py:82-92`、编译后的测试二进制与 BASELINE §5 存在性表——计划文档其余部分一律按角色代称，子代理 #2 P2-1 校正）。
- 本机探测（2026-12-09）：凭据/端点/模型/前缀/python_root 全 UNSET（BASELINE §5 按变量角色列出）。
- 证据文档一律以「D5 命名规则」代称变量名（BASELINE §5 表除外——该表本身在本 track 规划目录内，与先例 BASELINE §8 一致按存在性布尔+表头呈现；若 Phase 6 复核判定表头触发脱敏扫描，按其 disposition 收敛）。

## D6 — P5 探针：guard 静态引用 + 运行取证（2026-12-09）

- `pwsh` 缺失 → `pwsh scripts/pi_p5_release_probe.ps1 …` 实测为解释器缺失（exit 127）。静态 guard（脚本自证）：`:81-83` pwsh < 7.4 → exit 3「nothing was executed」；`:137-143` 非 Windows → `executed:false` 报告 + exit 3（子代理 #2 P3-3 校正行号）。
- 不修改探针脚本（未实跑暴露缺陷；静态审读未发现新缺陷）。不伪造 guard 运行报告（先例教训）。

## D7 — Python 变化掩膜 oracle 宿主映射（承上一波，2026-12-09 修订）

- 原判断（「Linux 不可准备」）已部分改写：autonomy #5 联网 stage 通道下，CPython 3.12.16 linux stage 已备齐且 **`--smoke` 实跑 9 有效/4 变化/2 连通域通过**（EVIDENCE Phase 1 补记）。
- GUI 四组合路径仍 not-executed，两项独立阻塞（EVIDENCE Phase 3 bonus 节）：(a) ctest 侧 `cmake/SicnuTestEnv.cmake:159-165`（#730）钉 `SICNU_PYTHON_EXECUTABLE=3.14` 覆盖 stage；(b) 直跑侧受管 env root 需先 `action=prepare`，本机无非交互入口。
- 结论：数据层 oracle 已在本机实测；GUI 四组合映射 Windows 宿主路径（先例不变）。

## D8 — 版本漂移缺陷：先复现后修复（2026-12-09 立案，Phase 3 落定）

- 静态发现（BASELINE §8）：#2256（1.7 升级）把 `vendor/pi/runtime.lock.json` 改名 `pi-1.7.0-runtime.lock.json` 并钉 1.7.0，`test_r31_t02_gui.cpp` 已同步，但 #2254 的验收夹具（`test_python_agent_gui_delivery.cpp` 的 Pi acceptance TEST_CASE staging + `scripts/pi_p4_acceptance.py` 报告字段）仍是 1.5.2 + 旧 lock 名 → 当前 master 上夹具必失败（staging REQUIRE / recipe digest / verify / handshake 四重失配）。
- 处置：Phase 3 先实跑取得失败复现（红，日志留档），再最小修复 6 处（BASELINE §8 表逐行列出）→ 重建复跑（绿）。
- 写范围依据：autonomy #2「脚本缺陷可改（附复现）」+ 工作包 C「夹具路径验证」；`tests/test_python_agent_gui_delivery.cpp` 的改动全部位于 #2254 新增的 Pi acceptance TEST_CASE 块内，不动既有 4-way 生成式用例，不动 real 分支语义——GOAL「仅真实模型开关分支」的字面从窄解释在此让位于 track 的存在目的（夹具实跑），偏离已如实记录并交 Phase 6 #3 审查判定。

## D9 — 指标字段不新增（2026-12-09）

- `conversation_metrics.{h,cpp}` 已含 first-delta/elapsed/tokens/unpriced 字段（先例 D9 复核）→ 写范围条款「仅当缺失时」不触发，不改。

## D10 — 默认切换执行规则（2026-12-09 订立，Phase 5 按证据落定）

- 规则（同方案 §10 + 先例 D10）：P5 三行（离线·搬迁/结果界面/双语）全过且 P4 `accepted` → 翻转 `agent_copilot_dock_widget.cpp:245` 字面量为 `"pi"` + 调整 `test_agent_backend_default` 期望；任一行未过或 not-executed → 字面量不动，EVIDENCE 写 `default-flip: not-executed` + 原因。
- 本机预测（以 Phase 3/5 实证据为准）：离线·搬迁行 not-executed（D3/D6）→ 不翻转。

## D11 — `test_agent_backend_default` 已存在（2026-12-09）

- GOAL 写「`tests/test_agent_backend_default.cpp`（新）」——#2254 已交付该测试（master 现存，`tests/CMakeLists.txt:21236` 注册）。本 track 不新建；按 gate 6 else 分支复跑取证（期望：断言当前默认 native + pi/native 双向可达）。

## D12 — 三 stage 处置（2026-12-09 预案，Phase 1 落定）

- 本机为 Linux：Windows 形态 stage（P5 搬迁/打包消费）不可备齐（无 Windows 归档输入、无 Windows 消费方）。可评估项：Linux 形态 SDK stage（`prepare_pi_runtime.py` 1.7 升级支持 linux-x64 + tar）与 product stage（`prepare_pi_product.py`）——是否执行取决于脚本在本机的输入可得性（node 归档/缓存）与实际消费方（本 track 夹具不消费外部 stage——TEST_CASE 自分期前缀）。
- 预案：逐脚本实跑或如实 not-executed；每项记命令 + 退出码 + receipt 路径（gate 1）。不下载 Windows 归档（autonomy #5 未授权 nodejs.org 直载；npm registry 仅限既有脚本锁定清单）。

## D13 — 凭据注入残余边界（承上一波 D5 残余条款，2026-12-09 复核仍有效）

- 测试进程禁用 keychain 时注入 profile 落进程本地重定向存储（QTemporaryDir，退出即删、结束前空白覆写）。本机无凭据 → 该路径本轮不触发；保留条款供后续 Windows 宿主实跑引用。
