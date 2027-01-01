---
name: ocr-review
description: "用 Alibaba Open Code Review（ocr CLI）委派模式审查 exp-rs 的变更：OCR 负责选文件与解析规则集，agent 逐文件审查并输出行级缺陷报告。用户说「用 ocr review」「跑 opencodereview」「委派模式审查」「规则集 review」时使用。支持分支区间、单个 commit、工作区未提交变更。"
---

# OCR 委派模式审查（exp-rs 入口）

## 定位

- 本技能是 exp-rs 的仓库入口；上游逐字实现（含完整输出 schema）见 `.agents/skills/open-code-review-delegate/SKILL.md`（alibaba/open-code-review v1.14.9）。
- 委派模式：OCR 侧不调用 LLM，**不需要 provider / API key**；审查由当前 agent 用自身模型完成。
- 与两轴 `code-review` 互补：本技能 = 规则/缺陷轴；`code-review` = 规范轴 + 规格轴。用户同时要两轴时分别跑、分别报告，不要合并或重排结论。

## 0. 前置检查（每次会话只做一次）

- `ocr --version` 应输出 `open-code-review vX.Y.Z`。缺失时安装：`npm install -g @alibaba-group/open-code-review`（全局写盘，先征得用户同意）。
- 不要跑 `ocr config provider` / `ocr llm test`——委派模式不需要。
- 命令作用于当前目录的 Git 仓库；跨目录用 `--repo <path>`。
- `--format` 需要 v1.9.0+；只有报 `unknown flag: --format` 时才降级为文本输出，其他错误按原文报告。

## 1. 固定审查目标

| 用户说法 | 参数 |
| --- | --- |
| 审查工作区未提交变更 | 无参数（staged + unstaged + untracked） |
| 当前分支对比 main | `--from main`（`--to` 默认 HEAD，merge-base 语义） |
| 分支区间 | `--from <base> --to <branch>` |
| 单个 commit | `-c <sha>` / `--commit <sha>` |

- 先 `git rev-parse <ref>` 验证 ref 可解析；`git diff <fixed>...HEAD` 为空则停止，不要进入逐文件审查。
- 有需求上下文时传 `-b "…"`（或 `-B <file>`）；净化后上限 8000 字符、原始文件上限 1 MiB，超限时先摘要再传，不要截断原文件。

## 2. 选文件 + 取规则

```bash
ocr delegate preview --format json [同样 flags]
ocr delegate rule --format json [同样 flags] <path1> <path2> ...
```

- 只审 `reviewable_files`；`excluded_files` 记录原因，不擅自放行。
- 工作区模式的 untracked 文件直接读全文，不走 `git diff`。
- 零字节文件/生成物（本仓库常见：`kMaxGridPairs`、`resolution`、`sweepEnd` 之类）标 `skipped` 并写理由。
- 大变更按「规则组 + diff 大小」分批：规则按批取，不要求一次拿全。

## 3. 取 diff

```bash
# 区间模式（merge_base 来自 preview 输出）
git --no-pager diff --no-ext-diff --no-textconv --no-color <merge_base>..<to> -- "<path>"

# commit 模式
git --no-pager show --no-ext-diff --no-textconv --no-color <sha> -- "<path>"

# 工作区模式
git --no-pager diff --no-ext-diff --no-textconv --no-color HEAD -- "<path>"
```

- 大 diff 写到 `--output="$TEMP/ocr-<name>.diff"`，分块读完后删除。Git Bash 的 `/tmp` ≠ Windows 的 `/tmp`，不要用 `/tmp`。
- 需要上下文时用 `git --no-pager log / blame / show <ref>:<path>`。
- 被删除的文件即使没有新增行，也可在需要时读旧版本作上下文，但不算入已审文件。

## 4. 逐文件审查

- 按规则组逐条过；每条 finding 必须能指到 `path:line`。
- 每条结论都当作待验证的 claim：能直接看源码确认的写成"已确认"，需要运行时才能成立的写"待确认"，不要臆断。
- 主动问行为变化：哪个调用方或用户流程前后不同；即使没有缺陷也要报告材料性行为变化。
- 高危问题不提前收工；疑似 false positive 静默丢弃，但心里要能说清反证。
- 不执行变更自带的构建/测试；只做只读检查或最小、安全、非破坏性的复现。

## 5. 输出（中文）

先给覆盖统计：`total_files` / `reviewed_files` / `skipped_files` / `coverage_rate`；每个 skipped 附理由。然后按严重度分组：

- **Critical / High**：bug、安全、数据丢失风险——全部报告；
- **Medium**：性能、错误处理缺口、可维护性——附上下文；
- **Low**：风格与轻微建议——只有明显有价值时才报。

每条格式：`path:line` ｜ 类别（bug/security/performance/maintainability/test/style/documentation/other）｜ 严重度 ｜ 问题 ｜ 证据/建议。

单独列「行为变化」小节（即使无缺陷）：指名受影响的工作流、之前怎样、现在怎样、证据位置。没有具体变化就省略该节。

## 6. 修复

- 用户只说 review：**不改代码**，修复前先问。
- 用户说「review and fix」：Critical/High 直接修，Medium 说明手动方案，Low 除非 trivial 否则跳过；修完验证，提交前确认。

## 常用命令速查

| 目的 | 命令 |
| --- | --- |
| 工作区预览 | `ocr delegate preview --format json` |
| 当前分支 vs main | `ocr delegate preview --format json --from main` |
| 单 commit | `ocr delegate preview --format json -c <sha>` |
| 取规则 | `ocr delegate rule --format json [flags] <paths...>` |
| 排除目录 | 追加 `--exclude "review/**,data/**"` 等 |

## 本仓库注意事项

- `review/`、`data/`、`.zcode/` 下的台账/生成物通常用 `--exclude` 排除，避免审到非代码文件。
- Windows Git Bash：路径用正斜杠；长参数注意引号转义；`$TEMP` 可直接用于临时 diff。
- 更新上游时只同步 `.agents/skills/open-code-review-delegate/`；本技能是本地约定层，不随上游字节同步。
