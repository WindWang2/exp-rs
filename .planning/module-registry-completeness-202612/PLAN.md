# PLAN — module-registry-completeness-202612

起点：`origin/master = dec0e3d243`（#3015 已合入，#3002 开放）。执行顺序按 GOAL 的 budget 表，但按 Phase 0 处置判定调整依赖：

## 已完成的调整

1. **处置判定**（BASELINE §1）：#3015 合入 → 基线=dec0e3d243；#3002 开放 → 5 个重叠文件推迟（`cmake/modules.json`、`docs/architecture/module-map.md`、`docs/repo-layout.md`、`scripts/dev/README.md`、`.gitignore`（例外见 D-002））。`tests/CMakeLists.txt` 不在 #3002 清单 → CTest 注册不被阻塞。

## 执行序

| 步 | 内容 | 依赖 | 状态 |
| --- | --- | --- | --- |
| S0 | Phase 0 基线审计 + GOAL/BASELINE 落盘 + `.gitignore` 白名单 + 首次 commit | — | done |
| S1 | WP A：108 行归属表（BASELINE §2；特例记 DECISIONS D-005） | — | done |
| S2 | WP C-1：脚本缺陷修正（已知：`check_domain_targets.py --repo` 默认 `"."`；逐脚本读源码再挖，每处修正附复现） | — | pending |
| S3 | WP C-2：`tests/test_phase_gates.py`（静态 + `--build` 双行汇总表；`--only`；退出码透传不吞失败） | S2 | pending |
| S4 | WP C-3：CTest `phase_gates` 注册（`tests/CMakeLists.txt`：add_test + TIMEOUT 300 + LABELS SLOW + sicnu_set_test_env，`--build ${CMAKE_BINARY_DIR}`） | S3 | pending |
| S5 | commit + rebase + 轮询 #3002（`git fetch && gh pr view 3002 --json state`，仅 PR 状态） | S4 | pending |
| S6 | WP B：`cmake/modules.json` 追加 108 行登记（#3002 合入后；configure + ctest module_registry 验证） | #3002 合入 | blocked |
| S7 | WP D：module-map 再生成、repo-layout Modules 节、README「常设门禁」节（#3002 合入后） | S6 | blocked |
| S8 | Phase 5：`bash scripts/local-gate.sh --fast`（translations 失败则附 `--skip translations`） | S4 (S7) | pending |
| S9 | Phase 6：3 只读子代理交叉复核 → REVIEW_LOG.md | S8 | pending |
| S10 | Phase 7：修复 + 存在性断言 + rebase + push + PR | S9 | pending |

## WP B 的登记操作预案（#3002 合入后）

- 对 BASELINE §2 表逐行：把目标名追加到其所属模块的 `targets` 数组（JSON 文本编辑，保持字段顺序与缩进风格；模块划分 / `depends_on` / `layers` 不动）。
- 验证链：`python3 scripts/dev/modules.py check --no-text-links`（预期 0 problems）→ `cmake --preset linux-dev`（预期 exit 0；若出现 `undeclared link edge`，按 D-005 复核归属而不是改 depends_on——登记目标之间的边只在跨模块时才校验，父库-子目标同模块边不受影响）→ `ctest -R '^module_registry$' -j1`（预期 Passed）→ `ctest -R '^phase_gates$' -j1`。
- `modules.py graph --format markdown > docs/architecture/module-map.md` 再生成 + `docs/repo-layout.md` Modules 节 + `scripts/dev/README.md`「常设门禁」节。

## 风险与预案

| 风险 | 预案 |
| --- | --- |
| #3002 长期不合入 | D-011：非重叠部分照常出 PR，PR_BODY 顶部声明未完成项与阻塞 |
| 注册后 configure 报 `undeclared link edge` | 复核归属（D-005）；确认是既有边还是登记引入；若是既有跨模块边在登记后浮出——记 BASELINE §5（主干真实违规）并保持该部分红，不在本 track 改 depends_on |
| `modules.py check` 的 `extra` 检查（registered-but-not-library）误报 | 108 个均为真实 `add_library` 目标，narrow_targets 能看见；若 `$<...>` 形式的条件目标出现则排除在登记外并记录 |
| rebase 冲突（公共文件） | 加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`；`cmake/modules.json` 冲突以合入后主干为底只追加登记行（Autonomy default #2 末条） |
