# EVIDENCE — foundation-fast-suite-last-mile-202612

> 规则：每条能力声明对应一条本地命令 + 退出码；未执行的能力显式标 not-executed。无 CI 证据。

## Phase 0 基线审计

| 项 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| origin/master | `git rev-parse origin/master` | `dec0e3d243a055e074787a19a3b53e8682bbc58d`（#3015 已合入；GOAL 基线 SHA `535b0b2ba` 之后 19 commits） |
| gh 登录 | `gh auth status` | Logged in (WindWang2) |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 仅 `#3002`（arch-debt-layer2-wrappers-and-direction-202612） |
| #3002 文件重叠 | `gh pr view 3002 --json files`（3 次重试内成功） | 100 文件；∩ 本 track 写范围 = `{.gitignore}` |
| #2993 读取 | `gh pr view 2993 --json body,files` | 正文第 29 行写明 llm_settings_dialog 改本地辅助函数；files 含 `src/agent/llm_settings_dialog.cpp` |
| worktree | `git worktree add ../exp-rs-foundation-fast-suite-last-mile-202612 -b zcode/foundation-fast-suite-last-mile-202612 origin/master` | exit 0，HEAD = `dec0e3d243` |

## 构建（Build resources 硬约束执行记录）

- 配置：`cmake --preset linux-dev` → **exit 0**（`/tmp/fsm-configure.log`）。
- 构建：`cmake --build --preset linux-dev`（预设 -j2 上限）后台运行；60s RSS/LOAD 采样 `/tmp/fsm-build-monitor.log`；结果与退出码待补（本节收口时更新）。
- 开工资源时点：`uptime` load 1.53（16 核，阈值 24）；`free -m` RSS 10.8G/64G（17%，阈值 70%）→ 未触发 -j1 降速。
- 触发器可测性：Linux 宿主 `/proc/meminfo`、`/proc/loadavg` 均可读 → 两个降速触发器**可测**，非 "not-executed" 情形。

## 逐条复现（详见 BASELINE §3）

| 条目 | 命令 | 退出码 | 结论 |
| --- | --- | --- | --- |
| 5 自测直跑 | `bash tests/test_local_gate_semantics.sh` | 1 | 18 passed / 1 failed；唯一红 = pass-path exit≠0 |
| 5 沙箱归因 | 裸沙箱复刻 pass-path | 1 | `[gate] github: FAIL — origin/master is unavailable (fail-closed, #2975)` |
| 4 棘轮 | `python3 -I tools/X-UI-02/check_theme_scaling_bypass.py --baseline tools/X-UI-02/baseline.json` | 1 | `stylesheet_font shrank 5 -> 2 — debt repaid!` |
| 翻译 | `python3 scripts/check_translation_freshness.py --repo-root .` | 0 | PASS（unfinished=0, new=0；24754=24754） |
| find_lupdate | `LUPDATE=/nonexistent/lupdate python3 -I scripts/check_translation_freshness.py --repo-root .` | 1 | 未捕获 `FileNotFoundError` traceback（契约 exit 2）→ 缺陷复现 |
| source-pin 提交先后 | `git log -3 -- src/agent/llm_settings_dialog.cpp` 等 | — | #2993（12-27）晚于测试 needle（12-17）；#2908（12-27）晚于 needle（12-24） |
| 令牌逐值比对 | sed/grep 两侧文件 | — | 8/8 RGB 三元组一致；`llmDialogThemeIsDark` ≡ `themeIsDark` |
| git 夹具实证 | 临时仓 `git init -q -b master` + commit（`-c core.hooksPath=<不存在>`） | 0 | commit + update-ref + rev-parse 全通过 |

## OUT_OF_SCOPE（范围外发现）

| 级别 | 发现 | 归属 |
| --- | --- | --- |
| — | （Phase 0 暂无；基线全量后补录新红） | — |

## 轮次表

| 轮 | 条目 | 动作 | 验证 | 结果 |
| --- | --- | --- | --- | --- |
| P0 | — | 基线审计 + 复现 + 规划落盘 | 本表各命令 | 构建中 |
