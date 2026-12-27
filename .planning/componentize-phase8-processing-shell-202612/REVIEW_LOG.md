# REVIEW_LOG — componentize-phase8-processing-shell-202612

三份独立只读审查的发现与处置。判定级别：P0（阻断合入）/ P1（必须修或有书面豁免）/ P2 / P3。

| # | 审查人 | 职责 | 级别 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|---|
| RV-1 | 只读子代理 #1（Phase 0 基线审计，提前并行执行） | 独立复算两个文件的源分布与外部链接面 | — | 复算结论：sicnu_processing 260 / sicnu_geo_rs_shell 240 主块 + 13 条件源，分布与本 track 普查逐项一致，零重复；Sicnu::processing 0 命中；task_center 实取 12 个 framework .cpp（BASELINE 原记 11，已修正）；外部链接面 15 文件提及 / 13 文件实际链接（BASELINE 已修正）；OpenCV 守卫 / WINDOWS_EXPORT / install 三处存在性确认；modules.py check 当前中间态仍 108 problems（delta=0 初步成立） | BASELINE.md 两处修正 | closed (fixed) |
| （待回填：#2 对抗审查、#3 Standards/Gate 核验） | | | | | | |

## 基线预注册（主代理自审，非子代理结论）

| # | 来源 | 级别 | 发现 | 处置 | 状态 |
|---|---|---|---|---|---|
| R-PRE-1 | Phase 0 | P1 (out of scope) | `modules.py check` 基线即红（108 problems，Phase 6/7 OBJECT 目标未登记 modules.json）；GOAL gate 4 的"退出码 0"按字面不可达 | D-03：不修（超两字段授权）；本 track delta=0；PR_BODY 顶部标注 | open（pre-existing） |
| R-PRE-2 | Phase 0 | P2 | open PR #3003 标题称 master 红（qgis_gui moc 多重定义）；以基线构建实测裁决 | EVIDENCE §P0-BUILD | pending build |
| R-PRE-3 | Phase 3 预检 | P3 | 草稿曾遗漏 main_window_workbench.cpp / run_history 归组 / exe teaching+python 条件块 | 划分计数器 + 结构 diff 双重复核后全部修正 | fixed |
| RV-B1 | 主代理（WP B 构建自证发现） | P1 | 聚合父库 AUTOMOC ON 会扫描 `$<TARGET_OBJECTS:>` 引用的 OBJECT 库源 → 父库重复携带子目标的 moc（`QgisAlgorithmsProvider::qt_metacast/qt_metacall` 双重定义，`libsicnu_processing.so` 链接失败；实证：删除父库 autogen 残留后重编译仍复现，非陈旧产物问题） | 父库显式 `AUTOMOC OFF`（moc 随源归属子目标；与 #3003 修复 qgis_gui 的"Phase 7 孤儿规则"同类同解）；shell 父库同修（AUTOMOC ON→OFF，AUTORCC 不受影响） | fixed |
