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

## FAST_SUITE — 基线复跑（第 1/2 次全量，2026-12-26 10:28–12:10）

| 项 | 值 |
| --- | --- |
| 命令 | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-baseline`（由脱离会话的编排器在 `cmake --build --preset linux-dev` `BUILD_EXIT=0` 后自动启动） |
| 结果（`summary.json`） | **66 块 / 13156 条：13032 passed / 90 failed / 34 skipped / 0 Not Run / 0 killed**；wall **5597.68 s**（`BASELINE_EXIT=1`） |
| 逐块完整性 | 66/66 块 `passed+failed+skipped+not_run == total`；`count_mismatch` 全空；`killed=0` |
| 逐块日志路径 | `.build/linux-dev/build-logs/fast-suite-baseline/chunk-00.log` … `chunk-65.log` + `chunk-NN.meta.json` + `summary.json`；stdout `/tmp/baseline_c.stdout`（`BASELINE_EXIT=1` 记录于 `/tmp/baseline_c_exit.txt`） |
| 与 #2875 终跑对账（前 54 → 本机 90） | 前 54 中 **9 转绿**、**45 仍失败**；**新增 45 条**（前 54 之外，来自合入 7 条 PR 的新增测试或新改动）。总数 12925 → 13156（+231 用例）。对账脚本输出存 `/tmp/baseline_reconcile.json`（90 条逐条签名存 `/tmp/baseline90.json`） |
| 跳过集合 | 34 条为前次 35 条的严格子集；唯一减少的是 `legacy processing dialog local-variable fixture retired`（被合入 PR 退役的用例）。**本 track 新增跳过 = 0**；以"历史失败"为条件的跳过 = 0 |
| 测试总数增长来源 | 前序构建时 origin/master 为 `33dbcba45`，与 #2875 终跑（`e4efd6c1c3` 基于较早的 `8de0c23f44` + 其 track 内 wave7 目标）不同；合入的 PR 带入了新测试目标 |

#2865 八目标基线定向复现（直接运行二进制，`QT_QPA_PLATFORM=offscreen`，原始输出在 `.build/evidence/r1/<target>_baseline.log`）：

| 目标 | exit | 结果 | 断言原文位置 |
| --- | --- | --- | --- |
| `test_platform7_library` | 42 | 15/19（4 failed，4 assertions failed / 270） | BASELINE §7.3；gdb 实证 `validateAnnotation`（`annotation.cpp:186` `generation_config`） |
| `test_sar_radiometric_state` | 0 | 全绿（#2875 的 DOMAIN_ASSUMED 产品修复已在 master） | — |
| `test_experiment_benchmark_r4` | 42 | 7/8（1 failed：coverage） | BASELINE §7.3（`matched_samples` 2==1 等） |
| `test_r31_t01_model_identity` | 42 | 0/1（`cachedSessionCount` 2==1） | BASELINE §7.3（:192、:195） |
| `test_r35_t04_resume_store` | 42 | 11/14（3 failed：`tilesReused` 0==1） | BASELINE §7.3（:264、:278、:294） |
| `test_cn_products` | 42 | 29/30（:1066 `hasFwhmNm` false） | BASELINE §7.3（D-020 W2b-03 裁定） |
| `test_cn_product_fixtures` | 42 | 2/3（:337 `band != nullptr` cbers4 B1） | BASELINE §7.3（D-008 golden 滞后） |
| `test_dataset_core` | 0 | 全绿（22 例 539 断言） | #2865 第 6 组已随上游合入转绿，无需本 track 改码 |

## 轮次表

| 轮 | 内容 | 验证 | 结果 |
| --- | --- | --- | --- |
| Phase 0 | 复核 + 落盘 + 首次 commit | 见上表 | commit 1 |

| R1 | 基线全量复跑 + #2865 八目标复现 | 见上节 | 13156 中 13032 通过 / 90 失败 / 34 跳过 | 90 条逐条分类处置中 |
| R2 (wave8 gui 红→绿) | `src/gui` `moveShortHelpToTab` double free 修复 + 新用例 `test_gui_wave8_short_help_dialog` | `/tmp/wave8_red_green.sh`：master gui 源码跑 `test_gui_wave8_short_help_dialog` → exit **139 (SIGSEGV)**，符号栈落在 `qgsprocessingalgorithmdialogbase.cpp:468` `moveShortHelpToTab`（日志 `/tmp/wave8_evidence/red.log`）；套修复后重跑 → exit **0**，All tests passed (4 assertions)（`/tmp/wave8_evidence/green.log`） | 红→绿成立 | 待 ctest `_wave8_` 家族终验 |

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

## 构建期故障记录（增量阶段，均为宿主/脚本层瞬时事件，非代码语义失败）

| 事件 | 原始输出 | 诊断证据 | 处置 |
| --- | --- | --- | --- |
| 会话边界 SIGINT 中断 pass 1 | `BUILD_EXIT=130 at=00:30:52`，`ninja: build stopped: interrupted by user.`（@3430/12521） | `ps` 无残留构建进程；会话中断时宿主回收旧会话任务进程组 | 改用 `setsid nohup` 脱离会话的编排器；pass 2 `BUILD_EXIT=0 at=10:28:04`（`ninja` 无 `FAILED:`） |
| 构建 #2 链接 `libqgis_gui` 报 `.dynstr` 偏移 | `/usr/bin/ld: src/gui/libqgis_gui.so.1.0.0: invalid string offset 279091845 >= 12815950 for section '.dynstr'`（`INC_BUILD_2_EXIT=1 at=13:07:39`，仅此 1 个 `FAILED:`） | `readelf --dyn-syms -W src/gui/libqgis_gui.so.1.0.0` → **exit 0**（`.so` 磁盘文件完好）；同库在其余目标链接中均成功；磁盘余量 270 GB | 不删库直接重跑 `cmake --build --preset linux-dev` 续链 → 接 `verify_wave8_fixes.sh` |
