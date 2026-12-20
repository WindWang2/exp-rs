# EVIDENCE — pi-acceptance-host-agnostic-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录）。SDK 版本：**1.10.0**。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-20 | ~30 | 7（planning 5 + .gitignore + worktree） | 侦察含 origin/master 状态全量核实；无超包线 |

## Phase 0 — 基线审计 + 前置自检（2026-12-20）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | 完成 |
| origin/master | `git rev-parse origin/master` | 0 | `07758c42c74ca69b086eec7239b284142fd71fe4`（与 GOAL 基线一致） |
| 增量提交 | `git log --oneline 07758c42c..origin/master` | 0 | 空输出（基线无漂移） |
| 本地 master 滞后 | `git rev-list --count master..origin/master` | 0 | 441（D1：全部工作以 worktree=origin/master 为准） |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | `[]`（零重叠，D2） |
| #2582 | `git merge-base --is-ancestor c75c769409 origin/master` | 0 | 已合入；夹具版本解耦在位（SICNU_PI_SDK_VERSION 注入 + pi-* lock 唯一匹配） |
| 产品钉值 | `grep -n 'QLatin1String( "1\.10\.0" )' src/agent/runtime/pi_process.cpp` | 0 | `:265`、`:561` |
| 第四波 04 | `git branch -r \| grep p4-p5-windows-host`；`gh pr list --state all --head zcode/pi-p4-p5-windows-host-execution` | 1 / 0 | 无分支、无 PR（GOAL 表述成立） |
| #730 语义 | BASELINE §5（`:151` PARENT_SCOPE 普通变量；`:174` ENVIRONMENT_MODIFICATION；`:291` CTestCustom ctest 进程 env；ctest 读 configure 期 `${Python_EXECUTABLE}`） | — | 语义表落盘 |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → `.ps1` 探针本机 not-executed（D10） |
| stage 目录 | `ls build-managed ~/projects/rs-studio/pi18-stages build-logs/pi17-stages` | 非 0 | 均不存在 → Phase 1 全新备齐 |
| 系统 Node/Python | `node --version`；`python3 --version` | 0 | v24.21.0；3.14.10（另 `~/.local/bin/python3.12` 在位） |
| 工具链 | `cmake --version`；`ninja --version`；`g++ --version` | 0 | 4.5.1 / 1.13.2 / 16.2.1 |
| 凭据探测 | 逐变量存在性（不打印值；角色代称见 D8，逐字名在 `scripts/pi_p4_acceptance.py:82-92`） | — | key/endpoint/model/prefix/python_root 五项全部 UNSET |
| 默认常量 | `grep -n 'conversationBackend' src/agent/agent_copilot_dock_widget.cpp` | 0 | `:243` combo addItem；`:245` QSettings fallback `"native"`（D3） |
| dispatch 工作流 | `git show origin/master:.github/workflows/platform-tests-optin.yml` | 0 | workflow_dispatch；inputs test_regex/targets；jobs macos-test-tier；permissions contents:read |
| 预设清单 | CMakePresets.json 解析 | 0 | 无 `build-dev` → D4 取 `linux-dev` |
| 探针 schema 现状 | `grep -n 'sicnu.pi-p5' scripts/pi_p5_release_probe.ps1` | 0 | `sicnu.pi-p5-release-probe/1` → D5 统一为 `sicnu.pi-p5-report/1` |
| worktree | `git worktree add ../exp-rs-pi-acceptance-host-agnostic-202612 -b zcode/pi-acceptance-host-agnostic-202612 origin/master` | 0 | 建立于 `07758c42c7` |
| 白名单自检 | `git check-ignore -v .planning/pi-acceptance-host-agnostic-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |

## P4-REAL（真实云端模型采样）

status: **not-executed**（Phase 0 探测，Phase 2 后复核）

- 依据：五个前置变量全部 UNSET（上表）——驱动 `--real` 实测 exit 3、报告 `status: not-executed`、`config_probe` 五布尔全 false（Phase 2 落实后回填命令与退出码）。
- 所需变量名（角色代称，D8）：key / endpoint / model（凭据三件）+ prefix（已安装 Pi product 前缀）+ python_root（已预准备受管 Python env root）。逐字名在 `scripts/pi_p4_acceptance.py:82-92`；后两者由本 track WP-A 备齐（build-managed stage），前三者需用户提供真实凭据后才可执行。
- 采样记录：0 次真实调用（不伪造）。重试预算（单次 ≤15 min、总 ≤6 次、间隔 ≥10 s）未消耗。

## 验收矩阵逐行（随各 Phase 回填）

| 行 | 状态 | 证据锚点 |
| --- | --- | --- |
| SDK 与模型兼容 | pending | Phase 2 |
| 默认行为收口 | pending | Phase 5（前序阶段覆盖 AuthContext 负例；本 track 不重复） |
| 宿主权威 | pending | Phase 1（四组合 GUI 路径） |
| 审批 | pending | Phase 1（审批门 oracle） |
| 取消/故障 | pending | 前序阶段范围（本 track 不重复） |
| NDVI | pending | Phase 1（9/4 掩膜 oracle） |
| 结果界面 | pending | Phase 1/3 |
| 双语 | pending | Phase 1/3 |
| 离线·搬迁 | pending | Phase 3 |
| 依赖/许可 | pending | 前序阶段范围（receipt 链） |
| 回归 | pending | Phase 1/5 |

## OUT_OF_SCOPE

（随各 Phase 回填）

## 存在性断言

（Phase 8 回填）
