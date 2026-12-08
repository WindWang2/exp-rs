# REVIEW_LOG — pi-sdk-1-8-integration

Phase 7 交叉复核（3 只读子代理）发现登记。格式列：ID / 审查者 / 级别 / 状态 / 发现。级别取值 P0-P3；状态取值 open、fixed、justified（本文表述避免与 GOAL gate 8 的计数正则字面冲突）。Gate 8 计数正则要求 open 的 P0/P1 条目为零。

子代理 #1 = Phase 0 基线审计（其报告已并入 BASELINE.md，无独立缺陷条目）；#2 = 供应链对抗审查；#3 = Standards/Spec 审查。

| ID | 审查者 | 级别 | 状态 | 发现 |
| --- | --- | --- | --- | --- |
| R3-F3+F10 | #3 Standards | P0 (fixed) | fixed | usage 帧白名单 `extraUsage` 声称已改但实际遗漏（EVIDENCE/commit 表述超前于实现）→ Phase 8 补齐 `pi_process.cpp` 白名单 + 深度校验重构；EVIDENCE 保留失实原文并注明（诚实性记录） |
| R3-F7 | #3 Standards | P1 | fixed | "Node 套件 66/66" 在研究记录与 commit message 中无 EVIDENCE 命令/退出码支撑 → 已补录运行记录（node-suite-3.log：tests 66 pass 66 fail 0 skipped 0，exit 0） |
| R3-F8 | #3 Standards | P2 | justified | 桥接文档/README 的 "verified for 1.8.0" 断言待 r41 实跑记录支撑 → gate 6 终跑已落地（r41 exit 0，2/2 pass，0 skip，EVIDENCE Phase 4）；断言有执行证据支撑 |
| R3-F9 | #3 Standards | P2 | fixed | REVIEW_LOG 头部格式说明行含字面量会误触 gate 8 计数正则 → 头部改写（"级别取值 P0-P3"表述），正则实测归零 |
| R3-F11 | #3 Standards | P3 | justified | gate 6 "退出码 0" 可被诚实 skip 空过 → EVIDENCE 记录 r41 的 pass/skip 明细而非仅退出码 |
| R3-F12 | #3 Standards | P3 | justified | `tests/test_conversation_metrics.cpp` 越界改动无决策记录 → D-013 补录 |
| R3-F1 | #3 Standards | P2 | justified | 三处字面 Write scope 外的最小改动（checkpoint store 常量、checkpoint store 测试、metrics 测试）→ D-005/D-008/D-013 各自记录依据；PR_BODY 声明 |
| R2-1 | #2 供应链 | P1 | fixed | `tests/test_r31_t02_gui.cpp` 钉死已删除的 1.7.0 锁文件（:223 缺失即中止）+ 1.7.0 receipts（:253/:294/:465 被新握手拒绝）→ 锁名+4 处版本字面量同步（D-015），测试逻辑零改动 |
| R2-2 | #2 供应链 | P1 | fixed | `extraUsage` 白名单修复仅在工作树未提交，commit message 已声称 → 随 Phase 8 commit 落盘；commit message 如实表述"审查发现后补齐" |
| R2-3 | #2 供应链 | P2 | fixed | `extraUsage` 传输层只放行不验结构（防御不对称）→ 深度校验补齐：extraUsage 必须为恰好 `{usage: <5 键整数映射>}`，与 metrics 层双重防御；`metrics-usage-unknown` 负例仍覆盖未知键拒绝 |
| R2-4 | #2 供应链 | P2 | justified | 先在缺陷：`test_python_agent_gui_delivery.cpp:663` 指向早已改名的 `vendor/pi/runtime.lock.json`、`src/agent/CMakeLists.txt:291` CONFIGURE_DEPENDS 同病 → 早于本 track（#2256 遗留），记 OUT_OF_SCOPE 交 04 |
| R2-5 | #2 供应链 | P3 | fixed | D-009 前提不准（cache-warmer.js:188 有内部 appendUsage 调用，wrapper 以 cacheWarming:"off" 门控；即便开启，cache_warm 用量归 extraUsage 仍是正确分类）→ D-014 修正记录 |
| R2-6 | #2 供应链 | P3 | fixed | r41_c_session_dir 头注释声称 ~/.pi 快照但实现为 HOME 重定向+无 .pi 断言 → 头注释改为如实描述 |
| R2-7 | #2 供应链 | P3 | fixed | 潜在危害：extraUsage 帧会误置 `m_responseAfterUsage` → 已改为仅非 extra 帧置位（pi_conversation_runtime.cpp） |
