# EVIDENCE — pi-sdk-1-12-and-acceptance-closure-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。SDK 版本：**1.11.0 → 1.12.0**。No CI：本文件不引用任何远端运行/检查状态。

## Phase 0 — 基线审计 + 前置自检（2026-12-26）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | origin/master = `8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`；`git log 8e5b6a368..origin/master` 空 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | 2 个（#2882 29 文件 / #2883 57 文件）；重叠仅 `.gitignore`（DECISIONS D1） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.12.0 dist.integrity dist.tarball dependencies engines --json`（存档 `.build/pi-1-12-research/`） | 0 | 见 BASELINE §3；tarball 本地 sha512 重算 MATCH |
| CHANGELOG | raw.githubusercontent `packages/coding-agent/CHANGELOG.md` @ main | 0 | [1.12.0] 仅 Changed(2)/Fixed(2)，无 Breaking Changes（BASELINE §3.3 逐字） |
| tag commit | `gh api repos/earendil-works/pi/git/refs/tags/v1.12.0 --jq .object.sha` | 0 | `145f6b3a1f9239e82e587ad60a17290227ae1b55`（type=commit） |
| 补丁锚点 | tarball 解包 grep -cF × 7 | 0 | 7/7 恰好一次；dist 两文件 sha256 与 1.11.0 before_sha256 相同；上游 AuthContext 0 命中（BASELINE §3.4） |
| 源补丁面 | 源归档解包 sha256sum model-runtime.ts | 0 | `2233e028…` = manifest upstream_source_sha256（字节不变） |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → `.ps1` 静态对齐 |
| stage 目录 | `build-managed` / `pi18-stages` / `pi17-stages` | 2 | 均不存在 → 全新备齐 |
| 凭据存在性 | bash 逐变量 `[ -n "${!v+x}" ]`（只判存在） | 0 | 9 个变量全部 UNSET → P4 真实采样照旧 not-executed |
| worktree | `git worktree add … -b zcode/pi-sdk-1-12-and-acceptance-closure-202612 origin/master` | 0 | 建立于 `8e5b6a368` |
| 白名单自检 | `git check-ignore -v .planning/pi-sdk-1-12-and-acceptance-closure-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |
| GOAL 不可判定词 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" …/GOAL.md \| grep -vc "grep -E"` | 0 | 0 命中（gate 12 预验） |

### git status --porcelain（首次 commit 前）

```text
 M .gitignore
 A .planning/pi-sdk-1-12-and-acceptance-closure-202612/{BASELINE,DECISIONS,EVIDENCE,GOAL,PLAN,PR_BODY,REVIEW_LOG}.md
```

首次 commit：`53bf5ebf65`（.gitignore 白名单 + 规划文件；`git check-ignore` 无 `-v` 形式 exit 1）。

## Phase 1 — WP A（2026-12-26）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| lock 重命名 | `git mv vendor/pi/pi-1.11.0-runtime.lock.json vendor/pi/pi-1.12.0-runtime.lock.json` | 0 | R 状态 |
| vendor package.json/manifest | python 编辑 deps→1.12.0；manifest `upstream` 块四字段（version/commit/tarball/integrity） | 0 | patch 文件与全部 sha256 零改动（dist/source 逐字节不变，BASELINE §3.4） |
| npm lock 重生成 | `cd vendor/pi && npm install --package-lock-only --ignore-scripts` | 0 | lockfileVersion 3、122 条、包集零增减；semver 7.8.5→**7.8.6**、8 个 pi-*→1.12.0 |
| 闭包钉值核对 | diff 1.11/1.12 lock 包集 | 0 | `semver@7.8.6` integrity `sha512-9lpSSU4M…` 与 registry 一致 |
| **stage 准备** | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk --cache-dir build-managed/pi-cache`（attempt1 read-timeout exit 1；attempt2 SSL EOF exit 1；attempt3 **exit 0**，`wp-a-prepare-warm{,2,3}.log`） | **0** | Pi 1.12.0 / Node 24.22.3 / 16,307 文件 / 121 包；patched after-hash 与 1.11.0 相同（f6f59a72…/93d1b7c0…）；D12 |
| **离线重建** | `--destination build-managed/pi-sdk-offline-check --offline --node-archive build-managed/pi-cache/node-v24.22.3-linux-x64.tar.gz` | **0** | 通过；两 stage 全文件 sha256 对比 **STAGES_IDENTICAL (byte-for-byte)** |
| 产品 stage | `prepare_pi_product.py --destination build-managed/pi-product --sdk-stage …` + `--verify-stage … --sdk-stage …` | 0 / 0 | wrapper 完整性与 SDK receipt 绑定通过 |
| 合并前缀 | 手工合并三根 + `--verify-install build-managed/pi-install` | **0** | "Complete installed Pi SDK and product wrapper integrity passed"（managed-env 重备后复验仍 0） |
| **AuthContext 绿** | `SICNU_TEST_PI_NODE_MODULES=… staged-node --test pi/product-runtime/test/auth-context.test.mjs`（`wp-a-auth-green.log`） | **0** | 1/1 pass |
| **AuthContext 红** | stage 副本 + npm tarball 还原两文件（sha256 与 before_sha256 逐一相等 2c049cc0…/79ad8ddd…）+ 同测试（`wp-a-auth-red.log`） | **1（预期失败）** | "Ambient OpenAI environment must not authorize a built-in provider"——补丁在 1.12.0 必需且有效 |
| 受管环境 | `bash scripts/ci/prepare_managed_env.sh`（`wp-a-managed-env.log`） | **0** | prepared: python-runtime；verified: pi-sdk、pi-product |
| **Node 全套件** | staged node 24.22.3 `--test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`（`wp-a-node-suite.log`） | **0** | **69/69，0 fail，0 skipped，0 cancelled**——wrapper 对 1.12.0 零改动（D13 派生夹具按预期零编辑） |
| no_drift | staged node `--test pi/test/no_drift.test.mjs` | 0 | 4/4 pass |
| 打包测试 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py'` | **0** | **25/25 OK**（首轮 1 error：`test_pi_runtime_packaging.py` 钉值锁名/commit/archive_sha256 未随升级移动——已同步，D11） |
| **gate 1a** | `rg -n '1\.11\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake pi/package.json scripts/prepare_pi_runtime.py` | **1（0 命中）** | 通过 |
| **gate 1b** | `rg -n '1\.12\.0' …` | 0 | 4 命中（version.mjs:3、pi_process.cpp:265/:567、pi/package.json:11）≥3 |
| **gate 1c** | lock semver | — | **7.8.6** ✓ |
| 桥接对端 | `cd pi && npm ci --ignore-scripts` | 0（版本探测行 exit 1 为 require ESM 探针误用，包本身 1.12.0 已装） | added 121 packages in 50s；CLI = 1.12.0 |
| configure | `cmake --preset linux-dev`（含 60s 资源日志 `build-logs/build-resource-monitor.log`） | 见 build-logs/configure-1.log | 结果随 Phase 3 记录 |

## Phase 2 — WP B（2026-12-26）

TDD：`tests/test_pi_p4_preflight.py` 先行（红：`main_with_argv` 不存在），实现后全绿。

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 自测 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_p4_preflight.py' -v` | **0** | **6/6 OK**（exit 0 恒定、schema 键集、not-executed 必附所缺前置、凭据值/变量名脱敏、presence-only 语义、bogus stage 不算满足、verdict 与 runnability 分列） |
| 实跑（无前置） | `python3 -I -B scripts/pi_p4_acceptance.py --preflight --json` | **0** | 12 行矩阵 → `build-logs/pi-acceptance/matrix.json`（schema sicnu.pi-acceptance/1）；每行结论/证据级别/host_runnable/missing+remedy |
| 修复轮 | `--json` 旗标缺失、preflight 在语言校验后被拦、`stages` 布尔化导致 `stage_ready` 恒真、`credential_missing` 作用域、测试传参含 prog 名——5 处，均由自测捕获后修复 | — | 最终 6/6 + CLI 实跑一致 |

期间修复缺陷记入上表；preflight 行表实现见 `scripts/pi_p4_acceptance.py::preflight_rows`（记录结论 + 实时探测分离，D8）。

## Phase 2 — WP B（待填）

## Phase 3 — WP C（2026-12-26/27）

TDD：`tests/test_pi_p5_probe_schema.cpp` 新 SECTION 先行（失败断言：两形态缺 visible 行不变量 → 红），再实现 `.sh`/`.ps1`/harness。

| 检查 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 新 harness | `tests/test_pi_p5_visible_rows.cpp`（deliver/reopen 双相、`SICNU_PI_P5_VISIBLE_*` 契约、shell 接线镜像 main_window_docks.cpp:1025-1035、QgisDesktopWindow tr 上下文；任务标题走真实 `RsJobPanel` 行文本 + 任务表截图；画布离屏 show → 等 `renderComplete` → 抓图逐格对照掩膜文件） | — | 代码就位（D17 修正后） |
| CMake 注册 | `tests/CMakeLists.txt`：`sicnu_add_test(test_pi_p5_visible_rows … TEST_PREFIX "visible_rows::")` + 链接产品同款 `sicnu_geo_rs_shell`（ActiveViewHost + RsJobPanel 所在库）+ 同款 staged-prefix/钉版编译定义（D2/D11/D17） | 0 | shell 库 linux-dev 首建 627 步 exit 0（`wp-c-shell-lib-build.log`） |
| `.sh` 补齐 | visible-rows 步（en/zh × deliver/reopen 四进程）+ `STEP_VISIBLE_ROWS` + 12 图强制清单 + 子项驱动行判定（partial-"无步骤"表述移除） | — | `bash -n` 语法通过 |
| `.ps1` 对齐 | 同款 visible 步 + `$script:VisibleScreenshotNames`(8) + `-SelfTest` 新不变量 + steps 块加 `visible_rows` | — | 静态（无 pwsh 宿主） |
| 静态一致性 | python 双形态键集/锚点比对 | 0 | "STATIC PARITY OK (both forms aligned)" |
| schema 锁扩展 | `test_pi_p5_probe_schema.cpp`：步名 +8 `visible_rows`、payload 键 {exit_code,harness,languages,evidence_dir}、新 SECTION"visible-row close-out invariants are locked in both forms" | — | ctest 见 Phase 5 |
| 首轮构建 | `cmake --build --preset linux-dev --target test_pi_p5_visible_rows test_pi_p5_probe_schema -j2`（`wp-c-build.log`） | 1 | schema 测试三元运算符优先级编译错（`INFO(text == sh ? …)`）——加括号修复 |
| 复建 | 同命令（`wp-c-build-2..10.log`，共 5 轮增量修复，全部由编译/实跑捕获） | 0 | 最终 0 error |
| **schema ctest** | `QT_QPA_PLATFORM=offscreen ctest -R test_pi_p5_probe_schema -j1` | 0 | **1/1 Passed**（两形态 visible_rows 契约锁定） |
| visible-rows dev 实跑（修前，四段） | harness 直接驱动 en/zh × deliver/reopen（`wp-e-visible-*.log`，`build-logs/visible-dev/`） | 0 | 四段 exit 0、八图齐——但事后目检：画布四图字节相同白底、标题图无任务行（D17），**该轮截图不作为证据** |
| **visible-rows dev 实跑（D17 修正后，四段）** | 探针同款 `env -i` 隔离环境直驱 en/zh × deliver/reopen（`build-logs/visible-dev3/log-*.log`） | **0** | **四段全 exit 0**：deliver 94 断言 / reopen 39 断言；真实 `RsJobPanel` 行文本 en=`Run Python script`/`Python environment`、zh=`运行 Python 脚本`/`Python 环境`；画布截图逐格对照交付掩膜（Pillow 独立复核：黑格 5 = 未变化有效像元 5，变化 4 + NoData 3 为白）；错误弹窗标题/正文双语精确断言 |
| **fail-closed 负向实验** | 临时把空白 `QImage` 喂给 `requireCanvasShowsMask`（`build-logs/visible-dev-neg/log-en-deliver.log`） | **42（预期失败）** | `REQUIRE( unchangedColor != changedColor )` → `0 != 0`；随后还原最终版并复建（源文件 sha256 与还原前一致） |
| harness 首轮实跑暴露并修复 | ① catch2 INFO 三元优先级；② 交付输出落 QTemporaryDir 进程退出即删（改工程旁持久目录）；③ governance store 资产未随工程持久（补 mirrorAllAssets 断言 + promote seam + serializer writeProject/readProject 钩子——产品保存/打开路径 main_window.cpp:505 / project_session_boundary.cpp 4a-4b / cli_project_ops loadGovernedProject 同款） | — | 三处均为产品行为接线类缺陷，非 harness 宽松化 |
| gate-4 C++ battery | `ctest -R 'pi_process::|pi_conversation::|test_pi_p5_probe_schema|conversation_store::|r31_t02_gui::|Native ' -j1`（SICNU_TEST_PI_NODE/NODE_MODULES/PRODUCT_PREFIX 注入） | 0 | **49/49，0 Skipped**（首轮缺 SICNU_TEST_PI_NODE 全 Skipped——ctest 记 100% passed 的假象已用复跑消除） |
| dev 四组合 | `ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（受管 env + pi-install 前缀） | 0 | 1/1 passed；**精确四图** fourway-{en,zh_CN}-{native,pi}.png（1.12.0） |
| backend 默认回归 | `ctest -R 'agent_backend::' -j1` | 0 | 2/2（native 默认 + 双向可达；default-flip 未触碰） |

## Phase 4 — WP D（待填）

## Phase 5 — WP E（待填）

## 验收矩阵逐行（终态，结论 ∈ {passed, partial, not-executed}，证据级别注明）

（Phase 5 终验后回填）

## P4-REAL（真实云端采样）

**not-executed** — 9 个 `_TEST_ENV_NAMES` 凭据/端点/模型/prefix/python_root 变量在本机全部 UNSET（Phase 0 存在性探测，BASELINE §6）。0 次真实调用；不改用本地服务冒充。补齐命令见 `--preflight` 输出。

## default-flip 判定

**`default-flip: not-executed`** — 方案第 10 节双条件（Windows P5 可见交付证据 + P4 accepted）均不满足；默认保持 Native，`src/app/**` 零改动（gate 9 断言见 Phase 5）。

## OUT_OF_SCOPE

（待填）

## 脱敏断言

（Phase 5 终验后回填）

## 预算计量

| Phase | 结束时间 | 工具调用（约） | 备注 |
| --- | --- | --- | --- |
| 0 | 2026-12-26 | ~30 | 基线审计 + 上游盘点 + 规划落盘 |
| 1–7 | 待 | — | — |

## Completion gate 检查

（Phase 5/7 逐条回填）

## 存在性断言（runbook 第 5 步）

（Phase 7 回填）
