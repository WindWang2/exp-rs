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

## 审查 #3 · Standards/Spec 审查（子代理 3，Explore 只读）

四准则逐条 + Completion gate 1–10 静态核验 + 证据正则匹配数复跑。**P0 = 0，P1 = 1（表述先行），P2 = 2，P3 = 4。** 总评："diff 质量高——三份下沉头逐字搬运、接缝最小、suitability 展开逐字节等价、modules.json 编辑全部有记账、零无关 churn"；全部运行类验收 PENDING-BUILD（与构建重试对齐）。

| 审查# | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 3 | P1 | PR_BODY 验收段先于证据断言 WP E 结果（phase_gates 15/15、全量构建 exit 0、drift 0 失败），EVIDENCE 无 Phase 5 节 | push 前以实际命令退出码重写验收段；ENV 阻塞期间明确标注 PENDING/重试中 | fixed (WP E) |
| 3 | P2 | gate 5 的 grep 在提交树上有 3 处命中 = test_digest_wrappers_removed.cpp 的 `__has_include` 负钉——GOAL 写 scope（要求钉）与 gate 5 字面（要求零命中）自相矛盾；EVIDENCE BCD-5/PR_BODY 表述过时 | 取实质（src 零残留）：EVIDENCE 补注、PR_BODY 措辞改为"src 下无匹配 + tests 唯一命中为 GOAL 要求的负钉" | fixed |
| 3 | P2 | D-018 记账失实：声称 phase4/5 脚本有归因注释，实际无（注释插入锚点 `SPLIT_SPECS` 与两脚本的 `SPLITS` 不符，静默无效） | 注释补齐（锚点改为 SPLITS）；D-018 记账恢复为真 | fixed |
| 3 | P3 | README phase8 行写 "259 TU" 与同段 29/258 矛盾 | 改 258 TU | fixed |
| 3 | P3 | tests/CMakeLists.txt 的 fixture 编辑不符"只追加注册行"letter（内容已披露，缺定性） | PR_BODY 补一句定性（D-014） | fixed |
| 3 | P3 | gate 8 scripts/dev 允许清单偏差（phase4/5）未在 PR_BODY 点名 | PR_BODY R2 行补点名（D-018） | fixed |
| 3 | P3 | test_task_center_seam 第二用例超严格最小钉面 | D-016 已记，justified | justified |
| 3 | ✅ | 四准则 3.1/3.3/3.2 合规；gate 3/9/10 与两条存在性断言静态全绿；证据正则复跑除 gate 5 letter 外全部一致（214/996、0/0、0 泄漏 0 重复、`__has_include` 钉 -N=2、`test_task_center_seam` -N=1） | — | — |


## 审查后的构建暴露项（非审查发现；全量构建/ctest 实测，均属本 track 自己新增或改写的行）

| 来源 | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 全量构建 | P1 | 5 个测试 TU 编译错误（input 声明误删、`RepairAction` 依赖 using-directive、`vocab` 别名误改、`__has_include` 用于预处理指令外、`ensureApp` 签名） | commit `f0ff75f11c`（D-025） | fixed |
| 全量链接 | P1 | `test_command_surface_seam` 缺 `CommandHelpSource`（在 `sicnu_help_gui`） | 链接照 `test_ux_guidance_corpus` 形态，fixture 置末（D-023） | fixed |
| ctest -N | P1 | 三个新测试未带 `TEST_PREFIX` → gate 5/6 正则匹配 0 | 三行注册补 `TEST_PREFIX "test_x::"`（D-022） | fixed |
| ctest 运行 | P2 | `TaskResourceBudget2` 行为用例的"reserve 限制"期望写错（默认 `submitStamp` 被读成已老化） | 用例改为显式新鲜/老化请求，钉真实语义（D-026） | fixed |
| ctest 运行 | 基线红 | `test_preflight::Dynamic estimates…`（`6cfb85b94f` 引入，`master-residuals.md:181` 已登记） | 不修，PR_BODY P1(out of scope) #5（D-027） | documented |

最终树：P0 = 0，P1 = 0 open（`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0）。
