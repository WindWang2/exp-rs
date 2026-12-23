# DECISIONS — pi-sdk-1-11-and-probe-readiness-202612

Autonomy=full：每个被采纳的默认与其备选在此记录。格式：编号 | 决定 | 备选与理由。

| # | 决定 | 备选 / 理由 |
| --- | --- | --- |
| D1 | 开放 PR #2866（基线捕获后新出现）与本 track 在 `.gitignore`（其 +4 行）与 `tests/CMakeLists.txt`（其新增测试注册块）存在文件级重叠；两处 hunks 不相交（本 track 只追加白名单行与 `test_native_conversation_runtime_limits` 注册块），不剔除写范围，rebase 时按技能处理 | 备选：从写范围剔除两文件并放弃测试注册/白名单——不可行（Completion gate 5/6 与 runbook 第 2 步均要求）。Mission 覆盖 < 50%，不触发停止 |
| D2 | 认领 #2847（issue OPEN、无 assignee、无开放 PR 认领） | GOAL 预置协调条款：03 不改该文件 |
| D3 | 本机无 `pwsh`（command -v exit 1）→ `.ps1` 三处修复的自测以静态断言脚本 + 语法解析检查执行，记 `verified-on: static`；不安装 pwsh、不在非 Windows 上伪造 Windows 证据 | GOAL 明示该替代路径 |
| D4 | 构建预设沿用前序 track 取 `linux-dev`（CMakePresets 无 `build-dev`；GOAL "Build entry" 括号中的 `build-dev` 为模板残留） | `linux-dev` 是仓库实际 development 预设 |
| D5 | `cmake/PiRecipe.cmake:24` 的陈旧 `pi-1.8.0-runtime.lock.json` 引用更新为 `pi-1.11.0-runtime.lock.json`（写范围"仅 lock 文件名"内；它本应指向上一个现行锁 1.10.0，直接跳到 1.11.0 与本 track 的锁重命名一致） | 备选：只改成 1.10.0——无意义，本 track 同时重命名锁文件 |
| D6 | Node 版本不动（1.11.0 engines ≥22.19.0，vendored 24.22.3 满足；`pi_process.cpp:266/:560` 与 vendor/node 锁不变） | Autonomy default 7 |
| D7 | 1.11.0 的 `gitHead`（npm view）返回空 → lock 的 `source.commit` 采用 GitHub tag `v1.11.0` 解析的 commit `968e93846beaa5c881d32ed95dd8b7be072e323f`（1.10.0 锁同源做法） | 备选：无（registry 未记录 gitHead） |
| D8 | lock 的 `source.archive_sha256` = 本机对 codeload tar.gz（@该 commit）实测 `3055d38d…f3f66`；与 1.10.0 锁同字段同语义（prepare/verify 不消费该字段，属审计链） | — |
| D9 | `package-lock.json` 重生成方式：以更新后的 `package.json` 在隔离目录 `npm install --package-lock-only --ignore-scripts --registry=https://registry.npmjs.org/` 产生 v3 lock，逐项核对 registry integrity 与 `validate_npm_lock` 全部约束 | 备选：手写 lock——不可行（15K 文件闭包需 registry 真实 integrity） |
| D10 | 探针 `-SelfTest` 自测的三处断言设计（无 pwsh 时的静态断言脚本 `build-logs/` 下本地执行，不入库）：filter 无逗号 + 通配前缀、delivery env 强制 `SICNU_TEST_REQUIRE_PI=1`、四图精确集合 fail-closed；`.ps1` 内 `-SelfTest` 入口在 pwsh 存在的宿主上运行同一断言 | GOAL Autonomy default 3 + completion gate 5 |
| D11 | #2847 上限取 GOAL 预置默认：聚合 ≤ 16 MiB、总时长 ≤ 10 分钟；超限走现有 `m_responseError` 终结路径（typed 文案），不新增枚举类型 | Autonomy default 1；错误通道现状为字符串码（BASELINE §6） |
| D12 | WP-B `ModelRuntime` 生命周期测试并入既有 Node 套件（新文件 `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`），不建 Python 侧文件 | Autonomy default 3 的"或并入既有 Node 套件"选项 |
| D13 | Node 测试夹具的版本字面量改用单一来源导入（PI_VERSION / CHECKPOINT_PI_VERSION / 由 pinned 派生的 newer 字面量），不保留硬编码 "1.11.0" | 1.10.0→1.11.0 升级暴露了字面量漂移；单一来源使下次升级零夹具改动 |
| D14 | Node 套件以 staged node 24.22.3 运行（`build-managed/pi-sdk/libexec/…/node`）：`main.mjs:53` 校验 `process.versions.node === NODE_VERSION`，系统 node 24.21.0 不满足 | GOAL Tests 行 `node --test` 未指明解释器；staged node 是运行时钉定值的唯一载体 |
| D15 | `ModelRuntime.dispose()` 不接入 wrapper：产品会话模型无"退役点"（每 controlled session 一个 runtime，checkpoint 恢复=新会话=新 runtime，旧 runtime 随 protocol 断开不可达；`refreshOnCreate:false`+`allowModelNetwork:false` 无后台目录刷新）。上游行为以 lifecycle 测试钉定（凭据写入不丢） | GOAL Autonomy default 2 的"不接入，记录上游行为并保留现有生命周期（须有测试证明凭据写入不丢）"分支 |
| D16 | `ToolDefinition.directCallError` 不补测试：产品 host 工具未实现该可选方法（回退 `Tool <name> not found`，与 1.10.0 相同），codemode/deferred/mcp 全在 `EXCLUDED_TOOLS`，无"active 但未加载"的工具 | GOAL WP B"若产品可见则补测试"条件不成立 |
