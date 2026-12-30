# EVIDENCE — p2p3-inline-a-agent-app-vendored-202612

全部验收只认本地命令实际输出；不读取任何 CI / PR 检查状态。

## Phase 0

| 项 | 命令 | 结果 | 退出码 |
|---|---|---|---|
| fetch + SHA | `git fetch origin --prune; git rev-parse origin/master` | `08653f39d803257be6532d899e4bdb99562511ed`（#3019 已合入） | 0 |
| 基线增量 | `git log --oneline 8ef6a2daa..origin/master` | 11 commits（fast-suite-last-mile track + merge） | 0 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（空）→ `OWNED_BY_OPEN_PR` 表为空 | 0 |
| gh 登录态 | `gh auth status` | Logged in (WindWang2, keyring) | 0 |
| PR #3019 文件清单 | `gh pr view 3019 --json files --jq '.files[].path'` | 17 个文件（tests/gate/docs/.gitignore），与 39 个位置文件零相交 | 0 |
| PR 3006/3010/3011 文件清单 | `gh pr view <n> --json files` | 见 BASELINE.md | 0 |
| vendored 标注约定 | `gh pr diff 3006 \| grep -E '^\+' \| grep 'exp-rs'` | 无命中 → 仓库无约定 → 新增 `// exp-rs <编号>:`（D2） | 1（无命中） |
| worktree | `git worktree add ../exp-rs-p2p3-inline-a-agent-app-vendored-202612 -b zcode/p2p3-inline-a-agent-app-vendored-202612 origin/master` | HEAD → 08653f39d8 | 0 |
| 白名单 | `git check-ignore .planning/…/GOAL.md`（不带 -v） | 无输出 | 1（未被忽略） |
| configure | `cmake --preset linux-dev`（worktree 内） | Generating done；build files written | 0 |
| GOAL.md gate9 自检 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0（命中数） | — |
| 39 条定位核对 | 子代理#1（只读，Explore） | 39 文件全部存在；21 已修 / 14 在案 / 4 复核 → BASELINE.md 核对表 | — |

## 构建与资源

- 入口：`cmake --build --preset linux-dev --target <目标>`（预设内固定 `-j2`）。Linux 宿主；60s 采样器输出在 `build-resources.log`（`load=` / `rss_pct=`；阈值 load>24 或 RSS>70% 触发 `TRIGGER-DOWNJ1`）。
- 资源日志统计（175 个 60s 样本）：load 均值 8、最大 20（阈值 24，未触发）；RSS 均值 23%。
- **偏差（如实记录）**：10:56–11:02 出现 7 个 `TRIGGER-DOWNJ1` 采样（RSS 72%→82%，load 4–6）。归属：宿主级内存来自兄弟 track 的进程（`ps --sort=-rss`：`python3 -B` 27.3 GB RSS + 其 `ctest -R ^build` / `cmake --build`），非本 track 的构建；但规则按宿主水位计，而本 track 在该窗口内的 R11 增量构建仍使用预设的 `-j2`（记录器只记录、不动作）。处置：此后本 track 的构建在 RSS>70% 时一律 `-j1`——`local-gate.sh` 启动时读取 RSS 自动选择（当时 81% → `-j1`），直接构建显式加 `-- -j1`。不重做已成功的构建（输出不变，只会再占用共享宿主）。
- 磁盘：两次 `ENOSPC`（`设备上没有空间`）均为共享宿主瞬时打满——`df -h /home` 事后显示 602–603 G 可用，`fallocate -l 1G` 探针成功；处置 = 重试（ninja 增量续跑）。
- 2026-12-30 宿主重启一次（`uptime` → up 15 min），中断了受影响目标的收口构建；重启后增量续跑。

| 步 | 目标 | 结果 | 退出码 | 处置 |
|---|---|---|---|---|
| B1 | test_a1_w2（冷构建树首编） | `ar: unable to copy file 'src/experiment/libsicnu_experiment.a'; reason: 设备上没有空间` @3375/3933 | 1（管道尾 `tail` 曾误报 0，已改为日志 + `CMAKE-EXIT` 行） | 重试 |
| B2 | test_a1_w2 | `feature.cpp:2594: error: 返回语句不带返回值`（守卫写成 `return;`，函数返回 vector） | 1 | 改 `return {};` |
| B3 | test_a1_w2 | `test_a1_w2.cpp:253: 'SpectralInspectTool' 不是 'sicnu::agent::spatial_tools' 的成员` | 1 | 改 `exp_agent::SpectralInspectTool` |
| B4 | test_a1_w2 | 通过 | 0 | — |
| B5 | test_a2_w2 test_a3_w2 | `crash_record.cpp:328: ambiguous overload for 'operator[]'`（jsoncpp 对 `size_t` 歧义） | 1 | `static_cast<Json::ArrayIndex>` |
| B6 | test_a2_w2 test_a3_w2 | `test_a2_w2.cpp:42: 'CMAKE_SOURCE_DIR' 在此作用域中尚未声明` | 1 | 注册块补 `target_compile_definitions` |
| B7 | test_a2_w2 test_a3_w2 | ENOSPC（`echo: write error`） | 1 | 重试 |
| B8 | test_a2_w2 test_a3_w2 | 通过 | 0 | — |
| B9 | test_a3_w2（qgis.h 改动后 1061 步重编） | 通过 | 0 | — |
| B10 | 10 个受影响既有目标 | ENOSPC（`qgsprocessingwidgetwrapperimpl.cpp.o: 设备上没有空间`）→ 重试循环 → 宿主重启中断 | — | 重启后续跑 |
| B11 | 同上（重启后） | `1009/1009` 通过，`ATTEMPT:1 EXIT:0` | 0 | — |
| B12 | 14 个相关目标（复审修正后增量） | `test_a1_w2.cpp:370: 'readSource' 在此作用域中尚未声明`（重写的 F06 用例使用了定义在其后的助手） | 1 | 助手前移 |
| B13 | 同上 | 22 步通过，`ATTEMPT:1 EXIT:0 10:47:56` | 0 | — |
| B14 | 同上（审查修复 F1–F6 后增量） | `ATTEMPT:1 EXIT:0 10:58:44` | 0 | — |
| B15 | test_a2_w2（F03 钉 needle 空格风格） | 通过 | 0 | — |

## 内循环轮次表

| 轮 | 条目 | 处置 | 用例 / 证据 | ctest（先 `-N` 记匹配数） | commit |
|---|---|---|---|---|---|
| R1 | AG3-01-F05 / F06 / AG3-02-F02 / F03 | fixed / already-fixed ×3 | `test_a1_w2::AG3-01-F05`（行为级）、`::AG3-01-F06`（行为级）、`::AG3-02-F02`（源契约）、`::AG3-02-F03`（行为级） | 见 R3 合并行 | 520b18dce1 |
| R2 | AG3-02-F04 / F05 / F12 / F10 | already-fixed ×3 + **fixed**（F12 ANY-of） | `::AG3-02-F04`、`::AG3-02-F05`（行为级，GDAL 栅格）、`::AG3-02-F12`（行为级，单调性）、`::AG3-02-F10`（行为级，nonce 必异） | 见 R3 合并行 | 520b18dce1 |
| R3 | AG3-02-F06 / F07 / F08 / F09 | **fixed**（F06）/ already-fixed ×3 | `::AG3-02-F06`（源契约，复审后重写：精确集合 + 异常对等 + 析构排空）、`::AG3-02-F07/08/09`（源契约） | `ctest -N -R 'test_a1_w2'` → **12**；首跑 10/12（两处**测试自身缺陷**：F03 未注册 GDAL 驱动→IO_ERROR 先于 fields 校验；F10 校验时钟 1300000 超过 token 过期点 1294567）→ 修测试 → `100% tests passed, 12/12` | 520b18dce1 |
| R4 | UI3-02-F15 / F16 / F05 / F06 | fixed ×3 + already-fixed | `test_a2_w2::UI3-02-F15`（行为级：片段 <32 KiB 且可解析、保留最新）、`::UI3-02-F16`、`::UI3-02-F05`、`::UI3-02-F06`（源契约） | 见 R6 合并行 | 85a7fc7e68 |
| R5 | UI3-02-F09 / F12 / F13 / F17 | already-fixed ×2 + fixed（F12）+ needs-product-track（F13，D9） | `::UI3-02-F09`、`::UI3-02-F12`（源契约）、`::UI3-02-F17` | 见 R6 合并行 | 85a7fc7e68 |
| R6 | UI3-03-F02 / F03 / F04 / F05 / F06 | fixed ×4 + wontfix-with-reason（F04，D10） | `::UI3-03-F02/F03/F05/F06`（源契约钉） | `ctest -N -R 'test_a2_w2\|test_a3_w2'` → **25**；首跑 20/25 → 见 R7 说明 | 85a7fc7e68 |
| R7 | VD-01-F01 / F02 / VD-04-F01 / F02 | fixed ×2（F01 空几何守卫；**F02 改判 fixed**，D14）+ already-fixed ×2 | `test_a3_w2::VD-01-F01`（源契约）、`::VD-01-F02`（行为级）、`::VD-04-F01`（行为级）、`::VD-04-F02`（行为级：INT_MIN 精度无 "nan"、-2→"100"） | 首跑 5 失败：① `VD-04-F02` **在 HEAD 复现 "nan"** → 真修 `src/core/qgis.h`；②–⑤ 测试钉断言缺陷（F02 负断言 needle、F03 swipe 紧凑括号、F04 取到 connect() 行、VD-09-F04 needle 拼写）→ 修后 24/25 → VD-05-F04 needle 改为定义形态 → `100% tests passed, 25/25` | 4f45133f6d |
| R8 | VD-02-F01 / F02 / F03 / VD-09-F07 | already-fixed ×4 | `test_a3_w2::VD-02-F01/F02/F03`、`::VD-09-F07`（源契约） | 同 R7 | 4f45133f6d |
| R9 | VD-09-F04 / F08 / VD-10-F05 / VD-05-F03 + F04 | already-fixed ×5（F03：D13） | `::VD-09-F04`、`::VD-09-F08`、`::VD-10-F05`、`::VD-05-F03`、`::VD-05-F04`（源契约） | 同 R7 | 4f45133f6d |
| R10 | 台账 + 复核 | `docs/development/master-residuals.md` 39 行；PR_BODY 39 行；#13（UI3-02-F05）复核→already-fixed；#33（VD-05-F03）复核→already-fixed（D13） | — | — | 4f45133f6d |
| R11（重启后复审） | AG3-02-F06 自查回归 ×2 + F15 措辞 | 修正：worker 异常对等 + 析构排空 + `asset:export` 排除（D15/D16）；F15 注释"丢最新"→"丢最旧"（D17） | `test_a1_w2::AG3-02-F06` 重写；`test_a2_w2::UI3-02-F15` 加保留最新断言 | 见收口节（增量重编 + 重跑） | （待提交） |

### Gate 2 证据正则（新套件）

- `ctest -N -R 'AG3-|UI3-|VD-'` → **Total Tests: 37**（R11 重写 F06 钉后数量不变）。
- `QT_QPA_PLATFORM=offscreen ctest -R 'AG3-|UI3-|VD-' -j1` → `100% tests passed out of 37`。
- fixed 行数 = **13** ≤ 37；每个 fixed 条目各有 ≥1 个用例名含编号的行为级或源契约用例（清单见 PR_BODY 表"说明 / 证据"列）。

## Phase 5 收口（受影响既有目标复跑 + 门禁）

全部在审查修复（F1–F6）之后的代码上运行；`QT_QPA_PLATFORM=offscreen`、`-j1`。

| 组 | 先验匹配 | 运行结果 | 退出码 |
|---|---|---|---|
| 新套件 `ctest -N -R 'AG3-\|UI3-\|VD-'` | **Total Tests: 37** | `100% tests passed out of 37` | 0 |
| 带前缀既有目标 `ctest -N -R '^test_crash_record::\|^test_recovery_dialog::\|^test_r14_D_vector_edit_honesty::\|^test_core_swarm_w5_01::\|^test_core_swarm_w5_09::\|^test_georef_dual_window_workbench'` | **Total Tests: 95**（5 + 8 + 24 + 45 + 6 + 7） | `100% tests passed out of 95` | 0 |

**无前缀二进制（直接运行）**：`test_tool_shortlist`、`test_agent_tool_catalog`、`test_agent_tool_host`、`test_roi_statistics_widget`、`test_georef_dual_window` 以 `DISCOVERY_MODE PRE_TEST` 且无 `TEST_PREFIX` 注册，用例名不含二进制名——`ctest -N -R '^<名>::'` 与 `-R '<名>'` 均为 0，**不构成 ctest 证据**，故按上一批 vendored PR 的做法直接运行二进制：

| 二进制 | 结果 | 退出码 |
|---|---|---|
| test_tool_shortlist | `All tests passed (48 assertions in 7 test cases)` | 0 |
| test_agent_tool_catalog | `All tests passed (5450 assertions in 10 test cases)` | 0 |
| test_agent_tool_host | `All tests passed (410 assertions in 11 test cases)` | 0 |
| test_roi_statistics_widget | `All tests passed (29 assertions in 1 test case)` | 0 |
| test_georef_dual_window | `All tests passed (76 assertions in 6 test cases)` | 0 |

基线红（非本 track）：`python3 scripts/audit_i18n_strings.py --files tests/fixtures/i18n_audit_files.txt --gate tests/fixtures/i18n_string_baseline.json --selftest` → `SELFTEST PASS` + `GATE FAIL: nonui_zh[src/processing/algorithms/band_tools.cpp]=23 > file cap 20`，exit 1。归属 processing/i18n（GOAL 02 台账已登记为 `deferred-owned-by-processing-i18n`）；`git diff --quiet origin/master -- src/processing/algorithms/band_tools.cpp tests/fixtures/i18n_string_baseline.json tests/fixtures/i18n_audit_files.txt` → 无差异。该用例不在 `local-gate --fast` 的默认测试集内。

翻译新鲜度（`local-gate` 第 5 步的同一命令）：`python3 scripts/check_translation_freshness.py --repo-root .` → `FRESHNESS GATE: PASS (unfinished=0<= 0, new messages=0)`，tracked 24754 = regenerated 24754，`I18N-EXIT:0`（D18 之前曾为 FAIL 24754→24757，恰为本 track 初版 3 条新 `tr()`）。

`local-gate --fast`：（待回填）

## Phase 6 复核

| 审查 | 执行者 | 结论 | 处置 |
|---|---|---|---|
| Review 1 · Phase 0 基线审计 | 子代理 #1（Explore，只读） | 39 位置全部存在；21 已修 / 14 在案 / 4 复核；1 处读码误判（VD-04-F02）被行为级钉住推翻 | 决定了 fixed 13 / already-fixed 24 的分布 |
| Review 2 · 对抗审查 | 子代理 #2（Explore，只读） | **P0=0 · P1=0 · P2=1 · P3=5**；五项职责逐项核验全部 OK | F1–F6 全部 fixed（见 REVIEW_LOG.md）；修复后重编重跑：37/37、95/95、直跑 35 用例 |
| 主代理内联自查 | 主代理 | F06 两处回归风险（异常逃逸、asset:export 线程亲和）+ 析构排空、F15 注释措辞、翻译门禁 | D15–D18 |
| Review 3 · Standards / Spec | 子代理 #3（只读） | （待填） | |

Gate 8 正则：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → （待填）。

## OUT_OF_SCOPE

- `src/core/proj/qgscoordinatereferencesystem.cpp` 三处 `PJ_TYPE_DERIVED_PROJECTED_CRS` 均已在 `PROJ_VERSION ≥ 9.2` 条件内（#2858 前序批次）；本 track 零触碰。
- 构建期间观察到的非本 track 现象：共享宿主多次瞬时 `ENOSPC`（姊妹 worktree 各 25–29 G 构建树并行写入）；非代码缺陷，仅记录。

## 收尾

（待回填：存在性断言、local-gate --fast、rebase、push、PR URL）
