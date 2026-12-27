# REVIEW_LOG — componentize-phase8-processing-shell-202612

三份独立只读审查的发现与处置。判定级别：P0（阻断合入）/ P1（必须修或有书面豁免）/ P2 / P3。

| # | 审查人 | 职责 | 级别 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|---|
| RV-1 | 只读子代理 #1（Phase 0 基线审计，提前并行执行） | 独立复算两个文件的源分布与外部链接面 | — | 复算结论：sicnu_processing 260 / sicnu_geo_rs_shell 240 主块 + 13 条件源，分布与本 track 普查逐项一致，零重复；Sicnu::processing 0 命中；task_center 实取 12 个 framework .cpp（BASELINE 原记 11，已修正）；外部链接面 15 文件提及 / 13 文件实际链接（BASELINE 已修正）；OpenCV 守卫 / WINDOWS_EXPORT / install 三处存在性确认；modules.py check 当前中间态仍 108 problems（delta=0 初步成立） | BASELINE.md 两处修正 | closed (fixed) |
| RV-3 | 只读子代理 #3（Standards/Spec 审查） | AGENTS.md 四准则 + Phase 0–7 门禁一致性 + Completion gate 逐条 | **P1 ×1，P2 ×3** | 四准则全 PASS；提交面恰为授权清单（.github 与 src/**/*.cpp|h diff 均空）；6/8 既有门禁 rc=0，两个 rc=1 均基线即红且 delta=0。发现：**P1** — check_includes.py / check_module_includes --build 的 pre-existing 红未按 D-03 同机制披露（→ D-11 已补，PR_BODY 顶部披露扩为三个 pre-existing 红）；P2-1 — R-PRE-2 状态过期（→ 已更新 closed）；P2-2 — PR_BODY 占位符与勾选不一致（→ Phase 7 终稿统一回填）；P2-3 — D-02/D-05 teaching 条件性表述与 master 事实不符（→ D-12 已更正） | 4 项全部处置（P1 文档修复、P2 三项修复/入档） | closed (fixed) |
| RV-2 | 只读子代理 #2（对抗审查） | 符号导出/链接顺序、moc 孤儿规则、重复携带、裁剪断裂、条件源迁移、链接接口兼容（6 项逐字节 diff） | **P0 ×1，P1 ×1，P2 ×3** | **P0-1**：`SICNU_HAS_CLASSIFY/OBIA=1` 编译定义滞留零源父库，消费 TU（main_window_menus/view/workbench）已迁 core → OpenCV ml 可用的 configure 下分类/OBIA 接线被 `#ifdef` 静默编译掉（纯行为回归）。修：定义移入 `rs_app_shell_core`（同一条件块），父库惰性副本逐字保留。**P1-1**：`SICNU_EMBED_PYTHON=1` 只到 core/widgets，但 main_window.h 有 5 个受守卫成员声明、5 个非 core TU 包含之 → ON 时同类库双类布局（ODR）。修：定义经 foreach 传播至全部 11 个子目标（include/link 仍仅 core/widgets）。**P2-1**：门禁不扫 target_sources 块（正是 P0/P1 所在类）→ 已扩展 required_conditionals + SICNU_EMBED_PYTHON foreach 覆盖守卫。**P2-2**：teaching 注释失真 + 防御性 if(TARGET Sicnu::teaching) 丢失 → 注释更正 + 条件链接恢复。**P2-3**：7 个纯头条目（processing 5 + app 2）未随迁 → 已逐字恢复（已验证全部无 Q_OBJECT）。其余四项检查（符号导出/链接顺序、moc 孤儿、重复携带、裁剪断裂、链接接口兼容）全部 PASS（程序化 block diff 全 SAME） | 五项全修 + 门禁固化 + configure/ctest 复验（2/2） | closed (fixed) |
| （无待办） | | | | | | |

## 基线预注册（主代理自审，非子代理结论）

| # | 来源 | 级别 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| R-PRE-1 | Phase 0 | P1 (out of scope) | `modules.py check` 基线即红（108 problems，Phase 6/7 OBJECT 目标未登记 modules.json）；GOAL gate 4 的"退出码 0"按字面不可达 | D-03：不修（超两字段授权）；本 track delta=0；PR_BODY 顶部标注 | open（pre-existing） |
| R-PRE-2 | Phase 0 | P2 | open PR #3003 标题称 master 红（qgis_gui moc 多重定义）；以基线构建实测裁决 | **已复现**：基线完整构建在同一位置失败（EVIDENCE §P0-BUILD，`[3341/12131]` libqgis_gui.so 链接双重定义）→ pre-existing-full-break，处置见 D-10 | closed (pre-existing-full-break) |
| R-PRE-3 | Phase 3 预检 | P3 | 草稿曾遗漏 main_window_workbench.cpp / run_history 归组 / exe teaching+python 条件块 | 划分计数器 + 结构 diff 双重复核后全部修正 | fixed |
| RV-B1 | 主代理（WP B 构建自证发现） | P1 | 聚合父库 AUTOMOC ON 会扫描 `$<TARGET_OBJECTS:>` 引用的 OBJECT 库源 → 父库重复携带子目标的 moc（`QgisAlgorithmsProvider::qt_metacast/qt_metacall` 双重定义，`libsicnu_processing.so` 链接失败；实证：删除父库 autogen 残留后重编译仍复现，非陈旧产物问题） | 父库显式 `AUTOMOC OFF`（moc 随源归属子目标；与 #3003 修复 qgis_gui 的"Phase 7 孤儿规则"同类同解）；shell 父库同修（AUTOMOC ON→OFF，AUTORCC 不受影响） | fixed |
