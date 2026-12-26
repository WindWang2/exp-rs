# BASELINE — foundation-test-debt-p2p3-burn-202612b

## 1. 基线 SHA 与上游状态

- 基线捕获日期：2026-12-26（本 track Phase 0 实际执行日）
- `origin/master` = `33dbcba45762ec9bece2c8a965f6bf9fa2946757`
- `git log --oneline 33dbcba45..origin/master` → 空（无新增提交，与 GOAL 基线一致）
- `gh pr list --state open --limit 50` → `[]`（开放 PR 为 0，无让位对象）
- `gh auth status` → 已登录 WindWang2（keyring token）
- gist 下载：`https://api.github.com/gists/3ff53507fab567e555c938597b988744` → `files["review-2026-12-23-p2p3-TE.md"].content` 按 UTF-8 解码，落盘 `.planning/foundation-test-debt-p2p3-burn-202612b/review-2026-12-23-p2p3-TE.md`

## 2. 清单表（191 条，来源：gist；机器可读版 review_list.tsv）

处置状态词表：`fixed`（已清偿且该测试文件本地 100% 通过）/ `already-fixed` / `not-reproduced` / `wontfix-with-reason` / `wontfix-superseded-by-1751` / `deferred-owned-by-<track>` / `needs-product-track`。
原断言 / 新断言 / 依据三栏随每行给出（未改断言的行填「不变」，依据栏写处置依据）。

| 编号 | 级别 | 位置 | 问题摘要 | 处置状态 | 原断言 | 新断言 | 依据 |
|---|---|---|---|---|---|---|---|
| TE-01-F02 | P2 | tests/test_adversarial_m5.cpp:143 | [P2][生命周期] tests/test_adversarial_m5.cpp:143 任一 pool slot 在 1 秒内未进入 active（高负载 CI 或调度回归），REQUIRE 直接展开栈并跳过释放 | fixed | REQUIRE( waitUntil( [&]() { return active.load() >= 2; }, 1000 ) );（超时即展开栈，两个任务仍在 hPool 上自旋并捕获栈上 Busy 标志） | if (!waitUntil(...)) { hPoolSlot1Busy=false; hPoolSlot2Busy=false; hPool->waitForDone(); FAIL(...); } | 超时仍判失败（oracle 不变），但失败前释放栈上自旋标志并排空共享线程池任务，消除悬垂引用 UAF |
| TE-01-F03 | P2 | tests/test_agent_copilot_ui.cpp:1277-1281 | CheckpointNativeWorker 在构造函数中用 REQUIRE 等待异步任务，失败时跳过释放与 shutdownForTests，已提交 executor 继续捕获并访问已销毁的 this，形成测试失败路径 UAF | fixed | 构造函数内 REQUIRE(taskId>0); REQUIRE(checkpointEventually(...));（ctor 抛异常时析构函数不运行，release 永不为 true，job lambda 捕获 [this] 继续自旋） | startedOk = taskId>0 && checkpointEventually(...); if (!startedOk) { release=true; center.shutdownForTests(); FAIL(...); } | 失败条件与失败结果完全等价，额外在展开前停止 job 并等待 TaskCenter 关闭，消除已销毁 this 的 UAF |
| TE-01-F04 | P2 | tests/cli_doctor_bundle.py:120-122 | [P2][ocr:测试] tests/cli_doctor_bundle.py:120-122 bundle 中任一成员字节被篡改，或 manifest 的 sha256 被改成另一个 64 字符字符串 | fixed | check(f"member {name} sha256 verifiable", digest is not None and len(digest) == 64, ...) | check(f"member {name} sha256 matches manifest", digest == entry.get("sha256"), ...) | sha256() 输出恒为 64 位十六进制串，原断言恒真；改为与实际清单 entry["sha256"] 逐字节相等，篡改成员字节或改写成另一 64 字符字符串都会失败 |
| TE-01-F05 | P2 | tests/test_agent_swarm_w4_06.cpp:360-366 | [P2][ocr:测试] tests/test_agent_swarm_w4_06.cpp:360-366,375-380 cap 常量/字段名仍存在但上限判断失效，或 MCP 赋值所在分支变为不可达/被后续逻辑覆盖 | wontfix-with-reason | 不变 | 不变 | 用例注释（:358-359）明确声明权衡：'Pinned as a source contract — a functional case would need a 100k-row store fixture'。构造 10 万行 store 的越界拒绝需大夹具与产品审计接口，超出测试内轻量修复；source-contract 家族按 DECISIONS D-011 处置。 |
| TE-01-F06 | P2 | tests/cli_outputs.py:196-198 | 四个 cli_outputs E2E 共享同一可变 fixture，cli_outputs 还永久删除 committed.tif，CTest 未串行化，并行运行会互相污染并产生与产品无关的失败 | fixed | 删除共享 fixture 的 committed.tif 后不恢复，且 CTest 未对四个 fixture 消费测试加锁 | 删除前 shutil.copy2 备份到私有 tmp，finally 中原样恢复；tests/CMakeLists.txt 给 cli_outputs/cli_outputs_publish/cli_outputs_archive/cli_outputs_split 四个注册行加 RESOURCE_LOCK cli_outputs_fixture | 原断言不变（partial/purge 各 check 原样保留），消除跨测试与并行运行对共享可变 fixture 的污染 |
| TE-01-F07 | P2 | tests/cli_outputs_publish.py:64-65 | cli_outputs_publish.py 使用固定兄弟目录和固定 publish-ok 目标，仅靠 finally 清理；中断残留会让后续成功发布用例误入 existing-destination 拒绝分支并稳定失败 | fixed | tmp 固定为兄弟目录 cli-outputs-publish-tmp，os.makedirs(tmp, exist_ok=True) | tmp 改为 tempfile.mkdtemp(prefix="cli-outputs-publish-")，finally 清理逻辑不变 | 每次运行使用全新空目录，上次中断残留的 publish-ok 不再触发 existing-destination 拒绝分支 |
| TE-01-F08 | P2 | tests/test_agent_copilot_ui.cpp:790-805 | [P2][ocr:测试] tests/test_agent_copilot_ui.cpp:790-805 wire test 先于任何使用 active profile 或 view:get_state 的用例运行（随机顺序或筛选后的完整二进制） | fixed | LlmConfigManager::setActiveProfile(profile) 后无恢复；末尾手动 unregisterTool("view:get_state")，中途 REQUIRE 失败跳过注销 | 保存 previousProfile 并用 qScopeGuard 恢复 active profile；注册 tool 后立即用 qScopeGuard 注销（正常路径不再重复手动注销） | 全局 profile 与工具注册表恢复覆盖随机顺序与失败路径；线协议断言（requests/violations/toolExecutions/finalAnswer）原样不变 |
| TE-02-F01 | P2 | tests/test_app_swarm_w4_17.cpp:26-45 | [P2][ocr:测试][同类:14] tests/test_app_swarm_w4_17.cpp:26-45 任何保持行为但改变格式化、标识符或注释文本的重构都会失败；反之，只要被 pin 的字符串仍在，真实行为回归仍可能通过。tests/test_autonomy_gate.cpp:796-797 甚至要求 gate 调用与 handler 之间精确为 16 个空格 | wontfix-with-reason | 不变 | 不变 | test_app_swarm_w4_17.cpp:1-4 文件头明确声明采用源码契约的原因（私有 GUI 接线无窄链接 seam，避免 sleep/网络/模态交互）；:796-797 精确空格 pin 属同类风格 pin。整体重写为行为测试超出单条预算且违背文件既定权衡（D-011）。 |
| TE-02-F02 | P2 | tests/test_analysis_swarm_w1_07.cpp:115-120 | [P2][测试] tests/test_analysis_swarm_w1_07.cpp:115-120 OpenCV ANN_MLP 对 fixture 返回 fit()==false（代码明确记录 OpenCV 5.0.0 的 all-NaN 路径会发生）时，用例直接成功返回，永不执行 sidecar 截短、save/load 和 isFitted 断言 | fixed | fit()==false 分支仅 SUCCEED 即返回，对 fit 拒绝路径没有任何不变量断言 | fit()==false 分支增加 CHECK_FALSE(trained.isFitted())（拒绝拟合后 backend 必须报告未拟合）再 SUCCEED | 保留 OpenCV 5.0.0 ANN_MLP 已知限制下的提前返回，但把空 SUCCEED 换成拒绝语义的硬性不变量断言，oracle 增强 |
| TE-02-F03 | P2 | tests/test_algorithm_engine.cpp:99-127 | 该测试直接写真实 "SICNU"/"SICNU GEO RS" QSettings，恢复依赖顺序执行；initialize() 抛异常或进程被终止会把已删除的临时 GDAL 路径永久留在用户配置中 | fixed | 手工在末尾恢复 QSettings gdal/otb、ToolPathManager 与 org/app（initialize() 抛异常则全部跳过） | RAII EngineEnvRestore 保存 prevGdal/prevOtb/prevOrg/prevApp 并在析构恢复+sync() | 用户配置与进程身份在异常/断言失败路径同样恢复；功能断言（gdalinfo 路径解析与 CLI 身份隔离）不变 |
| TE-03-F02 | P2 | tests/test_canvas_teardown_r4.cpp:56 | [P2][测试] tests/test_canvas_teardown_r4.cpp:56 运行 Canvas teardown: used canvas with CRS extent deletes cleanly | fixed | REQUIRE( QTest::qWaitFor( [&]() { return guard.data() == &canvas; }, 5000 ) );（guard 上一行刚赋 &canvas，恒真立即返回，假等待） | REQUIRE( guard.data() == &canvas );（显式确认析构前对象仍在），负向 oracle 窗口 QTest::qWait(50) 与析构后 REQUIRE(guard.isNull()) 原样保留 | 移除伪装成条件等待的恒真表达式；析构后对象消失的真 oracle（guard.isNull()）与 #1751 保留的 50ms 负向观察窗均不削弱 |
| TE-03-F03 | P2 | tests/test_cartography_templates.cpp:315-323 | [P2][测试] tests/test_cartography_templates.cpp:315-323 设置 SICNU_CARTOGRAPHY_REGENERATE_INDEX=0 后运行 catalog drift 测试 | fixed | qEnvironmentVariableIsSet("SICNU_CARTOGRAPHY_REGENERATE_INDEX") 使显式设 =0 也触发生成模式重写 index.json | 改为 qEnvironmentVariable(...) == QLatin1String("1")（显式值为 1 才进入生成模式；=0 与未设置均执行漂移比对） | 只收窄生成模式触发条件，漂移比对与索引规模断言原样运行；本机未设该变量，漂移比对分支在 test_mapspec 248 用例中实测通过 |
| TE-03-F05 | P2 | tests/test_autosave_store.cpp:22-30 | [P2][资源泄漏] tests/test_autosave_store.cpp:22-30 反复运行 [autosave] 测试，或失败后重跑 | fixed | makeTempDir 每次创建 <tag><pid>-<counter> 目录但全文件无任何删除（反复运行累积临时目录） | 函数内静态 Registry 收集所有创建目录并在进程退出时 remove_all（含失败用例遗留目录） | 临时资源生命周期收敛到进程退出，测试断言不变 |
| TE-03-F06 | P2 | tests/test_buildci_swarm_w2b_02.cpp:115-122 | [P2][测试][同类:14] tests/test_buildci_swarm_w2b_02.cpp:115-122 对 scripts/gen_lab_fixtures.py、pi/test/*.mjs、tools/verification12/env.sh、scripts/dev/*.py 做等价重构或格式调整 | wontfix-with-reason | 不变 | 不变 | 同类:14 源码/生成器格式 pin：该用例同时校验 lab10 data-spec JSON 中的语义区间（:110-113 已断言 [0,86)、x=90、max(x,1/255)）与 pack 清单数值，:115-122 对 scripts/gen_lab_fixtures.py 的字符串 pin 属于固定的 fixture 生成脚本契约家族；数据派生物与脚本行为重构的等价证明需生成器重跑并逐像素比对产物（data/** 在本 track Read-only，归 04 派生数据域）。按 D-011 家族保留，本文件基线与本轮运行通过。 |
| TE-03-F07 | P2 | tests/test_buildci_swarm_w6b_06.cpp:49-54 | runSnapshotDiffRef 只凭 stdout 判定参考实现契约，脚本打印预期字节后非零退出仍会被测试接受；超时分支本身会返回空串并失败，原报告该分支应排除 | fixed | runSnapshotDiffRef 只凭 stdout 判契约，脚本打印预期字节后非零退出仍返回 stdout 被判相等 | waitForFinished 后新增 exitStatus()==NormalExit && exitCode()==0 检查，非零退出返回空 QByteArray（超时分支保持原样） | 核对 snapshot_diff_ref.py:207-218 main 仅在成功计算 diff 时返回 0、参数错误返回 2，正常 diff 非零状态码不存在；两个期望输出（expected 与 expectedEmpty）均非空，返回空串必判失败。测试通过 |
| TE-04-F02 | P2 | tests/test_core_swarm_w2_09.cpp:622 | [P2][测试] tests/test_core_swarm_w2_09.cpp:622,626；tests/test_core_swarm_w5_02.cpp:987；tests/test_core_swarm_w5_05.cpp:1869 Windows 的 TEMP 或 checkout 路径含中文 / 非 ANSI 字符。QString::toStdString() 产生 UTF-8， | fixed | std::ofstream/std::ifstream 直接接收 path.toStdString()（MSVC 窄流按 ANSI 代码页解释 UTF-8 字节，中文 TEMP 路径失败） | 改用 std::ofstream/std::ifstream 的 std::filesystem::path 重载，经 sicnu::portable::pathFromUtf8(path.toStdString()) 构造（MSVC 内部走宽字符 _wfopen） | 复用 portable.h 既有 pathFromUtf8（Linux 下为原样字节，行为不变）；原 LAZ 解析断言不变。次级引用 test_core_swarm_w5_02/w5_05 全文已无 toStdString（w5_02 328 行、w5_05 123 行，行号 987/1869 失效），已按符号重定位至本文件存活实例修复 |
| TE-04-F03 | P2 | tests/test_contract_cross_surface_11.cpp:174-246 | [P2][测试] tests/test_contract_cross_surface_11.cpp:174-246 扫描 src/agent/runtime/conversation_checkpoint_store.cpp。该文件 537、541 行含 R"((?:^/(?<=[\s("'\[<{]))...)"，raw string 内部有双引号；lexer 把内部 " 当作普通字符串结束， | fixed | stripCppComments 无 raw-string 状态，R"(...)" 体内第一个内层 " 即退出 String 态，随后的 // 被当行注释吞掉本行剩余代码 | State::Normal 识别 R"/uR/UR/LR/u8R 前缀且非标识符尾部的原始字符串起点，按 )delim" 配对原样保留整个字面量；新增单测 TE-04-F03（含内层引号+//+/* 的字面量体与 FOO"... 非原始前缀反例） | 强化测试辅助词法器正确性并配单测钉死；未弱化任何产品契约断言 |
| TE-04-F04 | P2 | tests/test_contract_fuzz_payload.cpp:857-891 | [P2][测试] tests/test_contract_fuzz_payload.cpp:857-891 mutated 是合法 object 且 plugins 是 array，但 applyPins 回归为返回 null / 非 object | fixed | 外层 if 要求 annotated.isObject() && annotated["plugins"].isArray() 才进入断言块——applyPins 返回 null 或非 object 时整块断言被跳过 | 外层条件只判断输入 mutated.isObject() && mutated["plugins"].isArray()；进入块内先 REQUIRE(annotated.isObject()) 与 REQUIRE(annotated["plugins"].isArray()) 并计数，循环外 CHECK(objectPluginIterations > 0) | 输入合法时输出形状成为被强制的契约（失败即红），并验证该分支确实被模糊语料触发；原有 pin 不变与字节拷贝断言全部保留 |
| TE-04-F05 | P2 | tests/test_core_swarm_w5_04.cpp:1799-1804 | [P2][测试] tests/test_core_swarm_w5_04.cpp:1799-1804 MiB 分支字符串被删除，indexOf("1.048576e6") 返回 -1，另一字符串仍存在 | fixed | CHECK(text.indexOf("1.048576e6") < text.indexOf("fi.size() > 1024"))：MiB 串删除时 indexOf 返回 -1 小于任何正数 → 假通过 | 先取 miBPos/kiBPos 两个位置并分别 REQUIRE(miBPos >= 0)、REQUIRE(kiBPos >= 0)，再 CHECK(miBPos < kiBPos) | 按符号重定位至当前文件 :257 用例（原行 1799 已漂移至 290 行文件之外）；存在性前置后顺序断言才有效，oracle 增强 |
| TE-04-F06 | P2 | tests/test_change_detection.cpp:743-745 | [P2][测试] tests/test_change_detection.cpp:743-745 Windows CI 运行 [memory] case | fixed | 非 Linux/macOS 的 #else 分支 SUCCEED("RSS measurement requires Linux or macOS; no-op elsewhere")（Windows 静默假绿） | 改为 SKIP("RSS measurement requires Linux or macOS; skipped elsewhere")（由 harness SKIP_RETURN_CODE=4 报为 CTest skipped） | 与 TE-07-F15 同一原则：分支未运行不得报告 PASS；Linux 分支不参与编译，本机 42 用例全量执行通过（0 skipped） |
| TE-05-F02 | P2 | tests/test_dialog_wave3_pool_marshal.cpp:107 | [P2][测试] tests/test_dialog_wave3_pool_marshal.cpp:107 执行 destroyed-mid-examination CASE；waitUntil 首次调用 predicate 就返回 true | fixed | waitUntil predicate 固定 return true（只跑一轮 processEvents + waitForDone(5)）——首次求值即返回，池任务若 >5ms 未完成则提前结束测试 | predicate 改为 processEvents → pool.waitForDone(20) 记录 poolDrained → 再 processEvents → return poolDrained（由外层 waitUntil 10s 预算兜底） | 现在要求池任务真实排空且排队 marshal 得到投递才满足条件；存活 oracle 与 SUCCEED 说明保留，销毁期投递落地被真正覆盖 |
| TE-05-F03 | P2 | tests/test_data_scale.cpp:516 | [P2][测试] tests/test_data_scale.cpp:516 路径索引回归导致 findByPath 返回 nullopt | fixed | CHECK(manager->findByPath("one.tif")->id() == a) 等三处直接对 findByPath 返回值解引用（返回 nullopt 时 UB/崩溃而非可诊断断言失败） | 先绑定 hitOne/hitTwo/hitDotTwo，各自 REQUIRE(has_value()) 后再 CHECK(->id() == a/b/b) | 空命中变成干净失败的 REQUIRE，相等断言原样保留；与第 519 行 missing.tif 无值断言方向一致 |
| TE-05-F04 | P2 | tests/test_data_formats.cpp:83 | [P2][测试] tests/test_data_formats.cpp:83；tests/test_data_doctor_batch.cpp:35 同一测试的两个 ctest 进程并行运行，或两个 worktree/CI runner 共享临时目录 | fixed | 固定目录 sicnu_envi_format_test 与 sicnu_test_data_doctor/<name> 跨进程共享（data_formats 的 GDALOpen 句柄后续行也一并处于同一目录作用域） | 两处改为 random_device 唯一目录 + RAII 清理（doctor_batch 以静态进程根隔离所有子用例并在退出时回收） | 消除并行互删；ENVI 栅格读写与批量 doctor 断言不变 |
| TE-05-F05 | P2 | tests/test_data_formats.cpp:93 | [P2][测试] tests/test_data_formats.cpp:93；tests/test_data_doctor_batch.cpp:44 Windows 的 TEMP/用户目录包含非 ANSI 字符（例如中文用户名） | fixed | fs::path::string() 在 Windows 返回 ANSI 代码页字节，传给 GDAL C API / 项目 UTF-8 路径接口在中文 TEMP 下乱码 | GDAL 调用点改为 sicnu::portable::pathToUtf8(path)；doctor_batch 中所有 std::string 路径统一用 pathToUtf8/pathFromUtf8 跨边界（复用 portable.h） | Linux 下 pathToUtf8 即 path.native() 字节等价（测试 100% 通过验证），Windows 下 GDAL 与项目路径接口均按既有 UTF-8 约定接收；不新增助手 |
| TE-05-F06 | P2 | tests/test_e2e_open_issues.cpp:769 | [P2][测试] tests/test_e2e_open_issues.cpp:769 主机网络对 TEST-NET-1 不是静默丢弃，而是路由、代理或安全设备响应；或网络栈超时行为不同 | open | 不变 | 不变 | — |
| TE-05-F07 | P2 | tests/test_data_doctor_dialog.cpp:42 | [P2][生命周期] tests/test_data_doctor_dialog.cpp:42 该测试二进制所有 CASE 结束后进程退出 | wontfix-with-reason | 不变 | 不变 | new QgsApplication 进程级驻留是仓库测试通用 idiom；sanitizer lane 显式设 LSAN_OPTIONS=detect_leaks=0（tests/CMakeLists.txt:131-132）。进程退出阶段析构 QGIS 应用单例反而触发静态析构序风险（#1357 exit-phase 背景）。 |
| TE-06-F01 | P2 | tests/test_geospatial_swarm_w1_19.cpp:260-275 | credential metadata 用例没有把 remote URL 注入 RasterMetadata，只覆盖 ResourceUri::display()，因此 RasterMetadata::toJson()/subdataset 的密钥泄漏回归不会被发现 | open | 不变 | 不变 | — |
| TE-06-F02 | P2 | tests/test_gui_swarm_w5_16.cpp:55 | [P2][测试] tests/test_gui_swarm_w5_16.cpp:55 生产逻辑发生空指针、生命周期或连接行为回归，但只要被检查的源码字面量仍在，测试继续绿色 | wontfix-with-reason | 不变 | 不变 | 清单称'只要字面量仍在测试继续绿色'与代码不符：:49-53 已直接调用 QgsDoubleValidator::toDouble("1.5", nullptr)、("not a number", nullptr)、("2.5", &ok) 做活体行为断言，null ok 解引用或返回值回归会立即在这些行失败；:55-56 只是附加源码 pin，非唯一 oracle。 |
| TE-06-F03 | P2 | tests/test_external_memory_10.cpp:316-330 | [P2][资源泄漏] tests/test_external_memory_10.cpp:316-330 每次运行 DiskTileStore round-trips a payload and refuses corruption 都会把 finalized scratch 文件扩展到 1 GiB + 112 字节；ScratchLease 的释放逻辑明确不删除 finalized 文件，tempRoot("tilestore") | open | 不变 | 不变 | — |
| TE-06-F04 | P2 | tests/test_fault_injection.cpp:46-65 | [P2][构建] tests/test_fault_injection.cpp:46-65,261 Windows 上测试二进制位于含中文/非 ASCII 字符的路径；GetModuleFileNameA 返回 ANSI 代码页字节，QString::fromStdString 按 UTF-8 解释，子进程路径被破坏 | open | 不变 | 不变 | — |
| TE-07-F01 | P2 | tests/test_harness9_contracts.cpp:69-71 | [P2][路径编码] tests/test_harness9_contracts.cpp:69-71,699 Windows 上测试可执行文件位于中文或非 ANSI 代码页目录，父用例启动 ledger 子进程 | open | 不变 | 不变 | — |
| TE-07-F02 | P2 | tests/test_io_fabric_catalog.cpp:400-404 | 第二个 offline 测试段在 REQUIRE_THROWS_AS 前开启进程级 offline 门，失败时跳过关闭，污染同进程后续用例；应复用前一段的 OfflineGuard | open | 不变 | 不变 | — |
| TE-07-F03 | P2 | tests/test_io_fidelity.cpp:31-35 | [P2][路径编码] tests/test_io_fidelity.cpp:31-35,145 Windows 中文 temp/profile 目录下运行 palette fidelity 用例 | open | 不变 | 不变 | — |
| TE-07-F04 | P2 | tests/test_io_paths.cpp:493-506 | [P2][路径编码] tests/test_io_paths.cpp:493-506,510-551 Windows 中文 temp/profile 目录下运行新 STAC sniff 用例 | open | 不变 | 不变 | — |
| TE-07-F05 | P2 | tests/test_io_range_cache.cpp:1490-1495 | [P2][测试][退出阶段] tests/test_io_range_cache.cpp:1490-1495,1745-1770,1821-1833 3 秒内服务器未观察到 body/retry 请求，waitUntil 返回 false | fixed | slowReader / readerThreadA / slowRead 三处线程未 join 前执行 REQUIRE(waitUntil(...))，失败展开进入 std::thread 析构 → std::terminate | 三处各加 JoinReaderOnExit（RAII：析构先调用 cancelFetches(url) 唤醒再 join，同时保留原显式 join 幂等） | 把失败路径的进程 abort 变成可诊断的 Catch2 断言失败；原超时/取消/字节正确断言全部不变 |
| TE-07-F06 | P2 | tests/test_job_engine.cpp:1033 | [P2][测试][退出阶段] tests/test_job_engine.cpp:1033,1043,1048 job 未成功、listener 未触发，或 executor 析构门未进入 | open | 不变 | 不变 | — |
| TE-07-F07 | P2 | tests/test_lab_session_store_r16_c_t05.cpp:183-212 | [P2][测试][平台差异] tests/test_lab_session_store_r16_c_t05.cpp:183-212 Windows 上运行 read-only root 用例 | open | 不变 | 不变 | — |
| TE-07-F08 | P2 | tests/test_linux_install_smoke.py:36-39 | [P2][测试][外部进程] tests/test_linux_install_smoke.py:36-39 verify_linux_install.sh 或 fixture CLI 卡住 | open | 不变 | 不变 | — |
| TE-07-F09 | P2 | tests/test_longtail_swarm_w4_03.cpp:76-78 | [P2][测试][平台差异] tests/test_longtail_swarm_w4_03.cpp:76-78; tests/test_longtail_swarm_w4_53.cpp:32-38 Windows CI 只提供 python/项目 pin 的解释器，没有 python3 别名 | open | 不变 | 不变 | — |
| TE-07-F10 | P2 | tests/test_harness_loop_termination.cpp:99 | [P2][测试][路径编码][竞态] tests/test_harness_loop_termination.cpp:99,180,192,199,219 Windows 上 /tmp 不存在/不可写，或两个测试进程并行运行同一用例 | open | 不变 | 不变 | — |
| TE-08-F01 | P2 | tests/test_mixed_swarm_w2b_06.cpp:36 | [P2][测试][同类:14] tests/test_mixed_swarm_w2b_06.cpp:36 生产实现把该调用移入不可达分支、注释掉调用但保留字符串，或改变几何统计 Walk 的实际边界；这些用例仍只读取源码并命中子串 | wontfix-with-reason | 不变 | 不变 | 目标文件 src/gui/raster/qgsrasterlayerproperties.cpp 与 qgsvectorlayerproperties.cpp 为 QGIS 上游 GUI 属性页代码（GOAL 将 src/gui QGIS 上游原样代码列为 Read-only，亦不适合为其改生产 seam）；当前源码 pin 为 D-011 家族权衡。 |
| TE-08-F02 | P2 | tests/test_mixed_swarm_w4_25.cpp:151 | [P2][测试] tests/test_mixed_swarm_w4_25.cpp:151 Windows 检出路径或 TEMP 含中文/非 ANSI 字符（本项目明确要求支持的场景） | open | 不变 | 不变 | — |
| TE-08-F03 | P2 | tests/test_mixed_swarm_w1_20.cpp:50 | [P2][测试] tests/test_mixed_swarm_w1_20.cpp:50 两个测试进程/CI job 同时运行，或 Windows 上不存在原生 \tmp 目录 | open | 不变 | 不变 | — |
| TE-08-F04 | P2 | tests/test_mcp_resources_subscribe.cpp:296 | gotResponse 是跨请求粘性标志，initialize 的旧响应使多个 subscribe 断言无法证明本次请求确有回复；应按 request id 记录或在每次请求前重置状态 | open | 不变 | 不变 | — |
| TE-08-F05 | P2 | tests/test_mcp_resources_sessions.cpp:194 | [P2][测试] tests/test_mcp_resources_sessions.cpp:194 将 dropResourcesSession() 改成 no-op | open | 不变 | 不变 | — |
| TE-08-F06 | P2 | tests/test_mcp_server.cpp:2133 | [P2][测试] tests/test_mcp_server.cpp:2133 开发者/CI 环境预先设置 SICNU_TEST_MCP_UNICODE_BASE | open | 不变 | 不变 | — |
| TE-09-F04 | P2 | tests/test_model_runtime_stress.cpp:487-495 | [P2][测试] tests/test_model_runtime_stress.cpp:487-495 同一进程先运行第一个 same-key 用例，再运行 CPU/failed 用例；RegistryReset（71-89）不重置该计数，releaseAll() 也不重置（src/operators/runtime/model_runtime.cpp:1726-1732）。 | open | 不变 | 不变 | — |
| TE-09-F05 | P2 | tests/test_object_hierarchy.cpp:145-166 | [P2][测试] tests/test_object_hierarchy.cpp:145-166,204-225 把生产实现回退成旧 int 索引/32-bit 计数，再运行这两个用例 | open | 不变 | 不变 | — |
| TE-09-F06 | P2 | tests/test_paths.cpp:57-61 | [P2][测试] tests/test_paths.cpp:57-61 AppPaths::samplesDataDir() 因回归永远返回空；仓库实际存在 data/samples/manifest.template.json，正常解析应非空 | open | 不变 | 不变 | — |
| TE-09-F07 | P2 | tests/test_model_ensemble.cpp:36-43 | [P2][测试] tests/test_model_ensemble.cpp:36-43 member B 在完成 4 次 forward 前抛错；runMembersBounded 设置 stopWorkers 并等待所有 worker，但 member A 仍阻塞在 atomic wait | open | 不变 | 不变 | — |
| TE-09-F08 | P2 | tests/test_native_conversation_runtime.cpp:40-45 | [P2][资源泄漏] tests/test_native_conversation_runtime.cpp:40-45 该 target 使用 Catch2::Catch2WithMain（tests/CMakeLists.txt:209-220），没有 Qt application；首个用例调用 application() 即裸分配 | wontfix-with-reason | 不变 | 不变 | application() 仅在 QCoreApplication::instance() 为空时创建一次进程级实例（:45），属既定测试 idiom；LSAN 泄漏检查在测试 lane 全局关闭（tests/CMakeLists.txt:131-132），删除该实例反而引入退出期析构序风险。 |
| TE-09-F09 | P2 | tests/test_output_catalog.cpp:342 | [P2][测试] tests/test_output_catalog.cpp:342,352,409,576；tests/test_output_archived_read.cpp:208 Windows CI 账户未启用 Developer Mode/SeCreateSymbolicLinkPrivilege | open | 不变 | 不变 | — |
| TE-09-F10 | P2 | tests/test_operators_swarm_w4_35.cpp:217-267 | [P2][测试] tests/test_operators_swarm_w4_35.cpp:217-267；tests/test_operators_swarm_w4_37.cpp:84-256；tests/test_operators_swarm_w4_39.cpp:32-38 生产行为回退，但相关字符串仍存在于死代码、注释或未执行分支；或无害格式化/重命名 | wontfix-with-reason | 不变 | 不变 | 用例名即 'W4-35 source contracts: ...' 且标签为 [source_contract]（:215-216）——刻意的源码契约家族；readSource 定位 CMAKE_SOURCE_DIR（harness 已注入），字符串 pin 失效属 D-011 家族共性权衡。 |
| TE-10-F01 | P2 | tests/test_pi_p4_real_model.py:51-65 | [P2][测试] tests/test_pi_p4_real_model.py:51-65 设置 SICNU_PI_P4_REAL=1 且完整 credential/product 环境，driver 真正执行 real acceptance。scripts/pi_p4_acceptance.py:769-773 写的是 report-en.json，不是 report-en-real.json； | open | 不变 | 不变 | — |
| TE-10-F02 | P2 | tests/test_processing_swarm_w4_43.cpp:12-18 | [P2][测试] tests/test_processing_swarm_w4_43.cpp:12-18；tests/test_processing_swarm_w4_46.cpp:18-24 标准 ctest --preset linux-dev 或 Windows scripts/build.ps1 -Test 运行 test_processing_swarm_w4_43 / test_processing_swarm_w4_46。 | not-reproduced | 不变 | 不变 | 在标准 ctest --preset linux-dev 下本机基线 test_processing_swarm_w4_43 24/24 通过、test_processing_swarm_w4_46 亦全通过（BASELINE §3 红目标清单不含二者）；SICNU_SOURCE_DIR 由 harness 统一注入（cmake/SicnuTestEnv.cmake:190 'SICNU_SOURCE_DIR=set:${CMAKE_SOURCE_DIR}'），ctest 下不会因回退 '.' 找不到仓库文件。 |
| TE-10-F03 | P2 | tests/test_plugin_host_process.cpp:1543-1570 | deadline 负例把 50ms quota 同时用于必超时的 iso-hang 和恢复后的 iso-echo，使正确恢复在慢环境下仍可能假红；应为两阶段设置独立 deadline | needs-product-track | 不变 | 不变 | 两阶段独立 request deadline 需要运行时提供更新 requestDeadlineMs 的公开接口：PluginHostProcessRuntime 的 Options mOptions 为 private（plugin_host_process_runtime.h:100-104）且全头文件无 options/quota setter，测试侧无法在保留同一 runtime（restartCount 1→恢复语义）的前提下把 50ms 调到恢复阶段的独立预算。产品侧已把握手超时独立于 request quota（options.handshakeTimeoutMs=15000），50ms 仅约束 iso-echo 回环 RPC；本机基线与 R5 运行中该用例及全文件 37/37 通过。需产品侧 seam 才能按建议拆分两阶段 deadline。 |
| TE-10-F04 | P2 | tests/test_processing_swarm_w1_31.cpp:346-350 | [P2][测试] tests/test_processing_swarm_w1_31.cpp:346-350 删除 TpsInterpolator::fit 的 2048 控制点上限后运行本用例。2049 个点全部共线，TPS 增广矩阵的仿射块秩不足，后续求解仍会失败 | open | 不变 | 不变 | — |
| TE-10-F05 | P2 | tests/test_platform5.cpp:1085-1094 | [P2][测试] tests/test_platform5.cpp:1085-1094 实现把“有 dates、无 scene_count”从 warning 升级为 blocked，或反过来降级为 ok 但保留 issue code | open | 不变 | 不变 | — |
| TE-10-F06 | P2 | tests/test_pi_p5_probe_schema.cpp:96-133 | [P2][测试] tests/test_pi_p5_probe_schema.cpp:96-133 从 shell report here-document 删除某字段，但同一 key 仍出现在脚本其他 JSON 片段；或双方同时删除某个 lifecycle payload 字段 | open | 不变 | 不变 | — |
| TE-10-F07 | P2 | tests/test_platform_durable_sidecar.cpp:70-81 | [P2][资源泄漏][待确认] tests/test_platform_durable_sidecar.cpp:70-81,163-204 在未启用 longPathAware 的 Windows 上运行 Windows sidecars verify, recover and clean up long Unicode paths。子路径超过 MAX_PATH，但 ScratchDir 析构用未加 \\?\ 前缀的根路径递归删除， | open | 不变 | 不变 | — |
| TE-11-F04 | P2 | tests/test_provider_http.cpp:567-581 | [P2][测试][RAII] tests/test_provider_http.cpp:567-581 临时目录创建或后续 REQUIRE 失败 | open | 不变 | 不变 | — |
| TE-11-F05 | P2 | tests/test_provider_python.cpp:490-505 | [P2][测试][RAII] tests/test_provider_python.cpp:490-505 workspace 内脚本解析断言失败 | fixed | SICNU_MCP_WORKSPACE 在尾部手工恢复（中间两处 REQUIRE 失败会跳过恢复，污染后续用例） | 改用局部 RAII WorkspaceEnvGuard：析构按 saved.isNull() 精确 qunsetenv 或 qputenv 恢复原值 | 环境隔离加强，全部断言不变 |
| TE-11-F06 | P2 | tests/test_python_agent_gui_delivery.cpp:1131-1137 | [P2][安全][生命周期] tests/test_python_agent_gui_delivery.cpp:1131-1137,1275-1279 real-model branch 在 profile 安装后任一 REQUIRE 失败（工具未调用、metrics 缺失、输出错误等） | open | 不变 | 不变 | — |
| TE-11-F07 | P2 | tests/test_python_output_discard.cpp:250-254 | [P2][测试][可移植性] tests/test_python_output_discard.cpp:250-254 Windows 无 symlink privilege时，QFile::link 可退回 .lnk shortcut | open | 不变 | 不变 | — |
| TE-11-F08 | P2 | tests/test_python_runtime_packaging.py:43-53 | [P2][测试][竞态] tests/test_python_runtime_packaging.py:43-53 系统 temp 根已存在 escape，或并行进程创建/删除同名路径 | open | 不变 | 不变 | — |
| TE-11-F09 | P2 | tests/test_r14_B_runtime_providers.cpp:152-171 | [P2][测试][资源] tests/test_r14_B_runtime_providers.cpp:152-171 SICNU_HTTP_ALLOW_PRIVATE 原先已设置 | fixed | SICNU_HTTP_ALLOW_PRIVATE 手工保存恢复，且指针保存跨中间语句（非 RAII） | PrivateEnvGuard（保存存在性与原值）析构恢复原值或 unsetenv | 与原语义一致但覆盖所有出口；loopback 私网拒绝断言不变 |
| TE-11-F10 | P2 | tests/test_r14_D_vector_edit_honesty.cpp:147-177 | [P2][测试][竞态] tests/test_r14_D_vector_edit_honesty.cpp:147-177 某 case 实际 modal 数少于 budget，case 结束后剩余 timer 在下一 case 的 nested modal loop 中执行 | open | 不变 | 不变 | — |
| TE-11-F11 | P2 | tests/test_r15_B_cli_private_network.cpp:60-101 | [P2][测试][资源] tests/test_r15_B_cli_private_network.cpp:60-101 CLI 挂死或子进程继承 stdout 不退出；任一 spawn setup REQUIRE 失败 | open | 不变 | 不变 | — |
| TE-11-F12 | P2 | tests/test_r15_B_geodata_persistence.cpp:156-224 | kill-9 发布窗口测试用微秒级 sleep 推断 child 已开始工作，child 未及时调度时 40 轮都命中不了目标窗口，固定 seed 仍会假失败 | wontfix-with-reason | 不变 | 不变 | kill -9 发布窗口测试（test_r15_B_geodata_persistence.cpp:255-300）的微秒级随机 sleep 是刻意抽样 kill 时点的抖动源——若在 SIGKILL 前加“已入窗口”确定性握手，就消灭了测试刻意采样的崩溃窗口分布。固定种子 1505 下 40 轮全部命中发布窗口（本地未出现 pendingObserved 不足导致失败；基线红是 L08 词干 .tfw fixture 路径错，已在 R2 修正并实测 40 轮一致性通过）。替换为确定性握手需要产品侧 pre-rename 插桩 seam（超出测试侧改动且 src 改动不在清单产品缺陷范围内）。该文件另有环境相关的 L09 红，未将本条标 fixed。 |
| TE-11-F13 | P2 | tests/test_r15_C_provider_degradation.cpp:206-222 | [P2][测试][RAII] tests/test_r15_C_provider_degradation.cpp:206-222 测试运行前两个 env 已有值 | fixed | EnvRestore 析构无条件 qunsetenv(SICNU_MODEL_GPU / SICNU_MODEL_VRAM_MB)（测试前环境已有值时被清掉） | 构造时记录 QByteArray 与 isNull（是否存在），析构按原值/原缺失状态 qputenv 或 qunsetenv 恢复 | 环境恢复精确到原状态；VRAM 预算拒绝断言不变 |
| TE-11-F14 | P2 | tests/test_r22_workbench_ui_contract.cpp:145-179 | [P2][测试][断言] tests/test_r22_workbench_ui_contract.cpp:145-179 生产生命周期行为回归但源码文本仍保留声明 | wontfix-with-reason | 不变 | 不变 | 用例名即 'lifecycle #2339 contract: shared_ptr ownership for ...' 且标签含 [contract]，:148/:157/:167 分段声明各自的 ownership 契约（UI-09-F02 / UI-06-F02 / UI-08-F07）。这些是所有权类型与禁用原语的结构契约（shared_ptr 成员声明与禁止裸 delete），行为测试无法仅凭外部输入证明内部成员声明类型；文件测试目标即 workbench ui contract。按 source-contract 家族 D-011 保留，文件本地运行通过。 |
| TE-11-F15 | P2 | tests/test_r25_b_import_preflight.cpp:263-267 | [P2][测试][资源] tests/test_r25_b_import_preflight.cpp:263-267 netCDF fixture 成功打开 | open | 不变 | 不变 | — |
| TE-11-F16 | P2 | tests/test_r26_workbench_guided.cpp:219-254 | [P2][测试][可移植性] tests/test_r26_workbench_guided.cpp:219-254 非 Linux，或 Windows 特权 runner 可创建根盘 \proc | open | 不变 | 不变 | — |
| TE-11-F17 | P2 | tests/test_r27_t02_resume_lock.cpp:241-257 | resume-lock 测试在 worker 进入 compute 前无限等待 promise；提前返回会挂死，提前抛异常会因线程内未捕获异常而 abort，应使用有界等待并保证 release/join | open | 不变 | 不变 | — |
| TE-11-F18 | P2 | tests/test_r27_t04_classification_orphan.cpp:157-207 | [P2][测试][断言] tests/test_r27_t04_classification_orphan.cpp:157-207 重排函数、添加注释或改变字符串距离 | wontfix-with-reason | 不变 | 不变 | 用例名自带 '(source contract, #1746)'，:160-165 注释明确给出为何采用结构 pin：'A rolled-back relabel cannot be induced deterministically on a memory layer in-process' —— 回滚重标签在进程内内存图层上无法确定性诱发。注释诚实记录了权衡且按 rollBack() 位置/return/setClassDefs 相对顺序验证回滚分支先退出的核心不变量；行为化需要产品侧注入编辑提交失败的 seam（超出测试侧修复）。家族 D-011，文件本地运行通过。 |
| TE-11-F19 | P2 | tests/test_r27_t04_async_bench.cpp:175-197 | [P2][测试][竞态] tests/test_r27_t04_async_bench.cpp:175-197 首次 landing 已完成，后续 recompute 仍在跑 | open | 不变 | 不变 | — |
| TE-12-F03 | P2 | tests/test_r29_t04_completion_ledger_loop.cpp:61-64 | [P2][测试] tests/test_r29_t04_completion_ledger_loop.cpp:61-64 两个 worktree/构建目录对同一 CASE 并行运行 ctest；二者使用相同 r29_t04_ledger_loop 或 r29_t04_ledger_nopass 临时根 | fixed | CourseRoot 根目录固定 r29_t04_ledger_<tag> 且先 remove_all（跨 worktree 并行冲突） | 根目录加 random_device 后缀，并新增 ~CourseRoot() 析构 remove_all | 跨进程目录隔离与退出清理；课程闭环断言不变 |
| TE-12-F04 | P2 | tests/test_r30_t02_cancel_isolation.cpp:309-314 | 该取消隔离测试在首个 REQUIRE 失败时未 join 工作线程，会把可诊断的回归断言升级为测试进程 abort；位置 tests/test_r30_t02_cancel_isolation.cpp:309-314 | fixed | threadA 启动后到 threadA.join()（:314）之间有 REQUIRE(waitUntil(...))，超时失败栈展开 std::terminate | threadA 创建后立即声明 RAII CancelJoinGuard（析构置 cancelA=true 并 join） | 提前失败时取消并回收 worker，正常路径先 cancel 再 join 的时序不变 |
| TE-12-F05 | P2 | tests/test_r30_t01_science_e2e.cpp:44-60 | [P2][测试] tests/test_r30_t01_science_e2e.cpp:44-60,339-360 Windows 或其他非 Linux 平台运行该 CASE；两次采样均为 -1，差值为 0 | open | 不变 | 不变 | — |
| TE-13-F02 | P2 | tests/test_r30_t03_import_selection.cpp:105-108 | [P2][测试] tests/test_r30_t03_import_selection.cpp:105-108 GDAL 未编入 netCDF driver，或 GDALCreate 因 fixture/磁盘问题失败；四个 case 在 105、143、228、331 行均走该分支 | open | 不变 | 不变 | — |
| TE-13-F03 | P2 | tests/test_r31_t01_result_semantics.cpp:198-201 | [P2][生命周期] tests/test_r31_t01_result_semantics.cpp:198-201 直接运行整个 test binary（不加 Catch2 case filter，或任何复用进程的 harness）；前两个 case 返回后局部 autoLoadPaths 销毁，后续 case 若触发 layerAutoLoadRequested，旧 lambda 仍被调用 | open | 不变 | 不变 | — |
| TE-13-F04 | P2 | tests/test_r30_t06_history_action_parity.cpp:58-65 | [P2][测试] tests/test_r30_t06_history_action_parity.cpp:58-65 把一个损坏/文本 .tif 放入历史输出；artifactKind() 仅按后缀返回 Raster，面板启用 Compare 并发出 compareRequested，但 shell 的 loadRasterLayer() 无法打开 | open | 不变 | 不变 | — |
| TE-13-F05 | P2 | tests/test_r30_t07_gui.cpp:383-400 | [P2][测试] tests/test_r30_t07_gui.cpp:383-400 假设生产保存失败会截断/破坏旧 session；该 case 在触发保存前已删除旧文件，失败后又由测试亲手写回 before | fixed | CHECK 错误码 session_not_a_file（先把旧 session 文件删了建同名目录）；最后 REQUIRE(rmdir) 后由测试亲手 restored.write(before) 再 load 检查 | 不删旧文件，对 session 目录设只读权限（RAII DirPermGuard 恢复）注入真实写失败 → CHECK 错误码 session_write_failed、summary 含 'left intact'；直接读取磁盘上生产留下的 session 文件 CHECK(onDisk.readAll() == before)，不再由测试重写 | 消除'测试自己写回旧字节'的假证据；真实验证生产 QSaveFile 预发布失败不破坏旧文件，oracle 显著增强 |
| TE-13-F06 | P2 | tests/test_r30_t05_journal_read_bound.cpp:32-40 | [P2][资源/竞态] tests/test_r30_t05_journal_read_bound.cpp:32-40 两个进程并发运行同一 case（并行 ctest 分片、重复运行、CI 重试），或同一 case 连续运行；两者得到同一目录并互相删除。三个 case 分别留下约 64 MiB、64 MiB、8 MiB 文件 | fixed | uniqueTempDir 用 hash(tag) 固定目录、互相 remove_all，且 64/64/8 MiB 文件每次运行遗留 | 目录名加入 random_device 与原子计数 + 静态 DirCleanupRegistry 进程退出时 remove_all | 并行进程互不删目录且磁盘大文件用后回收；journal 读上限断言不变 |
| TE-13-F07 | P2 | tests/test_r31_t01_workflow_resume.cpp:121-137 | [P2][生命周期] tests/test_r31_t01_workflow_resume.cpp:121-137 worker 已进入 release.acquire() 后，QDir::setCurrent(other.path()) 失败（或该 REQUIRE 与 release 之间任何致命断言触发） | fixed | release.release() 之前执行三个 REQUIRE（含 QDir::setCurrent(other.path())），失败展开使 worker 永久阻塞在 release.acquire() 且 CWD 残留被改 | 记录切换前 cwd，声明 RAII GateAndCwdGuard（析构 release 信号量并 QDir::setCurrent(cwd)） | 信号量多 release 一次对局部 QSemaphore 无副作用；正常执行顺序与断言不变 |
| TE-13-F08 | P2 | tests/test_r30_t04_wait_boundaries.cpp:189-201 | [P2][测试] tests/test_r30_t04_wait_boundaries.cpp:189-201 回归让未知 task id 也等待完整 timeout 再返回；100ms 仍远小于 400ms，测试通过 | open | 不变 | 不变 | — |
| TE-13-F09 | P2 | tests/test_r30_t03_vrt_prepare_control.cpp:199-223 | [P2][测试] tests/test_r30_t03_vrt_prepare_control.cpp:199-223 实现先启动第二个 warp，随后在 warp 内部因 cancel flag 退出且尚未发出完成回调；计数仍为 1 | open | 不变 | 不变 | — |
| TE-14-F01 | P2 | tests/test_r33_t01_sentinels.cpp:273 | SAR sentinel 测试在读取 intersect 输出后未检查向量尺寸即索引 [0]/[7]，会把输出读取失败变成测试进程 UB；位置 tests/test_r33_t01_sentinels.cpp:271-274 | fixed | readBand 返回空向量时直接 REQUIRE(std::isnan(velocityI[0])) 与 velocityI[7]（越界 UB） | 索引前增加 REQUIRE( velocityI.size() == static_cast<size_t>( kN ) * kN ); | 新增尺寸前置断言，后续数值断言原样保留，oracle 只增不减 |
| TE-14-F02 | P2 | tests/test_r33_t01_median_large.cpp:240 | [P2][ocr:测试][同类:6] tests/test_r33_t01_median_large.cpp:240 all-NaN section 中 runMedian() 只确认输出文件存在；若 GDAL 打开或读波段失败，readRaster() 返回空向量，range-for 执行零次 | open | 不变 | 不变 | — |
| TE-14-F03 | P2 | tests/test_r31_t03_guide_packaging.py:64 | [P2][ocr:测试][同类:14] tests/test_r31_t03_guide_packaging.py:64 安装目标被改错、install(FILES ...) 命令被注释，或文件名/目标路径仅出现在其他命令或注释中；子串仍存在，测试通过 | wontfix-with-reason | 不变 | 不变 | 测试检查的不是纯源码文本，而是生成构建产物 cmake_install.cmake（:64-70，且注释 :61-63 明确解释“生成安装脚本是权威构建产物、静默跳过会漏掉 configure 错误”）；紧邻其后 :75-100 已做 relocated-install 字节复制与校验和保真行为验证（模拟安装前缀拷贝并核对 sha256）。安装规则子串在生成脚本中属 CMake install 契约 pin 家族；更严格的 AST 解析 CMake 语法需引入解析器超出测试修复范围。本地 test_r31_t03_guide_packaging 基线通过。 |
| TE-14-F04 | P2 | tests/test_r32_t05_ops_sdk.cpp:628 | [P2][ocr:测试][同类:2,15] tests/test_r32_t05_ops_sdk.cpp:628 生产 src/sdk/exprs/plugin_package.cpp:528 的 builder["stackLimit"] = 16 若被删除或提高到 40 以上，40 层数组会被默认 reader 正常解析，随后仍因 !store.isObject() 被拒绝；上述三个断言全部保持通过 | open | 不变 | 不变 | — |
| TE-14-F05 | P2 | tests/test_r32_t02_feather_rows.cpp:676 | [P2][ocr:测试] tests/test_r32_t02_feather_rows.cpp:676 engine 对一个 all-NoData tile 错误执行 forward，但仍把 core 标成 NoData、保持 tilesSkippedNoData == 2，并报告 tilesProcessed == 1 | open | 不变 | 不变 | — |
| TE-15-F01 | P2 | tests/test_r33_t02_wire_admission.cpp:424 | [P2][测试] tests/test_r33_t02_wire_admission.cpp:424 设置 SICNU_FORCE_OFFLINE=1，或主机无法创建 loopback TCP 探针；测试进程返回 77，CTest 将该 CASE 记为失败 | open | 不变 | 不变 | — |
| TE-15-F02 | P2 | tests/test_r35_t04_chunk_contracts.cpp:264 | [P2][测试] tests/test_r35_t04_chunk_contracts.cpp:264 高负载 CI 上线程调度超过 50ms，cancel 先于线程 park；pop/push 因 m_cancelled/m_closed 直接返回 false，断言仍通过 | open | 不变 | 不变 | — |
| TE-15-F03 | P2 | tests/test_r33_t06_preview_identity.cpp:169 | [P2][测试] tests/test_r33_t06_preview_identity.cpp:169 preview worker 卡死、pool 未调度 fence task，或线程创建失败；测试线程永久自旋，最终只能由 CTest 默认 300s 外层超时终止 | fixed | fence() 内 while(done==0) 无超时上界自旋，worker 卡死/调度失败则永久挂死只能等外层 CTest 超时 | fence 返回 bool 并在 10s QElapsedTimer 预算内自旋；两处调用点 REQUIRE(fence(pool)) 使超时成为明确断言失败 | 正常路径行为不变，超时由静默挂死改为快速带名失败；测试文件全 15 用例通过 |
| TE-16-F02 | P2 | tests/test_radiometric_transition.cpp:298 | [P2][契约][测试] tests/test_radiometric_transition.cpp:298 按 ADR 0158 补齐直接 Radiance→Boa 边；isLawfulEdge 返回 true，本用例立即失败 | wontfix-with-reason | 不变 | 不变 | 这是**刻意的 ADR 偏差 conscious-diff 门**：用例注释 :292-297 明文写道“ADR 0158 declares a direct Radiance → BoaReflectance edge…This implementation has no such step…Pinning the detour makes the deviation visible: adding the direct edge later intentionally breaks this case and forces a conscious update.” 清单所担心的“补齐直接边后本用例立即失败”正是该测试的设计目的（强迫人工同步实现与 ADR）。删除或放宽它等于静默放过未经审视的实现-ADR 漂移；改为允许直连需先在 ADR/产品层决策补齐直连边，非测试债清偿范围。本地该用例通过。 |
| TE-16-F03 | P2 | tests/test_recipe_operator_contract.cpp:137 | [P2][测试][同类:12] tests/test_recipe_operator_contract.cpp:137 使任意一个 shipped recipe JSON 损坏、超过 8 MiB、版本不支持或 recipe_id 类型错误；reload() 把它写入 loadProblems() 并继续加载其余文件 | open | 不变 | 不变 | — |
| TE-16-F04 | P2 | tests/test_results_panel_preview_dnd.cpp:313 | [P2][测试] tests/test_results_panel_preview_dnd.cpp:313 worker 尚未开始，或首个文件尚未开始复制时 cancel 已置位；测试仍看到 cancelled 并通过 | wontfix-with-reason | 不变 | 不变 | 现有用例在取消前已 REQUIRE(panel.exportRunningForTest())（:317，证明导出确实在运行态）并在取消后遍历 progress 列表 REQUIRE(sawCancelled)（:325-331，证明结果条目真实呈现 'cancelled' 而非其它终态）。建议在点击取消前等待首个文件落盘以证明复制已开始，但 4 个 16 MiB 共 64 MiB 拷贝在本地 NVMe 上极快，等待首个产物落盘会把原本稳定的取消窗口变成高概率已完成全部拷贝的假红竞态（实测/分析拷贝时延 << 产物枚举+事件回合延迟）。消除该竞态需要产品侧首字节复制回调 seam（非测试债机械修复）。 |
| TE-16-F05 | P2 | tests/test_science_context_broker.cpp:443 | [P2][生命周期][测试] tests/test_science_context_broker.cpp:443 hits.size()/total/truncated 任一断言失败，栈上 broker 已析构，但全局 shared broker 仍指向它 | fixed | setSharedBrokerForTest(&broker) 后靠末尾手动 setSharedBrokerForTest(nullptr)，三条 REQUIRE 任一失败会留下指向已析构栈对象的悬垂全局指针 | 改由局部 RAII BrokerReset 析构置 nullptr（覆盖所有出口） | 全局状态生命周期清理，三条数值断言不变 |
| TE-16-F06 | P2 | tests/test_schema_form_4.cpp:536 | [P2][生命周期][测试] tests/test_schema_form_4.cpp:536 blocker 启动后任一前置断言失败（例如 form 未生成 combo），栈展开进入 QThreadPool 析构；worker 仍在等永不置位的 release | fixed | releaseBlocker 仅在正常流程 :565 置 true，之后 :567 等 REQUIRE 前若 :543/551 失败展开则 blocker 死循环 → QThreadPool 析构卡死 | 在 pool.start 前声明 RAII BlockerReleaseOnExit（析构先 flag.store(true) 再 pool.waitForDone()） | 守卫析构早于局部 QThreadPool pool 析构，保证失败展开时先放锁排空；所有行为断言不变 |
| TE-16-F07 | P2 | tests/test_runtime_observability_dialog.cpp:192 | [P2][测试][同类:14] tests/test_runtime_observability_dialog.cpp:192 无害注释或标识符包含 clear 即使行为完全只读也会失败；反之，通过别名、封装或拆分字符串发出的 destructive call 仍可通过 | wontfix-with-reason | 不变 | 不变 | 用例名即 'source carries no destructive widget calls'，是注释明示的 Completion gate 3 只读源码门禁（:201 'zero matches for the no-write scan'）；紧邻上一用例（:185-189）已做行为级只读刷新断言（refreshForTests 后 activeAlertsForTests 为空）。源码门禁按 D-011 保留。 |
| TE-16-F08 | P2 | tests/test_runtime_observability_dialog.cpp:148 | [P2][路径编码] tests/test_runtime_observability_dialog.cpp:148 Windows 用户名、temp 或 repo 路径含中文/非 ANSI 字符；QString::toStdString() 产生 UTF-8，而 Windows 窄流按 ANSI 代码页解释 | open | 不变 | 不变 | — |
| TE-17-F04 | P2 | tests/test_selection_context.cpp:506 | [P2][测试] tests/test_selection_context.cpp:506 进入 identical pipeline node announcements do not reschedule，此时 spy.count() 已经为 2 | open | 不变 | 不变 | — |
| TE-17-F05 | P2 | tests/test_scientific_planner_ir.cpp:214 | [P2][测试] tests/test_scientific_planner_ir.cpp:214 detection 或 map_product 的映射在生产代码中退化为空字符串，但 projection 仍输出对应 warning | open | 不变 | 不变 | — |
| TE-17-F06 | P2 | tests/test_stac_cog_validation.cpp:143 | 一次性 JSON fixture 在验证提前返回时先 join 阻塞在 accept 的线程，会把本可报告的测试失败变成测试进程挂死；位置 tests/test_stac_cog_validation.cpp:143-169 | not-reproduced | 不变 | 不变 | OneShotJsonServer 线程主循环 waitForNewConnection(200) 为 200ms 超时轮询且每轮先查 !m_stop.load()，析构置 m_stop 后 join 最多 200ms 退出；socket 的 waitForReadyRead/waitForBytesWritten/waitForDisconnected 均有 5000ms 上限（:151-174）。不存在无限阻塞 accept 导致 join 挂死的路径；本机基线 test_stac_cog_validation 全通过。 |
| TE-17-F07 | P2 | tests/test_startup_loaders.cpp:27 | [P2][并发] tests/test_startup_loaders.cpp:27（同类：共享临时目录） 两个 worktree/CI shard 同时运行同名测试 | fixed | makeTempDir(name) 固定目录名，两个 worktree/进程互相 remove_all 同名目录 | makeTempDir 名加 random_device+原子计数后缀并注册到静态 Registry 退出时清理 | 跨进程唯一目录；加载断言不变（本文件 loadProblems 相关另条 TE-17-F13 另行处置） |
| TE-17-F08 | P2 | tests/test_spatial_notifications_tool.cpp:143 | [P2][生命周期] tests/test_spatial_notifications_tool.cpp:143 REQUIRE(result.success) 或文件存在断言失败；或运行前已存在 SICNU_MCP_WORKSPACE | fixed | sicnu_test::setEnv 覆盖 SICNU_MCP_WORKSPACE 后末尾手工 unsetEnv：中途 REQUIRE 失败不清理，且运行前已有该变量值时被错误清除；store 也未在失败时 close | 改用可移植层既有 sicnu_test::ScopedEnv（自动保存/恢复原值或恢复未设置）+ RAII StoreCloseGuard 关闭 NotificationStore | 复用 tests/support/sicnu_test_portability.h 既有 ScopedEnv（不新增助手）；工具成功与 DB 存在断言不变 |
| TE-17-F09 | P2 | tests/test_session_window_wiring.cpp:112 | [P2][测试] tests/test_session_window_wiring.cpp:112 safe-mode 用例中任意 REQUIRE 失败；或 registry 在测试进程中本来为空 | fixed | setSafeModeActive(true) 后 :116 REQUIRE_FALSE(fx.window.hasPluginHost()) 失败则跳过 :122 setSafeModeActive(false)，污染后续所有用例 | setSafeModeActive(true) 后立即声明 RAII SafeModeResetGuard（析构 setSafeModeActive(false)） | 安全模式全局开关覆盖所有出口；hasPluginHost 与 registry 空断言不变 |
| TE-17-F10 | P2 | tests/test_scripts_swarm_w4_69.cpp:106 | [P2][测试] tests/test_scripts_swarm_w4_69.cpp:106 运行 export lab map MCP: empty content and broken pipe are typed failures | open | 不变 | 不变 | — |
| TE-17-F11 | P2 | tests/test_surface_e2e.cpp:120 | [P2][测试] tests/test_surface_e2e.cpp:120 malformed request 后、错误响应前插入任意不带 id 的 notification | not-reproduced | 不变 | 不变 | test_surface_e2e.cpp readResponse（:103-128）的循环契约就是'读到指定 id 的响应为止，其余帧收集到 notifications'：对 id 不匹配的帧显式 REQUIRE_FALSE(contains("id")) 且 REQUIRE(method 为字符串) 后 append 并继续循环。错误响应前插入不带 id 的 notification 已被现有代码正确处理；test_surface_e2e 本机基线全通过。 |
| TE-17-F12 | P2 | tests/test_spectral_library_data.cpp:596 | [P2][边界] tests/test_spectral_library_data.cpp:596（同类:4；旧账 R1/189-01） shipped spectrum 数组短于 361 项 | open | 不变 | 不变 | — |
| TE-17-F13 | P2 | tests/test_startup_loaders.cpp:100 | [P2][测试] tests/test_startup_loaders.cpp:100 template/capability loader 静默丢弃全部坏文件且不记录 loadProblems | open | 不变 | 不变 | — |
| TE-17-F14 | P2 | tests/test_spectral_library_dialog.cpp:137 | [P2][测试] tests/test_spectral_library_dialog.cpp:137 Windows 目录权限语义、root 用户或其他可绕过目录写权限的环境 | open | 不变 | 不变 | — |
| TE-18-F01 | P2 | tests/test_verification_failure_11.cpp:182-197 | [P2][测试] tests/test_verification_failure_11.cpp:182-197 RSOperatorRegistry::create(id) 对 io:translate、io:warp 或 rs:band_ratio 返回空指针时，F4 的 DYNAMIC_SECTION 解空指针 | open | 不变 | 不变 | — |
| TE-18-F02 | P2 | tests/test_workflow_cancel.cpp:310-328 | [P2][生命周期] tests/test_workflow_cancel.cpp:310-328 cancelRun 返回 false、终态超时或 states.contains("Canceled") 失败，REQUIRE 提前展开栈；单例 WorkflowRunCoordinator 仍持有捕获已销毁 states/statesMutex 的回调 | fixed | QObject::connect 后多处 REQUIRE 在 QObject::disconnect(connection)（:328）之前，失败展开使单例 coordinator 继续持有捕获栈上 states/statesMutex 的 lambda | connection 建立后立即声明 RAII ConnectionGuard（析构 QObject::disconnect），保留原 :328 显式 disconnect（重复 disconnect 幂等） | 消除失败路径悬垂回调，状态机与日志断言不变 |
| TE-18-F03 | P2 | tests/test_workflow_checkpoint_cache.cpp:448-468 | checkpoint cancel-race 测试在 join 前有多个 REQUIRE，失败展开时 joinable canceler 析构会 abort 测试进程；位置 tests/test_workflow_checkpoint_cache.cpp:449-468 | fixed | canceler 线程创建后至 canceler.join()（:468）之间有多处 REQUIRE（含 :460/:461），失败展开触发 joinable std::thread 析构 → std::terminate | 线程创建后立即声明 RAII ThreadJoinGuard（析构 if (t.joinable()) t.join()） | 把失败时的进程 abort 变为可报告的断言失败；正常路径 join 与全部回归断言不变 |
| TE-18-F04 | P2 | tests/test_tool_type_fuzz.cpp:197-205 | [P2][测试] tests/test_tool_type_fuzz.cpp:197-205 layout:create 的 required name="x" 保持合法，optional page_size 被替换为 object/array/int/bool；生产实现把非字符串 page_size 当作缺省 "A4"，随后 createLayout("x", ...) 成功 | open | 不变 | 不变 | — |
| TE-18-F05 | P2 | tests/test_temporal_operators_10.cpp:583 | [P2][边界] tests/test_temporal_operators_10.cpp:583 被测 CSV 输出回归导致 valid_count 列被删除或改名，indexOf 返回 -1，随后访问 cols[-1] | open | 不变 | 不变 | — |
| TE-18-F06 | P2 | tests/test_workflow_run_coordinator.cpp:234-248 | [P2][测试] tests/test_workflow_run_coordinator.cpp:234-248 共享 CI 主机一次 >100 ms 的调度抢占发生在 runs()/runForPipeline()/explainDump() 三次查询期间 | open | 不变 | 不变 | — |
| TE-18-F07 | P2 | tests/test_vendored_swarm_w6b_05.cpp:53-72 | [P2][测试] tests/test_vendored_swarm_w6b_05.cpp:53-72；tests/test_tests_swarm_w3_23.cpp:11-28 生产代码保留这些字符串但改变比较方向、把检查移到分配之后、或让 CMake helper 忽略 SKIP_RETURN_CODE；测试仍绿 | wontfix-with-reason | 不变 | 不变 | 断言对象是 src/core/qgsziputils.cpp（QGIS 上游源码，GOAL 列为 Read-only）及 tests/CMakeLists.txt helper 的源码契约 pin（带 F-VD-core-04-01/02/03 标记的源扫描用例）。清单指出的比较方向/分配次序回归需构造特定畸形 ZIP 包做行为级解压测试——test_core_swarm_w2_03.cpp:264 已有行为级解压垃圾条目+句柄泄漏测试，而 zip 尺寸上限的运行时大对象构造代价高。源码 pin 属 D-011 家族，文件本地运行通过。 |
| TE-19-F02 | P2 | tests/agent/test_mcp_prompts_schema.cpp:635 | [P2][路径编码] tests/agent/test_mcp_prompts_schema.cpp:635 Windows 用户目录或临时目录含非 ASCII 字符（如中文用户名）；QTemporaryDir 返回 Unicode 路径，toStdString() 产生 UTF-8，而 MSVC 窄字符 ofstream / filesystem::path(std::string) 按本地 ANSI 代码页解释 | open | 不变 | 不变 | — |
| TE-19-F03 | P2 | tests/support/modal_watchdog.cpp:626 | [P2][测试] tests/support/modal_watchdog.cpp:626 offscreen GUI 测试回归导致 modal exec() 永久阻塞；watchdog 在约 6 秒后点击 Discard 或 reject，测试随后继续执行 | open | 不变 | 不变 | — |
| TE-02-F04 | P3 | tests/test_agent_swarm_w4_13.cpp:95-113 | 非 Unix 分支只有 CHECK(true)，Windows 上 FIFO 回归静默消失（建议：用平台能力明确 skip 并记录原因，或增加跨平台非普通文件 seam） | already-fixed | 不变 | 不变 | 外层 #ifndef _WIN32 已包住整个 FIFO TEST_CASE（:95 与 :114-116），Windows 不再注册该用例（注释标记 X-TE-01-F09）；当前 :99-112 内已不存在 CHECK(true)，清单描述的空 CHECK(true) 形态在 master 上不存在。 |
| TE-02-F05 | P3 | tests/test_agent_swarm_w4_11.cpp:203-220 | causes 缺失或非数组时整个断言被跳过，仍算通过（建议：先 REQUIRE(doc["causes"].isArray())，再检查 warning 不在其中） | fixed | if (doc.isMember("causes") && doc["causes"].isArray()) 包裹循环：causes 缺失或非数组时零断言通过 | REQUIRE(doc.isMember("causes")); REQUIRE(doc["causes"].isArray()); 再循环 CHECK(code != "some_warning") | 按 SUG 先钉住 causes 存在且为数组（本机 explainDecisionChain 实际返回该数组，15 组中该用例通过），消除条件跳过 |
| TE-02-F06 | P3 | tests/test_app_swarm_p2_georef.cpp:20-37 | 修改全局 QSettings::setPath 后未恢复，并把默认格式硬编码为 NativeFormat（建议：保存并恢复原 format/path，或用 scope guard） | fixed | setPath/setDefaultFormat 后末尾硬编码 setDefaultFormat(NativeFormat) 且不恢复原 IniFormat path，中途 CHECK 抛异常不执行 | 保存 prevFormat 与 prevIniDir（QSettings 三元构造 fileName 父目录）并用 SettingsScopeGuard 析构恢复 | 精确恢复原默认格式与原 IniFormat 路径，而非假定 NativeFormat；syncZoom 三态断言不变 |
| TE-02-F07 | P3 | tests/test_app_swarm_w1_09.cpp:351-357 | 用 processEvents + 10 秒轮询等待曲线完成，而非完成回调（建议：连接曲线完成信号并用有界 QEventLoop/QSignalSpy） | wontfix-with-reason | 不变 | 不变 | 建议改用完成信号等待，但核查产品头文件：QgsClassificationMainWindow::recomputeSpectralCurves() 所在类 signals: 段仅有 requestLoadToMainMap（qgsclassificationmainwindow.h:139-140），无曲线计算完成信号；RsSpectralCurveWidget 亦未暴露完成信号。添加产品信号属产品 API 改动。现有等待并非盲睡：是带 10s 硬超时 REQUIRE(timer.elapsed() < 10000) 的有界事件泵循环，完成后另有 REQUIRE(size==1) 与三条 bandMeans 精确数值断言兜底，超时与结果错误都会失败。本地 7/7 通过。 |
| TE-02-F08 | P3 | tests/test_app_swarm_w4_18.cpp:135-139 | 全局 sForceRasterizeGeometriesFailure 手动恢复，异常时污染后续用例（建议：用 RAII scope guard 恢复旧 hook） | fixed | 手动恢复 sForceRasterizeGeometriesFailure（异常时跳过恢复污染后续用例） | HookRestoreGuard RAII 保存旧 hook 并在析构恢复 | hook 清理覆盖异常/断言路径；failed.ok 与错误文案三条断言不变 |
| TE-02-F09 | P3 | tests/test_app_swarm_w4_19.cpp:171-204 | fake executor 返回 task id 17 且未提供 cancel hook；session 析构回退到真实 TaskCenter::cancelTask(17)（建议：提供 fake cancel，或显式结束 pending task，避免触碰 singleton 中同 id 任务） | fixed | customExec 只提供 submit 返回 17L 不提供 cancel；session 析构回退真实 TaskCenter::cancelTask(17) | 增加 customExec.cancel = [](long taskId){ return taskId == 17L; }（rs_georeferencing_session.cpp:504 确认 mCustomExecutor.cancel 非空即优先走 fake） | 消除对进程单例 TaskCenter 中同 id(17) 任务的误取消；single-flight 拒绝断言不变 |
| TE-03-F08 | P3 | tests/test_cartography_quality.cpp:608 | [P3][测试] tests/test_cartography_quality.cpp:608 把 repair 的上限从 10 回退到更小值，或 swarm fixture 提前收敛 | fixed | CHECK(highResult.output["iterations"].asInt() <= 10)（上限回退或提前收敛都通过；fixture 实际 6 轮即收敛） | 保留 iterations<=10 且新增 >=1；新增 midInput(max_iterations=3) 断言 midResult.output["iterations"].asInt() == 3 | 实测 swarm fixture 在 99 预算下第 6 轮即收敛（原“非收敛”注释过时），故用预算 3 的半途停止（精确 ==3）证明迭代预算机制真正在修复中途生效；预算回归无视 budget 直接失败。test_mapspec 全 248 用例通过 |
| TE-03-F09 | P3 | tests/test_challenger_m2_1_harness.cpp:612-613 | [P3][测试] tests/test_challenger_m2_1_harness.cpp:612-613,698-699 execute() 吞掉 ChunkCancelled 并正常返回 | fixed | try { run.execute(cancel, cb); } catch (const ChunkCancelled &) {}（execute 若吞掉 ChunkCancelled 正常返回，空 catch 体照常通过） | bool sawCancelled = false; try { run.execute(...); } catch (const ChunkCancelled &) { sawCancelled = true; } HARNESS_ASSERT(sawCancelled, "ChunkCancelled must propagate out of execute()"); | 原注释即声明'expected: ChunkCancelled propagates out of execute()；其它行为是真缺陷必须失败'，但代码从未检查异常确曾抛出；新断言让注释契约真正可失败，oracle 增强 |
| TE-04-F07 | P3 | tests/test_conversation_list.cpp:365-373 | [P3][测试] tests/test_conversation_list.cpp:365-373 测试进程退出；若 target 初始化了任何 QGIS global，函数静态 QApplication 的 atexit 析构顺序存在风险 | fixed | 函数内 static QApplication application(argc, argv) 栈静态对象在 atexit 析构（锚点 365-373 漂移至 :36），若 QGIS 全局对象后构造先析构存在析构序风险 | 改为堆分配进程驻留 `static auto *application = new QApplication(argc, argv);`（先判 instance() 幂等创建不变） | 消除 atexit 析构顺序风险；QGIS 测试 sanitizer lane 已统一 detect_leaks=0（tests/CMakeLists.txt:131-132）。本机全文件 1/1 通过 |
| TE-04-F08 | P3 | tests/test_conversation_checkpoint_store.cpp:25-32 | [P3][资源泄漏] tests/test_conversation_checkpoint_store.cpp:25-32；tests/test_conversation_fork_export.cpp:34-41 任一新 conversation test case 结束 | wontfix-with-reason | 不变 | 不变 | test_conversation_checkpoint_store.cpp:25-32 与 test_conversation_fork_export.cpp:34-41 的 application() 均为幂等进程级 QCoreApplication（先查 instance() 再创建）；同 TE-05-F07 的退出期析构序与 LSAN 约定依据。 |
| TE-04-F09 | P3 | tests/test_chunk_resume_11.cpp:105-110 | [P3][边界] tests/test_chunk_resume_11.cpp:105-110 SICNU_TEST_CRASH_AFTER 为超长数字串（超出 int 范围） | fixed | 纯数字校验后用 std::atoi 解析超长数字串——超出 int 范围属未定义行为/钳制不确定 | 改用 std::from_chars 解析到 int，检查 ec==std::errc()、解析指针到达末尾且 k>0，否则 _Exit(65) | from_chars 对溢出明确返回 result_out_of_range 且不修改目标值，消除 atoi 溢出问题；坏 harness 输入退出码 65 契约不变 |
| TE-04-F10 | P3 | tests/test_contract_fuzz_paths.cpp:103-105 | [P3][UB] tests/test_contract_fuzz_paths.cpp:103-105 执行 independentlyContained | fixed | independentlyContained 把 char* reinterpret_cast 为 const char8_t* 构造 u8string 读取——char8_t 非标准别名类型，存在 strict-aliasing UB | 改为逐字节 push_back(static_cast<char8_t>(static_cast<unsigned char>(ch))) 拷贝构造 u8string（不用 reinterpret_cast） | 字节序列完全一致但消除别名 UB；independentlyContained 的全部路径判定逻辑不变。文件 4/4 通过 |
| TE-04-F11 | P3 | tests/test_cli_batch_manifest.cpp:431-453 | [P3][资源] tests/test_cli_batch_manifest.cpp:431-453 中间 REQUIRE 失败 | fixed | Unicode manifest 用例手工 fs::create_directories(root) + 末尾 fs::remove_all(root)（中途 REQUIRE 失败泄漏目录） | 改用文件内既有 RAII ScopedTempDir tmp（析构 remove_all），删除尾部手工清理 | 清理方式变更，测试断言（exitCode==5/6 与错误消息）逐条不变 |
| TE-04-F12 | P3 | tests/test_contract_census_11.cpp:354-384 | [P3][竞态] tests/test_contract_census_11.cpp:354-384；tests/test_contract_fuzz_payload.cpp:1032-1035 两个重叠的测试进程运行同一 case（例如重叠 ctest 调用） | fixed | 固定 sicnu-census-unknown-runtime-test 与 sicnu-fuzz-manifest 目录先 remove_all（重叠测试进程互删） | 两处改用 random_device 后缀根目录 + 局部 RAII RootGuard/DirGuard 析构清理 | 并行隔离且清理覆盖失败路径；census/模糊测试断言不变 |
| TE-04-F13 | P3 | tests/test_core_swarm_w2_01.cpp:117-134 | [P3][全局状态] tests/test_core_swarm_w2_01.cpp:117-134 findFile 回归并改变 CWD，或断言失败提前退出 | fixed | 用例验证 findFile 不改 CWD（CHECK(QDir::currentPath()==originalCwd)），但若产品回归真的改了 CWD，失败测试会把错误 CWD 留给后续所有用例 | 测试入口声明 RAII CwdGuard（析构 QDir::setCurrent(originalCwd)） | 保留原 CWD 检查（仍能抓住产品回归并判失败），但把污染限制在本用例内 |
| TE-04-F14 | P3 | tests/test_core_swarm_w2_02.cpp:203-215 | [P3][测试] tests/test_core_swarm_w2_02.cpp:203-215；tests/test_core_swarm_w2_08.cpp:537-550 旧对象被替换但未释放 | fixed | 仅 CHECK(property.transformer() == second)，未验证用例标题承诺的 releases previous transformer | TrackingTransformer（析构置外部 bool 标志）：替换后 CHECK(firstDeleted)、CHECK_FALSE(secondDeleted)，property 离开作用域后 CHECK(secondDeleted) | oracle 显著增强：现在真正断言旧对象被释放与新对象被持有（注：清单提到的次级位置 test_core_swarm_w2_08.cpp:537-550 在当前 master 不存在——该文件仅 82 行且无 transformer 用例，已核实） |
| TE-04-F15 | P3 | tests/test_core_swarm_w2_02.cpp:188-200 | [P3][竞态] tests/test_core_swarm_w2_02.cpp:188-200 另一进程/用户创建同名目录，或 bug 创建后测试失败 | fixed | settings.outputDirectory 固定 /tmp/w2_02_never_created，预先存在同名目录或被他人创建时使 CHECK_FALSE(exists) 假失败 | 放入新建空 QTemporaryDir uniqueParent 下的子路径 filePath("w2_02_never_created") | 父目录每次全新保证子路径初始不存在；拒绝动画导出与 # 错误断言不变 |
| TE-04-F16 | P3 | tests/test_core_swarm_w2_03.cpp:191-202 | [P3][测试] tests/test_core_swarm_w2_03.cpp:191-202 malformed 输入被静默接受，或 valid 输入未加载 | fixed | loadConfigString 两次后仅 SUCCEED(...)（无状态检查：malformed 被接受或 valid 未加载都绿） | 前置 setSslPeerVerifyDepth(77)，两条 malformed 输入后 CHECK(depth == 77)（拒绝且未改状态），合法输入后 CHECK(depth == 2)（成功加载） | 对照 qgsauthconfig.cpp:388-402 的早退点在赋值之前、合法解析 depth 来自 peerverify[1]；用真实 getter 断言替换恒过 SUCCEED，oracle 显著增强 |
| TE-04-F17 | P3 | tests/test_core_swarm_w2_03.cpp:271-279 | [P3][死代码] tests/test_core_swarm_w2_03.cpp:271-279 编译该新测试文件 | fixed | dirEntries 列表声明并被 append 64 次但全文件从未读取（死数据） | 删除 dirEntries 声明与 append（保留 entries 与原有 fd 句柄泄漏检查 CHECK(fdCount()-fdsBefore <= 3)） | 纯死代码清理，所有行为与句柄泄漏断言不变 |
| TE-04-F18 | P3 | tests/test_core_swarm_w2_07.cpp:426-441 | [P3][测试] tests/test_core_swarm_w2_07.cpp:426-441 移除 mMutex 锁但保留功能结果 | wontfix-with-reason | 不变 | 不变 | “移除 mMutex 锁但保留功能结果”属于数据竞争（data race）缺陷：并发读写 QMap 哈希表在 C++ 内存模型下是 UB，功能结果在大多数运行下仍可能碰巧正确。无 TSan 时写多线程压测既不能确定性地暴露数据竞争，又会引入偶发崩溃 flake；当前文件（61 行，锚点 426-441 已漂移）的功能一致性断言（cache.hasAnyCacheImage/dependentLayers 与 clear 后失效）已正确覆盖缓存行为本身。竞争检测应归 TSan sanitizer lane（仓库已有 sanitizer 预设）。文件本地运行通过。 |
| TE-04-F19 | P3 | tests/test_core_swarm_w5_01.cpp:439-453 | [P3][全局状态] tests/test_core_swarm_w5_01.cpp:439-453 start 成功后的任一 CHECK 失败或异常 | not-reproduced | 不变 | 不变 | 符号重定位失败（对象在 master 不存在）：锚点 test_core_swarm_w5_01.cpp:439-453 当前是 qgis.h PolyhedralSurfaceZM / UseLowerZoomLevelTile / SIP_SKIP 的 source-contract 用例；全文件 689 行内 grep `start(` / `.start(` **零命中**（文件全为源码文本契约断言，无进程/服务/定时器 start 调用）。清单摘要“start 成功后的任一 CHECK 失败或异常”所描述的生命周期用例不在当前文件（疑 OCR 输入快照中其它文件的片段被错配行号）。本机基线该文件 45/45 通过，本轮未修改文件。 |
| TE-04-F20 | P3 | tests/test_core_swarm_w5_01.cpp:679-963 | [P3][测试] tests/test_core_swarm_w5_01.cpp:679-963 clang-format 或无关格式调整 | open | 不变 | 不变 | — |
| TE-05-F08 | P3 | tests/test_data_swarm_w1_14.cpp:88 | [P3][测试] tests/test_data_swarm_w1_14.cpp:88 该 CASE 结束后继续运行同二进制后续 CASE 或进程退出 | open | 不变 | 不变 | — |
| TE-05-F09 | P3 | tests/test_ensemble_scene.cpp:249 | [P3][测试] tests/test_ensemble_scene.cpp:249 输出数据集能打开，但某个 band 的 RasterIO 失败 | open | 不变 | 不变 | — |
| TE-05-F10 | P3 | tests/test_execution_plane_9.cpp:1430 | [P3][测试] tests/test_execution_plane_9.cpp:1430 markTaskCompleted 与 store 调用之间出现含花括号的注释/字符串，或锁作用域重构但行为不变 | open | 不变 | 不变 | — |
| TE-05-F11 | P3 | tests/test_diagnostics_bundle_redaction.cpp:388 | [P3][测试] tests/test_diagnostics_bundle_redaction.cpp:388 zip packer 从 STORE 改为 DEFLATE，或 secret 未 redact 但被压缩 | open | 不变 | 不变 | — |
| TE-05-F12 | P3 | tests/test_dual_viewport_sync.cpp:216 | [P3][测试] tests/test_dual_viewport_sync.cpp:216 primary.setExtent(30,30,40,40) 后立即调用 | open | 不变 | 不变 | — |
| TE-06-F05 | P3 | tests/test_geometry.cpp:178-190 | [P3][资源泄漏] tests/test_geometry.cpp:178-190 GDALCreate 成功后任一 REQUIRE 失败，或 OGR_L_CreateField/OGR_L_CreateFeature 失败，栈展开跳过后续 GDALClose/OGR_Fld_Destroy/OGR_F_Destroy | open | 不变 | 不变 | — |
| TE-06-F06 | P3 | tests/test_fusion_quality_report.cpp:312-330 | [P3][测试] tests/test_fusion_quality_report.cpp:312-330 若 fork 时 Qt/QGIS 已有后台线程或持锁，子进程继承不可用锁，随后调用 QFile、std::string 等非 async-signal-safe 操作可能死锁 | open | 不变 | 不变 | — |
| TE-06-F07 | P3 | tests/test_georef_window_rpc_mode.cpp:87-107 | [P3][测试] tests/test_georef_window_rpc_mode.cpp:87-107 正常测试运行会经 RsGeorefParamsPanel 的 crsChanged 连接写入真实 QSettings；若 95/99/104 行断言失败，107 行清理不执行，用户原值被 UTM 或 WGS84 覆盖 | not-reproduced | 不变 | 不变 | 主述“正常测试运行写入真实 QSettings、覆盖用户原值”不成立：test_georef_window_rpc_mode.cpp:38-46 已有 X-TE-01-F05 隔离——ensureApp() 先设 pid 唯一组织名 SICNU-Test-GeorefRpc-<pid> 与 QStandardPaths::setTestModeEnabled(true)，所有 lastDestCrs 写入均落在独立测试域而非用户配置。本机单独复跑该目标 4/4 通过（r4 组 test_georef_window_rpc_mode，skipped=0）。文件未修改。 |
| TE-06-F08 | P3 | tests/test_geospatial_swarm_w4_32.cpp:248-249 | [P3][测试] tests/test_geospatial_swarm_w4_32.cpp:248-249 若 inspectVector() 回归为完全不返回 extent（hasExtent == false），该用例不会执行任何断言，仍显示通过 | open | 不变 | 不变 | — |
| TE-07-F11 | P3 | tests/test_help_core.cpp:501-518 | 生产 anchor 行为用源码 contains("helpid:/%1") 代验，重构/注释变化会误报或漏报（建议：在可链接 GUI 的 target 直接触发 Help Center 并断言 QUrl） | open | 不变 | 不变 | — |
| TE-07-F12 | P3 | tests/test_histogram_stretch_widget.cpp:113-124 | pumpUntil 以 msleep + 轮询状态等待异步扫描，未等待完成信号（建议：连接 scan 完成信号或用有界事件循环） | open | 不变 | 不变 | — |
| TE-07-F13 | P3 | tests/test_histogram_stretch_widget.cpp:572 | dataProvider()->block() 返回的 QgsRasterBlock 未释放（建议：用 std::unique_ptr<QgsRasterBlock>） | fixed | REQUIRE(layer->dataProvider()->block(...) != nullptr);（返回的 QgsRasterBlock 裸指针直接丢弃，永不释放） | const std::unique_ptr<QgsRasterBlock> probeBlock(layer->dataProvider()->block(...)); REQUIRE(probeBlock != nullptr); | 块所有权交给 unique_ptr；非空断言与原像素值 CDF oracle 不变 |
| TE-07-F14 | P3 | tests/test_interaction_tools.cpp:419-428 | 超时路径 detach 阻塞 worker 并泄漏 canvas/service，随后 Qt application 销毁，失败退出阶段仍可能崩溃（建议：用可取消 invoke/owned worker state，避免 detach） | open | 不变 | 不变 | — |
| TE-07-F15 | P3 | tests/test_io_atomic_failures.cpp:325-344 | #791 main-backup 分支在 Windows/无跨设备环境 WARN + return，CI 静默失去覆盖（建议：平台标签 + 明确 SKIP，或注入 publish 失败） | fixed | 无跨设备暂存路径时 WARN(...) + return（用例计为通过，主备份恢复分支静默失去覆盖） | SKIP("staging on a second device (e.g. /dev/shm) is unavailable: ...")（或 SKIP_RETURN_CODE=4 由 CTest 记为 skipped） | 仅把'分支未运行的假绿'改为显式 SKIP，分支运行时的回滚断言全部原样保留。本机实测 /dev/shm(st_dev=25) 与 /tmp(st_dev=58) 跨设备，用例完整执行并通过（未跳过） |
| TE-07-F16 | P3 | tests/test_io_metadata_patch.cpp:193-196 | root 下直接 SKIP，常见 root 容器失去 read-only 负例（建议：降权运行或故障注入） | open | 不变 | 不变 | — |
| TE-07-F17 | P3 | tests/test_jsonio.cpp:55-74 | 固定临时文件名 jsonio_rf_test.json，并行会互相截断，失败会留文件（建议：QTemporaryDir/进程唯一目录 + RAII） | fixed | 固定文件名 jsonio_rf_test.json 直接写 temp 根目录，并行互相截断、失败遗留，末尾 std::remove | QTemporaryDir-free 纯 stdlib RAII TempDirGuard（随机目录名）包住文件，去掉尾部手工 remove | jsonio 为纯 Qt-free 目标，未引入 Qt 依赖；bounded 读取断言不变 |
| TE-07-F18 | P3 | tests/test_lab_batch.cpp:270-294 | /dev/full 写失败回归在 Windows 走 SUCCEED，静默失去覆盖（建议：平台 SKIP 或跨设备/只读故障注入） | open | 不变 | 不变 | — |
| TE-07-F19 | P3 | tests/test_lab_chains.cpp:239-246 | QgsProject::removeMapLayer 不删除 layer，清理后未 delete/takeMapLayer（建议：用 takeMapLayer 或 unique_ptr 管理） | not-reproduced | 不变 | 不变 | 清单前提在当前 QGIS 源码不成立：src/core/qgsmaplayerstore.cpp 的 QgsMapLayerStore::removeMapLayers 对父对象为 mLayerStore 的图层执行 `if (lyr->parent() == this) delete lyr;`，而 addMapLayer 已把图层父对象设为 mLayerStore —— removeMapLayer 已释放图层，并非不删除（不删除而转移所有权的是 takeMapLayer）。实证：按建议补 delete maskLayer 后该用例在 double-free 上 SIGSEGV（gdb 栈定位 delete 行跳 0x0）。已回退该实验改动并复跑 test_lab_chains 4/4 通过（0 跳过，r3）。 |
| TE-07-F20 | P3 | tests/test_lab_grading.cpp:203-225 | 新 temporal/SAR 用例多个 REQUIRE 后才 GDALClose，失败泄漏句柄（建议：GDAL dataset unique_ptr/RAII guard） | fixed | temporal(:203-225) 与 SAR(:256-273) 两个 GDAL 读取块在 GDALClose/OSRDestroy 前有多个 REQUIRE（失败泄漏句柄；清单次级位置 940-957 实际对应 SAR 块，符号重定位至此） | GDAL 数据集用 unique_ptr<..., &GDALClose>、OSR 空间参考用局部 RAII SrsGuard 管理，覆盖所有提前退出路径 | 句柄清理覆盖所有出口；维度/仿射变换/EPSG:32648 空间参考比对断言原样不变 |
| TE-07-F21 | P3 | tests/test_lab_source.cpp:96-124 | 固定 temp 目录名和固定兄弟文件名，无进程隔离（建议：使用进程唯一临时根） | fixed | 三处固定 temp 目录名（labsrc_alias_duplicate / labsrc_noreg / labsrc_registry_containment 及同名兄弟文件）先 remove_all 再写，并行进程互删；noreg 用例从不删除目录；中途 REQUIRE 失败遗留目录 | 改用局部 RAII TempRootGuard/TempDirGuard/ContainmentRootGuard（根目录带随机后缀隔离，containment 用私有父目录使 ../labsrc_registry_outside.labspec.json 相对关系不变，析构统一 remove_all） | 消除跨进程同名互删与目录泄漏；JSON 内容、相对路径逃逸测试语义与全部加载断言不变 |
| TE-07-F22 | P3 | tests/test_layout_tools.cpp:593-623 | 500-item 性能用例删除 listMs/readMs/editMs 阈值，只留 INFO，O(n²) 回归不再失败（建议：保留宽松 CI-safe 阈值或移至独立性能 target） | open | 不变 | 不变 | — |
| TE-07-F23 | P3 | tests/test_lineage_graph.cpp:124-127 | 修改 SICNU_LLM_KEYCHAIN、QSettings format、organization/application name 后未恢复（建议：scope guard 保存/恢复全局状态） | fixed | 4 个用例修改 SICNU_LLM_KEYCHAIN / QSettings format / org/app 名称后不恢复（203-204/264-265/310-311 只改 org/app） | 文件级匿名命名空间 LineageAppStateGuard 捕获四项原状态并在析构恢复，四个修改点全部实例化 | 全局环境/设置状态用例间隔离；谱系断言不变 |
| TE-07-F24 | P3 | tests/test_lineage_graph.cpp:210-214 | 用固定 QTest::qWait(20) 制造时间差，低精度时钟/时间调整仍可能偶发失败（建议：注入可控 completedAt 时间） | open | 不变 | 不变 | — |
| TE-07-F25 | P3 | tests/test_longtail_swarm_w4_03.cpp:25-37 | 用源码 indexOf/contains 代替行为断言（同类:14）（建议：执行 demo/bridge/review 程序并断言输出） | open | 不变 | 不变 | — |
| TE-07-F26 | P3 | tests/test_maptool_layer_guard.cpp:242 | 多个 UAF 回归以 REQUIRE(true) 收尾，本身不能失败；工具若因其他原因 no-op 仍通过（建议：断言 QPointer 状态、无 artifact、无编辑提交等可观察结果） | open | 不变 | 不变 | — |
| TE-08-F07 | P3 | tests/test_mixed_swarm_w4_01.cpp:110 | [P3][测试] tests/test_mixed_swarm_w4_01.cpp:110 check_braces.py 挂起或启动失败 | already-fixed | 不变 | 不变 | 外部进程挂起/启动失败在 master 上已有守卫：:121 为 REQUIRE( process.waitForFinished( 60000 ) )——启动失败或 60s 内未完成均返回 false 触发 REQUIRE 失败，QProcess 栈对象析构负责回收子进程，不会无限挂死或静默继续。 |
| TE-08-F08 | P3 | tests/test_mixed_swarm_w1_28.cpp:259 | [P3][测试] tests/test_mixed_swarm_w1_28.cpp:259 attachPluginSchema、page 或 button 查找失败 | already-fixed | 不变 | 不变 | 清单指向的查找失败未守卫在 master 上不存在：:264-265 已 REQUIRE(renderer.attachPluginSchema(...))、:267 已 REQUIRE(page != nullptr)、:269 已 REQUIRE(button != nullptr)，三处必需守卫全部在位。 |
| TE-08-F09 | P3 | tests/test_mixed_swarm_w4_52.cpp:249 | [P3][测试] tests/test_mixed_swarm_w4_52.cpp:249 该 TEST_CASE 执行 | wontfix-with-reason | 不变 | 不变 | :249-254 为带注释说明的进程级测试 QCoreApplication（'process-lifetime test app, same pattern as coordinator suites'），清单摘要截断于 '该 TEST_CASE 执行' 未指出其它具体缺陷；处置同进程级 QApp 驻留 idiom。 |
| TE-08-F10 | P3 | tests/test_mixed_swarm_w4_48.cpp:2 | [P3][测试] tests/test_mixed_swarm_w4_48.cpp:2 维护者依据文件头判断 CI 覆盖 | open | 不变 | 不变 | — |
| TE-09-F11 | P3 | tests/test_notification_store.cpp:281-284 | &instance() == &instance() 对同一 accessor 恒真，不能证明跨 TU/进程级唯一性。（建议：删除或用两个独立编译单元/线程观察同一实例身份。） | open | 不变 | 不变 | — |
| TE-09-F12 | P3 | tests/test_obia_task_center.cpp:180-182 | QTest::qWaitFor 前保留 6000 次空 busy-spin，浪费 CPU 且可能拖慢 worker 调度。（建议：删除空循环，直接使用有界 qWaitFor/waitUntil。） | open | 不变 | 不变 | — |
| TE-10-F08 | P3 | tests/test_plugin_host_process.cpp:1722-1742 | missing-worker 用例新增 elapsedMs < 1000 绝对墙钟门禁；调度抖动即可假红。缺二进制预检通常立即返回，因此由 P2 降为 P3。（建议：用 typed diagnostic + 明确完成信号断言“快速失败”，或把时间上限放到结构化 timeout 配置中。） | fixed | 固定魔法数字墙钟门禁 CHECK(elapsedMs < 1000)（未绑定结构化 timeout 配置） | options.handshakeTimeoutMs 设为 3000 并断言 CHECK(elapsedMs < options.handshakeTimeoutMs / 3)（1/3 预算比例，数值上仍是 1000ms 上限，由结构化配置派生） | 保留 fail-fast 上限（超时回归会烧满 3000ms 握手而远超 1000ms 上界），时间预算显式来自结构化 SpawnOptions.timeout 配置，符合原 SUG 第二方案 |
| TE-12-F06 | P3 | tests/test_r29_t02_chains.cpp:407-409 | [P3][测试] tests/test_r29_t02_chains.cpp:407-409 恢复任务 againInfo 的 payload 缺少 artifact；守卫检查的是旧任务 okInfo，因此不会提前失败，后续对 againInfo 的未守卫 operator[]/asString() 可能抛异常或在 debug 中止 | open | 不变 | 不变 | — |
| TE-12-F07 | P3 | tests/test_r29_t04_studio_spec_unification.cpp:417-419 | [P3][测试] tests/test_r29_t04_studio_spec_unification.cpp:417-419 非法 spec 后 listRuns 自身返回错误；空结果断言被跳过，但后续 typed-refusal 日志检查仍可通过 | open | 不变 | 不变 | — |
| TE-12-F08 | P3 | tests/test_r29_t01_science_scenarios.cpp:223-229 | [P3][测试] tests/test_r29_t01_science_scenarios.cpp:223-229 第三次 extraction 成功但返回不同样本/顺序；测试不会比较 res3 与 res | open | 不变 | 不变 | — |
| TE-14-F06 | P3 | tests/test_r32_t05_ops_sdk.cpp:42 | uniqueTemp() 定义后全文件无调用（Dead Code）。（建议：删除未使用 helper。） | fixed | uniqueTemp(const char*) 定义后全文件零调用（Dead Code，亦触发编译器未用函数告警） | 删除未使用的 uniqueTemp() 辅助函数 | 纯死代码删除，用例断言不变 |
| TE-14-F07 | P3 | tests/test_r33_t01_hillshade_nodata.cpp:23 | kNoData 定义后全文件无引用（Dead Code）。（建议：删除未使用常量。） | open | 不变 | 不变 | — |
| TE-15-F04 | P3 | tests/test_r33_t06_preview_identity.cpp:558 | [P3][测试] tests/test_r33_t06_preview_identity.cpp:558 临时目录位于时间戳分辨率粗于 25ms 的文件系统（如 FAT/exFAT、部分网络盘）时，重写后 mtime 可能不变，测试假失败 | fixed | QThread::msleep(25) 依赖文件系统 mtime 粒度 ≤25ms（FAT/网络盘可能 mtime 不变导致后续 REQUIRE(lastModified()!=before) 假失败） | 重写后打开文件（QIODevice::ReadWrite，不截断）显式 setFileTime(mtimeBefore.addSecs(2))，去掉固定 msleep(25) | mtime 差值确定性为 2 秒（不依赖时钟推进与 FS 粒度），原 REQUIRE(after.lastModified() != mtimeBefore) 与后续缓存失效断言原样保留。首轮用 WriteOnly 触发 Qt 隐含截断致 size==0 失败后当场改 ReadWrite 复测 15/15 通过（如实记录） |
| TE-16-F09 | P3 | tests/test_radiometric_vocabulary_contract.cpp:50-52 | 新增 Brovey token 用字面量而非生产常量，实际 writer 拼写漂移不会被合同捕获。（建议：引用 operator 导出的 canonical token 常量，并保留一条 alias 字面量断言。） | open | 不变 | 不变 | — |
| TE-16-F10 | P3 | tests/test_recent_projects.cpp:17-25 | 临时目录/DB 每次运行遗留，无 RAII cleanup。 | fixed | 4 个文件的临时目录或 .db 文件每次运行遗留（pid+counter 目录/文件名无删除） | 三处 makeTempDir 加静态 Registry 在进程退出时删除全部子目录及空父目录；uniqueDbPath 记录全部路径并由静态 DbRegistry 退出时删除 .db/-wal/-shm/-journal | 临时产物生命周期闭合到进程退出；既有测试断言不变。注意 3 个次级文件不在原 166 主目标列表，已补建并先测基线 36/36 通过后复跑 |
| TE-16-F11 | P3 | tests/test_recipe_equivalence.cpp:270-274 | malformed verifier_hooks 用例仅 CHECK_NOTHROW，没有拒绝/接受结果断言。（建议：增加 CHECK_FALSE(recipesEquivalent(...)) 或明确断言合法等价语义。） | open | 不变 | 不变 | — |
| TE-16-F12 | P3 | tests/test_roi_spectrum_tool.cpp:190-192 | 空 ROI 失败只检查 layerName != "roi_empty"，任意其他错误也能通过。（建议：精确断言 The ROI covers no raster pixels，并确认 callback 仅一次。） | open | 不变 | 不变 | — |
| TE-16-F13 | P3 | tests/test_results_panel_preview_dnd.cpp:282 | no-write oracle 检查 insideTarget/guarded.tif，实际成功发布路径是 insideTarget/outputs-export-*/guarded.tif。（建议：断言目标目录没有任何 outputs-export-* 子目录，或枚举发布目录确认零产物。） | fixed | no-write oracle 只查 insideTarget/guarded.tif（真实发布落点 insideTarget/outputs-export-*/guarded.tif） | 保留原检查并新增 CHECK(QDir(insideTarget).entryList({"outputs-export-*"}, Dirs\|NoDotAndDotDot).isEmpty()) | 直接断言发布目录下不存在任何 outputs-export-* 产物目录，堵住实际发布路径漏检，oracle 增强 |
| TE-16-F14 | P3 | tests/test_r35_t05_worker_daemon_identity.py:77-80 | proxy 模块级 buffer/lines/sequence 被改写但无 tearDown 恢复；当前同类测试均先 setUp，跨模块影响未确认。（建议：保存原值并用 addCleanup/tearDown 恢复。） | open | 不变 | 不变 | — |
| TE-16-F15 | P3 | tests/test_runloop_recovery_r4.cpp:203-207 | root 下直接 SKIP，root CI 失去 unwritable-store 回归覆盖。（建议：使用不依赖权限位的故障注入，或明确把该用例作为非 root 专用测试单独报告。） | open | 不变 | 不变 | — |
| TE-17-F15 | P3 | tests/test_stac_publish.cpp:88-92 | pathInsideDir 用字符串前缀判断包含关系，/root/foo2 会被当作 /root/foo 内路径，containment oracle 可假通过。（建议：比较 std::filesystem::path 组件，或 canonical 后逐组件前缀判断。） | open | 不变 | 不变 | — |
| TE-17-F16 | P3 | tests/test_shortcut_editor.cpp:94 | buttonFor(...)->click() 未检查返回指针；objectName 漂移时测试进程直接空指针崩溃。（建议：先 REQUIRE(button) 再 click。） | open | 不变 | 不变 | — |


## 3. 本机基线状态（清单测试目标定向运行）

**执行记录**（2026-12-26 09:13:27 → 09:33:24，worktree HEAD `ba988b76e0`，测试源码未改动）：

- 命令形态：`ctest --preset linux-dev --tests-from-file <精确用例名文件> -j1 --timeout 600 --output-on-failure --output-junit <xml>`（源根执行，`QT_QPA_PLATFORM=offscreen` 由 preset 注入）
- 选择方式：按**精确用例名**而非 `-R` 正则——Catch2 用例名含 `#`、`:`、`()》、中文，正则易错且有长度上限（DECISIONS D-007 修订：`--show-only=json-v1` 取「用例→二进制」映射后用 `--tests-from-file`）
- 分批：5 批，每批 ≤ 34 个目标（355 / 446 / 634 / 218 / 312 用例，用时 218 / 272 / 417 / 176 / 108 秒）+ 长超时集 20 用例（注册超时 2400/3600s 的用例按各自预算运行，用时 6 秒；DECISIONS D-013）
- 资源：load1 峰值 14.09、RSS 21–28%（阈值 24 / 70%），未触发 -j1 降档

**结果：1985 用例 = 1969 通过 / 12 失败 / 4 跳过；8 个目标带失败（11 个不同红用例，`platform_tier_test_cli_batch_manifest` 是同二进制同用例的平台层别名）。**

### 3.1 本机失败清单（与清单"问题"是两件事；逐条诊断）

| # | 目标 | 用例 | 初判根因 | 处置 |
|---|---|---|---|---|
| L01 | test_cli_batch_manifest | Manifest parsing rejects contract violations（+ platform_tier_ 别名） | 测试缺陷：产品 `cli_batch_runner.cpp:235-242` 有意先拒空 `tasks`（X-IO-02-F04），用例用 `"tasks": []` 构造，5 个 case 被空数组守卫遮蔽、命不中预期检查 | fixed（给这些 case 合法的非空 task，使被测检查可达） |
| L02 | test_contract_cross_surface_11 | committed contract graph snapshot mirrors the live surface | 测试过时：`data/contracts/contract_graph.snap.json` 于 #2474（12-16）再生成后六个 `cartography:*` 已有 operator 节点，测试（12-07）的"已知缺口"豁免清单未同步 | fixed（数据侧较新且完整，不需 04 再生成；测试收紧为"全部焊接"） |
| L03 | test_io_atomic_failures | main-phase publish failure rolls published sidecars back to the previous good group | **产品缺陷**：`sidecarsFor` 条件项按各自扩展名取键，staged 与 target 扩展名不同时向量长度不齐，staged 下标循环越界读 `targetSidecars[i]`/`hadTarget[i]` → SIGABRT（gdb 栈 `atomic_fs.cpp` `publishStagedGroup`） | **fixed**（P1：配对双方扩展名并集取键；本 track 测试全文件 16/16 通过） |
| L04 | test_io_range_cache | an oversized range-ignoring origin fails with typed errors, never wrong bytes | 测试缺陷：默认预算 64 MiB / 单次 8 MiB，~4 MB fixture 不触预算；且产品正确性闸门契约允许直读回退，旧 FAIL 与新契约不符 | **fixed**（显式设小预算 + 断言"要么抛 GeoError 要么经回退给出逐字节正确结果且计入 fallback_reads"） |
| L05 | test_io_range_cache | mid-range connection reset degrades to the fallback without wrong bytes | 测试过时：#2778（12-24）流式带守卫传输自带 `maxRetries=1` 有界重试吸收了单次 RST（实测序列 FETCH×3→RESET→FETCH，无回退但字节正确） | **fixed**（断言改为 `fallback_reads>0 || 服务端收到更多 ranged 请求`，字节正确性与 resetFired 原样保留） |
| L06 | test_io_range_cache | disk identityBasis requires a strong ETag (LM alone is refused) | 测试过时：X-EN-06-F10（#21d05d5afe，12-25）有意在磁盘身份基线追加 `\ncc=<credentialContext>`，期望串未同步 | fixed（同步期望并钉住 F10 意图） |
| L07 | test_provider_python | #r18B a live worker that stops accepting writes fails the session closed | **产品缺陷**：Qt 6.12 的 `waitForBytesWritten` 只报告"有字节写出"（实测 0ms 返回 true 时仍有 5,177,345 字节未写出），R18-B 写超时分支对睡眠 worker 成为死代码，落入读超时 | **fixed**（P2：单预算排空 `bytesToWrite()>0` 循环；最小 Qt 实验 `/tmp/te_qt_probe` 实证；本 track 测试 15/15 通过） |
| L08 | test_r15_B_geodata_persistence | B13: kill -9 at random points of group publish never leaves a mixed generation | 测试 fixture 路径错：世界文件是词干型（`g.tif`→`g.tfw`），测试把暂存 `.tfw` 写到 `staged.tif.tfw`、断言却读 `g.tif.tfw` | **fixture 已修**（改词干路径；40 轮 kill -9 一致性本机通过） |
| L09 | test_r15_B_geodata_persistence | R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback | 本机环境相关：开阶段策略关闭时探测未取到可用身份（服务端仅收到一条 0 字节即断开的连接并回 404 → `probeNewEntry` 返回 nullptr）；插桩 `getaddrinfo` 实测被调 1 次返回 127.0.0.1，但随后未发出有效 HTTP 请求行。同文件相邻 SSRF 插桩用例全通过 | 未修（不改该 TE 条目状态为 fixed；文件本轮仅改 L08 的 fixture 行，复跑 35/36 已记录 EVIDENCE） |
| L10 | test_r30_t07_gui | R30-T07 G3: matrix shows typed missing metrics and navigable pages | 测试过时：#2164 有意改为矩阵指标列取自已记录报告曲线而非可编辑输入框（`experiment_studio_dock.cpp:1004-1018`） | **fixed**（测试改钉 #2164 契约：改指标框后表头/单元格仍保持报告记录值且非 missing；文件 12/12 通过） |
| L11 | test_recipe_equivalence | Committed artifacts are drift-free vs a fresh compile | 派生数据漂移（`lab01_image_enhancement` `goal_pattern.intent differs`）；并行 track 04（`exp-rs-foundation-derived-data-resync-202612`）正在建设 `regen_scientific_recipes` 处理派生数据再生成，且 `data/**` 在本 track Read-only | **deferred-owned-by-04**（该文件 TE-16-F11 亦标 deferred-owned-by-04，不为本 track 修改） |

### 3.2 跳过（4，均 SKIP_RETURN_CODE=4）

- `test_r25_b_import_preflight`：import preflight flags container subdatasets as a user decision（netCDF fixture 未暴露 SUBDATASETS → 显式 SKIP）
- `test_execution_plane_9`：admission structures stay bounded and correct at 100k logical tasks
- `test_python_agent_gui_delivery`：Approved Python GUI calls deliver the raster…；Pi acceptance drives one bilingual NDVI delivery…（未设 real-model 门控）

### 3.3 逐目标结果（红目标在前）

| 构建目标 | 用例数 | 通过 | 失败 | 跳过 | 秒 | 失败用例 |
|---|---|---|---|---|---|---|
| `test_cli_batch_manifest` | 13 | 11 | 2 | 0 | 4 | test_cli_batch_manifest::Manifest parsing rejects contract violations :: Failed \|\| platform_tier_test_cli_batch_manifest :: Failed **← 红** |
| `test_contract_cross_surface_11` | 4 | 3 | 1 | 0 | 2 | committed contract graph snapshot mirrors the live surface :: Failed **← 红** |
| `test_io_atomic_failures` | 15 | 14 | 1 | 0 | 1 | test_io_atomic_failures::main-phase publish failure rolls published sidecars back to the previous good group :: Subprocess aborted **← 红** |
| `test_io_range_cache` | 39 | 36 | 3 | 0 | 36 | test_io_range_cache::an oversized range-ignoring origin fails with typed errors, never wrong bytes :: Failed \|\| test_io_range_cache::mid-range connection reset degrades to the fallback without wrong bytes :: Failed \|\| test_io_range_cache::disk identityBasis requires a strong ETag (LM alone is refused) :: Failed **← 红** |
| `test_provider_python` | 15 | 14 | 1 | 0 | 21 | "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller" :: Failed **← 红** |
| `test_r15_B_geodata_persistence` | 20 | 18 | 2 | 0 | 1 | test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation :: Failed \|\| test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback :: Failed **← 红** |
| `test_r30_t07_gui` | 12 | 11 | 1 | 0 | 8 | test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages :: Failed **← 红** |
| `test_recipe_equivalence` | 6 | 5 | 1 | 0 | 0 | Committed artifacts are drift-free vs a fresh compile :: Failed **← 红** |
| `(python 注册的 8 个 ctest)` | 8 | 8 | 0 | 0 | 18 |  |
| `test_adversarial_m5` | 4 | 4 | 0 | 0 | 2 |  |
| `test_agent_copilot_ui` | 18 | 18 | 0 | 0 | 13 |  |
| `test_agent_swarm_w4_06` | 11 | 11 | 0 | 0 | 4 |  |
| `test_agent_swarm_w4_11` | 7 | 7 | 0 | 0 | 2 |  |
| `test_agent_swarm_w4_13` | 15 | 15 | 0 | 0 | 4 |  |
| `test_algorithm_engine` | 3 | 3 | 0 | 0 | 1 |  |
| `test_analysis_swarm_w1_07` | 8 | 8 | 0 | 0 | 2 |  |
| `test_app_swarm_p2_georef` | 1 | 1 | 0 | 0 | 0 |  |
| `test_app_swarm_w1_09` | 7 | 7 | 0 | 0 | 3 |  |
| `test_app_swarm_w4_17` | 20 | 20 | 0 | 0 | 1 |  |
| `test_app_swarm_w4_18` | 5 | 5 | 0 | 0 | 2 |  |
| `test_app_swarm_w4_19` | 6 | 6 | 0 | 0 | 2 |  |
| `test_autosave_store` | 6 | 6 | 0 | 0 | 0 |  |
| `test_buildci_swarm_w2b_02` | 5 | 5 | 0 | 0 | 0 |  |
| `test_buildci_swarm_w6b_06` | 5 | 5 | 0 | 0 | 0 |  |
| `test_canvas_teardown_r4` | 5 | 5 | 0 | 0 | 2 |  |
| `test_challenger_m2_1_harness` | 1 | 1 | 0 | 0 | 0 |  |
| `test_change_detection` | 42 | 42 | 0 | 0 | 18 |  |
| `test_chunk_resume_11` | 8 | 8 | 0 | 0 | 3 |  |
| `test_contract_census_11` | 9 | 9 | 0 | 0 | 119 |  |
| `test_contract_fuzz_paths` | 4 | 4 | 0 | 0 | 0 |  |
| `test_contract_fuzz_payload` | 10 | 10 | 0 | 0 | 0 |  |
| `test_conversation_checkpoint_store` | 11 | 11 | 0 | 0 | 3 |  |
| `test_conversation_list` | 1 | 1 | 0 | 0 | 0 |  |
| `test_core_swarm_w2_01` | 11 | 11 | 0 | 0 | 3 |  |
| `test_core_swarm_w2_02` | 10 | 10 | 0 | 0 | 3 |  |
| `test_core_swarm_w2_03` | 8 | 8 | 0 | 0 | 4 |  |
| `test_core_swarm_w2_07` | 2 | 2 | 0 | 0 | 1 |  |
| `test_core_swarm_w2_09` | 2 | 2 | 0 | 0 | 1 |  |
| `test_core_swarm_w5_01` | 45 | 45 | 0 | 0 | 7 |  |
| `test_core_swarm_w5_04` | 42 | 42 | 0 | 0 | 7 |  |
| `test_data_doctor_dialog` | 6 | 6 | 0 | 0 | 5 |  |
| `test_data_formats` | 3 | 3 | 0 | 0 | 1 |  |
| `test_data_scale` | 13 | 13 | 0 | 0 | 87 |  |
| `test_data_swarm_w1_14` | 5 | 5 | 0 | 0 | 2 |  |
| `test_diagnostics_bundle_redaction` | 8 | 8 | 0 | 0 | 2 |  |
| `test_dialog_wave3_pool_marshal` | 2 | 2 | 0 | 0 | 1 |  |
| `test_dual_viewport_sync` | 9 | 9 | 0 | 0 | 3 |  |
| `test_e2e_open_issues` | 44 | 44 | 0 | 0 | 27 |  |
| `test_ensemble_scene` | 9 | 9 | 0 | 0 | 14 |  |
| `test_execution_plane_9` | 18 | 17 | 0 | 1 | 5 |  |
| `test_external_memory_10` | 11 | 11 | 0 | 0 | 3 |  |
| `test_fault_injection` | 9 | 9 | 0 | 0 | 3 |  |
| `test_fusion_quality_report` | 10 | 10 | 0 | 0 | 2 |  |
| `test_geometry` | 8 | 8 | 0 | 0 | 2 |  |
| `test_georef_window_rpc_mode` | 4 | 4 | 0 | 0 | 2 |  |
| `test_geospatial_swarm_w1_19` | 13 | 13 | 0 | 0 | 0 |  |
| `test_geospatial_swarm_w4_32` | 35 | 35 | 0 | 0 | 1 |  |
| `test_gui_swarm_w5_16` | 34 | 34 | 0 | 0 | 7 |  |
| `test_harness9_contracts` | 13 | 13 | 0 | 0 | 4 |  |
| `test_harness_loop_termination` | 3 | 3 | 0 | 0 | 1 |  |
| `test_help_core` | 17 | 17 | 0 | 0 | 1 |  |
| `test_histogram_stretch_widget` | 15 | 15 | 0 | 0 | 11 |  |
| `test_interaction_tools` | 10 | 10 | 0 | 0 | 4 |  |
| `test_io_fabric_catalog` | 11 | 11 | 0 | 0 | 0 |  |
| `test_io_fidelity` | 4 | 4 | 0 | 0 | 0 |  |
| `test_io_metadata_patch` | 6 | 6 | 0 | 0 | 0 |  |
| `test_io_paths` | 16 | 16 | 0 | 0 | 1 |  |
| `test_job_engine` | 35 | 35 | 0 | 0 | 40 |  |
| `test_jsonio` | 6 | 6 | 0 | 0 | 0 |  |
| `test_lab_batch` | 9 | 9 | 0 | 0 | 3 |  |
| `test_lab_chains` | 4 | 4 | 0 | 0 | 2 |  |
| `test_lab_grading` | 23 | 23 | 0 | 0 | 11 |  |
| `test_lab_session_store_r16_c_t05` | 3 | 3 | 0 | 0 | 0 |  |
| `test_lab_source` | 10 | 10 | 0 | 0 | 0 |  |
| `test_layout_tools` | 16 | 16 | 0 | 0 | 9 |  |
| `test_lineage_graph` | 4 | 4 | 0 | 0 | 1 |  |
| `test_longtail_swarm_w4_03` | 2 | 2 | 0 | 0 | 0 |  |
| `test_mapspec` | 248 | 248 | 0 | 0 | 133 |  |
| `test_maptool_layer_guard` | 7 | 7 | 0 | 0 | 4 |  |
| `test_mcp_prompts_schema` | 4 | 4 | 0 | 0 | 1 |  |
| `test_mcp_resources_sessions` | 5 | 5 | 0 | 0 | 1 |  |
| `test_mcp_resources_subscribe` | 6 | 6 | 0 | 0 | 3 |  |
| `test_mcp_server` | 34 | 34 | 0 | 0 | 13 |  |
| `test_mixed_swarm_w1_20` | 8 | 8 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w1_28` | 8 | 8 | 0 | 0 | 3 |  |
| `test_mixed_swarm_w2b_06` | 2 | 2 | 0 | 0 | 1 |  |
| `test_mixed_swarm_w4_01` | 8 | 8 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w4_25` | 17 | 17 | 0 | 0 | 55 |  |
| `test_mixed_swarm_w4_48` | 12 | 12 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w4_52` | 8 | 8 | 0 | 0 | 2 |  |
| `test_model_ensemble` | 16 | 16 | 0 | 0 | 16 |  |
| `test_model_runtime_stress` | 6 | 6 | 0 | 0 | 3 |  |
| `test_native_conversation_runtime` | 12 | 12 | 0 | 0 | 9 |  |
| `test_notification_store` | 13 | 13 | 0 | 0 | 3 |  |
| `test_obia_task_center` | 4 | 4 | 0 | 0 | 1 |  |
| `test_object_hierarchy` | 41 | 41 | 0 | 0 | 9 |  |
| `test_operators_swarm_w4_35` | 11 | 11 | 0 | 0 | 3 |  |
| `test_output_catalog` | 19 | 19 | 0 | 0 | 1 |  |
| `test_paths` | 5 | 5 | 0 | 0 | 1 |  |
| `test_pi_p5_probe_schema` | 1 | 1 | 0 | 0 | 0 |  |
| `test_platform_durable_sidecar` | 13 | 13 | 0 | 0 | 0 |  |
| `test_plugin_host_process` | 37 | 37 | 0 | 0 | 109 |  |
| `test_processing_swarm_w1_31` | 9 | 9 | 0 | 0 | 3 |  |
| `test_processing_swarm_w4_43` | 24 | 24 | 0 | 0 | 0 |  |
| `test_provider_http` | 9 | 9 | 0 | 0 | 12 |  |
| `test_python_agent_gui_delivery` | 2 | 0 | 0 | 2 | 1 |  |
| `test_python_output_discard` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r14_B_runtime_providers` | 5 | 5 | 0 | 0 | 8 |  |
| `test_r14_D_vector_edit_honesty` | 24 | 24 | 0 | 0 | 75 |  |
| `test_r15_B_cli_private_network` | 7 | 7 | 0 | 0 | 9 |  |
| `test_r15_C_provider_degradation` | 4 | 4 | 0 | 0 | 3 |  |
| `test_r22_workbench_ui_contract` | 6 | 6 | 0 | 0 | 0 |  |
| `test_r25_b_import_preflight` | 12 | 11 | 0 | 1 | 1 |  |
| `test_r26_workbench_guided` | 3 | 3 | 0 | 0 | 5 |  |
| `test_r27_t02_resume_lock` | 5 | 5 | 0 | 0 | 1 |  |
| `test_r27_t04_async_bench` | 3 | 3 | 0 | 0 | 12 |  |
| `test_r27_t04_classification_orphan` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t01_science_scenarios` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t02_chains` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t04_completion_ledger_loop` | 3 | 3 | 0 | 0 | 2 |  |
| `test_r29_t04_studio_spec_unification` | 5 | 5 | 0 | 0 | 3 |  |
| `test_r30_t01_science_e2e` | 4 | 4 | 0 | 0 | 1 |  |
| `test_r30_t02_cancel_isolation` | 4 | 4 | 0 | 0 | 5 |  |
| `test_r30_t03_import_selection` | 4 | 4 | 0 | 0 | 1 |  |
| `test_r30_t03_vrt_prepare_control` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r30_t04_wait_boundaries` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r30_t05_journal_read_bound` | 3 | 3 | 0 | 0 | 0 |  |
| `test_r30_t06_history_action_parity` | 8 | 8 | 0 | 0 | 3 |  |
| `test_r31_t01_result_semantics` | 5 | 5 | 0 | 0 | 1 |  |
| `test_r31_t01_workflow_resume` | 1 | 1 | 0 | 0 | 0 |  |
| `test_r32_t02_feather_rows` | 10 | 10 | 0 | 0 | 10 |  |
| `test_r32_t05_ops_sdk` | 8 | 8 | 0 | 0 | 2 |  |
| `test_r33_t01_hillshade_nodata` | 2 | 2 | 0 | 0 | 0 |  |
| `test_r33_t01_median_large` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r33_t01_sentinels` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r33_t02_wire_admission` | 9 | 9 | 0 | 0 | 6 |  |
| `test_r33_t06_preview_identity` | 15 | 15 | 0 | 0 | 6 |  |
| `test_r35_t04_chunk_contracts` | 16 | 16 | 0 | 0 | 5 |  |
| `test_radiometric_transition` | 10 | 10 | 0 | 0 | 2 |  |
| `test_radiometric_vocabulary_contract` | 5 | 5 | 0 | 0 | 1 |  |
| `test_recent_projects` | 7 | 7 | 0 | 0 | 0 |  |
| `test_recipe_operator_contract` | 3 | 3 | 0 | 0 | 1 |  |
| `test_results_panel_preview_dnd` | 5 | 5 | 0 | 0 | 4 |  |
| `test_roi_spectrum_tool` | 4 | 4 | 0 | 0 | 4 |  |
| `test_runloop_recovery_r4` | 9 | 9 | 0 | 0 | 2 |  |
| `test_runtime_observability_dialog` | 6 | 6 | 0 | 0 | 5 |  |
| `test_schema_form_4` | 14 | 14 | 0 | 0 | 4 |  |
| `test_science_context_broker` | 43 | 43 | 0 | 0 | 1 |  |
| `test_scientific_planner_ir` | 8 | 8 | 0 | 0 | 0 |  |
| `test_scripts_swarm_w4_69` | 1 | 1 | 0 | 0 | 0 |  |
| `test_selection_context` | 16 | 16 | 0 | 0 | 6 |  |
| `test_session_window_wiring` | 4 | 4 | 0 | 0 | 7 |  |
| `test_shortcut_editor` | 5 | 5 | 0 | 0 | 1 |  |
| `test_spatial_notifications_tool` | 4 | 4 | 0 | 0 | 1 |  |
| `test_spectral_library_data` | 29 | 29 | 0 | 0 | 5 |  |
| `test_spectral_library_dialog` | 1 | 1 | 0 | 0 | 0 |  |
| `test_stac_cog_validation` | 8 | 8 | 0 | 0 | 6 |  |
| `test_stac_publish` | 8 | 8 | 0 | 0 | 1 |  |
| `test_startup_loaders` | 3 | 3 | 0 | 0 | 1 |  |
| `test_surface_e2e` | 1 | 1 | 0 | 0 | 1 |  |
| `test_temporal_operators_10` | 12 | 12 | 0 | 0 | 3 |  |
| `test_tool_type_fuzz` | 1 | 1 | 0 | 0 | 1 |  |
| `test_vendored_swarm_w6b_05` | 18 | 18 | 0 | 0 | 0 |  |
| `test_verification_failure_11` | 5 | 5 | 0 | 0 | 1 |  |
| `test_workflow_cancel` | 8 | 8 | 0 | 0 | 2 |  |
| `test_workflow_checkpoint_cache` | 46 | 46 | 0 | 0 | 25 |  |
| `test_workflow_run_coordinator` | 14 | 14 | 0 | 0 | 5 |  |

## 4. 断言变更台账（原断言 / 新断言 / 依据）

所有修改过断言的条目（BASELINE §2 表亦逐行带这三栏）：

| 编号 | 原断言 | 新断言 | 依据 |
|---|---|---|---|
| TE-01-F02 | REQUIRE( waitUntil( [&]() { return active.load() >= 2; }, 1000 ) );（超时即展开栈，两个任务仍在 hPool 上自旋并捕获栈上 Busy 标志） | if (!waitUntil(...)) { hPoolSlot1Busy=false; hPoolSlot2Busy=false; hPool->waitForDone(); FAIL(...); } | 超时仍判失败（oracle 不变），但失败前释放栈上自旋标志并排空共享线程池任务，消除悬垂引用 UAF |
| TE-01-F03 | 构造函数内 REQUIRE(taskId>0); REQUIRE(checkpointEventually(...));（ctor 抛异常时析构函数不运行，release 永不为 true，job lambda 捕获 [this] 继续自旋） | startedOk = taskId>0 && checkpointEventually(...); if (!startedOk) { release=true; center.shutdownForTests(); FAIL(...); } | 失败条件与失败结果完全等价，额外在展开前停止 job 并等待 TaskCenter 关闭，消除已销毁 this 的 UAF |
| TE-01-F04 | check(f"member {name} sha256 verifiable", digest is not None and len(digest) == 64, ...) | check(f"member {name} sha256 matches manifest", digest == entry.get("sha256"), ...) | sha256() 输出恒为 64 位十六进制串，原断言恒真；改为与实际清单 entry["sha256"] 逐字节相等，篡改成员字节或改写成另一 64 字符字符串都会失败 |
| TE-01-F06 | 删除共享 fixture 的 committed.tif 后不恢复，且 CTest 未对四个 fixture 消费测试加锁 | 删除前 shutil.copy2 备份到私有 tmp，finally 中原样恢复；tests/CMakeLists.txt 给 cli_outputs/cli_outputs_publish/cli_outputs_archive/cli_outputs_split 四个注册行加 RESOURCE_LOCK cli_outputs_fixture | 原断言不变（partial/purge 各 check 原样保留），消除跨测试与并行运行对共享可变 fixture 的污染 |
| TE-01-F07 | tmp 固定为兄弟目录 cli-outputs-publish-tmp，os.makedirs(tmp, exist_ok=True) | tmp 改为 tempfile.mkdtemp(prefix="cli-outputs-publish-")，finally 清理逻辑不变 | 每次运行使用全新空目录，上次中断残留的 publish-ok 不再触发 existing-destination 拒绝分支 |
| TE-01-F08 | LlmConfigManager::setActiveProfile(profile) 后无恢复；末尾手动 unregisterTool("view:get_state")，中途 REQUIRE 失败跳过注销 | 保存 previousProfile 并用 qScopeGuard 恢复 active profile；注册 tool 后立即用 qScopeGuard 注销（正常路径不再重复手动注销） | 全局 profile 与工具注册表恢复覆盖随机顺序与失败路径；线协议断言（requests/violations/toolExecutions/finalAnswer）原样不变 |
| TE-02-F02 | fit()==false 分支仅 SUCCEED 即返回，对 fit 拒绝路径没有任何不变量断言 | fit()==false 分支增加 CHECK_FALSE(trained.isFitted())（拒绝拟合后 backend 必须报告未拟合）再 SUCCEED | 保留 OpenCV 5.0.0 ANN_MLP 已知限制下的提前返回，但把空 SUCCEED 换成拒绝语义的硬性不变量断言，oracle 增强 |
| TE-02-F03 | 手工在末尾恢复 QSettings gdal/otb、ToolPathManager 与 org/app（initialize() 抛异常则全部跳过） | RAII EngineEnvRestore 保存 prevGdal/prevOtb/prevOrg/prevApp 并在析构恢复+sync() | 用户配置与进程身份在异常/断言失败路径同样恢复；功能断言（gdalinfo 路径解析与 CLI 身份隔离）不变 |
| TE-03-F02 | REQUIRE( QTest::qWaitFor( [&]() { return guard.data() == &canvas; }, 5000 ) );（guard 上一行刚赋 &canvas，恒真立即返回，假等待） | REQUIRE( guard.data() == &canvas );（显式确认析构前对象仍在），负向 oracle 窗口 QTest::qWait(50) 与析构后 REQUIRE(guard.isNull()) 原样保留 | 移除伪装成条件等待的恒真表达式；析构后对象消失的真 oracle（guard.isNull()）与 #1751 保留的 50ms 负向观察窗均不削弱 |
| TE-03-F03 | qEnvironmentVariableIsSet("SICNU_CARTOGRAPHY_REGENERATE_INDEX") 使显式设 =0 也触发生成模式重写 index.json | 改为 qEnvironmentVariable(...) == QLatin1String("1")（显式值为 1 才进入生成模式；=0 与未设置均执行漂移比对） | 只收窄生成模式触发条件，漂移比对与索引规模断言原样运行；本机未设该变量，漂移比对分支在 test_mapspec 248 用例中实测通过 |
| TE-03-F05 | makeTempDir 每次创建 <tag><pid>-<counter> 目录但全文件无任何删除（反复运行累积临时目录） | 函数内静态 Registry 收集所有创建目录并在进程退出时 remove_all（含失败用例遗留目录） | 临时资源生命周期收敛到进程退出，测试断言不变 |
| TE-03-F07 | runSnapshotDiffRef 只凭 stdout 判契约，脚本打印预期字节后非零退出仍返回 stdout 被判相等 | waitForFinished 后新增 exitStatus()==NormalExit && exitCode()==0 检查，非零退出返回空 QByteArray（超时分支保持原样） | 核对 snapshot_diff_ref.py:207-218 main 仅在成功计算 diff 时返回 0、参数错误返回 2，正常 diff 非零状态码不存在；两个期望输出（expected 与 expectedEmpty）均非空，返回空串必判失败。测试通过 |
| TE-04-F02 | std::ofstream/std::ifstream 直接接收 path.toStdString()（MSVC 窄流按 ANSI 代码页解释 UTF-8 字节，中文 TEMP 路径失败） | 改用 std::ofstream/std::ifstream 的 std::filesystem::path 重载，经 sicnu::portable::pathFromUtf8(path.toStdString()) 构造（MSVC 内部走宽字符 _wfopen） | 复用 portable.h 既有 pathFromUtf8（Linux 下为原样字节，行为不变）；原 LAZ 解析断言不变。次级引用 test_core_swarm_w5_02/w5_05 全文已无 toStdString（w5_02 328 行、w5_05 123 行，行号 987/1869 失效），已按符号重定位至本文件存活实例修复 |
| TE-04-F03 | stripCppComments 无 raw-string 状态，R"(...)" 体内第一个内层 " 即退出 String 态，随后的 // 被当行注释吞掉本行剩余代码 | State::Normal 识别 R"/uR/UR/LR/u8R 前缀且非标识符尾部的原始字符串起点，按 )delim" 配对原样保留整个字面量；新增单测 TE-04-F03（含内层引号+//+/* 的字面量体与 FOO"... 非原始前缀反例） | 强化测试辅助词法器正确性并配单测钉死；未弱化任何产品契约断言 |
| TE-04-F04 | 外层 if 要求 annotated.isObject() && annotated["plugins"].isArray() 才进入断言块——applyPins 返回 null 或非 object 时整块断言被跳过 | 外层条件只判断输入 mutated.isObject() && mutated["plugins"].isArray()；进入块内先 REQUIRE(annotated.isObject()) 与 REQUIRE(annotated["plugins"].isArray()) 并计数，循环外 CHECK(objectPluginIterations > 0) | 输入合法时输出形状成为被强制的契约（失败即红），并验证该分支确实被模糊语料触发；原有 pin 不变与字节拷贝断言全部保留 |
| TE-04-F05 | CHECK(text.indexOf("1.048576e6") < text.indexOf("fi.size() > 1024"))：MiB 串删除时 indexOf 返回 -1 小于任何正数 → 假通过 | 先取 miBPos/kiBPos 两个位置并分别 REQUIRE(miBPos >= 0)、REQUIRE(kiBPos >= 0)，再 CHECK(miBPos < kiBPos) | 按符号重定位至当前文件 :257 用例（原行 1799 已漂移至 290 行文件之外）；存在性前置后顺序断言才有效，oracle 增强 |
| TE-04-F06 | 非 Linux/macOS 的 #else 分支 SUCCEED("RSS measurement requires Linux or macOS; no-op elsewhere")（Windows 静默假绿） | 改为 SKIP("RSS measurement requires Linux or macOS; skipped elsewhere")（由 harness SKIP_RETURN_CODE=4 报为 CTest skipped） | 与 TE-07-F15 同一原则：分支未运行不得报告 PASS；Linux 分支不参与编译，本机 42 用例全量执行通过（0 skipped） |
| TE-05-F02 | waitUntil predicate 固定 return true（只跑一轮 processEvents + waitForDone(5)）——首次求值即返回，池任务若 >5ms 未完成则提前结束测试 | predicate 改为 processEvents → pool.waitForDone(20) 记录 poolDrained → 再 processEvents → return poolDrained（由外层 waitUntil 10s 预算兜底） | 现在要求池任务真实排空且排队 marshal 得到投递才满足条件；存活 oracle 与 SUCCEED 说明保留，销毁期投递落地被真正覆盖 |
| TE-05-F03 | CHECK(manager->findByPath("one.tif")->id() == a) 等三处直接对 findByPath 返回值解引用（返回 nullopt 时 UB/崩溃而非可诊断断言失败） | 先绑定 hitOne/hitTwo/hitDotTwo，各自 REQUIRE(has_value()) 后再 CHECK(->id() == a/b/b) | 空命中变成干净失败的 REQUIRE，相等断言原样保留；与第 519 行 missing.tif 无值断言方向一致 |
| TE-05-F04 | 固定目录 sicnu_envi_format_test 与 sicnu_test_data_doctor/<name> 跨进程共享（data_formats 的 GDALOpen 句柄后续行也一并处于同一目录作用域） | 两处改为 random_device 唯一目录 + RAII 清理（doctor_batch 以静态进程根隔离所有子用例并在退出时回收） | 消除并行互删；ENVI 栅格读写与批量 doctor 断言不变 |
| TE-05-F05 | fs::path::string() 在 Windows 返回 ANSI 代码页字节，传给 GDAL C API / 项目 UTF-8 路径接口在中文 TEMP 下乱码 | GDAL 调用点改为 sicnu::portable::pathToUtf8(path)；doctor_batch 中所有 std::string 路径统一用 pathToUtf8/pathFromUtf8 跨边界（复用 portable.h） | Linux 下 pathToUtf8 即 path.native() 字节等价（测试 100% 通过验证），Windows 下 GDAL 与项目路径接口均按既有 UTF-8 约定接收；不新增助手 |
| TE-07-F05 | slowReader / readerThreadA / slowRead 三处线程未 join 前执行 REQUIRE(waitUntil(...))，失败展开进入 std::thread 析构 → std::terminate | 三处各加 JoinReaderOnExit（RAII：析构先调用 cancelFetches(url) 唤醒再 join，同时保留原显式 join 幂等） | 把失败路径的进程 abort 变成可诊断的 Catch2 断言失败；原超时/取消/字节正确断言全部不变 |
| TE-11-F05 | SICNU_MCP_WORKSPACE 在尾部手工恢复（中间两处 REQUIRE 失败会跳过恢复，污染后续用例） | 改用局部 RAII WorkspaceEnvGuard：析构按 saved.isNull() 精确 qunsetenv 或 qputenv 恢复原值 | 环境隔离加强，全部断言不变 |
| TE-11-F09 | SICNU_HTTP_ALLOW_PRIVATE 手工保存恢复，且指针保存跨中间语句（非 RAII） | PrivateEnvGuard（保存存在性与原值）析构恢复原值或 unsetenv | 与原语义一致但覆盖所有出口；loopback 私网拒绝断言不变 |
| TE-11-F13 | EnvRestore 析构无条件 qunsetenv(SICNU_MODEL_GPU / SICNU_MODEL_VRAM_MB)（测试前环境已有值时被清掉） | 构造时记录 QByteArray 与 isNull（是否存在），析构按原值/原缺失状态 qputenv 或 qunsetenv 恢复 | 环境恢复精确到原状态；VRAM 预算拒绝断言不变 |
| TE-12-F03 | CourseRoot 根目录固定 r29_t04_ledger_<tag> 且先 remove_all（跨 worktree 并行冲突） | 根目录加 random_device 后缀，并新增 ~CourseRoot() 析构 remove_all | 跨进程目录隔离与退出清理；课程闭环断言不变 |
| TE-12-F04 | threadA 启动后到 threadA.join()（:314）之间有 REQUIRE(waitUntil(...))，超时失败栈展开 std::terminate | threadA 创建后立即声明 RAII CancelJoinGuard（析构置 cancelA=true 并 join） | 提前失败时取消并回收 worker，正常路径先 cancel 再 join 的时序不变 |
| TE-13-F05 | CHECK 错误码 session_not_a_file（先把旧 session 文件删了建同名目录）；最后 REQUIRE(rmdir) 后由测试亲手 restored.write(before) 再 load 检查 | 不删旧文件，对 session 目录设只读权限（RAII DirPermGuard 恢复）注入真实写失败 → CHECK 错误码 session_write_failed、summary 含 'left intact'；直接读取磁盘上生产留下的 session 文件 CHECK(onDisk.readAll() == before)，不再由测试重写 | 消除'测试自己写回旧字节'的假证据；真实验证生产 QSaveFile 预发布失败不破坏旧文件，oracle 显著增强 |
| TE-13-F06 | uniqueTempDir 用 hash(tag) 固定目录、互相 remove_all，且 64/64/8 MiB 文件每次运行遗留 | 目录名加入 random_device 与原子计数 + 静态 DirCleanupRegistry 进程退出时 remove_all | 并行进程互不删目录且磁盘大文件用后回收；journal 读上限断言不变 |
| TE-13-F07 | release.release() 之前执行三个 REQUIRE（含 QDir::setCurrent(other.path())），失败展开使 worker 永久阻塞在 release.acquire() 且 CWD 残留被改 | 记录切换前 cwd，声明 RAII GateAndCwdGuard（析构 release 信号量并 QDir::setCurrent(cwd)） | 信号量多 release 一次对局部 QSemaphore 无副作用；正常执行顺序与断言不变 |
| TE-14-F01 | readBand 返回空向量时直接 REQUIRE(std::isnan(velocityI[0])) 与 velocityI[7]（越界 UB） | 索引前增加 REQUIRE( velocityI.size() == static_cast<size_t>( kN ) * kN ); | 新增尺寸前置断言，后续数值断言原样保留，oracle 只增不减 |
| TE-15-F03 | fence() 内 while(done==0) 无超时上界自旋，worker 卡死/调度失败则永久挂死只能等外层 CTest 超时 | fence 返回 bool 并在 10s QElapsedTimer 预算内自旋；两处调用点 REQUIRE(fence(pool)) 使超时成为明确断言失败 | 正常路径行为不变，超时由静默挂死改为快速带名失败；测试文件全 15 用例通过 |
| TE-16-F05 | setSharedBrokerForTest(&broker) 后靠末尾手动 setSharedBrokerForTest(nullptr)，三条 REQUIRE 任一失败会留下指向已析构栈对象的悬垂全局指针 | 改由局部 RAII BrokerReset 析构置 nullptr（覆盖所有出口） | 全局状态生命周期清理，三条数值断言不变 |
| TE-16-F06 | releaseBlocker 仅在正常流程 :565 置 true，之后 :567 等 REQUIRE 前若 :543/551 失败展开则 blocker 死循环 → QThreadPool 析构卡死 | 在 pool.start 前声明 RAII BlockerReleaseOnExit（析构先 flag.store(true) 再 pool.waitForDone()） | 守卫析构早于局部 QThreadPool pool 析构，保证失败展开时先放锁排空；所有行为断言不变 |
| TE-17-F07 | makeTempDir(name) 固定目录名，两个 worktree/进程互相 remove_all 同名目录 | makeTempDir 名加 random_device+原子计数后缀并注册到静态 Registry 退出时清理 | 跨进程唯一目录；加载断言不变（本文件 loadProblems 相关另条 TE-17-F13 另行处置） |
| TE-17-F08 | sicnu_test::setEnv 覆盖 SICNU_MCP_WORKSPACE 后末尾手工 unsetEnv：中途 REQUIRE 失败不清理，且运行前已有该变量值时被错误清除；store 也未在失败时 close | 改用可移植层既有 sicnu_test::ScopedEnv（自动保存/恢复原值或恢复未设置）+ RAII StoreCloseGuard 关闭 NotificationStore | 复用 tests/support/sicnu_test_portability.h 既有 ScopedEnv（不新增助手）；工具成功与 DB 存在断言不变 |
| TE-17-F09 | setSafeModeActive(true) 后 :116 REQUIRE_FALSE(fx.window.hasPluginHost()) 失败则跳过 :122 setSafeModeActive(false)，污染后续所有用例 | setSafeModeActive(true) 后立即声明 RAII SafeModeResetGuard（析构 setSafeModeActive(false)） | 安全模式全局开关覆盖所有出口；hasPluginHost 与 registry 空断言不变 |
| TE-18-F02 | QObject::connect 后多处 REQUIRE 在 QObject::disconnect(connection)（:328）之前，失败展开使单例 coordinator 继续持有捕获栈上 states/statesMutex 的 lambda | connection 建立后立即声明 RAII ConnectionGuard（析构 QObject::disconnect），保留原 :328 显式 disconnect（重复 disconnect 幂等） | 消除失败路径悬垂回调，状态机与日志断言不变 |
| TE-18-F03 | canceler 线程创建后至 canceler.join()（:468）之间有多处 REQUIRE（含 :460/:461），失败展开触发 joinable std::thread 析构 → std::terminate | 线程创建后立即声明 RAII ThreadJoinGuard（析构 if (t.joinable()) t.join()） | 把失败时的进程 abort 变为可报告的断言失败；正常路径 join 与全部回归断言不变 |
| TE-02-F05 | if (doc.isMember("causes") && doc["causes"].isArray()) 包裹循环：causes 缺失或非数组时零断言通过 | REQUIRE(doc.isMember("causes")); REQUIRE(doc["causes"].isArray()); 再循环 CHECK(code != "some_warning") | 按 SUG 先钉住 causes 存在且为数组（本机 explainDecisionChain 实际返回该数组，15 组中该用例通过），消除条件跳过 |
| TE-02-F06 | setPath/setDefaultFormat 后末尾硬编码 setDefaultFormat(NativeFormat) 且不恢复原 IniFormat path，中途 CHECK 抛异常不执行 | 保存 prevFormat 与 prevIniDir（QSettings 三元构造 fileName 父目录）并用 SettingsScopeGuard 析构恢复 | 精确恢复原默认格式与原 IniFormat 路径，而非假定 NativeFormat；syncZoom 三态断言不变 |
| TE-02-F08 | 手动恢复 sForceRasterizeGeometriesFailure（异常时跳过恢复污染后续用例） | HookRestoreGuard RAII 保存旧 hook 并在析构恢复 | hook 清理覆盖异常/断言路径；failed.ok 与错误文案三条断言不变 |
| TE-02-F09 | customExec 只提供 submit 返回 17L 不提供 cancel；session 析构回退真实 TaskCenter::cancelTask(17) | 增加 customExec.cancel = [](long taskId){ return taskId == 17L; }（rs_georeferencing_session.cpp:504 确认 mCustomExecutor.cancel 非空即优先走 fake） | 消除对进程单例 TaskCenter 中同 id(17) 任务的误取消；single-flight 拒绝断言不变 |
| TE-03-F08 | CHECK(highResult.output["iterations"].asInt() <= 10)（上限回退或提前收敛都通过；fixture 实际 6 轮即收敛） | 保留 iterations<=10 且新增 >=1；新增 midInput(max_iterations=3) 断言 midResult.output["iterations"].asInt() == 3 | 实测 swarm fixture 在 99 预算下第 6 轮即收敛（原“非收敛”注释过时），故用预算 3 的半途停止（精确 ==3）证明迭代预算机制真正在修复中途生效；预算回归无视 budget 直接失败。test_mapspec 全 248 用例通过 |
| TE-03-F09 | try { run.execute(cancel, cb); } catch (const ChunkCancelled &) {}（execute 若吞掉 ChunkCancelled 正常返回，空 catch 体照常通过） | bool sawCancelled = false; try { run.execute(...); } catch (const ChunkCancelled &) { sawCancelled = true; } HARNESS_ASSERT(sawCancelled, "ChunkCancelled must propagate out of execute()"); | 原注释即声明'expected: ChunkCancelled propagates out of execute()；其它行为是真缺陷必须失败'，但代码从未检查异常确曾抛出；新断言让注释契约真正可失败，oracle 增强 |
| TE-04-F07 | 函数内 static QApplication application(argc, argv) 栈静态对象在 atexit 析构（锚点 365-373 漂移至 :36），若 QGIS 全局对象后构造先析构存在析构序风险 | 改为堆分配进程驻留 `static auto *application = new QApplication(argc, argv);`（先判 instance() 幂等创建不变） | 消除 atexit 析构顺序风险；QGIS 测试 sanitizer lane 已统一 detect_leaks=0（tests/CMakeLists.txt:131-132）。本机全文件 1/1 通过 |
| TE-04-F09 | 纯数字校验后用 std::atoi 解析超长数字串——超出 int 范围属未定义行为/钳制不确定 | 改用 std::from_chars 解析到 int，检查 ec==std::errc()、解析指针到达末尾且 k>0，否则 _Exit(65) | from_chars 对溢出明确返回 result_out_of_range 且不修改目标值，消除 atoi 溢出问题；坏 harness 输入退出码 65 契约不变 |
| TE-04-F10 | independentlyContained 把 char* reinterpret_cast 为 const char8_t* 构造 u8string 读取——char8_t 非标准别名类型，存在 strict-aliasing UB | 改为逐字节 push_back(static_cast<char8_t>(static_cast<unsigned char>(ch))) 拷贝构造 u8string（不用 reinterpret_cast） | 字节序列完全一致但消除别名 UB；independentlyContained 的全部路径判定逻辑不变。文件 4/4 通过 |
| TE-04-F11 | Unicode manifest 用例手工 fs::create_directories(root) + 末尾 fs::remove_all(root)（中途 REQUIRE 失败泄漏目录） | 改用文件内既有 RAII ScopedTempDir tmp（析构 remove_all），删除尾部手工清理 | 清理方式变更，测试断言（exitCode==5/6 与错误消息）逐条不变 |
| TE-04-F12 | 固定 sicnu-census-unknown-runtime-test 与 sicnu-fuzz-manifest 目录先 remove_all（重叠测试进程互删） | 两处改用 random_device 后缀根目录 + 局部 RAII RootGuard/DirGuard 析构清理 | 并行隔离且清理覆盖失败路径；census/模糊测试断言不变 |
| TE-04-F13 | 用例验证 findFile 不改 CWD（CHECK(QDir::currentPath()==originalCwd)），但若产品回归真的改了 CWD，失败测试会把错误 CWD 留给后续所有用例 | 测试入口声明 RAII CwdGuard（析构 QDir::setCurrent(originalCwd)） | 保留原 CWD 检查（仍能抓住产品回归并判失败），但把污染限制在本用例内 |
| TE-04-F14 | 仅 CHECK(property.transformer() == second)，未验证用例标题承诺的 releases previous transformer | TrackingTransformer（析构置外部 bool 标志）：替换后 CHECK(firstDeleted)、CHECK_FALSE(secondDeleted)，property 离开作用域后 CHECK(secondDeleted) | oracle 显著增强：现在真正断言旧对象被释放与新对象被持有（注：清单提到的次级位置 test_core_swarm_w2_08.cpp:537-550 在当前 master 不存在——该文件仅 82 行且无 transformer 用例，已核实） |
| TE-04-F15 | settings.outputDirectory 固定 /tmp/w2_02_never_created，预先存在同名目录或被他人创建时使 CHECK_FALSE(exists) 假失败 | 放入新建空 QTemporaryDir uniqueParent 下的子路径 filePath("w2_02_never_created") | 父目录每次全新保证子路径初始不存在；拒绝动画导出与 # 错误断言不变 |
| TE-04-F16 | loadConfigString 两次后仅 SUCCEED(...)（无状态检查：malformed 被接受或 valid 未加载都绿） | 前置 setSslPeerVerifyDepth(77)，两条 malformed 输入后 CHECK(depth == 77)（拒绝且未改状态），合法输入后 CHECK(depth == 2)（成功加载） | 对照 qgsauthconfig.cpp:388-402 的早退点在赋值之前、合法解析 depth 来自 peerverify[1]；用真实 getter 断言替换恒过 SUCCEED，oracle 显著增强 |
| TE-04-F17 | dirEntries 列表声明并被 append 64 次但全文件从未读取（死数据） | 删除 dirEntries 声明与 append（保留 entries 与原有 fd 句柄泄漏检查 CHECK(fdCount()-fdsBefore <= 3)） | 纯死代码清理，所有行为与句柄泄漏断言不变 |
| TE-07-F13 | REQUIRE(layer->dataProvider()->block(...) != nullptr);（返回的 QgsRasterBlock 裸指针直接丢弃，永不释放） | const std::unique_ptr<QgsRasterBlock> probeBlock(layer->dataProvider()->block(...)); REQUIRE(probeBlock != nullptr); | 块所有权交给 unique_ptr；非空断言与原像素值 CDF oracle 不变 |
| TE-07-F15 | 无跨设备暂存路径时 WARN(...) + return（用例计为通过，主备份恢复分支静默失去覆盖） | SKIP("staging on a second device (e.g. /dev/shm) is unavailable: ...")（或 SKIP_RETURN_CODE=4 由 CTest 记为 skipped） | 仅把'分支未运行的假绿'改为显式 SKIP，分支运行时的回滚断言全部原样保留。本机实测 /dev/shm(st_dev=25) 与 /tmp(st_dev=58) 跨设备，用例完整执行并通过（未跳过） |
| TE-07-F17 | 固定文件名 jsonio_rf_test.json 直接写 temp 根目录，并行互相截断、失败遗留，末尾 std::remove | QTemporaryDir-free 纯 stdlib RAII TempDirGuard（随机目录名）包住文件，去掉尾部手工 remove | jsonio 为纯 Qt-free 目标，未引入 Qt 依赖；bounded 读取断言不变 |
| TE-07-F20 | temporal(:203-225) 与 SAR(:256-273) 两个 GDAL 读取块在 GDALClose/OSRDestroy 前有多个 REQUIRE（失败泄漏句柄；清单次级位置 940-957 实际对应 SAR 块，符号重定位至此） | GDAL 数据集用 unique_ptr<..., &GDALClose>、OSR 空间参考用局部 RAII SrsGuard 管理，覆盖所有提前退出路径 | 句柄清理覆盖所有出口；维度/仿射变换/EPSG:32648 空间参考比对断言原样不变 |
| TE-07-F21 | 三处固定 temp 目录名（labsrc_alias_duplicate / labsrc_noreg / labsrc_registry_containment 及同名兄弟文件）先 remove_all 再写，并行进程互删；noreg 用例从不删除目录；中途 REQUIRE 失败遗留目录 | 改用局部 RAII TempRootGuard/TempDirGuard/ContainmentRootGuard（根目录带随机后缀隔离，containment 用私有父目录使 ../labsrc_registry_outside.labspec.json 相对关系不变，析构统一 remove_all） | 消除跨进程同名互删与目录泄漏；JSON 内容、相对路径逃逸测试语义与全部加载断言不变 |
| TE-07-F23 | 4 个用例修改 SICNU_LLM_KEYCHAIN / QSettings format / org/app 名称后不恢复（203-204/264-265/310-311 只改 org/app） | 文件级匿名命名空间 LineageAppStateGuard 捕获四项原状态并在析构恢复，四个修改点全部实例化 | 全局环境/设置状态用例间隔离；谱系断言不变 |
| TE-10-F08 | 固定魔法数字墙钟门禁 CHECK(elapsedMs < 1000)（未绑定结构化 timeout 配置） | options.handshakeTimeoutMs 设为 3000 并断言 CHECK(elapsedMs < options.handshakeTimeoutMs / 3)（1/3 预算比例，数值上仍是 1000ms 上限，由结构化配置派生） | 保留 fail-fast 上限（超时回归会烧满 3000ms 握手而远超 1000ms 上界），时间预算显式来自结构化 SpawnOptions.timeout 配置，符合原 SUG 第二方案 |
| TE-14-F06 | uniqueTemp(const char*) 定义后全文件零调用（Dead Code，亦触发编译器未用函数告警） | 删除未使用的 uniqueTemp() 辅助函数 | 纯死代码删除，用例断言不变 |
| TE-15-F04 | QThread::msleep(25) 依赖文件系统 mtime 粒度 ≤25ms（FAT/网络盘可能 mtime 不变导致后续 REQUIRE(lastModified()!=before) 假失败） | 重写后打开文件（QIODevice::ReadWrite，不截断）显式 setFileTime(mtimeBefore.addSecs(2))，去掉固定 msleep(25) | mtime 差值确定性为 2 秒（不依赖时钟推进与 FS 粒度），原 REQUIRE(after.lastModified() != mtimeBefore) 与后续缓存失效断言原样保留。首轮用 WriteOnly 触发 Qt 隐含截断致 size==0 失败后当场改 ReadWrite 复测 15/15 通过（如实记录） |
| TE-16-F10 | 4 个文件的临时目录或 .db 文件每次运行遗留（pid+counter 目录/文件名无删除） | 三处 makeTempDir 加静态 Registry 在进程退出时删除全部子目录及空父目录；uniqueDbPath 记录全部路径并由静态 DbRegistry 退出时删除 .db/-wal/-shm/-journal | 临时产物生命周期闭合到进程退出；既有测试断言不变。注意 3 个次级文件不在原 166 主目标列表，已补建并先测基线 36/36 通过后复跑 |
| TE-16-F13 | no-write oracle 只查 insideTarget/guarded.tif（真实发布落点 insideTarget/outputs-export-*/guarded.tif） | 保留原检查并新增 CHECK(QDir(insideTarget).entryList({"outputs-export-*"}, Dirs\|NoDotAndDotDot).isEmpty()) | 直接断言发布目录下不存在任何 outputs-export-* 产物目录，堵住实际发布路径漏检，oracle 增强 |
