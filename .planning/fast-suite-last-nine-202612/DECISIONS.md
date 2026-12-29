# DECISIONS — fast-suite-last-nine-202612

unattended 模式：每个"本应询问"的点在此记录选项与所取默认。

## D-1 · 基点前移（2026-12-29）

- 情形：GOAL 写作时 #3019 开放、基点 `8ef6a2daab`；Phase 0 实测 #3019 已合入，origin/master = `08653f39d8`，开放 PR = 0。
- 选项：(a) 停在 8ef6a2daab 建分支、合入后再 rebase；(b) 直接基于 08653f39d8。
- **取 (b)**：GOAL 的 track 定义即 "worktree … off `origin/master`"；#3019 的 16 文件进入无保护区，`master-residuals.md` 可直接追加（其追加许可条件"#3019 合入后"已满足）。风险（#3019 改动与本 track 冲突）由 rebase 节奏覆盖。

## D-2 · 历史查询必须显式 `origin/master`

- 情形：本地 `master` 停在 `8de0c23f44`（落后 origin），不带 revision 的 `git log -S` 会查旧历史得到假空（Case 2 的 EN-10-F16 初查即落此坑）。
- **取**：Phase 0 起一切 `git log/show/grep` 显式带 `origin/master` 或已验证的 SHA。

## D-3 · `git check-ignore -v` 的预期输出形态（runbook 第 2 步）

- 情形：runbook 要求 `git check-ignore -v <GOAL.md>` "无输出（exit 1）"；实际 `-v` 形式在白名单生效时输出命中的 `!` 规则行（exit 0），plain 形式才是"无输出 exit 1"。
- **取**：以 plain 形式为准（`git check-ignore .planning/fast-suite-last-nine-202612/GOAL.md` → exit 1 = 未被忽略 ✓，实测通过）；`-v` 输出一并留档佐证命中白名单规则。runbook 的语义要求（文件不被忽略）满足。

## D-4 · 条 8 棘轮修复形态（初判，R3 执行时复核）

- 选项：(a) 3 条新中文串 `QObject::tr(...)` 包装（nonui_zh 23→20，tr_zh_source 0→3 ≤ 292 ✓）；(b) 改英文（nonui_zh 23→20）；(c) 抬高 allow 上限 —— GOAL 明令禁止。
- **取 (a)**：band_tools 的 fail 消息经 errorMessage 面向用户，tr 包装是审计框架的既定迁移方向（tr_zh_source phase0=292 即历史中态），且不加语言混杂。前置复核：`check_translation_freshness.py` 不因新增 tr 串报错。

## D-5 · I1 锁超时失败路径（初判，R5 执行时复核）

- 选项：(a) 超时 → 走既有 `_DISCOVERY_FAILED` 占位路径（ctest 不中断，单条红）；(b) 超时 → FATAL_ERROR（中断整个 ctest）。
- **取 (a)**：与 wrapper 的既有哲学一致（一个坏点一条红，不拖垮整轮）；占位测试超时上限 = 3×probe 既有机制照用。锁为 fcntl 型：持锁进程死亡 OS 自动释放、残留锁文件无害 —— 恢复路径 = 无需恢复，注释写明（对抗审查关注点）。

## D-6 · 条 2 处置类别（初判，R3 执行时复核）

- 归因：`6cfb85b94f`（PR #3007）有意把 QUAC 估计改为 tile-streaming 并移除 `basis` 字段（提交正文明言"truthful QUAC estimate"、 admitted-gate false-reject 修复）。
- **取 `fixed-test`**：断言更新为 256-tile 工作集契约（tileWidth/tileHeight=256、ram=1048576、QUAC==DOS 同型），mosaic 断言不动（现行实现仍 basis=dynamic/512/4194304）。用例名保持不变（注册片段兼容 Completion gate）。
