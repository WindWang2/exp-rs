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
| D-007 | R9 进行中重建测试目标导致 Catch2 重生成 `*_tests.cmake`,第 25 块起 CTest 解析失败 | ① 把失败块计为测试失败 ② 保留有效块并续跑 | ②:第 1–24 块日志保留;所有修正目标重建后,从 test index 4801 续跑第 25–65 块。续跑脚本增加空选择/解析错误熔断,普通测试失败不熔断 | 解析失败不是测试结果;不得虚报全量已执行 |
| D-008 | R9「首批失败 ≤20 条」与大量基线失败并存 | ① 扩大修复面 ② 到预算即停止并分类 | ②:首批 = 9 条 operator GDAL fixture 初始化 + 6 条 palette/hints/cache/Python fixture + 5 条 GdalErrorHandler 路径 = 20;其余按 artifact-path / host-GDAL-Qt-perf / product-baseline 分类,不修改本 track 写范围外产品文件 | GOAL R9 明示首批上限;`src/core`、`src/gui` 等只读,未触碰模块不能因套件红而被静默重构 |
| D-009 | `test_preflight` / golden workflow 把 output 路径报为 `input_not_found` | ① 修改测试绕过 ② 记录产品缺陷 | ②:实现与测试均未被本 track 修改,输出端口被兼容性探测当输入;记 OUT_OF_SCOPE,不弱化 oracle | 修改 output 为既有输入会掩盖产品契约错误 |
| D-010 | 一次 R9 重建误在主工作目录执行 preset(未修改主仓库源码) | ① 忽略 ② 记录并改用绝对 build 目录 | ②:主树 `git status --porcelain` 为空;此后所有构建均用 worktree 的绝对 `.build/linux-dev` 路径 | 如实记录操作偏差;master 源码保持只读 |
| D-011 | 首批修正后如何给出最终 FAST_SUITE 计数 | ① 用首轮原始计数减去已修项 ② 重建后复跑受影响块 | ②:仅第 2/3/4/15 块的 test binary 因本 track 修正而变化,最终构建后只复跑这 4 块;其余第 1、5–14、16–24 块保留有效日志,第 25–65 块保留续跑日志 | 避免把“原始失败−修正数”当成实测;不重跑无关块(尤其已手动终止的 3373),累计测试时间仍低于 3 h 包线 |
| D-012 | R9 期间新出现开放 PR #2741/#2740,分别重叠 `tests/CMakeLists.txt`、`.gitignore` / `CHANGELOG.md` | ① 停止 ② 剔除重叠文件 ③ 继续并记录 | ③:重叠不覆盖本 GOAL mission ≥50%,继续;不改写其 `.planning/`;若最终 rebase 后 `tests/CMakeLists.txt` 或 `CHANGELOG.md` 冲突,仅保留本 track 的 wave5 注册与 GOAL 01 条目并现场解决 | Phase 0 停止条件仅针对 mission 重叠;当前为文件级重叠,且两个 PR 尚不在 origin/master |
| D-013 | CTest 总结行 `99% tests passed, 2 tests failed out of 200` 的首数字是百分比,不是 passed 数 | ① 沿用首轮摘要 ② 从 total−failed 计算 | ②:最终聚合与受影响块复跑脚本一律 `passed = total - failed`;首轮 1–24 块正确计数为 **4681 passed / 119 failed**(早先状态播报的 2740 是百分比误读,已纠正) | 原始日志完整保留;计数规则可直接复算,避免虚报通过数 |
