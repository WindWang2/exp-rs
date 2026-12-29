# PLAN — local-gate-green-202612

Track branch `zcode/local-gate-green-202612` · worktree `../exp-rs-local-gate-green-202612` · off `origin/master` = `8e5b6a3688e7`.

## 阶段计划（与 GOAL 的 Execution order 一致）

| Phase | 工作包 | 内容 | 关键产出 |
| --- | --- | --- | --- |
| 0 | — | 基线审计：fetch/PR 文件级比对、`local-gate.sh --fast` 失败复现、`--skip node,translations` 对照复现、三成因定位、翻译清单、词表差集 | `GOAL.md`、`BASELINE.md`、首次 commit |
| 1 | A 门禁脚本语义 | `scripts/local-gate.sh`：node 步把"前置未满足的 skip"与"失败"分开计数；translations 步在 lupdate 不可用时 `notexec`；新增 `--strict`（not-executed 计为失败，默认不启用）；新文件 `tests/test_local_gate_semantics.sh`（四种路径：通过→0、失败→非0、工具缺失→0 且含 not-executed、空选择→非0）注册进 `tests/CMakeLists.txt`（`LABELS FAST`） | TDD：先写自测脚本（红）→ 改脚本（绿） |
| 2 | B lifecycle 前置判定 | `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`：`SICNU_TEST_PI_NODE_MODULES` 未设/空/非绝对路径 → `t.skip` 并打印变量名与备齐命令；有前置 → 照常运行。本机验证"缺前置 → exit 0 + skipped + 变量名" | 与 A 联动：node 步把 skip 计入 skipped 而非 fail |
| 3 | C 翻译新鲜度清零 | 构建 `sicnu_i18n_update` 再生成 `resources/translations/sicnu_zh_CN.ts`（lupdate 在宿主可用）；逐条填 17 条中文译文（保留 `%1`/`&`/换行）；1 条过期条目由 `-no-obsolete` 再生成去除；`check_translation_freshness.py` → PASS | `test_theme_selector_parity` 不受影响 |
| 4 | D 词表对齐 | `algorithm_descriptor_validator.cpp` 的 `kKnownTaskFamilies` 纳入算子/sidecar 实际使用的全部族名；`change_detection` → 规范写法 `change-detection` 的别名归一（校验器内 alias 映射）；`--export-catalog <tmp>` → exit 0 | `ctest -R 'algorithm_meta|descriptor|capability' -j1` 相关族全绿 |
| 5 | E 收尾 | 全量 `bash scripts/local-gate.sh --fast` → exit 0（不带 --skip）；`docs/agents/goal-template.md` runbook 提示处补一句（not-executed 不改退出码、--strict 用法）；存在性断言；PR_BODY.md | EVIDENCE 摘要 |
| 6 | 交叉复核 | 3 只读子代理：#1 基线审计复核（Phase 0 末尾执行）、#2 对抗审查、#3 Standards/Completion-gate 审查 | REVIEW_LOG.md |
| 7 | 修复 + PR | 复核发现修复（P0/P1=0）、rebase origin/master、push、`gh pr create`（不合并、不读检查状态） | PR URL |

## 工作包间依赖与顺序

- Phase 1（A）先于 Phase 2（B）落地顺序无硬依赖，但 **node 步的 skip 分账逻辑**（A）与 **lifecycle 的 skip 语义**（B)在完成门禁 2/3 的验证上互相咬合：先改测试（B 的 skip 语义）会让 node 步从 FAIL 变 PASS-with-skip；A 的分账确保这一状态在脚本摘要里可见。实现顺序按 GOAL：先 A 后 B。
- Phase 3（C）独立；Phase 4（D）独立；两者都完成后 Phase 5 的门禁复跑才有意义。
- 每个 Phase 结束 commit 一次 + `git fetch origin && git rebase origin/master`（runbook 3/4）。

## 风险与对策

| 风险 | 对策 |
| --- | --- |
| `sicnu_i18n_update` 再生成会把 `.ts` 重写为大量机械 diff（行号/位置属性） | 目标用 `-locations none`，位置属性已禁用；再生成后 diff 应只落在新增/删除/译文条目上，异常时 `git diff --stat` 审查 |
| 词表扩容后 drift 测试要求再生成 sidecar（`data/**` 本 track 只读） | `data/` 不改；drift 测试若因词表变化而红 → 记录 OUT_OF_SCOPE 并核对是否本 track 引入（预期不会：sidecar 与描述符用词不变，只放宽校验器） |
| lifecycle 有前置路径本机不可验证 | Autonomy default 2：标 `not-executed`，给出备齐命令（`SICNU_TEST_PI_NODE_MODULES` 指向锁定 node_modules 根） |
| #2882/#2883 与本 track rebase 冲突（共享 `.gitignore`、`tests/CMakeLists.txt`） | runbook 4：rebase + 冲突技能；两 PR 文件清单与本 track 实质文件无交集 |
| `--strict` 与人为制造 not-executed 的验证 | 用 `LUPDATE=/nonexistent` 环境变量（`find_lupdate` 优先读 `$LUPDATE`）制造 translations 步 not-executed，验证 `--strict` 下非 0、默认 0 |
