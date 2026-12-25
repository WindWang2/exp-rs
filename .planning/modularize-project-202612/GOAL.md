# GOAL — 合并后整体 review 项目 · 重新划分模块 · 按模块编译 · 完全模块化

Branch: `zcode/modularize-project-202612`（从合并后的 `origin/master` = `c510955438` 切出）
Worktree: `../exp-rs-foundation-fast-suite-green-202612b`（复用既有 worktree 与 `.build/linux-dev` 构建树）

## 目标

合并全部 12 条 PR 之后（`origin/master` = `c510955438`），对项目做整体架构 review，在此基础上重新划分模块边界，使编译按模块进行，把项目完全模块化。

## 完成条件（Oracle，可客观检查）

1. `.planning/modularize-project-202612/REVIEW.md` 存在：合并后当前架构事实（全部库 target、链接依赖图、include 耦合、层/环/巨石、构建与测试接线问题）与模块划分依据。
2. 机器可读模块清单（`cmake/modules.json` 或等价）+ 检查器（`scripts/dev/modules.py` 或等价）：
   - 覆盖 `src/**` 全部库 target（无遗漏）；
   - 每个模块声明 name / layer / directory / target / 允许依赖；
   - 模块依赖图无环、层序合法；
   - CMake 中实际 link 边 ⊆ 清单声明的允许边；
   - 检查器 exit 0。
3. 按模块编译：`scripts/dev/build_module.py <module>`（或等价）能只构建该模块及其声明依赖；全部注册模块的 target 可被 `cmake --build --preset linux-dev --target <target>` 成功构建（exit 0）。
4. 全量构建：`cmake --build --preset linux-dev` exit 0（模块化不破坏构建）。
5. 文档：`docs/architecture/module-map.md`（模块分层、职责、依赖规则、按模块编译用法）；`docs/repo-layout.md` 同步。
6. 既有测试仍可构建；新增模块图检查（脚本/测试）在验收命令中运行并 exit 0。

## 约束

- 遵循 AGENTS.md：preset-only 构建（`linux-dev`）、`-j2` 并行上限、不新建 build 目录、`src/core`/`src/gui` 的 QGIS 上游代码不改造（仅构建层/模块边界可声明）。
- 不破坏既有行为与测试；模块化以 CMake 层 + 脚本 + 文档为主，避免大规模移动源码（可在明确收益处做最小目录/目标调整）。
- 每轮一个聚焦改动，验证后记账到 `.planning/modularize-project-202612/EVIDENCE.md`，决策记 `DECISIONS.md`。
