# EVIDENCE — feature-session-resilience-202612

证据政策（D-024）：每条能力断言 → 本地命令 + 退出码，或显式 `not-executed`。

## Phase 0 — 基线审计（2026-12-20）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master = 基线 | `git rev-parse origin/master` | `07758c42c74ca69b086eec7239b284142fd71fe4`，exit 0 |
| 基线后无新提交 | `git log --oneline 07758c42c..origin/master` | 空输出，exit 0 |
| fetch 正常 | `git fetch origin --prune` | exit 0（删 19 个陈旧 devin/* 远端分支） |
| gh 登录态 | `gh auth status` | 首次 exit 1（keyring invalid + api.github.com EOF）；重试 1 次 exit 0（WindWang2，scopes repo/workflow） |
| 开放 PR = 0 | `gh pr list --repo WindWang2/exp-rs --state open --limit 50 --json number,title,headRefName` | `[]`，exit 0 |
| swarm 报告缺席 | `find <main>/review <wt>/review -name 'FINAL_REPORT.md' -path '*swarm*'` | 空输出 → 记 DECISIONS D-003 |
| ADR 0212 被占 / 0213 空闲 | `ls docs/adr | grep -E '^0213\|^0214'` | 空输出；`0212-result-lattice-shared-algebra.md` 在列 |
| 通知中心实际文件 | `ls src/app \| grep -i notif` | `notification_store.cpp` / `notification_store.h`（`notification_center.cpp` 不存在 → D-002） |
| gitignore 白名单生效 | `git check-ignore .planning/feature-session-resilience-202612/GOAL.md` | exit 1 = 未忽略（`-v` 形式打印命中的 `!` 否定规则行亦证明最后匹配为白名单；`git add --dry-run` 成功） |
| 子代理 #1 基线审计 | Explore 代理（只读，57 次工具调用） | 完成：12 组缺失性 grep 全 0 命中于 src/app；启动序列/接口盘点已并入 BASELINE.md §0.4–0.5 |

构建资源可测性：Linux 宿主 `ps`（RSS）与 `uptime`（load）可用 → Build resources 触发条件可执行，非 not-executed 场景。

## Phase 0 落盘

- `.gitignore` 追加三行白名单（照 lab-spec-data-driven 模式）。
- `.planning/feature-session-resilience-202612/`：GOAL.md（逐字）、BASELINE.md、DECISIONS.md（D-001…D-017）、PLAN.md、EVIDENCE.md（本文件）。
- 首次 commit：见 git log。

## 预算节

计量方式（goal-template）：时间戳 / 工具调用次数 / 触及文件数，每 Phase 记录。

| Phase | 完成时刻 | 工具调用（约） | 触及文件 |
| --- | --- | --- | --- |
| 0 | 2026-12-20 23:2x | ~20 | .gitignore + planning×5 + worktree 建立 |

## Phase 1–4 执行证据（2026-12-20 → 2026-12-21）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| configure | `cmake --preset linux-dev`（worktree） | exit 0（38.4 s generating；后续 reconfig 均 exit 0） |
| WP-A 核心测试 | `ctest -R '^test_autosave_store' -j1` | 100% passed（6 tests） |
| WP-B 核心测试 | `ctest -R '^test_crash_record|^test_safe_mode' -j1` | 100% passed（9 tests） |
| WP-C 核心测试 | `ctest -R '^test_recent_projects' -j1` | 100% passed（5 tests） |
| shell 库（Phase 1 接线） | `cmake --build --preset linux-dev --target sicnu_geo_rs_shell` | exit 0（后台完成） |
| 诊断包成员 | `rg -n 'crash-record' src/app/diagnostics_bundle.cpp` | ≥1（两成员 + 路径推导注释） |

构建资源：`-j2` 构建（Ninja）、`-j1` ctest；Linux 宿主 `ps`/`uptime` 可测，未见 RSS>70%/负载>1.5× 核数触发（构建期间常规监控）。

## OUT_OF_SCOPE

（Phase 1–8 追加）

## 收尾报告

（仅 runbook 第 10 步触发时填写）
