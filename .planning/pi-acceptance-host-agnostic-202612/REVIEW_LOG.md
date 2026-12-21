# REVIEW_LOG — pi-acceptance-host-agnostic-202612

三份独立只读审查；子代理不得写文件、不得派生下级代理。P0/P1 未关闭数必须为 0，P2/P3 必须 fixed 或 justified。

## #1 基线审计复核

审查范围：当前工作树、`origin/master..HEAD`、GOAL/BASELINE/DECISIONS/EVIDENCE/PLAN/PR_BODY、脚本/测试/工作流与本地 build-logs。结论：无 P0。

| ID | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| B-1 | P1 | 验收矩阵把部分覆盖写成 passed/prior-stage covered，缺本地命令/退出码 | **fixed**：宿主权威/审批/结果界面/双语/离线搬迁/回归降为 `partial`；默认行为/取消故障/依赖许可记 `not-executed（本 track）` |
| B-2 | P1 | run5 重新生成 staging 树，gate 6 glob 扫描失败 | **fixed**：探针默认 staging 改到 `.build/`；旧 staging 树移出证据 glob；终态重跑 gate |
| B-3 | P2 | 证据引用 stale（local-service-2/run4/schema-3） | **fixed**：最终引用 local-service-5/run11/schema-13，并保留历史轮次 |
| B-4 | P2 | Phase 提交粒度不符合逐 Phase 一 commit | **justified (D22)**：Phase 1–4 共享构建链合并提交；Phase 3–5/审查修复单独提交；状态与证据分节保留 |
| B-5 | P2 | schema 仅对齐成功 step，失败 `steps.error` 不对称 | **fixed**：两种形态预填 `error`，失败负载 `message/exit_code` 对齐；schema 测试逐 step 精确比较 |
| B-6 | P2 | Windows 作业可 dispatch 但 O1/O2 保证失败 | **fixed（文档）**：明确标为 `dispatchable / not pass-ready`，Windows 行保持 not-executed |
| B-7 | P3 | D16 轮次笔误；attempt1 占位字段可能误读 | **fixed**：改为第二轮；EVIDENCE 注明 null/true 为执行前占位 |
| B-8 | P3 | BASELINE grep 表述过宽；npm latest 缺本地证据 | **fixed**：改为“除同名测试编译宏外无 CMake 消费方”；补 `npm view ... dist-tags.latest` exit 0 / 1.10.0 |
| B-9 | P1 | 截图遮蔽漏掉 Native 底部回答行 | **fixed**：按 Native/Pi 布局分别遮蔽模型标签与回答行；run11/final7 四图 OCR/视觉复核 0 命中 |
| B-10 | P1 | run9 harness 失败被误分类为 screenshot inventory infrastructure error | **fixed**：先记录 `steps.delivery.exit_code` 与固定摘要；harness 非零 → 验收 exit 2，零退出坏清单 → 基础设施 exit 1；run11 exit 2（result_ui partial，报告完整） |
| B-11 | P2 | 最终 combined regression / review log 未覆盖最终轮 | **fixed**：`ctest-final-targeted-2.log` 4/4 + `ctest-schema-13.log` 1/1（partial→exit 2）；本 REVIEW_LOG 补齐最终轮 |
| B-12 | P3 | D21 行数、Phase 2 轮数、run9 诊断日志路径不准确 | **fixed**：7 行、多轮、`.build/run9-harness-diagnosis.log` |

复核确认：origin/master SHA、#2582、Pi 1.10.0 钉值、#730 opt-in、Python provenance、P4 install_verified、P5 报告字段/ZIP 哈希、Windows/真实云端/默认翻转的 not-executed 声明均与当前证据一致。

## #2 对抗审查

结论：P0 = 0，P1 = 0（最终轮）；P2/P3 均有明确处置。

| ID | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| A-1 | P1 | Linux 隔离探针空输出可假过 | **fixed**：要求 exit 0 + 恰好四个 MISSING |
| A-2 | P1 | ZIP 解归档未校验 symlink target | **fixed**：拒绝绝对/越界 symlink；最终 ZIP 1052 个内部 symlink 全部非悬空 |
| A-3 | P1 | 截图含合成模型标签/回答文本 | **fixed**：布局感知遮蔽 + 精确四图清单；run11/final7 四图 OCR/视觉 0 命中 |
| A-4 | P1 | 本地服务启动/构造/协议异常可能遗留子进程或旧 passed 报告 | **fixed**：统一 try/finally、删除旧报告、Node 可执行位检查、强制 kill/wait；p4-local-service-5 exit 0 |
| A-5 | P1 | Windows 原始日志/未遮蔽截图可能被上传，redaction 失败仍可 passed summary | **fixed**：只上传 sanitized temp tree；upload/summary 均以 redaction success 为门；日志不上传 |
| A-6 | P2 | 独立 `.ps1` 未准备 managed env、Catch2 filter 含逗号、跳过 Pi 可空过 | **justified/out-of-scope (O1/O2/O4)**：写范围仅允许 schema 对齐；Windows 标 dispatchable/not pass-ready，workflow 后处理强制四图 |
| A-7 | P2 | run9 harness 失败被误分类为 inventory infrastructure error | **fixed (D24)**：记录 delivery exit code/摘要，非零 harness → exit 2；run11 exit 2（result_ui partial，报告完整） |
| A-8 | P3 | `.ps1` 非 Windows guard 仍写 platform=windows | **justified/out-of-scope (O3)**：pre-existing，本 track 不产生该证据 |
| A-9 | P3 | exit 2 文档未包含 partial 语义 | **fixed**：脚本头、schema 测试注释、windows-packaging 与 queue-governance 统一为 failed or partial |

复核确认：最终文本证据无凭据/实际变量名/端点/prompt/模型回答；final7 PNG 视觉与 OCR 干净；ZIP SHA-256 匹配，8026 entries、1052 symlinks、67 executable 均正确；本地服务与真实云端/Windows/default-flip 的边界诚实；无残留子进程/临时 workspace。

## #3 Standards / Spec 审查

结论：P0 = 0，P1 = 0，P2 = 0（最终轮）；P3 均 fixed 或 justified。

| ID | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| S-1 | P2 | 未执行全量 preset build/ctest，AGENTS.md 一般性要求与 GOAL targeted 车道冲突 | **justified (D25)**：GOAL Tests/Completion gate 明确 targeted；全量套件记 not-executed，不声明全量通过 |
| S-2 | P2 | result_ui 把结果卡/资产写成上图 click，超出四组合 harness 覆盖 | **fixed**：两种探针改 `result_ui=partial`，partial→exit 2；run11/final7 报告完整，PR/台账同步 |
| S-3 | P3 | gate 1 使用适配 selector 而非 GOAL 字面命令 | **justified**：`python_gui::Approved...` 覆盖 en/zh × Native/Pi 四组合，日志 100% passed |
| S-4 | P3 | gate 3 最终使用 `--skip-build`，此前构建超 90 min | **justified**：同一 Release 构建只执行一次，超时失败独立归档；后续复用不重复发布构建 |
| S-5 | P3 | tests/CMakeLists 注册与 Phase 提交粒度偏离字面 runbook | **justified (D21/D22)**：新测试最小构建接线；共享构建链合并提交，证据分节保留 |
| S-6 | P3 | Windows O1/O2/O3/O4 仍存在 | **justified/out-of-scope**：写范围仅允许 `.ps1` schema 对齐；作业标 dispatchable/not pass-ready，Windows 行 not-executed |

复核确认：schema/exit parity（含 partial→exit 2）通过；矩阵逐行状态与证据一致；run11/final7 exit 2、executed/path-isolated 字段与四图清单符合 gate 3；D21/D22/D24/D25 与 Windows 边界均已记录。

## 汇总

- 三份独立只读审查均完成；子代理未写文件、未派生下级代理。
- 最终未关闭 P0 = 0、P1 = 0、P2 = 0；P2 全部 fixed 或 justified，P3 全部 fixed 或 justified。
- 最终验收锚点：P4 local-service `p4-local-service-5.log` exit 0；P5 Linux `p5-probe-run-11.log` exit 2（result_ui partial，报告完整）；schema `ctest-schema-13.log` 1/1；targeted `ctest-final-targeted-2.log` 4/4。
- Windows 实际运行、真实云端 P4、默认翻转均保持 not-executed；默认 Native 不变。
