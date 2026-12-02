# EVIDENCE — pi-p4-p5-acceptance-default

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录，经 `.git/info/exclude` 排除）。SDK 版本标注：**1.5.2**（D1）。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-03 | ~45 | 7（planning 5 + .gitignore + worktree） | 无超包线 |
| 1 | 2026-12-03 | ~60 | 8（测试/CMake/脚本/文档/planning） | 构建等待占主导；无超包线 |
| 2 | 2026-12-03 | ~10 | 3 | 无超包线 |
| 3-4 | 2026-12-03 | ~8 | 2 | 探针 guard 取证 + 文档；无超包线 |
| 5 | 2026-12-03 | ~6 | 2 | 台账 + 默认判定；无超包线 |
| 6 | 2026-12-03 | ~6 | 1（REVIEW_LOG） | 两个只读子代理（#2/#3） |
| 7 | 2026-12-03 | ~20 | 8 | 复核修复（见 Phase 7 节）；无超包线 |

## Phase 0 — 基线审计（2026-12-03）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| origin/master | `git rev-parse origin/master` | 0 | `c728cf9a8026d3f03070a6b755652cbc1a4e591e`（与基线一致） |
| 增量提交 | `git log --oneline c728cf9a..origin/master` | 0 | 空输出 |
| 03 合入检查 | `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` | 1 | 0 命中；`pi_process.cpp:250-251` 仍 pin 1.5.2 → 按 D1 以 1.5.2 执行 |
| 03 远端分支 | `git rev-parse --verify origin/zcode/pi-sdk-1-7-integration` | 非 0 | 不存在（仅本地分支 10ee82ff46） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | #2241–#2252 共 11 个，全部 fix/merge；文件清单见 BASELINE §3 |
| 默认常量 | `rg -n -i 'native' src/agent/agent_copilot_dock_widget.cpp` | 0 | 权威默认 = L204 QSettings fallback `"native"`；无 `src/app/preferences*` |
| 密钥探测 | `printenv` 逐变量存在性 | — | 8 个变量全 UNSET（BASELINE §8 表） |
| pwsh | `which pwsh powershell` | 非 0 | 均不存在 → P5 探针本机 not-executed（D6） |
| 系统 Node | `node --version` | 0 | v24.21.0 |
| 系统 Python | `python3 --version`；`import numpy, osgeo`；`import rasterio` | 0/0/1 | 3.14.10；gdal+numpy OK；rasterio 缺失 |
| CPython 3.12 | `command -v python3.11/3.12/3.13` | 非 0 | 均不存在 → 受管 Python 环境不可准备（D7） |
| worktree | `git worktree add ../exp-rs-pi-p4-p5-acceptance-default -b zcode/pi-p4-p5-acceptance-default c728cf9a` | 0 | 建立成功 |
| 白名单自检 | `git check-ignore -v .planning/pi-p4-p5-acceptance-default/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |

配置取证（D3）：

| 尝试 | 命令要点 | 退出码 | 结论 |
| --- | --- | --- | --- |
| configure-1 | `cmake --preset dev-default` | 1 | OpenCV 缺失（系统无 opencv cmake 包） |
| configure-2 | 加 `-DOpenCV_DIR/-DCMAKE_BUILD_RPATH` 指向主 checkout `.scratch/ui-build-deps/opencv`；复制 `_deps` subbuild | 1 | 复制缓存含旧绝对路径，pybind11 subbuild 失败 |
| configure-3 | 改用 `-DFETCHCONTENT_SOURCE_DIR_PYBIND11/_CATCH2` 指向主 checkout `build-dev/_deps/*-src`，删除 stale subbuild/build | 0 | 成功（Generating done 41.1s） |

构建资源：`build-logs/resource-monitor.log`（60 s 间隔：load、RSS、ninja 进程数）；本机 load/RSS 可测 → 降级触发器可执行，未记录 not-executed。构建并行固定 `-j2`。

### git status --porcelain（首次 commit 前）

```text
（此处粘贴首次 commit 后 Phase 0 小节的 porcelain 输出——见下方 Phase 0 commit 条目）
```

## Phase 1 — 工作包 A：验收驱动（2026-12-03）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 首次目标构建 | `cmake --build build-dev --target test_python_agent_gui_delivery test_r31_t02_gui test_conversation_metrics -j2` | **2** | 早期失败如实保留：构建中途的 CMake 定义与源码编辑交错（`SICNU_PI_RECIPE_DIGEST` 未进入旧 flags；`grab()` const 限定；`trace` 别名缺失）→ 修复三处 + 重新 configure（configure-4，exit 0，新定义进入 flags.make）→ build-targets-2 复跑 |
| 第二次构建 | 同上（修复后） | **2** | Catch2 拒绝断言内顶层 `&&`（chained comparison static_assert）→ 拆分 Driver 驱动断言 → build-targets-3 |
| 最终构建 | `cmake --build build-dev --target test_python_agent_gui_delivery test_r31_t02_gui test_conversation_metrics test_agent_backend_default -j2` | **0** | 4 个目标全部链接成功（`Built target test_agent_backend_default`） |
| Python 脚本语法 | `python3 -m py_compile scripts/pi_p4_acceptance.py tests/test_pi_p4_real_model.py` | 0 | 两文件语法通过 |
| **gate 1（en）** | `QT_QPA_PLATFORM=offscreen python3 scripts/pi_p4_acceptance.py --language en --runs 1` | **0** | `run 1: passed`；报告 `build-logs/pi-p4-real/report-en.json`；oracle 10 行全 true（12 像元 NDVI=0.5、grid、EPSG:32648、GeoTIFF、assetId、血缘、审批门、上图动作、恢复无重放、双语）；metrics：backend=pi、status=ok、**cost_status=unpriced、cost=null**、first_model_delta_us=145147、elapsed_us=145293、tokens.totalTokens=36、usage_coverage=reported；tool_call_ids=[pi-call-ndvi-1]（SDK 1.5.2） |
| **gate 1（zh_CN）** | `python3 scripts/pi_p4_acceptance.py --language zh_CN --runs 1` | **0** | `run 1: passed`；报告 `build-logs/pi-p4-real/report-zh_CN.json`（同 oracle 全 true；expectedLang 语言绑定校验通过） |
| 默认后端 oracle | `ctest -R 'agent_backend::' -j1`（QT_QPA_PLATFORM=offscreen） | 0 | 2/2 passed：无设置 → 默认 `native` + Native 运行时；显式 pi/native 双向可达（gate 6 的 default-native 分支证据） |
| 验收 case 默认跳过 | `ctest -R 'python_gui::Pi acceptance' -j1` | 0 | Skipped（无 `SICNU_PI_P4_ACCEPTANCE` 门控时不计入失败）✓ |
| 参照回归 | `ctest -R 'r31_t02_gui::' -j1` | 0 | 2/2 passed（master 既有 Linux Pi 夹具路径在本环境复现，验证分阶段前缀技术） |
| 指标回归 | `ctest -R 'Conversation metrics' -j1` | 0 | 4/4 passed（schema `sicnu.agent-metrics/1` 脱敏与边界） |
| 截图取证 | 驱动二进制 × {en, zh_CN} + `SICNU_PI_P4_SCREENSHOT_DIR` | 0/0 | 8 张 PNG：`build-logs/pi-p5-screenshots/{approval,approval-full,result,restored}-{en,zh_CN}.png`（`QWidget::grab()` 离屏生成） |

### 验收矩阵行（本机可执行部分，GOAL Mission 四行）

| 行 | 命令 | 退出码 | 截图路径 | 状态 |
| --- | --- | --- | --- | --- |
| SDK 与模型兼容 | gate 1 en/zh 两次驱动（staged Pi prefix + 真实 `sicnu.pi/1` + protocol.mjs/checkpoint.mjs + usage/metrics） | 0/0 | build-logs/pi-p5-screenshots/approval-full-{en,zh_CN}.png | passed（fixture 端点；真实 StepFun 见 P4-REAL） |
| 结果界面 | 同上（结果卡 assetId + `agentShowResult` + GDAL 12 像元 oracle） | 0/0 | build-logs/pi-p5-screenshots/result-{en,zh_CN}.png | passed |
| 双语 | 同上（en + zh_CN，appliedLanguage + expectedLang 绑定 + 译文标签断言） | 0/0 | build-logs/pi-p5-screenshots/{approval,result,restored}-{en,zh_CN}.png | passed |
| 离线·搬迁 | `pwsh scripts/pi_p5_release_probe.ps1 …`（Windows 全链路） | — | — | **not-executed**（本机无 pwsh/MSVC，见 Phase 4 guard 取证） |

### git status --porcelain（Phase 1 commit 前）

```text
 M .planning/pi-p4-p5-acceptance-default/EVIDENCE.md
 M docs/development/pi-product-agent/windows-packaging.md
 M tests/CMakeLists.txt
 M tests/test_python_agent_gui_delivery.cpp
?? scripts/pi_p4_acceptance.py
?? scripts/pi_p5_release_probe.ps1
?? tests/test_agent_backend_default.cpp
?? tests/test_pi_p4_real_model.py
```

### git status --porcelain（Phase 2 commit 6406d84a4d 前）

```text
 M .planning/pi-p4-p5-acceptance-default/EVIDENCE.md
 M docs/development/pi-product-agent/model-validation.md
```

### git status --porcelain（Phase 4+5 commit ef730aa35d 前）

```text
 M .planning/pi-p4-p5-acceptance-default/EVIDENCE.md
 M docs/development/pi-product-agent/implementation-ledger.md
```

（Phase 3 的探针脚本随 Phase 1 的 commit febbcfc19e 提交，其 porcelain 已含于上方 Phase 1 块。）

### oracle 覆盖边界（如实标注）

本机夹具驱动的 oracle 是 `rs:spectral_index` 单输入 NDVI 场景（12 像元 NDVI=0.5、EPSG:32648、grid、GeoTIFF、assetId、1 输入血缘）。python 变化掩膜子场景（9 有效/4 变化、NoData 255、Byte、2 输入血缘、脚本/环境身份）需要受管 CPython 3.12.16 + wheelhouse（`python_environment.cpp:473` 强制 3.12），Linux 宿主不可离线准备（D7）→ 该子场景按 D7 映射到 Windows 宿主的既有四组合测试路径，本机 **not-executed**；真实分支（Windows stage）的代码断言覆盖该子场景但未执行。

构建资源：`build-logs/resource-monitor.log` 持续记录（60 s 间隔）；16 核主机 load 峰值 ~5.8 < 1.5×16=24，RSS 峰值 ~5.4 GiB → 全程保持 `-j2`，无降级触发。

### 截图目录来源注记

`build-logs/pi-p5-screenshots/` 内 8 张 PNG 是 **P4 夹具驱动**的截图（Linux，经 `SICNU_PI_P4_SCREENSHOT_DIR` 钩子 + `QWidget::grab()` 生成），非 P5 探针产物（探针未执行）。保留该目录名的原因：gate 3 脱敏扫描 glob 为 `build-logs/pi-p5-*/`，该命名使截图与其控制台日志处于扫描覆盖内。

## P4-REAL（真实模型采样）

status: **not-executed**

- 依据：凭据/端点/模型三个环境变量（名称见 DECISIONS D5，含敏感字样故此处不写名）全部 UNSET（2026-12-03 探测，BASELINE §8）；`llm_config_manager` 无产品级密钥环境变量（D5）。
- 终态取证（2026-12-03，Phase 2）：
  - 驱动 `--real`（无凭据）→ 退出码 **3** + `build-logs/pi-p4-real/report-en-real.json` 写出 `status: not-executed` 与原因（五项前置缺失）。
  - 测试二进制 `SICNU_PI_P4_REAL=1`（无凭据/无 stage）→ Catch2 SKIP，缺项清单逐名列出（"test cases: 1 | 1 skipped"）。
  - Python 门控 `python3 tests/test_pi_p4_real_model.py`（无 gate）→ skipped=1、exit 0（默认跳过语义 ✓）；注册于 ctest `test_pi_p4_real_model`（TIMEOUT 3600，RUN_SERIAL）。
- 真实开关分支已实现；Windows 宿主全链路（SDK/product/python 三 stage + 真实端点）待密钥与 Windows 宿主，均 not-executed。
- 采样记录：无（0 次真实调用；不伪造）。
- 脱敏断言（gate 3）：`rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/…/EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-screenshots/` → **exit 1，0 行命中**。

## 验收矩阵逐行（GOAL Mission 四行）

| 行 | 命令 | 退出码 | 截图 | 状态 |
| --- | --- | --- | --- | --- |
| SDK 与模型兼容 | gate 1 en/zh 两次驱动（staged Pi prefix + 真实 `sicnu.pi/1` + protocol.mjs/checkpoint.mjs + usage/metrics） | 0/0 | build-logs/pi-p5-screenshots/approval-full-{en,zh_CN}.png | passed（fixture 端点；真实 StepFun 见 P4-REAL → not-executed） |
| 离线·搬迁 | `pwsh scripts/pi_p5_release_probe.ps1 …`（Windows 全链路） | — | — | **not-executed**（本机无 pwsh/MSVC；guard 取证见 Phase 4） |
| 结果界面 | 同 gate 1（结果卡 assetId + `agentShowResult` + GDAL 12 像元 oracle） | 0/0 | build-logs/pi-p5-screenshots/result-{en,zh_CN}.png | passed |
| 双语 | 同 gate 1（en + zh_CN，appliedLanguage + expectedLang 绑定 + 译文标签断言） | 0/0 | build-logs/pi-p5-screenshots/{approval,result,restored}-{en,zh_CN}.png | passed |

→ 四行未全部通过（离线·搬迁 not-executed）→ 按 D10：默认常量不翻转，`default-flip: not-executed`（Phase 5 落定）。

## Phase 4 — 工作包 C 续：探针运行取证（2026-12-03）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| pwsh 可用性 | `which pwsh powershell` | 非 0 | 均 not found（BASELINE §10）→ **探针在本机 not-executed**（D6） |
| gate 4 | `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-<sha>` | — | **not-executed**（无 PowerShell 解释器；Windows 全链路 Requires pwsh ≥ 7.4 + MSVC/dumpbin）。探针脚本已交付：`scripts/pi_p5_release_probe.ps1`（构建复用/单次全量 → staging → 空格+中文搬迁 → 最小 PATH 隔离探测 → 冷启动 → 双语驱动 → 截图 → probe-report.json；非 Windows 宿主 guard 写 executed:false 报告 + exit 3） |
| Windows ZIP / 截图 | — | — | not-executed（不伪造；两次候选包被停止的先例是不让候选包冒充发布结果） |

验收矩阵「离线·搬迁」行：not-executed（命令与退出码缺位如实标注；上表即证据）。

## Phase 5 — 工作包 D：默认切换与台账（2026-12-03）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 默认切换判定 | 验收矩阵四行（EVIDENCE 矩阵表） | — | 三行 passed、一行 not-executed → **未全部通过** → 默认常量不翻转（agent_copilot_dock_widget.cpp:204 保持 `"native"`，本 track 未改动该行） |
| `default-flip` | — | — | **not-executed**（写入依据：方案第 10 节 + D10 规则） |
| `test_agent_backend_default` | `ctest -R 'agent_backend::' -j1`（日志 `build-logs/pi-p4-real/ctest-agent-backend-default.log`） | 0 | 2/2 passed：断言当前文档化默认 = native、显式 pi/native 双向可达（回退可达性 ✓；若未来四行全过，同一 commit 翻转字面量与 D12 常量即可） |
| 台账更新 | `docs/development/pi-product-agent/implementation-ledger.md` P4/P5 行 | — | 2026-12-03 结论行已写入（见该文件「2026-12-03 对照（`c728cf9a`）」节） |
| windows-packaging.md | 「Release probe」节 | — | 已增补并在 Phase 7 按复核修正 |
| model-validation.md | 「Acceptance driver」节 | — | 已增补（Phase 2 commit 6406d84a4d） |

## Phase 6 — 交叉复核（2026-12-03）

三个只读子代理全部完成（无空返回、无失败）：

- **#1 基线审计**（Phase 0）：完整报告并入 BASELINE；0 P0/P1。
- **#2 对抗审查**：**0 P0、4 P1、4 P2、8 P3**；同时明确验证了脱敏（build-logs 全部工件字节级扫描 0 命中）、断言稳定性（谓词+processEvents 循环、无固定端口、RUN_SERIAL）与默认翻转契约（flip-safe）。P1 全部集中在 P5 探针脚本（从未执行，全部 fails-loud 不产生假通过）+ D6 措辞。发现表与逐条 disposition 见 REVIEW_LOG.md。
- **#3 Standards/Spec**：AGENTS.md 四准则 0 违反；Completion gate 1-9 逐条判定（gate 8 属进行中预期）；验收矩阵逐行核验；写范围审计 clean（15 个文件全部在声明范围内）；0 P0/P1、1 P2（与 #2 的 D6 发现同一问题）、7 P3。

## Phase 7 — 复核发现修复（2026-12-03）

| 类别 | 修复 | 验证 |
| --- | --- | --- |
| P1 探针 exe 定位 | `bin\sicnu_geo_rs.exe` 按 staging 契约直查（staging 脚本要求恰好该名） | 静态（脚本无 pwsh 不可运行） |
| P1 探针隔离探测 | `where.exe` 改经 `Start-Process cmd -Environment <最小PATH> -Wait -RedirectStandardOutput` 测量子进程真实 PATH | 静态 |
| P1 探针交付二进制 | 新增 `-TestBuildDir`（默认 `build-dev`）；显式检查 harness 二进制存在并给出 `ENABLE_TESTS=OFF` 原因 | 静态 |
| P1 "packaged runtimes" 失实 | 交付步骤切换为四组合既有测试（en/zh × Native/Pi + 回环模型夹具），`SICNU_TEST_PI_PRODUCT_PREFIX=<搬迁安装>` + `SICNU_PYTHON_EXECUTABLE=<包内 python>` → Pi 分节真实驱动打包 Node/Pi 运行时；harness 二进制如实标注为 dev 侧工具；行文案与 windows-packaging.md 同步改写 | 静态 |
| P1 D6 无证据声明 | DECISIONS D6 撤回"附 guard 运行证据"，改为"guard 设计完成、本机未执行（无 pwsh）" | 文档 |
| P2 驱动脱敏缺口 | `REDACTIONS` 运行时构建：静态模式组 + 启动时读取的端点/模型环境值字面匹配（模式清单见 `scripts/pi_p4_acceptance.py` 的 `build_redactions()`，此处按脱敏约定不转录） | `py_compile` + 夹具复跑 exit 0 |
| P2 探针控制台日志 | 原始输出写进程 TEMP（扫描树外）；脱敏副本进 OutDir；临时文件删除 | 静态 |
| P2 真实采样上限 | 全局真实调用预算 ≤ 6 次（跨 runs×attempts 计数耗尽即停）；`REAL_TIMEOUT_S=900` 恰为 15 分钟 | 静态 |
| P2 文档失实 | windows-packaging.md 探针节按新行为改写（四组合 + TestBuildDir + pwsh≥7.4） | 文档 |
| P2 BASELINE 端点/模型字面量 | 转录移除（指向源码位置）；凭据变量名改"D5 命名规则"代称（BASELINE 与 DECISIONS 一致） | 文档 |
| P2 "绝不落盘"措辞 | C++ 注释、DECISIONS D5、model-validation.md 措辞修正为"进程本地重定向存储、结束前覆写空白 profile"；测试两分支结束前 `setActiveProfile(acceptance-cleanup)` 清空 | 重建+复跑 |
| P3 批次 | 真实分支按钮改用 `agentApproveOperation` 定位（保留 primary 兜底）；恢复后续断言 `RESTORED_FOLLOWUP:prior=` 到达；四组合测试加截图钩子（env 门控，仅新增）；backend_default 前缀注释如实化；BASELINE 交叉引用 D11→D9、D7→D5；子环境清理 `NODE_OPTIONS/NODE_PATH/PYTHONPATH/PYTHONHOME`；探针死代码移除 + 入口 pwsh≥7.4 守卫；`managed-env` 目录显式创建 | 重建+复跑+文档 |

修复后回归取证（2026-12-03）：

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 修复后构建 | `cmake --build build-dev --target test_python_agent_gui_delivery test_agent_backend_default -j2` | 0 | 0 error（中间一次失败如实保留于 build-targets-4.log：前向声明缺失，修复后 build-targets-5.log exit 0） |
| gate 1 复跑（en） | `python3 scripts/pi_p4_acceptance.py --language en --runs 1` | 0 | passed（含新增 `RESTORED_FOLLOWUP` 断言与凭据清理守卫） |
| gate 1 复跑（zh_CN） | 同上 `--language zh_CN` | 0 | passed |
| backend_default 复跑 | `ctest -R 'agent_backend::' -j1`（日志刷新至 `build-logs/pi-p4-real/ctest-agent-backend-default.log`） | 0 | 2/2 passed |
| gate 3 复扫 | `rg -n -i 'sk-|api[_-]?key|Bearer ' …EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-screenshots/` | — | 唯一命中 = EVIDENCE.md 中 gate 3 检查命令自身行（规则明文豁免）；其余 0 命中 |
| gate 8 计数 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md`（等效命令） | 0 | 0 |
| gate 9 复验 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"`（等效） | 0 | 0 |

### git status --porcelain（Phase 7 commit 8c54c8bc81 前）

```text
 M .planning/pi-p4-p5-acceptance-default/BASELINE.md
 M .planning/pi-p4-p5-acceptance-default/DECISIONS.md
 M .planning/pi-p4-p5-acceptance-default/EVIDENCE.md
 M docs/development/pi-product-agent/windows-packaging.md
 M scripts/pi_p4_acceptance.py
 M scripts/pi_p5_release_probe.ps1
 M tests/test_agent_backend_default.cpp
 M tests/test_python_agent_gui_delivery.cpp
?? .planning/pi-p4-p5-acceptance-default/PR_BODY.md
?? .planning/pi-p4-p5-acceptance-default/REVIEW_LOG.md
```

## OUT_OF_SCOPE

（空——发现即记）

## 存在性断言（runbook 第 6 步，2026-12-03 执行）

命令（照 `docs/agents/goal-template.md`「存在性断言」节，`<本 GOAL.md>` = `.planning/pi-p4-p5-acceptance-default/GOAL.md`，worktree 根执行）：

1. 技能引用存在性：`for f in …GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"; done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done` → **输出为空**（无 MISSING 行），管道末段 exit 0。
2. 文档/规划路径存在性：`grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' …GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done` → **输出为空**，exit 0。

两条断言均通过（输出为空）。
