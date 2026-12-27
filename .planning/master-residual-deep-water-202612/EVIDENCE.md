# EVIDENCE — master-residual-deep-water-202612

> 原则：每条能力断言对应本地命令 + 退出码，或显式标 `not-executed`。全程未执行 `gh run` / `gh pr checks` / 未读取 `statusCheckRollup` 或任何 CI 状态；全程未运行 `scripts/dev/run_fast_suite.py`。

## ENV

- Host: Linux 6.18.68-1-cachyos-lts x64, 16 cores, 62.6 GB。shell zsh。git 2.98.0。ccache 已接入（`SICNU_CCACHE_EXECUTABLE=/usr/sbin/ccache`）。
- gh auth：`gh auth status` → Logged in (WindWang2, keyring)。GitHub API 偶发 TLS handshake timeout / unexpected EOF（GOAL 已预告），同一命令重试后成功——重试计数逐条随命令记录。

## 两个时点

| 时点 | `origin/master` | 含 #2883？ | 8 项实测 |
| --- | --- | --- | --- |
| A | `8e5b6a3688` | 否 | 8/8 红 |
| B | `343362fdc4` | 是（`9117f5d06d`） | 8/8 绿 |

## 阶段一命令流水（A 时点；2026-12-26）

| # | 命令 | 结果 |
| --- | --- | --- |
| 1 | `git fetch origin --prune && git rev-parse origin/master` | exit 0；`8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`（与 GOAL 基线一致）；`git log --oneline 8e5b6a3688..origin/master` → 空 |
| 2 | `gh auth status` | exit 0（WindWang2） |
| 3 | `gh pr list --state open --limit 50 --json …` | 首呼失败（`net/http: TLS handshake timeout`），重试 1 次成功；open PRs = 2（#2882 29 文件、#2883 57 文件） |
| 4 | `gh pr view 2882/2883 --json number,title,body,updatedAt,author,headRefOid,createdAt` | 2882：head `ac436ba469`，updated 15:00Z；2883：head `03d14188ea`，updated 14:50Z（2882 元数据首呼 `unexpected EOF`，重试成功） |
| 5 | `gh pr diff 2882`（59,249 B）/ `gh pr diff 2883`（445,293 B） | exit 0；逐文件切片 `/tmp/goal02/d2882/`、`/tmp/goal02/d2883/`；TRIAGE.md 自 2882 diff 提取（184 行） |
| 6 | `gh issue view 2865 --comments` | exit 0；benchmark 词表争议原文已录 BASELINE.md |
| 7 | `git worktree add ../exp-rs-master-residual-deep-water-202612 -b zcode/master-residual-deep-water-202612 origin/master` | exit 0；HEAD = 8e5b6a3688 |
| 8 | `cmake --preset linux-dev`（worktree） | **exit 0** |
| 9 | `cmake --build --preset linux-dev -j 2 --target <9 个测试目标>` | **exit 0**（冷构建 3798 步，23:22→00:18；采样 `/tmp/goal02/rss.log`，峰值 load ≈6/16） |
| 10 | Rule-12 词法移植（与 gate 同语义的 Python 复刻） | 3 offender（`QJsonValue` ×3）——后被 gate 二进制输出逐字证实 |
| 11 | 定向复现 ×8（`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<家族>' -j1`） | R1 12 例 3 红 / R2 19 例 2 红 / R3a 11/11 绿 / R3b 2 例 1 红 / R4 1 红 / R5 1 红 / R6 8 例 1 红 / R7 3 例 1 红 / R8 1 红；**8/8 复现，无核销候选**；摘录 `REPRO_LOGS.md` A 节 |
| 12 | `ctest --preset linux-dev -N` 注册机制勘误 | `sicnu_add_test` 的 `TEST_PREFIX` 为空 → 按目标名过滤 0 匹配，须按裸 Catch2 用例名过滤（GOAL gate 2 的正则口径据此修正） |
| 13 | 本地提交 `5042d0b8e4`（停止路径产物；已被 rebase 改写为 `de4460d3f1`） | 8 文件 722 行 |

## 阶段二命令流水（B 时点；2026-12-27，用户指示 docs-only PR 之后）

| # | 命令 | 结果 |
| --- | --- | --- |
| 14 | `git fetch origin --prune` | exit 0；`origin/master` = `343362fdc4`；`8e5b6a3688..origin/master` 含 `9117f5d06d Merge pull request #2883`，241 文件变更（`src` 172，头文件 3） |
| 15 | `gh pr list --state open --json number,title,headRefName` | exit 0；#2984、#2917、#2882 |
| 16 | `git fetch origin pull/2882/head:refs/remotes/origin/pr-2882` | exit 0；head `d66d3f01f3`；`git merge-base origin/master origin/pr-2882` = `c1025a7d6b`。注：`origin/pr-2882` 是本地临时 ref（非远端分支），其后被其它会话的 `git fetch --prune` 剪除；同一 head 可经 `git fetch origin pull/2882/head` 或本地分支 `zcode/master-test-burndown-202612` 取得 |
| 17 | `git merge-tree --write-tree --name-only origin/master origin/pr-2882` | **exit 0**（#2882 对当前 master 零冲突） |
| 18 | `git diff origin/master...origin/pr-2882` | 74,558 B / 52 文件；与 8 项相关的 5 个文件逐 hunk 读取（`rs_classifier_kmeans.cpp`、`first_divergence.cpp`、`cbers4_mux_inpe.xml`、golden json、`outputs_crypto_commands.{h,cpp}`） |
| 19 | `git show origin/pr-2882:.planning/master-test-burndown-202612/TRIAGE.md` | 235 行；`grep -i kmeans` → 无"合并态下跑过 `test_rs_operators`"的记录 |
| 20 | `git rebase origin/master` | 冲突仅 `.gitignore` 一处；取 master 版本并把本 track 白名单块插入 `lab-spec-data-driven` 条目之后；rebase 完成 → `de4460d3f1`；`git diff --name-only origin/master..HEAD` = 8 个文件（`.gitignore` + 7 个 markdown）；`git check-ignore -q .planning/master-residual-deep-water-202612/GOAL.md` → exit 1 |
| 21 | `git merge-tree --write-tree --name-only origin/master HEAD` 与 `HEAD origin/pr-2882` | 均 exit 0 |
| 22 | `cmake --build --preset linux-dev -j 2 --target <9 个测试目标>` | **exit 0**（增量构建，ccache 命中；ninja 的步数计数因 CMake 再生成在 213–240 间浮动；采样 load 4.5–5.8 / 16；内存另以 `/proc/meminfo` 抽测一次 ≈19%） |
| 23 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -N` | exit 0；1934 条（刷新 PRE_TEST 发现） |
| 24 | 重验第一遍：9 次 `ctest --preset linux-dev -R '<家族>' -j1` | **全部 exit 0**：R1 12/12（613.6 s）、R2 19/19、R3a 11/11、R3b 2/2、R4 1/1、R5 1/1、R6 8/8、R7 3/3、R8 1/1；摘录 `REPRO_LOGS.md` B.1 |
| 25 | A / B 用例名对账（Python 解析两阶段日志） | 9 个家族 `same_names=True`（R1、R4 的 CTest 数字编号因注册总数 1932→1934 平移；1932 为阶段一本机 `ctest -N` 计数，1934 见 #23） |
| 26 | R5 判别实验：`cmake --build … --target test_classifier_kmeans` → exit 0；`ctest -R 'RS kmeans'` / `-R 'KMeans'` | attempts=3：2/2 + 4/4 绿；改常量为 10 后重建（exit 0）：**2/2 + 4/4 绿**；`git checkout -- <file>` 还原并重建（exit 0）：2/2 + 4/4 绿；`git status --porcelain` 无源码改动；摘录 `REPRO_LOGS.md` B.2 |
| 27 | `bash scripts/local-gate.sh --fast --targets '<10 目标>' --tests '<8 项正则 + KMeans>'`（原样）与 `--skip node,translations` | 第一遍 `GATE_EXIT=1`（ctest 62/62 PASS；node、translations FAIL——master 现状，输入与本分支无交集）；第二遍 `GATE_EXIT=0`（62/62 PASS）；详见下节 |

## local-gate（runbook 第 5 步；调用口径见 DECISIONS D-008）

**第一遍（原样，不跳步）**——HEAD `de4460d3f1` + 未提交的文档改动，start 12:00:58，`GATE_EXIT=1`。日志 `/tmp/goal02/local-gate-1.log`。

| 步 | 结果 | 备注 |
| --- | --- | --- |
| configure | PASS | already configured |
| build | PASS | 10 个目标，无变化 |
| ctest | **PASS** | `-N` 匹配 62；`100% tests passed out of 62`（601.14 s）；摘录 `REPRO_LOGS.md` B.3 |
| node | **FAIL** | 主套件 PASS（151：133 pass / 0 fail / 18 skipped）；`pi/product-runtime/test/model-runtime-lifecycle.test.mjs` FAIL：`AssertionError: Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root`（缺环境前置） |
| translations | **FAIL** | `FRESHNESS GATE: FAIL (21 problem(s))`——新增未翻译消息未进 tracked `.ts`（如 `sicnu::app::session::RecoveryDialog`、`sicnu::agent::runtime::NativeConversationRuntime`、`DataDoctorDialog`） |
| words | PASS | 扫描对象是脚本硬编码的 `.planning/run-history-cross-project-and-bridge-sync-202612`（另一 track 已提交的目录），**不是本 track 的文件** |
| github | PASS | `.github` 零 diff |

**归因**：本分支相对 `origin/master` 的改动（已提交 + 未提交）去掉 markdown 与 `.gitignore` 后为**空**——node / translations 两步的输入与 master 逐字节相同，两处失败刻画的是 `343362fdc4` 的 master 现状，与本 PR 无关。开放的 #2917（"本地门禁转绿 —— lifecycle 前置如实跳过、翻译新鲜度清零 …"）正对这两步。
本 track 自己的不可判定词检查（同一正则扫本 track 规划目录 + 台账）：命中 1 处，位于 `BASELINE.md` 逐字引用的作战图标题（"按线索充分度排序"）；本 track 自撰文字 0。

**第二遍（`--skip node,translations`，GOAL 预案）**：同一树状态（HEAD `de4460d3f1` + 未提交的文档改动），`GATE_EXIT=0`——configure / build / ctest / words / github PASS，node / translations 为 SKIP；ctest `100% tests passed out of 62`（595.89 s）。日志 `/tmp/goal02/local-gate-2.log`。这是 8 项在 `343362fdc4` 上的第三次全绿（第一遍直接 ctest、gate 第一遍、gate 第二遍）。

## 存在性断言（goal-template 节；最终提交前执行）

- 断言 1（`.agents/skills/**/SKILL.md` 路径，6 个输入文件）：**通过**（无 MISSING 行）。
- 断言 2（`docs/agents/*.md`、`review/**`、`.planning/**/…md` 路径）：唯一缺失 `.planning/master-test-burndown-202612/TRIAGE.md`——该文件随开放 PR #2882 分发、尚未在 master；GOAL 原文即引用它。本 track 已把其 `ac436ba469` 时点全文与 #2883 合入后的 reconciliation 段固化进 `BASELINE.md`。属合并序事实，非本 track 缺陷。
- GOAL gate 8：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0；gate 9：GOAL.md 不可判定词 → 0。

## 构建期资源纪律

- 两次构建均显式 `-j 2`；未用 `-j$(nproc)`。60 s 采样：load 峰值 ≈6 / 16 cores（≪ 1.5× 触发线）。
- 内存：阶段一开建前 `free -g` 已用 14 / 62 GB（≈23%）；阶段二构建中以 `/proc/meminfo` 抽测一次 ≈19%。采样脚本本身**未持续记录内存**（阶段一只记 TOP4 进程 RSS；阶段二的内存列为空——本机 `free` 为中文输出，脚本的 `awk '/^Mem:/'` 取不到数）。两次均未触发降速。
- 宿主并行活动披露：另一 track 的 configure / `ninja -j 2` 与 `ctest -j1` 同期运行。

## OUT_OF_SCOPE（只登记不处理）

- `exp-rs-local-gate-green-202612` worktree 的活动进程：属 01 track 本地工作。
- #2883 PR 正文自述的终跑残余失败与其移交口径：归 #2883 与 04 track。
- **ADR 0213 撞号**：`docs/adr/0213-run-history-record.md` 与 `0213-session-resilience.md` 并存，`docs/adr/README.md` 映射未收录；AGENTS.md §4 仍称"每个编号唯一"。
- **`scripts/local-gate.sh` 的 `words` 步骤硬编码** `.planning/run-history-cross-project-and-bridge-sync-202612`：其它 track 的 worktree 中恒为 not-executed（脚本只读，未改）。

## 收尾状态

1. **tripwire**（A 时点）：开放 PR #2882 + #2883 合计覆盖 Mission ≈100% ≥ 50% → 按 GOAL Phase 0 第 3 步停止实现（D-003）。
2. **#2883 合入**（B 时点）：8 项在 `343362fdc4` 上实测全绿；#2882 已 rebase 到其上并收敛，对 8 项仅余 4 处增量（D-006）。tripwire 条件仍由 #2882 满足 → 不实现的立场不变。
3. **用户指示**：以 docs-only PR 提交台账与证据（D-007）。本分支**不含任何源码、测试、数据改动**。
4. **未做**：R6 的 benchmark 词表 ADR（无主，台账「接手清单」第 1 条）；R7 的别名解析层（`needs-domain-ruling`）；其余引用 kmeans 的 14 个测试二进制在 `attempts=10` 下的实测。

## runbook 执行状态

| 步 | 状态 |
| --- | --- |
| 1 worktree + branch | 完成（#7） |
| 2 `.gitignore` 白名单 + check-ignore | 完成（`-q` exit 1；块位于文件中部） |
| 3 增量 commit | 完成（阶段一提交经 rebase 为 `de4460d3f1`；阶段二的文档重写即本行所在的提交） |
| 4 本地验证 | 完成（#22–#26；local-gate 见其小节） |
| 5 存在性断言 + local-gate | 完成（见对应小节：断言通过；local-gate 第二遍 exit 0） |
| 6 push / 7 PR | 发生在最后一个提交之后，无法自证于 PR 内容之内；成功时以 PR 自身为证，失败时 stderr 原文追加于此并停止 |

## 提交前工作树状态（阶段二；runbook 第 3 步）

```
 M .planning/master-residual-deep-water-202612/BASELINE.md
 M .planning/master-residual-deep-water-202612/DECISIONS.md
 M .planning/master-residual-deep-water-202612/EVIDENCE.md
 M .planning/master-residual-deep-water-202612/PLAN.md
 M .planning/master-residual-deep-water-202612/REVIEW_LOG.md
 M docs/development/master-residuals.md
?? .planning/master-residual-deep-water-202612/.goal-loop-ledger.md
?? .planning/master-residual-deep-water-202612/PR_BODY.md
?? .planning/master-residual-deep-water-202612/REPRO_LOGS.md
```

PR 将包含 11 个文件：`.gitignore`（+4 行）与 10 个 markdown；`git diff --name-only origin/master -- .github` 与 `git status --porcelain -- .github` 均为空。
