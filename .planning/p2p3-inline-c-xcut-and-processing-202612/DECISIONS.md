# DECISIONS — p2p3-inline-c-xcut-and-processing-202612

Autonomy is full; every taken decision lands here (options + default + why).

## D1 — runbook §2 check-ignore interpretation
`git check-ignore -v` exits 0 (with the *negation* pattern shown) because a `!` rule
matches; the runbook's "无输出（exit 1）" was verified via the quiet form
`git check-ignore -q` (exit 1 = not ignored) plus `git add -n` dry-run. Same
whitelist shape as all precedent tracks (e.g. p2p3-inline-a). Default taken: proceed.

## D2 — Phase-0 judgment method
"已在 HEAD 修复"的判定以 in-code item-ID pin 注释为最强证据（#3020/#3022 批次惯例），
辅以行为核对（守卫语义与清单触发条件一致）。无法在代码内定位到修复痕迹的条目进 TBD，
在对应轮次按 diagnosing-bugs 流程复现后定案。

## D3 — X-DATA-01-F03 / X-EN-04-F12 修复方案选项
(a) 单次原子 replace：不可行——`.old` 备份必须先于 replace 存在（rollback 契约），
    pre-move 的 absent 窗口无法在 POSIX/Windows 语义下同时消除。
(b) 发布 journal + 启动恢复：侵入面大（新文件格式/生命周期）。
(c) reconcile 启发式自愈（taken）：`reconcilePublishedImpl` 在 stable 缺失时先尝试
    `<stable>.old` → stable 的恢复，成功后继续正常 reconcile；失败才返回
    reconcile_missing。最小外科改动，直接满足清单"启动 reconcile 自动恢复"的诉求。

## D4 — EN-05-F03 修复方案选项
(a) 融合内核应用显式 offset：需要在 fused producer 里复制 readDeclaredOffset 的
    explicit-param 优先级语义（跨层读 params → 侵入 plan/stage 结构）。
(b) makeNdviStage 对显式非零 offset 拒绝融合（taken，fail-closed，与本文件
    scale/postfire 变体的既有拒绝模式一致）：工作流按未融合路径执行，语义与
    融合前完全一致；offset 为数值 0 时融合保持（0 减法为恒等）。

## D5 — EN-14-F05 修复方案选项
(a) 提高量化精度（*1e6 等）：仍存在碰撞域，只是缩小；触发条件未消除。
(b) 位模式精确键（taken）：`memcpy` float→uint32 作键，"exact duplicates" 语义
    精确化；行为变化仅落在"量化碰撞但并非相同"的 box 上——这正是清单指认的
    缺陷面（对 NMS 结果属于修复而非翻转）。契约变化在 PR_BODY 声明。

## D6 — X-EN-03-F10 处置 = not-reproduced
清单描述在上游即被截断（仅存 `[P3][已知:R1/150-14 同类新站点]` 指针 + 两个行号；
"R1/150-14" 已知缺陷单在仓库与全部 planning 文档中均不存在）。最小复现尝试：
(a) HEAD 与审查期基线（c801535631, 2026-12-09）两处站点的行内容核对——均为
    `QProcess::splitCommand(EXTRA)` 的 QGIS 统一惯用法，且 EXTENT/PIXEL_SIZE
    参数校验硬化已在位（EN-08-F12 批次）；(b) 全部 10 个 gdal/ogr wrapper 的
    EXTRA 处理横向对比——完全一致，无个别缺失的硬化。从指针本身无法复原
   所指缺陷类别，站点亦无现存缺陷可复现 → not-reproduced，附上述核对。

## D7 — X-EN-05-F01 修复 = 在 TaskCenter::shutdown() 撤下引擎 listener
根因（HEAD 核对）：`JobEngine::shutdown()` 不清 `m_listener`（只有
shutdownForTests 在 :846 清）；TaskCenter::ensureJobListener() 的 listener
捕获裸 `this`。executor 卡死 → shutdown 有界等待放弃 worker（#1767 设计）
→ 静态析构继续 → 被放弃 worker 迟到的 job record 经仍挂着的 listener 打进
已析构的 TaskCenter（task_center.cpp:2128 设置点即清单所指 :2126 漂移位）。
选项：(a) 修改 JobEngine 让 shutdown 清 listener——`src/jobs/**` 不在本
track 写范围，排除；(b) TaskCenter::shutdown() 在调用引擎 shutdown 前
`setListener({})`（taken，外科 2 行，语义安全：shutdown 随后 force-finalize
全部任务，不再依赖记录流）。行为用例：shutdown 后装测试 listener，释放卡死
executor，迟到记录必须投递到新 listener（证明中心已撤出槽位）。


## D8 — R10 收尾期 origin/master 前移与 local-gate 两子步失败的处置

**情境**：收尾验证在旧基线 73f9e7d489 上完成全部采集后，origin/master 前移一个提交
（#3035，仅 `src/python/isolated/python_worker_process.{cpp,h}`，与本 track 零文件交集），
`git diff origin/master -- src` 因此出现两个越界样式的路径。同时 `local-gate.sh --fast`
首次运行 rc=1：ctest 子步 18 个 `_NOT_BUILT` 占位失败 + translations 子步 14 条
"new untranslated" 失败。

**选项**：(a) 以 merge-base 语义解释 gate-4 的 diff、不 rebase；(b) 再 rebase 一次到新 tip
并重做全部收尾证据；(c) 越写范围修 `resources/translations/sicnu_zh_CN.ts`；(d) 用
`--baseline-tolerance` 参数绕过 translations 失败。

**决定**：(b) + ctest 侧按门禁自身教义（`scripts/local-gate.sh` :187 "fail closed: build
them, then rerun"）构建缺失目标后重跑；(c)(d) 均拒绝。

**理由**：gate-3/4/5 均以"最终 rebase 之后"为限定词，(b) 的成本（ccache 命中，构建 54 步
+ 复跑约 6 分钟）远小于 (a) 的解释成本与复核摩擦。translations 失败经 pristine-master
对照（`git archive origin/master` 解包后跑同一 checker，rc=1、同样的 14 条失败）证明为
master 侧既有缺陷：.ts 不在写范围，引入 tr() 的文件不在 43 条清单内（"清单之外的条目
（即使同文件）不处理"），--baseline-tolerance 是门禁参数而非清单授权——改门禁参数等于
放宽验收，不做。

## D9 — 子代理 #2 被宿主停止后的处置与最终基线收口口径

**情境**：Review #2 子代理在 02:53 宿主会话挂起时终止（`status: stopped`，`output.txt` 仅
`"Background agent task stopped."` 31 字节，无审查结论，完成通知丢失）。同时并行 worktree 的
`git fetch` 会在共享 git 目录中持续推进本地 `origin/master` 引用（R10 期间观察到
`73f9e7d489 → f4ac91982b → 13827ca670 → b2a19931c0`）。

**选项**：(a) 派生第 4 个子代理补位 Review #2；(b) SendMessage 唤醒原 #2 重跑；(c) 主代理内联完成
Review #2 职责并记 EVIDENCE。基线侧：(d) 每次 `origin/master` 变动都无限 rebase 追赶。

**决定**：审查侧选 (c)；基线侧选"Review 修复提交后做一次最终 `fetch + rebase` 到当时最新 tip，在该基线上
完成全部收尾证据采集后即推送，不无限追赶后续 fetch；EVIDENCE 明确记录验证时的基线 SHA 与分支 HEAD SHA"。

**理由**：GOAL 明文规定"子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额"——(a)
违反 3 个名额硬上限，(b) 依赖不可控的恢复时序；(c) 完全符合条文且主代理掌握全部修复上下文，对抗审查
也实际挖出了 3 条 P1（排水门两处绕过 + extent 镜像误拒）。基线侧 (d) 在多 worktree 并行 fetch 下无不动点；
本地门禁核 `git diff origin/master` 所对基线 SHA 在 EVIDENCE 中显式落字，远端 PR 的真实 diff 由 GitHub
按 merge-base 计算，不受本地 remote-tracking 引用后续漂移影响。push 本身不改变 `origin/master`。
