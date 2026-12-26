# PLAN — foundation-derived-data-resync-202612

目标一句话：把 17 条（表 2 第 1–3、5–18 条，不含第 4 条 deferred-qgis-vendored）因"提交的派生数据落后于源"而变红的新鲜度门禁修绿；派生数据一律由生成器再生成后提交，不手改生成物；生成器有缺陷先写复现再修生成器；交付 `scripts/dev/check_derived_freshness.py` + `tests/test_derived_data_freshness.py` + `docs/development/derived-data.md`；PR 出口不合并。

## 工作包与执行顺序

| 顺序 | 包 | 内容 | 完成判据 |
| --- | --- | --- | --- |
| 1 | Phase 0 | 基线审计（本文档族落盘 + 上游复核 + 复现） | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE 首版入库 |
| 2 | WP-A | 生成器入口表定稿（子代理 #1 盘点 × 主代理复现输出交叉核对） | BASELINE.md §5 每类一行：源/生成器/确切命令/输出/测试名 |
| 3 | WP-B | 再生成五类：科学配方 → 能力元数据 → 契约快照 → 帮助页与 CLI 文档表 → 实验室文档（逐类：生成 → commit → 跑该类新鲜度测试） | 每类新鲜度测试转绿；再生成命令+退出码记 EVIDENCE.md |
| 4 | WP-C | 零散数据债：host 字段（typed 词表值）、Pi mission、i18n 审计对象名查找、X-UI-02 基线、Catch2 discovery probe | gate-2 五个测试全绿 |
| 5 | WP-D | `scripts/dev/check_derived_freshness.py`（--json/--only，空选择拒绝）+ `tests/test_derived_data_freshness.py` + `docs/development/derived-data.md` | gate-5/6 通过 |
| 6 | Phase 5 | 存在性断言 + `bash scripts/local-gate.sh --fast` | 退出码 0 |
| 7 | Phase 6 | 3 只读子代理审查（#2 对抗 / #3 Standards）→ REVIEW_LOG.md | P0/P1 = 0 |
| 8 | Phase 7 | 复核发现修复 + rebase + push + `gh pr create`（不合并、不读检查） | PR URL |

## 关键方法约束

- 每类派生物：先跑该类新鲜度测试拿"期望/实际"（失败文本通常自带再生成命令）→ 从生成器源码核实命令 → 再生成 → 立即重跑测试 → commit。
- 两次再生成逐字节一致才算确定（gate 4）；不确定 → 修生成器（先复现用例）。
- 再生成覆盖人工内容 → 停，改"生成器只写生成区"或标 `needs-manual-merge`。
- 构建：`cmake --build --preset linux-dev`（preset 钉死 -j2）；RSS > 70% 或 load > 1.5×16 核时降 -j1；每 60 s 记录 CPU/RSS。
- 测试一律 `ctest --preset linux-dev -R <family>`（preset 自带 offscreen + CTEST_PARALLEL_LEVEL=1）。

## 风险与预案

| 风险 | 预案 |
| --- | --- |
| 全量构建耗时（QGIS 级源树） | 逐 freshness 测试定位所需 target，先 `--target` 定向构建；总构建留到最后 local-gate 前 |
| 生成器输出非确定（时间戳/路径/排序） | 判定生成器缺陷：复现用例 → 修生成器使输出稳定 → 再生成 |
| docs/labs 或 help 参考页含人工段落被覆盖 | 停该类再生成 → 生成器只写生成区的最小改造 |
| QSS 对比度条目（表 4 #13）无写范围目标 | Phase 0 复现定性：可随派生数据修则修；否则记 OUT_OF_SCOPE 并在 PR_BODY 声明 |
| token 预算 | phase 超 1.5× 分配时向 EVIDENCE.md 追加预算行并继续；总耗尽 → runbook 第 7 步按已再生成类别出 PR |
