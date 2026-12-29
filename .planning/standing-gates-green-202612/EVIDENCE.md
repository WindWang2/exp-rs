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
