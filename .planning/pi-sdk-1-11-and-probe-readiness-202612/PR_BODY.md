# feat(pi): SDK 1.10.0 → 1.11.0、Windows 发布探针脚本修复、原生运行时响应上限（#2847）与验收矩阵补齐

Track: `zcode/pi-sdk-1-11-and-probe-readiness-202612` · 基线 `origin/master@8de0c23f44` · SDK **1.10.0 → 1.11.0** · 执行宿主 Linux

**未使用 CI，验收全部来自本地命令。** 全部命令、退出码与逐行矩阵见 `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md`；未使用任何远端运行结果或 PR 检查状态。

## 交付内容

1. **WP-A：SDK 1.11.0 升级** — `vendor/pi/pi-1.11.0-runtime.lock.json`（commit `968e9384…`、npm integrity、源归档 sha256）；AuthContext 补丁在 1.11.0 上重推（7 锚点逐字节一致、全部哈希重算）；package-lock 重生成（121 包、notices 重算）；`version.mjs` / `pi_process.cpp:265,:561` 握手常量 / `prepare_pi_runtime.py` 锁名 / `PiRecipe.cmake` 陈旧 1.8.0 锁名同步。离线重建 exit 0 且两 stage 逐字节一致。
2. **WP-B：新 API 验证** — AuthContext red/green 在 1.11.0 重做（红：未补丁闭包授权 39 个 ambient OpenAI 模型 exit 1；绿：补丁闭包 exit 0）；`ModelRuntime` 生命周期测试（创建 / dispose / 凭据写入不丢 / 幂等 / dispose 后 refresh 停止）；`dispose()` 不接入 wrapper、`directCallError` 产品不可见（均记录于 DECISIONS D15/D16）；研究记录 `docs/research/2026-12-23-pi-1-11-upstream.md`（CHANGELOG 全文逐字 + 签名 + 供应链 + 影响矩阵）。
3. **WP-C：Windows 探针 fail-closed 修复**（03 track 范围外 O1/O2/O3/O4）— managed-env 预置（`test_python_agent_mvp` prepare，等价 .sh env 集）；Catch2 filter 无逗号通配前缀；`SICNU_TEST_REQUIRE_PI=1` 强制；精确四图清单 fail-closed；`platform` 按宿主取值。`-SelfTest` 入口 + `test_pi_p5_probe_schema` 新 SECTION 静态锁定（非 pwsh 宿主的持久守卫）。本机无 pwsh → `verified-on: static`。
4. **WP-D：#2847 原生运行时响应上限** — `NativeConversationRuntime` 单次模型响应聚合字节上限（content+reasoning，默认 16 MiB）+ 总 wall-clock deadline（默认 10 分钟/请求）；超限 typed 终态、事件循环 settle 不 reentry；`SICNU_NATIVE_RESPONSE_*` env 覆盖沿用 `SICNU_LLM_TRANSFER_TIMEOUT_MS` idiom。回归 `tests/test_native_conversation_runtime_limits.cpp`（loopback SSE：合法长响应不截断 / 聚合超限 typed 失败 / deadline 终止 stall 流）。
5. **检查点准入表移动**（自契约强制）— `conversation_checkpoint_store.cpp` / `pi_conversation_runtime.cpp` 的 pinned 1.10.0→1.11.0、legacy 1.8.0→1.10.0（文件自带"must move together"契约，GOAL 只读假设被 Phase 0 复核推翻；与 1.10 track D-008 同型）；五个 C++ 测试的版本夹具同步。
6. **WP-E：验收矩阵与台账** — 本地服务驱动、dev 四组合与全部 targeted ctest 用 1.11.0 重跑；三份台账更新。

## 未完成项清单（如实声明）

- **Windows P5 实际运行：`not-executed`** — 本机无 pwsh/MSVC；本 track 不触发 dispatch 作业（No CI 硬规则）。三处 `.ps1` 缺陷已修复且有静态自测 + schema 锁，但 Windows 证据仍需人工 dispatch 后产生；作业为 dispatchable / pass-ready（脚本侧），证据 not-executed。
- **P4 真实云端采样：`not-executed`** — 凭据变量未设（九个 `_TEST_ENV_NAMES` 变量全 UNSET）；驱动 fixture 模式 exit 0。
- **默认后端切换：`not-executed`** — 方案第 10 节要求 Windows 证据 + P4 `accepted`，两条均不满足；默认保持 Native（`agent_copilot_dock_widget.cpp:351` 未改）。
- **桥接侧 devDependency（pi/package.json）保持 1.10.0** — 桥接为外部 Pi 扩展（ADR 0122），与产品运行时解耦，写范围只读；记 OUT_OF_SCOPE。
- **Follow-up（合并后）**：`pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 应加入 `.github/workflows/pi-runtime.yml` 的 `node --test` 列表（本 track 禁改 `.github/**`，审查 #2-1）。

## 验收矩阵（本 PR 相关行，完整逐行见 EVIDENCE.md）

| 行 | 结论 |
| --- | --- |
| SDK 与模型兼容 | **passed（local-service 驱动级，1.11.0）**；真实 StepFun 另列 not-executed |
| 默认行为收口 | **partial（Node 套件级）**；ambient 拒绝 red/green 有证据，恶意项目扩展/仅配置端点未在本 track |
| 宿主权威 / 审批 | **partial（dev 四组合级）**；正向路径有证据，负例未在本 track |
| 取消/故障 | **partial（C++ 回归级）**；Native 取消/预算/deadline/聚合超限有证据，Pi 侧全矩阵未在本 track |
| NDVI | **passed（dev 四组合级）** |
| 结果界面 / 双语 | **partial（dev 四组合级）**；结果卡/恢复无重放/双语标签有证据，退出重开/上图 click/错误弹窗未在本 track |
| 离线·搬迁 | **partial（离线重建级）**；重建 exit 0 + 逐字节一致 + verify-install；ZIP/搬迁/PATH 隔离 not-executed |
| 依赖/许可 | **passed（打包测试级）** |
| 回归 | **partial（本 track 车道级）**；backend/schema/四组合/Node/C++/打包全绿；外部 Pi bridge 子项 not-executed |

## 本地证据（摘选，全量见 EVIDENCE.md）

| 检查 | 结果 |
| --- | --- |
| Node/SDK 全套件（staged node 24.22.3） | 69/69，0 失败 0 跳过（`node-suite-final.log`） |
| C++ battery（pi_process/pi_conversation/store/r31/native/probe schema） | 49/49，0 skip（`ctest-gate4-cpp.log`） |
| #2847 limits | 3/3（`ctest-native-limits.log`） |
| dev 四组合（en/zh × Native/Pi @ 1.11.0） | exit 0，精确四图（`ctest-gui-fourway.log`） |
| P4 fixture + 本地服务驱动 | 均 exit 0，`pi_version == 1.11.0`，五类覆盖全 true，`install_verified: true` |
| 打包测试 | 25/25 OK（含 archive_sha256 新钉值） |
| AuthContext red/green @ 1.11.0 | 红 exit 1（39≠0）/ 绿 exit 0 |
| 离线重建 | exit 0，两 stage 逐字节一致 |
| 脱敏 / 存在性断言 / `git diff origin/master -- .github` | 唯一命中为检查命令自身行 / 0 MISSING / 无输出 |

注：Windows 探针形态的 exit 语义沿用 schema 锁定契约——`result_ui` 行在本 harness 形态恒为 partial，故全绿运行亦以 exit 2（完整报告的部分通过）收束，`.sh` 同（审查 #2-9 记录）。

## 复核

三份独立只读审查已完成并写入 `REVIEW_LOG.md`：

- **#1 基线审计**：无 P0/P1；O1 行号锚点漂移按实测修正。
- **#2 对抗审查**：无 P0；P2 ×2（lifecycle 未入 CI → justified + follow-up；隔离测量 fail-open → **fixed** 两道闸）+ P3 ×11（4 fixed：archive_sha256 钉值、错误文案副本、SelfTest 顺序、`.sh`/schema 记录类）。
- **#3 Standards/Spec**：无 P0/P1；P3 ×6 全 fixed（矩阵回归行降 partial、limits 日志落盘、台账 69/69、D21 决策补条、PR_BODY 回填、ctest 前缀记录）。

合计未关闭 P0 = 0、P1 = 0、P2 = 0（1 fixed + 1 justified）；P3 全部 fixed 或 noted/justified（REVIEW_LOG 发现台账逐条）。
