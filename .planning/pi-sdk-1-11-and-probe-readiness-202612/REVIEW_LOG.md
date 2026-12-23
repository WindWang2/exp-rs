# REVIEW_LOG — pi-sdk-1-11-and-probe-readiness-202612

三份独立只读审查（Phase 6）结果登记。P0/P1 = 0；P2/P3 fixed 或 justified（见发现台账）。

## 审查 #1 — Phase 0 基线审计（子代理，read-only）

状态：completed（2026-12-24）。独立核对了 `.ps1` 缺陷定位（BASELINE §5）、版本钉值盘点（BASELINE §4）、03 track 范围外记录（BASELINE §5 引用）、#2847 现状（BASELINE §6）。发现：03 track EVIDENCE 的 O1 行号锚点 `:288` 在当前 worktree 漂移为 `:298`（已按实测修正，OUT_OF_SCOPE O3）。无 P0/P1 发现。

## 审查 #2 — 对抗审查（子代理，read-only；供应链闭合/握手绕过/生命周期/探针空过/聚合上限/脱敏）

状态：completed（2026-12-24）。结论：六面均无 P0。供应链三方钉值一致（lock/manifest/BASELINE 逐值核对 + 25/25 打包测试复跑 + 补丁 before/after 哈希本机重算）；握手无旧版本/任意版本接受路径；#2847 取消链路实测核为 fail-closed（abort 的 OperationCanceledError 被 client 抑制、cancel 后零追加零信号、m_active 单次门闩防重）且三用例都能抓住对应回归；探针 (a)-(d) 空过路径未发现、(e) `-SelfTest` 在 pwsh ≥7.4 上逐句追踪可 exit 0；脱敏全扫 0 凭据值/endpoint/模型文本。

发现（P2 ×2、P3 ×11）与处置：见发现台账 #2-1 至 #2-13。

## 审查 #3 — Standards/Spec 审查（子代理，read-only；AGENTS 四准则/验收矩阵逐行/Completion gate 逐条）

状态：completed（2026-12-24）。结论：无 P0/P1；P3 ×6。四准则总体符合（D5/D11/D12/D15/D16/D17/D18/D20 备选显式；超范围 9 文件全部有 D1/D18/runbook 义务记录且逐文件 diff 核对）；矩阵 11 行中 10 行结论与证据级别如实（"回归"行标签问题见 #3-1）；gate 1-11 逐条核验 10 PASS + 1 PARTIAL（gate 10 的"三份已写入"前提由本登记补齐）。

发现（P3 ×6）：见发现台账 #3-1 至 #3-6。

## 发现台账

| # | 级别 | 状态 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| #1-1 | P3 | noted | 03 track EVIDENCE O1 锚点 `:288` 实测 `:298`（行号漂移） | BASELINE §5 按实测记录；OUT_OF_SCOPE O3 |
| #2-1 | P2 | justified | `model-runtime-lifecycle.test.mjs` 未接入 `.github/workflows/pi-runtime.yml:88` 的 node --test 列表（同 env 的 7 个兄弟测试在列） | **justified**：GOAL No CI 硬规则禁改 `.github/**`（runbook/PR_BODY 均声明）。PR_BODY 顶部列 follow-up：合并后由维护者把该文件加入该列表 |
| #2-2 | P2 | **fixed** | `.ps1` 隔离测量 fail-open：where 输出空/不可识别时 `path_isolated=true` 无证据；`ExitCode` 记录未断言 | `:315-323` 新增两道闸：`ExitCode -ne 0` throw + 输出须含 `INFO: Could not find` 或命中行，否则 throw；SelfTest 与静态断言同步加该不变量；重验 4/4 ctest + 静态自测 exit 0 |
| #2-3 | P3 | **fixed** | lock `source.archive_sha256` 无消费者，漂移不被校验 | `test_pi_runtime_packaging.py` 新增钉值断言（informational → 静态锁定）；25/25 复跑 |
| #2-4 | P3 | justified | `PiRecipe.cmake` 静态 CONFIGURE_DEPENDS 表与 `recipe_files()` 动态集合双维护（当前一致） | **justified**：两处职责不同（configure 依赖 vs prepare 校验），一致性由 #2-3 式钉值测试 + 本审查背书；不加耦合代码 |
| #2-5 | P3 | noted | `pi/package.json` 桥接 dev workspace 钉 1.10.0（R42-C 冻结 e2e，有意） | OUT_OF_SCOPE O1 已记录 |
| #2-6 | P3 | noted | lifecycle fixture 依赖 1.11.0 内部 reporting 形态（漂移变红，fail-closed） | 记录：升级 1.12 时优先重审 `refreshStopsAfterDispose` / post-dispose `getProviderAuthStatus` |
| #2-7 | P3 | **fixed** | exceed 队列闭包读 `m_responseError` 而非副本（同窗口 deadline 先到时归因漂移） | `exceedResponseLimit()` 改为按值捕获 failure；limits 3/3 复跑 |
| #2-8 | P3 | **fixed** | `-SelfTest` 先于 pwsh 版本检查（PS 5.1 下 StrictMode 报错无提示） | 版本检查（exit 3 + 提示）移至 SelfTest 之前 |
| #2-9 | P3 | noted | result_ui 硬编码 partial → 全绿恒 exit 2（`.sh` 同，schema 锁定一致；有意诚实降级）；delivery 失败且图不全时分类 exit 1 而非 2 | 记录：消费者把 exit 2 视为"完整报告的部分通过"；PR_BODY 证据节注明 |
| #2-10 | P3 | noted | `.ps1` 无 `.sh` 的 PNG 合成行遮蔽步骤 | EVIDENCE 脱敏节已豁免（合成标签；`git ls-files build-logs/` = 0） |
| #2-11 | P3 | noted | `.sh` 不设 `SICNU_TEST_REQUIRE_PI` | D17 已记录（写范围字面限制；staged-Pi 检查 + 四图清单兜底） |
| #2-12 | P3 | noted | schema 测试字段提取首/末匹配不对称（ps1 build 步两处定义可能比错对象） | 当前两处字段集一致；记录为既有测试形态，不改 |
| #2-13 | P3 | noted | 上限语义边界：预算/deadline 是"每模型请求"而非"每 run"（run 总量 16×16MiB；工具等待无 wall-clock 上限，既有行为） | native_conversation_runtime.h 注释 + 台账已写明"每模型请求" |
| #3-1 | P3 | **fixed** | 验收矩阵"回归"行标 passed 但 bridge 子项未执行（与其它行词汇不一致） | 改标 **partial（本 track 车道级）**：bridge 子项 not-executed 如实并入结论 |
| #3-2 | P3 | **fixed** | limits ctest 3/3 无落盘日志 | 补跑并落盘 `build-logs/ctest-native-limits.log`（4/4 含 schema） |
| #3-3 | P3 | **fixed** | 两台账文档写 68/68（终版实为 69/69） | implementation-ledger/model-validation 改为 69/69（lifecycle 测试计入） |
| #3-4 | P3 | **fixed** | env 覆盖设计决定未进 DECISIONS；PLAN 的 "不新增 env/QElapsedTimer" 与实现偏差未对照 | D21 补条（备选=无覆盖慢测/默认预算；理由=gate 6 回归可行性 + 沿用 SICNU_LLM_TRANSFER_TIMEOUT_MS idiom） |
| #3-5 | P3 | **fixed** | PR_BODY 三节占位符 | Phase 7 按最终事实回填 |
| #3-6 | P3 | **fixed** | EVIDENCE gate 4 行缺 `QT_QPA_PLATFORM=offscreen` 前缀记录 | 补记于 gate 4 行（D20 同行注明正则适配） |

合计：未关闭 P0 = 0、P1 = 0、P2 = 0（1 fixed + 1 justified）、P3 = 0 未处理（8 fixed / 5 noted-justified / 2 justified）。
