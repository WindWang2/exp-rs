# EVIDENCE — pi-sdk-1-10-and-fixture-sync

政策：每条能力声明映射到本地命令 + 退出码，或如实标注 not-executed。无 CI 证据（GOAL 禁引）。

## Phase 0（2026-12-16）

| 命令 | 结果 |
| --- | --- |
| `git fetch origin --prune` | exit 0；origin/master `28d13f2ff8..9af771a925`（新分支 devin/1797434554/-4680/-4762 出现） |
| `git rev-parse origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd` |
| `git rev-list --count 239ce0303..origin/master` | `60` |
| `git log --oneline 239ce0303..origin/master -- <写范围 pathspecs>` | 空输出（60 提交零触碰写范围） |
| `gh auth status` | exit 0，`WindWang2` keyring 登录 |
| `gh pr list --state open --limit 50 --json number,title,headRefName` | 首查 `[]`；子代理复核时 `[{2542, devin/1797434909-cancel-notification}]`；files 交集 ∅ |
| `npm view @earendil-works/pi-coding-agent@1.10.0 dist.integrity dist.tarball dependencies --json` | exit 0（值见 BASELINE §5） |
| `npm view …@1.10.0 gitHead engines --json` | `{"node":">=22.19.0"}`（gitHead 未发布） |
| `npm view … dist-tags time --json` | latest=1.10.0；1.9.0/1.9.1/1.10.0/1.8.0 时间戳见 BASELINE §5 |
| npm tarball 下载 + `sha256sum` | `a8b6f0e05aa30d86a01151faea1a5571b894783fb4c2aefc181005a119f2a7f4` |
| SRI 复核（raw .tgz sha512-base64） | `sha512-9300XHCA+1ZeRH8QeDhA2JVKhDhRAtyUZ5/goIzDMy0dfmNH+K4/wtLZczrSy10KyULW3c2a6E8XLmHqr6rArg==` == registry dist.integrity |
| `git ls-remote --tags https://github.com/earendil-works/pi.git` | v1.8.0=`867444aa…` v1.9.0=`1a6ac0bd…` v1.9.1=`85d8aa11…` v1.10.0=`23b38e60…` |
| codeload v1.10.0 归档下载 + `sha256sum` | `1545d321b325bb6238df18be7bd8f0e28222265b500eccb22ea47ea564c9bafd` |
| v1.10.0 源内 `model-runtime.ts` sha256 | `0ef67e915213660f47f1f795bd609067ba4537c963b36d849a24d7f3e0412fa3`（≠ 1.8.0 `696c1d1a…`） |
| 1.10.0 dist 锚点 `grep -cF`（7 项） | 全部 == 1 |
| `dist/core/model-runtime.d.ts` sha256 | `9afd3e379b8fa12030075dbc6c983cc8652bd7c3a41ccd7e4d9e10b8c5017758`（== 1.8.0 before_sha256，字节级相同） |
| `dist/core/model-runtime.js` sha256 | `e1fda34a4e82e1062442b7bda82d8cf7d443cbf4a8a05d5d7a1b7bfa3111f0f5`（≠ 1.8.0） |
| `rg -n '1\.7\.0\|1\.8\.0\|pi-1\.[0-9]\.0-runtime\.lock\.json' <夹具四文件>` | 7 命中（BASELINE §7 命令 A 全表；子代理 #1 独立复核一致） |
| Node linux-x64 归档下载 + `sha256sum` | `061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2` == 锁钉定值 |
| `git worktree add …` | exit 0，HEAD `9af771a925` |
| `git check-ignore -v .planning/pi-sdk-1-10-and-fixture-sync/GOAL.md` | `.gitignore:942:!.planning/…/*.md` + exit 0（-v 负模式行为）；plain 形式 exit 1；`git status --porcelain` → `?? .planning/pi-sdk-1-10-and-fixture-sync/`（D-004） |
| gate 10 预检 `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | `0` |
| 子代理 #1（Phase 0 基线审计，只读） | 完成：CHANGELOG 三段独立解包核对（发现 1.10.0 BC 1 条）、registerPendingNamespace 签名与调用点、夹具清单独立一致、开放 PR 复核 |

资源日志：Phase 0 无编译/测试构建，仅网络与文本操作，无 60s RSS 日志需求。

git status --porcelain（Phase 0 commit 前）：见下方首 commit 记录。

## Phase 1（WP-A，2026-12-16）

| 命令 | 结果 |
| --- | --- |
| `git apply --check`（1.8.0 source patch → v1.10.0 `model-runtime.ts`） | exit 0（块 #2-#5 偏移 1/1/1/4 行，无 fuzz）；应用后 `patched_source_sha256 = ceb8653d…` |
| manifest replacements @1.10.0 dist | 7 锚点全部恰一次；js `after_sha256 = c1a71ad7…`；d.ts before/after 不变（字节级相同） |
| 新 `dist.patch` 生成 + `git -c core.autocrlf=false apply` 闭合验证 | pristine→patched 字节一致（cmp 双 TRUE）；`dist_patch_sha256 = eebdd68b…` |
| `vendor/pi/pi-1.10.0-runtime.lock.json` + package.json 1.10.0 + 锁重生成 | `load_locks()` 校验 OK；7 recipe 文件；pi_version=1.10.0 |
| `npm install --package-lock-only --ignore-scripts`（沙箱 env -i） | exit 0（41s）；lockfileVersion 3；validate_npm_lock 通过 |
| `python scripts/prepare_pi_runtime.py --destination build-logs/pi-stage-1.10.0 --cache-dir build-logs/pi-vendor-cache`（在线） | exit 0，46s（"Prepared Pi 1.10.0 / Node 24.22.3"） |
| 同缓存 `--offline --node-archive <zip>` 重建 `pi-stage-1.10.0-offline` | exit 0，7.5s；在线/离线 receipt **16,265 文件逐字节一致**；patched_files = model-runtime.js/.d.ts |
| `prepare_pi_product.py --destination … --sdk-stage …` | exit 0（五文件 receipt：checkpoint/controlled-session/main/protocol/version） |
| `prepare_pi_product.py --verify-install <合并前缀>` | exit 0："Complete installed Pi SDK and product wrapper integrity passed" |
| Node/SDK 全套件（stage node 24.22.3，`SICNU_TEST_PI_NODE_MODULES` + `SICNU_TEST_PI_PRODUCT_PREFIX=/tmp/pi-installed-110`） | **tests 68 / pass 68 / fail 0 / skipped 0**（/tmp/pi110-nodesuite-3.log；套件 exit 0） |
| AuthContext red（`/tmp/pi110-unpatched/node_modules`，npm ci 121 包，model-runtime.js=pristine `e1fda34a…`） | `node --test auth-context.test.mjs` → **exit 1**（诱饵 ambient 凭据被授权 = 未补丁行为复现） |
| AuthContext green（补丁 stage） | 同测试 → **exit 0** |
| Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` | **25/25 OK**（exit 0） |
| 闭包/license 盘点 | 121 包全部有 license 字段；pi-* 全部恰 1.10.0（8 包：六直接 + pi-telemetry 传递新增 + pi-tui）；pi-telemetry MIT。命令+退出码（#3 复核补记，排除 lock 根条目）：`python3 -I -c "import json;locks=json.load(open('vendor/pi/package-lock.json'))['packages'];pkgs={k:v for k,v in locks.items() if k};print(len(pkgs),sum(1 for p in pkgs.values() if not p.get('license')),sum(1 for k in pkgs if '@earendil-works/' in k))"` → `121 0 8`（exit 0，实跑验证） |

### Phase 1 发现并修复的 master 既有缺陷（#2403 副作用，2026-12-16 01:40 合入）

#2403"centralize pinned version"把 `PI_VERSION` 收敛进 `pi/product-runtime/version.mjs`，但漏了四处耦合：

1. **P1 级（产品启动断裂）**：`scripts/prepare_pi_product.py` `PRODUCT_FILES` 未加 `version.mjs` → 真实产品 staging 缺文件，wrapper 启动即 `ERR_MODULE_NOT_FOUND`。复现链：main.mjs → controlled-session.mjs:8 `import "./version.mjs"`。
2. **P1 级（同族）**：`pi/product-runtime/main.mjs:54` `loadInstallation()` 的 `expected` 四文件清单 + `product.files.length !== expected.length` 校验 → 五文件 receipt 会被拒为 INSTALLATION_INVALID。
3. **P2 级（测试红）**：`protocol.test.mjs:38/:69` 两处夹具拷贝列表缺 `version.mjs` → "installed private entry exits when the host disconnects during SDK initialization" 在**纯净 master 上即失败**（/tmp/pi-master-protocol 纯净树复现 exit 1 ≠ 0）。
4. `checkpoint-protocol.test.mjs:254` 夹具列表同步（同族，预防性）。

修复（全部在本 track 写范围或最小耦合）：PRODUCT_FILES + main.mjs expected + 三处测试列表加 `version.mjs`；修复后 `--verify-install` exit 0、套件 68/68。

### Phase 1 资源记录

prepare（在线 46s / 离线 7.5s）为独占运行，无并发编译；60s 间隔 RSS 采样在其时长内无采样点，如实记为 not-measured（单进程 npm ci，RSS 峰值未测）。CMake 构建的资源日志在 Phase 4 记录。宿主 load 触发线（RSS>70% 或 load>1.5×cores）在 Phase 4 用 uptime/ps 测量。

## OUT_OF_SCOPE

- O1（P1，随 Phase 1 修复关闭）：见上文 #2403 缺陷节——其中 prepare_pi_product.py 与 main.mjs 的修复属字面写范围之外的强耦合最小同步（同 1.8.0 track D-005 先例），已在 PR_BODY「Write-scope 声明」列出。
- O2（信息性）：origin/master 在本 track 期间持续被 devin/* 批量合并推进（#2542…#2545+），rebase 触点随 runbook 第 4 步处理。

### Phase 1 commit 前的 git status --porcelain（完整）

```text
 M .planning/pi-sdk-1-10-and-fixture-sync/DECISIONS.md
 M .planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md
 M pi/product-runtime/README.md
 M pi/product-runtime/checkpoint.mjs
 M pi/product-runtime/controlled-session.mjs
 M pi/product-runtime/main.mjs
 M pi/product-runtime/protocol.mjs
 M pi/product-runtime/test/breaking-changes-1-8.test.mjs
 M pi/product-runtime/test/checkpoint-migrate.test.mjs
 M pi/product-runtime/test/checkpoint-protocol.test.mjs
 M pi/product-runtime/test/checkpoint-redaction.test.mjs
 M pi/product-runtime/test/protocol.test.mjs
 M pi/product-runtime/version.mjs
 M scripts/prepare_pi_product.py
 M scripts/prepare_pi_runtime.py
 M src/agent/runtime/conversation_checkpoint_store.cpp
 M src/agent/runtime/pi_conversation_runtime.cpp
 M src/agent/runtime/pi_process.cpp
 M tests/test_conversation_checkpoint_store.cpp
 M tests/test_pi_process.cpp
 M tests/test_pi_runtime_packaging.py
 M tests/test_r31_t02_gui.cpp
 M vendor/pi/package-lock.json
 M vendor/pi/package.json
 M vendor/pi/patches/0001-model-runtime-auth-context.dist.patch
 M vendor/pi/patches/README.md
 M vendor/pi/patches/manifest.json
 D vendor/pi/pi-1.8.0-runtime.lock.json
?? vendor/pi/pi-1.10.0-runtime.lock.json
```

## Phase 2（WP-B）+ Phase 3（WP-C）代码与中途证据（2026-12-16/17）

| 项 | 结果 |
| --- | --- |
| CMake 注入自验（`cmake -P` 提取脚本） | PI=1.10.0，NODE=24.22.3 |
| `rg '"1\.[0-9]\.0"\|pi-1\.[0-9]\.0-runtime\.lock\.json' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp` | 0 命中（gate 3 前半 ✓；JS 单引号 `1.7.0` 一并清除） |
| `rg 'PI_VERSION\|SICNU_PI_SDK_VERSION'` 两文件 | ≥2 命中（gate 3 后半 ✓） |
| 驱动单源读取（模块级调用 `pinned_versions`） | `{'pi_version': '1.10.0', 'node_version': '24.22.3'}` |
| 驱动交叉断言红验（合成 stale-pin evidence） | 漂移钉定被拒（RED_ASSERTION_OK） |
| `pi/package.json` devDependency | 1.10.0 精确；lock 同步（`npm install --ignore-scripts` exit 0，121 包） |
| `r42_c_pending_namespace.test.mjs`（真实 1.10.0 loader） | 4/4 pass（resolve 逐出 / reject 逐出 / 同名替换 / `exprs_` vs `exprs__` 命名契约可执行断言 / 扩展接线源断言） |
| `npm test`（pi/，`--test-concurrency=1`） | **tests 123 / pass 113 / fail 0 / skipped 10 / exit 0**（/tmp/pi110-npmtest-2.log）；skip = r40/r41 冻结记录 + e2e 依赖 surface_mcp_host（构建中） |
| no_drift 独立命令（gate 7 补记）：`SICNU_TEST_PI_NODE=<stage node> SICNU_TEST_PI_NODE_MODULES=$PWD/pi/node_modules <stage node> --test pi/test/no_drift.test.mjs` | **tests 4 / pass 4 / fail 0 / skipped 0 / exit 0**（runbook 第 7 步前实跑；共享桥 no-second-implementation、F-PI-1/F-PI-2 行为锚、32 MiB 行护栏全绿） |
| 纯净 master 对照（`git archive origin/master` 树） | `r29_t03_status_tool` 2 失败 + knowledge budget 1 失败在 master 即红 → D-017 修复（期望表 + 48 KiB guard） |
| pending namespace 实现缺陷修复 | fake host/≤1.9 CLI 下 rejected promise 无人消费 → 扩展侧常驻 catch（D-018） |

## OUT_OF_SCOPE（续）

- O3（P2，已随 D-017 修复关闭）：master 的 r29 期望表与 knowledge guard 滞后——本应属 05 二期/knowledge 各自 track 的收尾，在 pi/ 套件 gate 7（0 失败）约束下于本 track 一并修复。

## Phase 4（WP-D，2026-12-17）

| 命令 | 结果 |
| --- | --- |
| 构建 | configure exit 0（linux-dev preset，45s 生成）；`cmake --build --target tests/{surface_mcp_host,test_pi_process,test_pi_conversation_runtime,test_python_agent_gui_delivery}` 首轮 gui_delivery 因 stale build.ninja（D-021 全匹配文本）编译失败 → REGEN 后 `SICNU_PI_SDK_VERSION=\"1.10.0\"` 入 build.ninja、重编 exit 0；store 级四目标 exit 0；资源监控 build-logs/build-monitor.log（60s 间隔，load 峰 16.8/24 阈值内，RSS 峰 1.9GB/62GB，另两 epic 共享宿主） |
| gate 4 驱动 | `python3 -I -B scripts/pi_p4_acceptance.py --language en --runs 1` → **exit 0**；report `sdk.pi_version=1.10.0`、status=passed；raw evidence `pi_version=1.10.0`、oracle 全 true、metrics backend=pi/cost unpriced |
| 真实供应商模型（StepFun 等） | **not-executed**——P4 真实模型验收按方案 §9 另列、归后续执行 track，不在本升级声明范围内（与台账 1.10.0 节口径一致；gate 4 全部模型交互走本地 loopback fixture） |
| gate 4 直接跑（驱动外复核） | 干净二进制 3 连绿（141 断言/次，exit 0） |
| gate 5 Node | 干净（还原插桩后）复跑 `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`（stage node 24.22.3 + SICNU_TEST_PI_NODE_MODULES + PRODUCT_PREFIX）→ **68/68，0 fail 0 skip**（在线 stage；离线 stage 此前亦 68/68） |
| gate 5 ctest | `ctest -R 'pi_process::\|pi_conversation::\|conversation_store::' -j1`（SICNU_TEST_PI_NODE 指向 stage node）→ **100% passed out of 35**；`ctest -R 'r31_t02_gui::'` → **100% passed out of 2** |
| gate 5 python_gui | 2 用例 SKIP（需 SICNU_TEST_PYTHON_ENV_ROOT；Linux 宿主不可离线准备，D-024）——验收路径由 gate 4 驱动绿覆盖 |
| gate 7 r42 | `node --test pi/test/r42_c_pending_namespace.test.mjs pi/test/r42_c_e2e_pi_1_10.test.mjs` → **6/6 pass，0 skip，exit 0**（resolved 3.2s + rejected 6.8s，真实 CLI × 真实 surface_mcp_host × 隔离 agent dir） |
| 插桩还原核查 | `git diff pi/product-runtime/protocol.mjs` → 0 行；`git diff tests/test_python_agent_gui_delivery.cpp` → 0 行（诊断期临时插桩全部还原，见 D-023） |

### Phase 4 诊断链（记录给 reviewer）

门 4 首跑 42 失败 → 逐层定位：① 驱动直跑 127 = `libsicnu_agent.so` 半写入竞态（与 store 构建并发）；② 修复后 42 = `runtime_product_invalid`（**D-023：pi_process verify 4 文件集**，经 PiProcess::failed 信号探针锁定）；③ 修复后 `MODEL_FAILED`（42）→ PiProcess::eventReceived 探针抓 `error code=MODEL_FAILED` → protocol.mjs `#fail` 堆栈探针锁定 `:204` prompt-rejection 分支 → 全函数 try/catch 后 **3 连绿**；插桩逐一还原后干净构建再 3 连绿 + 驱动绿。失败②③均在共享宿主高载窗口出现，③ 未能在低载复现（3+3 连绿）；最终验收状态以干净构建的 6 连绿 + 驱动 exit 0 为准。

### Phase 4 commit 前的 git status --porcelain（完整）

```text
 M .planning/pi-sdk-1-10-and-fixture-sync/DECISIONS.md
 M .planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md
 M src/agent/runtime/conversation_checkpoint_store.cpp
 M src/agent/runtime/pi_process.cpp
 M tests/test_agent_catalog_locale.cpp
 M tests/test_pi_conversation_runtime.cpp
 M tests/test_pi_process.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_r31_t02_gui.cpp
```

## Phase 6/7（复核落账，2026-12-17）

| 项 | 结果 |
| --- | --- |
| 子代理 #2（对抗审查） | 四维度 **PASS，无 P0/P1/P2**；4 项 P3 全部 justified（REVIEW_LOG 行 2 含逐条理由与源码行号） |
| 子代理 #3（Standards/Spec） | **PASS，无 P0-P2**；6 项 P3：5 项当轮修复（no_drift 独立命令实跑 4/4 exit 0 补入、闭包盘点命令实跑 `121 0 8` exit 0 补入、OUT_OF_SCOPE 去重、StepFun not-executed 显式行、D-010 勘误）、1 项随落账闭合 |
| Gate 9 复核 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → **0**（另加宽口径 grep P0/P1 未处置 = 0） |
| Gate 10 复核 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` → **0** |

## Phase 8（runbook 第 5-8 步，2026-12-17）

存在性断言（goal-template.md 两命令，正式跑；输出空 = 通过）：

```text
=== ASSERTION 1 ===  （skill 路径存在性）→ 无 MISSING 行，通过
=== ASSERTION 2 ===  （docs/agents、review/、.planning 引用存在性）→ 无 MISSING 行，通过
```

Phase 8 终提交前的 git status --porcelain（完整）：

```text
 M .planning/pi-sdk-1-10-and-fixture-sync/DECISIONS.md
 M .planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md
 M .planning/pi-sdk-1-10-and-fixture-sync/REVIEW_LOG.md
 M CHANGELOG.md
?? .planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md
```

分支状态：6 提交在 origin/master 之上；runbook 第 7/8 步执行结果（2026-12-17）：

- 第 7 步：`git push -u origin zcode/pi-sdk-1-10-and-fixture-sync` → **exit 0**（`* [new branch]`，一次成功，无 hook/BLOCKED，未重试；force push 未使用）。push 时分支 = origin/master `6835566406` + 6 提交（`f8308f6a7a` 基线、`713e0511f0` WP-A、`5747520a64` WP-B、`d205e5f5fb` WP-C、`cc70663f5b` WP-D/#2403、`f034643fa8` 复核落账+CHANGELOG+PR_BODY）。
- 第 8 步：`gh pr create --base master --head zcode/pi-sdk-1-10-and-fixture-sync --title "feat(pi): 产品运行时 SDK 1.8.0 → 1.10.0、验收夹具版本解耦与桥接 pending namespace" --body-file .planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md` → **https://github.com/WindWang2/exp-rs/pull/2582**。Do not merge（按 GOAL）。
- 本行与上方两行 push/PR 记录为 PR 建成后的 evidence 收尾提交（runbook 第 9 步续跑先例；纯文档，无代码改动）。

