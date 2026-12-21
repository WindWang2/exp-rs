# feat(pi): P4/P5 验收宿主无关化——本地模型服务行实跑、Linux 形态发布探针、GUI 四组合与 Windows 证据通道

Track: `zcode/pi-acceptance-host-agnostic-202612` · 基线 `origin/master@07758c42c` · SDK **1.10.0** · 执行宿主 Linux

本 PR 把 Pi 产品化验收中能在 Linux 宿主完成的部分全部实跑，并交付 Windows dispatch 证据通道。全部结论来自本地命令 + 退出码；未触发、等待或引用在线 CI。

## 未完成项清单（如实声明）

- **Windows P5 实际运行：`not-executed`**——本机无 pwsh/MSVC；新增 dispatch 作业按 GOAL 约束不触发。作业当前为 **dispatchable / not pass-ready**（`.ps1` 既有 O1/O2 缺陷见范围外），修复前不构成 Windows 通过证据。Windows ZIP、搬迁、冷启动与可见双语交付没有当前证据。
- **P4 真实云端模型采样：`not-executed`**——凭据/端点/模型环境变量未设；驱动 `--real` exit 3，0 次真实调用。所需变量名见 `scripts/pi_p4_acceptance.py` 的 `_TEST_ENV_NAMES`，本 PR 不记录其值。
- **默认后端切换：`not-executed`**——方案第 10 节要求 Windows 证据 + P4 `accepted`，两条均不满足；默认保持 Native，Native 回退双向可达。

## 交付内容

1. **WP-A：解除 #730 的打包运行时 ctest 入口**
   - `cmake/SicnuTestEnv.cmake` 新增 `SICNU_TEST_PACKAGED_PYTHON` opt-in：未设时行为不变；设置后 `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 钉值指向打包解释器，`PYTHONHOME` 仍描述构建解释器。
   - 三 stage 备齐（Pi 1.10.0 / Node 24.22.3 / CPython 3.12.16 + 23 wheels）；MVP prepare E2E 预置受管 env root。
   - en/zh × Native/Pi 四组合 **100% passed**（33.48 s），9 有效/4 变化、NoData、CRS、grid、GeoTIFF、2 输入血缘、审批门、结果卡、双语与 checkpoint 恢复无重放全部断言通过；4 张离屏截图留存。

2. **WP-B："SDK 与模型兼容"行实跑**
   - 新 `openai_server_acceptance.mjs`：回环 OpenAI 兼容 SSE 服务，脚本化多轮、流式工具参数、HTTP 429 错误、usage 与终态五类响应。
   - `pi_p4_acceptance.py --local-service` 驱动真实产品 `main.mjs` → `controlled-session.mjs`（真实 SDK 1.10.0 + AuthContext 断言）→ `protocol.mjs`，Python 侧实现 `sicnu.pi/1` host；启动前以 `prepare_pi_product.py --verify-install` 校验完整自包含安装前缀。
   - 固定 3 采样全部通过，五类覆盖布尔全 true，`sdk.pi_version=1.10.0`；报告只含断言/计数/usage，无端点、凭据或模型文本。

3. **WP-C：Linux 形态发布探针**
   - 新 `scripts/pi_p5_release_probe.sh`：Release 构建 → 安装 → ZIP → 仓库外空格+中文搬迁 → 最小 PATH → 冷启动 → 受管 env 预置 → 离屏四组合 → 报告/截图。
   - 最终 exit **2（验收不完整，报告完整）**：`executed:true`、`path_isolated:true`、系统 Node/npm/Python 均未找到；SDK/离线搬迁/双语三行 passed，结果界面行 `partial`（结果卡/资产/掩膜 oracle 已覆盖，上图 click 未覆盖），4 张探针交付段截图（dev harness + 打包 Python + staged Pi；合成模型标签与回答行已遮蔽）。
   - `.ps1` 与 `.sh` 共用 `sicnu.pi-p5-report/1` schema；`test_pi_p5_probe_schema` 1/1 passed。
   - 边界：Linux 包按 `PiRuntime.cmake` 设计不含 Node/Pi；Pi 段使用真实 staged 1.10.0 前缀，报告明示，不冒充随包 Node。
   - 失败证据保留：首次 Release 构建 107 min 超过 90 min 预算；随后修复 ZIP 执行位/symlink 与 Catch2 filter 两处探针缺陷，用同一构建 `--skip-build` 完成，未重复发布构建。

4. **WP-D：Windows 证据通道**
   - `platform-tests-optin.yml` 新增 dispatch-only `pi-p5-release-probe`：自备依赖/stage、构建 Release 包树与 harness、运行 `.ps1`、上传报告与已遮蔽截图、写 job summary。
   - YAML 静态校验 `ok`，作业名存在；本 track 不触发。

5. **WP-E：台账与默认判定**
   - 更新 `implementation-ledger.md`、`windows-packaging.md`、`model-validation.md`、`docs/ci/queue-governance.md`。
   - 默认保持 Native；`test_agent_backend_default` 2/2 passed。

## 本地证据

| 检查 | 结果 |
| --- | --- |
| GUI 四组合 | `ctest-gui-fourway-3.log` → exit 0，100% passed |
| 本地服务驱动 | `p4-local-service-5.log` → exit 0，3 采样、五类覆盖全 true |
| Linux 发布探针 | `p5-probe-run-11.log` → exit 2（result_ui partial，报告完整），`executed:true`、`path_isolated:true` |
| 报告 schema | `ctest-schema-13.log` → 1/1 passed |
| 默认后端回归 | `ctest-agent-backend.log` → 2/2 passed |
| Windows YAML | `yaml.safe_load` → `ok`；作业未触发 |
| 脱敏 gate | EVIDENCE + P4/P5 证据目录 → 0 命中 |

验证范围：preset configure、受影响目标构建与 targeted Catch2 回归；全量 preset build/ctest 未执行（GOAL targeted 车道，D25），不声明全量套件通过。

完整命令、退出码、失败轮次与矩阵逐行见 `.planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md`。

## 验收矩阵（本 PR 相关行）

| 行 | 结论 |
| --- | --- |
| SDK 与模型兼容 | **passed（local-service 驱动级）**；真实 StepFun 另列 not-executed |
| 宿主权威 / 审批 | **partial（dev 四组合级）**；正向任务/审批有证据，进度/取消与审批负例未在本 track 执行 |
| NDVI | **passed（dev 四组合级）** |
| 结果界面 / 双语 | **partial（dev 四组合级）**；结果卡/进程内恢复与 en/zh 标签有证据，上图 click、应用重开、错误弹窗、任务标题、真实重启未执行 |
| 离线·搬迁 | **partial（Linux 发布探针级）**；Windows 行 not-executed，Linux 包按设计不含 Node/Pi |
| 回归 | **partial（本 track 子集）**；backend 2/2、schema 1/1、四组合全绿，外部 bridge/语言启动未执行 |

## 范围外发现

- `.ps1` 探针仍有两个既有问题：空 `managed-env` 目录未预置；含逗号 Catch2 测试名被解析为多个 filter。本 PR 写范围只允许 `.ps1` schema 对齐，已记入 EVIDENCE `OUT_OF_SCOPE`，交 Windows 探针后续维护。
- 独立 `.ps1` 仍未强制 `SICNU_TEST_REQUIRE_PI=1` 或四图清单，可能空过跳过 Pi 组合的执行；Windows workflow 后处理已强制四图清单，但独立脚本行为修复仍属范围外。
- `.ps1` 非 Windows guard 仍写 `platform='windows'`（P3，pre-existing）。

## 复核

三份独立只读审查已完成并写入 `REVIEW_LOG.md`：

- **#1 基线审计**：最终无 open P0/P1；矩阵降级、staging glob、证据引用、schema/error 对齐、Windows not-pass-ready、npm/基线措辞均 fixed/justified。
- **#2 对抗审查**：最终无 open P0/P1；隔离 fail-closed、ZIP symlink 校验、截图布局遮蔽、本地服务子进程回收、Windows sanitized upload/summary 均 fixed；Windows 独立探针 O1/O2/O4 与 platform O3 记范围外。
- **#3 Standards/Spec**：最终无 open P0/P1/P2；result_ui 降为 partial→exit 2，full-suite 未执行按 GOAL targeted 车道记 D25，D21/D22/D24 与 Windows 边界均 justified。

合计未关闭 P0 = 0、P1 = 0、P2 = 0；P2/P3 全部 fixed 或 justified。
