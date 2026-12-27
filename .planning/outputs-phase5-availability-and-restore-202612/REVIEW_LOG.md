# REVIEW_LOG — outputs-phase5-availability-and-restore-202612

三份独立审查记录：#1 = Phase 0 基线审计（已完成，结论并入 BASELINE）；#2 = Phase 6 对抗审查（口令/环境变量泄漏、误删用户文件、覆盖外来文件、symlink/路径穿越）；#3 = Phase 6 Standards/Spec 审查（AGENTS.md 四准则 + ADR 0211 + ADR 0217 + Completion gate 逐条）。

裁决规则：P0/P1 必须 = 0（修复）；P2/P3 fixed or justified。

## 审查 #2 — 对抗审查（子代理，只读；2026-12-28）

结论：**P0 = 0，P1 = 3，P2 = 3，P3 = 7**。gate 2 口令/环境变量泄漏判定：**CLEAN**——`SICNU_EXPORT_VAULT_PASSWORD` 全部命中行仅出现变量名（注释/常量名/expected 提示），值只流入 password 字符串并 wipe（secureWipeString），提示回显关闭；探测诊断（backend/missing/version/next_steps）无环境变量值、无用户路径、无密钥材料；密钥交付保持 POSIX pipe fd / Windows 私有环境块。子代理对 Qt 6.12.1 的 QDir 行为做了只读实证探针（QDir::Hidden 过滤语义、removeRecursively 的 AllEntries|Hidden 遍历）。

| # | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| 2-1 | P1 | `cleanupStagingDirs` 的 entryInfoList 缺 `QDir::Hidden`——staging 目录以点开头，Unix 上枚举永远为空 ⇒ 清理在 Unix 是死代码且给出失实拒绝提示（该区域测试 blocked 未执行，故漏网） | fixed：filter 加 `QDir::Hidden`；回归用例（fresh/aged 两段）入 test_download_center_restore |
| 2-2 | P1 | `exportDirectoryIsFullyOurs` 的 QDirIterator 缺 `QDir::Hidden`——dot 文件（.DS_Store/编辑器锁/用户笔记）绕过 manifest 守卫，却被 removeRecursively（Qt 内部带 Hidden）一并删除——恰好摧毁守卫要保护的文件 | fixed：iterator 加 `QDir::Hidden`；回归用例（隐藏外来文件 ⇒ 外来判定 + 不删除） |
| 2-3 | P1 | 确定性记录丢失：worker 经静态记录器落 running/ending 行后，GUI 的 `recordExport` 用**陈旧 m_history** 整体重写 store ⇒ 每次成功导出抹掉自己刚写的恢复点记录（顺序确定，非竞态；dock 重跑同路） | fixed：`recordExport` / `recordRestorePoint` 入口先 `m_history = loadHistoryFrom(m_storePath)` 再 prepend（与静态记录器同读改写纪律）；回归用例（static 追加 + recordExport 后 4 行齐全、kind 计数正确） |
| 2-4 | P2 | 清理可删掉**进行中导出**的 staging（staging manifest 最后才写，活动导出与 crash 残留不可分；与面板 m_exportRunning 无协调） | fixed：mtime 新鲜窗口 10 分钟——窗口内候选跳过并如实提示；测试用 fs::last_write_time 老化残余目录。残差：超长单文件复制期间目录 mtime 可能不更新——10 分钟窗口是启发式护栏（记 D-11 修订），完全协调需 dock 暴露运行门禁（dock 不可写，后续项） |
| 2-5 | P2 | `parseExportManifest` 无界读取 + FIFO 隐患（GUI 按钮线程）；`verifyExportedTree` 同样整体 slurp | fixed（widget 侧）：parseExportManifest 加普通文件/非 symlink/16 MiB 前置判定；`verifyExportForRow` 加同款前置（core 的 verifyExportedTree 不动——write scope 仅限钩子；披露见 2-11） |
| 2-6 | P2 | 超时诚实性：saveRetentionEvalState 在 elapsed 判定前执行 ⇒ 超时评估仍推进 delta 基线；被废弃 generation 的评估也落状态但无提示行 | fixed：重构为 `RecoverableTempHint` 结构——评估只算行与"待落状态"，**落状态在 deliverResult（GUI、摘要真正着陆时）且仅限 ≤5 s**；超时/异常/被废弃 generation 一律不落 |
| 2-7 | P3 | gate 2 判定 CLEAN（证据见上）；docs 残差一句：假 openssl 可撰写 hint 开头的版本行文本（社交工程面） | fixed：export-encryption.md 残差节补披露句 |
| 2-8 | P3 | 无 manifest 的 `.exp-rs-export-*` 目录按标记删除=可接受残差（前缀 15 字符产品单源；修复 2-1 前 Unix 上不生效） | justified：GOAL default 2 明文以"manifest 或 staging 标记"为判定依据；2-4 的新鲜窗口软化；D-11 修订记录 |
| 2-9 | P3 | 嵌套未声明文件可捕获（除隐藏文件=2-2）；symlink 处理安全（候选 symlink 跳过、树内 symlink 判外来、removeRecursively 不穿透） | fixed/verified：2-2 修复补齐隐藏文件缺口 |
| 2-10 | P3 | 空 entries + 有文件 ⇒ 拒删 ✓；canonicalFilePath 对大小写/尾斜杠稳健 ✓；TOCTOU 毫秒窗=无权限增益，接受；"自声明 manifest 即本产品"为 GOAL 设计内风险 | justified：记录备查 |
| 2-11 | P3 | verifyExportedTree 对 symlink 声明文件按目标内容哈希（输出诚实、无泄漏，但未披露；core 行为先于本 track 存在） | justified + 披露：write scope 限制不动 core（修复属 02 层债务，见 OUT_OF_SCOPE）；docs/cli/outputs.md 校验节补披露句 |
| 2-12 | P3 | 重导出提示可能与实际目标不符（removeRecursively 部分失败时） | fixed：按真实删除结果措辞 |
| 2-13 | P3 | Q6/Q7 线程安全判定：全部符合声明（g_pendingRetentionHint 仅 GUI 线程；钩子按值捕获无悬垂；静态记录器仅线程安全 API） | verified，无需改动 |

（子代理原报告归档于会话记录；本表为逐条裁决。修复后的 GUI 侧测试二进制仍被 D-16 阻塞——本表 P1/P2 修复的回归用例已写入 test_download_center_restore.cpp，运行随 master 修复恢复；PR_BODY 将其列为 merge gate。）

## 审查 #1 — Phase 0 基线审计（子代理，只读）

状态：完成（2026-12-28）。要点：探测在 pack 入口 :863 先于一切 IO，但中途 :1017/:1604 仍可 BackendUnavailable；下载中心 schema 七字段 + 三动作、无恢复语义；`evaluateRetention` 生产调用面仅 `outputs purge --temp`；Data Doctor 摘要组装于 deliverResult:475-482 且无 output catalog；CLI 二进制实际路径 `.build/linux-dev/sicnu_geo_rs_cli`；`build-dev` preset 不存在；全部新接缝命名无撞名。发现事项均已转入 BASELINE/DECISIONS（无 P0/P1）。

## 审查 #3 — Standards/Spec 审查（子代理，只读；2026-12-28）

结论：**P0 = 0，P1 = 1，P2 = 3，P3 = 8**。全部可运行 EVIDENCE 声明由子代理本地复现绿（probe+retention 34/34、export 18/18、crypto+archive+catalog 53/53 exit 0）；A/B-16 的 master 红缺陷独立复核成立；output_export 包装重构逐字节等价（599 行零漂移）；output_crypto.h 纯增量（ADR 0217 PASS）；gate 7/9 由子代理复跑通过；翻译 XML 有效、33 条全覆盖。

| # | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| 3-1 | P1 | Data Doctor 5 条 hint 串运行时上下文 = QObject::tr（"QObject"），但 .ts 条目写进了 DataDoctorDialog 上下文 → zh_CN 永不生效；另 sicnu_zh_CN.ts 出现第二个重复 `<name>QObject</name>` 上下文块（:7554 既有 vs 新增） | fixed：hint 串改用 `DataDoctorDialog::tr`（匹配既有 DataDoctorDialog 条目）；11 条清理静态串合并进既有 QObject 上下文，删除重复块；xml 复验 |
| 3-2 | P2 | D-8 受裁清单不全：test_output_export_convert.cpp / test_output_retention.cpp 注释声称 D-8 但 D-8 未列；PR_BODY 变更表漏 test_output_export_convert.cpp | fixed：D-8 补列两文件（gate 3 家族 / D-16 载体 / WP-D 统计载体，均纯追加）；PR_BODY 表补行、计数修正 |
| 3-3 | P2 | 超时诚实性矛盾：注释称"超时不落状态"，但 saveRetentionEvalState 在 elapsed>5000 判定之前无条件执行 → 超时评估仍推进 delta 时间戳 | fixed：save 移入 `elapsed <= 5000` 守卫；超时路径不落状态 |
| 3-4 | P2 | D-13 记录了未实现的交付项（`outputs purge --temp` JSON 追加 delta 块——outputs_commands.cpp 不在 write scope） | fixed：D-13 补 Phase 6 修订——裁掉 CLI delta 块（该文件不在 write scope），delta 消费面 = Data Doctor 评估状态链；CLI 结构化 delta 列入后续项 |
| 3-5 | P3 | RestorePointEvent.timestampMs 无生产消费者（记录器自盖 finishedAtMs）；recordRestorePoint 实例方法仅测试用 | justified：timestampMs 为核心事实载体（测试断言）；实例方法 = recordExport 同形测试接缝。记 REVIEW_LOG，不改 API |
| 3-6 | P3 | D-3 文字与实现漂移（"就近配对展示"未实现——视图为扁平 kind 过滤） | fixed：D-3 措辞修订为扁平过滤 |
| 3-7 | P3 | D-11 文字与实现漂移（无 200 目录上限 / 30 s 预算；remove_all vs removeRecursively） | fixed：实现 QElapsedTimer 30 s 预算 + 200 目录上限（使记录的预算为真）；D-11 措辞改为 removeRecursively |
| 3-8 | P3 | ADR 0211 偏差（--json 模式裸文档替代 envelope）未反映到只读的 published contract doc | justified + PR_BODY 后续项补一行（docs/headless/README.md 下次可写时补记）；D-6 与 outputs.md 已文档化 |
| 3-9 | P3 | gate 1 字面（"含 missing"）在 exit-0 路径未满足（missing 仅在非空时写出） | fixed：CLI 序列化恒写 `missing` 键（可用时空串）；docs 措辞同步 |
| 3-10 | P3 | 事实表第 4 行（维持现状）无来源链接也无 not-verified 标记（gate 5 字面） | fixed：该行来源/平台单元格补 not-verified 标注（系统工具许可随发行版） |
| 3-11 | P3 | （并入 3-1）重复 QObject 上下文块 | fixed（同 3-1） |
| 3-12 | P3 | DECISIONS 跳号 D-15；PR_BODY 写 "D-1…D-14" 漏 D-16 | fixed：D-15 补占位说明；PR_BODY 改为 D-1…D-16 |

（子代理原报告归档于会话记录；本表为逐条裁决。gate 8 复核：本表 P0/P1 无 open 行。）

## 审查 #3 — Standards/Spec 审查（待 Phase 6）

| # | 级别 | 发现 | 处置 |
| --- | --- | --- | --- |
| （待填） | | | |

## Gate 8 计数

`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0（收尾时复核并粘输出）。
