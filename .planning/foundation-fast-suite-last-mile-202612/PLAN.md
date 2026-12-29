# PLAN — foundation-fast-suite-last-mile-202612

> 内循环协议：① 取清单条目 → ② 定向复现归因 → ③ 确认 oracle 不变（测试侧）→ ④ 最小修复 → ⑤ `ctest -R '<目标>' -j1`（QT_QPA_PLATFORM=offscreen）→ ⑥ commit → ⑦ EVIDENCE.md 轮次表。全量只跑两次（Phase 0 基线 / R8 收尾）。

## Phase 0（已完成）

1. ✅ fetch + SHA + log → BASELINE §0
2. ✅ gh 登录态 + open PR 比对 → BASELINE §0、D-2
3. ✅ 前序记录读取（#3016 / #2917 / #2993 / residuals）
4. ✅ configure exit 0 + 全图构建 exit 0（12185/12185，RSS 峰 21%）
5. ✅ 基线全量（attempt-2[00–41]⊕attempt-3[42–66]，13258/13201/17/40）→ BASELINE §2；事故取证 → EVIDENCE FAST_SUITE、D-9
6. ✅ 逐条定向复现 + source-pin 提交先后 → BASELINE §3
7. ✅ 自测失败定位 → BASELINE §3.1
8. ✅ 翻译新鲜度现状 + find_lupdate 复现 → BASELINE §4
9. ✅ 首次 commit（rebase 后 `6e074e9bdf`）

## R1 — WP-A 门禁自测（条目 3 + 5）

| 项 | 文件 | 改动 |
| --- | --- | --- |
| 夹具 | `tests/test_local_gate_semantics.sh` | 沙箱骨架补：`git init -q -b master` + `-c user.email/user.name` + `-c core.hooksPath="$SBX/.githooks"`（空目录）`add -A && commit -qm sandbox baseline` + `update-ref refs/remotes/origin/master HEAD`。github 步因此有 origin/master 可解析、零差为真 → pass-path exit 0 |
| 注册 | `tests/CMakeLists.txt:21092` | `LABELS FAST` → `LABELS SLOW` |
| 验证 | — | 直跑 `bash tests/test_local_gate_semantics.sh`（19 checks 全绿）；`ctest -R '^test_local_gate_semantics$' -j1`；`ctest -R '^test_buildci_swarm_w6b_55$' -j1`；失败路径（§2/§4/§5b/§3-strict）保持红 = oracle 不减弱 |

oracle 保持性：夹具改动只给 github 步提供真实可比对象，不改任何门的退出码语义；四种路径断言（pass→0 / failure→非0 / not-executed→0 & strict→非0 / 空选择→非0）与 strict/lifecycle 断言逐字保留。

## R2 — WP-B source-pin #1（条目 1，D-4 fixed-test）

`tests/test_app_swarm_w4_21.cpp:977-990`：
- 保留：4 条 hex npos 反断言、`contains(tr(\"Testing\"))` npos、`m_testInFlight` npos→必须存在。
- 替换 `statusOk( SicnuUi::Tokens::themeIsDark` 单针为：
  1. 主题跟踪：`REQUIRE( source.find( "pal.color( QPalette::Window ).lightness() < 128" ) != npos )`（与 `design_tokens.h:33-35` 同款契约）；
  2. 辅助函数在用：`llmStatusRunning( this )` / `llmStatusOk( this )` / `llmStatusError( this )` 各一针；
  3. 值同步钉（读 `src/app/design_tokens.h` 第二个 sourceFile）：8 个 RGB 三元组（Dark ok/err/warn/mapSelect + Light ok/err/warn + running light 0x0969DA）在 dialog 与 header **两侧同时**存在（CAPTURE 便于失败定位）。
- 更新注释与依据（#2993）。验证：`ctest -R 'llm settings status colors' -j1` + `ctest -R '^test_theme_selector_parity$' -j1`。

## R3 — WP-B source-pin #2（条目 2，D-5 fixed-test）

`tests/test_mixed_swarm_w4_34.cpp:87-100`：
- needle 表第 5 项 `"parserError() const { return true; }"` → `"bool QgsExpressionBuilderWidget::parserError() const"` + `"return exp.hasParserError();"` 两项；前 4 项不动。
- TEST_CASE 名：`"...validate for real while builder stubs stay conservative [w4-34]"` → `"...validate for real and builder parserError reports for real [w4-34]"`（保持 gate 正则前缀 `expression line edits validate`）。
- 注释更新：#2826 句保留，追加 #2908 真实现句。验证：`ctest -R 'expression line edits validate' -j1`。

## R4 — WP-C 棘轮与翻译（条目 4 + find_lupdate）

1. `tools/X-UI-02/baseline.json`：`rs_georef_flowchart_widget.cpp.stylesheet_font` 5 → 2（仅下调）。复跑 checker → PASS；`ctest -R '^test_xui02_theme_scaling_bypass$' -j1`。
2. `scripts/check_translation_freshness.py` `find_lupdate()`：`$LUPDATE` 解析后补存在性检查（`Path(x).is_file()`），缺失时走既有"no lupdate findable"环境错误路径（exit 2）。验证：`LUPDATE=/nonexistent/lupdate python3 -I scripts/... --repo-root .` → exit 2 且无 traceback；无 `LUPDATE` 时正常路径 exit 0 不变；`bash tests/test_local_gate_semantics.sh` §3c（broken wrapper → exit 2 → not-executed）不回归。

## R5 — WP-D 其余条目（条目 7 ci_gate_scripts）

`tests/test_ci_gate_scripts.py::LocalGateAssertions`：
- 夹具：lifecycle 文件保留；假 node 改为同时输出 `# SKIP reason=prerequisite-unmet var=SICNU_TEST_PI_NODE_MODULES`（emulate shipped 测试的 unmet 契约）+ `ℹ tests 1`，exit 0。
- 断言：`returncode == 0` + `assertIn("model-runtime-lifecycle: skipped", stdout)`；方法名改 `test_model_lifecycle_without_locked_node_modules_is_skipped_not_failed`（unittest 方法名，注册名 `ci_gate_scripts` 不变）。
- 注释写明契约演变依据（#2917 review round 起文件存在即实跑）。
- 验证：`ctest -R '^ci_gate_scripts$' -j1`。

## R6–R7 — 基线全量新红（若有）

Phase 0 基线 summary.json 中超出 §1 清单的失败：逐条归因 → 归属明确者记 EVIDENCE `OUT_OF_SCOPE` + PR_BODY 未通过表；确属本清单延伸且文件在写范围语义内者按同协议处置。**预期主的新红源 = #3015 的 phase8 拆分。**

## R8 — WP-E 收尾

1. 全量第 2 次：`QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py` → EVIDENCE `FAST_SUITE`（四计数 + 总耗时 + 失败清单全文）。
2. `docs/development/master-residuals.md` 追加本 track 小节（每条：状态/根因/用例名/复现命令；open=0）。
3. 存在性断言两条 + `bash scripts/local-gate.sh --fast`（exit 0）。
4. PR_BODY 两张表（处置表 + 未通过表）；commit 规划档案；push；`gh pr create`（不 merge，不读检查）。
5. Phase 6：3 只读子代理并行（#1 = Phase 0 基线**独立复核**（D-12）；#2 对抗审查；#3 Standards/Completion-gate 审查）→ REVIEW_LOG.md；Phase 7 修复 → `e5829166bd`。

## 风险与对策

| 风险 | 对策 |
| --- | --- |
| 基线全量暴露 #3015 拆分新红 | R6-R7 轮按归属分流；无归属且 P0 → PR_BODY 顶部 `P0 (out of scope)` |
| rebase 与 #3002 的 `.gitignore` 冲突 | 追加段语义独立；按 resolving-merge-conflicts skill 保留两侧 |
| needle 双文件钉因格式漂移误报 | 两侧当前格式逐字一致（已验证 8/8）；失败时 CAPTURE 输出三元组定位 |
| 全量超 150 分钟 | GOAL default 4：记 EVIDENCE 并当轮末重试一次（`--chunks` 续跑语义） |
