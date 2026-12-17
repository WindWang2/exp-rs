# REVIEW_LOG — feature-notification-center-and-support-bundle

三份独立审查（GOAL Operating envelope）：
- 审查 #1（子代理，Phase 0 基线审计）→ 结果见 BASELINE.md 来源接口表
- 审查 #2（子代理，对抗审查：脱敏完整性 / 通知风暴与上限 / 治理 DB 写线程 / 工具泄漏）→ 表 R2
- 审查 #3（子代理，Standards/Spec：AGENTS.md 四准则 + ui-architecture + ADR 0211 + Completion gate 逐条核验）→ 表 R3
- 三份子代理均成功返回，未动用主代理内联兜底名额；Phase 8 修复后逐项复核（见文末）。

判定级别：P0（阻断/契约破坏）· P1（缺陷必修）· P2（应修）· P3（可辩护）。
门禁：P0/P1 = 0（open）；P2/P3 fixed 或 justified。

## R2 — 对抗审查（20 项）

| # | 级别 | 状态 | 文件 | 发现 | 处置 |
| --- | --- | --- | --- | --- | --- |
| 1 | P0 | fixed | diagnostics_bundle.cpp | 调用 `notificationNowMs()` 未包含其声明头 → 编译必然失败 | +`#include "app/notification_store.h"` |
| 2 | P0 | fixed | diagnostics_bundle.cpp redactText | `Authorization: Bearer <token>`：secret-assignment 先行吞掉字面量 Bearer，token 明文存活 | 规则重排：bearer-token 先于 secret-assignment（顺序回归用例已有金丝雀锁定） |
| 3 | P1 | fixed | diagnostics_bundle.cpp | URL userinfo 凭据（`user:pass@host`）与非 http 方案（postgresql 等）不脱 | endpoint 规则扩展：7 种 scheme + userinfo 整体丢弃（host → `<endpoint>`，端口保留） |
| 4 | P1 | fixed | notifications_tool.cpp + 工具测试 | headless 路径解析与 main.cpp 不一致（temp 回退带点/无点）且不建父目录 → CANTOPEN 静默退内存、测试必败 | 逐字复刻 main.cpp 形态 + `create_directories`（mkpath 语义） |
| 5 | P2 | fixed | secretAssignmentPattern | JSON 转义引号截断：`"password":"x\"y"` 残余 `y"` 泄漏 | 值分支改 escape-aware `"(?:[^"\\]|\\.)*"` |
| 6 | P2 | fixed | secretAssignmentPattern | 复数键（tokens/api_keys）与数组值不命中 | keyword 加 `s?`；数组走 `\S+` 全吞 |
| 7 | P2 | fixed | notification_store.cpp | 合并窗口覆盖 detail：风暴中前 N-1 条错误消息丢失 | 有界累加（首个 + 追加去重 detail，2000 字符封顶，饱和后 latest-wins） |
| 8 | P2 | justified | output_retention.cpp sink | retention 源在 GUI 进程无 evaluateRetention 调用点（唯一调用方是独立 CLI 进程） | 接口存在、sink 语义已被 test_output_retention 锁定；GUI dry-run 面属新增产品面，超出写范围（D-012）；审查中"触碰已析构单例"不成立——sink lambda 无 this 捕获（静态 tr + instance()），进程级生命周期安全 |
| 9 | P2 | fixed | notifications_tool.cpp | 工具出口回传未脱 detail/title（模型经远程 LLM 出机），与 bundle 脱敏双标 | 出口统一：title/detail 过同一 `redactText()` |
| 10 | P2 | fixed | notification_center_dialog.cpp | 诊断包按钮在 GUI 线程同步收集（正则 × 8MiB 尾读 → UI 冻结），预算只在成员间检查 | `QtConcurrent::run` + QFutureWatcher 回 GUI；按钮运行期禁用（D-021）；成员内不可中断随 60 s 预算记录为已知限界 |
| 11 | P3 | fixed | notification_store.cpp | 已 ack 行可被合并复活；时间倒流会回拨行 | 合并守卫：仅未确认行、仅 `createdAtMs >= latestMs`；两用例锁定 |
| 12 | P3 | fixed | notification_store.cpp | `sqlite3_step` 返回码忽略 → SQLITE_BUSY 静默丢告警 | 合并 UPDATE 失败回退 INSERT；ack 失败经 changes 判 false |
| 13 | P3 | fixed | notification_store.cpp | 内存/SQL acknowledge 对已 ack id 语义分叉 | 统一为 true-if-exists（重 ack 刷新时间） |
| 14 | P3 | fixed | notification_center_dialog.cpp | 1 Hz 轮询隐藏不停、GUI 线程读库 | showEvent/hideEvent 启停（§36 先例） |
| 15 | P3 | fixed(部分)+justified(残余) | notification_center_dialog.cpp | 重开启发式仅比路径串：文件删除重建后写旧 inode | provider 返回空（workspace 关闭）时 close()；"同路径原地重建"残余：WorkspaceService 无 store 生命周期信号（其头文件不在写范围），窗口级 file-identity 探测列为后续项 |
| 16 | P3 | fixed | notification_store.cpp open() | 对 forward-tolerance 只读治理库（schema_version>1）仍建表 | open 前探 gov_meta：>1 → 拒绝落盘退内存（与 governance 教义一致） |
| 17 | P3 | fixed | diagnostics_bundle.cpp | Windows/JSON 反斜杠形态的 home 路径不命中 | 补 `\\` 转义形态替换；大小写不敏感替换不做（产品目标 Linux，记录为限界） |
| 18 | P3 | fixed | diagnostics_bundle.cpp readGitSha | worktree `.git` 文件（`gitdir:`）内容会整读进 gitSha | `gitdir:` 前缀 → 返回 unknown |
| 19 | P3 | fixed | notifications_tool.cpp | 非 integral limit 静默回退默认值 | 显式 INVALID_PARAMETER（用例锁定） |
| 20 | P3 | fixed | diagnostics_bundle.cpp crc32 | 惰性初始化表无同步（当前单线程安全，worker 化即竞争） | magic static |

## R3 — Standards/Spec 审查（13 项）

| # | 级别 | 状态 | 依据 | 发现 | 处置 |
| --- | --- | --- | --- | --- | --- |
| 1 | P1 | fixed | docs/headless/README.md 命令表 = 实现契约（test_cli_command_surface） | `doctor` 入 isCliCommand 但表无行 → undocumented={doctor} 必 FAIL | 表补行 + DECISIONS D-020 |
| 2 | P1 | fixed | GOAL WP-B"日志尾部经脱敏" + AGENTS §3.4 | logFilePaths 无生产调用方 → 能力只活在测试（半做） | `defaultTraceLogPaths()`（复刻 installFileSinkFromEnv 解析）由 CLI 与面板双面接入；无源时 missing[] 如实记录 |
| 3 | P1 | fixed | GOAL 双语 + gate 6 | 9 条新 tr() 身份未入 .ts（首轮插入脚本中断未写盘） | 9/9 补插，XML 校验通过 |
| 4 | P2 | fixed | ui-architecture §38"poll while visible" | 轮询不受可见性门控，文档与代码相反 | showEvent/hideEvent（与 R2-14 同修） |
| 5 | P2 | fixed | GOAL 写范围 | spatial_tool.cpp 注册行漏记 | DECISIONS D-019 |
| 6 | P2 | fixed(流程) | runbook 4/9 | 分支落后 master 4 提交（diff 出现反向补丁文件） | runbook 既定 rebase 覆盖，PR 前执行 |
| 7 | P2 | fixed | D-016 vs 代码 | diagnostics_bundle.h 注释仍称 QgsZipUtils | 注释改为核心内 STORE 写入器（D-016） |
| 8 | P3 | justified | AGENTS §3.2 | `NotificationFilter::beforeMs` 仅测试使用 | 头注释标注"Reserved: the panel and the agent tool do not expose it yet"（SQL/内存双路径对称性所需） |
| 9 | P3 | fixed | 健壮性 | 退出码 7/3 靠错误文案子串分类 | `BundleOutcome::stagingFailure` 显式字段 |
| 10 | P3 | fixed | GOAL Mission 构建身份 | CLI 不设 version → "unknown" | CLI 同样读 applicationVersion |
| 11 | P3 | justified | AGENTS §3.3 | 工具复制 main.cpp 路径解析；Windows temp 形态差异 | main.cpp 不在写范围（注释已声明镜像意图 + Windows 差异）；共享 helper 列后续 track |
| 12 | P3 | fixed | 诚实性 | 工具描述 "Never writes" 与 open(CREATE) 张力 | 措辞改 "Never appends, acknowledges or clears" |
| 13 | P3 | fixed | docs 一致性 | doctor-bundle.md exit-3 漏 manifest 情形；BASELINE exit-7 措辞漂移 | 两处措辞对齐实现 |

## 主代理内联复核（Phase 8 复验）

- 两子代理全部 P0/P1/P2 已修（代码 diff 见分支提交）；P3 中 R2-15 残余、R2-17 大小写、R2-8、R3-8、R3-11 为 justified，理由如各表处置列。
- 复验中发现并修正一处 Phase 8 自引入缺陷：endpoint 新替换串初版误写 `$1$4$5`（host 未脱）→ 修正为 `$1<endpoint>$5`，断言同步（host 不可存留、scheme/port 保留）。
- 门禁 grep：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 本表状态列均无 "open" → 0 ✓（Phase 9 最终复跑确认）。
