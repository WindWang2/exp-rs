# REVIEW_LOG — feature-platform-capabilities-phase2-202612

三份独立审查(Phase 7)按发生顺序登记;修复在 Phase 8 闭环。级别:P0/P1/P2/P3;状态:open / fixed / justified。

## 审查 #1 — 对抗审查(子代理 #2)

(待 Phase 7 填写;范围:批量并发取消与线程生命周期、报告渲染 HTML 注入转义、CLI 路径包含、告警阈值边界、schema 投影与真实参数定义一致性)

| ID | 级别 | 状态 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |

## 审查 #2 — Standards/Spec 审查(子代理 #3)

(待 Phase 7 填写;范围:AGENTS.md 四准则、docs/ui-architecture.md、ADR 0211 契约、GOAL Completion gate 10 条逐条核验)

| ID | 级别 | 状态 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |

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
