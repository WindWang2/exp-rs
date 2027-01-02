# Pi 产品验收矩阵重跑手册（acceptance-runbook）

任何宿主、任何新人按本手册可把方案第 9 节验收矩阵的每一行重跑一遍。判读口径与证据级别定义见
`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` §9；每行当前结论见
`docs/development/pi-product-agent/implementation-ledger.md` 最新一节与 track EVIDENCE 的逐行表。

一条命令列出"这台机器还缺什么"：`python scripts/pi_p4_acceptance.py --preflight [--json]`
（恒 exit 0；`--json` 另写机器可读矩阵 `build-logs/pi-acceptance/matrix.json`，schema
`sicnu.pi-acceptance/1`：每行 `verdict`（记录结论）/ `evidence_level` / `evidence_anchor` /
`host_runnable`（实时探测）/ `missing[]`（kind ∈ env|tool|stage|binary，每项带补齐命令）。
凭据类变量按 presence-only 报告布尔，值与变量名永不落盘）。**先跑 preflight，缺什么按
remedy 补什么，再跑对应行。**

GOAL 的四个原 `partial` 组（矩阵中五个行 id）现在有逐子项执行入口：`python scripts/pi_p4_acceptance.py --row <name>`
（`<name>` ∈ `default_enforcement` / `host_authority` / `approval` / `cancel_fault` / `regression`）。
行报告写 `build-logs/pi-acceptance/rows/<name>.json`，`--preflight --json` 把同一结果并入矩阵
`checks[]`。结果与执行输入（驱动、Node 测试/桥接源、测试二进制 stat、stage receipts）绑定：任一输入变化后旧行结果不再继承提升 verdict，
必须重跑 `--row`；这不是防伪边界，而是防止陈旧证据误继承。visible 套件按行隔离在
`rows/visible-suite-<row>/`，跨行复制截图不能充当新证据。每个子项登记的负向实验可单独重跑：
`python scripts/pi_p4_acceptance.py --negative <row>:<check>`；退出码 0 只表示“变异被检查捕获”，不表示被测产品行为成功。

## 0. 宿主分级与一次性准备

| 宿主 | 能跑的行 | 前置 |
| --- | --- | --- |
| Linux x86_64 构建机（本仓库惯例） | 除"Windows 发布形态"外全部 | cmake ≥3.25、Ninja、Qt6 依赖、system node（仅 configure 用）、bash |
| Windows x64 + MSVC + pwsh ≥7.4 | 全部（含发布 ZIP 形态） | 同上 + MSVC/dumpbin |
| 任意无云端凭据机器 | 真实 StepFun 行恒 `not-executed` | — |

一次性 stage 准备（三 stage：CPython 3.12.16+wheels / Pi SDK / 产品 wrapper）：

```bash
bash scripts/ci/prepare_managed_env.sh          # ≤15 min/项；产物在 build-managed/
python3 -I -B scripts/prepare_pi_runtime.py --destination build-managed/pi-sdk-offline-check \
  --cache-dir build-managed/pi-cache --offline \
  --node-archive build-managed/pi-cache/node-v24.22.3-linux-x64.tar.gz   # 离线重建自证
```

开发构建（tests-enabled，供全部 C++ 测试二进制）与发布构建分开：
`cmake --preset linux-dev && cmake --build --preset linux-dev -j2`（硬约束：并行 ≤2；
RSS>70% 或 load>1.5×核数时降 `-j1`；禁 `-j$(nproc)`）。

## 1. 逐行重跑命令

以下命令都在仓库根目录执行；`<sha>` = 当前 HEAD 短 SHA。Pi 后端行一律要求
`SICNU_TEST_PI_PRODUCT_PREFIX` 指向**合并安装前缀**（装配方法见 §2）与
`SICNU_TEST_PYTHON_ENV_ROOT` 指向受管 Python env 根（`test_python_agent_mvp` prepare 的输出）。

| 行（方案 §9） | 命令 | 通过判读 | 证据落点 |
| --- | --- | --- | --- |
| SDK 与模型兼容 | `python3 -I -B scripts/pi_p4_acceptance.py --local-service --samples 3` | exit 0；报告 `status: passed`、`install_verified: true`、`pi_version` == `version.mjs` 的 PI_VERSION、五类覆盖布尔全 true | `build-logs/pi-p4-real/report-local-service.json` |
| ├ P4-REAL（真实 StepFun，另列不混算） | `SICNU_PI_P4_ACCEPTANCE=1 SICNU_PI_P4_REAL=1 SICNU_PI_P4_LANGUAGE=en SICNU_PI_P4_EVIDENCE=… python3 -I -B scripts/pi_p4_acceptance.py --language en --runs 1 --real`（九个变量名见 `scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES`；值只从环境读） | exit 0 + evidence JSON `status: passed`；缺前置时 exit 3 + `not-executed`（不是失败，如实缺） | `build-logs/pi-p4-real/report-en-real.json` |
| 验收夹具（fixture 形态，双语各一次） | `python3 -I -B scripts/pi_p4_acceptance.py --language en --runs 1`（再 `--language zh_CN`） | exit 0；oracle 全过、`pi_version` 交叉断言通过 | `build-logs/pi-p4-real/report-<lang>.json` |
| 默认行为收口 | `python scripts/pi_p4_acceptance.py --row default_enforcement` | exit 0；行报告 5/5 passed（ambient provider、用户/项目 Pi 资源不加载、补丁重验、non-loopback plaintext 拒绝） | `build-logs/pi-acceptance/rows/default_enforcement.json` |
| 宿主权威 | `python scripts/pi_p4_acceptance.py --row host_authority` | exit 0；行报告 6/6 passed（真实 RsJobPanel 两行、参数/进度、宿主取消、资产通知、无私有 `--mcp` 进程） | `build-logs/pi-acceptance/rows/host_authority.json` |
| 审批 | `python scripts/pi_p4_acceptance.py --row approval` | exit 0；行报告 9/9 passed（单批准单执行、脚本/参数/目录/伪造授权/未知工具/越界路径/remote/schema 漂移拒绝） | `build-logs/pi-acceptance/rows/approval.json` |
| NDVI | `SICNU_TEST_PYTHON_ENV_ROOT=… SICNU_TEST_PI_PRODUCT_PREFIX=… SICNU_PI_P4_SCREENSHOT_DIR=… ctest -R 'python_gui::Approved Python GUI calls deliver' -j1` | 100% passed；四图 `fourway-{en,zh_CN}-{native,pi}.png` 齐全；oracle 9/4、EPSG:32648、血缘 | `build-logs/ctest-gui-fourway.log` |
| 取消/故障 | `python scripts/pi_p4_acceptance.py --row cancel_fault` | exit 0；行报告 8/8 passed（模型流/待审批/环境准备/Python 长任务/工作流取消，Node close 与终态不重放，staging 与进程孤儿 oracle） | `build-logs/pi-acceptance/rows/cancel_fault.json` |
| 结果界面 / 双语（含可见行补齐） | `bash scripts/pi_p5_release_probe.sh --language en --out-dir build-logs/pi-p5-<sha>`（发布构建一次 + `--skip-build` 续跑） | exit ∈ {0,2}；`acceptance_rows.result_ui` 与 `bilingual` 不再因缺步骤而 partial——全过为 passed（子项明列），缺子步则 failed 并在行文本逐项列出；截图清单 12 张强制（fourway×4 + `visible-{en,zh_CN}-{job-titles,show-on-map,error-dialog,reopened}`×8） | `build-logs/pi-p5-<sha>/probe-report.json` + `delivery-visible/` |
| 离线/搬迁 | 同上探针（搬迁/PATH 隔离/冷启动段）；Windows 形态 `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir … -TestBuildDir …` | `.path_isolated: true`、系统 node/npm/python 未找到、搬迁路径含空格+中文 | 同上 |
| 依赖/许可 | `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` | 25/25 OK（receipt/recipe/补丁 hash/notices 三级链） | unittest 输出 |
| 回归 | `python scripts/pi_p4_acceptance.py --row regression`；桥接 e2e 仍可单独跑 `node --test pi/test/r46_c_e2e_pi_1_12.test.mjs`（需 `pi/node_modules` 与 `surface_mcp_host`） | 行报告 6/6 passed（Native runtime、surface/no-drift、wait/cancel 桥接、Python GUI 交付、双语 visible facts）；e2e 2/2（resolved+rejected） | `build-logs/pi-acceptance/rows/regression.json` 与各 Node log |
| MCP HTTP 网络形态（network-posture，ADR 0223） | `python3 scripts/pi_p4_acceptance.py --row mcp_http_network_posture`（或单独 `node --test pi/test/r48_http_network_posture_e2e.test.mjs`；需 `.build/linux-dev/sicnu_geo_rs` 存在，缺失时该行如实 `not-executed`） | exit 0；r48 三个用例全过、无跳过项——多行令牌文件（full + read-only）各自连通、清单外 `tools/call` 得类型化 `-32003` 且会话保持、改写令牌文件后新令牌即收且旧令牌 2 秒宽限后 401、每客户端上限 1 时第二个会话 503、回环姿态给 `--mcp-http-allowed-origin` 启动即拒（stderr 含 non-loopback） | `build-logs/pi-acceptance/rows/mcp_http_network_posture.json` |
| MCP HTTP TLS 与通知推送（tls-and-push，ADR 0225） | `python3 scripts/pi_p4_acceptance.py --row mcp_http_tls_push`（或单独 `node --test pi/test/r49_http_tls_push.test.mjs`；需 `.build/linux-dev/sicnu_geo_rs` 与 `openssl` CLI，缺失时对应用例如实 `not-executed`） | exit 0；r49 八个假服务器用例全过（正确 CA 往返、CA 缺失/不可解析/错误 CA 三类类型化失败且零请求或无回退、SSE 推送、退避重连带 Last-Event-ID、DELETE 后零重连、双会话隔离）且真实进程 e2e 未跳过——TLS 之上握手、initialize、tools/list、resources/subscribe/unsubscribe、DELETE 后二次 initialize（导入触发 `notifications/*` 的投递腿如实 `not-executed`：Task Center 无头派发不落地，见 track EVIDENCE gate 5；投递逻辑由假服务器用例 + C++ SSE 套件双覆盖） | `build-logs/pi-acceptance/rows/mcp_http_tls_push.json` |
| MCP HTTP 无头执行端到端（headless-execution，ADR 0227） | `python3 scripts/pi_p4_acceptance.py --row mcp_http_headless_execution`（或单独 `node --test pi/test/r50_headless_execution_e2e.test.mjs`；需 `.build/linux-dev/sicnu_geo_rs`、`openssl` 与 `gdal_create` CLI；本机无非回环地址时依赖非回环地址的用例以 `skip:` 如实 `not-executed`） | exit 0；r50 十个用例全过——四个端点准入住例（非回环 https+CA 真实握手往返、https 缺 CA 类型化 `HTTP_ENDPOINT_INVALID` 零请求、明文非回环类型化拒绝、坏 CA `HTTP_CA_INVALID` 零请求）与六个真实进程用例（全部未跳过，各进程 SIGTERM 退出码均为 0）：回环形态与远程形态（绑本机非回环地址、https+固定 CA）均为 initialize → subscribe → `execute_algorithm rs:radiometric_calibration` ≤60 s 类型化 completed → 收到精确指向该产物 uri 的 `notifications/resources/updated`（`kind:"created"`）→ `resources/read` `mimeType` 与 sha256 同落盘一致；在途任务下 SIGTERM 经排空链退出码 0 且有界；stdio 与 HTTP 的 `get_execution_status` 载荷结构一致；文档化 `run_workflow` 样例（`data/pipelines/ndvi_smooth.json`）≤30 s 收敛双产物落盘；只读令牌拒绝且会话保持。进程内桥接套件由 `test_mcp_http_headless_execution`（5 用例）钉住 | `build-logs/pi-acceptance/rows/mcp_http_headless_execution.json` |
| （跨行）默认切换判定 | 仅记录，不执行：方案 §10 要求 **Windows 发布可见交付证据 + P4 accepted** 双条件 | 满足双条件前 `default-flip: not-executed`，默认保持 Native（`agent_copilot_dock_widget.cpp` 组合框回退值不改） | EVIDENCE `default-flip` 节 |

### 1.1 P4 真实云端变量与获取方式

真实云端采样只从环境读取值；变量名可公开，值永远不写进报告、日志或截图。九个变量是：
`SICNU_PI_P4_ACCEPTANCE=1`、`SICNU_PI_P4_REAL=1`、`SICNU_PI_P4_LANGUAGE=en`、`SICNU_PI_P4_EVIDENCE=<evidence.json>`、
`SICNU_PI_P4_API_KEY`（在模型提供方控制台创建/复制 API key）、`SICNU_PI_P4_BASE_URL`（复制该提供方的
OpenAI-compatible base URL）、`SICNU_PI_P4_MODEL`（选择获准用于验收的模型标识）、`SICNU_TEST_PI_PRODUCT_PREFIX`
（§2 的合并安装前缀）、`SICNU_TEST_PYTHON_ENV_ROOT`（受管 Python env 根）。`--preflight` 的凭据项按 role
presence-only 报告，并指向 `scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES` 的精确键名；这样机器可读矩阵既不落
敏感值，也能让操作者找到该 export 的名字。

## 2. 合并安装前缀装配（Pi 行的公共前置）

```bash
python3 -I -B scripts/prepare_pi_product.py --destination build-managed/pi-product --sdk-stage build-managed/pi-sdk
rm -rf build-managed/pi-install
mkdir -p build-managed/pi-install/share/sicnu-geo-rs build-managed/pi-install/libexec/sicnu-geo-rs
cp build-managed/pi-sdk/share/sicnu-geo-rs/pi-runtime.json build-managed/pi-install/share/sicnu-geo-rs/
cp build-managed/pi-product/share/sicnu-geo-rs/pi-product.json build-managed/pi-install/share/sicnu-geo-rs/
for rel in libexec/sicnu-geo-rs/node libexec/sicnu-geo-rs/pi-agent share/sicnu-geo-rs/pi; do
  cp -R "build-managed/pi-sdk/$rel" "build-managed/pi-install/$rel"; done
cp -R build-managed/pi-product/libexec/sicnu-geo-rs/pi-product build-managed/pi-install/libexec/sicnu-geo-rs/
python3 -I -B scripts/prepare_pi_product.py --verify-install build-managed/pi-install   # 必须 exit 0
export SICNU_TEST_PI_PRODUCT_PREFIX="$PWD/build-managed/pi-install"
```

## 3. 可见行 harness 单独重跑（不跑整条探针时）

```bash
# 探针同款隔离环境；PYTHONDONTWRITEBYTECODE=1 不可省——它让子进程不向随包/受管
# Python 写 .pyc（写进 build-managed/ 的 stage 会使收据校验失败，见 D18）。
ROOT=/tmp/visible-proj; rm -rf "$ROOT"; mkdir -p "$ROOT/home" "$ROOT/proj"
V=".build/linux-dev/tests/test_pi_p5_visible_rows"     # 需先构建应用 shell 静态库
for L in en zh_CN; do
  env -i PATH=/usr/bin:/bin PYTHONDONTWRITEBYTECODE=1 QT_QPA_PLATFORM=offscreen HOME="$ROOT/home" \
    SICNU_TEST_PYTHON_ENV_ROOT="$PWD/build-managed/managed-env" \
    SICNU_PYTHON_EXECUTABLE=<随包 python3> SICNU_PYTHON_EXECUTION=trusted_local \
    SICNU_TEST_PI_PRODUCT_PREFIX="$PWD/build-managed/pi-install" \
    SICNU_PI_P5_VISIBLE_PHASE=deliver SICNU_PI_P5_VISIBLE_PROJECT="$ROOT/proj/p.qgs" \
    SICNU_PI_P5_VISIBLE_EVIDENCE="$ROOT/$L" SICNU_PI_P5_VISIBLE_LANG=$L \
    SICNU_PI_P5_VISIBLE_REQUIRE=1 "$V" 'Visible P5 rows deliver*'
  # 同一环境、新进程：SICNU_PI_P5_VISIBLE_PHASE=reopen（其余变量不变）
done
# 判读：四段均 exit 0；每种语言 4 图（job-titles / show-on-map / error-dialog / reopened）
```

harness 子项：审批门（审批前零任务；每个工具调用一张审批卡，逐卡批准）→ 两次工具调用交付
（`python_environment` prepare → `python_run_script`，经 Tool Call Dispatcher 进入 Task Center；
9/4 oracle）→ **真实 `RsJobPanel`** 两行任务标题（`Run Python script` / `Python environment` ↔
`运行 Python 脚本` / `Python 环境`）→ 点击 `agentShowResult` → 画布出层并**经画布自身渲染**、
抓图逐格对照交付掩膜（空白/陈旧图必然失败；`displayAsset` 自己调度首次渲染，harness 不再补刷画布）→ 破坏文件再点击 → 双语错误弹窗（`Add to Display` /
`Cannot add the data assets to the current view.` ↔ `添加到显示` / `无法将数据资产添加到当前视图。`）→
promote + 存工程 → 新进程读工程 + GDAL 可读 + 再上图（同样逐格对照）。
截图策略：job-titles 只截 Task Center 的任务表（标题/状态/进度列：无模型文本、无路径，不需遮蔽）；
画布图为缩放到图层的 4×3 掩膜格；弹窗图为 QMessageBox。

## 4. 结果判定与记录纪律

- 每行结论 ∈ {passed, partial, not-executed} 并注明证据级别（本机实跑 / fixture 级 / not-executed）；
  更新两处：`implementation-ledger.md` 最新节 + track EVIDENCE 逐行表 + preflight 行表
  （`scripts/pi_p4_acceptance.py::preflight_rows`，与证据锚点同步维护）。
- `not-executed` 必须给所缺前置与补齐命令（preflight 输出即模板），禁止只写"环境不具备"。
- 任何含模型文本的截图进 build-logs 前必须遮蔽（四组合四图走探针遮蔽步；visible 四类图按设计
  不含模型文本）。
- 证据文件脱敏红线：`rg -n -i 'sk-|api[_-]?key|Bearer ' <evidence>` 必须零命中（检查命令自身除外）。
  实跑结果：最终探针目录 `build-logs/pi-p5-final-57405d7e5e/` 字面命令 **0 命中**（任务标题截图已改名
  `job-titles`，旧名含与该模式冲突的子串）；另跑凭据意图模式
  （`sk-[A-Za-z0-9]{16}|api[_-]?key\s*[:=]\s*['"]?[A-Za-z0-9]{8}|Bearer\s+[A-Za-z0-9._-]{10}`）确认 0 命中。
  探针的构建/安装日志与报告路径字段已以 `<repo>` / `<home>` 去标识化；`rg -n '/home/' <evidence>` 应为 0。
