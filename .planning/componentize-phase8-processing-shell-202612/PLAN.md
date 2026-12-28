# PLAN — componentize-phase8-processing-shell-202612

映射 GOAL 的 Phase 0–7 / WP A–E。每阶段完成后 commit（runbook 步骤 3/4）。状态为收尾时的终态。

## Phase 0 — 基线 ✅
- [x] fetch + origin/master 复核（`12906c22f`，0 新提交）
- [x] gh 登录态 + 开放 PR 文件级比对（启动时 #3003 / #3002 → D-01；收尾时 13 个 → D-13）
- [x] Phase 6 体例读取（check_phase6_heavy_domains.py + src/geospatial/CMakeLists.txt 模板 + PR #3000 正文）
- [x] 两个待拆文件现状 + 外部链接面 + 子域取证 → BASELINE.md（子代理 #1 独立复算命中，两处修正）
- [x] 裁剪配置表 → BASELINE.md §6
- [x] GOAL.md 逐字 + .gitignore 白名单
- [x] 基线 full 构建 → **pre-existing-full-break**（`libqgis_gui.so` 链接，D-10）

## Phase 1 — WP A：门禁脚本先行 ✅
- [x] `scripts/dev/check_phase8_processing_shell.py`；基线上 exit 1（`tus=0 duplicates=0 missing=21`）
- [x] `tests/components/test_phase8_assembly.cpp` + 注册

## Phase 2 — WP B：拆 sicnu_processing ✅
- [x] 10 个 `rs_processing_*` OBJECT；父库零直接 `.cpp`、`AUTOMOC OFF`（RV-B1）
- [x] `domain_processing` 登记；`cmake/modules.json` processing 模块 `targets`
- [x] `libsicnu_processing.so` 与 SHARED 消费者 `libsicnu_operators.so` 链接成功（full + 两个裁剪配置）
- [x] D-17：helper 补 `sicnu_processing_EXPORTS` + OpenCV SYSTEM include

## Phase 3 — WP C：拆主壳 ✅
- [x] 11 个 `rs_app_shell_*` OBJECT；父库仅 `.qrc`×2、`AUTOMOC OFF`
- [x] `domain_app_shell` 登记；`cmake/modules.json` app_shell 模块 `targets`
- [x] D-17：条件链接/宏经 `SICNU_RS_APP_SHELL_SUBTARGETS` 对全部子目标生效
- [x] 首次真编译（本地合入 #3003 态）：248 源对象零失败，归档与 exe 链接成功

## Phase 4 — WP D：裁剪配置本机验证 ✅
- [x] `headless_science`、`raster_only` 各 configure exit 0；域切片构建 exit 0（HEAD `a4c523573d` 上重验：2097/2097 与 1988/1988 步，数字见 EVIDENCE §P4）
- [x] gui 切片被 master 既有墙阻断 → `pre-existing-cropped-break`
- [x] 装配冒烟 2/2

## Phase 5 — WP E：门禁转绿 + 文档 ✅
- [x] Phase 8 门禁 exit 0（裸 + `--build`）；phase3–7 / domain_targets / module_includes 复跑 exit 0
- [x] `modules.py check` delta=0；`test_build_wiring_drift` 基线与分支同为 85/81/4（D-16 披露）
- [x] `scripts/dev/README.md` 一行、`module-map.md` 再生成、`repo-layout.md` Modules 一节

## Phase 6 — 交叉复核 ✅
- [x] #1 基线审计复算；#2 对抗审查（P0 ×1、P1 ×1、P2 ×3 全修）；#3 Standards/Gate 核验（P1 ×1、P2 ×3 全修）
- [x] 主代理收尾自证 RV-4（P0 ×1、P1 ×1、P3 ×1 全修）→ REVIEW_LOG.md

## Phase 7 — 修复 + 收尾 + PR
- [x] 收尾完整构建（本地合入 #3003，三次调用同一构建目录，`merge --abort` 还原断言成立）
- [x] local-gate：master 现状 exit 1（既有两项）；合入态仅 translations 为红（D-15）
- [x] 存在性断言两条命令输出为空；diff 断言为空
- [x] 临时裁剪构建目录、基线探针 worktree、临时 ref 清理
- [ ] `git fetch origin && git rebase origin/master` → `git push` → `gh pr create`（不 merge、不读检查）

## 未尽事项（如实）

| 项 | 状态 |
|---|---|
| GOAL gate 4 / 8 的字面要求（`modules.py check`、`module_registry`、`local-gate --fast` 退出码 0） | 因 pre-existing 红不可达，已在 PR_BODY 顶部披露 7 项并给出 delta=0 证据 |
| master 现状下的完整构建 | 被既有墙 #1 / #2 阻断；本 PR 自身的拆分已在合入 #3003 的状态下完整验证 |
| `test_build_wiring_drift` 规则 11 的 +51 offender | 假阳性（oracle 不追踪 `$<TARGET_OBJECTS:>`），受影响目标已实际链接并运行；oracle 修复不在写入范围 |
