# refactor: 架构债务第一层 —— 统一 SHA-256 实现、合并双验证核心、收紧跨模块 include

> ## 顶部标注
>
> **P0 (out of scope)：无。** 三份独立评审均为 P0 = 0。
>
> **范围外决定，请知悉（D-023）**：Qt 仍是本代码库 SHA-256 的第二个提供方。基线提交上有 68 个非上游文件调用 `QCryptographicHash`（其中 57 个是 SHA-256），包括 9 个仓库自定义的辅助函数（`teaching_admin/json_util.h` ×3、`agent/cartography` ×3、`agent/harness/workflow_ir.cpp`、`experiment` ×2）。本 PR 只统一了仓库自己写的实现（11 份压缩函数拷贝 → 1 份），没有动这些调用点：它们调用的是库，而且要改就得四个模块一起改，范围超出本轨的写权限清单。完整清单在 `BASELINE.md` §1c，是否收敛留给模块负责人决定。
>
> **基线门禁本身是红的，本 PR 未引入、也未修复。** 在基线提交 `33dbcba457` 上，`bash scripts/local-gate.sh --fast` 同样拿不到退出码 0：`node` 步的 `pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 断言环境变量 `SICNU_TEST_PI_NODE_MODULES` 指向已暂存的 pi SDK（主机前置条件，本机未暂存）；`translations` 步有 17 条其他功能的未翻译消息。本 PR 没有跳过、修补或绕过这两步。证据：EVIDENCE R4（翻译一项有基线导出树上的对照运行，17 条逐条相同）。
>
> **基线自带 8 条红测试**，均以基线对照证明、未在本 PR 修复（D-017）：
>   - `test_io_range_cache` ×3 —— 用基线版本的编译单元另链的对照二进制，失败输出逐行相同；
>   - `test_build_wiring_drift` ×3 —— 同一预言机源码对基线导出树运行，12 用例 / 9 通过 / 3 失败，违规项相同；
>   - `test_teaching_foundation_e2e` ×1（已提交 lab 配方的 `intent` 漂移）；
>   - `test_output_export_ocr_p1_2834` ×1（#2834 的守卫先返回 `InvalidDestination`）。

## 未使用 CI，验收全部来自本地命令

本 PR 全程不读取 CI 运行与 PR 检查状态，未改动 `.github/workflows/**`（`git diff --name-only origin/master -- .github` 无输出）。下表每一条都来自 worktree 内的本地命令，原始输出与逐可执行文件计数见 `.planning/arch-debt-layer1-digest-verify-include-202612/EVIDENCE.md`（R1–R5）。构建统一走 `linux-dev` 预设，`CMAKE_BUILD_PARALLEL_LEVEL=2`、`ctest -j1`、`QT_QPA_PLATFORM=offscreen`。

## 做了什么（三个工作包 + 评审修正）

| 工作包 | 提交 | 内容 |
| --- | --- | --- |
| **WP A 统一摘要实现** | `df5cab7213` | 仓库自己写的 SHA-256 只剩一份：`src/platform/digest.{h,cpp}`（`sicnu::digest`，Qt-free；流式 + 一次性，小写十六进制 + 原始字节）。8 个重复编译单元删除，7 个模块头文件改为只含内联转发的薄包装，5 处文件内实现（导出保险库的 HMAC/PBKDF2、导出归档、插件打包、修复审批 MAC、产物摘要）改为建立在它之上；调用方只改 include 与命名空间。`digest.cpp` 直接编入各消费目标——没有新的链接边，没有 `depends_on` 变更。 |
| **WP B 合并双验证核心** | `77b9d02420` | ADR 0172 实验验证器的 9 个编译单元与 11 个头文件从 `src/verify` 移入 `src/verification`（`git mv`），编入 `sicnu_verification`。`src/verify` 保留 11 个单行转发头文件和 `sicnu_verifier`（现在是 `sicnu_verification` 的 INTERFACE 别名）。`src/verify_adapters` 的 9 处生产 include 直接指向权威侧；16 个测试文件继续走转发层。 |
| **WP C 收紧 include 根** | `c0d8a4b3d7` | 51 个模块在 `cmake/modules.json` 里各自声明 `public_headers`（378 行）；`scripts/dev/check_includes.py` 是门禁：跨模块 `#include` 必须指向目标模块声明为公开的头文件。ctest `include_root_policy`。 |
| **评审修正** | 最后一次提交 | 对抗审查发现的一处真实行为变化：产物摘要从 `QFile` 迁到 `std::ifstream` 后，Windows 上非 ASCII 路径不再按 UTF-8 解码——已按仓库惯例改用 `pathFromUtf8`。另恢复被合并掉的验证核心分层守卫，门禁补扫尖括号 include，若干注释与清单更正。明细见 `REVIEW_LOG.md`。 |

文档：`docs/adr/0218-single-digest-and-verify-core.md`；`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成；`docs/repo-layout.md` Modules 一节与相关行。

## 验收结果（对照 GOAL 的 9 条完成门禁：6 条达成，3 条未达成）

| # | 门禁 | 结果 |
| --- | --- | --- |
| 1 | 摘要实现唯一：`git grep -l -E '(class\|struct\|namespace) [A-Za-z_]*(Sha256\|SHA256)' -- src` | **达成**：仅 `src/platform/digest.h`；`test_digest_unification` 6/6 |
| 2 | 每个被修改模块 `build_module.py <module>` 退出码 0，定向测试 100% | **未达成**：16 个注册表模块构建全部退出码 0，但定向测试是 914/919 与 929/937——失败项全部是上面的基线红测试，不在本轨写权限内 |
| 3 | `test_verify_core_unification`；`ctest -R 'verify\|verification\|lattice\|repro_bundle'`；`result_lattice` 接入点 | **达成**：6/6；81/81；接入点 7 个文件一个未少 |
| 4 | `check_includes.py --json`、`modules.py check`、`ctest -R '^module_registry$'` | **达成**：退出码 0，`cross_module_private_includes=0`（声明前 1542）；退出码 0（51 模块 / 223 条边）；100% |
| 5 | 既有定向套件全绿；`local-gate.sh --fast` 退出码 0 | **未达成**：定向套件的失败是基线红测试；`local-gate.sh --fast` 退出码 1（`node`、`translations` 两步，见顶部标注；configure / build / ctest / words / github 五步通过） |
| 6 | ADR 存在；module-map 再生成且一致 | **达成** |
| 7 | PR_BODY 三项声明；`.github` 零差异 | **达成** |
| 8 | 三份独立审查写入，P0/P1 = 0 | **未达成（按字面）**：三份审查已写入，P0 = 0；P1 共 5 条，4 条已修，1 条（门禁 2 的 100%）未修——根因与门禁 5 相同 |
| 9 | GOAL.md 不可判定词 = 0 | **达成**：0 |

**定向测试明细（最终树）**

- 评审修正后重跑：86 个可执行文件、998 条用例，990 通过 / 8 失败——8 条正是上面的基线红测试，没有新增。
- 新增的两个测试、全部 `test_verifier_*` / `test_verification_*` / `test_verify_*` 通道全绿。

## 未完成工作包

无。三个工作包都已实现、构建、测试并提交。

需要直说的一点：完成门禁 9 条里有 3 条没有达成（第 2、5、8 条），所以这不是一个全绿的门禁。三条共用同一个根因——基线提交上就存在的失败，且都在本轨写权限之外。修复它们需要暂存 pi SDK（一次联网构建，且 `pi/**` 对本轨只读）、翻译其他功能的 17 条字符串（`.ts` 不在写权限内），以及修改别的模块所有的测试与代码。

## §6 留待后续的债务（REVIEW.md §6 其余项，本 PR 不处理）

- **Qt 作为 SHA-256 的第二个提供方**（见顶部标注；完整清单 `BASELINE.md` §1c）。`tools/sha256.{h,cpp}`（样例铸造工具，在 `src/` 之外）也是一份独立拷贝。
- `qgis_core` / `qgis_gui` 两个巨石（约 66% 代码量）。
- `operators ↔ processing` 双向包含（`operators → processing` 446 条、`operators → operators_core` 290 条跨模块 include，现已全部声明为公开，方向问题原样保留）。
- root `add_subdirectory` 顺序造成的 58 条前向引用（本 PR 的 `sicnu_verifier` INTERFACE 别名又依赖其中一条：它链接的 `sicnu_verification` 在根脚本里更晚出现，CMake 在生成期解析）。
- 跨目录源文件编译：`digest.cpp` 现在被编入 16 个库目标（含它自己的 `sicnu_platform`）和 3 个测试目标——比 11 份实现好，但仍是“一份源码多处编译”的既有惯例，不是一份链接产物。
- 测试直接编译生产源码（451 个重栈 + 265 个）；`test_output_crypto`、`test_export_archive`、`test_digest_unification` 仍直接编译 `output_crypto.cpp` / `artifact_digest.cpp`。
- 上游 `src/core` 的 `qgsauthcrypto` 不迁移。
- `src/data/internal/network_probe.h` 是一个有文档的宿主↔模块接缝，却放在 `internal/` 下；本 PR 以一行显式声明放行（D-021），应把它挪到公开名称下。
- 四个被多个模块共同声明的目录（`src/app`、`src/operators`、`src/processing`、`src/workflow`）里，未配对的头文件没有归属；门禁按“同目录家族 / 显式声明”规则判定（D-020），根治需要拆分模块目录。
- `processing` 模块声明了 146 个嵌套公开头文件——说明它的面太宽，而不是门禁太松。
- 门禁看不到的范围：`tests/` 不扫描；同目录相对 include 跳过；通过各目标自己的 include 目录（`src/core`、`external/`）到达的头文件不在门禁内；55 个没有任何已注册目标编译的文件里的 59 条 include 无法归属（计数但不判定）。
- `scripts/dev/README.md` 的工具表还没有 `check_includes.py` 条目（该文件不在本轨写权限内）。
- `src/verify/` 的转发层与 7 个摘要薄包装是为兼容而保留的中间层；待所有调用方改指权威侧后可删。
- 上述 8 条基线红测试与 `local-gate --fast` 的两步失败。

## 写权限说明

122 个变更文件里，绝大多数落在 GOAL 列出的写权限范围内。以下是超出枚举清单、但已被记录的决定：

- **因删除旧文件而必须修的引用（D-011）**：`docs/verification/INTEGRATION.md` 的 `DigestProvider` 行（指向被删除的 `src/geospatial/util/sha256.h`）；`tests/test_grader_schema.cpp` 的行为引脚重写；`tests/test_mixed_swarm_w4_41.cpp`、`tests/test_mixed_swarm_w4_49.cpp` 的源码文本引脚；`tests/test_r33_t04_verdict_stamp.cpp` 的测试标题；`src/geospatial/io/finalize_manifest.h` 的注释。
- **模块 `CMakeLists.txt` 改了源文件列表**（GOAL 只写了“include 目录声明”）：删除各模块的 `.cpp` 后，`digest.cpp` 必须编入各目标（D-002）。
- **`sicnu_verification` 加了 PIC、`sicnu_verifier` 移入 `excluded_targets`**（D-019）：无源的 INTERFACE 库没有构建系统目标。
- **评审修正**触及 `src/operators/framework/artifact_digest.cpp`（GOAL 点名的文件）、`src/verification/`（在清单内）、`src/platform/digest.h`、`scripts/dev/check_includes.py`（均在清单内）。

## 评审

三份独立只读评审（基线审计复算、对抗审查、标准 / 规格 + 门禁核验）：P0 = 0；P1 = 5 条，4 条已修，1 条未修（门禁 2 的严格读法，根因在基线）；P2 / P3 已修或已论证。逐条明细见 `.planning/arch-debt-layer1-digest-verify-include-202612/REVIEW_LOG.md`。

**不要合并**（按 GOAL：仅创建 PR，不读取检查状态）。
