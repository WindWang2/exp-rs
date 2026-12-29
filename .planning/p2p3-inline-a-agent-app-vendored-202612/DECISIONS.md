# DECISIONS — p2p3-inline-a-agent-app-vendored-202612

 autonomy=full：全部决策在此留痕，不向用户提问。

| # | 时间 | 决策 | 选项与理由 |
|---|---|---|---|
| D1 | P0 | 分支基点取当前 `origin/master` = `08653f39d8`，而非 GOAL 快照的 `8ef6a2daa` | #3019 已在 Phase 0 前合入（`gh pr list --state open` → `[]`）。GOAL 规定"off `origin/master`"，取最新可避免已知 rebase；39 个位置对该新 SHA 重新核对（子代理#1），漂移按符号名重定位。备选（按 8ef6a2daa 开分支）被否：#3019 已改 `tests/CMakeLists.txt`/`.gitignore`/`master-residuals.md` 三个本 track 必改文件，基于旧点必产生 rebase 冲突。 |
| D2 | P0 | vendored 修改标注：**仓库无既有约定**（`gh pr diff 3006` 全文无 `exp-rs` 前缀，注释为普通解释性文字，沿个别文件内既有 `ANTIGRAVITY:` 加固注释风格）→ 按 autonomy defaults 第 2 条，本 track 在 `src/core`、`src/gui` 每个改动块上方加 `// exp-rs <清单编号>: <一句话原因>`。**这是新增的标注方式**。 | 备选：不加标注（随 3006 先例）——被 GOAL gate 4 否（要求每个改动块有标注）；选 defaults 规定的显式标注。 |
| D3 | P0 | `OWNED_BY_OPEN_PR` 表为空（Phase 0 时点开放 PR = 0），无 deferred-owned-by 条目 | 实测输出：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`。 |
| D4 | P0 | 测试落点：新增三个测试可执行 `test_a1_w2` / `test_a2_w2` / `test_a3_w2`（各自可拆 `*_b` 等多个源），注册行照 tests/CMakeLists.txt 既有模板；分钟级用例 `LABELS SLOW` | 待子代理#1 报告注册模板后定稿链接库清单。 |
| D5 | R1 | `AG3-01-F05` 判 **fixed（本 track 补全）**：boundedFilter 已挡非串（4251cf9ca7），但显式空串经 scoreCandidate 的 `find("")` 仍全匹配 → 本 track 在 boundedFilter 跳过空白串（单一收口点，同治 tags/families） | 备选：改 scoreCandidate 循环加空串守卫——被否：两处调用点重复守卫不如源头过滤 |
| D6 | R2 | `AG3-02-F12` 判 **fixed**：schema（meta_protocol_tools "ANY-of"）与 host 层（AG3-02-F11 注释 "ANY-of modality list"）均定义 ANY-of，仅 catalog matcher 用 AND（allMatched）→ matcher 改 any-of，对齐两处既有契约；全仓无测试钉住旧 AND 语义 | 备选：改 schema 文本迁就实现——被否：host 注释 + schema 双重证据都指向 ANY-of |
| D7 | R3 | `AG3-02-F06` 修复方式：readDiscovery/spatialOutputsWrite 分支内对 `heavySpatialTool` 集合（raster_inspect/vector_inspect/geometric_registration/asset:export）走 QtConcurrent+QFutureWatcher，与 python-approval 快照同惯用法；调用方可见结果 JSON 不变。`spatial:geometric_registration` 实际不进该分支（走 dispatcher→TaskCenter，本不在 GUI 线程），保留在集合中作为审计答复文档 | 备选：全部 spatial 分支下放——被否：spectral 等工具经 resolveRasterPath 访问 QgsProject（GUI 线程状态），下放引入跨线程项目访问 |
| D8 | R4 | `UI3-02-F15` 修复方式：条目级收缩（丢最新通知/任务直到放得下）替代字节截断；片段按构造良构 | 备选：截断后修补括号——被否：崩溃处理器内做括号平衡是复杂度无收益；条目收缩天然良构 |
| D9 | R5 | `UI3-02-F13` 判 **needs-product-track**：读法 A = autosave 保持 GUI 线程同步（QgsProject::write 线程亲和，layer/provider 全在主线程，现状以一致性换停顿）；读法 B = 离线化（需 project-write 序列化器重构 + layer 线程亲和审计，超出清单条目"修复"粒度）。无法判定哪侧正确，两读法并存 | 备选：把 write 挪 QtConcurrent——被否：QgsProject/layer 非线程安全，会引入真数据竞争 |
| D10 | R6 | `UI3-03-F04` 判 **wontfix-with-reason**：`.planning/issues-sweep-20261206/ledgers/W4-23.jsonl` 记载该槽是**留待接线的集成缝**（拟在 main_window_view.cpp 接 canvas 点击，该文件不在本 track 写范围）；git grep 证据 = 仅 tests 调用。删除的收益（少 ~20 行死代码）小于风险（移除已记录的待接线缝 + W4-23 刚修的 class-row 守卫覆盖） | 备选：删除死槽并同步测试——被否：见上 |
| D11 | R6 | `UI3-03-F02` 修复方式：`m_requestEpoch` 由裸 atomic 改为 `shared_ptr<atomic>`，worker 按值捕获（epoch）后不再解引用 widget，消除 QPointer 检查后 widget 析构的 UAF 窗口；GUI 侧判定不变 | 备选：删除 worker 侧读——被否：改变 band 边界取消时机（行为可见） |
| D12 | R7 | vendored 标注落实：`// exp-rs VD-01-F01: ...` 于 feature.cpp 守卫上方；本 track 新增此标注方式（D2 的落实记录） |
| D13 | R9 | `VD-05-F03` 判 **already-fixed**：现 stub 每编辑路径恰一次 loadHtml（setUrl 内部加载、setHtml 不加载由 stub 补、setEvaluateExpressions 内部加载），指控与旧版相符；证据 = 当前源读 + 096194d98c（vendored shard #2858）|
| D14 | R7 | `VD-04-F02` 由 already-fixed **改判 fixed**：行为级钉住（INT_MIN 精度）在 HEAD 上复现 "nan"——前一批（test_core_swarm_w5_01）只钉了 long-long cast 域守卫，`-precision` 一元取负的 INT_MIN UB 与 `round(0)*inf=NaN` 路径仍在。修复：double 域取负 + 指数封顶 300（1.5@INT_MIN → "0"，有限可解析）；中等负精度（-2→"100"）语义不变 | 备选：按 already-fixed 记账（子代理读码结论）——被否：行为证据优先于读码结论，正是行为级钉的价值 |
