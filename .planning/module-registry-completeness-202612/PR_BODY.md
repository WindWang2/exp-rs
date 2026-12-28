> **未使用 CI，验收全部来自本地命令**：全程未读取任何 CI 运行结果或 PR 检查状态；每项声明对应一条本地命令 + 退出码，存档于 `.planning/module-registry-completeness-202612/EVIDENCE.md`。
>
> **P1 (out of scope)**：
> 1. `check_module_includes.py --build` 在主干上报告的 17 条向上跨层 `#include` 泄漏边（约 86 点位）与 `platform/digest.cpp` 双库重复编译——本 PR 把该门禁接成常设检查（CTest `phase_gates`）并保持其红，违规定位与点位清单见 `.planning/.../BASELINE.md` §5 与 EVIDENCE.md；修复属包含方向 track / #3002 的范围。`ctest -R '^phase_gates$'` 因此在主干上红一行（13 行汇总表中 12 行绿）。
> 2. `sicnu_geo_rs_cli` 的三个 OBJECT 子目标（`sicnu_cli_{core,commands,io}`）无法登记进注册表：其链接集引用 10 个未在 `cli.depends_on` 声明的模块（33 条未声明边），登记会使 configure FATAL——而本 PR 的 Write scope 禁止修改 `depends_on`。处置：三条 `excluded_targets` 带理由排除（BASELINE §2.1 / V-5），`cli.depends_on` 的修正（+10 模块，全部 ≤L4 层合法、无环）移交模块图修复 track。
> 3. `sicnu_suitability_{core,criteria,adapters}` 三个 OBJECT 子目标经 `foreach` 变量名创建、文本解析器不可见，无法进模块 `targets`（会触发 `modules.py check` 的 registered-but-not-visible 检查）——同样以带理由的 `excluded_targets` 落地（先例 `_sicnu_operators`）。

## Summary

（依 WP B 是否落地而定稿——两个版本见本文件末尾。）

1. **模块注册表补全**：把组件化 Phase 2–7 拆出的 108 个 `OBJECT` 子目标中可登记的 **105 个**登记进 `cmake/modules.json` 各自父库所在模块的 `targets`（27 个模块）；其余 3 个（`sicnu_cli_*`，见 P1-2）与 3 个解析器不可见的 `sicnu_suitability_*`（见 P1-3）共 6 条按先例写入 `excluded_targets`（每条带具体理由）。完成后 `ctest -R '^module_registry$'` 在干净检出上由红转绿。
2. **阶段门禁常设化**：新增 `tests/test_phase_gates.py` 汇总驱动（每个门禁一行静态结果 + 支持者一行构建图结果，退出码透传不吞失败，`--only` 可单跑），注册为 CTest `phase_gates`（LABELS SLOW、TIMEOUT 300、`sicnu_set_test_env`，与 `include_root_policy` 同款）。
3. **脚本缺陷修正**：`check_domain_targets.py` 的 `--repo` 默认值 `"."` → 脚本位置推导（cwd 依赖缺陷：CTest 的工作目录是构建目录，裸跑即崩）。
4. **文档**：`scripts/dev/README.md` 增「Standing gates (常设门禁)」一节；`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成；`docs/repo-layout.md` Modules 节更新。

## 表 1 · 登记表（108 行）

完整 108 行（目标 · 文件 · 类型 · 源目录 · 父库 · 所属模块 · Phase · 引入 PR）见 `.planning/module-registry-completeness-202612/BASELINE.md` §2（程序生成、逐行核查）。归属规则：子目标归入父库所在模块；特例见 BASELINE §2 尾注与 DECISIONS D-005。其中 105 行以 `targets` 追加落地；`sicnu_cli_*` 3 行与 `sicnu_suitability_*` 3 行以 `excluded_targets` 追加落地（各 1 条具体理由，共 6 条新排除条目；依据 = BASELINE §2.1 + RV-2 P0 复核）。

## 表 2 · 脚本修正表

| 脚本 | 原值 | 新值 | 依据 |
| --- | --- | --- | --- |
| `scripts/dev/check_domain_targets.py` | `ap.add_argument("--repo", default=".", …)` | `default=str(Path(__file__).resolve().parents[2])` | 接入常设检查暴露的 cwd 依赖缺陷（#2995 引入时以手工 cwd=repo 根运行未暴露；CTest cwd=构建目录必踩）。复现：EVIDENCE C-1（构建目录裸跑 → FileNotFoundError 崩溃 exit 1）→ 修复后 exit 0（C-2）；与其余六个脚本的 `parents[2]` 惯例一致化。 |

期望清单常量核对：七个脚本的硬编码期望清单（子目标清单 / TU 数 / 守卫 token）在当前主干上**全部仍然成立**（静态基线 7/7 exit 0），无需更新——"期望清单已过期"类修正为零。

## 表 3 · 主干真实违规表

| # | 违规 | 证据 | 归属 |
| --- | --- | --- | --- |
| V-1 | `check_module_includes --build`：17 条向上跨层泄漏边（约 86 点位；含 #2993 已披露的 app_help→app_shell 6 处、processing→task_center 1 处） | EVIDENCE.md「check_module_includes --build 完整违规输出」 | 包含方向 track（#3002 之后） |
| V-2 | `platform/digest.cpp` 被 `rs_processing_framework` + `sicnu_platform` 重复编译 | 同上 | #3002 |
| V-3 | `include_root_policy`：290 处跨模块私有头包含 + 25 个 unowned 头（RV-1 复测勘误；GOAL 沿用的 285 来自 #3015 未复测） | `ctest -R '^include_root_policy$'` 基线 Failed；`check_includes.py --json` → `cross_module_private_includes=290` | #3002 |
| V-4 | 24 模块 Header SCC（`--build` 归属下；脚本退出码不含此项，仅报告） | 同 V-1 输出 | 包含方向 track |
| V-5 | `sicnu_cli_{core,commands,io}` 链接集引用 10 个未声明模块（33 条未声明边，登记即 configure FATAL） | `src/cli/CMakeLists.txt:140-178`；RV-2 P0 + 主代理复核 | 模块图修复 track（`cli.depends_on` += 10） |

## Verification

（定稿时填写：本地命令 + 退出码表。）
