# feat(session): 自动保存不再占用界面线程 —— 界面线程序列化、后台原子落盘（ADR 0226）

> **P0 (out of scope)**：本 track 顺带以最小机械修复恢复了 master 的可构建性——`90181ed25c`（在 GOAL 基线 `6d6d8ddb9` 之内合入）在 `src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:162` 与 `.../remote_sensing/band_math_algorithm.cpp:148` 用了 `slots` 作为变量名；`slots` 是 Qt 宏（该子目标未定义 `QT_NO_KEYWORDS`，宏展开为空），两 TU 在 origin/master 上无法编译。修复 = `slots` → `bandSlots`（共 6 处，零行为变化），可独立 revert。

**未使用 CI，验收全部来自本地命令**（证据：`.planning/autosave-background-write-202701/EVIDENCE.md`）。

## 背景

issue #2857 的最后一项 UI3-02-F13（#3050「Still open」、#3051 尾注）：自动保存的 `QgsProject::write` 仍在界面线程——每到一个间隔，界面冻结 = 序列化 + 磁盘 I/O。ADR 0224 裁决 #12(b) 已加有界自适应退避，并把后台快照写记为后续 track；本 PR 就是那条后续（ADR 0226）。

## Phase 0 取证修正了一个前提

vendored `QgsProject` **没有**“文档不落盘”的公开 API：`writeProject(QDomDocument&)` 是信号（qgsproject.h :1846/:1878），完整组装在私有 `writeProjectFile`（qgsproject.cpp :3306）。GOAL 设想的接缝不存在，改为在**目标边界**拆分（ADR 0226「Decision」）：

- **界面线程（staging）**：现行守卫/preflight/mkpath/临时 `writeProject` handler（数据目录嵌入）全部保留，但写入系统临时目录的**快速本地暂存文件**（`QgsProject::write(stagingPath)`），并在序列化期间强制 `FilePathType::Absolute`（随后回滚工程自身入口）——否则 pathResolver 以写目标为基准，暂存文件会带上恢复时无法解析的临时目录相对路径。
- **工作线程（publish，`src/app/session/autosave_writer.h`）**：读暂存字节 → 把字节内 `Paths/Absolute` 入口修复回工程原值（绝对**源路径**保留，属列明的可恢复差异）→ 崩溃-或-有效协议（读旧 marker → invalidate → `writeFileSyncAtomic` 原子发布副本 → marker 最后发布 → 移动 attachments 附属档 → 删暂存）→ 类型化结果经一次 queued 回调回界面线程。工作线程不触碰任何 `QgsProject`/QWidget/图层/提供方对象。
- **节奏语义不变**：定时器、配置间隔、脏判定、ADR 0224 退避机全部原样；`autosaveTick()` 零改动。退避输入 = serialize+publish 时长（事件循环投递延迟被显式排除，避免假拉伸），`test_contract_rulings_w1_app` 的源码 pin 字面量保持真实成立。
- **在途合并**：在途写入期间再到的保存时刻只记 `m_autosavePendingDirty`，落地后**恰再写一次**（不排队）。
- **关闭冲洗（≤ 5 s）**：`clearAutosaveSidecar`（真实保存/放弃编辑/切换工程/正常退出的唯一汇合点）先等同一工程的在途发布；超时回退**改动前同步写** `writeAutosaveSidecarSync()`（逐字节复现旧文件形态），清除动作与 worker 发布阶段共用同一互斥锁——两写者永不交叉、清除之后永不发布。`closeEvent` 零改动。

## 后台阶段访问的全部对象（gate 6）

仅：暂存文件字节（`QFile` 本地实例）、sidecar 文件与 marker（经 `AutosaveStore` 的 Qt-free 原语 `writeFileSyncAtomic`/`invalidateSidecar`/`writeSidecarState`）、任务结构体纯值、自身互斥锁/条件变量、`QDomDocument` 局部实例（字节内入口修复，QDom 可重入）。**不触碰** `QgsProject`、`QWidget`、`QgsMapLayer`、provider、NotificationStore；完成回调经 `QMetaObject::invokeMethod`（queued）回到窗口线程。

## 与改动前同步写出的文件差异（ADR 0226 列明，恢复安全）

图层源路径为绝对路径（vs sidecar 目录相对 `../`）；无 `project.qgs~` 备份文件；`Paths/Absolute` 入口=工程原值（修复后）；saveUser/saveDateTime 时间戳；attachments 附属档名=工程名（最终名与同步写一致）。恢复路径读两者图层清单与关键属性一致（`test_autosave_background::equivalence` 断言）。

## 测试（gate 1–8）

新目标 `test_autosave_background`（`ctest -N -R 'test_autosave_background::'` ≥ 8）：响应性（2 s 注入延迟下零毫秒定时器 ≥ 20 次触发、trigger-to-return 增量 ≤ 50 ms）、等价性（staged 强制 Absolute → 发布修复；与同步基线的恢复读取一致）、在途合并（2 次发布、最终文件=最后一次修改）、失败（上一份完好 + marker 保留 + 类型化错误 + 退避拉伸）、冲洗（限时内完成被冲洗；卡死超时回退同步写且 clear 失败时留有**有效** sidecar）+ A/B 测量（改动前后同夹具中位数）。

既有目标保持：`test_contract_rulings_w1_app`（UI3-02-F13 源码 pin + 退避机）、`test_session_window_wiring`（唯一适配：写路径由同步变为异步，断言前加有界等待——见 DECISIONS D-4）、`test_autosave_store`、`test_recovery_dialog`、`test_atomic_fs_caller_contract`、`phase_gates`、`module_registry`。

## 文档

ADR 0226（差异清单全文 + Consequences）；ADR 0224 #12 追加落地指针；`docs/development/session-resilience.md` 自动保存节（后台写/合并/冲洗/失败语义 + 测试表）；`docs/USER_GUIDE.md` 9.7 与 `docs/USER_GUIDE.en.md` §8（自动保存与崩溃恢复）；`master-residuals.md` UI3-02-F13 行补记已落地；zh_CN 翻译（新增字符串经 lupdate 流程后填译）。

> 给维护者的提示：`python scripts/dev/check_adr_ledger.py` 当前报 `index_missing=1` —— 指 ADR **0225** 的索引行缺失，是**既有缺口**（该 ADR 由其自身 track 落地时未登记，origin/master 即如此），非本 PR 引入；本 PR 为 0226 补上了索引行并刷新了索引文字，未触碰 0225 的文件。

## 范围外发现（OUT_OF_SCOPE）

三份审查在本 track 范围内未发现 P0/P1；文首标注的 **P0** 为范围外发现（master 构建阻断，已最小修复，见文首）。其余范围外事项记录在案：线程安全的项目快照设计（进一步降低界面线程成本的唯一路径，ADR 0226「Follow-ups」）；手动保存/另存为的后台化；崩溃后暂存文件清理（OS 临时目录自洁）。

## 验证摘要

全部来自本地命令（未使用 CI；证据全文：`.planning/autosave-background-write-202701/EVIDENCE.md`）：

- **构建**：最终树（R2 审查修复后）`cmake --build --preset linux-dev --target test_autosave_background test_session_window_wiring test_contract_rulings_w1_app test_autosave_store test_recovery_dialog test_atomic_fs_caller_contract` → 退出码 **0**（此前认证 @ cc35274464 亦为 0）。
- **ctest -N 匹配数**（最终树）：`test_autosave_background::` = **8**（≥ 8）；wiring/rulings/store/recovery/atomic-fs 合计 **40**；`^phase_gates$` = **1**、`^module_registry$` = **1**；`UI3-02-F13` = **2**（≥ 1）。
- **合并运行**（最终树，`-j1`，`QT_QPA_PLATFORM=offscreen`）：同一选择 50 项 → **退出码 0，100% tests passed**（含响应性/等价性/在途合并/失败/冲洗全部用例与既有 pin 用例）。
- **`bash scripts/local-gate.sh --fast`**（`--targets` 供构建 + `--tests` 限定本 track 测试族）：退出码 **0** —— configure / build / ctest（matched 50）/ node（148 pass, 0 fail, 25 skipped）/ translations / words / github 全 PASS。
- **存在性断言**（goal-template 两条）：均空输出 → 通过。
- **范围守卫**：`git diff --name-only origin/master -- .github` 与 `-- src/core` 均无输出；`grep -c run_fast_suite EVIDENCE.md` = 0（未出现）；GOAL 不可判定词 = 0。
- **三份审查**（REVIEW_LOG.md）：R1 基线审计 0 反驳；R2 对抗审查 **P0=0 P1=0**（P2×2 + P3×9 已全部 fixed 或 justified——7 问审计全绿：工作线程零 GUI 对象、无 clear-后发布、无撕裂窗口、崩溃-或-有效不劣于改动前、源码 pin 逐字成立）；R3 规范审查 P0=P1=0。`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` = **0**。
