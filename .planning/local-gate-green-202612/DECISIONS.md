# DECISIONS — local-gate-green-202612

无人值守模式：每条被采纳的决策在此记录（选项 + 取默认），不向用户提问。

## D-1 · 开发预设名：`linux-dev`（非 GOAL 字面的 `build-dev`）

GOAL「Build entry」写 "development preset `build-dev`"，Completion gate 5 写 `build-dev/src/cli/sicnu_geo_rs_cli`。仓库 `CMakePresets.json` 实际配置预设集：`base, linux-dev, win-dev, dev-default, offline-lab, ci-fast, ci-full, sanitizer-debug, release-package`——**不存在 `build-dev`**；门禁脚本自身硬编码 `PRESET="linux-dev"`（`scripts/local-gate.sh:90`），AGENTS.md §2 也规定 `linux-dev`。取默认：**一切构建/测试/产物路径用 `linux-dev`**（构建目录 `.build/linux-dev`，CLI 二进制 `.build/linux-dev/src/cli/sicnu_geo_rs_cli`）。GOAL 的 `build-dev` 按同一实体的笔误处理。

## D-2 · `git check-ignore -v` 的判定口径

runbook 第 2 步要求 `git check-ignore -v .planning/local-gate-green-202612/GOAL.md` "无输出（exit 1）"。实测：白名单模式在位时，`-v` 会**打印取反模式行**（`!.planning/local-gate-green-202612/*.md`）且 exit 0——这是 `-v` 显示"命中的是哪条规则"的行为，此时命中恰是白名单（= 不忽略）。与既有 track 目录（`foundation-derived-data-resync-202612/GOAL.md`，已提交）对照：`-v` 无输出 exit 1、普通形式 exit 1。两者普通形式（无 `-v`）行为完全一致：无输出、exit 1 = 未被忽略。取默认：**以普通 `git check-ignore`（exit 1、无输出）为判定口径**，白名单三行模式与 `.planning/lab-spec-data-driven/` 条目逐字同构；`-v` 输出取反行视为白名单生效的证据而非失败。

## D-3 · 开放 PR 实况与 GOAL 基线的偏差

GOAL 基线记 "open PRs 1（#2882，22 文件）"。Phase 0 实测（`gh pr list --state open`）：
- #2882（`master-test-burndown`）文件清单已增长到 **27 个**（GOAL 已注明"仍在更新"）；
- 新出现 **#2883**（`foundation-fast-suite-green-202612c` → master，54 个文件）。

文件级比对结论（两者清单逐项过）：与本 track Write scope **实质文件零交集**；共享面仅 `.gitignore`（两者都追加过白名单块）与 `tests/CMakeLists.txt`（两者都追加测试注册）。与 Mission ≥ 50% 覆盖的停止条件相距甚远 → 继续。翻译 defer 规则的适用面以 #2882 清单为准逐条核对（见 D-5）。

## D-4 · GOAL 的词表 grep 提示模式失效，按实际键重新盘点

GOAL Phase 0 第 6 条建议 `git grep -h -o '"taskFamily": *"[^"]*"'` 清点族名全集——该模式在仓库命中 0 条：sidecar JSON 用的键是 **`"task"`**（`algorithm_descriptor.cpp:277` 序列化 `root["task"] = taskFamily`、`:364` 反序列化 `meta.taskFamily = val["task"].asString()`），算子声明用 `meta["task"] = "..."`（`src/operators/**`）。取默认：**盘点以三处实际载体为准**——① 算子 C++ 字面量 `meta["task"] = "..."`（51 处、29 种族名，`src/operators/`）；② sidecar `data/processing/algorithm_meta/*.json` 的 `"task"` 键（59 文件、31 种族名）；③ 运行时真值以构建后的 `--export-catalog` 校验错误输出为准（BASELINE.md 记录）。BASELINE 同时记录 GOAL 原模式命中 0 的事实。

## D-5 · `deferred-owned-by-2882` 规则绑定为零条，17 条全部补译

Autonomy default 2 规定：未翻译源串属于 #2882 正在改动的文件 → 让位。Phase 0 把 17 条逐条映射到源文件（`git grep -l --fixed-strings`）：`src/app/dialogs/data_doctor_dialog.cpp`、`src/processing/providers/qgis_algorithms/.../native_clip_raster.h`、`.../raster_resample.cpp`、`.../native_clip.h`、`src/processing/providers/generic_cli/provider.cpp`、`src/processing/providers/gdal_tools/algorithms/gdaltransform.cpp`、`src/app/obia/rs_obia_main_window.cpp`、`src/app/widgets/spectral_profile_widget.cpp`、`src/agent/runtime/native_conversation_runtime.cpp`、`src/app/session/recovery_dialog.cpp`——**无一在 #2882 的 27 文件清单内**（该清单见 BASELINE.md OWNED_BY_OPEN_PR）。故 defer 集为空，17 条全部补译；Completion gate 4 括号里的例外条款 vacuously 满足，PR_BODY 的 deferred 表如实写"无（逐条核对记录在 BASELINE.md）"。这同时避免了"deferred 条目以 unfinished 形态留在 .ts 导致 tolerance 必须非零"的整类问题。

## D-6 · `change-detection` 为规范写法、`change_detection` 为别名

Autonomy default 1："取两者中在仓库里出现次数多的为规范写法"。盘点（任务族名这一命名空间内，**不含**算子 ID `rs:change_detection`——那是另一命名空间，其 21 处引用不参与族名拼法计数）：作为 taskFamily 值，`change-detection` = 3（算子字面量 ×2：`rs_change_detection_operator.cpp:132`、`rs_change_primitives.cpp:680`；sidecar ×1），`change_detection` = 1（`rs_model_task_operators.cpp:548`）。多数派 + sidecar（`data/**` 本 track 只读、不可改写）与词表现值都用连字符 → **规范 = `change-detection`，别名 = `change_detection`**（校验器内归一映射，`src/operators/` 不在 Write scope、一字不动）。

> **口径附注（审查 #2）**：代码注释与 D-14 采用统一可复现口径（`data/`+`src/` 的 task 值出现次数）：change 对 7:3、raster 对 14:1；本条最初引用的分层计数（含 capability/ 副本）方向一致，仅口径不同。

## D-7 · `solar_terrain`、`landform_classification` 照原样纳入词表

两个族名带下划线但无连字符孪生体，不属"拼写错误"（Autonomy default 2 的例子是 `clsasification` 这类错拼）；描述符与 sidecar 实际用词如此，且 `src/operators/` 不可改 → 按实际用词纳入词表。

## D-8 · lifecycle 前置判定的边界

skip 条件收紧为：`SICNU_TEST_PI_NODE_MODULES` **未定义、空串、或非绝对路径**（与现断言 `assert.ok(nodeModules && path.isAbsolute(nodeModules))` 的失败面一致，只是从 assert 改为 skip）。变量已设但指向不存在的目录 → **照常运行、让其自然失败**（前置声明了但不成立 = 真实失败，不得伪装成 skip——这是 GOAL 对抗审查关注点"前置判定过宽"的直接对策）。skip 输出含变量名 `SICNU_TEST_PI_NODE_MODULES` 与备齐说明。

## D-9 · 门禁 translations 步的 not-executed 判定

`check_translation_freshness.py` exit 2 = 环境错误（lupdate 缺失、输入不可读）→ 门禁记 `notexec translations`（not-executed，不改退出码）；exit 1 = 真实门禁失败 → `fail translations`；exit 0 → PASS。门禁步自身先探测工具（与 node 步 `command -v` 风格一致：`command -v lupdate` 或 `/usr/lib/qt6/bin/lupdate{,-qt6}` 任一在位），缺工具直接 notexec，不再启动子进程。自测里用 `LUPDATE=/nonexistent`（`find_lupdate` 首选 `$LUPDATE`）模拟"工具缺失"路径，不依赖真实缺工具的宿主。

> **审查 #2 P2 后修订**：门禁步内的工具预检被**删除**——预检候选清单缺 `$LUPDATE` 分支，与 checker 解析顺序不一致，构成第二份会漂移的清单。exit 2 → notexec 成为"工具不可用"的唯一机制（checker 的 `find_lupdate()` 是工具检测唯一权威）。自测的坏-wrapper 情形（exit 2）与 python3-缺失情形（门禁自带 notexec）继续锁定该契约。

## D-10 · `--strict` 的语义

`--strict` 只影响 **not-executed** 状态：摘要里有任何 not-executed 步 → 退出码非 0（FAIL 语义不变）。`--skip`（操作者显式跳过）不受 `--strict` 影响——两者是不同的机制，GOAL 原文只要求"not-executed 也计为失败"。

## D-11 · words 步的规划目录硬编码保持不动

`local-gate.sh:265` 硬编码检查 `.planning/run-history-cross-project-and-bridge-sync-202612`（门禁诞生 track 的目录，master 上存在）。改成通用化（如扫描全部 `.planning/*/`）超出 Write scope 的"仅三项修改"授权 → 不动。本 worktree 该目录存在且 0 命中，words 步照常 PASS。

## D-12 · 门禁自测的落点与形态

`tests/test_local_gate_semantics.sh` 为纯 shell 脚本（bash），直接以不同参数/夹具目录调用真实 `scripts/local-gate.sh`（`--fast`、`--tests '不存在'`、`--skip`、`LUPDATE=/nonexistent`、`--strict`），断言退出码与输出标记。注册方式沿用 `tests/CMakeLists.txt:19561` 的 `add_test(NAME ... COMMAND sh ...)` 先例，`LABELS FAST` + `TIMEOUT 600`。自测通过 `--repo-root` 参数或 git worktree 复制最小夹具，不在仓库内写临时文件。

## D-13 · 门禁默认构建目标列表追加 `test_cli_history_dispatch`（成因④，Write scope 的一处扩张）

冷 worktree 基线复跑发现第 4 个成因：门禁默认测试正则（`DEFAULT_TESTS` 含 `cli_history`）匹配 `test_cli_history_dispatch`（`tests/CMakeLists.txt:24811`），但默认构建目标列表（`scripts/local-gate.sh:127`）不含该目标；`catch_discover_tests(DISCOVERY_MODE PRE_TEST)` 对缺失二进制注册 `<exe>_NOT_BUILT` 占位测试并记失败 → 冷检出上 ctest 必红。前序 track 未暴露是因为其构建目录为暖目录（历史上全量构建过）。GOAL 的 Write scope 对 `local-gate.sh` 只列了三项修改（node 步 / translations 步 / `--strict`），但 Mission 与 Completion gate 1 要求"干净的 origin/master 检出上退出码 0，且不依赖 --skip"——两者冲突时 Mission 是 track 的唯一目标（GOAL 原文："本 track 的目标只有一个"）。取默认：在默认目标列表末尾追加 `test_cli_history_dispatch` 一项（其依赖 sicnu_geo_rs_cli、cli_history_export_fixture 已在列表内，增量成本 ≈ 0），并在 DECISIONS 记录这是对"仅"字清单的一处经论证的扩张。备选项（把该测试从默认正则排除 = 缩小覆盖面；把 `_NOT_BUILT` 占位改记 not-executed = 掩盖配置缺陷）均更差，弃。

## D-14 · raster 拼写对：规范 `raster_cleanup`，别名 `raster-cleanup`（统一"多数派"规则）

运行时确证发现第二组拼写孪生：`raster_cleanup` ×28（顶层 sidecar 14 + capability 7 + 运行时被拒描述符 7）vs `raster-cleanup` ×1（toolbox/otb-multivariate-alteration-detector.json）。GOAL 对 raster 对未点名，取默认：把 GOAL 对 change 对的规则（"取仓库里出现次数多的为规范写法，另一种登记为别名"）**统一应用**——规范 `raster_cleanup`（成员），别名 `raster-cleanup`。与 D-6（change 对：`change-detection` ×10 vs `change_detection` ×4 → 规范连字符）同一规则、各自结论。别名机制在校验器内实现（小写化后归一映射，仅两键），`data/**`、`src/operators/**` 一字不改。备选（连字符一致性优先，`raster-cleanup` 为规范）被弃：它违反对未被 GOAL 点名的对也按多数派规则的统一性，且该写法仅 1 处。

## D-15 · 词表扩容的成员集合 = 运行时被拒集合 ∪ sidecar 实际用词集合

成员新增 42：① 运行时 `--export-catalog` 实测被拒的 22 种（23 减去走别名的 `change_detection`）——这是 Mission（exit 6 → 0）的硬需求；② sidecar 实际使用而词表外、运行时未验证的 20 种（conversion inspection texture-analysis mosaic interpolation feature-extraction band-math tiling terrain-analysis reprojection raster-algebra pansharpening overview-building metadata-editing index-building filtering distance-analysis data-management coordinate-conversion atmospheric-correction）——GOAL 原文"纳入描述符与 sidecar 实际使用的族名"。②当前不被校验器触达，属 GOAL 明文要求而非 YAGNI 违例（校验器是封闭词表的唯一持有者，纳入后未来 provider 注册这些描述符时不再复发）。现词表 26 项**只增不删**（删除未被授权，且 `temporal`/`spectral` 等项被别的调用面引用风险未知）。总计 68 成员 + 2 别名。

## D-16 · 行为级词表用例落在 `tests/test_descriptor_outputs.cpp`（Write scope 的一处经论证扩张）

GOAL Write scope 未枚举该文件，但 GOAL Skills 表对 Phase 4 明确要求 TDD："词表对齐先写'合法族名被拒'的失败用例"。备选落点与取舍：① `test_processing_swarm_w4_46.cpp` 有 validator 相关用例但全是源码文本断言（requireSourceContains），加行为用例需新增描述符构造与校验器链接，与其文件定位不符；② 新建专用测试文件——违反"最小改动"；③ `test_descriptor_outputs.cpp` 已构建真实 AlgorithmDescriptor（含 `AlgorithmDescriptorBuilder`）并链接 processing 框架，加一个最小描述符探针（id + taskFamily）零新增依赖。取 ③。红相实测：修改前 canonical/alias 两节 FAILED（test_descriptor_outputs.cpp:169/175），修改后 Passed。

## D-17 · #2882 文件清单二次漂移的复核（defer 与交集声明再确认）

Phase 6 期间（审查 #3）发现 #2882 清单从 27 文件缩至 11 文件（去掉 `cli_commands.cpp`、`benchmark_runner.cpp`、`output_export.cpp`、`qgswmsprovider.cpp`、`tests/CMakeLists.txt` 等，新增 `rs_classifier_kmeans.cpp`、`output_crypto.cpp`、两个 fixture 等）。取默认：以**审查时点的当前清单**重验两个结论——① 17 条未翻译串所在 10 文件零命中（defer 集仍为空，D-5 维持）；② 本 track diff 与 #2882 的字面交集 = {`.gitignore` }（双方按 runbook 各自追加的白名单块，不同区块、rebase 无冲突）。PR_BODY 的表述据此从"无交集"改为"实质无交集（共享面 `.gitignore` 为不同区块）"。
