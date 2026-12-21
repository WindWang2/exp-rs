# REVIEW_LOG — feature-session-resilience-202612

三份独立审查（runbook 第 6 步 / Completion gate 8）。格式：`| ID | 来源 | 严重度 | 状态 | 摘要 |`。
严重度：P0（阻断）/ P1（必修）/ P2（应修）/ P3（建议）。终态要求：P0/P1 = 0，P2/P3 fixed or justified。

## 审查 #1 — Phase 0 基线审计（子代理 #1，已完成）

- 结果：12 组缺失性 grep 全 0 命中（src/app）；启动序列/接口盘点并入 BASELINE.md §0.4–0.5；开放 PR = 0 无重叠。
- 无缺陷发现（信息性报告）。

## 审查 #2 — 对抗审查（子代理 #2，只读；对象 commit `281507457a`）

结论：**P0 = 0，P1 = 2**（F-01 恢复侧链断路、F-02 恢复默认语义失真），P2 = 8，P3 = 10；明确干净项：自动保存单线程模型、双缓冲内存序、处理器主体异步信号安全、安全模式 guard 位置与插件入口、Pi 覆写时序、sidecar 损坏核心。

## 审查 #3 — Standards/Spec 审查（子代理 #3，只读；对象 commit `0ab669ee6c`）

结论：**P0 = 0，P1 = 2**（F-01 gate-2 措辞无测试证明、F-02 窗口接线零覆盖），P2 = 3，P3 = 5；四准则 3.1/3.2/3.3 PASS，3.4 FAIL（验证侧）；令牌/面板所有权/规则 6/无障碍基本合规。

## 发现台账（终态）

| ID | 来源 | 严重度 | 状态 | 摘要 |
| --- | --- | --- | --- | --- |
| #2-F-01 | 对抗 | P1 | **fixed** (dac136c788) | armSession 先于 detect 覆写 session-live 的 currentProjectPath → 恢复侧链断。main.cpp 改先 detect 后 arm + armSession 读改写保留旧值；test_crash_record 增跨会话集成用例 |
| #2-F-02 | 对抗 | P1 | **fixed** (dac136c788) | "恢复默认"快照的是覆盖后值、OK 静默删键。窗口构造期真出厂快照 m_factoryShortcuts + factoryShortcut 访问器；编辑器经 cast 读取；UI 态=重启态；test_shortcut_editor 相应断言 |
| #2-F-03 | 对抗 | P2 | **fixed** (dac136c788) | writeAutosaveSidecar 异常路径可滞留断开的 writeProject 处理器 + mFile 指向 sidecar。单点 RAII 守卫（唯一恢复点，防双重连接） |
| #2-F-04 | 对抗 | P2 | **fixed** (dac136c788) | invalidateSidecar 返回值被忽略。失败 → 恢复处理器 + 通知 + 中止本次 tick |
| #2-F-05 | 对抗 | P2 | **fixed** (dac136c788) | recent 去重精确字符串 + 重开清 pin。改 weakly_canonical 去重 + pin 保留；新增两条测试 |
| #2-F-06 | 对抗 | P2 | **fixed** (5b1b5f479b + dac136c788) | SA_ONSTACK 无 sigaltstack + 阻塞信号活锁。64 KiB sigaltstack + SA_RESETHAND（处理中二段故障即死）+ 注释修正 |
| #2-F-07 | 对抗 | P2 | **fixed** (dac136c788) | 另存为目标已存在时 QFile::copy 必败。对话框已确认覆盖 → 先 remove；新增覆盖用例 |
| #2-F-08 | 对抗 | P2 | **fixed** (dac136c788) | "environment channel" 小节未真调 engagedFromEnvironment。setenv/unsetenv 真测 |
| #2-F-09 | 对抗 | P2 | **justified** | payload swap 用例为顺序验证，未证真实并发。**处置**：测试头部注明"顺序验证 + release/acquire 论证"（进程内无法投递真信号）；内存序正确性由代码审查确认（单写者 + release 翻转 / acquire 读取） |
| #2-F-10 | 对抗 | P2 | **justified** (ADR D7) | 多实例共享 sessionDir 互踩。桌面产品形态为单实例；记录于 ADR 0213 D7，不做 pid 探活（YAGNI） |
| #2-F-11 | 对抗 | P3 | **fixed** (dac136c788) | 空 payload 时尾逗号产生非法 JSON。安装即发布空合法 payload |
| #2-F-12 | 对抗 | P3 | **fixed** (dac136c788) | 处理器 clobber errno。入口保存/出口恢复 |
| #2-F-13 | 对抗 | P3 | **fixed** (dac136c788) | rename 后无目录 fsync。加 best-effort 目录 fsync；临时件清理保持现状（成功路径无残留已测，崩溃残留由下次写同目标时同 pid 模板复用，属可接受） |
| #2-F-14 | 对抗 | P3 | **fixed** (dac136c788) | 空路径 readSidecar 报 Corrupted。改 Missing（语义诚实）；符号链接/sidecar 同名冲突边界：canonical 去重已覆盖主案例，其余接受 |
| #2-F-15 | 对抗 | P3 | **justified** (ADR D7) | SICNU_EMBED_PYTHON 通道不在安全模式门内。默认构建 OFF + 懒初始化，暴露面潜伏；ADR 0213 D7 记录排除范围 |
| #2-F-16 | 对抗 | P3 | **justified** (ADR D7) | 后端下拉会话中途可切回 Pi。安全模式=启动默认而非会话锁——有意（诊断是目的）；ADR 0213 D7 记录 |
| #2-F-17 | 对抗 | P3 | **fixed** (dac136c788 + 测试) | X/Escape 绕过路径。reject → None 用例证明 sidecar 保留 + main.cpp 注释窗口构造失败时下次启动重弹（诚实默认） |
| #2-F-18 | 对抗 | P3 | **fixed** (dac136c788) | Windows rename 不覆盖 → 归档失败循环重弹。_WIN32 先 remove 旧归档 |
| #2-F-19 | 对抗 | P3 | **fixed** (dac136c788) | 构造器 null 父解引用。快照前判 parentWidget() |
| #2-F-20 | 对抗 | P3 | **fixed** (dac136c788) | 首个用例读真实用户 profile。全部用例先重定向 XDG_DATA_HOME |
| #3-F-01 | Standards | P1 | **fixed** (dac136c788) | gate-2 "插件与 Pi 后端关闭"无证明。test_session_window_wiring：setSafeModeActive(true) 构造真窗口 → hasPluginHost()==false + exprs 空；后端 force/restore 入核心注入函数真测 |
| #3-F-02 | Standards | P1 | **fixed** (dac136c788) | 窗口接线零覆盖。test_session_window_wiring：writeAutosaveSidecar 发布 sidecar、身份/脏保持、真保存清除；desktopAutosaveIntervalSec 钳制 0/30/600/45/120 直测 |
| #3-F-03 | Standards | P2 | **fixed** (Phase 7 末) | gate 命令无运行记录。全部 gate 命令实跑，输出粘 EVIDENCE（见 Phase 6/7 节） |
| #3-F-04 | Standards | P2 | **fixed** (dac136c788) | §39/session-resilience.md "registry 权威不动"过强。措辞改为"registry 拥有 canonical 默认与声明期去重门；用户覆盖运行时生效于门外"；population 保持含 registry 投影动作（编辑器冲突检测覆盖自身 population） |
| #3-F-05 | Standards | P2 | **fixed** (本文件) | REVIEW_LOG 占位。两份审查全文结论 + 台账逐条 fixed/justified |
| #3-F-06 | Standards | P3 | **justified** | 插件块 if 包裹未重缩进。接受（重排会污染 ~40 行空白 diff、扩 rebase 冲突面）；PR 描述注明 |
| #3-F-07 | Standards | P3 | **fixed** (dac136c788) | writeSidecar 测试专用 API 无标注。头文件注明 TESTS/non-GUI writers only |
| #3-F-08 | Standards | P3 | **justified** | 诊断包 getenv 重推 AppData 路径、org/app 硬编码。Qt-free 核心无 QStandardPaths 可用；代码注释已自述约束；统一路径 helper 留给后续 track |
| #3-F-09 | Standards | P3 | **fixed** (dac136c788) | 排序逻辑两处重复 + 副本污染最近列表。副本路径在 recordOpen 过滤（含测试）；排序 helper 保留两处（start page 需要 pin-first/菜单同序但结构不同——重复 8 行，抽公共 helper 收益为负，接受） |
| #3-F-10 | Standards | P3 | **fixed** (dac136c788) | 两控件缺 accessibleName。recovery 诊断视图 + start page 列表补齐 |
| #gate-F-01 | 主代理 Phase 8 gate | P1 | **fixed** (Phase 8) | RecoveryDialog 把 context.sidecarProjectPath（源工程）直接当副本路径，恢复打开源文件、另存为复制源文件。改为 AutosaveStore::sidecarProjectPathFor 派生副本；恢复/另存为/覆盖用例复证 |

终态计数：**P0 = 0 · P1 open = 0（1 条 gate 发现已 fixed）· P2 = 10（8 fixed + 2 justified）· P3 = 15（12 fixed + 3 justified）**

gate 8 自检命令：`grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-session-resilience-202612/REVIEW_LOG.md` → 0（P0 行不存在；P1 行状态为 fixed，无 "open"）。
