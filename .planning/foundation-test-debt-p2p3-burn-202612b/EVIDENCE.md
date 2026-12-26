# EVIDENCE — foundation-test-debt-p2p3-burn-202612b

每条能力声明 → 本地命令 + 退出码。未执行的能力显式标记 not-executed。

## Phase 0 证据

| 时间 | 命令 | 退出码 | 结果 |
|---|---|---|---|
| 2026-12-26 02:38 | `git fetch origin --prune` | 0 | origin/master = `33dbcba45762ec9bece2c8a965f6bf9fa2946757` |
| 2026-12-26 | `git log --oneline 33dbcba45..origin/master` | 0 | 空（基线无漂移） |
| 2026-12-26 | `gh auth status` | 0 | 登录 WindWang2（Linux 宿主，无 APPDATA 问题） |
| 2026-12-26 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]`（0 条开放 PR，无让位对象；覆盖 Mission≥50% 的 PR 不存在） |
| 2026-12-26 | `gh issue view 2859` | 0 | gist URL 确认 |
| 2026-12-26 | python urllib GET gists/3ff53507…（UTF-8 解码落盘） | 0 | `review-2026-12-23-p2p3-TE.md` 46531 字节 |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py` | 0 | `191 条（P2 122 / P3 69）` |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py --check` | 0 | 同上 |
| 2026-12-26 | `git worktree add ../exp-rs-foundation-test-debt-p2p3-burn-202612b -b zcode/foundation-test-debt-p2p3-burn-202612b origin/master` | 0 | HEAD 33dbcba457 |
| 2026-12-26 | `git check-ignore -q .planning/…/GOAL.md` | 1 | 未被忽略（白名单生效；verbose 否定模式行为见 DECISIONS D-005） |
| 2026-12-26 | `cmake --preset linux-dev`（worktree 内，后台） | 见下 | configure 日志 /tmp/te_configure.log |

### 文档阅读记录（Phase 0 步骤 5）

- `review/PROMPT_DEFECTS.md` Part II（事实标准约定 L1–L3）— 已读
- `docs/agents/goal-template.md`（含「存在性断言」节）— 已读
- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` — **not found**（`find` 全树无命中；DECISIONS D-002）
- `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「sleep 对照表」— 已读：negative-oracle 48 处 + deadline-loop 5 处 = 53 处保留（#1751）

### 资源监控

- 触发器可测性：Linux 宿主，`uptime`/`/proc/meminfo` 可用（DECISIONS D-006），构建期间 60s 日志 → `/tmp/te_build_monitor.log`
- 首版监控脚本 `free` 的 `Mem:` 解析在 zh_CN locale 下失效（输出 `内存：`）→ 改读 /proc/meminfo（已重启监控，MON_PID 3847623）；失效窗口（02:53-02:55）的 load 行仍有效
- 观测：load1 3-6（阈值 24）、rss% 20-22（阈值 70）→ 未触发 -j1 降档

### 审查与工具

- 子代理 #1（只读基线审计）完成：6 节全 PASS、4 NOTE、0 FAIL → REVIEW_LOG.md 审查 #3；两条 NOTE（复合行装饰符/次级位置丢失）当轮修复（导入脚本 v2，`--check` 退出码 0 复验）
- `ctest --preset linux-dev -N`（worktree 源根）→ 1744 tests（.py/模块等无需构建的注册已可见；Catch2 PRE_TEST 发现随各批构建增长）
- .py CLI 测试依赖 `$<TARGET_FILE:sicnu_geo_rs_cli>` + `cli_outputs_fixture_setup`（FIXTURES_REQUIRED）→ 批次 ad 后补建 `sicnu_geo_rs_cli cli_outputs_fixture` 两个目标；基线运行时把 `cli_outputs_fixture_setup` 一并纳入正则

### 配置（Build entry）

- `cmake --preset linux-dev` → 退出码 **0**（`Generating done (36.1s)`，CONFIGURE_EXIT=0 记录于 /tmp/te_configure3.log:9753）
- 第 1 次尝试：configure 挂起于 Catch2 FetchContent git clone（宿主 git 协议出站阻断）→ 终止（DECISIONS D-008）
- 第 2 次尝试：`FETCHCONTENT_SOURCE_DIR_CATCH2` 误用环境变量传法，仍去 clone → 终止；该变量须为 CMake 缓存参数（勘误已记 D-008）
- 第 3 次尝试：`cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_CATCH2=/home/kevin/projects/rs-studio/main/.build/linux-dev/_deps/catch2-src` → 退出码 0
- 附带影响：track 04（exp-rs-foundation-derived-data-resync-202612）的 configure 与本 track 卡在同一 clone；第 1 次 pkill 按内容模式（catch2-populate-gitclone）连带终止了它的进程树（幂等可重跑；其后的重启非本 track 所为，第二次本 track 仅精确 kill 自身 PID）

### 构建日志

- 资源监控：`/tmp/te_resmon.sh` → `/tmp/te_build_monitor.log`（60s 周期 load1/rss%，MON_PID 3843748）
- 批次：`/tmp/te_batch_{aa,ab,ac,ad}`（每批 44 个目标；来自 `/tmp/te_targets.txt`，176 个 = 177 文件 − 1 个未注册 smoke 脚本）
- 批次 aa：`cmake --build --preset linux-dev --target <44 targets>` → 进行中（/tmp/te_build_aa.log）

## 构建日志

（configure/build 输出摘要、资源日志位置、批次运行记录在此追加）

### 本机基线运行（Phase 0 步骤 6）

| 时间 | 命令 | 退出码 | 结果 |
|---|---|---|---|
| 02:53–03:49 | `cmake --build --preset linux-dev --target <批内目标>` ×4（42/42/42/40） | 0/0/0/0 | 4434+217+249+207 步；167 个可执行文件链接；`find` 核验 166/166 目标二进制存在（147 在 `.build/linux-dev/tests/`，19 在 `.build/linux-dev/`） |
| ~03:50 | `cmake --build --preset linux-dev --target sicnu_geo_rs_cli cli_outputs_fixture` | 0 | .py CLI 测试依赖（`$<TARGET_FILE:sicnu_geo_rs_cli>` + `FIXTURES_REQUIRED cli_outputs_fixture`） |
| 09:11 | `ctest --preset linux-dev --show-only=json-v1` | 0 | 3553 注册用例；映射到 166 个跟踪目标的用例 1985 个 |
| 09:13:27–09:17:05 | 批 1（34 目标 / 355 用例）`--timeout 600 -j1` | 8 | 352 passed / 3 failed / 218s（/tmp/te_junit_b1.xml） |
| 09:17:05–09:21:37 | 批 2（34 / 446） | 8 | 442 passed / 4 failed / 272s |
| 09:21:37–09:28:34 | 批 3（34 / 634） | 8 | 633 passed / 1 failed / 417s |
| 09:28:34–09:31:30 | 批 4（34 / 218） | 8 | 215 passed / 3 failed（含 1 别名）/ 176s |
| 09:31:30–09:33:18 | 批 5（30 / 312，含 8 个 python 注册用例） | 8 | 311 passed / 1 failed / 108s |
| 09:33:18–09:33:24 | 长超时集（20 用例，注册超时） | 0 | 20 passed / 6s |
| — | `python3 /tmp/te_aggregate.py` 聚合 6 个 JUnit | 0 | **1985 = 1969 passed / 12 failed / 4 skipped；8 个目标带红**（逐目标表见 BASELINE.md §3.3） |

- 退出码 8 = ctest "tests failed"，非 harness 故障；红用例清单与初判根因见 BASELINE.md §3.1
- 资源日志（60s 采样，/tmp/te_build_monitor.log）：基线期间 load1 峰值 14.09、RSS 21–28%
- 构建期首次尝试曾按"二进制在 `.build/linux-dev/<target>`"核验得 147 个 MISSING——实为路径假设错误（147 个在 `tests/` 子目录），非构建缺失；已用 `find` 实证纠正

## 轮次表（内循环）

| 轮次 | 包 | 条目 | 处置 | 验证 | 状态 |
|---|---|---|---|---|---|
| （待填） | | | | | |

## OUT_OF_SCOPE

（范围外发现在此登记；P0 级另在 PR_BODY.md 顶部标注）

## 复跑台账（Phase 5）

（逐文件命令与结果）
