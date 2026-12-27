# PR_BODY — master-residual-deep-water-202612

**未使用 CI，验收全部来自本地命令。** 每条断言都对应本地命令与退出码：命令流水在同目录 `EVIDENCE.md`，CTest / Catch2 输出摘录在 `REPRO_LOGS.md`。全程未执行 `gh run` / `gh pr checks`，未读取任何 PR 检查状态；未运行全量快速套件（`scripts/dev/run_fast_suite.py`）。

## 摘要

master 测试烧平（作战图基线 94 条失败）最后归并出的 8 项"残余深水"，此前只散落在线索和两个 PR 的自述里，仓库中没有一份能核对"现在到底还剩什么"的台账。本 PR 补上这份台账和它的证据。

- **不含任何源码、测试或数据改动**：`git diff --name-only origin/master..HEAD` = `.gitignore`（本 track 的 4 行白名单）+ 8 个 markdown 文件。
- **台账** `docs/development/master-residuals.md`：8 项 × {现象、根因、已合入的处置（文件:行）、两个时点的实测、仍开放的 #2882 合入后会再改什么、剩余缺口}。
- **证据** `REPRO_LOGS.md`：两个时点的原始输出摘录——A = `8e5b6a3688`（2026-12-27 凌晨实测，取自 12-26 的 master；#2883 合入前）**8/8 红**；B = `343362fdc4`（合入后）**8/8 绿**；逐家族用例名相同。
- **一处新的判别实验**：#2882 拟把 `kKMeansAttempts` 3→10，其注释按旧 4 点夹具论证，而 master 现役的是 #2883 的 8 点夹具（oracle 按 attempts=3 数值验证）。实测叠加后仍绿（`RS kmeans` ×2、`test_classifier_kmeans` ×4），已还原。

## 8 项处置表（实测于 `343362fdc4`）

| 项 | A `8e5b6a3688` | B `343362fdc4` | 状态 | 由谁合入 | #2882（仍开放）合入后会再改 | 剩余缺口 |
| --- | --- | --- | --- | --- | --- | --- |
| R1a shim / embed-companion | 红 | 绿 | `fixed`；死块清理 `deferred-owned-by-2882` | #2883 | 删源码里的死 shim 块（该文件净删 126 行） | 死块与过时头注释仍在 master |
| R1b test-TU-includes | 红（1 例，3 处 offender） | 绿 | `fixed` | #2883 | — | — |
| R1c Q_OBJECT-moc | 红（1 例，3 个 embedder） | 绿 | `fixed` | #2883 | — | — |
| R2 debugger Slice C/D | 红 ×2 | 绿 | `fixed` | #2883 | 仅注释 | — |
| R3 remote_probe case2 | 红 | 绿 | `fixed` | #2883 | — | 实况 fetch 仅集成测试覆盖 |
| R4 r31_t01 身份 | 红 | 绿 | `fixed`（测试侧） | #2883 | — | — |
| R5 kmeans scale | 红 | 绿 | `fixed`（夹具 + oracle） | #2883 | 生产侧 `attempts` 3→10（实测兼容） | oracle 是数值录制 |
| R6 benchmark 词表 | 红 | 绿 | `adjudicated-and-fixed` | #2883 | — | **ADR 未落** |
| R7 cn_fixtures CBERS | 红 | 绿 | `fixed`（oracle 路线） | #2883 | 夹具编号对齐 B5–B8 | 别名层读法未实现 |
| R8 wms typed refusal | 红 | 绿 | `fixed` | #2883 | — | — |

根因与逐项指针见台账。两处值得单独知道的勘误：**R4 不是注册表回归**（是测试手拼的 load identity 缺了 userinfo 指纹段，契约在 `src/operators/runtime/http_provider.cpp:411`）；**R3 的作战图线索错怪了 `#2846`**（真机制是主线程 blocking fetch 停在 `QWaitCondition`，主线程上的 `QTcpServer` 永不 accept）。

## 验证（本地命令）

| 步 | 命令 | 结果 |
| --- | --- | --- |
| 构建 | `cmake --build --preset linux-dev -j 2 --target <9 个测试目标>` | exit 0（`343362fdc4` + 本分支） |
| 第一遍 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<家族>' -j1` × 9 | 全部 exit 0：12/12、19/19、11/11、2/2、1/1、1/1、8/8、3/3、1/1 |
| 第二遍 | `bash scripts/local-gate.sh --fast --targets '<10 目标>' --tests '<8 项用例正则>'` | 原样：ctest 62/62 PASS；node 与 translations FAIL（master 现状——本分支不改它们的任何输入；#2917 在修），`exit=1`。`--skip node,translations`：其余五步 PASS，`exit=0` |
| R5 实验 | 常量 3 → 10 → 还原，各重建并跑 `RS kmeans` + `KMeans` | 三组均 2/2 + 4/4；还原后 `git status` 无源码改动 |
| 兼容性 | `git merge-tree --write-tree`（对 `origin/master`、对 #2882 head `d66d3f01f3`） | 均 exit 0 |

## 合并说明

- `.gitignore`：白名单块放在文件中部（`lab-spec-data-driven` 条目之后），不与 #2882 的尾部追加冲突。
- 本 PR 没有构建输入变化。
- #2882 合入时，台账总表有三格需要随之改写（R1a、R5、R7）——表中"合入后会再改"一列已写明。

## 遗留（不在本 PR 范围）

1. **R6 的 benchmark 词表 ADR**：裁决（truth 词表为权威）目前只在 `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010 / D-030，`docs/adr/` 无条目。按 AGENTS.md 现行规则下一个号是 0219。
2. **ADR 0213 撞号**：`0213-run-history-record.md` 与 `0213-session-resilience.md` 并存，README 映射未收录；AGENTS.md 仍称"每个编号唯一"。
3. **R7 的别名解析层**（"产品本地编号 → 官方波段"，未知降级 unknown）：需 INPE 官方文档裁定（`needs-domain-ruling`）。
4. **其余引用 kmeans 的 14 个测试二进制**在 `attempts=10` 下未实测——属 #2882 合并前的职责。
5. **R3 的单元级最小复现**（`test_network_probe.cpp` 内"真 fetcher 打 loopback"一例）未写；case2 已通过集成路径转绿，不再阻塞。

## 相对 GOAL 的 Completion gate

| 条 | 结果 |
| --- | --- |
| 1 台账含 8 个小节 | 达成 |
| 2 定向测试全绿；`kmeans scale` 断言非恒真 | 达成，但口径有别：GOAL 的正则按目标名书写，实测在本仓只匹配 2 条（多数目标经 PRE_TEST 发现注册为裸 Catch2 名），字面照跑会漏掉四族；本 PR 按用例名实测全绿。AG5-1 断言 pin 全部共簇关系且 `expectRaw != expectZs` |
| 3 debugger / benchmark 全绿 | 达成（19/19、8/8） |
| 4 `test -s docs/adr/0219-benchmark-label-vocabulary.md` | **未达成**——ADR 未写（遗留 1） |
| 5 `test_network_probe.cpp` 含"真 fetcher 打 loopback"一例 | **未达成**——未写（遗留 5） |
| 6 未跑全量 | 达成 |
| 7 本声明 + `git diff --name-only origin/master -- .github` 无输出 | 达成 |
| 8 独立审查入 `REVIEW_LOG.md`，P0/P1 open = 0 | 达成：3 份只读审查入档（对抗审查、Standards、台账断言核对）；第三份对重写后的台账逐条打开"文件:行"指针核对，提出的 3 个 P1 / 4 个 P2（行数、行号口径、内存归因、临时 ref 等）已全部修正并经主代理独立证实；grep 实测 0 |
| 9 GOAL.md 不可判定词 = 0 | 达成（实测 0） |
