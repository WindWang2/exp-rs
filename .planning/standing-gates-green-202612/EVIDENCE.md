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
| ENV-6 | 宿主重启（uptime 15 min 于 2026-12-30 10:21），`/tmp` 日志清空；projects 卷变为 `/dev/nvme0n1p1 938G 已用 420G **可用 471G**——磁盘阻塞解除 | `df -h /home/kevin/projects` → 48% |
| ENV-7 | 重启前最后一轮迭代在 15G 窗口下推进至 [7308/8124]，暴露 5 个测试 TU 编译错误（见 D-025）与 1 个链接错误（见 D-023）；构建目录经重启完好（`libsicnu_digest.a`、`sicnu_geo_rs` 在位） | 重启后首个增量构建 `[58/489]` 起 |

## Phase 5 · WP E 收口（宿主重启后，2026-12-30）

### 构建

| # | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| E-1 | `git add tests/… && git commit`（5 个测试 TU 编译修复，D-025） | 0 | commit `f0ff75f11c` |
| E-2 | `cmake --build --preset linux-dev -- -k 0`（磁盘 471G 空闲；重启后首个增量） | 1 | `[489/489]` 中 488 步通过；唯一失败 = `tests/test_command_surface_seam` 链接（`CommandHelpSource` 未定义）→ D-023 |
| E-3 | `tests/CMakeLists.txt`：seam 测试链接照 `test_ux_guidance_corpus`；三个新测试补 `TEST_PREFIX`（D-022）；`cmake --preset linux-dev` ×2 | 0 | Generating done (54.0s) / (51.3s) |
| E-4 | `cmake --build --preset linux-dev --target test_command_surface_seam` | 0 | `[5/5]` 链接通过 |
| E-5 | **`cmake --build --preset linux-dev`（全量，preset 钉定 -j2）** | **0** | **`[1783/1783]`** |
| E-6 | `cmake --build --preset linux-dev --target test_task_center_seam`（D-026 用例修正后） | 0 | 通过 |

### 门禁脚本（最终树，全部 exit 0）

| 脚本 | 退出码 | 摘要 |
| --- | --- | --- |
| `check_phase3_assembly.py --build` | 0 | PASS: 74 TUs / 11 OBJECT / 0 duplicates / 0 GUI leaks / 0 SQLite leaks |
| `check_phase4_domains.py --build` | 0 | PASS (6 libraries, 22 OBJECT sub-targets, 103 TUs, 0 duplicates) |
| `check_phase5_domains.py --build` | 0 | PASS (libraries=9, subtargets=28, tus=82, duplicates=0) |
| `check_phase6_heavy_domains.py --build` | 0 | PASSED: 4 heavyweight libs / 19 OBJECT / 301 TUs + 10 domain_* |
| `check_phase7_display_cli.py --build` | 0 | PASS: 21 OBJECT sub-targets, 11 domain_* targets, Ninja graph |
| `check_domain_targets.py`（静态；不支持 `--build`） | 0 | PASS: 100% source coverage, 0 duplicates, 0 GUI/app leaks |
| `check_module_includes.py --build` | 0 | **Upward cross-layer #include leaks: 0 / Duplicate-compiled registered src/ files: 0**（SCC 1 个 size 4，信息性） |
| `check_phase8_processing_shell.py --build` | 0 | PASSED: 2 parents / 21 OBJECT sub-targets / tus=504 duplicates=0 missing=0 + 13 domain_* + Ninja graph |
| `modules.py check` | 0 | modules=51 layers=6 library_targets=214 link_edges=996 OK |
| `modules.py includes` | 0 | cross_module_includes=1561 **violating_directives=0 violating_pairs=0** |

### ctest（严格串行；`-N` 匹配数先验）

| # | 家族 | `-R` 正则 | 匹配数 | 退出码 | 结果 |
| --- | --- | --- | --- | --- | --- |
| C-1 | phase_gates | `^phase_gates$` | 1 | **0** | **OK: 15/15 rows passed**（汇总表见下） |
| C-2 | module_registry | `^module_registry$` | 1 | 0 | 100% passed |
| C-3 | digest 家族 | `test_digest_unification\|test_digest_wrappers_removed` | 8 | 0 | 100% passed（gate 5：≥2 ✔） |
| C-4 | task_center_seam | `test_task_center_seam` | 2 | 0 | 100% passed（gate 6：≥1 ✔；D-026 修正后复跑） |
| C-5 | command_surface_seam | `test_command_surface_seam` | 3 | 0 | 100% passed |
| C-6 | test_build_wiring_drift（用例名不带 token） | `^(build wiring drift\|wiring oracle rules)` | 12 | 0 | **100% passed，0 失败 = 基线 0 失败**（gate 7 ✔；631s） |
| C-7 | preflight / planner / repair / verify-chain / scheduler3 | `test_preflight\|test_repair_planner\|test_scientific_planner\|test_verify_chain_locale\|test_scheduler3` | 210 | 8 | 209/210；唯一失败 `test_preflight::Dynamic estimates reflect actual working sets (QUAC / mosaic)` = **基线红**（BASELINE_RED 节） |
| C-8 | faultlab / grader / science_context / verify_core | `test_faultlab\|test_grader\|test_science_context\|test_verify_core` | 145 | 0 | 100% passed |
| C-9 | help 家族 | `test_help_\|test_contextual\|test_availability\|test_ux_guidance` | 3 | 0 | 100% passed |
| C-10 | cli / lab / phase 冒烟 | `test_cli\|test_lab_\|test_phase8_assembly\|test_phase3\|test_phase4\|test_phase5` | 83 | 0 | 100% passed |

### C-1 `phase_gates` 汇总表原文（最终树）

```
  check_phase3_assembly          static     0  yes    0.04  Phase 3 assembly gate PASS: 74 TUs verified across 11 OBJECT sub-targets (0 duplicates, 0 GUI leaks, 0 SQLite leaks)
  check_phase3_assembly          build      0  yes    0.04  Phase 3 assembly gate PASS: ...
  check_phase4_domains           static     0  yes    0.03  PHASE 4 DOMAIN GATE: PASS (6 libraries, 22 OBJECT sub-targets, 103 TUs, 0 duplicates)
  check_phase4_domains           build      0  yes   22.34  ... build graph verified
  check_phase5_domains           static     0  yes    0.03  Phase 5 domain split gate: PASS (libraries=9, subtargets=28, tus=82, duplicates=0)
  check_phase5_domains           build      0  yes    1.29  ... build.ninja targets=37
  check_phase6_heavy_domains     static     0  yes    0.04  Phase 6 gate PASSED: 4 heavyweight libs / 19 OBJECT sub-targets / 301 TUs + 10 domain_* targets
  check_phase6_heavy_domains     build      0  yes    0.94  ... + Ninja graph
  check_phase7_display_cli       static     0  yes    0.04  PASS: Phase 7 gate verified (8 rs_gui_* + 13 core/cli = 21 OBJECT sub-targets, 11 domain_* targets)
  check_phase7_display_cli       build      0  yes   22.29  ... Ninja graph
  check_domain_targets           static     0  yes    0.1   Phase 2 Domain Target Verification Summary:
  check_module_includes          static     0  yes    1.62  Upward cross-layer #include leaks: 0
  check_module_includes          build      0  yes   19.78  Upward cross-layer #include leaks: 0
  check_phase8_processing_shell  static     0  yes    0.05  Phase 8 gate PASSED: 2 parents / 21 OBJECT sub-targets / tus=504 duplicates=0 missing=0 + 13 domain_* + test_phase8_assembly
  check_phase8_processing_shell  build      0  yes    0.95  ... + Ninja graph
OK: 15/15 rows passed
```

### `local-gate --fast`

```
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          PASS
[gate] node           PASS
[gate] translations   PASS
[gate] words          PASS
[gate] github         PASS
[gate] exit=0 (0 all passed / 1 failures / 2 usage)
LOCAL_GATE_EXIT=0
```

### BASELINE_RED（非本 track 归因，不修）

| 测试 | 现象 | 归因 | 证据 |
| --- | --- | --- | --- |
| `test_preflight::Dynamic estimates reflect actual working sets (QUAC / mosaic)` | `:258 REQUIRE( est["basis"].asString() == "dynamic" )` → `""` | `6cfb85b94f`（2026-12-27，EN-10-F16）把 QUAC 改为 256×256 分块估算、有意不再输出 `basis`；测试期望未随之更新；`docs/development/master-residuals.md:181` 登记为 `deferred-owned-by-preflight` | `git diff 08653f39d8 -- src/operators/rs/rs_atmospheric_correction_operator.cpp tests/test_preflight.cpp` → 0 行；#3019 PR_BODY 列为基线红 |

### ctest 操作纪律（本 track 实测事故）

并发运行 3 个 `ctest -N` → 每次 ~2 分钟且报 "Errors while running CTest"（#3002 §6 记录的 PRE_TEST 发现共享 `_tests.cmake` 无锁互写）。此后全部 ctest 调用经单一串行脚本；重新 configure 后首次 `ctest` 需为全部 ~800 个 Catch2 目标重跑发现（一次性数分钟），属正常。

### WP E 提交前的 `git status --porcelain`（完整输出）
```
 M .planning/standing-gates-green-202612/DECISIONS.md
 M .planning/standing-gates-green-202612/EVIDENCE.md
 M .planning/standing-gates-green-202612/PR_BODY.md
 M .planning/standing-gates-green-202612/REVIEW_LOG.md
 M tests/CMakeLists.txt
 M tests/test_task_center_seam.cpp
```

## 收尾（runbook 5–7）

| 步骤 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 5 | 存在性断言两条命令（最终提交树复跑） | 0 / 0 | 均无输出 |
| 5 | `bash scripts/local-gate.sh --fast`（最终提交树 `ef804ce14b`） | **0** | configure/build/ctest/node/translations/words/github 七步 PASS |
| 3 | `git fetch origin && git rebase origin/master` | 0 | 分支已是最新（origin/master = `08653f39d8`，未前进） |
| 6 | `git push -u origin zcode/standing-gates-green-202612` | 0 | `[new branch]`，无 hook/BLOCKED |
| 7 | `gh pr create --base master --head zcode/standing-gates-green-202612 --title "build: 常设门禁转绿 —— Phase 8 门禁入汇总、模块图补全（cli / suitability）、包含方向与摘要的单一归属" --body-file .planning/standing-gates-green-202612/PR_BODY.md` | 0 | **https://github.com/WindWang2/exp-rs/pull/3021**（未合并；未读取任何检查状态） |
| 8 | `git diff --name-only origin/master -- .github` | 0 | 无输出 |
