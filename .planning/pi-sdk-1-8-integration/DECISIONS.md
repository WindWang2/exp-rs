# DECISIONS — pi-sdk-1-8-integration

GOAL Autonomy envelope：全部决策在此登记（无澄清提问；选项 + 采用的默认值逐条落盘）。

| # | 日期 | 决策点 | 选项 | 采用（默认） | 依据 |
| --- | --- | --- | --- | --- | --- |
| D-001 | 2026-12-09 | 桥接文件重叠 PR 归属 | (a) 按 GOAL 字面追 #2262；(b) 按实测数据归 #2263 | (b) — `gh pr view 2262/2263/2264 --json files` 实测交集仅 #2263 含 `pi/mcp_bridge.ts`（#2262 无 Write scope 交集） | Phase 0 步骤 3 实测；GOAL 基线数据与当日远端状态有偏差，以实测为准；rebase 触发点 = #2263 合入 |
| D-002 | 2026-12-09 | GOAL 所引 `review/swarm-full-2026-11-10/FINAL_REPORT.md` 不存在 | (a) 记 UNDETERMINED 停止；(b) 改读实际存在的等价文件 | (b) — F-PI-1/F-PI-2 读自 `review/DEEP_REVIEW_R2.md:17-18,157-158` + `review/findings/pi.md`（结论：缓解在位，不提交） | Phase 0 步骤 4 意图为"读 pi 相关 review 发现"，实际文件满足 |
| D-003 | 2026-12-09 | Node 版本门控 | (a) 停止出 PR；(b) 沿用台账钉定 24.22.3 | (b) — 1.8.0 `engines.node >=22.19.0` 与 1.7.0 完全一致，无升级要求 | Autonomy default #7；npm registry 实测 |
| D-004 | 2026-12-09 | runbook 步骤 2 的 `check-ignore -v` 预期 | (a) 视 exit 0 为失败；(b) 以"未被忽略"意图为准判定 | (b) — git 2.56.1 对白名单负模式输出 `!.planning/pi-sdk-1-8-integration/*.md` 且 exit 0；`git check-ignore`（plain）exit 1 + `git add -n` 成功 + `git status` 可见，三条证明 GOAL.md 不会被静默吞掉（D-005 缺陷的意图面） | runbook 步骤 2 的判定意图（防静默吞掉）与 git 版本行为差异；不满足字面"无输出"但满足其唯一目的 |
| D-005 | 2026-12-09 | `conversation_checkpoint_store.cpp` 读写边界 | (a) 完全不动（GOAL Read-only 字面）；(b) 仅移动钉定字面量 | (b) — 该文件 :45-46 注释自身契约："pinned 值必须与 pi_process.cpp 和 vendor lock 一起移动"；准入表逻辑/分支不变：`kPinnedPiVersion → "1.8.0"`、`kLegacyPiVersion → "1.7.0"`（1.5.2 按表落入 unsupported） | GOAL Read-only 条件"准入表已支持当前钉定版本"——钉定版本变更为 1.8.0 后，表必须支持 1.8.0，否则新会话 checkpoint 全部被拒（功能性破坏）；不改则 gate 4 的 C++ 测试失败 |
| D-006 | 2026-12-09 | 版本字面量升级范围 | (a) 仅 GOAL 列出的四处；(b) 子代理 #1 A4 节全量清单 | (b) — 四处为 Mission 摘要，完整面 = BASELINE §5 清单（含 `pi_conversation_runtime.cpp:22`、测试夹具、`pi/package.json`、vendor 清单） | Completion gate 1 + 全套件 0 失败要求；夹具不同步则套件红 |
| D-007 | 2026-12-09 | `r40_c_*` 旧测试处置 | (a) 删除；(b) 保留为 1.7.0 历史记录 | (b) — r40 记录 1.7.0 时代行为，不删除；1.8.0 由 r41 新测试覆盖 | 上游 tag 已不可变，r40 对已钉定旧版仍为真实回归记录；避免与 #2263 无谓冲突 |
