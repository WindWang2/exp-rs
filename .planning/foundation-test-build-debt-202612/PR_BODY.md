# PR_BODY — test(cmake): 测试构建债 —— 被重复编译的生产源收敛为共享测试夹具库

> **未使用 CI，验收全部来自本地命令**：本 PR 的每条断言对应 `.planning/foundation-test-build-debt-202612/EVIDENCE.md` 中的本地命令与退出码；未读取任何 CI 运行、检查状态或队列信息。

## 摘要

`tests/CMakeLists.txt` 里被 ≥2 个测试目标直接编译的生产 `.cpp`（基线：**236** 个唯一源 / **1,115** 次目标级编译 / **168** 个命中，解析器口径），按"总是一起出现"分组收敛为 `test_fixture_<group>` 静态库；消费目标改为链接夹具库，隔离语义不变（同一份源、同样编译表面、静态档按需拉对象）。

## 度量与回归报警

`python3 scripts/dev/test_build_debt.py`（默认阈值 2；`--json` 全量 dump 恒 exit 0；命中 > 0 时 exit 1 报警）。

## 分组与夹具库

| 夹具库 | 成员源 | 消费目标 | 轮次 |
| --- | --- | --- | --- |
| （收尾时回填完整表） | | | |

## needs-source-seam

| 源 | 消费目标 | 所需接缝 |
| --- | --- | --- |
| （若有，收尾时回填） | | |

## 暂缓（开放 PR 所有）

| 源 | 暂缓目标 | 所有 PR | 说明 |
| --- | --- | --- | --- |
| （收尾时回填） | | #2882 / #2917 | 合入后跟进 |

## P0 (out of scope)

- （若有；无则删本节）

## 验证要点（详见 EVIDENCE.md）

- configure exit 0；每轮目标夹具库前后构建 + 定向测试（offscreen, -j1）
- 用例集合：构建图目标名集合差集为空；已构建二进制 ctest -N 名称集合差集为空；逐目标 `--list-tests` 与 pass/fail/skip 集合前后一致
- `git diff --name-only origin/master -- src` → 空；`git diff --name-only origin/master -- .github` → 空
