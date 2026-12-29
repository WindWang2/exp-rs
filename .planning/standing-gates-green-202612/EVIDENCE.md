# EVIDENCE — standing-gates-green-202612

政策：每条能力声明 = 一条本地命令 + 退出码，或显式标 not-executed。不读取任何 CI 运行结果。

## Phase 0 · 基线审计

| # | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| P0-1 | `git fetch origin --prune` | 0 | origin/master = `08653f39d8` |
| P0-2 | `git log --oneline 8ef6a2daa..origin/master` | 0 | 11 提交，#3019 已合入（全文见 BASELINE §0） |
| P0-3 | `gh auth status` | 0 | WindWang2（keyring） |
| P0-4 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]` |
| P0-5 | `cmake --preset linux-dev` | 0 | Configuring done (162.7s) + Generating done (56.2s) |
| P0-6 | `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` | 1 | 2 边 / 7 点位、SCC 2、digest.cpp ×9（全文 BASELINE §1.1） |
| P0-7 | `python3 scripts/dev/check_phase8_processing_shell.py --build .build/linux-dev` | 1 | 4 条失败（BASELINE §1.2；超 GOAL 预期的 app_shell 两条归因 `c5e19aad9d`） |
| P0-8 | `ctest -N -R '^phase_gates$'` | 0 | Total Tests: 1 |
| P0-9 | `QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | 1 | 12/13 rows passed；唯一红行 check_module_includes [build]（BASELINE §1.3） |
| P0-10 | `ctest -N -R '^module_registry$'` | 0 | Total Tests: 1 |
| P0-11 | `ctest -R '^module_registry$' -j1` | 0 | 100% passed (2.85s) |
| P0-12 | `python3 scripts/dev/modules.py includes` | 0 | violating_pairs=3（faultlab/grader/repair_planner → platform；BASELINE §1.5） |
| P0-13 | `python3 scripts/dev/modules.py check` | 0 | modules=51 library_targets=210 link_edges=925 OK |
| P0-14 | runbook-2 `git check-ignore -v .planning/standing-gates-green-202612/GOAL.md` | 0* | git 2.98：`-v` 输出命中的否定规则 `!.planning/standing-gates-green-202612/*.md`；语义判据用 plain 形式 `git check-ignore <path>` → 无输出 exit 1（未被忽略，可 add） |

**基线全量构建**：`cmake --build --preset linux-dev`（后台，-j2 由 preset 钉定），资源采样 60s/次（`/tmp/sg-build-resources.log`）。完成后补录 `test_build_wiring_drift` 基线（BASELINE §4(e)）。

## OUT_OF_SCOPE（Phase 0 发现）

- Header SCC 2 个（sizes=[5, 2]）：脚本仅报告、不计入退出码（check_module_includes.py:288 只看 upward_leaks 与 duplicate_compiled）。
- `composed_objects` 文本启发式（#3002 §6 已记）。
- 算法契约头的长期归宿（独立低层契约模块；#3002 §6 已记）。
- `test_build_wiring_drift` oracle 不追踪 `$<TARGET_OBJECTS:>`（#3015 已披露；本 track 只要求 offender 不增）。

（后续各 WP 的证据按 WP 小节追加；每小节含 `git status --porcelain` 完整输出。）

## Phase 1 · WP A（commit 7f877ff119）

| # | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| A-1 | `python3 scripts/dev/check_phase8_processing_shell.py --build .build/linux-dev` | 0 | PASSED: 2 parents / 21 OBJECT sub-targets / tus=505 duplicates=0 missing=0 + 13 domain_* + Ninja graph |
| A-2 | `python3 tests/test_phase_gates.py --build .build/linux-dev` | 1 | **15 行汇总**（13 + phase8 static/build）；phase8 两行 exit 0；唯一红行 check_module_includes [build]（基线红，后续 WP 消除） |
| A-3 | `QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | 1 | 汇总含 check_phase8_processing_shell（static+build）两行、均 exit 0；总退出码 1 仅因 check_module_includes 基线红 |

## Phase 2–4 · WP B/C/D 门禁证据（编辑全部落盘后、全量构建前）

| # | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| BCD-1 | `cmake --preset linux-dev` | 0 | Configuring done + Generating done；SicnuModules configure 校验通过（cli 33 条边已声明、sicnu_digest 已登记、suitability 已显式化） |
| BCD-2 | `python3 scripts/dev/modules.py check` | 0 | modules=51 layers=6 **library_targets=214** link_edges=996 OK |
| BCD-3 | `python3 scripts/dev/modules.py includes` | 0 | **violating_directives=0 violating_pairs=0**（基线 6/3 —— faultlab/grader/repair_planner → platform 闭包缺失清零；R6 ✔） |
| BCD-4 | `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` | 0 | **Upward cross-layer #include leaks: 0；Duplicate-compiled registered src/ files: 0**（基线 2 边/7 点位 + digest.cpp×9 —— R1 ✔；原始输出存档 /tmp/sg-gate-final1.txt 同文粘下） |
| BCD-5 | `git grep -n -E 'planner/sha256_util\.h|preflight/sha256\.h|repair_planner/repair_sha256\.h' -- src tests` | 1 | 无输出（exit 1 = 无匹配；三份包装头已删、调用方直呼 sicnu::digest） |
| BCD-6 | `test ! -e src/planner/sha256_util.h && test ! -e src/preflight/sha256.h && test ! -e src/repair_planner/repair_sha256.h` | 0 | 三文件不存在 |
| BCD-7 | `excluded_targets` 内容断言（python 读 modules.json） | 0 | 恰为 exprs_sdk / layer_tree_plugin / processing_plugin / _sicnu_operators 四条；owned targets = 211 |

### BCD-4 原始输出

```
Upward cross-layer #include leaks: 0
Header SCC cycles (>1 module): 1 (sizes=[4])
Duplicate-compiled registered src/ files: 0
```

（SCC 为脚本信息性报告，不进退出码——check_module_includes.py:288 只判 upward_leaks 与 duplicate_compiled。基线 SCC=2、现在 1，归属 OUT_OF_SCOPE。）

## Gate 7 · test_build_wiring_drift 基线（基线树 = 08653f39d8 干净 worktree）

| # | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| G7-1 | 基线树 `cmake --preset linux-dev && cmake --build --preset linux-dev --target test_build_wiring_drift` | 0 | 干净基线（../sg-baseline-tree，detached 08653f39d8）单目标构建成功 |
| G7-2 | 基线树 `./tests/test_build_wiring_drift` | 0 | **All tests passed (103 assertions in 12 test cases)，0 失败** —— #3015 披露的 rule-11 红（51 offender）已在此前的 track 中修复；基线数 = 0 failed。本 track 树复跑数字见 Phase 5 节。 |

## 环境阻塞记录 · 共享卷满（构建步骤受挫，非本 track 归因）

| # | 事实 | 证据 |
| --- | --- | --- |
| ENV-1 | 全量构建第一次运行至 [548/9505] 因 ENOSPC 失败；第二次续跑至 [848/8961] 同因失败 | `/tmp/sg-full-build.log`、`/tmp/sg-full-build2.log`：`fatal error: 关闭依赖文件 …o.d：设备上没有空间`；`ninja: error: mkdir(src/cli/sicnu_lab_batch_autogen): No space left on device` |
| ENV-2 | 根因：`/home/kevin/projects` 挂载于 **/dev/nvme1n1p1，891G/938G 已用（100%，剩 4KB）**；`df /home` 显示的 603G 空闲属另一挂载（nvme0n1p2），与 projects 卷无关 | `df -h /home/kevin/projects/rs-studio/exp-rs-standing-gates-green-202612/.build/linux-dev/src/cli` → `/dev/nvme1n1p1 938G 891G 4.0K 100%` |
| ENV-3 | 卷上大头为数十个已完成 track 的保留 worktree（各 25-29G，以 .build 为主）+ main/.build 24G + 用户其他项目（webgis 102G、paleo 87G 等） | `du -sh /home/kevin/projects/rs-studio/*` 输出存档 |
| ENV-4 | 处置边界：AGENTS.md §1 红线禁止自动跨目录删除（他人 worktree 的 .build、共享 main/.build 均不可动）；已清理项：临时基线 worktree（../sg-baseline-tree，ninja -t clean + git worktree remove，~817M）；download_backup/webgis 等用户数据不碰 | 命令历史 |
| ENV-5 | 继续策略：有界重试（每 ~8 分钟探测 avail ≥ 3G 即续跑 ninja 增量），直至全量构建 exit 0 或重试窗耗尽后按 runbook 第 9 步收尾 | 重试循环日志 /tmp/sg-build-retry3.log |
