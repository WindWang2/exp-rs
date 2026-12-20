# DECISIONS — foundation-main-green-and-wave4-debt-202612

autonomy=full:全部决策就地取默认并在此登记。

| # | 场景 | 选项 | 采取的默认 | 依据 |
| --- | --- | --- | --- | --- |
| D-001 | 首次 `git fetch origin --prune` 报 `cannot lock ref 'refs/remotes/origin/master': is at 07758c42c… but expected bf2a4226…` | ① 重试 ② 手工改 ref | 重试一次即干净(exit 0),未手工干预引用 | 并行 epic 同时 fetch 的引用事务竞态;`git for-each-ref` 已显示目标值,无锁文件残留 |
| D-002 | runbook 第 2 步期望 `git check-ignore -v` 无输出(exit 1),实测命中白名单否定模式行并 exit 0 | ① 认为 .gitignore 配置有误 ② 以 `git status --porcelain` 为准 | 采纳 ②:`check-ignore -v` 输出的命中行是 `!…/*.md` **否定模式**(即不忽略),`git status` 列出 `?? .planning/foundation-main-green-and-wave4-debt-202612/` 证实可追踪;与既往 6 个 track(同三行模式,文件均已入库)行为一致 | git check-ignore 对否定模式的行为:报告最后命中模式(含否定),路径实际未忽略 |
| D-003 | Build resources 的 60 s CPU/RSS 日志 | ① 记 not-executed ② 实测 | ② Linux 宿主 `ps` + `/proc/loadavg` 均可测,后台监控循环 `for i in $(seq 1 400); do …; sleep 60; done` 写 `/tmp/build_resources.log`;降级触发器(load > 1.5×16 或 RSS > 70%×64GB)按硬约束执行 | GOAL envelope 明示"host 可测则必测" |
| D-004 | GOAL 写"development preset `build-dev`"、Completion gate 写 `cmake --build build-dev …`;仓库 `CMakePresets.json` 实际 preset 名为 `linux-dev`(AGENTS.md 同),无 `build-dev` | ① 照 GOAL 字面(命令会失败) ② 用仓库实际 preset | ② configure/build/test 全走 `linux-dev`,binary dir `.build/linux-dev`;Completion gate 各命令中 `build-dev` 一律映射为 `--preset linux-dev` / `.build/linux-dev` 路径 | GOAL precedence 高于 AGENTS.md,但事实标准以仓库 CMakePresets.json 为准;goal-template D-028 同类先例(build.cmd 陈旧路径不跟随) |
| D-005 | Phase 0 台账读取:GOAL 引用的 `.planning/foundation-ui-agent-swarm-p2-burn-202612/` 与 `.planning/feature-notification-center-and-support-bundle/` 不在本 worktree 主树 | ① 进入兄弟 worktree 文件系统读 ② 从 `git show origin/master:<path>` 读 | ② 纯 git 对象读,零接触其它 track 工作区;5 份文件(PRs/BASELINE/EVIDENCE/REVIEW_LOG)全部取到,SHA 均在 origin/master | GOAL 只读约束"不改写其它 track 的 .planning 历史文件";本仓 .planning 各 track 目录相互 gitignore,主树无副本属常态 |
| D-006 | R1 编译修复先行还是等全量构建 | ① 等全量 ② 目标级短路 | ② `cmake --build .build/linux-dev --target test_obia_integration -j2` 先行验证 R1 修复;全量构建后台并行推进(R9 需要) | Autonomy default #4 单目标 ≤25 min 包线内;互不阻塞 |
