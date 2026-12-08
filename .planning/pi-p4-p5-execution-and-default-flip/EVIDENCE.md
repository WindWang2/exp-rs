# EVIDENCE — pi-p4-p5-execution-and-default-flip

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录，`.git/info/exclude` 已含 `build-logs/`）。SDK 版本标注：**1.7.0**（D1）。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-09 | ~20 | 8（planning 7 + .gitignore） | 无超包线 |

## Phase 0 — 基线审计 + 前置自检（2026-12-09）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成无异常 |
| origin/master | `git rev-parse origin/master` | 0 | `2ce21996d416994d94479ea8ad93ab0e94719a1a`（与 GOAL 基线一致） |
| 增量提交 | `git log --oneline 2ce21996..origin/master` | 0 | 空输出 |
| 03 合入检查 | `rg -n '1\.8\.0' src/agent/runtime/pi_process.cpp` | 1 | 0 命中 → 03 未合入；master pin 1.7.0（`pi_process.cpp:265/266/557`）→ 按 D1 以 1.7.0 执行 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2；Linux 主机无需 GOAL 的 `$env:APPDATA` Windows 指引） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | #2262–#2267 共 6 个（GOAL 基线 3 个已过时）；文件级比对见 BASELINE §3 |
| 默认常量 | `rg -n -i 'Native' src/agent/agent_copilot_dock_widget.cpp` | 0 | 权威默认 = `:245` QSettings fallback `"native"`；`src/app/preferences*` 不存在 |
| pwsh | `pwsh --version` | 127 | command not found → P5 探针本机 not-executed（D3/D6） |
| vswhere / dumpbin | `ls /mnt/c/.../vswhere.exe`；`command -v dumpbin` | 非 0 / 缺 | 均不存在（Linux 主机） |
| 系统 Node | `node --version` | 0 | v24.21.0（`~/.local/bin/node`，≥ 1.7 engines 22.19.0） |
| 系统 Python | `python3 --version`；`command -v python3.11 python3.12 python3.13` | 0 / 缺 | 3.14.10；无 3.11–3.13 → 受管 CPython 3.12 不可准备（D7） |
| 凭据探测 | `printenv` 逐变量存在性（不打印值） | — | `SICNU_PI_P4_API_KEY`/`_BASE_URL`/`_MODEL`/`SICNU_TEST_PI_PRODUCT_PREFIX`/`SICNU_TEST_PYTHON_ENV_ROOT`/`STEPFUN_API_KEY` 全 UNSET（BASELINE §5） |
| worktree | `git worktree add ../exp-rs-pi-p4-p5-execution-and-default-flip -b zcode/pi-p4-p5-execution-and-default-flip origin/master` | 0 | 建立于 `2ce21996d4` |
| 白名单自检 | `git check-ignore -v .planning/pi-p4-p5-execution-and-default-flip/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |
| 工具链 | `cmake --version`；`ninja --version`；`g++ --version`；`ccache -s` | 0 | cmake/ninja/g++ 16.2.1/ccache 热（36.5% 命中率，53.3 万次调用） |
| stage 遗留 | `ls ~/projects/rs-studio/pi18-stages/` | 0 | 仅 1.8.0 形态（green/offline/product/product-full），属 03 未合入分支 → 本 track 不消费（D1） |
| gate 9 预验 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/.../GOAL.md \| grep -vc "grep -E"` | 0 | 0 命中 |

### 版本漂移静态发现（Phase 3 实跑复现预案，BASELINE §8 / DECISIONS D8）

| 证据 | 命令要点 | 结果 |
| --- | --- | --- |
| 产品钉值 | `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` | `:265`（verify）、`:266`（node）、`:557`（handshake） |
| 夹具旧值 | `rg -n '1\.5\.2' tests/test_python_agent_gui_delivery.cpp` | `:693/:734/:908/:1218/:1498` |
| 旧 lock 引用 | `rg -n 'runtime\.lock\.json' tests/test_python_agent_gui_delivery.cpp` | `:657`（kRecipeKeys 引 `vendor/pi/runtime.lock.json`） |
| lock 现名 | `ls vendor/pi/` | `pi-1.7.0-runtime.lock.json`（`runtime.lock.json` 不存在） |
| 对照组（已同步） | `rg -n '1\.7\.0\|pi-1\.7\.0-runtime' tests/test_r31_t02_gui.cpp` | `:223/:253/:294/:465` |
| 读文件失败点 | `piAcceptanceReadFile`（`:595-600`） | `REQUIRE(file.open)` → staging 即失败（fails-loud） |

### git status --porcelain（首次 commit 前）

（commit 后回填）

## Phase 1 — 工作包 A：三 stage（2026-12-09）

（Phase 1 执行后回填）

## Phase 2 — 工作包 B：P5 探针（2026-12-09）

（Phase 2 执行后回填）

## Phase 3 — 工作包 C：P4 夹具 / 真实采样（2026-12-09）

（Phase 3 执行后回填）

## P4-REAL（真实模型采样）

（Phase 3/4 落定终态：`status: accepted | failed | not-executed`）

## Phase 4 — 脱敏复核（2026-12-09）

（Phase 4 执行后回填）

## Phase 5 — 工作包 D：默认切换判定与台账（2026-12-09）

（Phase 5 执行后回填）

## 验收矩阵逐行（GOAL Mission 三行 + 环境行）

（Phase 3/5 落定后回填）

## OUT_OF_SCOPE

（发现即记）

## 存在性断言（runbook 第 6 步）

（Phase 8 执行后回填）
