# PLAN — testenv-and-ci-queue-governance-202612

| Phase | 内容 | 状态 |
| --- | --- | --- |
| 0 | 基线审计 + 盘点 + 落盘首 commit | done |
| 1 | 工作包 A：concurrency 修正 + paths 过滤 + 超时/依赖核对表 | done |
| 2 | 工作包 B：queue_report.py + 本机证据 | done |
| 3 | 工作包 C：prepare_managed_env.{ps1,sh} + 幂等证据 | done |
| 4 | 工作包 D：flake_watch.ps1 + audit_labels.py done；两家族×10轮证据 | in-progress（构建中） |
| 5 | docs/ci/queue-governance.md + CHANGELOG | done |
| 6 | 交叉复核（3 只读子代理） | done（REVIEW_LOG 就位） |
| 7 | 审查修复 | done（P0/P1 = 0） |
| 8 | rebase + 存在性断言 + push + PR | pending |

构建长线：configure `linux-dev`（后台）→ 目标 `test_workflow_crash_recovery_r4 workflow_crash_helper test_classification_task_center`（Ninja -j2）→ flake_watch 证据。脚本实现与文档在构建期间并行推进。
