# REVIEW_LOG — foundation-main-green-and-wave4-debt-202612

三份独立审查(GOAL Operating envelope,≤3 只读子代理,主代理承担 100% 实现与判断):
- 审查 #1(子代理,Phase 0 基线审计:编译同类写法完整性 / #2739 清单 / deferred 清单 / 开放 PR 重叠)→ 表 R1
- 审查 #2(子代理,内循环对抗审查 + Phase 6 复审:生命周期、线程、整数精度、错误类型;修复是否弱化 oracle)→ 表 R2
- 审查 #3(子代理,Phase 6 Standards/Spec 审查:AGENTS.md 四准则 + Completion gate 逐条核验)→ 表 R3
- 子代理失败或返回空:主代理内联完成该项审查并在此记 EVIDENCE 引用,不追加名额。

判定级别:P0(阻断/契约破坏)· P1(缺陷必修)· P2(应修)· P3(可辩护)。
门禁:P0/P1 = 0(open);P2/P3 fixed or justified。

## R1 — 基线审计(子代理 #1)

| # | 级别 | 状态 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| R1-1 | P1 | fixed | `tests/test_harness9_contracts.cpp:736`:`GDALDataset::SetGeoTransform(double*)` 成员形式收 const 数组 —— 扫描器盲区(CALL_RE 只覆盖 C API `GDALSetGeoTransform`);Tier 1 在 test_obia_integration 修复后会在此再次失败(ninja 首错即停,CI 未报) | 去 const + 扫描器补成员形式 `MEMBER_CALL_RE`;变异验证红(1 violation @ :738)→ 绿(258 sites / 24 casts / 0 violations) |
| R1-2 | P3 | fixed(文档) | BASELINE §3 四处映射勘误:2737 测试在 test_object_hierarchy.cpp(非 w4_35);2721 专用测试在 test_r31_t03_post_process_cancel.cpp 且 rs_post_process_task.cpp 为第二修复文件;2723 在 #2739 中无任何测试(r31_t03 的 +96 全属 2721);2714/2715 不共享 batch_processing_dialog(+4 属 2723) | BASELINE §3 已按勘误更新;2723/2724/2725/2732 进 wave5 补钉 |
| R1-3 | P3 | PASS | deferred 清单独立重数一致(PR_BODY 总表 159 行 / fixed=10 / fixed-upstream=125;9+15 行逐条一致);开放 PR=0;master 未前进 | — |
| R1-4 | P3 | PASS | 其余 ~160 处 SetGeoTransform 调用点"最近声明"交叉核对:const 命中仅 harness9 一处;GDALSetMetadata/OGR_L_SetAttributeFilter/SetDefaultRAT 等其它 const 参数 API 均合法(GDAL 3.8.4 签名核对) | — |

## R2 — 对抗审查(子代理 #2)

范围:`git diff 07758c42c HEAD -- src/ tests/` 的 4 处修复 + wave5 测试;逐项对抗结论(PASS 清单)全文见审查原始报告(EVIDENCE 引用)。核心 PASS:SP-04-F01 语义与 judgeStage 同值、requiredStages 未被弱化(已文档化的对齐语义);SP-05-F06 行为/边界/排序等价;SP-07-F02 无混合快照(capability 钉同一快照对象、asset 内容键控)、capFacts 生命期安全、无遗漏成员访问、digest 语义未改;W1b 断言一条未动;wave5 注册结构逐字节同型于兄弟 lane;源契约钉全部在现行源码逐条核实(负向 contains 在 #2739 前形态会红,非恒真)。

| # | 级别 | 状态 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- | --- | --- |
| R2-1 | P1 | fixed | 全局 | wave5/W1b/三处 src 修复的定向 ctest 尚未实跑(全量构建中被外部中断两次);CHANGELOG/PR_BODY 已按既成事实口吻书写 | 全量构建 exit 0 后已实跑:wave5 11/11、honesty 24/24、#2739/deferred 定向 108/108;PR_BODY 验证表按实测退出码回填,全套件未绿时 CHANGELOG 明确校准 |
| R2-2 | P2 | fixed | tests/test_app_wave5_export_behavior.cpp | "不可写路径"腿恒假通过:空 dialog 的 m_items 为空 → exportReport 在 :296 提前返回 false,QFile 路径根本到不了,对 #2725 零回归力 | 用例重写:镜像兄弟 lane(QgsApplication+initQgis)经 examination 驱动填充 m_items,拒绝落在 writer 路径(POSIX EISDIR);调用者级 delta 由源契约钉(test_app_wave5_review2739_pins,预 #2739 形态会红)承担 |
| R2-3 | P2 | fixed | src/science_context/broker.cpp(:380 后) | recipes 快照-实况分歧窗口:cache key 用快照 revision,search 读实时内容;并发 refreshRecipes() 落在快照后、search 前时 bundle 内容与其 provenance 不一致(provenance 诚实性,非正确性——每次刷新必清缓存) | search 后复核 mRecipes.revisionAndDigest(),与快照不符则跳过 mCache.put(响应仍按实发返回),维持"键 == 实际检索内容"不变量 |
| R2-4 | P2 | fixed | tests/test_r14_D_vector_edit_honesty.cpp armModalRecorder | 悬垂链 UB(既有模式,本次 +2 链放大):自续 singleShot 链持用例栈帧 QStringList 裸指针,链余量在用例结束后触发时对死帧写入 | 链改持 shared_ptr<QStringList>(存活随链);10 个调用点 + 断言解引用(*modals)机械化更新;真实旗标语法核检通过 |
| R2-5 | P3 | fixed | src/grader/grader_matcher.cpp | 探测循环缺 kind==Stage 过滤(loader 现约束下不可达分歧,属不变量局部化缺口) | 循环条件补 `criterion.kind == CriterionKind::Stage` |
| R2-6 | P3 | fixed | tests/test_grader_wave5_alternatives.cpp | 状态过滤无负向咬合(删掉 state 过滤两用例仍绿) | 补负向用例:"alternative evidence in the wrong state does not satisfy the probes"(state=Aborted → criterion 非 Earned + requiredStages 不满足) |
| R2-7 | P3 | fixed | tests/test_science_context_wave5_broker_lock.cpp | 入场等待 1s 对重载宿主偏紧 | 放宽至 10s(2000×5ms);8s/10s 主边界不变 |
| R2-8 | P3 | fixed | tests/test_app_wave5_export_behavior.cpp | 裸 QCoreApplication 下构造 QDialog 组件树,无绿色先例 | 镜像兄弟 lane 的 ensureQgisApplication(QgsApplication+initQgis) |
| R2-9 | P3 | justified | src/grader/grader_matcher.cpp 性能 | 每探测全量扫 dimensions×criteria,O(A×D×C);当前 rubric 规模(几十条)无感 | justified——grade() 入口预构建映射属扩展优化,超本修复最小面;留待真实大 rubric 需求 |
| R2-10 | P3 | justified | tests/test_r22_infra_bundle_guard.sh | stub gen_bin exit 0 使"未验证 samples 必须丢弃"分支无咬合(测试注释已如实声明) | justified——沙箱内无法真实校验;契约的两个回归方向(rm-everything / overlay)均已咬合 |
| R2-11 | P3 | justified | src/science_context/broker.cpp liveAuthority | liveAuthority 不在 CacheKeyMaterial,跨项目切换瞬时并发 synthesize 可能存入陈旧 authority 标签(单线程 UI 基本不可达,内容一致仅标签陈旧) | justified——既有 #2646 同类限界;纳入 keyMat 属契约面变更,不在本修复范围 |

## R3 — Standards/Spec 审查(子代理 #3)

范围:`git diff 07758c42c HEAD`(11 commits,1262+/59−)。总体结论:无 P0/P1;§3.1/3.2/3.3/3.4/§6 全 PASS;现场可验 5 项 gate/断言全过(gate 2 实跑 exit 0、gate 4 = 28 行 0 open、gate 7 grep = 0、gate 8 = 0、存在性断言两条输出为空);数字断言逐项复算一致(258 = 166 C API + 92 成员、24 casts;BASELINE §3 = 25 行;处置表 9/15/4 与 BASELINE §4 逐条对应)。

| # | 级别 | 状态 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- | --- | --- |
| R3-1(F-1) | P2 | fixed | PR_BODY 摘要 #3 / CHANGELOG / EVIDENCE | "10 条用例"计数落后于 R2-6 负例追加后的实际 11 条 | 三处文案统一改为 11 |
| R3-2(F-2) | P3 | fixed | src/science_context/broker.cpp:167 | 注释 "(raw-view note below still applies)" 引用的下方注释已在本 diff 删除——悬空引用 | 收尾改为 "the reinstall swaps the pointer, never mutates the object" |
| R3-3(F-3) | P3 | fixed | tests/test_r14_D_vector_edit_honesty.cpp:62 | `<memory>` 插在 Qt 头块中间,破坏 std/Qt 分组 | 移入 std 头分组 |
| R3-4(F-4) | P3 | justified + 记录 | src/recipes/lab_source.cpp:108 | SP-05-F06 无确定性回归(竞态降级需 mid-scan 删除注入) | justified——EVIDENCE 验证链节明确记 not-executed(deterministic race injection)+ 手工归因(与 recipe_registry.cpp:130 / provider_interfaces.cpp:96 的 #1463 形状逐字对齐,两处同型先例已带生产验证) |
| R3-5(F-5) | P3 | justified | src/science_context/broker.cpp:454 provenance | 并发 refreshRecipes() 窗口内 provenance 标签可滞后于实发内容(R2-3 put-guard 只保 cache 键一致性) | justified——与 R2-11 同类(liveAuthority 标签陈旧),单线程 UI 不可达,记录不处置 |
| R3-6(F-6) | 备忘 | closed | REVIEW_LOG R3 初始占位 / PR_BODY 验证表与剩余清单曾待回填 | 既定流程占位 | Phase 8 已闭合:验证表 25 行、处置表 28 行、剩余清单与 FAST_SUITE 均回填,gate 3/7 grep 复跑通过 |

§3.4 src 修复 → 测试映射:grader✓(3 用例含负例)、broker✓(阻塞 resolver 用例)、lab_source✓(10/10)、去 const✓(编译即验证 + 扫描器)、r22 oracle✓(gate 2 实跑)、W1b✓(24/24,gate 5 已跑)、#2723/24/25✓(5 钉 + 2 行为)、#2732✓(钉 + tooltip 双保险)。

## R9 post-review delta(主代理复核)

- 范围:`tests/test_io_fidelity.cpp`、`test_io_hints.cpp`、`test_io_range_cache.cpp`、`test_scripts_swarm_w1_40/41.cpp`、`test_gdal_errors.cpp`;全部为测试侧修正,无新增产品文件、依赖或构建选项。
- oracle 未弱化:palette 仍逐项校验已写入颜色;hints 仍校验真实 tile 形状;cache 仍校验 disk hit/corrupt/refetch;Python 仍校验脚本退出码与输出;GdalErrorHandler 仍要求真实 GDAL error handler 状态。
- 首批严格 20 条:operator fixture 9 + IO/Python fixture 6 + GdalErrorHandler 5;其余失败只分类,不扩大修改面。
- 最终实跑:build exit 0;wave5 11/11;honesty 24/24;#2739 精确回归 62/62;定向 108/108;lab_source 10/10;R9 IO 49/49;GdalErrorHandler 8/8;operator 19/19;OBIA 3/3。
- 全套件结论:12461 passed / 352 failed / 35 skipped / 0 Not Run;失败分类见 EVIDENCE.md `FAST_SUITE`,不含本 track 修改模块的回归。

## 门禁复核(Phase 8)

- `grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → **0**,exit 0(2026-12-21 复跑;R2-1 已 fixed)。
