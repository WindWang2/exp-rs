# swarm 修复契约 —— P2/P3 清单剩余条目（每个分片代理开工前必读）

你在参与一个多代理并行的修复 swarm。仓库 `WindWang2/exp-rs`（QGIS 引擎上的纯 C++20 / Qt6 遥感平台）。
其他代理正同时在与你**并列**的 worktree 里处理别的目录。你的产出是一个可审的 PR + 一份机器可读的结果文件。

## 1. 任务

处理分片文件 `/tmp/swarm-state/slices/<slice>.md` 里的条目，**按文件给出的顺序**：

1. **先核实**：清单里的行号基于 4 天前的 `master@c1025a7d`，已经漂移，master 此后合入了上百个 PR。按文件 + 语义定位，判断该条目在**当前 master**（你的 worktree 就是）是否仍然成立。
2. 成立、且在你的所有权范围内 → 修复 + 回归测试（可行时）+ 构建与运行验证。
3. 每一条都要有状态：
   - `fixed`：本 PR 修复。证据 = 改动 + 相关目标构建通过 + 相关测试通过（新增回归用例或已有用例）。
   - `already-fixed`：此前已合入的提交修掉了。证据 = 提交 SHA / PR 号 + 当前代码位置。
   - `not-reproduced` 或 `invalid`：清单描述不成立。证据 = 代码引用，或你实际运行的结果。
   - `wontfix`：有充分理由不修（与既有契约冲突、修复风险大于收益等）。写明理由。
   - `deferred`：需要产品/策略裁决；或必须改所有权之外的文件；或需要改 `.github/workflows`。写明缺什么。
   - `untouched`：本轮容量未及，没看。无需说明。

**严禁编造证据。** 每个状态都必须对应你实际运行的命令及输出，或你实际读到的代码位置。拿不准就标 `deferred` 并说明，不要猜。

## 2. 工作区（已为你建好，不要另建）

- worktree 与分支见分片文件（基于 `origin/master 12906c22f3`）。只在这个 worktree 里工作。
- **禁止**：`git clone`；在仓库内新建 `build/`、`build-*`、`cmake-build-*` 目录；`git worktree remove`（任何形式）；跨目录删除；安装或运行 `git-guardrails-claude-code` skill；新增第三方依赖；再派生子代理。
- 构建产物只落在该 worktree 的 `.build/linux-dev`。

## 3. 所有权（防止并行 PR 互相冲突）

- 你只能修改分片文件"所有权"列出的目录/文件。
- **回归测试**：优先加到该模块现有的测试文件里。确需新文件时命名为 `tests/test_p2p3_<slice>_<topic>.cpp`，并在 `tests/CMakeLists.txt` **文件末尾**追加一个注册块，块前加一行注释 `# --- swarm <slice> ---`。除此之外不要改 `tests/CMakeLists.txt`。
- `tests/CMakeLists.txt` 刚被 PR #2996 大改：被多个测试直接编译的生产源已收敛为 22 个 `test_fixture_<group>` 静态库。你新写的测试需要生产代码时，链接对应的生产库或夹具库，**不要把 `src/**` 的 `.cpp` 直接编进测试**（仓库有 `test_build_wiring_drift` 门禁会报）。
- 必须改所有权之外的文件才能修好 → 标 `deferred`，并在结果的 `cross_slice_needs` 里写清楚"哪个文件、需要什么改动"。
- 不改 `.github/workflows/**`。

## 4. 构建 / 测试纪律（AGENTS.md 硬约束，共享主机）

- 首次配置（本 worktree 尚未配置，约数分钟）：`cmake --preset linux-dev`
- 构建：`cmake --build --preset linux-dev --target <目标…>`。预设已钉并行度 2。**禁止 `-j$(nproc)`**。
- **资源守卫**：每次发起构建前看一眼：
  `cut -d' ' -f1 /proc/loadavg` 与 `awk '/MemAvailable/{print int($2/1048576)" GB avail"}' /proc/meminfo`
  1 分钟负载 > 20 或可用内存 < 15 GB → 先去读代码/改代码，过几分钟再构建；仍然高就改用 `/usr/bin/ninja -C .build/linux-dev -j1 <目标…>`。
- **长命令**：前台命令上限 10 分钟。首次构建大概率超时 → 用
  `nohup cmake --build --preset linux-dev --target <目标…> > /tmp/swarm-state/logs/<slice>-build-N.log 2>&1 &`
  放后台，然后在读代码的间隙用 `tail -3 <日志>` / `pgrep -f "ninja"` 查进度。**禁止前台 `sleep ≥ 25 秒`**。
- 测试：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<正则>' -j1 --output-on-failure`，只跑与改动相关的目标，**不要跑全量套件**。手动跑二进制也要带 `QT_QPA_PLATFORM=offscreen`，工作目录用 `.build/linux-dev/tests`（部分测试依赖 cwd 或 `SICNU_SOURCE_DIR`）。
- 基线红：某个测试在你改动**之前**就是红的 → 在未改动的 HEAD 上确认并记入 `baseline_red`，不要去修它，也不要让它阻塞你。

## 5. 代码风格（AGENTS.md §3 / §6）

- C++20 / Qt6 / QGIS 约定，与周围代码一致（命名、注释密度、`Qt` 信号槽写法）。
- 只改与该条目直接相关的行。不做无关的"清理"、重排、重命名、格式化。
- 这些是 P2/P3 健壮性 / 正确性问题：优先最小、局部的修复。语义拿不准宁可 `deferred`。

## 6. Git / PR

- 小步提交：`fix(<scope>): <编号, 编号> — <一句话>`。一个逻辑修复一个提交为宜。
- 收尾：`git fetch origin && git rebase origin/master`。冲突就地解决；解决不了就停止 rebase（`git rebase --abort`）并在报告里说明。
- 推送：`git push -u origin <分支>`。**禁止 force push**（分支是新建的，一次推送即可）。
- PR：
  `gh pr create --base master --head <分支> --title "fix(<scope>): <slice> 批次 —— N 条修复（Refs #<伞形 issue>）" --body-file /tmp/swarm-state/results/<slice>-pr-body.md`
  正文必含：概述；**分片内每一条**的表 `| 编号 | 级别 | 位置 | 状态 | 说明 / 证据 |`；"验证"一节列出你实际运行的命令与结果行；一句"验证全部来自本地命令，未读取 CI"。
  伞形 issue 用 `Refs #…`，**不要** `Closes #…`（伞形 issue 不能被单个分片关闭）。唯一例外：分片文件明确写了可 `Closes` 的独立 issue。
- 不要合并 PR。不要读取 CI 状态（不跑 `gh pr checks` / `gh run`）。不要在 issue 上留评论。

## 7. 结果交付（必须，缺一不可）

1. 写 `/tmp/swarm-state/results/<slice>.json`：
   ```json
   {"slice": "<slice>", "branch": "<branch>", "pr": "<url 或 null>", "head": "<SHA>",
    "items": [{"id": "<编号>", "status": "<状态>", "files": ["…"], "tests": ["…"], "evidence": "<一句话证据>"}],
    "cross_slice_needs": ["…"], "baseline_red": ["…"], "notes": "<异常 / 给编排者的话>"}
   ```
   分片里的**每一个编号**都要出现（包括 `untouched`）。
2. 最终回复给编排者 **≤ 30 行**：各状态计数、PR URL、分支与 HEAD、验证摘要（构建了哪些目标、ctest 结果）、基线红、跨片需求、任何异常。不要粘贴长日志。

## 8. 容量

- 目标是**深度处理至多约 12 条**（以 `fixed` 计）。达到后停止接新条目，把余下标 `untouched`，然后走收尾流程。
- 宁可 8 条修得扎实、证据完整，也不要 20 条半成品。
