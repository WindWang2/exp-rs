# DECISIONS — foundation-derived-data-resync-202612

autonomy=full：所有"本应询问"的裁决记录于此（选项 + 采取的默认 + 理由）。

## D-1 构建 preset 名称

- 事实：GOAL "Build entry" 写 development preset `build-dev`；`CMakePresets.json` 中不存在该名，实际 Linux 开发 preset 为 `linux-dev`（configure/build/test 三处同名，build `jobs: 2`、test `QT_QPA_PLATFORM=offscreen` + `CTEST_PARALLEL_LEVEL=1` 内建）。AGENTS.md §2 同样指定 `linux-dev`。
- 选项：(a) 照抄 GOAL 用不存在的 `build-dev`；(b) 用实际存在的 `linux-dev`。
- 采取：**(b) `linux-dev`**。GOAL 自身要求"configure via CMakePresets.json presets"，且 GOAL 覆盖 AGENTS.md 前提是"on conflict"，此处是 GOAL 内部笔误，以 CMakePresets.json 实际值为准。

## D-2 git check-ignore 白名单自检的判据

- 事实：runbook 第 2 步要求 `git check-ignore -v <GOAL.md>` 无输出（exit 1）。本机 git ≥2.29 起，`check-ignore -v` 对**被否定模式解除忽略**的路径会打印该否定模式并以 exit 0 结束（输出 `.gitignore:1022:!.planning/foundation-derived-data-resync-202612/*.md`）。这是版本行为差异，不是白名单失效。
- 选项：(a) 认为 exit 0 = 失败；(b) 改用与"能否入库"等价的判据。
- 采取：**(b)** 三重验证：`git status --porcelain` 显示该目录 `??`（可加入）；`git add -n` 成功列出 GOAL.md；`git check-ignore -q` exit 1（= 未被忽略，-q 形式才是纯退出码判据）。历史 track（如 `security-network-and-credentials-202612`）用同一三行模式且文件已入库，模式有效。

## D-3 首次 commit 的内容口径

- 事实：Phase 0 step 8 说"GOAL.md + BASELINE.md 作为首次 commit"；runbook 第 2 步说".gitignore 与 GOAL.md 一并作为首次 commit"。两处口径不一致。
- 选项：(a) 只提交 .gitignore+GOAL；(b) 首次 commit 含 .gitignore+全部规划文件骨架（BASELINE 的复现节留待构建完成后补）。
- 采取：**(b)** 首次 commit = `.gitignore` + `GOAL.md` + `PLAN.md` + `DECISIONS.md` + `EVIDENCE.md` + `BASELINE.md`（表 2/表 4 全文已抄录，§5 入口表与 §6 复现节为占位）。理由：BASELINE.md 的复现小节依赖本机构建（configure/构建需小时级），占位提交不阻塞 runbook 第 2 步的白名单自检语义；BASELINE 在 WP-A commit 内定稿（入口表 + 复现记录补齐）。

## D-4 表 2 第 7 条（QSS Empty State and Widget Contrast Analysis）的归属

- 事实：表 4 第 13 条 nominally 属于本 track（GOAL：第 3–13 条），但其修复位置 `resources/*.qss` 不在本 track 写范围，Completion gate 1/2 的测试正则也不含该用例。
- 采取：Phase 0 本机复现确认失败 → 若根因属派生数据（如生成物漂移）且可经写范围文件修复则修；若确需改 `resources/**` 或 `src/app/design_tokens.h`，**只记录不修**（OUT_OF_SCOPE + PR_BODY 声明），与 autonomy default #6 一致。（待复现后回填结论）

## D-5 生成器入口以"测试失败输出 + 生成器源码"为准

- 事实：#2875 PR 正文给出的 `--export-catalog` / `--census-out` / `--source-root` 在 `src/cli` 中按字面检索 0 命中。
- 采取：一切再生成命令以本机测试失败文本与生成器源码核实为准（WP-A 交叉核对），PR 正文指引仅作线索。子代理 #1 的独立盘点与主代理复现输出冲突时，以复现输出为准并记 EVIDENCE.md。
