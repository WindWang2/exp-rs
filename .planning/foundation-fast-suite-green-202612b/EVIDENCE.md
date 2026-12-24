# EVIDENCE — foundation-fast-suite-green-202612b

证据政策：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。不使用"验证过/没问题"类无命令表述。不读取任何 CI 运行结果。

## Phase 0 — 基线（2026-12-25）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 未前进 | `git fetch origin --prune && git log --oneline 8de0c23f4..origin/master` | 空，0 新提交 |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR 文件并集 | `gh pr view <n> --json files --jq '.files[].path'` × 8 | 331 文件并集（84 tests / 182 src），清单入 BASELINE.md；GOAL 快照 323/82 的漂移记 D-003 |
| 第六波本地分支 | `git log --oneline origin/master..zcode/foundation-fast-suite-green-202612` | 15 提交，merge-base `8de0c23f44`；其 worktree 另有 38 文件未提交改动（+734/−426） |
| 第六波提交与 PR 并集交集 | `comm -12 <(git diff --name-only origin/master..zcode/foundation-fast-suite-green-202612) pr_union` | 12 文件（含 `tests/CMakeLists.txt`），11 个代码文件 → D-003 回退清单 |
| 第六波清偿账目 | `python3 -c "json.load(...dispositions.json)"` | 354 条 dict（round/status/note/command/category 字段） |
| worktree 创建 | `git worktree add ../exp-rs-foundation-fast-suite-green-202612b -b zcode/foundation-fast-suite-green-202612b origin/master` | exit 0，HEAD `8de0c23f44` |
| configure | `cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_PYBIND11=<main>/.build/linux-dev/_deps/pybind11-src -DFETCHCONTENT_SOURCE_DIR_CATCH2=<main>/.build/linux-dev/_deps/catch2-src` | **exit 0**，"Generating done (40.6s)" |
| .gitignore 白名单生效 | `git check-ignore -v .planning/foundation-fast-suite-green-202612b/GOAL.md` | 结果回填（首次 commit 前） |
| 全量构建 | `cmake --build --preset linux-dev`（Ninja -j2 + 60 s 资源采样 `.build/build_resources.log`） | 结果回填（进行中） |
| FAST 总数 | `ctest -N -LE "SLOW\|LONG_RUN\|tier=platform"` | 结果回填（待构建） |
| #2865 复现 | `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library\|test_sar_radiometric_state' -j1` | 结果回填（待构建） |

## 资源监控

- 采样器：`for i in $(seq 1 720); do echo "$(date +%H:%M:%S) load=… rss_build_kb=…"; sleep 60; done > .build/build_resources.log`（后台，60 s 间隔）。
- 降级阈值：RSS > 70%（62 GB ≈ 43.4 GB）或 load > 24（16 核 × 1.5）；两者均可测（Linux 宿主）→ 无 not-executed 事项。
- 采样数据：`.build/build_resources.log`。

## FAST_SUITE — 基线复跑（R1）

（待 R1 回填）

## 轮次表

| 轮 | 模块 / 类别 | 改动与归因 | 验证（本地命令 + 结果） | 结果 |
| --- | --- | --- | --- | --- |
| Phase 0 | 基线审计 + 接续决策 | D-001…D-009 落盘 | 见 Phase 0 表 | 首次 commit |
