# feat(pi): SDK 1.11.0 → 1.12.0（semver 安全更新）与验收矩阵补齐 —— 前置探测、Linux 探针补齐、验收手册

> **未使用 CI，验收全部来自本地命令。** 本 PR 的每条能力断言都对应本地命令 + 退出码，记录在
> `.planning/pi-sdk-1-12-and-acceptance-closure-202612/EVIDENCE.md`；创建 PR 后不读取、不等待任何远端检查状态。
> **Do not merge**（track 约定：PR 创建即退出，不合并）。

Track `zcode/pi-sdk-1-12-and-acceptance-closure-202612` · 基线 `origin/master@8e5b6a368` · 执行宿主 Linux x86_64 · 无云端凭据（P4 真实采样照旧 not-executed）

## 做了什么

### A · SDK 升级 1.11.0 → 1.12.0（供应链安全，无 API 变化）
- 动机：`semver` 7.8.5 → **7.8.6** 修复版本范围解析的中等 ReDoS（GHSA-rfgr-cjwv-66j6）。上游 CHANGELOG [1.12.0] 仅 Changed(2) / Fixed(2)，无 Breaking Changes。
- 供应链值：npm `dist.integrity sha512-DI7YaoRn…`；GitHub lightweight tag `v1.12.0 = 145f6b3a1f9239e82e587ad60a17290227ae1b55`；源归档 sha256 `d4da29df…`；Node 维持 24.22.3。lock 闭包**包集零增减**（122 条），版本变化仅 8 个 `pi-*` 包与 `semver`。
- AuthContext 补丁面：dist/source 目标文件与 1.11.0 **逐字节相同** → 两个 patch 文件与全部哈希零改动，`vendor/pi/patches/manifest.json` 仅移动 `upstream` 块；red/green 在 1.12.0 重做（红 exit 1 / 绿 exit 0）。
- 版本同步：`pi/product-runtime/version.mjs`、`src/agent/runtime/pi_process.cpp`（收据 :265 / 握手 :567）、`scripts/prepare_pi_runtime.py`、`cmake/PiRecipe.cmake`、`pi/package.json`（devDep）、checkpoint 准入表（pinned 1.12.0 / legacy 1.11.0，文件自契约强制，DECISIONS D11）；测试夹具与打包钉值同步；新增桥接 e2e `pi/test/r46_c_e2e_pi_1_12.test.mjs`；研究记录 `docs/research/2026-12-26-pi-1-12-upstream.md`。

### B · 验收前置探测（把"缺前置"变成机器可判定）
- `scripts/pi_p4_acceptance.py --preflight [--json]`：恒 exit 0；逐行列出矩阵各行（+ P4-REAL 独立行）的记录结论、证据锚点、本机可执行性（实时探测）与所缺前置（kind ∈ env / tool / stage / binary + 补齐命令）。`--json` 输出 `sicnu.pi-acceptance/1` 到 `build-logs/pi-acceptance/matrix.json`。
- 凭据变量 presence-only（值与变量名不落盘）；"变量已设置但无效"不计为满足；自测 `tests/test_pi_p4_preflight.py` 6/6。

### C · Linux 探针补齐"结果界面 / 双语"两行
- 新 harness `tests/test_pi_p5_visible_rows.cpp`：deliver / reopen **双进程**；审批门（审批前零任务、逐卡批准）→ 两次工具调用（`python_environment` prepare → `python_run_script`）经 Dispatcher 进入 Task Center → **真实 `RsJobPanel`** 行标题断言（`Run Python script` / `Python environment` ↔ `运行 Python 脚本` / `Python 环境`）→ 点击结果卡 `agentShowResult` 上图 → 双语错误弹窗（`Add to Display` / `Cannot add the data assets to the current view.` ↔ `添加到显示` / `无法将数据资产添加到当前视图。`）→ promote + 存工程 → 新进程重开工程、GDAL 可读、再次上图。
- 画布截图不是"抓到就算"：画布离屏 `show()` 后等待自身 `QgsMapCanvas::renderComplete`，抓图**逐格对照交付掩膜文件**（未变化格同色、变化格另一色）——空白或陈旧截图必然失败（负向实验实证）。
- `scripts/pi_p5_release_probe.sh` / `.ps1`：新增 `visible_rows` 生命周期步、**12 图精确清单**（缺或多均 fail）、行判定按子项实况驱动；`tests/test_pi_p5_probe_schema.cpp` 锁定双形态契约。

### D · 验收手册与台账
- 新 `docs/development/pi-product-agent/acceptance-runbook.md`：矩阵每一行的前置 / 命令 / 判读 / 证据落点 / 当前结论，任意宿主重跑步骤，`--preflight` 与矩阵 JSON 用法。
- `implementation-ledger.md`、`model-validation.md`、`windows-packaging.md` 更新；`pi/product-runtime/README.md` 版本散文同步。

## 验收矩阵终态（结论 ∈ {passed, partial, not-executed}）

| 行 | 终态 | 证据级别 |
| --- | --- | --- |
| SDK 与模型兼容 | **passed** | 本机实跑 1.12.0：local-service 驱动（coverage 五项 true，install_verified）+ P4 夹具（pi_version 1.12.0） |
| P4 真实云端采样 | not-executed | 无云端凭据（九变量 UNSET）；`--preflight` 逐项列出补齐方式 |
| 默认行为收口 / 宿主权威 / 审批 / 取消·故障 / 回归 | partial | 各行剩余子项与基线相同（见 EVIDENCE 矩阵表），本 track 未扩大范围 |
| NDVI | **passed** | dev 四组合 + 发布探针 delivery 步（4×3 oracle：9 有效 / 4 变化 / NoData 255）+ 画布截图逐格对照 |
| 结果界面 | **passed**（原 partial） | Linux 发布探针：上图 click（画布渲染掩膜格）+ 第二进程重开再上图 |
| 双语 | **passed**（原 partial） | Linux 发布探针：真实 Task Center 任务标题 + 错误弹窗，en / zh |
| 离线 / 搬迁 | partial | Linux 形态已实跑通过；**Windows 形态 not-executed**（无 pwsh/MSVC） |
| 依赖 / 许可 | **passed** | 打包测试 25/25 + `--verify-install` |

默认后端：**`default-flip: not-executed`**（方案第 10 节双条件均不满足；`src/app/**` 零改动）。

## 本地验证（No CI）

| 项 | 结果 |
| --- | --- |
| Node/SDK 套件（staged node 24.22.3） | 69/69，0 fail，0 skipped |
| r46 e2e / no_drift | 2/2 / 4/4 |
| 离线重建 `--offline --node-archive` | exit 0，两 stage 逐字节一致 |
| AuthContext red / green | exit 1（预期）/ exit 0 |
| Python 打包测试 | 25/25 OK |
| preflight 自测 / 实跑 | 6/6 OK；12 行矩阵 JSON，exit 0 |
| C++：schema / gate-4 battery / 四组合 / backend | 1/1、49/49（0 Skipped）、1/1、2/2 |
| preflight（复核修复后） | unittest 8/8；`matrix.json` 12 行，结论与 EVIDENCE 矩阵一致 |
| **rebase 后复验**（`origin/master@343362fdc4`，快速车道） | 重建受影响目标 273 步 0 error；gate-4 battery 50/50（0 Skipped）；backend 2/2；dev 四组合 1/1；Node 69/69（0 skipped）；r46 2/2；no_drift 4/4；打包 25/25；preflight 8/8；visible harness 四段 exit 0，八图与发布探针证据逐字节一致 |
| `scripts/local-gate.sh --fast` | 补齐环境前置并预构建上游目标后：configure / build / ctest / node / words / github PASS；仅 `translations` 因上游 21 条未翻译字符串失败（#2847、#2820/#2822 等，非本 track）；`--skip translations` → exit 0（如实记录，脚本未改） |
| **Linux 发布探针** `build-logs/pi-p5-final-57405d7e5e` | **exit 0，status passed**；四行 passed；12 图精确清单；Pi 1.12.0；探针目录 gate 字面脱敏扫描 0 命中、用户主目录路径 0 命中 |

### 如实披露的四起事故（均已修正并记入 DECISIONS）
1. **D14** 探针 run 1 作废：rebase 与探针 configure 并发，生成树读到了上游内容（0 处本 track 目标）。终止、清目录、隔离留证；新增红线"探针运行期禁 rebase"。
2. **D15** 发布构建 104 min 超出探针 90 min 预算守卫（构建本身成功、宿主争用）。**未放宽守卫**；以 `--skip-build` 续跑同一完成态构建（报告 `build.mode=reused`）。完成态发布构建仅一次。
3. **D17** 首轮探针 passed 之后**自查发现空证据**：四张画布截图字节相同的白底、标题截图无任务行。重做 harness（真实面板、渲染等待、逐格 oracle），旧证据集作废保留。
**证据来源**：发布探针证据产出于 rebase 前的树（`origin/master@8e5b6a368` + 本 track，提交 `57405d7e5e`，rebase 后为 `0b37d13652`）；完成态发布构建仅一次（硬规则），rebase 后未重做发布构建、未重跑发布探针。上游 38 个提交未触及本 track 修改的任何运行时文件；含上游改动的树以快速车道复验（上表）。
4. **D18** 我方 dev 腿直接运行了 stage 内解释器，重写了 `__pycache__` → **收据完整性守卫正确拦截**了 install。从 10:29 成功 install 的发布 ZIP 取回收据版本字节，`verify_stage` OK；未重备 stage、未重做发布构建。

## 独立复核（三只读子代理，见 REVIEW_LOG.md）

- #1 基线审计：3 DRIFT（矩阵 ndvi 结论、`pi/README.md` 陈旧散文、BASELINE 行号）/ 0 GAP → 已处置。
- #3 规范与范围：0 VIOLATION / 2 RISK（D11 已披露例外、D13 编号说明）→ 已处置。
- #2 对抗审查（供应链 / 脱敏 / preflight 误报面 / 探针空过面 / 截图泄漏）：P0 = 0 / P1 = 2 / P2 = 5 / P3 = 6 → P1 全修（BASELINE 凭据变量名脱敏；矩阵结论同步），P2 四修一说明（截图改名 `job-titles` 以消除与 GOAL 字面脱敏模式的冲突；四组合截图模型下拉框整框遮蔽；日志/报告/矩阵路径以 `<repo>`/`<home>` 去标识化；`--preflight` 在凭据齐全主机上不再抛异常），P3 一修（Linux 形态四组合 `SICNU_TEST_REQUIRE_PI=1` 与 Windows 形态对齐）五说明。
- 合计 **P0 = 0、P1 = 0 未关闭**；P2/P3 全部 fixed 或 justified（`REVIEW_LOG.md`）。

## 已知后续项（本 track 不修，Write scope 之外或需维护者裁量）

- `ActiveViewHost::displayAsset(id, zoomToLayer=true)` 在画布 extent 为空时不会自行调度渲染（`setLayers` 内的 `refresh()` 因 map settings 无效早退，`setExtent` 不再触发）。产品主画布正常持有有效 extent，未见用户可见影响；建议在 `displayAsset` 末尾统一 `canvas->refresh()`。
- 共享 Python 运行时收据含 3 个解释器启动生成的 `encodings/__pycache__/*.pyc`，stage 对任何非 `-B` 的解释器运行都脆弱；建议 `prepare_python_runtime.py` 的 inventory 排除 `__pycache__`。
- `pi/README.md:27/101/166-180` 仍述 "r44 pins the current 1.11.0 CLI"（不在本 track Write scope）。
- 探针发布构建预算 90 min 在共享宿主争用下可能被超出（本次 104 min）；是否按宿主负载放宽由维护者裁量。

## 脱敏

报告、日志、截图均不含密钥、endpoint、模型文本或用户主目录路径。GOAL 字面扫描 `rg -n -i 'sk-|api[_-]?key|Bearer '`（EVIDENCE + `build-logs/pi-acceptance/` + `build-logs/pi-p5-*/`）= **1 行，即 EVIDENCE 中引用的检查命令自身**（gate 明文例外）；凭据意图模式扫描 0 命中；凭据角色变量名与凭据值不落任何工件（BASELINE 以角色描述）。
