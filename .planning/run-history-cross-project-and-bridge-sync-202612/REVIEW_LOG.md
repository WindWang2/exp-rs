# REVIEW_LOG — run-history-cross-project-and-bridge-sync-202612

Phase 6 三份独立审查的发现与处置。格式：`| ID | 审查 | 级别 | 发现 | 处置 |`
终态：**P0 = 0 · P1 = 0 · P2 = 5（fixed 4 + false-positive 1）· P3 = 9（fixed 6 + justified 3）**

## 审查 #1 · Phase 0 基线审计（完成 2026-12-25）

- 结论：三项核对（存储分册、桥接现状、开放 PR 交集）与主代理盘点一致，无缺陷项。增量事实见 BASELINE §6。

## 审查 #2 · 对抗审查（完成 2026-12-25，只读 Explore 子代理）

| ID | 审查 | 级别 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| 2-1 | #2 | P2 | main_window_docks.cpp:572-576 `actionFeedback` connect 重复两次（jump 接线插入时误复制，且两语句挤同一行） | **fixed**（删除重复块；规范化 #3 同报） |
| 2-2 | #2 | P2 | prune 失败路径 sqlite3_finalize 被 break 跳过 → 语句+连接泄漏（GUI 常驻进程） | **false-positive**：复核现码 `sqlite3_step` 失败不 break，finalize(:334) 在两分支后必达；prepare 失败分支 stmt 为空；全 finalize 后 close 无 BUSY。反证记 DECISIONS D-24 |
| 2-3 | #2 | P2 | csvCell 无公式注入中性化（仓库先例 csvSafeCell：首字符 = + - @ TAB CR → `'` 前缀） | **fixed**（csvCell 采纳同一规则与字符集，DECISIONS D-23；新增回归测试断言 `'=cmd` / `'-2+3`） |
| 2-4 | #2 | P2 | store list() 中途 CORRUPT 静默截断，聚合把部分读册标 readable | **fixed（本层守卫）**：无收窄筛选时比对 counts().total 与返回行数，短少 → 整册 unreadable + "partial read" 错误（根因在被持有的 run_record_store.cpp，DECISIONS D-24） |
| 2-5 | #2 | P2 | 聚合导出丢失项目归属（跨项目导出行不可区分，executionId 跨册同名） | **fixed**：export API 追加可选 projectLabels → JSON additive "project" 成员 + CSV 尾列（DECISIONS D-22；GUI 聚合导出传入；新增回归测试） |
| 2-6 | #2 | P3 | CLI export/prune 分发未接线，docs/cli/history.md 已发布用法（可达性时序） | **justified**：GOAL 明文（cli_commands.cpp 被 #2863 持有，接线为后续项）；history.md 补 wiring note 说明落地前真实二进制按 E-6 应答 |
| 2-7 | #2 | P3 | JSON 导出 source 取 tr("all projects")（schema 值随 UI 语言漂移） | **fixed**（字面量 "all-projects"） |
| 2-8 | #2 | P3 | cli_history_export.py 以裸换行数 CSV 行（logTail 含内嵌换行会误报） | **fixed**（csv.reader 引号感知计数） |
| 2-9 | #2 | P3 | exportRunHistory 无 fsync；GUI 导出格式取过滤器而非扩展名 | **fixed（格式）**：扩展名优先、过滤器兜底；fsync justified（导出为可再生视图产物，与 outputs 家族先例一致，不加） |
| 2-10 | #2 | P3 | gate 日志写固定 /tmp/local-gate-*.log（并发互覆）；summary 把 not-executed 显示为 PASS | **fixed**（日志名加 `$$`；summary 独立 "NOT-EXECUTED (accepted)" 状态） |
| 2-11 | #2 | P3 | gate `--skip build` 对陈旧产物跑测试；ctest 缺失时 fail 文案误标"空选择" | **justified + fixed**：--skip 为操作者显式选择（头部文档加陈旧产物警示）；ctest 缺失路径记 P3 后续（宿主按 GOAL 必有 ctest，not-executed 语义不受影响） |
| 2-12 | #2 | — | WAL 只读连接可能创建 -shm 边车（目录级副作用） | **justified**：DB 字节不变（测试钉住）；边车为 sqlite 只读 WAL 的固有行为 |

## 审查 #3 · Standards/Spec 审查（完成 2026-12-25，只读 Explore 子代理）

| ID | 审查 | 级别 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| 3-1 | #3 | P2 | main_window_docks.cpp 重复 actionFeedback connect（与 2-1 同源） | **fixed**（同 2-1） |
| 3-2 | #3 | P3 | export 目标写失败归 E-6 分类牵强 + history.md 退出码表缺该 case | **fixed**（表行补 "unwritable/creatable export destination"；bad-argument 视角可辩护，不加新码） |
| 3-3 | #3 | P3 | gate `--skip` 无 GOAL/DECISIONS 依据 | **justified + fixed**：D-25 落依据（GOAL default 2 + PLAN.md 声明）；gate 头部补警示 |
| 3-4 | #3 | P3 | `--tests` 覆盖语义与 PLAN.md "可多次" 不一致 | **fixed**（PLAN.md 措辞改为"后值覆盖"） |
| 3-5 | #3 | P3 | AggregateOptions "0 = unbounded" 生产未用（YAGNI 观察） | **justified**（测试 maxVolumes=2 与常量默认经它；语义即文档） |
| 3-6 | #3 | — | Gate 逐条复验：1/2/3/5/6/7/9 达成、4 反例实测达成（正例证据当时待入 EVIDENCE）、8 时序待填 | 正例已录 EVIDENCE（见下）；8 由本文件终态闭合 |

## 审查 #1/#2/#3 之外的自我修正（Phase 5 自检事故，已入 EVIDENCE）

- gate `--fast` 分支缺 `shift` → 参数循环死循环（挂起 10 分钟实证）→ **fixed** b86f69d990。
- gate build 步骤跑全量 8,281 边 → 违反 GOAL"构建受影响目标" → **fixed**（--fast/--targets 构建受影响集，--full 保留全量）。

## 终态统计

- P0 = 0 · P1 = 0（两份审查一致；对抗审查五问题域逐项"安全/已修复"）
- P2 = 5：fixed 4（2-1/2-3/2-4/2-5，其中 2-1 与 3-1 同源）+ false-positive 1（2-2，反证入 D-24）
- P3 = 9：fixed 6（2-6 的 doc 部分、2-7、2-8、2-9 格式部分、2-10、3-2/3-4）+ justified 3（2-9 fsync、2-11 文案、3-5）
- `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0
