# REVIEW_LOG — feature-platform-capabilities-phase2-202612

三份独立审查(Phase 7)按发生顺序登记;修复在 Phase 8 闭环。级别:P0/P1/P2/P3;状态:open / fixed / justified。

## 审查 #1 — 对抗审查(子代理 #2,完成于 Phase 7)

范围:批量并发取消与线程生命周期、报告渲染 HTML 注入转义、CLI 路径包含、告警阈值边界、schema 投影与真实参数定义一致性。总体结论:并发骨架符合仓库 reviewed form,无 use-after-free/谓词竞态;Face 2(HTML 转义)与 Face 5(schema/recipe/pi 一致性)干净;无 P0/P1。

| ID | 级别 | 状态 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |
| A-1 | P3 | fixed | `cog_batch` 的 `runOneAsset` 无 catch-all,非 GeoError 异常从裸 std::thread worker 逃逸 → `std::terminate`(doctor 侧 `runOneFile` 有同形防护,两内核不一致) | 补 try/catch(同 doctor 形),异常 → `unreachable` + internal reason |
| A-2 | P3 | fixed | 两个新 pool 任务体无 va_source 式 try/catch,任务体异常 → marshal 永不执行 → `m_busy`/`m_cogBatchRunning` 永久卡死且无上报 | 两个任务体包 try/catch,失败路径经 marshalTo 落诚实终态(`deliverExaminationInternalError` / `deliverCogBatchInternalError`)并复位状态 |
| A-3 | P3 | fixed | GOAL 4 并发上限可叠加突破(批量 4 worker + 每行校验 2 pool worker = 6) | 批量启动门增加 `m_cogValidationsInFlight > 0` 拒绝 + 诚实进度文案;既有测试用例本就先等 per-row 清零,语义不变 |
| A-4 | P3 | fixed | 新搜索清空/重建 `m_featureData` 后,旧批量 landing 按 URL 回查可把陈旧裁决盖到新页同 URL 行 | `populateResults(!append)` 时 `cancelCogBatch()` + 递增批量 generation,旧 landing 被代际守卫丢弃;进度行如实标注"已被新搜索取代" |
| B-1 | — | — | 渲染注入面:无发现(escape 覆盖四个括号类 + 引号、&先转义、`severity-<sev>` 属性注入不可行;外来 doc 结构缺失安全降级) | — |
| C-1 | P2 | fixed | `data-doctor report` 对"类型敌意但 kind 正确"的外来 JSON 无守护,jsoncpp LogicError 未捕获 → abort(134),违背文档承诺的 exit 6;MCP 侧同风险有显式防护(mcp_server.cpp dispatch try/catch 同威胁模型) | `reportSubcommand` 包 try/catch → usageError(exit 6);CLI 测试补类型敌意文档用例 |
| C-2 | P3 | fixed | `readJsonDocument` 无大小上限(整载 + 递归解析),`report` 是显式的重渲外来文档新入口 | 50 MiB 输入预算(超限 → 不可读 → exit 6);对照 `run` 输出量级属宽裕上限 |
| C-3 | — | — | `--timeout` 边界、路径无注入面、输出线性放大:interrupted 判定诚实 | — |
| D-1 | P3 | fixed | `observabilityPreference` 的 `toInt()` 不带 ok,脏键静默变 0 → 阈值按哨兵静默关闭告警 | `toInt(&ok)` 失败回落默认值 |
| D-2 | P3 | fixed | 告警条件持续期间每秒重复发射同一告警(信号 + 状态栏) | 边沿检测:告警集合未变化不重复通知;summary 标签仍每轮如实刷新 |
| D-3 | — | — | 阈值求值边界(负值/溢出/禁用哨兵/窗口无截断/无撕裂):无发现 | — |
| E-1 | — | justified | 数据事实:101 配方均无 `description_zh`/`intent_zh`,线上 zh 恒等于 en | 接受:代码回退正确、文档如实声明"authored zh with en fallback";zh 数据补齐属内容运营,非本 track 代码面 |

## 审查 #2 — Standards/Spec 审查(子代理 #3,完成于 Phase 7)

范围:AGENTS.md 四准则、docs/ui-architecture.md 符合性、ADR 0211 + README CLI 契约、GOAL Completion gate 10 条逐条复核(9 条 PASS,gate 9 的"三份审查写入"前置条件随本回填满额)。结论:四准则三条例外均有书面理由;thin-client/token/令牌/双语全部通过。

| ID | 级别 | 状态 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |
| S1 | P1 | fixed | exit 4(CANCELLED)契约在 `--json` 模式不可达(run --json 被中断 → exit 0 + ok:true),text 模式也要求全部取消才返回 4;文档与 D-012 承诺 SIGINT → 4;无测试 | `interrupted = cliIsInterrupted()` 直接判定,两种模式一致返回 4(envelope ok:false,已完成输入随文档 ride along);`cli_data_doctor.py` 补 SIGINT 子进程用例(12000 个垃圾输入,3 s 后发 SIGINT,断言 exit 4 + 部分报告) |
| S2 | P2 | fixed | 文档称四个全局旗标适用,实现只 strip `--json`;其余三旗落入未知参数 → exit 6(姊妹命令族四旗全 strip) | 改用 `extractGlobalFlags(args)`;文档措辞按实修正(接受并剥离,quiet/progress-json 在本命令无附加行为);补 `--json-lines` 子进程检查 |
| S3 | P3 | justified | `observabilityAlertRaised` 信号全仓零消费者(状态栏为面板内联直投) | 保留:面板被 Dock 进主窗为唯一产品形态(R3-C1 同理由);信号是面向未来宿主的低成本接缝,PR_BODY 引本条 |
| S4 | P3 | fixed | `exportMetrics` 对未知格式静默回退 JSON——与 R3-T4 在 `exportReport` 上刚定为缺陷的模式不一致 | 收紧为封闭集合 {csv, json};测试补 `exportMetrics(path, "yaml", …) == false` |
| S5 | P3 | justified | 5 条与本 track 无关的 master 基线缺译被补齐(严格 §3 读法属无关 churn) | 保留:gate 7 全仓新鲜度门所迫,Phase 6 已透明记录;PR_BODY 摘要已注明 |
| S6 | P3 | fixed | CHANGELOG 翻译条数失实(20 → 实数 21;Phase 8 后增至 25) | 改 25(逐条清点) |
| S7 | P3 | fixed | REVIEW_LOG R3-B2 行前空行致表格断裂、ID 排序乱 | 本轮回填时重建三张表,断裂消除 |
| S8 | P3 | fixed | `cog_batch.h` 头注释称预算耗尽 detail 为字面 "timeout",实现为描述性 reason(R3-D1 改映射后未同步) | 头注释改为实际 reason 形态 |
| S9 | P3 | fixed | ui-architecture §35 "sequential `runBatch` stays for the CLI" 失实(CLI 用的是并发入口) | 改为 "remains for phase-1 parity — the CLI's data-doctor run uses the same concurrent entry" |

## 审查 #3 — 主代理交叉复核(内联)

(主代理在实现期自查 + TDD 红灯 + 语法级检查中捕获的缺陷,已当场闭环;Phase 7 子代理产出见上两节)

| ID | 级别 | 状态 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |
| R3-A1 | P2 | fixed | 审计 JSON 行被 jsoncpp 默认缩进折成多行(JSON-lines 契约破坏),TDD 红灯捕获 | `data_doctor_audit.cpp` 写前设 `indentation=""`;`test_data_doctor_batch` 12/12 复绿 |
| R3-A2 | P3 | fixed | HTML 转义测试断言过严:转义后的惰性文本含 "onerror" 属预期,原断言 `html.find("onerror")==npos` 永假 | 测试改为断言原始元素/属性形态不存在 + 转义形态存在;并补 check 字段注入(`</td></tr><tr>`)用例 |
| R3-B1 | P2 | fixed | CLI `readJsonDocument` 把 std::string 传给 `Json::parseFromStream`(需 istream),语法级检查捕获 | 改为 `std::istringstream` 包装 |
| R3-A3 | P2 | fixed | 并发内核 worker 线程若被 GDAL/bad_alloc 异常穿透 → `std::terminate`,违背"每输入必有可用报告"契约 | `runOneFile` 以 try/catch 包裹 runDoctorImpl,异常转为 error 级 "internal" 发现的 completed 报告;顺序/并发两版同享 |
| R3-D1 | P3 | fixed | cog_batch 预算耗尽时内核报告 state=="cancelled"(相位边界停止),原映射仅改写 "unreachable",预算超时会伪装成取消 | 映射改为:批量取消→cancelled;预算耗尽且内核 cancelled→unreachable+detail;已落地的裁决保留 |
| R3-C1 | P3 | justified | 观测面板告警经 `window()` 向主窗状态栏投递:若面板浮于非 QMainWindow 顶层则静默无通知 | 接受:面板仅注册为 Workbench 主窗 Dock(main_window_docks),`qobject_cast<QMainWindow*>` 在产品形态恒真;offscreen 测试无宿主窗,走 activeAlertsForTests 读路径;信号 observabilityAlertRaised 供未来其它宿主接线 |
| R3-E1 | P3 | justified | prompts/get 的 `arguments` 为 MCP 协议扩展字段(规范未定义 get-result.arguments) | 接受:additive,与一期 `description`/`messages` 自定义投影同策略;桥接描述与 `docs/agent/mcp-prompts.md` 词汇一致;strict 客户端忽略未知字段 |
| R3-T1 | P3 | fixed | 导出对话框默认文件名误用 tr()(lupdate 抓出 "doctor-report.json"/"doctor-report.html" 为待翻译串) | 改 QStringLiteral;翻译新鲜度门 PASS |
| R3-E2 | P2 | fixed | `handlePromptsGet` 局部变量 `arguments` 遮蔽同名参数(仓库 -Werror=shadow),全量构建捕获 | 改名 `argumentDescriptors` |
| R3-E3 | P2 | fixed | 测试文件变量名 `slots` 在 moc TU 中是 Qt 关键字宏(一期 recipe_catalog.cpp 注释明确警告过的坑),全量构建捕获 | 测试改名 `declaredSlots` 并加注释 |
| R3-T2 | P3 | fixed | 面板导出测试用 `QFile(path).readAll()` 未先 open() → 读出空字节串,四个 contains 断言假红 | 测试显式 open() 后读 |
| R3-D2 | P2 | fixed | item 模式批量落盘时逐 item 覆盖同一行徽标 → 徽标呈"最后一个资产"的裁决,违背徽标列"首个 COG 资产"语义 | `deliverCogBatch` item 模式仅取 index 0 的裁决;其余资产裁决留在导出文档 |
| R3-D3 | P2 | fixed | cog_batch 进度回调测试用普通 lambda 捕获 vector,多内核 worker 线程并发写 → 数据竞争 | 测试改原子量(callCount/lastDone/lastTotal) |
| R3-C2 | P3 | fixed | 观测导出测试断言算术错:7 条留 5 条应丢弃最旧两条(run-0/1),原断言误写 run-2 缺席 | 断言改为 run-0/run-1 缺席、run-2 存在 |
| R3-E4 | P3 | fixed | prompts/get 测试未绑定必需槽位即调用 → 一期契约的正确 -32602 被误判为缺陷 | 测试按 list 描述符为全部槽位提供夹具绑定 |
| R3-C3 | P3 | fixed | 观测导出测试先以迭代器读尽 ifstream 再 parseFromStream 同一流 → 解析枯竭流必败 | 删除多余读取,直接解析 |
| R3-T4 | P2 | fixed | `exportReport` 对未知格式静默回退 JSON(错误扩展名下的错误内容契约) | 收紧为封闭格式集 {json, html},未知格式诚实拒绝(测试红灯捕获) |

| R3-B2 | P3 | fixed | CLI 子进程测试三个断言 error_details 的调用未传 --json(文本模式契约本就只有 stderr 四元组)——CLI 行为正确,测试调用方式错 | 测试按契约改走 --json envelope 断言;`cli_data_doctor` 100%(19 检查) |
