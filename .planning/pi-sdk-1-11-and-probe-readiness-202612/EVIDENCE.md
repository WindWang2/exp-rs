# EVIDENCE — pi-sdk-1-11-and-probe-readiness-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。SDK 版本：**1.10.0 → 1.11.0**。No CI：本文件不引用任何远端运行/检查状态。

## Phase 0 — 基线审计 + 前置自检（2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | origin/master = `8de0c23f442541b1599363d40c254c8ed5978e65`，`git log 8de0c23f4..origin/master` 空 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | 3 个（#2863/#2864/#2866）；重叠分析见 DECISIONS D1 |
| #2847 | `gh issue view 2847 --json number,title,state,body,assignees,labels` | 0 | OPEN、无 assignee、无 PR 认领 → 认领（D2） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity dist.tarball dependencies --json` 等（存档 `.build/pi-1-11-research/npm-view-1-11-0.json`） | 0 | 见 BASELINE §3 |
| CHANGELOG | raw.githubusercontent `packages/coding-agent/CHANGELOG.md` @ main | 0 | [1.11.0] 无 Breaking Changes 节 |
| AuthContext 锚点 | tarball 解包 grep -c × 7 | 0 | 7/7 恰好一次（BASELINE §3） |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → static 自测（D3） |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-11-and-probe-readiness-202612 -b zcode/pi-sdk-1-11-and-probe-readiness-202612 origin/master` | 0 | 建立于 `8de0c23f44` |
| 白名单自检 | `git check-ignore .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步；`-v` 形式显示否定模式命中属预期） |
| 凭据存在性 | bash 逐变量 `[ -n "${!v+x}" ]`（只判存在，不打印值） | 0 | 9 个变量全部 UNSET（`SICNU_PI_P4_ACCEPTANCE/_LANGUAGE/_REAL/_EVIDENCE/_API_KEY/_BASE_URL/_MODEL`、`SICNU_TEST_PI_PRODUCT_PREFIX`、`SICNU_TEST_PYTHON_ENV_ROOT`）→ P4 真实采样照旧 not-executed |
| stage 目录 | `ls -d build-managed ~/projects/rs-studio/pi18-stages build-logs/pi17-stages`（worktree 与主仓库均查） | 2 | 均不存在 → Phase 1 全新备齐；主仓库 `.build/linux-dev` 属 master checkout，不用于本分支 |

### git status --porcelain（Phase 0 首次 commit 前）

```text
（首次 commit 后由下文各阶段小节如实粘贴）
```

## Phase 1 — 工作包 A（WP A，2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| gate 1a 版本同步 | `rg -n '1\.10\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake` | **1（0 命中）** | 通过 |
| gate 1b 新版本 | `rg -n '1\.11\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp` | 0 | 3 命中（version.mjs:3、pi_process.cpp:265/:561） |
| 语法 | `node --check` × 25 个 wrapper/测试 mjs；`py_compile prepare_pi_runtime.py` | 0 | 全部通过 |
| 打包单测 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py'` | 0 | **25/25 OK**（首轮 10 errors 为 dist.patch 文件缺 dts 段——regen 脚本已修正并复跑） |
| stage 预热 | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk --cache-dir build-managed/pi-cache`（`build-logs/wp-a-prepare-warm.log`；首次 SSL EOF 重试一次，预算 14.7 s ≪ 15 min） | **0** | Pi 1.11.0 / Node 24.22.3；16,307 文件；patched_files 含 model-runtime.js + .d.ts；121 包、8 个 pi-* 全 1.11.0；notices（third-party-packages.json）随闭包重算，license 分布 MIT 59 / Apache-2.0 38 / BSD-3 13 / ISC 6 / BlueOak 4 / 0BSD 1 |
| **gate 2 离线重建** | `python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk-offline-check --cache-dir build-managed/pi-cache --offline --node-archive build-managed/pi-cache/node-v24.22.3-linux-x64.tar.gz`（7.2 s） | **0** | 通过 |
| 确定性 | 两 stage 全文件 sha256 对比 | 0 | **STAGES_IDENTICAL (byte-for-byte)** |
| 产品 stage | `prepare_pi_product.py --destination build-managed/pi-product --sdk-stage …` + `--verify-stage` | 0 / 0 | 五模块 + pi-product.json 绑定通过 |
| 合并前缀 | 手工合并（share/pi-runtime.json + pi-product.json、libexec/node、pi-agent、pi-product、share/pi 全真实复制，297 MB）+ `prepare_pi_product.py --verify-install build-managed/pi-install` | 0 | 完整安装完整性通过 |
| gate 2 后半 | `SICNU_TEST_PI_NODE_MODULES=… node --test pi/product-runtime/test/auth-context.test.mjs`（系统 node 24.21.0） | **0** | 1/1 pass——AuthContext 补丁在 1.11.0 上绿侧成立 |
| **gate 3 Node 全套件** | `SICNU_TEST_PI_NODE_MODULES=… SICNU_TEST_PI_PRODUCT_PREFIX=… build-managed/pi-sdk/…/node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`（`build-logs/wp-a-node-suite.log`） | **0** | **68/68 pass，0 fail，0 skipped** |

### WP A 期间发现并修复的升级适应（记 DECISIONS D13）

1. `protocol.test.mjs`/`checkpoint-protocol.test.mjs`/`checkpoint-redaction.test.mjs` 中模型"当前运行时"的 `1.10.0` 字面量改为导入 `PI_VERSION` / `CHECKPOINT_PI_VERSION`（checkpoint-migrate.test.mjs 既有先例）；`breaking-changes-1-8.test.mjs` 的安装 SDK 版本断言改为与 `PI_VERSION` 交叉核对。
2. `checkpoint-migrate.test.mjs:121` "newer versions" 列表的 `"1.11.0"`（旧钉定版时的 newer 字面量）改为从 `pinned` 派生（`patch+1` / `minor+1` / `2.0.0`）——升级后 `1.10.1` 低于 pinned 会走 legacy 准入检查，旧列表语义失效。
3. Node 套件必须以 **staged node 24.22.3** 运行：`main.mjs:53` 要求 `process.versions.node === NODE_VERSION("24.22.3")`，系统 node 24.21.0 下 3 个 INSTALLATION_INVALID 失败；GOAL Tests 行的 `node --test` 以 staged node 满足（D14）。
4. relocated e2e 测试需 `SICNU_TEST_PI_PRODUCT_PREFIX` 合并前缀 → 已装配 `build-managed/pi-install` 并 `--verify-install` 通过。

### git status --porcelain（WP A 提交前）

```text
 M .planning/pi-sdk-1-11-and-probe-readiness-202612/{BASELINE,DECISIONS,PLAN,EVIDENCE,REVIEW_LOG}.md
 M cmake/PiRecipe.cmake
 M pi/product-runtime/README.md
 M pi/product-runtime/test/{breaking-changes-1-8,checkpoint-migrate,checkpoint-protocol,checkpoint-redaction,protocol}.test.mjs
 M pi/product-runtime/version.mjs
 M scripts/prepare_pi_runtime.py
 M src/agent/runtime/pi_process.cpp
 M tests/test_pi_runtime_packaging.py
 R vendor/pi/pi-1.10.0-runtime.lock.json -> vendor/pi/pi-1.11.0-runtime.lock.json
 M vendor/pi/package.json
 M vendor/pi/package-lock.json
 M vendor/pi/patches/{manifest.json,0001-model-runtime-auth-context.source.patch,0001-model-runtime-auth-context.dist.patch}
```

## Phase 2 — 工作包 B（WP B，2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| **AuthContext 红侧** | 未补丁夹具（stage 副本 + 从 npm tarball 还原两个文件，sha256 与 manifest `before_sha256` 逐一相等）+ `node --test pi/product-runtime/test/auth-context.test.mjs`（`build-logs/wp-b-auth-red.log`） | **1（预期失败）** | `Ambient OpenAI environment must not authorize a built-in provider: 39 !== 0`——未补丁 1.11.0 用环境探针授权内置 provider |
| **AuthContext 绿侧** | 补丁 stage + 同测试（WP A 已跑） | **0** | 1/1 pass——补丁在 1.11.0 上必需且有效（red/green 闭环） |
| 生命周期测试（新） | `pi/product-runtime/test/model-runtime-lifecycle{,.test}.mjs`（子进程夹具）+ `node --test …` | **0** | 1/1 pass；判定 JSON 8 项全 true：created / authContextUsed / credentialWriteSurvivedDispose / disposeResolved / rotatedKeyDurable（getProviderAuthStatus source=runtime）/ refreshStopsAfterDispose（`{aborted:true}`）/ stateReadableAfterDispose / secondDisposeResolved |
| gate 3 dispose 命中 | `rg -n 'dispose' pi/product-runtime/test/*.test.mjs` | 0 | ≥1 命中（model-runtime-lifecycle.test.mjs + protocol/checkpoint 既有 session.dispose 命中） |
| diagnostics 通道复验 | 68/68 Node 套件（WP A）含 `SettingsManager.drainErrors()` 空集断言 | 0 | 1.11.0 下无 diagnostics 泄漏 |
| directCallError 可见性 | `EXCLUDED_TOOLS`（codemode/mcp/read/bash/…全排除）+ host 工具未实现 `directCallError?` | — | **产品不可见** → 不补测试（D15）；签名记录于研究文档 §3 |

### git status --porcelain（WP B 提交前）

```text
 M .planning/pi-sdk-1-11-and-probe-readiness-202612/{DECISIONS,EVIDENCE}.md
?? docs/research/2026-12-23-pi-1-11-upstream.md
?? pi/product-runtime/test/model-runtime-lifecycle-fixture.mjs
?? pi/product-runtime/test/model-runtime-lifecycle.test.mjs
```

## Phase 3 — 工作包 C（WP C）

（待填）

## Phase 4 — 工作包 D（WP D）

（待填）

## Phase 5 — 工作包 E（WP E）

（待填）

## 验收矩阵逐行

（Phase 5 填；结论 ∈ {passed, partial, not-executed} + 证据级别）

## OUT_OF_SCOPE

（待填）

## 脱敏断言

（待填）

## Completion gate 检查

（待填）
