# feat(pi): P5 发布探针与 P4 真实采样实跑取证，达标后默认后端切换

Track: `zcode/pi-p4-p5-execution-and-default-flip`（基于 `origin/master` @ `2ce21996`，**SDK 1.7.0**；03 `pi-sdk-1-8-integration` 未合入（其 PR #2268 开放中），按 GOAL 备选路径执行并在全部结果标注 SDK 版本）。执行主机：Linux（cachyos-3080）；全部证据为本地命令 + 退出码，详见 `.planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md`。

## 未完成项清单（如实声明）

- **P5 探针的 Windows 实际运行：`not-executed`**——执行主机为 Linux，无 pwsh/powershell（`pwsh` 调用实测 exit 127）与 MSVC/dumpbin；探针对非 Windows 宿主按设计 exit 3 + `executed:false`（guard 静态引用 `scripts/pi_p5_release_probe.ps1:81-83,137-143`）。Windows ZIP、空格+中文搬迁、PATH 隔离、冷启动与可见双语交付取证均未产生；不伪造 `probe-report.json`。
- **P4 真实模型采样：`not-executed`**——凭据/端点/模型/product-prefix/python-root 五前置全缺（报告 `config_probe` 五项布尔 false）；驱动 `--real` exit 3；0 次真实调用。所需变量名按 D5 规则代称，逐字见 `scripts/pi_p4_acceptance.py:82-92` 与 BASELINE §5。
- **默认后端切换：`not-executed`**——「离线·搬迁」行未执行 → 默认保持 Native（`agent_copilot_dock_widget.cpp:245` 未改动）；`test_agent_backend_default` 2/2 断言 native 默认 + 显式 pi/native 双向可达（回退可达）。
- **Python mask GUI 四组合：`not-executed`**——数据层 oracle 已由 Python stage `--smoke` 在本机实跑通过（CPython 3.12.16，valid 9 / changed 4 / 2 连通域）；GUI 四组合受 `cmake/SicnuTestEnv.cmake:159-165`（#730）钉值与受管 env root 未预准备双重阻塞（EVIDENCE Phase 3 bonus 节，含两次复现与归因）。

## 交付内容

1. **P4 验收夹具版本漂移修复（红→绿，独立归档复现）**：master 上 #2256（1.7.0 升级）与 #2254 验收夹具失配——夹具仍钉 `pi 1.5.2`、引用已删除的 `vendor/pi/runtime.lock.json`、硬编码 Windows target 与 `node.exe`，而产品 verify/handshake 已钉 1.7.0 与平台化 `SICNU_PI_NATIVE_TARGET`/`SICNU_PI_NODE_EXECUTABLE`（`pi_process.cpp:44-54`）。红跑（未修复源码重建，独立归档 `build-logs/pi-p4-real-red/report-en.json`）：驱动 exit 1、测试二进制 exit 42、`test_python_agent_gui_delivery.cpp:598 REQUIRE(file.open)` 失败（31 断言 30 过 1 失败）。修复 10 处（平台条件常量镜像 `test_r31_t02_gui.cpp:192-202`；lock 名、receipt/evidence/report 版本钉值），全部位于 #2254 新增的 Pi acceptance fixture 代码区（仅被该 TEST_CASE 使用）与驱动报告字段；`Q_OS_WIN` 分支取值与旧行为逐字一致（对抗审查独立核对）。绿跑：en/zh_CN 双绿。
2. **三 stage Linux 形态备齐（gate 1）**：Pi SDK 1.7.0 + product wrapper（verify passed）+ CPython 3.12.16，receipt 齐全（`build-logs/pi17-stages/*/share/sicnu-geo-rs/*.json`）；Node 归档 sha256 与 master 锁精确一致（零下载）；Python stage smoke 首次在 Linux 实跑出方案第 9 节 9/4 oracle（`build-logs/stage-python-smoke-1.log`）。
3. **P4 夹具实跑取证（P4 夹具级别）**：`pi_p4_acceptance.py --language en|zh_CN --runs 1` 均 exit 0；报告 `status: passed`、SDK 1.7.0、`cost_status: unpriced`/`cost: null`、first delta/tokens 全记录；9 布尔 oracle + assetId（12 像元 NDVI=0.5、grid、EPSG:32648、GeoTIFF、单输入血缘、审批门、上图动作、恢复无重放、双语）；8 张 `QWidget::grab()` 截图（来源注记：P4 夹具产物，非 P5 探针）。host-Node 限定：夹具 node 为宿主 v24.21.0，报告 24.22.3 是产品钉值常量。
4. **台账/文档**：`implementation-ledger.md` 新增「2026-12-08 基线 / 2026-12-09 实跑对照（master@2ce21996，SDK 1.7.0）」节 + P4/P5 阶段表行；`windows-packaging.md` 探针节增宿主前提注记；`model-validation.md` 无需修改（驱动语义未变，D9/D12 记录）。
5. **复核**：三份独立只读审查（基线审计 / 对抗 / Standards-Spec）全部完成并写入 `REVIEW_LOG.md`（见下方「复核」）。

## 验收矩阵（方案第 9 节相关行，本地证据）

| 行 | 命令 | 退出码 | 截图 | 状态 |
| --- | --- | --- | --- | --- |
| SDK 与模型兼容 | fixture 驱动 en/zh（staged Pi prefix + 真实 `sicnu.pi/1` + protocol/checkpoint + usage/metrics） | 0/0 | `pi-p5-screenshots/approval-full-{en,zh_CN}.png` | **fixture-mock passed**（进程内受控 wrapper 不发起 HTTP；本地 OpenAI 兼容服务 not-executed；真实 StepFun → not-executed） |
| 离线·搬迁 | `pwsh scripts/pi_p5_release_probe.ps1 …` | 127（解释器缺失） | —（不伪造） | **not-executed**（Linux 无 pwsh/MSVC） |
| 结果界面 | fixture 驱动（结果卡 assetId + 上图动作 + GDAL 12 像元 oracle） | 0/0 | `pi-p5-screenshots/result-{en,zh_CN}.png` | **fixture-level passed**（未覆盖工程重开） |
| 双语 | fixture 驱动（appliedLanguage 绑定 + 译文标签断言） | 0/0 | 8 张 `{approval,approval-full,result,restored}-{en,zh_CN}.png` | **fixture-level passed**（未覆盖错误弹窗/任务标题/真实重启） |
| NDVI | fixture 12 像元 NDVI=0.5；Python stage smoke 9 有效/4 变化 | 0 | —（数据层） | fixture 通过；python mask GUI 四组合 not-executed（宿主约束） |

**覆盖边界**：fixture 行为 `rs:spectral_index` 单输入场景；python 变化掩膜 GUI 路径、本地 OpenAI 兼容服务、工程重开、错误弹窗与真实语言重启均未执行（详见 EVIDENCE「oracle 覆盖边界」）。矩阵其余行属前序阶段范围。

→ 未全行通过 → 按方案第 10 节默认不翻转：`default-flip: not-executed`。

## 复核

三份独立只读审查全部完成（`REVIEW_LOG.md`）：

- **#1 基线审计**：15/15 事实独立复核一致；开放 PR 零写范围重叠；03 触碰面仅 `conversation_metrics.*`(+39) 与台账(+14)。P0=0、P1=0、P2=1（fixed）、P3=4（3 fixed / 1 justified）。
- **#2 对抗审查**：P0=0、P1=0；P2=3、P3=11 全部 fixed（含独立验证：报告/日志/截图无密钥值/endpoint/模型文本泄漏；P5 not-executed 无冒充；8 张截图与报告 assetId 逐一对应；默认 native 未动、回退双向可达；Windows 分支逐字等价）。
- **#3 Standards/Spec**：AGENTS.md 四准则无实质违反；P0=0、P1=2（均为文档准确性，fixed）；P2=6、P3=7 全部 fixed/justified；写范围审计无越权（read-only 文件零触碰）。

**合计 P0 = 0、P1 = 2（fixed）**；P2/P3 全部 fixed or justified（逐条 disposition 见 REVIEW_LOG）。

## 后续风险

- SDK 硬编码 `1.7.0`（夹具 6 处 + 驱动报告字段）：03（#2268，1.8.0）合入后 lock 改名 `pi-1.8.0-runtime.lock.json` 且 verify/handshake 升版，夹具需同步常量并重跑 en/zh（EVIDENCE O5）。03 不会自动同步验收夹具。
- 本 PR 与 #2268 在 `implementation-ledger.md` 有 append 型重叠，rebase 按 runbook 第 4 步处理。

## 范围外发现

- O1（P2）`src/agent/CMakeLists.txt:294-299` `CMAKE_CONFIGURE_DEPENDS` 残留已删除 lock 路径（功能无损）。
- O2（P2）`cmake/SicnuTestEnv.cmake:159-165`（#730）钉 `SICNU_PYTHON_EXECUTABLE` 使打包 3.12 运行时无法经 ctest 验证。
- O3（信息性）默认常量行号随 master 漂移（上波 :204 → 本轮 :245），内容未变。
- O4（P3）探针 `New-Report` 非 Windows 也写 `platform='windows'`（pre-existing；本 track 未运行，不产生假通过）。
