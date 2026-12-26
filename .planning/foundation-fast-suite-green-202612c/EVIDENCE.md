# EVIDENCE — foundation-fast-suite-green-202612c

证据政策：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。不读取任何 CI 运行结果或 PR 检查状态。

## Phase 0（2026-12-25）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master SHA | `git fetch origin --prune && git rev-parse origin/master` | `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= 基线 33dbcba45，无新提交，`git log --oneline 33dbcba45..origin/master` 空） |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（0 条） |
| #2865 | `gh issue view 2865 --json state,comments --jq …` | OPEN / 4 评论；正文+评论全文已粘入 BASELINE.md §1 |
| worktree | `git worktree add ../exp-rs-foundation-fast-suite-green-202612c -b zcode/foundation-fast-suite-green-202612c origin/master` | exit 0，HEAD `33dbcba457` |
| configure | `cmake --preset linux-dev` | **exit 0**（`CONFIGURE_EXIT=0`；`Configuring done (244.2s)` / `Generating done (43.0s)`；ccache 启用为编译 launcher） |
| 预诊断（只读，构建期完成） | 读源码定位 8 项修复（编辑先行 stash，见 DECISIONS D-008…D-016）：platform7 夹具缺 generation_config（`annotation.cpp:180-187` 校验）、golden cbers4 band_roles 滞后注册表 B5–B8、benchmark 词表 union 死代码（D-010）、r35 夹具 runDir 缺 #1766 后缀、r31 身份串缺 `\|u:<hash>` 段、i18n 同语句误报、gui double free 时序、wave8 新用例 | 8 处编辑内容在 stash `stash@{0}`；基线树保持纯净 |
| 编辑污染拦截 | `grep -E "benchmark_runner\|qgsprocessingalgorithmdialogbase\|agent_copilot_dock" /tmp/build_c_pass1.log` | `benchmark_runner.cpp.o` @825 步已编译（早于编辑 = 纯净对象）；gui cpp 尚未编译；其余编辑 TU 均在 core 之后未编译 → stash 后按纯净内容编译，基线完整性成立 |
| 构建中断（会话边界）| `/tmp/build_c_exit.txt` → `BUILD_EXIT=130 at=00:30:52`；`tail /tmp/build_c_pass1.log` → `ninja: build stopped: interrupted by user.` | pass 1 在 3430/12521 被 SIGINT 打断（agent 会话中断时宿主回收旧会话的后台任务进程组；`ps` 复核无残留 ninja）。基线脚本见非 0 标记后**未启动**（`NO baseline exit marker`）。日志中 1 行 `internal compiler error: 段错误` 无伴随 `FAILED:`，属被信号打断时的瞬时现象 |
| 构建 pass 2 启动（脱离会话） | `setsid nohup /tmp/orchestrate_c_full.sh` → `ps -eo pid,pgid,sid,…` | 编排器 sid/pgid `4043499`（独立会话），`ninja -j 2` PID 4043511；脚本串联：构建 → exit 0 → 树纯净检查 → 基线全量复跑 → 写 `/tmp/baseline_c_exit.txt`；60 s 资源采样 `.build/build_resources.log`（load / 构建 RSS / 可用内存） |
| 并行 track 04 取证 | `readlink /proc/<pid>/cwd` → `…/exp-rs-foundation-derived-data-resync-202612/.build/linux-dev`；`git -C <04 worktree> rev-parse --abbrev-ref HEAD` → `zcode/foundation-derived-data-resync-202612`；`git -C … status --porcelain`；`sed -n '1,12p' <04>/.planning/foundation-derived-data-resync-202612/GOAL.md` | 04 的写范围逐项点名 #2875 表 2 的 17 条数据类条目，且已选 i18n 扫描器路线（`git diff -- scripts/audit_i18n_strings.py` 新增 `OBJECT_NAME_CALL_RE`）→ 让位，见 DECISIONS D-017 / D-018 |
| 构建等待期归因（只读） | `python3 -I /tmp/qss_contrast_c.py resources/styles.qss resources/styles-dark.qss`；`git log -S"…" -- <file>`；`sed -n '323,331p' .planning/issues-sweep-20261206/STATE.md` | QSS：深色头紧凑格式为原设计（`04e997426a`），测试解析器为 sweep `53365ee384` 新写；深色对比度 13.45 / 7.30 / 6.46 全达标（D-019）。cn_products：W2b-03 sweep `70a6e7d9a2` 删除"fabricated Gaofen FWHM values"并带回归测试钉死 → 测试对齐而非数据修复（D-020） |
| .gitignore 白名单 | `git check-ignore -v .planning/foundation-fast-suite-green-202612c/GOAL.md` | 无输出（exit 1 = 未被忽略 = 白名单生效） |

## FAST_SUITE — 基线复跑（第 1/2 次）

（待回填：命令、summary 计数、逐条对号、#2865 六组断言原文、跳过登记）

## 轮次表

| 轮 | 内容 | 验证 | 结果 |
| --- | --- | --- | --- |
| Phase 0 | 复核 + 落盘 + 首次 commit | 见上表 | commit 1 |

## 资源采样

（构建期 60 s 采样文件：`.build/build_resources.log`）

## OUT_OF_SCOPE

（按 autonomy default 6 回填）

## 预算行

（任一阶段超 1.5× 包线时追加：phase、clock、commands、files）

## OUT_OF_SCOPE（范围外发现，autonomy default 6）

| # | 级别 | 发现 | 位置 | 为何范围外 | 建议 |
| --- | --- | --- | --- | --- | --- |
| 1 | P3 | `rs:recode` 的调色板范围检查不可达：`parseRecodeMap`（:131-148，sweep W1-23 `d25e785fa7`）已无条件拒绝越界目标，其后 :358-373 的 `dstId < 0 \|\| dstId > 65535` 分支与注释"does not apply when no color table will be written"均已过时 | `src/operators/rs/rs_recode_operator.cpp:358-373` | 与本 track 任何失败的修复无关（本 track 只对齐测试）；按 Surgical Changes 不动相邻代码 | 后续清理时删除死分支并改写注释 |
| 2 | P3 | `rs:spectral_index` 位置回退未解析的角色以内部哨兵 0 进入 `validateBand`，用户看到 "SWIR2 band 0 is out of range (1-4)"（从未传过 0） | `src/operators/rs/rs_spectral_index_operator.cpp:470-476` | 同上；属诊断文案质量，非失败根因 | 未解析角色单独给出"该输入上无位置回退"的文案 |
