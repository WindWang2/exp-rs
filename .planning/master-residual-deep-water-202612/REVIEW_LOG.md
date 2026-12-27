# REVIEW_LOG — master-residual-deep-water-202612

> 停止路径下的复核安排：原 Phase 6 三只读子代理中，#1（Phase 0 基线审计）的职责已由主代理在 Phase 0 内联完成（8 项定向复现 + 源码级抽检，见 EVIDENCE/BASELINE）；实际派出 2 只只读子代理：#1 对抗审查（对象 = tripwire 覆盖度矩阵，决策关键）、#3 Standards/Spec 审查（对象 = track 纪律合规）。#2 的对抗审查职责并入 #1 的核查清单（模型会话/网络守卫/kmeans 确定性等风险点在停止路径下无新实现，改为对属主 PR diff 的核查）。

## 审查 #1 · 对抗审查（覆盖度矩阵证伪）

**总裁决：tripwire 判定成立。证伪失败，未发现 P0。**（完整核查表已存子代理输出；要点如下）

- **反向检查通过**：8 项的 master 失败点均被至少一个 PR 的 hunk 实质触及。审查员做了独立源码级复核：R1b（以 gate 本体词法规则复刻扫描，offender 恰为 QJsonValue×3，两 PR 全补）、R1c（**Rule-13 全仓普查：无 AUTOMOC 的 moc-needing embedder 恰 3 个**——test_mcp_http_bridge / test_log_panel / test_r22_workbench_log_tagfilter，两 PR 各自全修，其余候选均有 provider/AUTOMOC/无 metaobject touch）、R2（D-005"同一用例相反 verdict"属实，且两 PR production 同向删守卫、各自与自己的测试版自洽）、R3（QWaitCondition 机制 + 2883 线程化正中；2882 仅 opt-in）、R4（契约指纹与 providerTraits 组装精确吻合；2882 打 sessionB 亦自洽）、R6（对未改动的 master 测试逐断言对账：两变体均满足 matched=1/unknown=1/unmatched=4/OA=0.5，`missingEvaluable` 直传是 OA 断言的必要条件）、R7（golden 消费点 `test_cn_product_fixtures.cpp:318-340` 实锤 + B5–B8 与 cbers.json MUX bands 逐一吻合）、R8（typed 分支可达性两法均满足）。
- **发现与处置**：
  1. P1（Phase 0 第 6 步复现未完成 + D-004 完成时态超前）→ **fixed**：D-004 改"执行中"并注明 tripwire 判定不依赖复现输出；复现在构建完成后回填，首次 commit 在回填之后（与 Standards 发现 3 同源整改）。
  2. P2（R5 oracle 数值结论不可独立复核）→ **fixed**：台账 R5 节加"oracle 经验性标注"——数值录制而非解析证明，合并后首跑若红按重录处置，勿放宽断言。
  3. P3（D-003 称 #2883 未触碰 R1 不实——两 PR 同向全覆盖 R1 三子项）→ **fixed**：D-003 矩阵与 BASELINE 矩阵 R1 三行改为"两 PR 各自覆盖"；Rule-13 普查结果（3 embedder）补入。
  4. P3（D-005 §3 把 R8 夸大为语义对立）→ 已在审查返回前由主代理自查修正（REVIEW_LOG 自查 1），本报告确证：两形状仅差一行 debug log，union 可平凡合并。
- 附带确认：identityDocument 含 plan_signature+digests（`run_snapshot.cpp:352-379`）；walk 侧 downgrade 在 master `first_divergence.cpp:870,902` 已有——R2 合并时两 production 变体的行为差异集中在 digest-less 分支。

## 审查 #3 · Standards/Spec 审查（track 纪律）

**总裁决：存在违规（1/8 项），其余通过。**（完整核验表已存子代理输出；要点如下）

| 条目 | 结论 |
| --- | --- |
| 1 worktree/命名三处一致（D-008） | 通过（`git worktree list` @ 8e5b6a3688，分支/目录/分支名均由 slug 派生） |
| 2 无仓内 build 目录 | 通过（构建走 `.build/linux-dev`；D-001 的 preset 订正被实证准确） |
| 3 EVIDENCE 无证据断言 | **违规**：收尾报告与 PLAN 把"9 项定向复现"标为已做/✅，超前于证据（审时点 ctest 未跑） |
| 4 GOAL 逐字 + gate 9 grep | 通过（gate 9 实测 = 0） |
| 5 无 CI 读取痕迹 | 通过（4 处命中全为禁令/声明语境；fetch 字段无 CI 状态） |
| 6 DECISIONS 覆盖偏离 | 通过（D-001~D-005 对应全部偏离；子代理 3→2 的变更记录于 REVIEW_LOG 头注，可接受） |
| 7 规划文件完备性 | 通过（6/7，PR_BODY.md 合法缺失——tripwire 路径无 PR；文件全部 untracked，依赖首次 commit） |
| 8 .gitignore 白名单时点 | 合规（commit 数 = 0，未到时点；且白名单已按三行模式就位并验证 exit 1） |

**主代理处置（已执行）**：
- 发现 3（P1，断言超前于证据）→ **fixed**：EVIDENCE.md 收尾报告第 3 条与 PLAN.md 第 1 条改为状态如实表述，定向复现节声明"构建与 ctest 完成前为空，完成后回填，首次 commit 在回填之后"。整改在审查返回后立即落盘。
- 边缘观察（createdAt/author 字段超出 Phase 0 白名单字面）→ 记录：字段非 CI/队列状态，不构成违规，维持 D-002 的披露。
- runbook `check-ignore -v` 文本不精确（否定模式打印 + exit 0 属新版 git 行为）→ 已在 EVIDENCE 以 plain/-q 口径双验证并注释。

## 主代理对审查发现的处置

各审查的处置写在各自小节内（审查 #1 / #3 见上，审查 #4 见下）；无遗留 open 项。

## 审查 #4 · 台账重写后的断言核对（阶段二；2026-12-27；第 3 只只读子代理）

**对象**：#2883 合入后重写的台账 `docs/development/master-residuals.md`、`REPRO_LOGS.md`、DECISIONS D-006～D-009、BASELINE「B. 重基线」、EVIDENCE「阶段二命令流水」。
**总裁决：需先修正——3 个 P1、4 个 P2；事实骨架（A 红 B 绿、#2882 的 4 处增量及其余项无改动、状态词表、ADR 0213 撞号、改动范围仅 `.gitignore` + markdown）经逐项只读复核与仓库实况相符。** 审查员逐个打开了台账列出的全部"文件:行"指针，复核了总表数字与摘录、#2882 的真实 diff（52 文件 / 74,558 B）、以及 241 / 172 / 3 / 1934 等全部数字。

| 发现 | 级别 | 处置 |
| --- | --- | --- |
| F1 "死 shim 块 115 行"数字错误（#2882 对该文件净删 126 行；块 `:375-493` 为 119 行） | P1 | **fixed**：台账、BASELINE B、PR_BODY 改为"净删 126 行（块 119 行 + 块前注释）" |
| F2 读法注称行号"均指 B 时点工作树"，但各"现象（A）"节的行号出自 A 时点输出（如 Slice D `:1085` 在当前树为 `:1079`） | P1 | **fixed**：读法注拆成"行号口径"两条，明示现象节行号的来源 |
| F3 "内存 ≈19%"归给采样日志，而采样器内存列为空 | P1 | **fixed**：EVIDENCE #22 与资源纪律、REPRO_LOGS B 节头改为如实表述（两次抽测 23% / 19%；采样脚本未持续记录内存及其原因） |
| F4 `origin/pr-2882` 为本地临时 ref，已被 `--prune` 剪除，文档中的命令不可复现 | P2 | **fixed**：BASELINE B 与 EVIDENCE #16 注明复现方式（head `d66d3f01f3`） |
| F5 `REPRO_LOGS.md` 尚未跟踪 | P2 | **fixed**：进入阶段二提交（提交前核对文件清单） |
| F6 总表 R1b/R1c "红 ×3"易误读为 3 个失败用例 | P2 | **fixed**：改为"红（1 例，3 处 offender / 3 个 embedder）" |
| F7 "224 步"是采样值（ninja 计数在 213–240 间浮动） | P3 | **fixed**：删去步数，说明浮动 |
| F8 runbook 第 3 步写成"阶段二追加提交"已完成，而提交尚未发生 | P2 | **fixed**：改为"阶段二的文档重写即本行所在的提交" |
| F9 R1a"属清理性债务"未标注为判断 | P3 | **fixed**：加"本 track 的判断" |
| F10 R5 处置范围 `:4668-4725` 上界越入下一用例 | P3 | **fixed**：改为 `:4668-4723` |
| F11 D-009 的"AG5-1 用例 0.32 s"无持久化出处 | P3 | **fixed**：删去 |
| F12 EVIDENCE #25 的 1932 无持久化出处 | P3 | **fixed**：注明为阶段一本机 `ctest -N` 计数 |
| F13 R4 的过滤式 A/B 字面不同 | P3 | **fixed**：BASELINE 重验表注明两式匹配同一例 |
| F14 "A 时点 2026-12-26"与实际执行时刻（12-27 凌晨）不符 | P3 | **fixed**：台账读法注与 PR_BODY 改为"2026-12-27 凌晨实测，取自 12-26 的 master" |

**处置后复核**：三个 P1 由主代理逐条用只读命令独立证实后再改（`git diff --numstat origin/master...d66d3f01f3 -- src/cli/outputs_crypto_commands.cpp` → `0 126`；`grep -n` 核对 B 树行号；`cat /tmp/goal02/rss2.log` 确认内存列为空）。

## 附：主代理自查记录（阶段一，A 时点；审查前）

1. **D-005 §3 严重度下调**：读 master 版 `tests/test_wms_provider_ocr_p1_2781.cpp:66-94` 后确认——测试断言 `error().summary().contains("tile matrices")`；master 代码下游已存在 "declares no tile matrices" typed 拒绝，#2882（删整段前置块）与 #2883（保留块、删置空行）**都**汇入该 typed 拒绝。两 PR 的冲突是代码形状（重复守卫的去留），不是语义对立；R8 风险级从"语义互斥"降为"同义重构冲突"。
2. **R6 双实现对账**：读 master 版 `tests/test_experiment_benchmark_r4.cpp:222-313`（coverage record 用例）——#2883（truth-only 窄轴）与 #2882（宽轴 + truthLabelSet 前置捕获）对 matched=1 / unknown_predicted=1 / unmatched_truth=4 / accuracy=0.5 / namedSkips 分割不变量**均满足**；分歧仅在矩阵轴是否含幻觉类列（#2882 留空列）。裁决建议（BASELINE 移交清单）：取 #2883 窄轴（与 D-010、#2865 倾向一致，表面更诚实）。
3. **R4 自检**：`test_r31_t01_model_identity.cpp:162` 确认 modelA URL 带 `user:secret@`；`:190` 手拼身份无 `|u:<hash>` 段；`http_provider.cpp:407-426` 契约注释与实现吻合——失配点实锤。
4. **R3 自检**：`qgsblockingnetworkrequest.cpp:241-300` 主线程 QWaitCondition 路径实锤；#2846（b3d04a206e）`git show --stat` 只触 `network_probe.cpp`——TRIAGE 错归因确认。
