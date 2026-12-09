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
| gate 9 预验 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/.../GOAL.md \| grep -vc "grep -E"` | 1（计数 0 时 grep -vc 以退出码 1 结束——首版误记 0，子代理 #1 P3-1 修正；「0 命中」结论不变） | 0 命中 |

### 版本漂移静态发现（Phase 3 实跑复现预案，BASELINE §8 / DECISIONS D8）

| 证据 | 命令要点 | 结果 |
| --- | --- | --- |
| 产品钉值 | `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` | `:265`（verify）、`:266`（node）、`:557`（handshake） |
| 夹具旧值 | `rg -n '1\.5\.2' tests/test_python_agent_gui_delivery.cpp` | `:693/:734/:908/:1218/:1498` |
| 旧 lock 引用 | `rg -n 'runtime\.lock\.json' tests/test_python_agent_gui_delivery.cpp` | `:657` = `vendor/node/runtime.lock.json`（有效，非缺陷）；**`:663`** = kRecipeKeys 引 `vendor/pi/runtime.lock.json`（过期，缺陷）——首版证据行号错置于 `:657`，子代理 #1（P2-1）复核后修正 |
| lock 现名 | `ls vendor/pi/` | `pi-1.7.0-runtime.lock.json`（`runtime.lock.json` 不存在） |
| 对照组（已同步） | `rg -n '1\.7\.0\|pi-1\.7\.0-runtime' tests/test_r31_t02_gui.cpp` | `:223/:253/:294/:465` |
| 读文件失败点 | `piAcceptanceReadFile`（`:595-600`） | `REQUIRE(file.open)` → staging 即失败（fails-loud） |

### git status --porcelain（首次 commit 前）

```text
 M .gitignore
?? .planning/pi-p4-p5-execution-and-default-flip/
```

## Phase 1 — 工作包 A：三 stage（2026-12-09，Linux 形态）

| stage | 准备命令 | 退出码 | receipt / 结果 |
| --- | --- | --- | --- |
| Node 归档输入 | 复用本机既有归档（1.8 track 缓存）+ `sha256sum` 比对 master 锁 | 0 | `node-v24.22.3-linux-x64.tar.gz` = `061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2` == `vendor/node/runtime.lock.json` x86_64-unknown-linux-gnu pin（零下载） |
| Pi SDK（linux） | `python3 scripts/prepare_pi_runtime.py --destination build-logs/pi17-stages/sdk-linux --cache-dir build-logs/pi-vendor-cache --node-archive <上述归档>`（日志 `build-logs/stage-sdk-linux-1.log`） | 0 | `Prepared Pi 1.7.0 / Node 24.22.3`；receipt `build-logs/pi17-stages/sdk-linux/share/sicnu-geo-rs/pi-runtime.json` |
| Pi product（linux） | `python3 scripts/prepare_pi_product.py --destination build-logs/pi17-stages/product-linux --sdk-stage build-logs/pi17-stages/sdk-linux` | 0 | `Prepared Pi product wrapper`；receipt `build-logs/pi17-stages/product-linux/share/sicnu-geo-rs/pi-product.json` |
| Pi product verify | `prepare_pi_product.py --verify-stage … --sdk-stage …`（日志 `stage-product-verify-1.log`） | 0 | `integrity and SDK receipt binding passed` |
| Python（linux） | `python3 scripts/prepare_python_runtime.py --destination build-logs/pi17-stages/python-linux --cache-dir build-logs/python-vendor-cache`（锁定 python-build-standalone CPython 3.12.16 x86_64-unknown-linux-gnu + hash-locked geospatial wheels；autonomy #5 stage 准备通道；日志 `stage-python-linux-1.log`） | 0 | `Prepared Python 3.12.16 and offline geospatial wheels`；receipt `build-logs/pi17-stages/python-linux/share/sicnu-geo-rs/python-runtime.json` |

**Phase 1 补记 — Python stage smoke（2026-12-09）**：`python3 scripts/prepare_python_runtime.py --smoke build-logs/pi17-stages/python-linux --cache-dir build-logs/python-vendor-cache` → 退出码 **0**（日志 `build-logs/stage-python-smoke-1.log`）：`{"python": "3.12.16", "packages": {numpy 2.3.5, rasterio 1.4.4, pandas 3.1.1, scipy 1.18.1, matplotlib 3.11.2, pyproj 3.8.0, shapely 2.2.0}, "valid_pixels": 9, "changed_pixels": 4, "connected_components": 2}` → **方案第 9 节 NDVI 行的 9 有效/4 变化 oracle 在 Linux 本机首次实际跑通**（受管 3.12.16 + 离线 wheel，搬迁 smoke 通过）。上一波 D7 的「Linux 不可准备」前提就此被 autonomy #5 联网 stage 通道改写。

**Phase 1 结论（gate 1）**：三 stage 在本机以 **Linux 形态全部备齐**并各有 receipt（Pi 1.7.0 / Node 24.22.3 / CPython 3.12.16）。Windows 形态 stage（P5 搬迁/打包消费方）仍 not-executed（D12）。
| Windows 形态三 stage | — | — | **not-executed**：本机无 Windows 归档输入与 Windows 消费方（P5 探针本机不可运行，D3/D6/D12）；不下载 Windows 归档（autonomy #5 清单外） |

说明：本 track 夹具（Pi acceptance TEST_CASE）自分期前缀、不消费外部 stage；上述 linux stage 是 gate 1 的备齐取证并验证 1.7.0 vendor 锁/补丁链在本机可复现。nppm 闭包复用本机 npm 缓存，registry 访问限于既有脚本锁定清单（--ignore-scripts）。

## Phase 2 — 工作包 B：P5 探针（2026-12-09，本机 not-executed）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 探针实跑尝试 | `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-2ce21996` | **127** | `zsh: command not found: pwsh` → 解释器缺失，探针未执行 |
| 解释器存在性 | `command -v pwsh powershell pwsh-preview` | 非 0 | 均不存在（BASELINE §6） |
| 静态 guard 引用（自证，非运行） | `scripts/pi_p5_release_probe.ps1:81-83` | — | pwsh < 7.4 → `Write-Host '…nothing was executed.'; exit 3` |
| 静态 guard 引用（自证，非运行） | `scripts/pi_p5_release_probe.ps1:137-142` | — | `-not $IsWindows` → `New-Report -Status 'not-executed' -Executed $false` + exit 3 |
| 门控测试默认跳过 | `ctest -R test_pi_p4_real_model -j1`（build-dev 内） | 0 | `OK (skipped=1)`、`100% tests passed out of 1`（无 `SICNU_PI_P4_REAL` 门控 → 默认 skip，语义 ✓） |

- 归因（autonomy #2 分类）：**环境缺失**（非脚本缺陷、非包内容缺陷）——探针 Windows-only by design（脚本头注释与 windows-packaging.md「Exit codes: … 3 the host cannot run the probe (non-Windows …)」）。
- 处置：不安装未授权工具链（D3）；不修改探针脚本（静态审读未发现新缺陷）；gate 2 的 `path_isolated/system_node_found/system_python_found` 断言**不可达**，如实标注 not-executed（不伪造 guard 运行报告——上一波撤回先例）。
- 矩阵「离线·搬迁」行 → **not-executed**（命令与退出码缺位即证据）。

### git status --porcelain（Phase 1+2 commit 前）

```text
 M .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md
```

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
