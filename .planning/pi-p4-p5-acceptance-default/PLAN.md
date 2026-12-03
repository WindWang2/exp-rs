# PLAN — pi-p4-p5-acceptance-default

执行顺序与工作包映射（预算见 GOAL 表；计量进 EVIDENCE.md 预算节）。

## Phase 0（完成）
- fetch / origin SHA / 03 状态 / 11 PR 文件比对 / 密钥探测 / 默认常量定位 / 夹具与 staging 脚本通读 / 主机能力评估。
- 交付：GOAL.md、BASELINE.md、DECISIONS.md、PLAN.md、EVIDENCE.md；.gitignore 白名单 + 首次 commit。
- 子代理 #1 只读审计完成（D11）。

## Phase 1 — 工作包 A：验收驱动夹具路径跑绿
1. `tests/test_python_agent_gui_delivery.cpp` 追加：
   - 匿名命名空间新增：分阶段 Pi 前缀 helper（宿主 node → `node.exe`、真实 `protocol.mjs`/`checkpoint.mjs`、受控 `main.mjs`（rs:spectral_index NDVI 工具请求 + PARAMS 协议 + usage）、receipt 写入、recipe digest 校验）。
   - 新 TEST_CASE（`[agent][ui][pi][acceptance]`）：env 门控 `SICNU_PI_P4_ACCEPTANCE=1`（默认 SKIP）；`SICNU_PI_P4_LANGUAGE=en|zh_CN` 选语言；`SICNU_PI_P4_REAL=1` 切真实分支（无密钥/无 Windows stage → 明确 SKIP 语义）；`SICNU_PI_P4_EVIDENCE=<path>` 写脱敏 JSON 证据（oracle 逐项断言行、metrics 快照字段、工具调用 id 序列、语言、耗时）。
   - 断言全集见 DECISIONS D7。
2. `tests/CMakeLists.txt`：目标 `test_python_agent_gui_delivery` 补 `SICNU_SOURCE_DIR`、`SICNU_PI_RECIPE_DIGEST` compile definition（行级追加）。
3. 构建（-j2，后台，资源监控）+ `ctest -R python_gui -j1`（夹具路径）。
4. `scripts/pi_p4_acceptance.py`：`--language en|zh_CN --runs N [--real] --evidence-dir <dir> --build-dir <dir>`；探测（不打印值）→ 逐 run 驱动 ctest/ctest binary → 解析证据 JSON → 汇总报告 `report-<lang>-<n>.json`（含 oracle 断言行、metrics、状态、脱敏声明）；run 间隔 ≥ 10 s、真实单 run ≤ 15 min、总采样 ≤ 6。
5. gate 1 取证：`python scripts/pi_p4_acceptance.py --language en --runs 1` → exit 0。
6. commit + rebase origin/master。

## Phase 2 — 工作包 B：真实采样或 not-executed
1. `tests/test_pi_p4_real_model.py`：默认 skip；`SICNU_PI_P4_REAL=1` 时调用验收脚本 `--real` 并校验报告结构。
2. 真实开关分支行为验证（无密钥 → 干净 SKIP/失败语义）。
3. EVIDENCE.md `P4-REAL` 节：`status: not-executed`（或采样记录）；脱敏复核 `rg -n -i 'sk-|api[_-]?key|Bearer '`。
4. `model-validation.md` 更新（采样执行边界、双驱动映射）。
5. commit + rebase。

## Phase 3 — 工作包 C：探针脚本
`scripts/pi_p5_release_probe.ps1`：
- 参数 `-BuildDir -Language en|zh_CN -OutDir -SkipBuild`（GOAL 命名 `-Prefix` 映射为 staging `-PackageRoot` 前缀，见脚本参数块注释）。
- 步骤：宿主 guard（非 Windows → `executed:false` 报告 + exit 3）→ Release 构建（≤90 min，仅一次，ENABLE_TESTS=OFF）→ `stage_windows_application.ps1` → ZIP → 搬迁到带空格/中文仓库外路径 → PATH 隔离探测（`path_isolated`、`system_node_found`、`system_python_found`、`system_npm_found`）→ 冷启动（≤120 s）→ 离屏双语 NDVI 交付（复用包内 Qt 测试驱动，≤15 min）→ `QWidget::grab()` 截图 → `probe-report.json`（每步 exit code）→ 退出码 0/2。
- commit + rebase。

## Phase 4 — 工作包 C 续：首次完整运行
- 本机运行 guard 路径取证；Windows 全链路标注 not-executed。
- 失败项修复仅限包内容/脚本；复跑取证。
- EVIDENCE.md 验收矩阵四行逐行表（命令 + 退出码 + 截图路径/not-executed 声明）。
- commit + rebase。

## Phase 5 — 工作包 D：默认切换（条件）+ 台账 + 文档
- `tests/test_agent_backend_default.cpp`（新）+ tests/CMakeLists.txt 注册；按 D10/D12 执行。
- 台账 P4/P5 行更新（含 2026-12 结论行）；`windows-packaging.md` 增"探针"节。
- commit + rebase。

## Phase 6 — 交叉复核
- 子代理 #2 对抗审查（脱敏/隔离/断言脆弱性/回退可达）；子代理 #3 Standards/Spec（AGENTS.md 四准则 + 验收矩阵逐行 + Completion gate 逐条）。失败或空 → 主代理内联替代。

## Phase 7 — 复核发现修复（P0/P1=0；P2/P3 fixed or justified）

## Phase 8 — Rebase + 存在性断言 + PR（runbook 6-8 步；do not merge）
