# PLAN — pi-acceptance-host-agnostic-202612

执行主机：Linux（cachyos，g++ 16.2.1）。所有证据为本地命令 + 退出码；CI 永不引用。

## 执行终态（2026-12-21）

Phase 0–5 已完成：GUI 四组合、本地服务 3 采样、Linux 发布探针最终 exit 2（result_ui partial，报告完整）、schema 测试、Windows 作业静态校验均取得证据；Windows 实跑与真实云端 P4 为 `not-executed`，默认保持 Native。Phase 6–7 已完成：三份独立审查无未关闭 P0/P1/P2，P2/P3 全部 fixed 或 justified。Phase 8 继续执行 rebase/存在性断言/push/PR。

## Phase 0（本文件随 GOAL/BASELINE 落盘）✅

基线审计、#730 语义表、本机自检、规划文件、`.gitignore` 白名单、首次 commit。

## Phase 1 — WP-A：解除 #730 与 GUI 四组合

1. `bash scripts/ci/prepare_managed_env.sh`（联网备齐 build-managed/{python-runtime,pi-sdk,pi-product}，1.10.0 形态）→ 记录 receipt 与退出码。
2. `cmake --preset linux-dev -DSICNU_TEST_PACKAGED_PYTHON=<stage python3>` 配置 worktree 构建（`.build/linux-dev`）；SicnuTestEnv.cmake 新增打包运行时优先 opt-in（默认行为零变化）：设置时 `SICNU_PYTHON_EXECUTABLE`/`PYTHONEXECUTABLE` 钉值指向打包 stage 解释器（bundle walk-up → 离线 wheelhouse 全链校验），`PYTHONHOME` 语义不变。
3. 构建 `test_python_agent_gui_delivery`、`test_python_agent_mvp`、`test_agent_backend_default`（-j2，60s 资源日志）。
4. 受管 env root 预置：ctest 下跑 MVP prepare E2E（同 root、同解释器）→ ready marker。
5. gate 1：`ctest -R 'python_gui::Approved Python GUI calls deliver' -j1`（四组合 en/zh × native/pi）→ 100% passed；记录所用 Python 路径；截图进 build-logs。受管子进程以 `-I` 隔离运行，不读取 `PYTHONHOME`/`PYTHONPATH`，无需改写测试内路径。

## Phase 2 — WP-B："SDK 与模型兼容"行实跑

1. 新夹具 `pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`：复用 `openai-server.mjs` 的 SSE 管道，脚本化五类响应（多轮/流式工具参数/错误/usage/终态），CLI 模式打印 origin 单行 JSON（127.0.0.1 随机端口）。
2. `scripts/pi_p4_acceptance.py` 新增 `--local-service` 驱动路径：staged Node 起夹具 → spawn 真实产品 `main.mjs`（staged product prefix + PI_OFFLINE=1 + 净化 env）→ Python 侧实现 `sicnu.pi/1` host 客户端（initialize/prompt/tool.result/shutdown；sdkReceiptSha256=pi-runtime.json 哈希）→ 固定 3 采样、单次 ≤5 min → 脱敏报告（`report-local-service.json` 的 `runs` 数组逐样本记录，`sdk.pi_version==1.10.0`）。
3. 断言五类响应各自被覆盖；矩阵"SDK 与模型兼容"行 → `passed`（local-service 驱动级；真实 StepFun 另列 P4-REAL）。
4. `model-validation.md` 更新驱动语义。

## Phase 3 — WP-C：Linux 形态发布探针

1. TDD：`tests/test_pi_p5_probe_schema.cpp` 先红——锁定 `sicnu.pi-p5-report/1` 字段集合（`.sh`/`.ps1` 静态解析对齐）+ 退出码语义。
2. `scripts/pi_p5_release_probe.sh`（`--prefix --language --out-dir`）：release-package 构建复用/单次全量（≤90 min）→ Linux 形态 staging（`stage_windows_application.ps1` 的平台无关步骤取自其流程；Linux 打包入口按 windows-packaging.md 平台无关部分）→ 仓库外空格+中文搬迁 → 最小 PATH 下 `command -v node/npm/python` 探测（子 env 实测）→ 冷启动 ≤120 s → 离屏四组合交付（打包 Python + 真实 staged Pi 1.10.0 前缀；Linux 包按设计不含 Node/Pi）→ 截图 + `probe-report.json`（schema 同 `.ps1`，exit 0/1/2/3）。
3. gate 3 实跑：`bash scripts/pi_p5_release_probe.sh --language en --out-dir build-logs/pi-p5-<sha>…` → exit ∈ {0,2}，报告含 `path_isolated:true`、`system_node_found:false`、`system_python_found:false`、`executed:true`。
4. `.ps1` schema 字段对齐（一行级）+ gate 4 `ctest -R test_pi_p5_probe_schema -j1` 100%。

## Phase 4 — WP-D：Windows 证据通道

`.github/workflows/platform-tests-optin.yml` 追加 `pi-p5-release-probe` 作业（windows-latest、仅 workflow_dispatch、复用 inputs 风格、跑 `.ps1` 探针、上传报告/截图 artifacts、结论写 job summary、`permissions: contents: read`）。本 track 内不触发；静态校验：yaml.safe_load → ok + `rg 'pi-p5-release-probe'` ≥1。`docs/ci/queue-governance.md` 增一段。

## Phase 5 — WP-E：默认切换判定与台账

判定：Windows 证据（本机实跑 or dispatch 作业产物）+ P4 `accepted`（真实云端采样结论）。本机预期：Windows 实跑不可行 → 条件不满足 → 默认常量不动、`default-flip: not-executed`；`ctest -R test_agent_backend_default -j1` 2/2（native 默认 + 双向可达）。台账 `implementation-ledger.md` 新增 2026-12-2x 对照节 + P4/P5 行；`windows-packaging.md`/`model-validation.md` 增补。

## Phase 6 — 交叉复核（3 只读子代理）

#1 基线审计复核；#2 对抗审查（脱敏/隔离/不冒充/不假通过）；#3 Standards-Spec（AGENTS 四准则 + 矩阵逐行 + gate 逐条）。失败或空返回 → 主代理内联补审。

## Phase 7 — 修复复核发现；Phase 8 — rebase + docs 同步 + runbook 6-8（存在性断言 → push → PR）。
