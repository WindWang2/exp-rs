# feat(pi): P4 真实模型验收、P5 Windows 发布可见双语交付取证与默认后端切换

Track: `zcode/pi-p4-p5-acceptance-default`（基于 `origin/master` @ `c728cf9a`，SDK 1.5.2；03 `pi-sdk-1-7-integration` 未合入且远端无分支，按 GOAL 备选路径执行并在所有结果标注 SDK 版本）

## 交付内容

1. **P4 验收驱动**（`scripts/pi_p4_acceptance.py` + `tests/test_python_agent_gui_delivery.cpp` 新增 env 门控 TEST_CASE，仅新增）
   - 夹具路径（默认门控 `SICNU_PI_P4_ACCEPTANCE=1`，常规套件 SKIP 不计失败）：分阶段宿主 Node 前缀（与既有 `test_r31_t02_gui` 同技术）驱动产品内 Pi 后端 + 真实 `pi/product-runtime` protocol.mjs/checkpoint.mjs，双语（en/zh_CN）NDVI 交付；断言 4×3 全部 12 像元、EPSG:32648、grid、GeoTIFF、assetId、血缘、审批门、结果卡上图、恢复无重放；`agent.run.metrics` backend=pi / cost_status=unpriced / cost=null / first_model_delta_us / elapsed_us / tokens 全记录。
   - 真实分支（`SICNU_PI_P4_REAL=1`）：要求已装 Pi product 前缀 + 受管 Python 环境 + 凭据环境变量（值仅内存注入产品配置来源，绝不落盘/打印）；缺前置 → 精确 SKIP。
   - 本机证据（Linux，SDK 1.5.2）：`--language en --runs 1` 与 `--language zh_CN --runs 1` 均 exit 0，oracle 逐项 true，报告 `build-logs/pi-p4-real/report-{en,zh_CN}.json`，截图 8 张（`QWidget::grab()`，`build-logs/pi-p5-screenshots/`）。python 变化掩膜 oracle（9 有效/4 变化、NoData 255、2 输入血缘）需受管 CPython 3.12.16 + wheelhouse，Linux 宿主不可离线准备 → 该子场景在 Windows 宿主映射到既有四组合测试，本机 not-executed（DECISIONS D7 逐行写明）。
2. **P4 真实模型采样：`not-executed`**——本机无任何凭据环境变量（探测只查存在性）；驱动 `--real` exit 3 + 报告 `status: not-executed`；0 次真实调用，不伪造采样记录。
3. **P5 发布探针**（`scripts/pi_p5_release_probe.ps1`，Windows 全链路 + 非 Windows guard）：Release 构建复用/单次全量 → `stage_windows_application.ps1` → 空格+中文仓库外搬迁 → 子进程环境隔离探测（`where.exe` 经 `Start-Process -Environment` 在最小 PATH 子进程内测量 → `path_isolated`/`system_node_found`/`system_npm_found`/`system_python_found`）→ 离屏冷启动 `bin\sicnu_geo_rs.exe` → 四组合交付（搬迁安装作为 Pi 前缀 + 包内 Python 作为受管引导，Pi 分节真实驱动打包 Node/Pi 运行时 + 回环模型夹具）→ 控制台日志脱敏后落盘 + `probe-report.json` + 截图；退出码 0/1/2/3 语义齐备；`-TestBuildDir` 提供测试 harness（Release 树 `ENABLE_TESTS=OFF` 无测试二进制，属台账约束）。要求 pwsh ≥ 7.4。本机无 pwsh/MSVC → 运行 `not-executed`（如实标注，不冒充发布结果；两次候选包被停止的先例）。对抗审查发现的 4 个 P1（exe 定位/隔离探测对象/交付二进制缺失/"packaged runtimes"失实）已在 Phase 7 全部修复——修复为静态核验（本机无 pwsh 无法运行探针）。
4. **默认后端：不翻转（`default-flip: not-executed`）**——按方案第 10 节，默认切换要求四行验收全过；「离线·搬迁」行未执行 → 默认保持 Native（`agent_copilot_dock_widget.cpp:204` 字面量未改动）。新增 `tests/test_agent_backend_default` 断言：文档化默认 = native、显式 pi/native 双向可达（回退可达性）；若未来四行全过，同一 commit 翻转字面量与测试常量即可（DECISIONS D10/D12）。
5. **台账/文档**：`implementation-ledger.md` 新增 2026-12-03 对照节 + P4/P5 阶段表行更新；`windows-packaging.md` 增「Release probe」节；`model-validation.md` 增「Acceptance driver」节。

## 验收矩阵四行（本地证据，详见 `.planning/pi-p4-p5-acceptance-default/EVIDENCE.md`）

| 行 | 结果 |
| --- | --- |
| SDK 与模型兼容 | passed（fixture 端点；真实 StepFun not-executed，见上） |
| 离线·搬迁 | **not-executed**（无 Windows 工具链宿主） |
| 结果界面 | passed（截图 2 张/语言） |
| 双语 | passed（en+zh_CN 全套截图） |

## 未完成项清单（如实声明）

- P4 真实模型采样（需凭据环境变量 + Windows/已装 stage 宿主）
- P5 探针的 Windows 实际运行（需 pwsh ≥ 7.4 + MSVC/dumpbin + 已备三 stage）
- Python 变化掩膜 oracle 在 Linux 宿主（需受管 CPython 3.12.16 + wheelhouse）
- 默认后端切换（依赖上述三项，`not-executed`）

## 复核

三份独立审查（#1 基线审计 / #2 对抗 / #3 Standards/Spec）已完成，全部写入 `.planning/pi-p4-p5-acceptance-default/REVIEW_LOG.md`：P0 = 0；4 个 P1（全部集中于 P5 探针脚本——从未执行、全部 fails-loud 不产生假通过——及一处 D6 失实措辞）**全部 fixed**；P2/P3 全部 fixed or justified（逐条 disposition 见 REVIEW_LOG）。对抗审查同时独立验证：脱敏（build-logs 全部工件 0 命中）、断言稳定性、默认翻转契约 flip-safe。

## 范围外发现（P0 级）

（无）
