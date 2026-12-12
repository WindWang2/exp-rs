# feat: Data Doctor 批量体检与 CLI、可观测导出与告警、STAC 批量 COG 校验、prompts 参数 schema

## 未完成工作包

(无 — A/B/C/D/E 五个工作包全部交付;Phase 7 三份独立审查的 20 项发现已在 Phase 8 全部闭环,P0/P1 = 0)

## 摘要

五个"内核已有、产品面缺失"的一期 surfaces(#2253)在二期补齐批量、导出、CLI 与参数契约面。全部为追加式,一期回归 47/47 全绿。

| WP | 交付 | 关键验证(offscreen,本地) |
| --- | --- | --- |
| A | `runBatchConcurrent`(并发 ≤ 2、输入序、与顺序版逐字同语义;R2-4 相位内检查点)+ `sicnu.doctor-report/1` 渲染(JSON + 全转义 HTML)+ `sicnu.doctor-audit/1` 修复审计 | `ctest -R test_data_doctor_batch -j1` 12/12;面板套件 6/6 |
| B | CLI `data-doctor run <path…> [--timeout]` / `report <in> --format html\|json --out`;ADR 0211 退出码;`docs/cli/data-doctor.md` | `ctest -R cli_data_doctor` 1/1(19 检查);`cli_commands.cpp` 仅 +6 行(≤15) |
| C | Qt-free `observability_export`(CSV/JSON,最近 N ≤ 10,000;阈值纯函数,默认 90% / 5 条 60 s,键 `preferences/observability/*`)+ 面板导出/状态栏告警 | `ctest -R test_observability_export` 7/7;面板禁词扫描 0;套件 6/6 |
| D | add-only `validateCogBatch`(并发 ≤ 4、单资产 20 s 墙钟 → `unreachable`,R2-3 欠账闭环)+ 整页/整 Item 动作、进度、取消、`cog_batch` JSON 导出 | `ctest -R test_stac_cog_batch` 7/7(loopback 夹具);一期 `test_stac_cog_validation` 7/7 |
| E | `prompts/list` 参数 `schema`({type:string} + x-sicnu-slot-kind)与 `descriptionLocale {en, zh}`;`prompts/get` 返回 `arguments[]`;桥接描述段 | `ctest -R test_mcp_prompts_schema` 4/4;`node --test pi/test/prompts_bridge.test.mjs` exit 0 |

组合回归(gate 6):`ctest -R 'test_data_doctor|test_runtime_observability|test_stac_cog|test_mcp_prompts' -j1` → **47/47 = 100%**。翻译新鲜度门 PASS;`test_theme_selector_parity` 4/4。

## 与开放 PR 的重叠声明

- **#2265**(基线后新增,未合入)改写 `src/geospatial/cog/cog_remote.{h,cpp}` 内部与 `stac_browser_dialog.cpp` 的 `loadSelectedAsset`/`scheduleCogValidationForRow` 函数体;本 track 对这些区域零触碰(cog 仅新增 `cog_batch.*`;对话框仅追加成员与新函数),Mission 覆盖 ≈ 0%。rebase/merge 冲突时按 resolving-merge-conflicts 技能收敛。
- **#2262**(未合入)在 `recipe_catalog.cpp` 修 instantiateRecipe 输出布线(≈:789);本 track 只动 prompts 投影函数,不相交。
- `resources/translations/sicnu_zh_CN.ts` 与 #2262 均为追加 hunk;本 track 手工追加 21 条新串 + 5 条 master 基线即缺的 vendored src/core 译文(其译文目前只在 #2262 中——gate 7 全仓新鲜度门所迫,补齐后两边 rebase 时二选一保留即可),未运行 lupdate 全量再生。

## Review

三份独立审查(对抗 / Standards+gate 逐条 / 主代理内联)共 20 项发现,**P0/P1 = 0,P2×3 与 P3×14 全部 fixed,P3×3 justified**(明细与逐项处置见 `.planning/feature-platform-capabilities-phase2-202612/REVIEW_LOG.md` 三张表)。代表性条目:

- **fixed (P1)**:CLI exit 4 契约在 `--json` 模式不可达 — 现按 `cliIsInterrupted()` 统一判定,两种模式一致返回 4,已完成输入随报告 ride along;SIGINT 子进程测试(2000 个有效 TIFF 中途发信,断言 exit 4 + 部分报告)钉死契约。
- **fixed (P2)**:`data-doctor report` 对类型敌意外来 JSON 的 jsoncpp LogicError 未捕获会 abort → 现归入 exit 6 并有测试;三个全局旗标未剥离与文档不符 → `extractGlobalFlags` + 文档按实修正;两个批量内核/两个 pool 任务体的异常防护补齐(对齐 doctor 内核与 va_source 基准);GOAL 4 并发上限的叠加突破被启动门拒绝;新搜索后旧批量 verdict 不再覆盖新页。
- **justified (P3)**:`observabilityAlertRaised` 信号暂无消费者(产品形态单一,低成本接缝);5 条 master 基线缺译补齐(gate 7 全仓新鲜度门所迫,译文与开放 PR #2262 重叠,rebase 时二选一);zh 本地化数据面(101 配方均无 zh 字段,回退逻辑诚实)。

gate 10 条全部 PASS(最终复验:gate6 = 47/47;`cli_data_doctor` = 22 检查 100%;`test_observability_export` 7/7;`test_stac_cog_batch` 7/7;`test_mcp_prompts_schema` 4/4 + node 3/3;`test_data_doctor_batch` 12/12;面板禁词扫描 0;翻译新鲜度 PASS;`test_theme_selector_parity` 4/4;`cli_commands.cpp` +6 行)。
