# EVIDENCE — p2p3-inline-c-xcut-and-processing-202612

## Phase 0（2026-12-31）

| Step | Command | Result |
|------|---------|--------|
| fetch+SHA | `git fetch origin --prune; git rev-parse origin/master` | `8610e22ffe0b…dabe`; `git log --oneline 8610e22ff..origin/master` → 0 lines |
| gh auth | `gh auth status` | logged in (WindWang2, keyring) |
| open PRs | `gh pr list --state open --limit 50 --json …` | `[]` → OWNED_BY_OPEN_PR empty; no deferrals |
| prior PRs | `gh pr view 3020 / 3022 / 3025` (body only) | read; lessons recorded in GOAL Current-state table |
| site check | per-item `sed -n` context extraction on worktree (= origin/master 8610e22ffe) | BASELINE.md 43-row table: AF 27 / STAY 10 / TBD 5 (initial; recounts at round close) |
| runbook §2 | `git add -n .planning/.../GOAL.md` → `add '.planning/…GOAL.md'`; `git check-ignore -q …` exit=1 (not ignored) | whitelist effective (three-line lab-spec pattern appended to .gitignore) |

## 构建资源记录（硬约束）

- Linux host: RSS measurable (`free`/`ps`), load measurable (`uptime`) → both triggers active.
- 2027-01-01 00:06 首次 configure+build 采样：load 7.89 / 5.27 / 3.23（< 1.5×16=24）；
  RSS 13.3 GiB / 62 GiB（21% < 70%）→ 维持 `-j2`。
- 同宿主并行 epic 共 4 个 worktree 同时构建（p2p3-inline-c / mcp-http-network-posture /
  gate-self-bootstrap / run-history 类 track），各自 -j2 —— ccache 跨 worktree 共享命中。
- CPU/RSS 60 s 采样：构建期通过零散 `uptime`/`free` 抽样记录（均低于触发线，未降 -j1）。

## 轮次处置表（inner loop）

| Round | Items | Dispositions | Commit | ctest evidence |
|-------|-------|--------------|--------|----------------|
| R1 | X-DATA-01-F03, X-EN-04-F12, X-DATA-01-F11, X-DATA-01-F12, X-EN-04-F14, X-EN-04-F15 | F03+F12=fixed（reconcilePublishedImpl 先试 `<stable>.old` 自愈，失败才 reconcile_missing）；F11/F12/F14/F15=already-fixed+pin | `fix(c1): X-DATA-01-F03/X-EN-04-F12 …` | `ctest -N -R 'test_c1_w3::|test_c1a_w3::'` = 6；修复前 1684 红（`REQUIRE( healed )` ← reconcile_missing）→ 修复后 6/6 绿；`test_output_committer` 直跑 131 assertions/15 cases 全绿（无回归） |
| R2 | X-EN-04-F19, X-EN-04-F21, X-EN-04-F25, X-IO-01-F07 | 4×already-fixed + source pin | `fix(c1): X-EN-04-F19/F21/F25 + X-IO-01-F07 pins …` | `ctest -N -R 'test_c1a_w3::'` = 8；运行 8/8 绿 |
| R3 | X-EN-02-F01, X-EN-02-F05, X-EN-02-F06, X-IO-01-F05, EN-14-F04 | 5×already-fixed + pin | `fix(c1): pins X-EN-02-F05/F06, EN-14-F04, X-IO-01-F05, X-EN-02-F01` | `ctest -N -R 'test_c1b_w3::'` = 3 → 3/3 绿；c1a +1 pin → 9/9 |
| R4 | X-EN-01-F01, X-EN-05-F01, X-EN-05-F02, X-UI-07-F04, X-EN-03-F10 | 4×fixed + 1×not-reproduced(D6) | `fix(c1b): …` | c2 生命周期用例绿（迟到记录→新 listener）；cli_commands 编译干净 + test_cli_commands_json [cli][json] 12 用例无回归；c1b +F01 pin → 4/4 |
| R5 | X-EN-05-F10/F12/F14/F15, X-DOC-01-F05, X-IO-02-F04, X-IO-02-F05, X-IO-02-F08 | 8×already-fixed + pin/case | `fix(c1): X-EN-05-F10/F12/F14/F15 + X-IO-02-F04/F05/F08 pins; X-DOC-01-F05 …` | c1a 15/15；test_cli_batch_manifest 13/13；X-IO-02-F05 既有 pin 通过；X-DOC-01-F05 用例通过 |
| R6 | EN-05-F02, EN-05-F03, EN-05-F04, EN-05-F05, EN-05-F06, EN-05-F07 | 2×fixed + 4×already-fixed(pin 随 R4 绿色暂存段入库) | `fix(c2): EN-05-F02 … EN-05-F03 …` | c2：F02/F03 先红（1725/1726）→ 修复后 7/7 绿；test_preflight:: 11/11；test_fused_chain 直跑 66 断言/4 用例无回归 |
| R7 | X-BUILD-01-F02, X-EN-04-F02, X-EN-04-F03, X-EN-04-F10 | 4×already-fixed + pin | `fix(c2): X-BUILD-01-F02 + X-EN-04-F02/F03/F10 …` | c1a 19/19 |
| R8 | EN-14-F02, EN-14-F03, EN-14-F05, EN-14-F06, EN-14-F07 | 3×fixed + 2×already-fixed | `fix(c3): …` | c3：F02/F05 先红（1732/1733）→ 修复后 4/4 绿；test_provider_http EN-14-F03 延时用例绿 + 全套 10/10；test_device_planner 87 断言/11、test_detection_nms_10 18/5、test_r15_C_detection_decode 12/5 无回归 |
| R9 | 台账 + PR_BODY | docs | `docs(c1): wave-3 disposition ledger — 43 rows …` | master-residuals.md wave-3 节 = 43 行整；rebase 到 73f9e7d489 干净（10 提交重放 0 冲突） |

## OUT_OF_SCOPE

- `X-BUILD-01-F06` — location `.github/workflows/**` (No-CI hard rule; not in the 43-item inline list).
- engine 清单其余 190 条从未被提及条目（`EN-02`、`EN-21`、`EN-12`、`EN-11` 等）— 留待后续 wave。
- **translations 门禁红（master 侧既有，R10 发现）**：`resources/translations/sicnu_zh_CN.ts` 落后于 master 源文件 14 条 tr() 串（gdal_sieve / roi_statistics_widget / rs_obia_main_window / main_window 等，含 THRESHOLD/ZFACTOR/autosave/ROI/sidecar 类消息）。pristine-master 对照（`git archive origin/master` + 同一 checker）失败集与本 track 工作树完全一致 → 零归因本 track； .ts 不在写范围、引入文件不在 43 条清单内 → 不处理，留待上游 .ts 同步 track（详见 R10 收尾节）。
- (P0 findings, if any, also flagged in PR_BODY.md)

## not-executed 声明

- (none yet)

## R10 收尾验证（最终 rebase 之后）

**最终 rebase**：R10 期间 origin/master 前移一个提交（#3035 `fix(python): re-arm the stdout
drain without UniqueConnection on a lambda`，只触及 `src/python/isolated/python_worker_process.{cpp,h}`，
与本 track 零文件交集）。`git rebase origin/master` → **13 个提交重放，0 冲突**
（rebase rc=0）。最终基线 `origin/master = f4ac91982b`，分支 HEAD = `6f9b2710a4`。
此前在旧基线 73f9e7d489 上做过一轮同构收尾验证（全绿），下表数字为**最终 rebase 之后**重做的权威记录。

### 最终 rebase 之后的逐目标显式构建（gate 3 + gate 7 "逐个显式构建"）

```
cmake --build --preset linux-dev --target test_c1_w3 test_c1a_w3 test_c1b_w3 test_c2_w3 \
  test_c3_w3 test_output_committer test_fused_chain test_provider_http test_device_planner \
  test_detection_nms_10 test_r15_C_detection_decode test_preflight test_cli_batch_manifest \
  test_schema_validator test_harness_error
→ 退出码 0（54 步）
```

### gate 2 —— 证据正则先验匹配 + 运行

* `ctest -N -R 'X-|EN-05-|EN-14-'` → **Total Tests: 42** = fixed(11) + already-fixed(31) = 42 ✓
* `ctest -R 'X-|EN-05-|EN-14-' -j1` → **100% tests passed out of 42**，rc=0
* 评审 #3 复核实测注记（22 目标全部构建后）：同一命令现在打印 **44** —— 多出的 2 个是
  origin/master 既有 `test_app_swarm_w4_21` 用例（`[X-UI-02-F03]`/`[X-UI-02-F04]`）被松散的
  `'X-'` 前缀巧合命中，非本 track 条目；阈值判据（≥ fixed+already-fixed = 42）不受影响。

**修复前：失败（断言原文）→ 修复后：通过 —— 4 项补全（评审 #3 P2-3）**：

* X-EN-01-F01（test_c1b_w3.cpp:176，source contract）：修复前 `CHECK( text.find(
  "failMorphology(\n      ErrorCode::InvalidInputData,\n      \"raster width \"" )
  != std::string::npos )` 展开 **false**（预算分支为裸 `throw RSOperatorError`，BASELINE 行 6）
  → 修复后 **true**（拒绝经 failMorphology 清理 `.morph~` 与句柄）。
* X-EN-05-F01（test_c2_w3.cpp:394）：修复前 `CHECK( delivered );`（原文行内注释
  `// pre-fix: the dead center's listener consumed the record`）展开 **false**——shutdown 后
  迟到记录投递进已析构中心的旧 listener 槽 → 修复后 **true**（撤下后新装测试 listener 收到）。
* X-EN-05-F02/X-UI-07-F04（test_c1a_w3.cpp:264-276，source contract）：修复前
  `CHECK_THAT( text, ContainsSubstring( "if ( waitForBoundedProbesDrained( 30000 ) )…" ) )`
  与 `ContainsSubstring( "const bool unloadOk = probesDrainedForRevoke && registry.unload( pluginId );" )`
  展开 **false**（两处 unload 直连 `registry.unload`、无排水门）→ 修复后 **true**。
* EN-14-F03（test_provider_http.cpp:679）：修复前 `CHECK( inferOk );`（原文行内注释
  `// pre-fix: budget wrapped to ~2 s → 2.5 s response timed out`）展开 **false**——INT_MAX
  预算被 int 溢出坍缩为 ~2 s，2.5 s 延时响应到不了 → 修复后 **true**（预算 ~24.8 天，响应到达）。

### gate 3 —— 新增/修改测试目标逐一（最终 rebase 之后）

| 目标 | `ctest -N -R '<目标>::'` | 运行 | rc |
|------|--------------------------|------|----|
| test_c1_w3 | 2 | 100% tests passed out of 2 | 0 |
| test_c1a_w3 | 21 | 100% tests passed out of 21 | 0 |
| test_c1b_w3 | 4 | 100% tests passed out of 4 | 0 |
| test_c2_w3 | 7 | 100% tests passed out of 7 | 0 |
| test_c3_w3 | 4 | 100% tests passed out of 4 | 0 |

修改的既有目标（新用例随目标全套复跑，见下表）：test_cli_batch_manifest（N=13）、
test_harness_error（无前缀目标，直跑 58 assertions / 7 cases）、test_provider_http（66 / 10）。

### gate 5 —— BASELINE 测试落点表全部目标复跑（最终 rebase 之后）

| BASELINE 落点行 | 具体目标 | 复跑方式 | rc | 结果 |
|------------------|----------|----------|----|------|
| output_committer.cpp | test_output_committer | 直跑二进制 | 0 | All tests passed (131 assertions in 15 test cases) |
| algorithm_preflight.cpp | test_preflight | `ctest -R '^test_preflight::'`（N=11） | 0 | 100% out of 11 |
| algorithm_preflight.cpp | test_agent_golden_workflow | 直跑（先构建 rc=0） | 0 | All tests passed (26 assertions in 1 test case) |
| fused_chain.cpp | test_fused_chain | 直跑 | 0 | All tests passed (66 assertions in 4 test cases) |
| tile_inference_engine.cpp | test_r14_B_tile_engine（morphology 行具名落点；BASELINE 行的 "test_operators_swarm*" 语义由本目标承载 morphology 重算与预算分支） | 直跑（先构建 rc=0） | 0 | All tests passed (20695 assertions in 4 test cases) |
| cli_commands.cpp | test_cli_commands_json（R4 盘点的具名目标） | 直跑 | 0 | All tests passed (83 assertions in 12 test cases) |
| device_planner.cpp | test_device_planner | 直跑 | 0 | All tests passed (87 assertions in 11 test cases) |
| device_planner.cpp | test_r15_C_chunk_admission | 直跑（先构建 rc=0） | 0 | All tests passed (35 assertions in 5 test cases) |
| http_provider.cpp | test_provider_http | 直跑 | 0 | All tests passed (66 assertions in 10 test cases) |
| http_provider.cpp | test_r14_B_runtime_providers | 直跑 + `SICNU_SOURCE_DIR=<worktree>`（ctest 注入的夹具根；直跑需显式提供，首次 rc=42 纯属夹具路径缺失） | 0 | All tests passed (18 assertions in 5 test cases) |
| detection_postprocess.cpp | test_detection_nms_10 | 直跑 | 0 | All tests passed (18 assertions in 5 test cases) |
| detection_postprocess.cpp | test_r15_C_detection_decode | 直跑 | 0 | All tests passed (12 assertions in 5 test cases) |

**基线已红用例归属**：Phase 0 基线定向运行无已红用例（BASELINE.md 落点表 "基线定向结果"
列仅记录轮次归属）；本次收尾复跑 0 个失败用例 → 不多于基线 ✓。

### gate 4 —— 不越界（对最终基线 f4ac91982b）

```
git diff --name-only origin/master -- src | grep -vE '^src/(processing|operators|cli|teaching_admin|faultlab)/' \
  | grep -v '^src/agent/spatial_tools/notifications_tool.cpp$'   → (空输出)
git diff --name-only origin/master -- .github                    → (空输出)
```

排查注记：R10 首次核对时 diff 曾出现 `src/python/isolated/python_worker_process.{cpp,h}`，
确认为 master 前移（#3035）的 upstream 侧差异——`git log origin/master..HEAD -- src/python/` 为空、
工作树对该路径干净，非本 track 改动；rebase 后消失。

### gate 7 —— changed-file 全集与 OWNED_BY_OPEN_PR 无交集

`git diff --name-only origin/master` 全集（26 个路径）：`.gitignore`、
`docs/development/master-residuals.md`、`.planning/p2p3-inline-c-xcut-and-processing-202612/{BASELINE,DECISIONS,EVIDENCE,GOAL,PLAN,PR_BODY}.md`、
`src/cli/cli_commands.cpp`、`src/operators/runtime/{detection_postprocess,device_planner,http_provider,tile_inference_engine}.cpp`、
`src/processing/framework/{algorithm_preflight,fused_chain,output_committer,task_center}.cpp`、
`tests/CMakeLists.txt`、`tests/test_{c1,c1a,c1b,c2,c3}_w3.cpp`、
`tests/test_{cli_batch_manifest,harness_error,provider_http}.cpp`。
OWNED_BY_OPEN_PR 表为空（0 条）→ 交集为空 ✓。

### 存在性断言（goal-template "存在性断言" 节两条命令，最终 rebase 之后）

* 断言 1（`.agents/skills/**/SKILL.md` 引用存在性）：输出为空 → 通过
* 断言 2（`docs/agents/*.md` / `review/*` / `.planning/*/[A-Z_]*.md` 引用存在性）：输出为空 → 通过

### local-gate --fast（gate 7）—— 结果与两次失败的归因

第一次运行（最终基线上，全部 107 个匹配目标就绪前）：**rc=1，两个子步失败**。逐项归因：

1. **ctest 子步 FAIL** —— 18 个 `_NOT_BUILT` 占位测试（ctest 对 Not Run 返回非零）。
   来源：门禁的 pin-impact 检查器把被本 track 改动文件 pin 住的 swarm 目标拉进 `-R` 正则
   （如 `test_mixed_swarm_w4_40` pin `tile_inference_engine.cpp`、`test_processing_w2_r11`
   pin `output_committer.cpp`），而 `--fast` 默认只构建 run-history 家族 + CLI + MCP host。
   `scripts/local-gate.sh` :187 的门禁自述教义即补救方式："fail closed: build them, then rerun"。
   → **构建全部 22 个目标**（4 个 BASELINE 落点 + 18 个 NOT_BUILT：`cmake --build --preset
   linux-dev --target …`，退出码 0，132 步）后重跑。
2. **translations 子步 FAIL** —— 14 条 "new untranslated message (missing from tracked .ts)"。
   **零归因本 track 的双重证明**：
   * 8 条代表性字符串 `git log -S` / `git grep` 核对：全部位于本 track 未触碰的文件
     （`src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp`、`src/app/widgets/roi_statistics_widget.cpp`、
     `src/app/obia/rs_obia_main_window.cpp`、`src/app/main_window.cpp` 等），且
     `git diff origin/master -- src | grep '<这些串>'` → 0 命中（本 track 无任何 tr() 新增）；
   * **pristine master 对照**：`git archive origin/master` 解包到 /tmp 后运行同一
     `python3 scripts/check_translation_freshness.py --repo-root .` → **rc=1，同样的
     14 条失败**（失败集与本 track 工作树完全一致）。
   → 结论：`resources/translations/sicnu_zh_CN.ts` 相对 master 源文件的滞后是 **master 侧
   既有缺陷**（上游 wave-2 之后又合入了带新 tr() 的文件而未更 .ts，#3020 的复发）。
   修复需更新 `resources/translations/**`（本 track 写范围之外；引入文件也不在本 track
   43 条清单内，"清单之外的条目（即使同文件）不处理"）。**本 track 无可行动修复面。**

第二次运行（22 个目标就绪后）：**configure PASS · build PASS · ctest PASS · node PASS ·
words PASS · github PASS · translations FAIL（同上，master 侧既有）→ rc=1，
`failed steps: translations`**。ctest 子步：pin-impact 展开后匹配 323 个测试，
`100% tests passed out of 323`（/tmp/local-gate-2265964-ctest.log）——18 个 NOT_BUILT
占位已全部消除。**gate-7 字面退出码 0 因 translations 子步不可达，该子步的失败已被
pristine-master 对照证明与本 track 零相关、且修复面在写范围之外**（详见上文双重证明
与 DECISIONS D8）。

### 其余机械核验

* gate 1：PR_BODY 处置表 43 行 / 43 个编号；与 GOAL 三表编号集合逐一对应
  （唯一差集 `X-BUILD-01-F06` = GOAL 明文的清单外项，记入 OUT_OF_SCOPE）；
  状态计数 fixed 11 + already-fixed 31 + not-reproduced 1 = 43；deferred-* + needs-product-track = 0 ≤ 6。
* gate 6：本文件无全量快速套件脚本（名称按 `run_fast_`+`suite` 拆写，避免自引用使命令计数非零）的调用记录；对本文重跑裸 `grep -c` = 0。
* gate 9：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → 0。
* DECISIONS.md：D1–D8 全部在案（D8 为本次 R10 补记）。

**D8（R10 补记，DECISIONS.md 同步）**：① origin/master 在收尾期前移 → 选择"再 rebase 一次
使 gate-4/7 字面通过，重做全部收尾证据"，理由：gate-3/4/5 均以"最终 rebase 之后"为限定词，
rebase 成本（ccache 命中，54 步 + 复跑约 6 分钟）远小于解释成本。② local-gate 两次子步
失败的处置：ctest 侧按门禁自身教义构建缺失目标后重跑；translations 侧以 pristine-master
对照证明既有性，不越写范围修 .ts，如实记录 rc 与归因。

### 复核跟进（Phase 6，评审 #1/#3 的 P2 修正）

* **EN-05-F04 位置列订正（评审 #1 P2）**：三处文档（PR_BODY / BASELINE /
  master-residuals wave-3）的位置列由 `src/operators/algorithms/terrain_analysis.cpp:818-842`
  订正为 `src/processing/algorithms/terrain_analysis.cpp:817-842`（GOAL C2 表原本即正确；
  防护与 test_c2_w3::EN-05-F04 用例不受影响）。
* **P2-6 风格澄清**：`algorithm_preflight.cpp` span lambda 删除 `const int bits = k;`
  冗余拷贝（直接用 `k`，消除与 float 位模式 "bits" 的名义冲突）；`detection_postprocess.cpp`
  的 `-0.0f` 归一改写为 `v = +0.0f;` 并注明"赋值非空操作：修正符号位"。
  随后重建受影响 6 目标（rc=0）并复跑全绿：test_c2_w3 7/7、test_c3_w3 4/4、
  test_preflight 11/11、test_agent_golden_workflow 26/1、test_detection_nms_10 18/5、
  test_r15_C_detection_decode 12/5。
* **P2-1/P2-2/P2-5**：gate-6 自引用改写（见上）、gate-2 44 实测注记（见 gate-2 节）、
  changed-file 计数 27→26（本节上方 gate-7）。
