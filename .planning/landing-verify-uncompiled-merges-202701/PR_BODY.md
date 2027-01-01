# fix(build): #3050 / #3051 未经编译合入的落地验证与修复 · 门禁受影响目标自举 · 翻译门禁收口

**未使用 CI，验收全部来自本地命令**（命令与退出码见 `.planning/landing-verify-uncompiled-merges-202701/EVIDENCE.md`；全程未读取任何远端运行结果或 PR 检查状态）。PR 只创建、不合并——最终裁决权在维护者。

（顶部声明区：`blocked-by-redesign` 与 `P0 (out of scope)` 列表——如为空则保留占位句"本 track 无"。）

## 背景

2027-01-01 20:46 / 21:06，#3050（100 文件）与 #3051（4 文件）在未经编译、未运行测试的状态下合入主干（两条 PR 正文自述原文见下）。上一个同类事故（#3020 → 主干红约十小时 → 热修 #3025）暴露的门禁洞——快速模式只构建一张写死的 12 目标清单——仍在。此外门禁的翻译步在主干上为红（21 个问题）。

> #3050 Verification："The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR."
> #3051 Verification："No local build tree was available, so this was not compiled and the new test was not run."

本 track 做四件事（L1–L4）：① 集合 S（两 PR 全部 104 个文件）的落地编译验证与逐条修复；② 受影响测试目标的运行与裁决（fixed / baseline-red / assertion-updated）；③ 门禁构建步受影响目标自举（`scripts/dev/affected_targets.py`：默认消费者 ∪ 由本次改动推导的目标；推导失败 → 构建步 FAIL，绝不静默回退）；④ 翻译门禁收口（37 条新 tr() 串的 zh_CN 填译）+ 分层标签纠偏（显式 `TIMEOUT ≥ 300` 且标签落 FAST 的 184 条登记改标 SLOW）。

## 编译修复表（文件 / 编译错误首条原文 / 修复 / PR 正文依据）

（R1–R2 回填；若首轮构建退出码 0 则如实声明"无编译错误"。）

## 与同批 track 的重叠

（如发生集合 S 内文件因两条 PR 编不过而需触碰同批其它 track 主题文件，在此列表登记；先合入者为准。）

## 测试裁决表

（R3–R5 回填：每个受影响测试目标的 `ctest -N` 匹配数、一次运行结果、每条失败的处置。）

## 门禁变化（L3）

- `scripts/local-gate.sh` 构建步：目标 = `DEFAULT_CONSUMERS`（原 12 目标常量逐字保留）∪ `scripts/dev/affected_targets.py` 从构建树自身记录（`compile_commands.json` 的 file→output→目标名；头文件经 `ninja -t deps` 反查）推导的目标。`--targets` 显式覆盖优先；派生失败 → 构建步 FAIL 并透传原因（fail-closed，这是放行 #3050/#3051 的那个洞的封堵）。
- 拦截实验：临时工作树加入编不过的测试目标 → 不加参数 `--fast` → 构建步 FAIL、退出非 0；移除后同一命令 → 退出 0。（EVIDENCE 双摘要。）
- 自测：`tests/test_local_gate_semantics.sh` 新增 6a/6b/6c（fail-closed / 接线 / 原因透传）——29 passed / 0 failed；`tests/test_affected_targets.py` 全绿。

## 翻译与标签（L4）

- `resources/translations/sicnu_zh_CN.ts`：经 lupdate 再生成（`-locations none`，**未带** `-no-obsolete`——差异见下）后填 37 条 zh_CN 译文；`check_translation_freshness.py` 退出码 0；`git diff origin/master` = 167 行插入 + 3 行既有 stale 条目被 lupdate 标注 `type="vanished"`（译文文本逐字未动；既有流程的 `-no-obsolete` 会将其删除，此处保留以维持 diff 纯新增——checker 对 stale 仅 WARN，从不致命）。
- `tests/CMakeLists.txt`：184 条显式 `TIMEOUT ≥ 300` 且生效标签为 FAST 的登记改标 `LABELS SLOW`（TIMEOUT 数值与其余内容不动；普查口径与完整清单见 BASELINE §6 / EVIDENCE P0-11）。

## 本地验证（无 CI）

- 空构建树 configure → exit 0；37 个受影响目标构建 → （回填退出码）；每个受影响测试目标 `ctest -N` 匹配数 + 一次定向运行（`QT_QPA_PLATFORM=offscreen`、`-j1`）→ （回填）。
- 最终 rebase 后：全部修复所涉目标重建重跑 + `bash scripts/local-gate.sh --fast` → exit 0（七步摘要）。
- 全程资源约束：`-j2`（RSS/load 触发器可测未触发）、ctest `-j1`、每 60 s 资源日志。

## 台账

处置与认证记录：`docs/development/master-residuals.md`（追加 wave 条目）。规划文件族：`.planning/landing-verify-uncompiled-merges-202701/`（GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE/REVIEW_LOG）。
