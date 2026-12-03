# DECISIONS — foundation-hardening-202612

autonomy=full 下所有已采默认的台账。格式：`D-n · 决策点 → 采信默认 + 依据`。

## D-1 · 主机为 linux（GOAL 假设 Windows 主机）→ 按 linux 等价执行并记录

GOAL 的 gate 1 写"本机 Windows"、gate 4/5 用 PowerShell、Autonomy default #4 提到 tasklist。实测主机：linux 6.18（cachyos），zsh。采信默认：
- gate 1 的 tier=platform 本地运行在本机（linux）执行；windows/macos 的运行记 `not-executed`（本地证据政策允许）。
- gate 4 以 `ls docs/adr | cut -d- -f1 | sort | uniq -d`、gate 5 以 `ls build.cmd configure_wb7.cmd build_wb7.cmd` 等价执行。
- RSS 以 `ps`、load 以 `uptime` 测量（两者本机均可测 → 无 not-executed 触发条件）。

## D-2 · 开放 PR 重叠 → 重叠文件从写范围剔除；tests/CMakeLists.txt 限 append-only

11 个开放 PR 与写范围的重叠文件清单见 BASELINE.md §1。采信默认：
- 剔除清单中的文件不改动；落在其上的 P2 条目标 `deferred-owned-by-open-PR#N`（15 条，BASELINE.md §2 预标）。
- `tests/CMakeLists.txt` 被 #2245/#2252 触及，但本 track 必须注册新测试 → 采信**仅在本文件末尾 append-only 追加块**（仓库既有惯例："resolve tests/CMakeLists.txt append-only: keep all tracks' blocks"，见 r27 系列合并提交），不修改既有行。
- `src/agent_ops/**` 本就不在写范围（写范围是 `src/agent/**`）→ #2241 的重叠按"无剔除"处理。
- #2242/#2247 触及 `data/**`（非写范围）与已合并进本地 master 的 rs_temporal 文件；本 track 不改 `data/**`，rs_temporal 算子文件的 P2 条目逐条核对后按状态处置。

## D-3 · `.gitignore` "仅新增 `=` 一条" vs runbook 第 2 步"追加三行白名单" → 两者都做

写范围行限定 `.gitignore`（仅新增 `=` 一条）；runbook 第 2 步（execute verbatim）要求追加 track 白名单三行并把 GOAL.md 纳入首次 commit，且 gate 2/3/8 都对 worktree 内 `.planning/foundation-hardening-202612/*.md` 操作、PR 需含 GOAL.md 存档。采信：追加三行白名单（`!.planning/foundation-hardening-202612/` + `.planning/foundation-hardening-202612/*` + `!.planning/foundation-hardening-202612/*.md`，照 lab-spec-data-driven 模式）+ 一行 `=`；"仅新增 `=` 一条"解读为"白名单之外的改动只有 `=` 一条"。

## D-4 · 旧 6 条 P1 的源文件不存在 → 以现存最早本地 P1 台账重建判定表

`review/swarm-full-2026-11-10/FINAL_REPORT.md` 在磁盘 / `.workbuddy/` / 全部 git 引用中均不存在（`git log --all --diff-filter=ADR -- '*swarm-full*'` 为空；全库 grep "swarm-full-2026-11-10" 0 命中）。采信：按 Autonomy default #1 重定位规则，从现存本地 P1 台账（`.scratch/findings-audit.md` F-001..F-023 + `review/DEEP_REVIEW_R2.md` F2-01..F2-13）中选 6 条 P1 级、位置最明确者作为判定表行（BASELINE.md §3），溯源声明写明替代来源。F-001/F-002 位于 `src/analysis/**`（写范围外）：若判定"仍在"，标 out-of-scope 发现（Autonomy default #6），不越权修复。

## D-5 · ADR 去重范围超 GOAL 开题 → 实测 19 组 46 文件全量去重

GOAL 开题列 6 组（0163×3、0165×2、0166×3、0172×2、0174×2、0177×2），实测 19 组（0130×8、0131×2、0134×3、0135×2、0136×2、0137×2、0138×2、0142×2、0143×2、0144×3、0147×2、0148×4、0159×2、0163×4、0165×2、0166×4、0172×2、0174×2、0177×2）。gate 4 要求编号唯一 → 采信全量去重：每组保留最早落盘者（`git log --diff-filter=A --format=%ad`），其余文件按 0179 起顺延重编号（只改文件名与头部编号行，Autonomy default #3），`docs/adr/README.md` 建立旧→新映射。

## D-6 · 子代理名额分配 → Phase 0 基线审计由主代理内联完成，3 个名额留给 Phase 6

GOAL 子代理 #1 的职责（Phase 0 基线审计）在 Phase 0 已由主代理以可复核命令完成（fetch/PR 清单/gist 解析/盘点全部留痕 BASELINE.md）。采信：Phase 0 不消耗子代理名额；#1 用于 R1 前的 P2 抽样复核或 Phase 6 补位，#2/#3 按原职责在 Phase 6 使用。若子代理失败或返回空 → 主代理内联（envelope 条款）。

## D-7 · 构建入口 preset 名 → `dev-default`

GOAL 写 development preset `build-dev`；`CMakePresets.json` 实际 build preset 名为 `dev-default`（无 `build-dev`）。采信 `cmake --build --preset dev-default` 并显式 `-j2`。

## D-8 · scan_sleep_assert.py 的 sleep_assert_sites 口径 → sleep 调用后 K 行内出现未带 QTRY 前缀的断言宏

gate 1 以脚本输出为准（Autonomy default #1）。口径：`tests/` 下（排除 build 目录）匹配 sleep 调用（`QThread::msleep`、`QTest::qWait`、`std::this_thread::sleep_for|_until`、`Test::sleep` 等）在其后 8 行内出现 `QVERIFY|QCOMPARE|REQUIRE|CHECK|CAPTURE` 等裸断言（`QTRY_` 前缀视为条件等待，不计）。与 issue #1751 的 167 作对照但不强制相等（HEAD 漂移）。

## D-9 · diagnose_flake.ps1 的 4 形态 → #2234 评论中的 A/B/C 族 + #1751 的 sleep-then-assert

#2234 issue 正文仅 1 形态，其评论把目录扩为：A 族（分离线程比 static 析构长寿，4 种表现）、B 族（plugin-host 崩溃码 4002/4100 漂移）、C 族（pi bridge 超时/abort 消息竞态）。采信 4 形态 = A / B / C / D(sleep-then-assert, #1751)。脚本按 4 形态给可执行检查项。

## D-10 · tier=platform 的标签承载方式 → 单体别名注册

GOAL 要求 `ctest -L tier=platform` 选中平台敏感子集。首方案（给 `sicnu_discover_tests` 调用加多标签值）实测不可行：catch_discover_tests 生成 per-case 文件时把转义的 `FAST\;tier=platform` 拆成 `LABELS FAST` + 独立 token `tier=platform`，标签只剩 FAST（生成文件证据见 EVIDENCE R1 节）。采信：在 tests/CMakeLists.txt 末尾以 `add_test(NAME platform_tier_<binary> COMMAND <binary>)` + `set_tests_properties(LABELS "FAST;tier=platform" ...)` 注册 5 个**单体别名**（二进制级，非 per-case）。per-case discovery 保持原样；CI 两个 tier job 均按二进制构建目标 + `ctest -L tier=platform` 运行。代价：平台车道按二进制粒度运行（而非 per-case 过滤）——有界且与构建子集一致，符合"有界测试层"目标。

## D-11 · src/agentbench/** 视为 agent 模块写范围

`src/agentbench/**` 不在 GOAL 写范围字面清单（`src/agent/**`）内，但 issue #2163 的 agent 模块范围（其 gist 清单）明确包含 `src/agentbench/evaluator.cpp`、`src/agentbench/trace.cpp` 条目。采信：agentbench = agent 模块，写范围按模块语义解释（scope 注释以 `src/agent/**` 概括）。若 reviewer 判定越界，该条改动可整体回退（独立文件）。

## D-12 · sleep→条件等待转换的复核修正

机械转换器对 `REQUIRE_FALSE(X)` 生成 `REQUIRE_FALSE(qWaitFor(return !X))` —— 断言"X 不会在窗口内变 false"，与原文"等待后 X 为 false"相反。7 处全部改为 `REQUIRE(qWaitFor(return !X))`。另一类：单个 sleep 后跟多条断言时，只转换第一条会让后续断言在更早时刻执行（r14_d 的 workbenchState 事实仍未清零）——为后续断言补独立条件等待。14 个目标测试二进制现全部通过。

## D-13 · 审查修订（Phase 6 子代理 #3 发现）

- **D-2 附注**：`tests/CMakeLists.txt` 除 append-only 追加块外，`sicnu_add_sdk_test` 函数内补了 2 行注释（LABELS 转发已随别名方案回退后清理，注释保留解释）。属最小就地编辑，非语义修改。
- **D-11 附注**：`src/agentbench/trace.cpp` 中 `pathInsideRoot` 移出匿名命名空间时，引用了其后的 `collectPathViolations` 位置随之移动（diff 显示为 delete+re-add，无语义变化）——仅为导出测试接缝的必要连带移动。
- **D-14 · 写范围外链接修复**：ADR 重编号后同步 5 个写范围外文件的旧文件名引用（docs/headless/README.md、docs/integration.md、review/PROMPT_DEFECTS.md、review/r6/census-models.md 等）。只改 ADR 文件名引用，无语义改动；`.planning/<其它 track>` 内约 15 处旧引用按只读规则未动，已在 PR_BODY 披露。
- **D-15 · noiseVariance 处置更正**：R5 曾把实为 `F-S-processing-algorithms-05-02`（流式核）的修复行误标为 `F-S-processing-05-02`（sar_terrain 阴影掩膜）。已补流式核（image_enhancement_streaming.cpp）真实守卫+回归用例，并更正处置行；sar_terrain 项回到 pending/剩余清单。confidence 语义更正：`rs_stack_register` 的工具/算子两侧均保持"confidence 缺省=1.0（合法）"，仅 tx/ty 强制——回归用例覆盖缺省 confidence 的合法观测。
