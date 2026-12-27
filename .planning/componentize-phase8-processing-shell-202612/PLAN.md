# PLAN — componentize-phase8-processing-shell-202612

映射 GOAL 的 Phase 0–7 / WP A–E。每阶段完成后 commit（runbook 步骤 3/4）。

## Phase 0 — 基线（进行中 → 首次 commit）
- [x] fetch + origin/master 复核（`12906c22f`，0 新提交）
- [x] gh 登录态 + 开放 PR 文件级比对（#3003/#3002 → DECISIONS D-01）
- [x] Phase 6 体例读取（check_phase6_heavy_domains.py + src/geospatial/CMakeLists.txt 模板 + PR #3000 正文）
- [x] 两个待拆文件现状 + 外部链接面 + 子域取证 → BASELINE.md
- [x] 裁剪配置表 → BASELINE.md §6
- [x] GOAL.md 逐字 + .gitignore 白名单
- [ ] 基线 full 构建（后台进行中，EVIDENCE §P0-BUILD）

## Phase 1 — WP A：门禁脚本先行（TDD：先红后绿）
1. `scripts/dev/check_phase8_processing_shell.py`：SPLIT_SPECS（processing 10 子目标 / shell 11 子目标）、PIC、隔离守卫标记、父库零直接 .cpp（processing 绝对零；shell 绝对零）、覆盖/去重/存在性（含 `${CMAKE_SOURCE_DIR}` 外部路径解析）、SicnuDomains 登记（含 `domain_processing`/`domain_app_shell`）、`--build` Ninja 图完整性。输出含 `tus=<n>`、`duplicates=0`、`missing=0`。
2. 基线上运行应红（未拆分）→ 记录红输出到 EVIDENCE（TDD 红证据）。
3. `tests/components/test_phase8_assembly.cpp` + 注册（可与 WP D 同步实现主体，注册与占位断言先行保证CTest 名单稳定）。

## Phase 2 — WP B：拆 sicnu_processing
1. `_sicnu_processing_configure_subtarget()` helper（src+当前目录 include、父库 usage requirements 复制、PIC、GUI-free FATAL 守卫、SICNU_SOURCE_DIR define、OpenCV/jsoncpp fallback）。
2. 10 个 `add_library(rs_processing_* OBJECT …)`；父库改 `add_library(sicnu_processing SHARED $<TARGET_OBJECTS:…>)`；链接行/install/属性逐字保留。
3. `cmake/SicnuDomains.cmake`：`domain_processing`。`cmake/modules.json`：processing 模块 targets 追加 10 子目标。
4. configure + 重建（增量）+ 门禁转绿（processing 部分）。

## Phase 3 — WP C：拆主壳
1. 11 个 `add_library(rs_app_shell_* OBJECT …)` + helper（include 集合 = 父库现值；AUTOMOC ON；GUI 链接守卫）；条件块逐字迁移（teaching/classify/python）。
2. 父库 = `$<TARGET_OBJECTS:…>` + 2 个 .qrc；链接行/include/属性逐字保留；split-drift guard 不动。
3. `SicnuDomains.cmake`：`domain_app_shell`。`modules.json`：app_shell 模块 targets 追加。
4. configure + 重建 + `ctest -R 'test_phase8_assembly|test_shell_component_bootstrap'`。

## Phase 4 — WP D：裁剪配置本机验证
- profile 选取：`headless_science`、`raster_only`（GOAL 点名的两个非 full 取值）。
- 每个：独立 configure（D-04 命令）→ `cmake --build <dir> --target <该配置声称的 domain_*>` -j2 → 产物清点（build.ninja 目标数 / 关键 .so/.a 清单）→ EVIDENCE。
- `full` 的 domain_* 构建以基线完整构建 + 收尾完整构建覆盖。
- 装配冒烟（test_phase8_assembly）在 full 下跑通；裁剪下不构建测试（GOAL 硬约束）。

## Phase 5 — WP E：门禁转绿 + 文档
- Phase 8 门禁 exit 0（裸 + `--build .build/linux-dev`）。
- 复跑全部既有门禁：check_phase3/4/5/6/7、check_domain_targets、check_module_includes、check_includes（参数与摘要粘 EVIDENCE）；modules.py check delta=0 记录。
- `ctest -R '^module_registry$' -j1`。
- 文档：scripts/dev/README.md 一行、module-map.md 再生成、repo-layout.md Modules 一节。
- 收尾完整构建（第二次也是最后一次 full build）+ `local-gate.sh --fast`。

## Phase 6 — 交叉复核（3 只读子代理）
- #1 基线审计复核（源分布/链接面复算）；#2 对抗审查（PIC/moc/qrc/裁剪断裂/符号导出）；#3 Standards+Completion gate 核验。失败则主代理内联补审。→ REVIEW_LOG.md

## Phase 7 — 修复 + rebase + PR
- P0/P1 清零；存在性断言；`local-gate.sh --fast` exit 0；删裁剪临时目录；rebase origin/master；push；`gh pr create`（标题 GOAL 指定）；不 merge、不读检查。
