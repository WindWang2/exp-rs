# REVIEW_LOG — foundation-fast-suite-last-mile-202612

格式：每份审查一节，逐条 `| ID | 级别 | 位置 | 发现 | 处置 | 状态 |`。Completion gate 8 要求 **未处置的 P0/P1 = 0**（`grep -cE '\| P0 \||\| P1 \|.*open' 本文件` → 0）：发现列保留原始级别叙述；处置后级别列只写 `P2`/`P3`/`信息`（P0/P1 发现若存在并以 fixed 收口，级别列写 `P1 → fixed`，不计 open）。三份审查均为只读子代理（无写权限、无子代理、无构建），主代理承担全部修复。

## 审查 #1 · 基线独立复核（子代理，只读；D-12 调整后的职责）

- **执行**：HEAD 由 `df34dd7f7a` 移至 `e5829166bd` 期间；45 次工具调用；独立复算 meta↔log（67 块）、never-ran/leak、attempt-2 失效模拟、source-pin 提交先后、台账 7 行、`.github` 零差、`local-gate.sh` 零触碰；交叉验证 `/tmp` 原始件。
- **结论**：**无 P0/P1**；全部承重数字（13258/13201/17/40/0；0 错位 0 缺失；never-ran 0 / leak 0；14/48/34/00–41 拼接）独立复现一致。P3 ×5、信息 ×4，均为取证文字/数字精度。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 1-a | P3 | EVIDENCE L39、D-9 | 错位条数记 4667，复算 4693（差 26 = attempt-2[42–66] 的 Failed 9 + Skipped 17，原计数只覆盖 Passed 行） | 改为 4693 并注明来由（与本 track 比对脚本早期同一正则缺陷） | fixed |
| 1-b | P3 | D-10、BASELINE §2 行 15 | "#3002 删除 `test_verify_forwarding_removed`" 方向反了——`2941ef0cf2` 是**新增**；lost = base − head，旧基点缺它才报红 | 三处改写方向；closed-as-passing 结论不变 | fixed |
| 1-c | P3 | EVIDENCE attempt-1 | 记 "01:34"，早于构建结束（01:37:53），不可能；实为 01:38:07–01:40:21 | 按文件 birth 修正时间；因果链（夹具实验 01:39:00–54 落在窗口内）成立 | fixed |
| 1-d | P3 | BASELINE §3.3、D-5 | source-pin #2 测试侧引入写成 `0aa7f5f425`（12-24）；实为随文件创建于 `80ee411448`（12-09），相距 18 天非 3 天 | 三处改写；"源侧后改"结论不变 | fixed |
| 1-e | P3 | D-10、BASELINE §2 L74 | "未触碰任何被钉文件"过强：#3002 改了范围外红的 `main.cpp`/`geometric_transform.cpp`/`test_preflight.cpp` 的 include 行（未触 needle） | 措辞改为"本 track 清单 7 条的被钉文件 diff 为空；范围外红的被钉文件仅 include 路径调整" | fixed |
| 1-f | 信息 | BASELINE §2 L48 | `test_name_coverage`/`ctest_index_coverage`=True 不构成有效性证据（attempt-2 亦 True；脚本不比日志） | BASELINE/EVIDENCE 加注 | 信息 |
| 1-g | 信息 | EVIDENCE L47/L53 | 泄漏子计数：`test_python_agent_mvp` ×9 非 ×10、"whittaker 等"6 条非 7；L53 边界应为 idx < 8609 | 已改正 | 信息 |
| 1-h | 信息 | 现注册表 | 现为 13259（R1 −1、R3 改名、#3002 +2）——与基线差 4 处，全为基线后变更 | R8 收尾全量以 13259 为预期人口 | 信息 |

## 审查 #2 · 内循环对抗审查（子代理，只读，Phase 6）

- **执行**：HEAD `df34dd7f7a`；51 次工具调用；逐项走查 A–H（source-pin ×2、自测夹具逐节、LABELS、棘轮、find_lupdate 四路径、ci_gate_scripts、翻译零差）。
- **结论**：**P0 = 0，P1 = 0**；P2 ×2、P3 ×6、信息 ×3。
- **实证面（已查无发现）**：`scripts/local-gate.sh` blob 两侧相同（diff 0 字节），fail-closed 未弱化；自测 20 条断言行与 origin/master 逐字相同，仅 +10 行夹具；§1–§5c 逐节期望/实测退出码一致；`test_github_zero_diff_fails_closed_without_origin_master` 逐字未改；`resources/translations` 零差。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 2-A1 | P2 | `tests/test_app_swarm_w4_21.cpp` | 新 oracle 对**极性反转**盲：辅助函数暗/亮分支对调后全部 needle 仍命中（模拟证实 PASS） | 改钉每个辅助函数的**完整三元组**（4 针）；突变测试 M1：对调 `llmStatusOk` → FAIL（9/10） | fixed（`e5829166bd`） |
| 2-A2 | P2 | 同上 + `src/app/design_tokens.h` | 令牌侧"任意位置存在"钉对共享三元组失效：仅改 `Dark::ok` 不转红（`0x3D,0xCF,0x6A` 同时是 `Dark::accentHover`）；注释"either side alone"过度声称 | 令牌侧改钉**带名字的行**（对齐无关的 `namespace <ns> {` → `QColor <name>` 同行查找）；注释改为准确表述。突变 M2：仅改 `Dark::ok` → FAIL 且 INFO 点名 `Dark::ok`（27/28）；对照 M3：仅改 `Dark::accentHover` → PASS（无误报） | fixed（`e5829166bd`） |
| 2-B | P3 | `tests/test_mixed_swarm_w4_34.cpp` | 新 needle 未钉数据源与空文本早返回 | 补针 `property( "_qgs_expression" ).toString().trimmed()`；突变 M4：回退常真桩 → FAIL（7/8） | fixed（`e5829166bd`） |
| 2-F1 | P3 | `scripts/check_translation_freshness.py` | 裸名 `$LUPDATE`（PATH 可解析）修复前经 subprocess 可用，修复后 `is_file()` 为假 → exit 2 不回退 | `is_file() or shutil.which()`；实测裸名 → 0 PASS、dangling → 2、`--selftest` PASS | fixed（`e5829166bd`） |
| 2-F2 | P3 | 门禁层语义 | dangling `$LUPDATE` 由 checker exit 1（traceback）→ 门禁 FAIL，变为 exit 2 → `translations: not-executed`（非严格 0 / `--strict` 1） | GOAL 写范围预授权的有意修正（Autonomy default 2："补存在性检查并映射为 exit 2"），与 checker 文档契约一致；PR_BODY 明示 | justified |
| 2-F3 | P3 | `scripts/local-gate.sh:277` | 注释仍写 "no existence check"（现已过期） | 该文件本 track **零触碰**（对抗审查点名的不得修改项；注释级、零行为）；记 PR_BODY 范围外 | justified |
| 2-C1 | P3 | `tests/test_local_gate_semantics.sh` | 夹具 commit 未禁 `commit.gpgsign`——宿主全局开签名时 commit 失败 → §1 红 | 两次 `git -c` 均加 `-c commit.gpgsign=false`；直跑 20/20 | fixed（`e5829166bd`） |
| 2-C2 | P3 | 同上 §3c | 称"沙箱无 `.ts`，checker 在 `:547` 即返回 2，broken-wrapper 从未执行" | **不成立**：§3c 以 `$GATE` 在真仓库（`cd "$REPO_ROOT"`）运行，`.ts` 存在。实证：`LUPDATE=<broken-wrapper> bash scripts/local-gate.sh --fast --skip …github` 输出 `not-executed: checker environment error (exit 2); tail: broken wrapper` → wrapper **确已执行** | justified（审查者误读；实证反驳） |
| 2-G | P3 | `tests/test_ci_gate_scripts.py` | `assertNotIn("model-runtime-lifecycle: not-executed")` 为空断言（门禁任何分支不打印该串） | 改为拒绝现行两种措辞 `not-executed: model-runtime-lifecycle` 与 `model-runtime-lifecycle: FAIL`；13/13 | fixed（`e5829166bd`） |
| 2-C3 | P3 | 同上 §1 | 未显式断言 `github: PASS`（exit 0 已蕴含） | 加一行 `grep -q "github: PASS"`；自测 19 → **20** 检查 | fixed（`e5829166bd`） |
| 2-I1 | 信息 | LABELS | 自测实测 2 s，TIMEOUT 降到 <300 可同时满足 w6b_55 并留在 fast；GOAL 明文要求 SLOW | GOAL 指令照办（D-7）；观察交 GOAL 作者 | 信息 |
| 2-I2 | 信息 | EVIDENCE | `check_theme_scaling_bypass.py` 不读 `sys.argv`，`--baseline` 参数为无害 no-op | 直跑命令改为无参形式记录 | 信息 |

## 审查 #3 · Standards / Spec 合规审查（子代理，只读，Phase 6）

- **执行**：HEAD `df34dd7f7a`；40 次工具调用；DUTY A（AGENTS.md §3 四准则）/ B（Completion gate 1–9 逐条）/ C（Write scope）/ D（提交卫生）。
- **结论**：**P0 = 0，P1 = 0**；P2 ×1、P3 ×5、信息 ×2。

| ID | 级别 | 位置 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 3-B4 | P2 | `docs/development/master-residuals.md` GOAL 02 节 | 「范围外新红」子表无状态列，9 行语义上即 open；gate 4 "每条状态均在集合内"仅词法成立 | 子表补「状态」列：9 行 `deferred-owned-by-<owner>`（归属 = 被钉源/引入提交所在子系统；当前无活跃 track，已在 PR_BODY「未通过」表列为待分诊），`r23_e` 保持 `closed-as-passing`；"未处置"措辞改为"已登记归属、未在本 track 修复"；D-13 记录 | fixed |
| 3-A1 | P3 | DECISIONS / BASELINE | 两个静默选择：(a) 台账纳入范围外项；(b) BASELINE 的 `fixed-baseline` 在台账被归一化为 `fixed-test` | 补 D-13；BASELINE 两处改为 `fixed-test（棘轮基线数据）` | fixed |
| 3-A2 | P3 | `tests/test_ci_gate_scripts.py` | 同 2-G（空断言） | 同 2-G | fixed（`e5829166bd`） |
| 3-A3 | P3 | 提交 `ea19940625` | R1 提交携带描述 R4 才引入行为的 §3c 注释（线性历史中该注释在 R1 时点为假） | 不改写历史（禁止交互式 rebase）；提交信息已自述；EVIDENCE/PR_BODY 加一句说明 | justified |
| 3-A4 | P3 | EVIDENCE R4 行 | (1) "独立重数 = 2" 缺命令 + 退出码；(2) PLAN R4 承诺的 §3c 不回归复跑未记录 | R4 行补 `python3 -I -c` 重数命令与 checker 无参直跑；审查后重跑自测 20/20 已记 | fixed |
| 3-A5 | P3 | 规划文件 | PLAN Phase 0 仍 ⏳/进行中；BASELINE §5 "结果待补"；PLAN R8.5 与 D-12 不一致；EVIDENCE:26 "R1b" 未定义 | 本提交更新（PLAN 4/5/9 ✅、R8.5 对齐 D-12；BASELINE §5 填 12185/12185；EVIDENCE R1b 改 R1） | fixed |
| 3-C | 信息 | Write scope | 清单外仅 `.gitignore`（runbook 第 2 步明令）与 `tests/test_ci_gate_scripts.py`（D-3）；`.github` 零 diff；`.gitignore` 恰 +4/-0、无冲突标记 | — | 已查无发现 |
| 3-D1 | 信息 | 历史 | rebase 后首提交 `6e074e9bdf` 的 `.gitignore:1094` 含残留 `>>>>>>>`，以 `ea12f48d1b` fix-forward 删除；merge-commit 历史下该行留在 master 历史，作为 gitignore 模式零行为影响 | D-10 已披露 | 信息 |
| 3-D2 | 信息 | 提交卫生 | R1–R5 五个提交各自独立、每个只触碰本轮文件、信息逐条描述 diff 与验证数 | — | 已查无发现 |
