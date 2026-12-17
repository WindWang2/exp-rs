# PLAN — pi-sdk-1-10-and-fixture-sync

执行顺序按 GOAL「Execution order」；本文件记录每个 Phase 的具体操作序列与验证锚点。证据统一落 `EVIDENCE.md`；裁决统一落 `DECISIONS.md`。

## Phase 0（已完成）

基线审计、三段 CHANGELOG 差异、夹具硬编码盘点、供应链值、pending namespace 契约侦察、GOAL/BASELINE 落盘 + 首次 commit。子代理 #1 独立复核 CHANGELOG/夹具/开放 PR（报告要点已并入 BASELINE §2/§3/§7）。

## Phase 1（WP-A：SDK 升级制品）

1. `vendor/pi/pi-1.10.0-runtime.lock.json` 新建（schema `sicnu.pi-runtime-lock/1`）：`pi_version=1.10.0`、`source.commit=23b38e60…`、`source.archive_url=codeload/<commit>`、`source.archive_sha256=1545d321…`、`package_integrity=sha512-9300XHCA…`、`node_lock`/`patch_manifest` 引用不变；删除 `pi-1.8.0-runtime.lock.json`。
2. `vendor/pi/package.json`：`@earendil-works/pi-ai@1.10.0` + `@earendil-works/pi-coding-agent@1.10.0`；`package-lock.json` 用沙箱化 `npm install --package-lock-only --ignore-scripts` 重新生成并过 `validate_npm_lock` 全部不变量（lockfileVersion 3、精确钉定、registry 源、integrity、pi-* 单一 release）。
3. AuthContext 补丁重定位：
   a. 在 v1.10.0 源归档的 `packages/coding-agent/src/core/model-runtime.ts` 上验证 `0001-model-runtime-auth-context.source.patch` 干净应用（`git apply --check` 或 patch 语义）；成功 → 更新 manifest `upstream_source_sha256=0ef67e91…`、`patched_source_sha256=<新>`；失败 → 依据 1.10.0 源重新推导 source patch（保持同一语义变更）。
   b. dist replacements 文本不变（BASELINE §6：7 锚点恰好一次）；`model-runtime.js` `before_sha256=e1fda34a…`，应用 replacements 后重算 `after_sha256`；`model-runtime.d.ts` before/after 不变（字节级相同）。
   c. `0001-model-runtime-auth-context.dist.patch` 对 1.10.0 dist 上下文重新生成（保持同一 replacements 语义），更新 `dist_patch_sha256`。
   d. `vendor/pi/patches/README.md` 适用版本行 → 1.10.0。
4. `scripts/prepare_pi_runtime.py:81,:133` 锁名两处 → `pi-1.10.0-runtime.lock.json`。
5. Node 归档入缓存：把 `/tmp/pi-node-archive/node-v24.22.3-linux-x64.tar.gz` 复制到 cache 目录（sha256 已由锁校验）；首次 `prepare --destination <stage>` 在线跑（npm registry，`--ignore-scripts`），随后同缓存 `--offline` 重建第二 stage 对照（gate 2）。
6. 版本常量四处 + 注释改写（BASELINE §7 表）：controlled-session.mjs / checkpoint.mjs / pi_process.cpp:265,:557 + gate-1 清零的注释；两档准入表移动（store + pi_conversation_runtime.cpp，D-008）；配套 Node 测试 fixture 同步（protocol.test.mjs、checkpoint-protocol.test.mjs、checkpoint-redaction.test.mjs、breaking-changes-1-8.test.mjs 钉定断言）与 C++ 测试字面量（test_pi_process.cpp、test_r31_t02_gui.cpp、test_conversation_checkpoint_store.cpp、test_pi_runtime_packaging.py）。
7. 验证：`python scripts/prepare_pi_runtime.py --verify-stage <stage>` exit 0；`auth-context.test.mjs` red（未补丁 fixture）/green（补丁 stage）重做。

## Phase 2（WP-B：验收夹具版本解耦）

单一来源 = `pi/product-runtime/controlled-session.mjs:9` 的 `PI_VERSION`（D-010）：

1. `scripts/pi_p4_acceptance.py`：模块级 `PI_SDK_VERSION` 常量改为运行时正则读取该行（`^\s*export const PI_VERSION = "([^"]+)"`），失败即退出非零（不静默回退）；`sdk.pi_version` 报告字段与夹具期望全部来自该值。
2. `tests/test_python_agent_gui_delivery.cpp`：CMake configure 时读取同一行 → 编译定义 `SICNU_PI_SDK_VERSION`（D-010：C++ 走 CMake 注入；在 `tests/CMakeLists.txt` 目标定义处加 `execute_process` + 正则 + fatal-on-miss）；夹具 6 处 `1.7.0` 字面量 → 引用编译定义；新增断言"夹具 ready 帧版本 == 编译定义版本"（tdd：先写版本不一致必失败的红断言再接线）。
3. 陈旧 lock 路径清除（:684 `pi-1.7.0-runtime.lock.json`）→ 由单一来源派生或断言当前锁存在。
4. 一致性断言：Python 侧 `PI_SDK_VERSION == prepare_pi_runtime.load_locks().pi_version`；C++ 侧 `SICNU_PI_SDK_VERSION == verify 期望`。
5. 夹具路径重跑：`python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）→ exit 0 且 `sdk.pi_version==1.10.0`（gate 4）。

## Phase 3（WP-C：桥接 pending namespace）

1. `pi/exp-rs-spatial.ts`：factory 内、spawn 之前声明 `pi.registerPendingNamespace({ name: "exprs", description }, ready)`；`ready` 在首批工具注册完成（或 bridge 已可用）时 resolve；二进制缺失/快崩循环时 reject（拒绝路径，携带原因）。`mcp_bridge.ts` 只读不改（→05）。命名契约缺口与 `exprs__` 改名前提记 D-007/README。
2. `pi/test/r42_c_pending_namespace.test.mjs`：单测——声明→ready resolve 自动出表（真实 1.10.0 devDependency 模块级 API）；reject 路径；`pendingNamespaceOf` 对 `exprs_`（不匹配）与 `exprs__`（匹配）的可执行契约断言；no_drift 兼容。
3. `pi/test/r42_c_e2e_pi_1_10.test.mjs`：真实 1.10.0 CLI + 真实 `--mcp` host（构建产物）+ 隔离 `PI_CODING_AGENT_DIR`（HOME 重定向 + 用户级 `~/.pi` 零写入断言）；启动窗口声明可查询、注册完成后出表；3 分钟预算。
4. `pi/package.json` devDependency → `1.10.0` 精确版本；`npm install`（`--ignore-scripts`）刷新 `pi/package-lock.json`。
5. `pi/README.md`：pending namespace 节 + 版本引用更新。
6. `npm test`（pi/）0 失败（r41 冻结 skip 如实呈现）；`no_drift` exit 0。

## Phase 4（WP-D：验证矩阵）

gate 2/4/5/6 逐条：auth-context red/green；Node/SDK 全套件 `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` 0 失败 0 跳过；`ctest -R 'test_pi_process|test_pi_conversation_runtime|test_python_agent_gui_delivery' -j1` offscreen 100%；Python 打包 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` OK；夹具路径重跑。构建错峰 + 资源日志（60s 间隔）。

## Phase 5（研究记录 + 台账）

`docs/research/2026-12-16-pi-1-10-upstream.md`（三段差异、BC 修正、pending namespace 契约侦察结论、供应链值）；`docs/development/pi-product-agent/implementation-ledger.md` 追加 1.10.0 节（同 1.8.0 节格式）；`docs/development/pi-product-agent/model-validation.md` 如实标注本 track 无真实模型采样（维持原契约文本）。

## Phase 6（交叉复核）

子代理 #2 对抗审查（供应链闭合、ready 拒绝路径、隐藏硬编码、e2e 网络依赖）；子代理 #3 Standards/Spec 审查（AGENTS.md 四准则 + 方案 §9 三行 + gate 逐条）。REVIEW_LOG.md 记录。子代理失败/返回空 → 主代理内联完成。

## Phase 7（修复）→ Phase 8（rebase + 存在性断言 + push + PR）

按 runbook 4/6/7/8 逐字执行。

## 里程碑 commit 计划

C0 = GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore；C1 = Phase 1；C2 = Phase 2；C3 = Phase 3；C4 = Phase 4（若有修复产物）；C5 = Phase 5 文档；C6/C7 = 复核修复；C8 = docs 同步。
