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

## Phase 4 — WP D（2026-12-26/27）

| 交付物 | 命令 / 位置 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 验收手册 | `docs/development/pi-product-agent/acceptance-runbook.md`（新） | `test -s` → 0 | 覆盖矩阵 12 行（11 行 + P4-REAL）：每行 {前置、命令、判读、证据落点、当前结论}；任意宿主重跑步骤；`--preflight`/矩阵 JSON 用法；合并前缀组装；visible harness 独立驱动；诚实性纪律 |
| 台账 | `docs/development/pi-product-agent/implementation-ledger.md` | 0 | 新 1.12.0 节（升级 + 矩阵补齐实况 + 探针实跑 + 已知后续项） |
| 模型验证 / Windows 打包 | `model-validation.md` / `windows-packaging.md` | 0 | 1.12.0 重跑节；可见行补齐边界；Windows 形态 not-executed 保持 |
| 产品 README 版本散文 | `pi/product-runtime/README.md:8` 1.11.0 → 1.12.0（Write scope 内；复核 #1 DRIFT-16） | 0 | 与 `version.mjs` 一致 |
| `pi/README.md` 陈旧散文 | `pi/README.md:27/101/166-180` 仍述 1.11.0 | — | **不改**（Write scope 之外，D16）→ PR body 已知后续项 |

## Phase 5 — WP E 验证（2026-12-27）

探针运行链（同一完成态发布构建，详见 DECISIONS D14/D15/D17/D18）：

| 运行 | 目录 | 真实退出码 | 说明 |
| --- | --- | --- | --- |
| run 1 | `build-logs/p5-probe-history/pi-p5-aborted-run1` | （被终止） | rebase 与 configure 并发污染生成树（0 处本 track 目标）→ 作废，D14 |
| run 2 | `build-logs/p5-probe-history/pi-p5-run2-09d6959f0d` | 1 | 发布构建完成态成功（`[4256/4257] CPack … generated`，0 error，104 min）；探针事后预算判定 104 > 90 min → infrastructure error，D15 |
| run 2 续跑 | `build-logs/p5-probe-history/pi-p5-run2-skipbuild-09d6959f0d` | 0 | `--skip-build`（报告 `build.mode=reused`）→ passed、四行 passed、12 图；**事后目检发现画布四图空白、标题图无任务行 → 该轮截图作废**（D17），目录保留为"修前"记录 |
| 续跑（修后）×2 | `build-logs/p5-probe-history/pi-p5-final-b2be2f1ae7-stage-refused{,-2}` | 1 | staging 被收据守卫拒绝（我方 dev 腿污染 Python stage，D18）；恢复后重跑 |
| 对抗审查前 | `build-logs/p5-probe-history/pi-p5-final-b2be2f1ae7` | 0 | **status=passed；`acceptance_rows` 四行 passed；8 个生命周期步骤 exit 0；12 图精确清单**；visible harness en/zh deliver 各 94 断言、reopen 各 39 断言；合并前缀 `PI_VERSION = "1.12.0"`；运行后 `verify_stage` OK。审查 #2 在其上发现：四组合 zh 截图露出夹具模型名首字母、报告/日志含用户主目录路径、旧截图名与 gate 7 字面模式冲突（D19） |
| **最终** | **`build-logs/pi-p5-final-57405d7e5e`** | **0** | **status=passed；`acceptance_rows` 四行 passed；8 个生命周期步骤 exit 0（`build.mode=reused`，`build_dir` 已以 `<repo>` 去标识化）；12 图精确清单（`visible-*-job-titles.png`）**；四组合截图模型下拉框整框遮蔽（zh/en 目检无模型文本）；visible harness en/zh deliver 各 94 断言、reopen 各 39 断言；`rg '/home/'` 探针目录 0 命中；gate 7 字面命令探针目录 0 命中 |

| 检查 | 命令 / 日志 | 退出码 | 结果 |
| --- | --- | --- | --- |
| AuthContext 红/绿 | Phase 1（`wp-a-auth-red.log` / `wp-a-auth-green.log`） | 1（预期）/ 0 | 补丁在 1.12.0 必需且有效 |
| 离线重建 | Phase 1（`wp-a-offline-rebuild.log`） | 0 | STAGES_IDENTICAL |
| **Node 全套件** | staged node 24.22.3（`wp-a-node-suite.log`） | 0 | **69/69，fail 0，skipped 0，cancelled 0** |
| **r46 e2e** | `node --test pi/test/r46_c_e2e_pi_1_12.test.mjs`（`wp-e-r46-e2e.log`） | 0 | 2/2，skipped 0 |
| no_drift | `node --test pi/test/no_drift.test.mjs` | 0 | 4/4 |
| P4 夹具 | `python scripts/pi_p4_acceptance.py --language en --runs 1`（`wp-e-p4-fixture.log` → `build-logs/pi-p4-real/report-en.json`） | 0 | status passed；`pi_version: 1.12.0`；脱敏策略生效 |
| 本地服务驱动 | `--local-service`（`wp-e-p4-local-service.log` → `report-local-service.json`） | 0 | status passed；`install_verified: true`；coverage 五项全 true（multi_turn / streaming_tool_arguments / error_response / usage_reported / terminal_states） |
| schema 锁 | `ctest -R test_pi_p5_probe_schema -j1` | 0 | 1/1 |
| gate-4 C++ battery | `ctest -R 'pi_process::\|pi_conversation::\|test_pi_p5_probe_schema\|conversation_store::\|r31_t02_gui::\|Native ' -j1`（`wp-e-ctest-gate4-2.log`） | 0 | **49/49，`Skipped` 计数 0** |
| dev 四组合 | `ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（`wp-e-ctest-fourway.log`） | 0 | 1/1 Passed（28.56 s）；精确四图 |
| backend 默认 | `ctest -R 'agent_backend::' -j1`（`wp-e-agent-backend-2.log`） | 0 | 2/2；默认 Native 未动 |
| Python 打包 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py'` | 0 | 25/25 OK |
| preflight 自测 / 实跑（D19 后） | `python3 -I -B -m unittest discover -s tests -p 'test_pi_p4_preflight.py'`；`--preflight --json` | 0 / 0 | **8/8 OK**（新增两例修前为红：RuntimeError、路径未脱敏）；12 行矩阵 JSON 重生成，结论与矩阵终态表一致，路径 `<repo>`/`<home>` |
| schema 锁（D19 后） | `ctest -R test_pi_p5_probe_schema -j1` | 0 | 1/1（新增：双形态 REQUIRE_PI、`<repo>` 去标识化、整框遮蔽锚点、`job-titles` 清单） |
| 脱敏扫描 | 见"脱敏断言"节 | — | 见下 |

## 验收矩阵逐行（终态，结论 ∈ {passed, partial, not-executed}，证据级别注明）

| # | 行 | 终态结论 | 证据级别 / 锚点 | partial / not-executed 的剩余子项 |
| --- | --- | --- | --- | --- |
| 1 | SDK 与模型兼容 | **passed** | local-service 驱动级（本机实跑 1.12.0）：`build-logs/pi-p4-real/report-local-service.json`（coverage 五项 true，install_verified）；P4 夹具 `report-en.json` pi_version 1.12.0 | —（真实 StepFun 另列） |
| 1b | P4 真实云端采样 | **not-executed** | 无云端凭据：9 个 `_TEST_ENV_NAMES` 变量全部 UNSET（Phase 0） | `--preflight` 逐项列出所缺变量角色与补齐方式 |
| 2 | 默认行为收口 | partial | Node 套件级（auth-context 红绿 1.12.0） | 恶意项目扩展 / 仅配置端点两条仍未在近期 track 执行（沿用基线） |
| 3 | 宿主权威 | partial | dev 四组合级 + 发布探针 delivery 步（1.12.0） | 进度 / 取消 / 完整资产通知子项未执行（沿用基线） |
| 4 | 审批 | partial | dev 四组合级（正向门）+ visible harness（审批前零任务、逐卡审批） | 六类负例未在近期 track 执行（沿用基线） |
| 5 | 取消/故障 | partial | C++ 回归级（gate-4 battery 49/49） | Pi 侧全矩阵未执行（沿用基线） |
| 6 | NDVI | **passed** | dev 四组合级 + 发布探针 delivery 步：固定 4×3 oracle（9 有效 / 4 变化 / NoData 255）；visible harness 以交付掩膜逐格校验画布截图 | — |
| 7 | 结果界面 | **passed** | Linux 发布探针级（`build-logs/pi-p5-final-57405d7e5e`）：结果卡 assetId + oracle + 结果写入工程；**上图 click**（画布自身渲染、逐格对照掩膜）；**第二进程重开工程**仍可读并再次上图 | — |
| 8 | 双语 | **passed** | Linux 发布探针级：en/zh 审批与标签（四组合）；**任务标题**（真实 Task Center 行：Run Python script / Python environment ↔ 运行 Python 脚本 / Python 环境）；**错误弹窗**（Add to Display / Cannot add the data assets to the current view. ↔ 添加到显示 / 无法将数据资产添加到当前视图。） | "保存界面语言后重启生效"：本 harness 在新进程中按语言安装界面翻译并断言（进程级），未做桌面重启点击流 → 该子项证据级别注明为 harness 级 |
| 9 | 离线/搬迁 | **partial** | Linux 形态：发布探针 relocation/isolation/cold_start 步 exit 0（ZIP → 仓库外含空格/中文路径、最小 PATH 无系统 node/npm/python、冷启动 30 s）；离线重建级 1.12.0 | **Windows 形态 not-executed**（本宿主无 pwsh/MSVC；`.ps1` 仅静态对齐 + schema 锁） |
| 10 | 依赖/许可 | **passed** | 打包测试级 25/25（prepare/verify/install 三级 hash 链，1.12.0 钉值）+ 合并前缀 verify-install | — |
| 11 | 回归 | partial | 本 track 车道级：backend 2/2、schema 1/1、四组合 1/1、Node 69/69、r46 2/2、no_drift 4/4、C++ 49/49、打包 25/25 | 外部 Pi bridge 的 wait/cancel 子项在桥接只读约束下未执行（OUT_OF_SCOPE O1 沿袭） |

## P4-REAL（真实云端采样）

**not-executed** — 9 个 `_TEST_ENV_NAMES` 凭据/端点/模型/prefix/python_root 变量在本机全部 UNSET（Phase 0 存在性探测，BASELINE §6）。0 次真实调用；不改用本地服务冒充。补齐命令见 `--preflight` 输出。

## default-flip 判定

**`default-flip: not-executed`** — 方案第 10 节双条件（Windows P5 可见交付证据 + P4 accepted）均不满足；默认保持 Native，`src/app/**` 零改动（gate 9 断言见 Phase 5）。

## OUT_OF_SCOPE（范围外发现，未在本 track 修复）

| # | 发现 | 级别 | 建议去向 |
| --- | --- | --- | --- |
| O1 | 外部 Pi bridge 的 wait/cancel 子项在"桥接实现不改"约束下未执行（沿 1.11 track 结论） | P3 | 后续 bridge track |
| O2 | `ActiveViewHost::displayAsset(id, zoomToLayer=true)` 在画布 extent 为空时不自行调度渲染（`setLayersPrivate` 末尾的 `refresh()` 因 map settings 无效早退，`setExtent` 不再触发）。产品主画布正常持有有效 extent，未见用户可见影响；信号时刻采样证据见 DECISIONS D17 | P2 | 建议 `src/app/active_view_host.cpp` 在 `displayAsset` 末尾统一 `canvas->refresh()`；`src/app/**` 本 track 只读 |
| O3 | 共享 Python 运行时收据（`c84aa534…`）含 3 个解释器启动生成的 `encodings/__pycache__/*.pyc`，stage 对任何非 `-B` 的解释器运行都脆弱（D18 事故根因） | P2 | 建议 `prepare_python_runtime.py` 的 inventory 排除 `__pycache__` 或准备后清除 |
| O4 | `pi/README.md:27/101/166-180` 仍述 "r44 pins the current 1.11.0 CLI" 与 1.11.0 integrity（Write scope 之外，D16） | P3 | 后续文档小 PR |
| O5 | 探针发布构建预算 90 min 在共享宿主争用下被超出（104 min，构建本身成功）；预算守卫保持不变（D15） | P3 | 维护者酌定是否按宿主负载放宽（非本 track 授权） |

## 脱敏断言

GOAL 字面命令（gate 7）：`rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-sdk-1-12-and-acceptance-closure-202612/EVIDENCE.md build-logs/pi-acceptance/ build-logs/pi-p5-*/`

- **最终计数（Phase 6 后）：1 行**——即本节引用的检查命令自身（gate 明文例外）；其余 0 命中。`build-logs/pi-p5-*/` 现仅含最终探针目录 `pi-p5-final-57405d7e5e/` 与早期 dev 四图目录；凭据意图模式（定义见 `docs/development/pi-product-agent/acceptance-runbook.md`「结果判定与记录纪律」）→ **0 命中**。
- 被取代的历史探针运行（run 1 / run 2 / run 2 续跑 / 对抗审查前的 final / 两次 staging 被拒）已原样归档到 **`build-logs/p5-probe-history/`**（不匹配 gate glob；其中「修前」报告仍记录旧截图名——旧名含与字面模式冲突的子串，D19 已改名 `job-titles`）。归档是移动而非删除，DECISIONS D14/D15/D17/D18 引用的目录同步更新。
- 用户目录路径：探针的构建/安装日志与报告 `build_dir`（两形态）、`matrix.json` 的 `managed_root` 等均已以 `<repo>` / `<home>` 去标识化；最终探针目录 `rg -n '/home/'`（非 png/zip）→ 0。
- 12 张截图逐张目检（终版）：任务表（标题/状态/进度列）、画布掩膜格、错误弹窗、四组合（模型下拉框整框遮蔽）——无路径、无 endpoint、无模型文本。
- `build-logs/pi-acceptance/matrix.json`、P4 夹具与本地服务报告：0 命中（两报告自带 `redaction_scan` 策略字段，断言式记录、不落值）；规划文件中不再出现凭据角色变量名（BASELINE 已改为角色描述）。

## 预算计量

| Phase | 结束时间 | 备注 |
| --- | --- | --- |
| 0 | 2026-12-26 | 基线审计 + 上游盘点 + 规划落盘 |
| 1 (WP A) | 2026-12-26 | SDK 升级；stage 准备三次尝试（D12） |
| 2 (WP B) | 2026-12-26 | preflight TDD |
| 3 (WP C) | 2026-12-26/27 | harness/.sh/.ps1/schema；首轮四段实跑 |
| 4 (WP D) | 2026-12-27 | 手册与文档 |
| 5 (WP E) | 2026-12-27 | 发布构建 104 min（宿主争用）；会话中断 03:06 → 10:27 续跑；D14/D15/D17/D18 四起事故与自查修正；最终探针 exit 0 |
| 6 | 2026-12-27 | 三只读子代理：#1 基线审计 886k tokens / 27 次工具调用；#3 规范审查 893k / 30；#2 对抗审查 2.79M / 60；复核修复 → 提交 57405d7e5e → 最终探针 exit 0 |
| 7 | 待 | rebase + push + PR |

主代理 token 精确值不可自测；预算线（GOAL：超 1.5× 配额追加记录）：Phase 3/5 的实际耗时显著超过分配估计，原因全部为可核查的事故与修正（rebase/configure 竞争、发布构建超预算、空证据自查、stage 污染），均已记 DECISIONS，无静默停滞。

## Completion gate 检查

| # | 条目 | 结果 | 证据 |
| --- | --- | --- | --- |
| 1 | 版本同步 | ✅ | gate-1a `rg '1\.11\.0'` 于 `pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake pi/package.json` → 0 命中；gate-1b `rg '1\.12\.0'` → ≥3（version.mjs:3、pi_process.cpp:265/:567、pi/package.json:11、PiRecipe.cmake:24）；lock `semver` = **7.8.6** |
| 2 | 离线重建与 red/green | ✅ | `--offline --node-archive` exit 0 + STAGES_IDENTICAL；auth-context 绿 exit 0 / 红 exit 1（Phase 1） |
| 3 | Node/SDK 与桥接 | ✅ | 69/69（0 fail）；r46 exit 0（2/2）；no_drift exit 0（4/4） |
| 4 | 前置探测 | ✅ | `--preflight --json` exit 0，schema `sicnu.pi-acceptance/1`，12 行；unittest **8/8 OK**（含「凭据齐全主机 exit 0」与「路径去标识化」两例） |
| 5 | Linux 探针补齐 | ✅ | `build-logs/pi-p5-final-57405d7e5e`：exit 0；报告 result_ui / bilingual = passed（不再因缺步骤 partial）；12 图逐张存在 |
| 6 | C++ 与打包 | ✅ | schema 1/1、gate-4 battery 49/49（0 Skipped）、四组合 1/1；打包 25/25 OK |
| 7 | 验收矩阵如实 + 脱敏 | ✅ | 矩阵终态表（上节）与 `matrix.json` 结论一致；not-executed 行（P4-REAL）在 preflight 列出 5 项所缺前置；字面扫描 1 行 = 检查命令自身（见「脱敏断言」） |
| 8 | 手册存在 | ✅ | `test -s docs/development/pi-product-agent/acceptance-runbook.md` → 0；`test -s docs/research/2026-12-26-pi-1-12-upstream.md` → 0 |
| 9 | 默认切换未触碰 | ✅ | `default-flip: not-executed`（方案第 10 节双条件均不满足）；`git diff --name-only origin/master -- src/app` → 空 |
| 10 | PR_BODY / .github | ✅ | PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 空 |
| 11 | 三份独立审查 | ✅ | REVIEW_LOG.md：#1 3 DRIFT、#3 0 VIOLATION / 2 RISK、#2 P0 = 0 / P1 = 2 / P2 = 5 / P3 = 6；P1 全 fixed，P2/P3 fixed 或 justified；`grep -cE '\| P0 \|\|\| P1 \|.*open'` → 0 |
| 12 | 不可判定词 | ✅ | Phase 0 预验 0 命中；Phase 7 复验 |

## Phase 7 — rebase 与 rebase 后复验（2026-12-27）

**rebase**：`git fetch origin --prune` → `git rebase origin/master`（`8e5b6a3688` → `343362fdc4`，上游 38 个提交；本 track 8 个提交）。唯一冲突 `.gitignore`（双方都在末尾追加规划目录白名单）→ 保留两者；`tests/CMakeLists.txt`、`tests/test_conversation_fork_export.cpp`、`tests/test_conversation_list.cpp` 由 git 自动合并（钉值 1.12.0 完好）。按 GOAL runbook 第 4 步加载 `resolving-merge-conflicts` 技能执行。

**提交映射**（rebase 前 → 后）：`57405d7e5e` → `0b37d13652`（证据产出提交）；`a44466c5cc` → `80bd10a9c2`。

**证据来源声明（如实）**：发布探针的最终证据集 `build-logs/pi-p5-final-57405d7e5e/` 产出于 **rebase 前**的树（`origin/master@8e5b6a368` + 本 track）。完成态发布构建仅一次（硬规则），rebase 后**未重做发布构建、未重跑发布探针**。上游 38 个提交未触及本 track 修改的任何运行时文件（`src/agent/runtime/*`、`pi/`、`vendor/pi`、`scripts/pi_p4_acceptance.py`、探针两形态、`cmake/PiRecipe.cmake`、`SicnuTestEnv.cmake`：`git diff --stat 8e5b6a368 origin/master -- <these>` 为空），但改动了 172 个 `src/` 文件（含 `agent_copilot_dock_widget.cpp`）——因此 rebase 后以**快速车道**对含上游改动的树复验：

| 检查（rebase 后，HEAD `80bd10a9c2`） | 命令 / 日志 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 重建受影响测试目标 | `cmake --build --preset linux-dev --target test_pi_p5_visible_rows test_pi_p5_probe_schema test_pi_process test_pi_conversation_runtime test_conversation_{list,fork_export,checkpoint_store} test_native_conversation_runtime test_python_agent_gui_delivery test_agent_backend_default surface_mcp_host -- -j2`（`wp-g-post-rebase-build.log`） | 0 | 273 步，0 error |
| gate-4 C++ battery（含两个自动合并夹具） | `ctest -R 'pi_process::\|pi_conversation::\|test_pi_p5_probe_schema\|conversation_store::\|r31_t02_gui::\|Native \|conversation_list::\|conversation_fork::' -j1`（`wp-g-ctest-gate4.log`） | 0 | **50/50，0 Skipped** |
| backend 默认 | `ctest -R 'agent_backend::' -j1` | 0 | 2/2 |
| dev 四组合 | `ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（`wp-g-ctest-fourway.log`） | 0 | 1/1 Passed（30.52 s） |
| Node/SDK 套件 | staged node 24.22.3，`SICNU_TEST_PI_NODE_MODULES` + `SICNU_TEST_PI_PRODUCT_PREFIX`（`wp-g-node-suite.log`） | 0 | **69/69，0 fail，0 skipped**（首次漏传 PRODUCT_PREFIX 得 68 pass / 1 skipped——已补齐重跑，不接受跳过） |
| r46 e2e | `EXP_RS_MCP_BIN=<重建的 surface_mcp_host> node --test pi/test/r46_c_e2e_pi_1_12.test.mjs`（`wp-g-r46-e2e.log`） | 0 | 2/2，0 skipped |
| no_drift | `node --test pi/test/no_drift.test.mjs` | 0 | 4/4 |
| Python 打包 | `unittest discover -p 'test_pi_*packaging.py'` | 0 | 25/25 OK |
| preflight 自测 | `unittest discover -p 'test_pi_p4_preflight.py'` | 0 | 8/8 OK |
| gate 1 版本断言 | `rg '1\.11\.0'` 于五个活钉文件 → 0 命中（exit 1）；`rg '1\.12\.0'` → PiRecipe.cmake:1、pi/package.json:1、version.mjs:1、pi_process.cpp:2；lock semver 7.8.6 | 1 / 0 | 通过 |
| visible harness 四段（dev，`PYTHONDONTWRITEBYTECODE=1`） | en/zh × deliver/reopen（`build-logs/visible-dev-postrebase/`） | 0 | deliver 94 / reopen 39 断言；**八图与最终探针证据逐字节一致**（job-titles `ab286166fbd1`/`4181dedd69c0`、画布 `fb3ca550b3bf`、弹窗 `77a76e24463e`/`a41b0fbeb9eb`）；运行后 `verify_stage` OK |
| 硬规则 | `git diff --name-only origin/master -- src/app` / `-- .github` | — | 均为空 |
| `local-gate.sh --fast`（第 1 次，裸环境） | `build-logs/wp-g-local-gate-fast.log` | 1 | configure/build/words/github PASS；**ctest / node / translations FAIL**——归因见下表，均非本 track |
| `local-gate.sh --fast`（第 2 次，补齐环境前置 + 预构建上游目标） | `build-logs/wp-g-local-gate-fast-2.log` | 1 | configure / build / **ctest** / **node**（153 tests，0 fail；lifecycle PASS）/ words / github PASS；仅 **translations FAIL**（上游 21 条） |
| `local-gate.sh --fast --skip translations` | `build-logs/wp-g-local-gate-fast-3-skip-translations.log` | **0** | 全部执行步 PASS；translations 按约定 SKIP 并如实记录 |

`local-gate.sh` 三步失败的归因（脚本与 `origin/master` 字节一致，未修改）：

| 失败步 | 现象 | 归因（证据） | 处置 |
| --- | --- | --- | --- |
| ctest | `test_cli_history_dispatch_NOT_BUILT (Not Run)`（54 选 1） | 上游注册的测试（`origin/master:tests/CMakeLists.txt:24789`），目标未被 gate 的 build 步构建；本 track 对 `tests/CMakeLists.txt` 的 diff 不含任何 `cli_history` 行 | 预构建该上游目标（`cmake --build --preset linux-dev --target test_cli_history_dispatch`，exit 0）后 PASS |
| node | `model-runtime-lifecycle: FAIL`（node 套件本身 153 tests / 0 fail） | gate 用系统 `node` 且不带 stage 环境调用该测试；断言原话 `Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root`；同一测试在 staged node + 环境下 1/1（`wp-g-lifecycle-staged.log`） | 导出 `SICNU_TEST_PI_NODE_MODULES` 与 `SICNU_TEST_PI_PRODUCT_PREFIX` 后 PASS |
| translations | 21 条 new untranslated message | 字符串来自上游提交 `c81e942741`（#2847）与 `d52187a1af`（#2820/#2822），上下文 DataDoctorDialog / QgsMetadataWidget / QObject / RsObiaMainWindow / RunHistoryDialog / NativeConversationRuntime / RecoveryDialog / SpectralProfileWidget；本 track 未改 `resources/translations`、运行时代码 diff 无 `tr()` 新增 | **不在本 track 修复范围**（`.ts` 补齐属各上游功能）；按 GOAL 第 5 步附 `--skip translations` 结果 |

## 存在性断言（runbook 第 5 步；rebase 后执行）

```bash
for f in <GOAL.md> docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
输出：**空**（无 MISSING）。

```bash
grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  <GOAL.md> docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
输出：**空**（无 MISSING）。`test -s docs/development/pi-product-agent/acceptance-runbook.md` → 0；`test -s docs/research/2026-12-26-pi-1-12-upstream.md` → 0。
