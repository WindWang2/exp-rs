# fix(build): #3050 / #3051 未经编译合入的落地验证与修复 · 门禁受影响目标自举 · 翻译门禁收口

**未使用 CI，验收全部来自本地命令**（每条声明 ↔ 本地命令 + 退出码，见 `.planning/landing-verify-uncompiled-merges-202701/EVIDENCE.md`；全程未读取任何远端运行结果或 PR 检查状态）。PR 只创建、不合并——最终裁决权在维护者。

**blocked-by-redesign：无。**
**P0 (out of scope)：无。**

## 背景

2027-01-01 20:46 / 21:06，#3050 与 #3051 在未经编译、未运行测试的状态下合入主干：

> #3050 Verification："The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR."
> #3051 Verification："No local build tree was available, so this was not compiled and the new test was not run."

本 track 从空构建树实测：**合并前主干是绿的**（基点 `96a3e27ff^1` = `bf9990b1`，configure exit 0、133 目标闭包构建 exit 0）；合入后即红的项逐条修复如下。上一个同类事故（#3020 → 主干红约十小时 → 热修 #3025）暴露的门禁洞——快速模式只构建写死的 12 目标清单——一并封堵（L3）。

**集合 S 勘误（重要）**：`gh pr view --json files` 对 >100 文件的 PR 截断。#3050 的真实 diff 是 **153 文件**（非 API 返回的 100），且含 **12 个测试源文件（+255 行）**——与正文"没有新增或修改任何测试"矛盾；API 清单漏掉的 `src/processing` 等文件恰恰藏着力最早的编译错误。权威集合 S = 本地合并 diff `git diff --name-only 96a3e27ff^1 6d6d8ddb9`（157 文件 → 133 个受影响构建目标）。

## 编译修复表（文件 / 编译错误首条原文 / 修复 / #3050 或 #3051 正文中的一句依据）

| 文件 | 编译错误（首条原文） | 修复 | 正文依据 |
| --- | --- | --- | --- |
| src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:162 | `error: 没有声明任何东西 [-fpermissive]`（`std::vector<BandSlot> slots;` —— `slots` 被 Qt `slots` 宏擦除，级联 :172/:190） | 变量重命名 `slots` → `bandSlots`（3 处，行为零变化） | "Import preflight recognizes additional published satellite packages …"（该 TU 是包识别管线的分块读取核心） |
| src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp:148 | 同上同型（3 处级联） | 同上 | "Labs 9 (SAR) and 10 (hyperspectral) feed the grading pipeline"（band-math 是 grading 管线的核心） |

除上述两 TU 外，**133 目标闭包在修复后一次通过**（`cmake --build --preset linux-dev --target <133> -- -j2 -k 0` → exit 0；两个失败 TU 的下游链接随后亦全绿）。

## 运行期修复（#3050/#3051 引入的测试失败 → L2 裁决）

49 个受影响测试目标全部运行并裁决（36 个 133-闭包内 + 13 个 pin-impact 契约目标；每目标的 `ctest -N` 匹配数 + 定向运行结果见 EVIDENCE「R3 终表」与「R3 补充」）：**45 pass · 2 fixed · 2 assertion-updated · 0 baseline-red · 0 timeout**。

| # | 目标/用例 | 处置 | 旧 → 新 → 正文依据 |
| --- | --- | --- | --- |
| 1 | `test_io_product_registry::Sentinel-3 SAFE, DIMAP and VIIRS register as their own families`（#3050 新增用例，并入即红） | **fixed（产品侧）** | `Sentinel3Adapter::enumerate` 向 readSentinel3 传 manifest 文件路径 → 包根：元数据（SENTINEL-3A/OLCI/L1）从包名派生，manifest 文件名不含这些字段。正文依据："Import preflight recognizes additional published satellite packages (Sentinel-3, DIMAP, VIIRS …)"——用例即该意图的编码。修复后 11/11 |
| 2 | `test_mcp_http_network_posture::per-origin connection slots …`（3/3 确定性红；bf9990b1 3/3 绿；半分钉到 #3050） | **fixed（测试还原）** | #3050 把 overflowProbe 从内核级 POSIX socket 改写为 QTcpSocket（"so the same bytes are sent on MSVC"），重新引入测试注释明示规避的事件序竞态（"a QTcpSocket's own connect-completion transition … drops the buffered reply"）。该改动不在 #3050 正文四条意图的任何一条内 → 文件还原至 `96a3e27ff^1` 逐字版本。修复后 11/11 |
| 3 | `test_processing_swarm_w4_47::… band math fail before silent corruption`（needle `loadedBands` 在 HEAD 0 命中——#3050 换掉计数器未更新 #3023 的源码钉） | **assertion-updated** | 旧 needle `loadedBands` / omit `(void)loadedBands` → 新 needle `loaded.insert( bandIndex )` + `allReferencedPresent` / omit `(void)allReferencedPresent`——同一"先失败不静默"契约的新位置。正文依据："Labs 9 (SAR) and 10 (hyperspectral) feed the grading pipeline"（band-math 是其核心）。修复后 16/16 |
| 4 | `test_i18n::zh_CN translation file is complete`（L2 实测否决了我方初版决策 D-7） | **fixed（流程回归 canonical）** | 初版为保 .ts diff 纯新增而保留 3 条 `type="vanished"` 死源条目；该 oracle `CHECK(unfinished == 0)` 计任何 `type=` 属性 → 必红。回到仓库 canonical `sicnu_i18n_update` 流程（`-no-obsolete`），3 条死源条目随流程清除（其源字符串已不在代码中——"不改动既有译文"指存活字符串的译文）。checker exit 0；test_i18n 3/3 |
| 5 | `test_buildci_swarm_w6b_55::project lifecycle stress registration is serial and bounded`（pin 契约目标；needle 钉整行原文） | **assertion-updated** | 184 标签纠偏按其自家 w6b_55 规则给该行追加 `LABELS SLOW`：旧 needle `sicnu_discover_tests(test_project_lifecycle_stress RUN_SERIAL TRUE TIMEOUT 600)` → 新 needle 同串 + ` LABELS SLOW`；serial+bounded 契约不变。10/10 |

gate-4 偏差声明：`ctest -N -R 'test_workspace_services::'` 字面匹配 0——该既有家族注册无 TEST_PREFIX（`::` 约定仅约束新增登记）。等价证据：`ctest -N -R "failed document restore keeps the previous governed rows"` 匹配 1；`test_workspace_services` 28/28 全绿且含 `keep-me` 用例（`a failed document restore keeps the previous governed rows` Passed）——**#3051 的新用例成立**。

## 门禁受影响目标自举（L3）

`scripts/local-gate.sh` 构建步的目标来源从写死的 12 目标清单改为：

```
DEFAULT_CONSUMERS（原 12 目标常量逐字保留） ∪ scripts/dev/affected_targets.py 的派生目标
```

派生来源（全部为构建树/仓库自身记录，无新增第三方依赖）：改动文件视图同 `check_source_pin_impact.py`（status ∪ diff-vs-merge-base，rename 取目标侧，另展开 porcelain 折叠的 untracked 目录）；源文件经 `compile_commands.json` 的 `file→output→CMakeFiles/<t>.dir/`；头文件经 `ninja -t deps` 反查（deps 查不到 → 同名 .cpp 兜底**并在 stderr 列名**）；比上次 configure 新的测试目标经 `tests/**/CMakeLists.txt` 注册文本兜底（#3025/#3050 事故形态）；`tests/` 内无目标编译的改动源 → 派生失败。**派生失败 → 构建步 FAIL 并逐字透传原因，绝不静默回退默认清单**（`--targets` 显式覆盖优先；`--full` 语义不变）。

实验证据（两份摘要均存 EVIDENCE）：

1. **拦截实验**：临时工作树加入编不过的 `test_gate_probe_broken` 并注册，**不加参数** `bash scripts/local-gate.sh --fast` → 派生行含该目标 → `build FAIL` → **exit=1**；移除后同一命令 → build PASS。
2. **compile_commands 不可读**：改名后同命令 → `build FAIL`（exit 1）+ 原因逐字（"compile_commands.json not found at … (build tree configured?)"）；还原后派生 exit 0。
3. **端到端演示**：本 track 自己的 slots 修复被派生为 `rs_processing_providers_qgis`（12 消费者 + 1 派生）——旧门禁下该 TU 根本不会被构建。

自测：`tests/test_local_gate_semantics.sh` 新增 6a/6b/6c（fail-closed / 接线 / 原因透传）→ **29 passed, 0 failed**；`tests/test_affected_targets.py`（hermetic：临时 git 仓 + 假 ninja）**14 tests OK**，并注册为 ctest `test_affected_targets`（LABELS SLOW）。

## 翻译门禁收口与分层标签（L4）

- `resources/translations/sicnu_zh_CN.ts`：lupdate 再生成（canonical `sicnu_i18n_update` 同款 flags，含 `-no-obsolete`）+ **37 条**新 tr() 串的 zh_CN 填译（#3036/#3043 起累积；术语沿用既有目录：实训/治理存储/卷帘/安全模式/sidecar）。`check_translation_freshness.py` → **exit 0**（unfinished=0, new=0）。`git diff origin/master -- …ts` = 37 组新增 + **3 处死源条目删除**（canonical `-no-obsolete` 流程按设计清除——其源字符串已不在代码中；checker 对 stale 仅 WARN；该流程差异在 EVIDENCE D-7 有完整的否决记录：保留 vanished 会被 `test_i18n` 的 `unfinished == 0` oracle 否决）。既有译文零改动。
- `tests/CMakeLists.txt`：**184 条**显式 `TIMEOUT ≥ 300` 却落默认 FAST 的登记补 `LABELS SLOW`（TIMEOUT 数值不动；64→248 SLOW 出现次数证明纯插入；幂等复跑 0）。复查普查（token 解析器，1283 命名登记）：**违规 0**。口径与 1176 的"生效值普查"差异见 DECISIONS D-2（默认注入的 300 秒挂起止损不属"登记"）。

## 本地验证（无 CI）

- 空构建树 configure → exit 0；133 受影响目标构建 → exit 0；49 受影响测试目标逐个 `ctest -N` + 定向运行（offscreen / -j1 / 单二进制 900 s 超时上限）→ R3 终表 + R3 补充。
- 最终 rebase 后（origin/master 未再前进，当前 HEAD 即最终态）：全部修复所涉目标重建重跑 + `bash scripts/local-gate.sh --fast` → **exit 0**（七步：configure/build/ctest(295 matched)/node/translations/words/github 全 PASS；派生行 = 12 消费者 ∪ 5 派生目标；摘要见 EVIDENCE「Phase 5」）。
- 资源约束：`-j2`（RSS/load 触发器可测，全程未触发降级）、ctest `-j1`、60 s 资源日志（/tmp/reslog-r1.txt 摘录进 EVIDENCE）。
- 环境事实（如实记录）：本 host ccache `base_dir` 为空 → 跨 worktree 缓存不共享（AGENTS.md 预期与实测相反），空树构建为全 miss 长跑；EVIDENCE 有 hits-delta=0 实测。

## 与同批 track 的重叠

- `tests/test_mcp_http_network_posture.cpp` 还原涉及同批 GOAL 04 的主题邻域（`src/agent/mcp_http_*` 产品代码**零触碰**——只还原测试文件自身到 #3050 之前的版本）。若 GOAL 04 的 track 后到并 rebase 到本 PR 之上，此处以先合入者为准。
- `tests/CMakeLists.txt`：#3050 曾加 Qt6::Concurrent 链接修复；本 track 在同文件新增 test_affected_targets 注册与 184 条标签纠偏——rebase 冲突面，解法见 `resolving-merge-conflicts` 技能记录。

## 台账

- 处置与认证记录：`docs/development/master-residuals.md` wave 4（6 行）。
- 规划文件族：`.planning/landing-verify-uncompiled-merges-202701/`（GOAL 逐字存档 / BASELINE 含集合 S 三次勘误与逐文件目标映射 / PLAN / DECISIONS D-1–D-10 / EVIDENCE 含全部命令与退出码 / REVIEW_LOG）。
- worktree 清理：`../exp-rs-landing-base-96a3e27ff` 与 `../exp-rs-gate-probe-572f5a5` 在 PR 合并后以 `git worktree remove`（不带 --force）清除。
