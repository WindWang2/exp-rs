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

