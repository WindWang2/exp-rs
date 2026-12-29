# REVIEW_LOG — standing-gates-green-202612

三份只读独立审查。行格式：`| 审查# | 级别 | 发现 | 处置 | 状态 |`。审查对象为工作树当前态（WP B/C/D 编辑落盘后、分笔 commit 前）；审查 #1/#2 与全量构建并行执行。

## 审查 #1 · 基线审计复算（子代理 1，Explore 只读）

四组事实复算（10 缺失模块 / digest 消费点 / 7 点位 / 模块登记）+ 两项门禁脚本独立复跑（`check_module_includes --build` exit 0、`modules.py check --build` exit 0、`modules.py includes` exit 0）。**P0 = 0，P1 = 0。**

| 审查# | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 1 | P3 | BASELINE §3 把 `workflow_runtime` 层号写成 3 (services)，modules.json 实为 4（与 cli 同层） | 已修正 BASELINE（同层声明合法、无向上边/无环的实质结论不变） | fixed |
| 1 | P3 | `cli.depends_on` 的 `contracts` 无已登记链接边支撑（唯一边来自未登记可执行 `contract_inventory`；闭包可达） | 不采纳移除——基线既有声明（#3002），非违规，移除属无关 churn（DECISIONS D-021） | justified |
| 1 | P3 | `sicnu_digest` 导出未随头文件（install(FILES) 缺 digest.h，SDK 消费方拿到无头目标） | `install(FILES durable_sidecar.h portable.h digest.h …)`（D-020） | fixed |
| 1 | 信息 | 残余 SCC 环 1 个（size 4，L5 集群；基线为 [5,2]）——脚本信息性报告，不进退出码 | 记 PR_BODY P1(out of scope) | documented |
| 1 | 流程 | 4 个文件（help_system_controller.cpp、main_cli.cpp、app_paths.h、runtime_paths.h）晚于最后一次 configure——正式证据前须再做 configure + 门禁复跑 | 已执行：修复后全部静态门禁行复跑 8/8 绿；build-dir 行在全量构建后复跑（见 EVIDENCE Phase 5） | fixed |

## 审查 #2 · 对抗审查 + 终审（子代理 2，Explore 只读）

五条攻击面（depends_on 合法化 / ODR 双重符号 / 包装头删除语义 / 接缝等价性 / 门禁判定规则未改动）逐条攻击。**判定规则零改动证实**（scripts/dev diff 仅 4→6 个期望常量 + README 文档 + 一行 GATES 追加）。发现：

| 审查# | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 2 | P1 | `tests/test_verify_chain_locale_matrix.cpp:637,666` 残留 `sicnu::preflight::sha256Hex`（包装头已删 → 编译失败）。根因：主代理早前的 grep 用 `head` 截断漏掉后缀命中 | 替换为 `sicnu::digest::sha256Hex`；并做无截断全量复查（`git grep -E 'planner::sha256Hex\|preflight::sha256Hex\|repair::sha256Hex' -- src tests` → 仅注释命中）；同文件重复 include 去重（D-019） | fixed |
| 2 | P1 | `tests/test_repair_planner_schema.cpp:129-130` 删 `using namespace sicnu::repair` 后 `jsonToString` 名字不可达（ADL 只搜 Json 命名空间）→ 编译失败 | 匿名命名空间补 `using sicnu::repair::jsonToString;`；同文件其余未限定名经 RepairPlan 实参 ADL 可达（逐个核对）（D-019） | fixed |
| 2 | P1 | phase8 期望常量经 WP D 自己的编辑再次过期：`rs_processing_framework` 又移出 digest.cpp（−1 TU），门禁算法实测 29/258 vs 我同步的 30/259 | 常量再同步 29/258 + 归因注释补第二笔（D-018/D-020）；README 叙述同步 | fixed |
| 2 | P1（流程） | 改动集未提交：6 个新文件 untracked 而 tracked 文件已依赖它们——任何"只提交 tracked"的操作都会产生配置失败 | runbook 分笔 commit 方案已把全部新文件按 WP 归属纳入 staged 集合（Phase 7 执行） | planned |
| 2 | P3 | sdk 导出面无头目标（同审查 #1 P3-3） | digest.h 随 sdk 安装（D-020） | fixed |
| 2 | P3 | "四分叉奇偶"测试退化为单实现自比（只剩 `sicnu::verify` 一个独立分叉）——统一化的必然结果，防线不可静默失效 | 同文件加注释说明分叉收敛事实与残余覆盖（v vs g 仍互检）；不改测试名（改名属无关 churn） | justified |
| 2 | ✅ | 攻击面 1（depends_on 合法化）不成立：10 模块 10/10 有真实链接边、零多余声明、无环无向上边；登记暴露的 cli→app_shell 真实上行边已被下沉修复 | — | — |
| 2 | ✅ | 攻击面 2（ODR）不成立：digest.cpp 全图单编译点；sicnu_processing(.so) PRIVATE 链接的符号插入分析无双定义路径；守卫允许清单扩展未弱化既有拒绝能力 | — | — |
| 2 | ✅ | 攻击面 3 重载解析/substr 语义逐字节等价（12 处调用点无一误选；64 字符 hex 上 substr(0,16) 恒安全；repair 三处原 `resize(16)` 等价未动） | — | — |
| 2 | ✅ | 攻击面 4（接缝）非假等价：help TUs 零 workbench include；链接拓扑与基线同构（STATIC 未解析符号仍由最终链接/test fixture 解析，与基线逐字节同路径）；moc 兼容（QObject 第一基类、信号保留）；5 个纯虚签名全等；快照/枚举下沉逐字段一致、metatype 单处 | — | — |

## 审查 #3 · Standards/Spec 审查（子代理 3）

（待全量构建 + 目标化测试完成后执行；核验 `.agents/AGENTS.md` 四准则、Completion gate 1–10 逐条、证据正则匹配数。）
