# PLAN — landing-verify-uncompiled-merges-202701

依 GOAL 的 Execution order。每轮遵守内循环协议（取批 → 构建/运行 → 归因 → 修复 → 定向复跑（先 ctest -N）→ commit → EVIDENCE 回填）。

## R0（Phase 0，本轮）
- [x] fetch + origin/master SHA + `git log 6d6d8ddb9..origin/master`
- [x] gh 登录态；开放 PR 清单（0 条）；OWNED_BY_OPEN_PR 空
- [x] #3050/#3051 文件清单、合并提交、正文全文
- [x] 规范与前序记录（PROMPT_DEFECTS Part II、goal-template、local-gate.sh 全文、PR 3025/3020/3043/3023 正文）
- [x] 映射手段现状（compile_commands.json 规则全量验证、ninja -t deps 形态、check_source_pin_impact.py 取法）
- [x] 翻译门禁现状（exit 1 / 21 问题）、lupdate 定位、.ts 体例
- [x] 分层标签普查（184 违规清单）
- [x] GOAL.md / BASELINE.md 落盘 + .gitignore 白名单 + 首次 commit
- [ ] 空构建树 configure（后台进行中，退出码回填 EVIDENCE）

## R1–R2（L1 编译验证与修复）
1. configure 完成后：由 `compile_commands.json`（file→output→目标名）+ `ninja -t deps`（头文件反向）把集合 S 映射到受影响目标集合（临时脚本先算，R6 固化为 `scripts/dev/affected_targets.py`）。
2. 集合 S 每文件 → ≥1 个编译它的目标（表格落 BASELINE.md）。
3. 分批构建（每批 ≤ 90 min，-j2，60 s 资源日志）：先库目标后测试目标；首条错误原文保存。
4. 编译错误逐条归因（#3050/#3051 引入 vs 合入前即红 vs 环境）→ 最小修复（正文意图为唯一依据）→ `blocked-by-redesign` 门槛：>60 行或 ≥8 处相互依赖。
5. 全部受影响目标构建退出码 0。

## R3–R5（L2 测试运行与裁决）
1. 受影响测试目标逐个 `ctest -N -R '<目标>::'` 记匹配数（新目标注册带 `TEST_PREFIX <目标名>::`）。
2. 定向运行（-j1, offscreen，单二进制 ≤ 15 min，超时重试一次再记 timeout）。
3. 失败处置：先父提交临时工作树 `../exp-rs-landing-base-<短哈希>` 重建同一目标复跑 → 逐字相同 = baseline-red；否则 fixed / assertion-updated（旧断言 → 新断言 → 正文依据）。
4. #3051 新用例必须编译且通过；不通过按正文语义修实现。

## R6（L3 门禁自举）
1. TDD：先写 `tests/test_affected_targets.py`（会漏的红：头文件改动、多目标源文件、脚本出错必须 FAIL）。
2. `scripts/dev/affected_targets.py`：`--since <提交>` / `--base <ref>` / `--build <dir>` / `--explain <文件>` / `--json`；改动文件取法同 check_source_pin_impact.py；compile_commands.json 缺失/不可解析 → 非 0 退出 + 原因（绝不回退默认清单）；头文件依赖查不到 → 记 unresolved 并入同名 .cpp 所属目标。
3. `local-gate.sh` 构建步：目标 = 默认消费者（常量保留）∪ 推导目标；推导失败 → 构建步 FAIL。
4. `tests/test_local_gate_semantics.sh` 扩展门禁自测。
5. 拦截实验：临时工作树 `../exp-rs-gate-probe-<短哈希>` 加编不过的测试目标，不加参数 `--fast` → 构建步 FAIL 退出非 0；移除后 → 退出 0。
6. compile_commands.json 不可读实验 → 构建步 FAIL 含原因；还原。

## R7（L4 翻译与标签）
1. `.ts`：经 `sicnu_i18n_update` 同款 lupdate 流程再生成（不手写结构）→ 只填新增条目的 zh_CN 译文（不改既有译文、不提高上限）→ checker 退出码 0。
2. 标签：184 违规登记补/改 `LABELS SLOW`（脚本化、逐行 diff 审查）→ 复查脚本 0。

## R8（补跑与台账）
超时项补跑；`docs/development/master-residuals.md` 追加处置与认证记录；`scripts/dev/README.md` 补 affected_targets.py 条目；PR_BODY.md。

## Phase 5（认证）
最终 rebase 后：全部修复所涉目标重建 + 重跑（命令与退出码落 EVIDENCE）；存在性断言两条；`bash scripts/local-gate.sh --fast` → 退出码 0。

## Phase 6（交叉复核）
3 只读子代理：#1 基线审计（复算集合 S 与目标推导、核对 baseline-red 证明）；#2 对抗审查（修复↔正文意图、断言弱化、推导漏检、FAIL-not-silent、译文不动既有）；#3 Standards/Spec（四准则 + gate 头语义 + Completion gate 逐条 + 证据正则匹配数）。→ REVIEW_LOG.md。

## Phase 7（复核修复 + Rebase + PR）
P0/P1 修复 → rebase origin/master → 存在性断言 + gate --fast → push → `gh pr create`（不合并，不读检查状态）。
