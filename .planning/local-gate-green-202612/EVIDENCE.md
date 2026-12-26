# EVIDENCE — local-gate-green-202612

验收只认本地命令：每条能力声明映射到 本地命令 + 退出码，否则显式标 `not-executed`。未使用 CI；全程不读取任何远端运行结果或 PR 检查状态。

## 环境与 configure

- 宿主：linux 6.18.68-1-cachyos-lts x64 · node v24.21.0 · python3 3.14.10 · lupdate `/usr/lib/qt6/bin/lupdate` 在位。
- 资源触发器可测性：`/proc/meminfo`、`/proc/loadavg`、`nproc` 均可读 → RSS/负载触发器**可测**（非 not-executed）。
- configure：`cmake --preset linux-dev` → **exit 0**（`/tmp/lgg-configure.log`；GOAL 字面的 `build-dev` 预设不存在，见 DECISIONS D-1）。

## 构建期资源采样（60 s 间隔）

`/tmp/lgg-resource-log.txt`：覆盖基线门禁构建的前 35 分钟（采样器 35 轮 × 60 s 到期）；load1 峰值 8.17（< 1.5×16 核 = 24），mem 峰值 22%（< 70%）——门禁内置 -j1 触发器全程未触发，ninja 保持 -j2。采样窗未覆盖构建最后 ~10 分钟（该窗内负载呈下降趋势），如实标注；后续增量构建（WP-D 三次、复跑）无需采样（均 < 5 分钟、远低于触发线）。

## Phase 0 基线

- `bash scripts/local-gate.sh --fast` → **exit 1**，失败步 **ctest + node + translations**（冷 worktree 全量构建 ninja -j2，3907 步，约 45 分钟；完整摘要见 BASELINE §3b）。ctest 失败为新发现的成因④：`test_cli_history_dispatch_NOT_BUILT`（BASELINE §7b，D-13）。
- `bash scripts/local-gate.sh --fast --skip node,translations` → **exit 1**（ctest 仍红；前序 track 的"3c → 0"在冷检出上不成立，见 BASELINE §3c）。
- 主 node 套件：单独运行 151/133/0/18 **exit 0**；门禁内运行 151/136/0/15（3 条测试因 ctest 先建的夹具由 skip 转通过；两次均 0 fail）。
- lifecycle 单测（缺前置）：fail 1，AssertionError "Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root"，exit 1。
- 翻译检查器：exit 1，17 problem(s)（BASELINE §5 逐条）+ 1 stale WARN（RunHistoryDialog 'all projects'）。
- `--export-catalog <tmp>`（基线）→ **exit 6**，49 描述符被拒、未知族名 23 种（BASELINE §7；原始输出 `/tmp/lgg-export-baseline.log`）。
- 词表差集：BASELINE §7（含 `"task" :` 格式变体修正与 raster 拼写对）。
- 资源采样：前 35 分钟 load 峰值 8.17、mem ≤22%，门禁 -j1 触发器未触发；采样窗未覆盖构建尾段（采样器 35 轮到期），如实标注。
- configure exit 0（见上节）；`origin/master` 在 Phase 0 期间前进至 `9117f5d06d`（#2883 合入，+28 提交），首次提交后即 rebase。

## WP-A 门禁脚本语义（commit c94151e0d3）

- TDD 红相（修改前，in-repo `bash tests/test_local_gate_semantics.sh`）：**16 checks 中 6 BAD**——strict ×2（当时 exit 2）、translations notexec ×2（当时 exit 1）、lifecycle-skip 摘要行缺失 ×1、tool-missing ×1（checker exit 2 被 fail）。
- 修改后直跑：**16 passed / 0 failed / exit 0**。
- `ctest -R test_local_gate_semantics -j1`（`LABELS FAST`）：**Passed**（0.85 s）。
- `bash scripts/local-gate.sh --help`：usage 含 --strict 块与新退出码注释（sed 窗口 2,34p）。
- ctest 环境注记：CTestCustom.cmake 在 ctest 进程级钉 `PYTHONHOME`/`PYTHONPATH`（3.12 前缀），对 distro python3.14 触发 SRE mismatch——自测的 `run_gate()` 以 `env -u PYTHONHOME -u PYTHONPATH` 还原门禁的真实普通 shell 环境。
- `git status --porcelain`（commit 前）：` M scripts/local-gate.sh`、`?? tests/test_local_gate_semantics.sh`、` M tests/CMakeLists.txt`。

## WP-B lifecycle 前置如实 skip（commit 70daf16e76）

- `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`（缺前置）→ **exit 0**，输出含 `# SKIP reason=prerequisite-unmet var=SICNU_TEST_PI_NODE_MODULES` 与 `ℹ skipped 1`（`/tmp/lgg-lifecycle-skip.log`）。
- 端到端：`bash scripts/local-gate.sh --fast --skip configure,build,ctest,translations,words,github` → **exit 0**；摘要含 `model-runtime-lifecycle: skipped (prerequisite SICNU_TEST_PI_NODE_MODULES unmet — reported, not failed)`；主套件 151/136/0/15（`/tmp/lgg-node-step-e2e.log`）。
- 有前置路径：**not-executed**（宿主无 Pi SDK stage）。备齐命令：`SICNU_TEST_PI_NODE_MODULES=<锁定 node_modules 根，须含 @earendil-works/pi-coding-agent 与 @earendil-works/pi-ai> node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs`；变量已设但路径损坏时测试照常运行并如实失败（判定谓词与原 assert 完全同面）。

## WP-C 翻译新鲜度清零（commit c4a3fd8722）

- `cmake --build --preset linux-dev --target sicnu_i18n_update` → exit 0；diff = 17 条新 unfinished + 1 条过期条目移除（RunHistoryDialog 'all projects'，连同其旧译文）+ lupdate 的 `'`→`&apos;` 机械转义重写。
- 17 条译文填入（context 定位、逐条精确匹配、每条恰好替换一次的断言通过）；填后文件内 `type="unfinished"` 计数 = **0**。
- `python3 scripts/check_translation_freshness.py --repo-root .` → **exit 0，FRESHNESS GATE: PASS (unfinished=0<= 0, new messages=0)**；连续两次再生成后仍 PASS（lupdate 保留已译条目，幂等）。
- `ctest -R test_theme_selector_parity -j1` → **4/4 Passed**。
- deferred 表：**无**（17 条所在 10 个文件均不在 #2882/#2883 清单内，BASELINE §5 逐条映射）。

## WP-D 词表对齐（commit 57d881f675）

- TDD 红相：`ctest -R "Task-family vocabulary"` → FAILED（canonical 与 alias 两节被现词表拒绝）。
- 修改后：**Passed**（0.25 s）；`ctest -R 'algorithm_meta|descriptor|capability' -j1` → **100% tests passed out of 37**（该正则共匹配 10 个测试二进制，冷树上另有 6 个 `_NOT_BUILT`，已全部构建后复跑）。
- `./.build/linux-dev/sicnu_geo_rs_cli --export-catalog <tmp>` → **exit 0**（原 6），"Generated 59 catalog sidecars"（`/tmp/lgg-export-after.log`）。
- 词表 26 → 68 成员 + 2 别名；`data/**`、`src/operators/**` 零改动（`git status` 仅校验器与测试两文件）。

## WP-E 收尾

- `docs/agents/goal-template.md` runbook 第 5 步补一句：not-executed 行不改退出码、`--strict` 用法。
- **最终门禁（已 rebase 到 origin/master=9117f5d06d 的终树；分支唯一的 rebase 先于全部 WP 提交）**：`bash scripts/local-gate.sh --fast` → **exit 0，七步全 PASS（不带 --skip）**：
  ```
  [gate] configure      PASS
  [gate] build          PASS        (affected targets 含 test_cli_history_dispatch，增量构建)
  [gate] ctest          PASS        (matched 56 test(s)——新构建的 dispatch 二进制贡献 2 条真实用例)
  [gate] node           PASS        (主套件 151/136/0/15；model-runtime-lifecycle: skipped (prerequisite … unmet — reported, not failed))
  [gate] translations   PASS
  [gate] words          PASS
  [gate] github         PASS
  [gate] exit=0
  ```
  完整日志 `/tmp/lgg-gate-final.log`。基线对照：同 worktree 冷检出时 exit 1（ctest+node+translations，BASELINE §3b）。
- **审查修复轮（Phase 7）**：自测扩至 **19 checks**（lifecycle 缺文件 → `node-lifecycle` NOT-EXECUTED、`--strict` 对其非 0、夹具谓词改 `path.isAbsolute`）；直跑 19/19 exit 0 + `ctest -R test_local_gate_semantics` Passed（1.08 s）；空选择诊断直跑复核仍报 `空选择`（健康树）；`--strict` 人造 not-executed（坏 wrapper）非 0 复核通过。
- Phase 7 在审查修复后删除 `.build` 以冷检出口径复跑一次（Mission 的"干净检出"最强证据），结果记于本节末尾。
- **冷检门禁（最终采信，2026-12-27 01:23）**：`rm -rf .build` 后 `bash scripts/local-gate.sh --fast` → **exit 0，七步全 PASS**。真实性核验：configure 全新执行（日志无 "already configured"）；build 日志 `/tmp/local-gate-196269-build.log` = **3911 步**（12 目标全量编译，含 `test_cli_history_dispatch`；ccache 命中使重编译加速、链接主导耗时——与 AGENTS.md §1.2 的跨 worktree 缓存共享一致，属宿主基础设施而非构建残留）；ctest matched 56 全绿；node 主套件 151/136/0/15 + lifecycle skipped；translations PASS。完整日志 `/tmp/lgg-gate-cold.log`。
- **主干漂移的第 18 条源串（冷检前发现并补译）**：rebase 到 `c1025a7d6b`（PR #2916 等主干新提交）后，`check_translation_freshness.py` 报 1 条新串——`QObject` / "CircularString has an even number of points."（`src/core/geometry/qgscircularstring.cpp:587`，主干提交 de86f91679 引入）。译文 "CircularString 点数为偶数。"（对照同 context 邻串 "CircularString 少于 3 个点且不为空。" 的惯例）。再生成用与 `sicnu_i18n_update` 目标**逐字相同**的 lupdate 命令直跑（构建目录当时被冷检门禁的 configure 占用，cmake 目标不可用；EVIDENCE 如实记录）。填后 checker **PASS（unfinished=0, new=0）**；本轮累计补译 **18 条**（GOAL 基线 17 + 主干漂移 1，≤40 预算内）。defer 集仍为空（该文件不在 #2882 清单）。
- 存在性断言（goal-template 原文两条，GOAL.md + docs/agents/*.md + AGENTS.md + CLAUDE.md）：两条输出均为空 → **通过**。
- `git status --porcelain`（WP-E commit 前）：` M docs/agents/goal-template.md`、`?? .planning/local-gate-green-202612/{PR_BODY.md,EVIDENCE.md,REVIEW_LOG.md,BASELINE.md…}`（规划档案随最后提交入库）。

## OUT_OF_SCOPE（范围外发现）

| 级别 | 发现 | 现状 |
| --- | --- | --- |
| P3 | `check_translation_freshness.py` 的 `find_lupdate()` 对 `$LUPDATE` 不做存在性检查即返回，指向不存在路径时 `subprocess` 抛 `FileNotFoundError`，`gate()` 只捕 `(RuntimeError, TimeoutExpired)` → python 以 exit 1 + traceback 退出，违背其自身"环境错误 = exit 2"契约。WP-A 自测因此改用其文档化的"坏 $LUPDATE wrapper（#2179）"情形制造 exit 2。文件不在 Write scope，未改。 | 已记录，未修改 |
| 信息 | `src/operators/framework/model_catalog.cpp:1558-1561` 存在第二份词表 `eoTaskVocabulary()`（8 项、下划线风格）——模型目录命名空间，与 `kKnownTaskFamilies` 互不校验；解释了下划线族名（change_detection 等）的来源。 | 背景记录 |
| 信息 | 完成门禁 5 的正则 `algorithm_meta|descriptor|capability` 匹配 10 个测试二进制，冷树上 6 个以 `_NOT_BUILT` 记失败（与成因④同类缺口，但属验收命令而非门禁默认配置）。本 track 已全部构建验证。 | 背景记录 |
| 信息 | 门禁 node 步在 lifecycle 失败时 summary 会出现两行 `node`（`fail node` 被调用两次的历史行为）；修复后常规路径（skip/单次失败）不再双行，仅在主套件与 lifecycle 同时失败时出现。属展示层瑕疵，超出 Write scope 三项授权，未改。 | 已记录，未修改 |
| 信息 | `ctest -R 'algorithm_meta|descriptor|capability'` 之外的 words 步硬编码目录（D-11）与 `<cmd> --help` 到达命令族的待裁决策（#2878 遗留）均维持原状。 | 不变 |
| 信息 | `data/benchmarks/spatial_scientist_tasks.json` 含 `"task": "building extraction"`（带空格，不在词表）——benchmark 夹具，不进 `AlgorithmDescriptorValidator` 校验路径；若未来 benchmark 任务流入校验器需留意（审查 #2）。 | 已记录，无需修复 |
