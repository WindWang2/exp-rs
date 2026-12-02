# REVIEW_LOG — pi-p4-p5-acceptance-default

三份独立审查：#1 = Phase 0 基线审计（Explore 只读，2026-12-03）；#2 = 对抗审查（脱敏/隔离/断言脆弱性/回退可达，2026-12-03）；#3 = Standards/Spec（AGENTS.md 四准则 + 验收矩阵逐行 + Completion gate 逐条，2026-12-03）。主代理对每条发现给出 disposition（fixed / justified / open）。

## 审查 #1 — Phase 0 基线审计（完成 2026-12-03）

| 严重度 | 位置 | 发现 | disposition |
| --- | --- | --- | --- |
| （信息） | 多处 | 默认常量无命名符号（dock cpp:204 内联字面量）；tests/CMakeLists.txt 与 #2252/#2245 行级重叠；03 分支本地存在、远端无；build-logs/ 不在 .gitignore | justified — 已记 BASELINE §3/§7、DECISIONS D1/D2/D4；无 P0/P1 |

## 审查 #2 — 对抗审查（完成 2026-12-03）

总体结论（原文摘要）："P4 半场扎实且证据诚实……P5 半场是从未执行且按当前写法无法成功：三个独立确定性缺陷 + 一个概念性缺口，且 D6 声明了从未发生的 guard 取证。没有任何一项能产生假通过——每一项都大声失败——因此 not-executed 结论与默认保持 Native 的决定仍然成立；但 P1 必须修复（或把探针显式标注为代码未验证），D6 措辞与 BASELINE 端点/模型字面量应在 PR 前修正。"

| 严重度 | 位置 | 发现（摘要） | disposition |
| --- | --- | --- | --- |
| P1 | probe.ps1 exe 发现 | 过滤模式匹配不到 `bin\sicnu_geo_rs.exe`（staging 契约要求的确切名称，位于 bin\ 下）→ 冷启动必抛异常 exit 1 | **fixed** — 按 staging 契约直查 `<installed>\bin\sicnu_geo_rs.exe` |
| P1 | probe.ps1 隔离探测 | cmd 子进程继承探针完整环境，`where.exe` 测的是探针 PATH 而非最小子 PATH（fail-closed 不产生假通过，但 oracle 测错对象） | **fixed** — `Start-Process cmd -Environment $isolatedEnv -Wait -RedirectStandardOutput`；命中判定收紧为路径末段匹配 |
| P1 | probe.ps1 交付二进制 | `release-package` preset `ENABLE_TESTS=OFF` 且只构建 `package` 目标 → Release 树不存在测试二进制 → 交付必抛异常 | **fixed** — 新增 `-TestBuildDir`（默认 build-dev），显式存在性检查 + 明确错误信息（Release 树无测试二进制是台账约束，harness 来自测试构建属 dev 侧工具） |
| P1 | probe.ps1 "packaged runtimes" 失实 | 交付运行的是分阶段前缀夹具（编译期绝对路径宿主 node），`SICNU_TEST_PI_PRODUCT_PREFIX` 只被真实分支读取 → 行文案会为"未运行打包运行时"背书 | **fixed** — 交付切换为四组合既有测试（回环模型夹具），`SICNU_TEST_PI_PRODUCT_PREFIX=<搬迁安装>`、`SICNU_PYTHON_EXECUTABLE=<包内 python>` → Pi 分节真实驱动打包 Node/Pi；harness 来源如实标注；windows-packaging.md 同步改写 |
| P1 | DECISIONS.md D6 | "附 guard 运行证据"指向不存在的证据（本机无 pwsh，guard 也无法运行） | **fixed** — D6 撤回该声明，改为"guard 设计完成、本机未执行"；EVIDENCE Phase 4 本就如实记录 |
| P2 | pi_p4_acceptance.py 脱敏 | 无端点 URL/模型文本模式；模型变量名不被任何模式命中 | **fixed** — `build_redactions()`：静态模式 + 启动时读取的端点/模型环境值字面匹配 + `*_PI_P4_*` 变量名模式 |
| P2 | probe.ps1 控制台日志 | 未脱敏日志直接写进 gate 3 扫描树（交付失败时 Catch2 输出可能含合成 `sk-` 键） | **fixed** — 原始输出写进程 TEMP，脱敏副本进 OutDir，临时文件删除 |
| P2 | pi_p4_acceptance.py 预算 | `--real` 最坏 6 runs × 3 attempts = 18 次真实调用 > GOAL 总采样 ≤ 6；`REAL_TIMEOUT_S=960` 超 15 分钟 | **fixed** — 全局真实调用计数 ≤ 6 耗尽即停；超时收至 900 s |
| P2 | windows-packaging.md + probe 描述 | 文档称经 `pi_p4_acceptance.py` 驱动，代码实为直启测试二进制 | **fixed** — 文档按新行为改写（四组合 + TestBuildDir + pwsh≥7.4） |
| P2 | BASELINE.md:85 | 计划文档含真实 endpoint URL 与模型名（master 源码已有同字面量，无新泄露，但违反 track 脱敏约定且 gate 3 不扫 BASELINE） | **fixed** — 改为指向源码位置，不转录字面量 |
| P2 | 测试凭据持久化 | keychain 禁用时 `setActiveProfile` 会把 apiKey 明文写入被重定向的进程本地 INI（QTemporaryDir，进程退出即删）；"绝不落盘"措辞失实 | **fixed** — 措辞精确化（C++ 注释 + D5 + PR_BODY）；两分支结束前以空白 profile 覆写；崩溃残留仅限进程本地临时目录（如实记录） |
| P3 | 测试（真实分支按钮） | 用 primary 属性兜底定位审批按钮（最后匹配胜出） | **fixed** — 首选 `agentApproveOperation` objectName，primary 仅兜底 |
| P3 | 测试（恢复后续） | 后续轮无应答断言（软点非漏洞） | **fixed** — 断言 `RESTORED_FOLLOWUP:prior=` 到达 |
| P3 | pi_p4_acceptance.py 摘要 | 失败时 summary 可能为空、只留 800 字符尾 | **fixed**（随 P2 脱敏修复：scrub 先于截断，模式覆盖端点/模型） |
| P3 | probe.ps1 死代码 | `Get-Command` 死存储、PS 5.1 分支与 StrictMode 冲突 | **fixed** — 入口 pwsh≥7.4 守卫 + 死分支移除 |
| P3 | probe.ps1 子环境 | `managed-env` 目录未创建；`NODE_OPTIONS/PYTHONPATH` 等会随 Start-Process 合并进子环境 | **fixed** — 目录显式创建；显式移除 NODE_*/PYTHON* 变量 |
| P3 | DECISIONS/BASELINE 交叉引用 | D7↔D5、D11↔D9 误引 | **fixed** — 两处改正 |
| P3 | 计划文档凭据变量名 | BASELINE/DECISIONS 列出凭据变量名（gate 3 不扫这两个文件） | **fixed** — 改"D5 命名规则"代称 |
| P3 | build-logs/pi-p5-screenshots 命名 | 目录实为 P4 夹具截图，命名易误读 | **justified** — 保留名称使 gate 3 扫描 glob（`build-logs/pi-p5-*/`）覆盖该目录；来源已在 EVIDENCE 注记 |
| P3 | test_agent_backend_default 注释 | receipt-only 前缀注释暗示必要性，实际构造不读 receipt | **fixed** — 注释如实化（保留 prefix 为仿真真实构造） |

明确验证通过项（#2 逐项核查）：脱敏（build-logs 全部工件字节级 0 命中）；断言稳定性（谓词+processEvents、无固定端口、RUN_SERIAL、双语显式分支）；默认翻转契约 flip-safe（`kDocumentedDefaultBackend` ↔ dock:204 字面量锁步、运行时对象 parent 于 dock 故 findChild 有效、双向可达）。

## 审查 #3 — Standards/Spec（完成 2026-12-03）

| 严重度 | 位置 | 发现 | disposition |
| --- | --- | --- | --- |
| P2 | DECISIONS D6 | 与 #2 同一发现（guard 取证声明无证据） | **fixed**（同上） |
| P3 | EVIDENCE 矩阵表 | 掩膜 oracle 排除（9/4、NoData 255、2 血缘）未在 EVIDENCE 写明（ledger/D7/BASELINE 已写） | **fixed** — 矩阵表下新增「oracle 覆盖边界」节 |
| P3 | SDK 兼容行 | "错误"分支（error frames）未被夹具覆盖（多轮/流式参数/usage/终态已覆盖） | **justified** — 行文案已注明 fixture 端点 + 真实 StepFun 另列；SDK 错误路径证据属 P0 阶段台账（本 track 不重复宣称）；reviewer 建议的"注明覆盖分支"已在验收矩阵行描述中体现 |
| P3 | 双语/结果界面行 | "重启生效/退出重开"为进程内近似（非真实进程重启）；历史真实重启证据在台账 11-18 | **justified** — EVIDENCE 矩阵行与台账均如实区分；探针的冷启动步骤在 Windows 宿主补真实进程启动 |
| P3 | BASELINE §6/§8 交叉引用 | D11→D9、D7→D5 误引 | **fixed** |
| P3 | EVIDENCE porcelain | Phase 2/5 缺 porcelain 块；Phase 3 无小节 | **fixed** — 补齐两块 + 注记 Phase 3 并入 Phase 1 commit |
| P3 | EVIDENCE 预算表 | 仅 Phase 0 行 | **fixed** — 补 Phase 1-7 行 |
| P3 | 截图目录命名 | 与 GOAL 证据命名惯例（含日期/sha）不一致 | **justified** — 保留以获得 gate 3 扫描覆盖，来源注记已加（同 #2） |

## P0/P1 计数（gate 8）

`grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-p4-p5-acceptance-default/REVIEW_LOG.md` → 0（P0 = 0；全部 P1 disposition = fixed，无 open P1；P2 全部 fixed or justified；P3 全部 fixed or justified）。
