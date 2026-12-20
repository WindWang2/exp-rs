产物管理四期（GOAL 05 续）：归档产物可读 · 导出即转换 · STAC Item 发布 · 血缘图视图。

继承三期（#2644）的归档/恢复/下载中心地基，把「产物生命周期」补到最后三个缺口：
归档之后仍读得到、交付时格式即所需格式、成果能以 STAC 标准对外发布、血缘能被
看见。

## 未完成工作包

（无——五个工作包 A–E 全部落地；评审修复（Phase 7）全部闭环，REVIEW_LOG P0/P1
open = 0。）

## Summary

- **WP A · 归档产物可读**：`resources/read`（`exp-rs://outputs/{executionId}/{assetId}`）
  对已归档资产不再死答 RESOURCE_MISSING——活文件优先，缺失时经
  `sicnu.output-archive/1` 台账解析冷目录副本，**先验证后读取**（包含性 + 末组件
  非符号链接 + 冷批清单 size/sha256 证明）；>8 MiB manifest 文档附 `"archived":
  true`。`asset:list_outputs` 投影 `archived` / `archived-missing` 状态；
  `asset:export` 同契约（未验证冷字节不出货，export 目的地同时拒绝归档原件的
  受治理目录）。`mcp_server.cpp` 零改动（resolver 钩子注入）。
- **WP B · 导出即转换**：`outputs export --format=native|cog|pngw|kmz` 与面板
  「导出」格式选择——复用既有内核（`makeCog` 按 dtype 选 preset /
  `translateRaster`），只认宿主注册的 GDAL 驱动（缺驱动菜单置灰/typed E-2）；
  manifest 增补 `format` / `derivedFrom` / `fromArchive`；逐条 `failed` 不中断
  （Partial）；发布失败清扫不泄漏孤儿；KMZ 非 Byte 源 typed 拒绝（量化披露）；
  无 CRS 拒 KMZ/world file；单文件 ≤ 2 GiB / ≤ 120 s 转换预算（watchdog 协作
  取消）。`cli_commands.cpp` 零改动。
- **WP C · STAC Item 发布**：Qt-free `sicnu::geo::publishRunAsStac`
  （`src/geospatial/stac/publish/`，ADR 0130 位址）——静态 STAC 1.0.0 目录
  `catalog.json + items/<id>.json + assets/<file>`，**href 一律相对所在文档**
  （Item 资产 `../assets/<file>`，Item REQUIRED `links` 注入）；bbox/datetime 走
  既有 `canonicalToStacItem`（#2162 WGS84 政策；completedAt 披露回退）；COG 结论
  挂资产属性 `sicnu:cog`；footprint 无法诚实陈述（无 CRS / 无 geotransform）的
  源 typed skip；≤ 500 items（E-2）；原子发布；`sicnu.stac-publish/1` 伴随
  manifest。CLI `outputs publish --execution=<id> --dest=<dir>`：目的地契约与
  archive 同口径（E-2 `PUBLISH_DEST_UNRESOLVABLE` /
  `PUBLISH_DEST_INSIDE_ASSET_ROOT`，overlap E-3）；归档记录经台账验证后发布冷
  副本。ADR 0214 + `docs/agent/output-stac-publish.md`。
- **WP D · 血缘图视图**：`LineageGraphWidget` + Dock `LineageTab`——
  输入 → 运行 → 产物 → 下游运行（governance mirror + provenance + lineage CTE），
  2,000 节点上限（同运行产物折叠 `+N more`，零槽位时截断披露），全部画笔出自
  QPalette（双主题由构造正确）；点击跳转落地：资产节点 → 产物面板选中该行，
  运行节点 → 选中该运行首行，Tab 自动抬起；重建走 250 ms 防抖（与
  `scheduleRefresh` 同契约），绘制按脏区裁剪。
- **WP E · 收尾**：knowledge-page 预算超限经上游修复复验 exit 0（D-0-5）；
  lupdate 重生成 + 新消息全量中文翻译；`#rsRibbonQat` 双主题容器规则补齐
  （master 漂移，parity 测试要求）；docs（cli/outputs、agent/mcp-resources、
  agent/output-stac-publish、ui-architecture §5.3、ADR 0214）与 CHANGELOG。
- **评审修复（Phase 7）**：2×P1 + 7×P2 fixed、P3 fixed/justified——STAC href
  基准与 links、点击跳转落地、转换孤儿清扫、有界冲突重命名、KMZ 量化预检、
  发布冷副本验证、publish 目的地对齐 archive 口径、转换预算、连接堆叠与防抖、
  台账路径 glob 候选、符号链接信任模型文档化、fold 预算、死代码清理、
  D-3-3/D-4-3 补录。另：诚实重编译暴露 7 个 framework-TU 测试目标的陈旧二进制
  （从未以当前源码链接）——补链 `Sicnu::Geospatial`（Qt-free，GDAL/curl/expat）
  并修复 archive 驱动与 lineage fixture 的两个潜在 flake。

49 files changed, +6673 / −178。8 commits（Phase 0 基线 → WP A/B/C/D → WP E →
评审修复 → 收尾 planning）。master 只读纪律、`cli_commands.cpp` / `mcp_server.cpp` / `pi/` /
`src/app/main_window_*` / `src/app/stac_client.*` / governance 只读面全部零差异。

## Verification（本地证据；ci=never——本 PR 不引用、不等待任何 CI）

全部命令在 `.build/linux-dev`（`cmake --preset linux-dev`，-j2 上限，
`QT_QPA_PLATFORM=offscreen`，ctest -j1），逐条退出码见
`.planning/outputs-phase4-publish-convert-202612/EVIDENCE.md`：

- **本四期新增**：`test_output_archived_read` · `test_output_export_convert` ·
  `test_stac_publish`（含归档冷副本验证 / href 相对解析 / footprint typed skip /
  KMZ 量化拒绝 / 名称消毒）· `test_lineage_graph`（四类节点装配 / 折叠上限 /
  点击穿透 / 2000 节点布局 <1s）· `cli_outputs_publish`（Python 驱动真实 CLI）·
  `test_results_panel`（点击跳转 focus 断言）—— **100%**（受影响 C++ 家族
  113/113；cli 家族 5/5 连跑 5 次）。
- **gate-6 回归电池 ×2**：`test_output_catalog|test_asset_output_tools|
  test_mcp_resources|test_results_panel|cli_outputs|test_output_retention` +
  本四期四目标 → **100% / 118，两遍**（诚实重编译后的二进制）。
- **gate-5**：`node --test pi/test/scientific_workflow_compiler_11.test.mjs` →
  exit 0（三期超限项，上游已修，D-0-5）。
- **gate-7**：`check_translation_freshness.py` → PASS（unfinished=0, new=0）；
  `test_theme_selector_parity` → 100% / 4。
- **gate-9 / gate-10**：REVIEW_LOG P0/P1 open 计数 = 0；GOAL 全文不可判定
  词命中 = 0。
- **存在性断言（runbook 第 6 步，终 HEAD 复跑）**：两条命令输出均为空 → PASS。
- read-only 零差异核验：`git diff origin/master -- src/cli/cli_commands.cpp`
  为空；`src/agent/mcp_server.cpp`、`pi/`、`src/app/`、`src/geospatial/cog|
  convert|products`、`src/data/governance` 零差异。

## Cross-review

三份只读子代理评审（Phase 6，报告全文与逐条处置见
`.planning/.../REVIEW_LOG.md`）：

1. **基线审计复核**（三期 OUT_OF_SCOPE 闭环、归档记录结构、STAC/COG 接口、
   开放 PR 重叠）：无 P0/P1；3×P3 → 全部 fixed（OUT_OF_SCOPE 落位、deviations
   台账补行、台账双推导边界以 glob 候选 + docs 记录）。
2. **对抗审查**（路径穿越/符号链接、转换失败部分产物、KMZ/PNG 坐标与 NoData、
   STAC href 注入与 bbox、血缘图大数据量）：无 P0/P1；6×P2 + 6×P3 → P2 全部
   fixed（孤儿清扫、冲突重命名、KMZ 量化预检、冷副本验证、footprint skip、
   重建防抖），P3 fixed 5 / justified 1（符号链接信任模型文档化）。
3. **Standards/Spec 审查**（AGENTS.md 四准则、workspace_containment、STAC
   1.0.0 必填字段、MCP 规范一致性、Completion gate 预核验）：2×P1（href 基准、
   点击跳转未落地）+ 5×P2 + 4×P3 → **全部 fixed**；四准则/surgical/read-only
   纪律 PASS。

终态：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` = **0**；每条 P2/P3
均有 fixed 或 justified 结论。

## OUT_OF_SCOPE（记录）

三期 PR_BODY 所列四项，本四期处置：

- ① **导出加密**（仓库无加密原语）→ 继续列为后续（本 track 亦不动；导出面只
  增加格式转换，不引入加密原语）。
- ② **MCP 多会话/网络传输的真实落地** → 继续列为后续（三期已留会话键缝隙；本
  track 的归档读取走既有 stdio 面，不引入新传输）。
- ③ **knowledge-page 预算超限**（`scientific_workflow_compiler_11.test.mjs`，
  master 预先存在）→ **上游已修**（D-0-5）；本 track 复验 `node --test` exit 0。
- ④ **已归档资产 `resources/read` 语义** → **本四期 WP A 闭环**（验证后冷副本
  读取 + archived 投影 + docs 记录）。

本四期新记录：宿主 GDAL 3.13.4 无 LIBKML（KMLSUPEROVERLAY 承担 KMZ）；转换
预算超限走 typed 失败 + Native 导出兜底，不做分块转换。以上均为设计边界记录，
非遗留缺陷。
