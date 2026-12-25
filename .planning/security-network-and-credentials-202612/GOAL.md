# GOAL — 03 · 网络与凭据安全：SSRF 与凭据泄漏收口 · 响应字节上限 · 路径与 URL 脱敏

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/security-network-and-credentials-202612` (worktree `../exp-rs-security-network-and-credentials-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** Local build/test evidence only.
> **Write scope:** `src/providers/wms/qgswmsprovider.cpp`（#2780 WMS-T time 拆分、#2779 响应上限）；`src/providers/wmts/**`（#2781 空 TileMatrixSet；Phase 0 以 `git grep mNativeResolutions` 定位实际文件）；`src/providers/wms/qgswmscapabilities.cpp`（仅 #2844 的 manual redirect 认证注入——该文件在开放 PR #2863 清单内，Phase 0 取其 hunk；冲突则 `deferred-owned-by-2863`）；`src/app/display/remote_map_capabilities_parser.{h,cpp}`、`src/app/display/remote_map_uri.h`（#2846 capabilities 字节与 XML 复杂度上限；`src/app/display/network_probe.cpp` 在 #2864 清单内 → 默认 deferred）；`src/geospatial/util/url_redaction.{h,cpp}`（新：统一脱敏助手）、`src/geospatial/probe/probe.{h,cpp}`（#2776 `ProbeResult::toJson`）、`src/geospatial/remote/probe_remote.cpp`（仅脱敏调用点）、`src/io/**` 中 `io:probe` 的输出路径（Phase 0 定位）；`src/data/providers/gdal_raster_source_provider.{h,cpp}`（#2790、#2791）；`src/geospatial/catalog/**` 与 `src/geospatial/fabric/mirror.cpp` 中远程 COG 导入保存 canonical source 的位置（#2849；`mirror.cpp` 在 #2863 清单内 → 同 deferred 规则）；`src/data/governance/**` 中写入 `inputs.json` 的位置（仅 #2849 的脱敏）；`src/geospatial/remote/http_fetch.{h,cpp}` 或等价的 `httpFetch*` 实现（#2778；Phase 0 定位；若其实现文件在 #2864 的 `src/geospatial/remote/offline_gate.*` 之外则可改）；`src/agent/autonomy/**`（仅 #2760：ops 会话通道的 domain 校验与 course/labspec 策略）；`tests/**`（对应回归测试与注册）；`docs/security/network-boundaries.md`（新）；`.planning/security-network-and-credentials-202612/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`scripts/pi_p5_release_probe.ps1`、`vendor/pi/**`（→ 04）；`src/agent/runtime/native_conversation_runtime.{h,cpp}`（#2847 归 04）；`src/geospatial/remote/offline_gate.{h,cpp}`、`src/geospatial/cog/cog_batch.cpp`、`src/geospatial/cog/cog_remote.cpp`、`src/app/display/network_probe.cpp`（#2864 清单）；`src/geospatial/fabric/catalog_service.cpp`、`src/geospatial/stac/stac_mapper.cpp`（#2863 清单）；`src/operators/**`、`src/sdk/exprs/**`（→ 02）；`tests/` 的可移植性（→ 05）；`src/core`、`src/gui` 的 QGIS 上游原样代码（本地修改过的 WMS/WMTS provider 文件除外）
> **Baseline captured:** 2026-12-23 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 2（#2863、#2864）· OCR 深审未认领 P1 共 60 条，本 track 认领 12 条

## Mission

OCR 深审（索引 #2861）把网络边界问题集中在"横切"簇。栈式批处理 #2863 / #2864 已经认领了其中的跨源重定向凭据泄漏（#2753）、RemoteMap 注册 probe 的 SSRF（#2842）、WMS capabilities 的字节上限（#2845）、OnlineResource 二次 SSRF（#2843）、`httpFetch*` 的 8 MiB 预算（#2848）与 COG 报告脱敏（#2850）。**未认领的 12 条仍然留在主干上**，按三个共性问题成组：

- **SSRF 与信任边界不完整（#2790、#2791、#2760）**：`GdalRasterSourceProvider` 的 safe-open 门只识别最外层的 HTTP/VSI 写法，嵌套 container 里的 `/vsicurl/` 在 policy-off 的 library 路径上绕过私网校验；它又把 `/vsicurl_streaming/` 纳入 HTTP 分支，却原样交给只接受裸 URL 或 `/vsicurl/` 的 `safeRemoteRasterPath()`。ops 会话通道只清除可伪造的 role，却仍信任模型可控的 domain，并绕过已安装的 course/labspec 策略——lab 学生改用 research 或缺省 domain 即可通过自治门执行工作流。
- **响应无上限导致内存耗尽或越界（#2778、#2779、#2780、#2781、#2846）**：unguarded CPL HTTP 路径在完整接收并复制响应之后才执行字节预算；WMS GetCapabilities 成功与错误响应均无上限，`readAll()` 前已由 `QNetworkReply` 全量缓冲；RemoteMap 注册 probe 用 `blockingGet` 完整缓冲 capabilities 后直接建 DOM，缺少响应字节与 XML 复杂度上限。另有两处功能性越界/崩溃：WMS-T 单值 time 被无条件按 start/end 拆分并读取第二段；WMTS 空 TileMatrixSet 未被构造阶段拒绝，`sample()` 访问空 `mNativeResolutions`、`identify()` 对空 map 使用未初始化的 `prev`。
- **凭据与路径泄漏到输出（#2776、#2844、#2849）**：`ProbeResult::toJson()` 输出未完整脱敏的原始 path，token-only userinfo 与签名 query 随成功的 `io:probe` / CLI 结果泄露；WMS manual redirect 在跨源重建请求时重复注入原认证，Basic/authcfg 凭据泄漏给重定向目标；远程 COG 导入把 presigned URL 原样保存为 canonical source，并进一步写入治理 SQLite 与复现包 `inputs.json`，形成长期凭据泄漏。

做完之后：所有对外网络入口（GDAL safe-open、WMS/WMTS capabilities、RemoteMap probe、`httpFetch*`）统一经过同一套"方案与私网策略 + 响应字节上限 + 解析复杂度上限"的防线，且上限在**接收阶段**生效而不是接收之后；凭据脱敏集中到一个助手（userinfo、签名 query、token 片段），`io:probe` 输出、canonical source、治理 DB 与复现包四处全部经过它；WMS manual redirect 仅在同源时携带认证；ops 会话通道对 domain 与 course/labspec 策略的校验与 role 同等对待；两处功能性缺陷修复。每条 issue 对应至少一个失败→通过的回归用例，并新增一份网络边界文档列出每个入口的策略与上限。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#2863 / #2864 的路径列入 `OWNED_BY_OPEN_PR` 表；本文认领的 12 条 issue 逐条 `gh issue view <n>`，若已被其它 PR 认领或已关闭 → 从本 track 移除并记 DECISIONS.md；Write scope 与开放 PR 重叠的文件 → `deferred-owned-by-<PR#>`。**读取 #2863 / #2864 的 PR 正文与 diff（`gh pr diff <n>`），记录它们已经引入的私网守卫、字节上限与脱敏助手（如 `src/geospatial/remote/offline_gate.*` 的非解析型私网判定、`cog_batch.cpp` 的 `display()` 脱敏）——本 track 必须复用这些实现，不得另起一套。** 若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；OCR 深审索引 #2861 正文；12 条 issue 正文全文粘入 BASELINE.md；`.planning/outputs-phase4-publish-convert-202612/PR_BODY.md` 与 `.planning/feature-platform-capabilities-202612/PR_BODY.md` 中关于 COG 远端校验与 loopback 夹具的记录（测试沿用 loopback 夹具，不访问真实端点）。
5. 接口盘点写入 BASELINE.md：私网/方案校验的现有入口（`offline_gate.h`、`safeRemoteRasterPath()`、`network_probe.cpp` 的判定函数）及其调用者清单；`httpFetch*` 的实现位置与字节预算的执行时点；`QNetworkReply` 的使用点（`readyRead` / `readAll` / `blockingGet`）；`ProbeResult` 的结构与所有 `toJson` 调用者；canonical source 的写入点与 `inputs.json` 的生成点；ops 会话通道的 role/domain 处理位置与 course/labspec 策略的安装点。
6. 落盘 `.planning/security-network-and-credentials-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/security-network-and-credentials-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未认领完成的 issue 清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 12 条 issue 的位置、开放 PR 已引入的守卫实现、以及本 track 是否与之重复）；#2 = Phase 6 对抗审查（P0/P1：绕过路径——嵌套 container、重定向链、IPv6 与十进制 IP 写法、DNS 重绑定；上限是否真的在接收阶段生效；脱敏助手是否覆盖所有凭据形态；GUI 线程上的阻塞 DNS；修复是否破坏合法的内网/离线部署）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 各 issue 的验收描述 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/security-network-and-credentials-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；网络类测试一律使用 loopback 本地夹具（随机端口、脚本化响应），不访问任何真实端点。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条 issue 先按正文复现，再改 | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 每条修复先写失败用例（红）再改（绿）；用 loopback 夹具 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 网络边界守卫与脱敏助手作为深 seam，各入口只做薄接入 | 1 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（含与 #2863/#2864 的同文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：各 issue 的验收以其正文为准；私网/方案判定、响应字节上限与脱敏助手一律复用 #2863 / #2864 已引入的实现（Phase 0 第 3 步记录的符号），缺什么补什么，不另起同功能实现；上限默认值：capabilities 与 probe 响应 ≤ 8 MiB、XML 深度 ≤ 64；脱敏输出保持 URL 可读（保留 scheme、host、path；去掉 userinfo 与签名 query，替换为占位符）。
2. **失败项处置**：某条 issue 在本机不复现 → 记录最小复现尝试，标 `not-reproduced`；判定"私网"需要 DNS 解析而调用点在 GUI 线程 → 使用非解析型判定变体或移到工作线程（#2864 在 `network_probe.cpp` 已采用的做法）；issue 落在开放 PR 文件 → `deferred-owned-by-<PR#>`；内网部署需要放行私网地址 → 沿用既有显式开关，不新增弱化生产默认的开关；canonical source 的历史已存凭据不做迁移，只在文档中给出检测与清理命令。
3. **命名/编号**：脱敏助手 `sicnu::url::redact()`（`src/geospatial/util/url_redaction.{h,cpp}`，Qt-free）；边界守卫复用既有命名；新增测试 `tests/test_<module>_ocr_p1_<issue#>.cpp`（CTest 同名）；不新增 ADR（若需记录统一网络边界约定，用 `docs/adr/0216-network-boundary-guard.md`，Phase 0 以 `ls docs/adr` 复核，撞号顺延）。
4. **资源与超时**：单条 issue 的复现 + 修复 + 定向测试 ≤ 30 分钟；loopback 夹具单次响应 ≤ 16 MiB；超时记 EVIDENCE.md 并在本工作包末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；测试不访问真实端点；不把任何真实凭据写入日志或证据文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| OCR 深审规模与认领情况 | `gh issue list --state open --limit 150` → 117 个；PR #2863 正文认领 14 P0 + 20 P1，#2864 认领 5 P1；未认领 P1 = 60 |
| 已被 #2863 / #2864 认领的网络类 P1 | #2753（WMS 跨源重定向凭据泄漏）、#2842（RemoteMap 注册 probe SSRF）、#2843（OnlineResource 二次 SSRF）、#2845（WMS capabilities 字节上限）、#2848（`httpFetch*` 8 MiB 预算）、#2850（COG 批量报告脱敏） |
| 信任边界三条（未认领） | #2790（嵌套 container 的 `/vsicurl/` 绕过 safe-open）、#2791（`/vsicurl_streaming/` 原样交给 `safeRemoteRasterPath()`）、#2760（ops 会话通道信任模型可控 domain、绕过 course/labspec 策略） |
| 响应上限与越界五条（未认领） | #2778（CPL HTTP 路径接收后才执行预算）、#2779（WMS GetCapabilities 无上限）、#2780（WMS-T 单值 time 越界）、#2781（WMTS 空 TileMatrixSet 崩溃）、#2846（RemoteMap 注册 probe 缺上限）；#2847（原生运行时无聚合上限）归 04 |
| 凭据与路径泄漏三条（未认领） | #2776（`ProbeResult::toJson()` 未脱敏）、#2844（WMS manual redirect 重复注入认证）、#2849（presigned URL 原样存为 canonical source 并写入治理 SQLite 与 `inputs.json`） |
| 文件位置 | `src/providers/wms/qgswmsprovider.cpp`、`src/providers/wms/qgswmscapabilities.cpp`、`src/app/display/remote_map_capabilities_parser.{h,cpp}`、`src/app/display/remote_map_uri.h`、`src/geospatial/probe/probe.{h,cpp}`、`src/geospatial/remote/probe_remote.{h,cpp}`、`src/data/providers/gdal_raster_source_provider.{h,cpp}`、`src/agent/autonomy/{autonomy_decision,autonomy_audit}.{h,cpp}` 均存在于 `origin/master` |
| 与开放 PR 重叠的文件 | `src/providers/wms/qgswmscapabilities.cpp`（#2863）、`src/app/display/network_probe.cpp` 与 `src/geospatial/cog/cog_remote.cpp`（#2864）、`src/geospatial/fabric/mirror.cpp`（#2863） |
| 既有私网守卫与脱敏实现 | #2864 正文："新增非 DNS 解析变体避免 GUI 线程阻塞"、"COG 批量报告导出不再写入 presigned URL/userinfo（display() 脱敏）"；文件 `src/geospatial/remote/offline_gate.{h,cpp}`、`src/geospatial/cog/cog_batch.cpp` |
| 测试夹具先例 | `.planning/feature-platform-capabilities-phase2-202612/PR_BODY.md`：`test_stac_cog_batch` 7/7（loopback 夹具） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SSRF 与信任边界（#2790 #2791 #2760） | safe-open 递归识别嵌套 container 内的 VSI/HTTP 写法；`/vsicurl_streaming/` 规范化后校验；ops 会话通道对 domain 与 course/labspec 策略 fail-closed；回归用例 |
| B | 响应上限与越界（#2778 #2779 #2780 #2781 #2846） | `httpFetch*` 与 WMS capabilities 在接收阶段限流；RemoteMap 注册 probe 的字节与 XML 复杂度上限；WMS-T time 与 WMTS 空 TileMatrixSet 修复；loopback 夹具用例 |
| C | 凭据与路径脱敏（#2776 #2844 #2849） | `sicnu::url::redact()`；`io:probe` 输出、canonical source、治理 SQLite、复现包 `inputs.json` 四处接入；WMS manual redirect 仅同源携带认证；金丝雀凭据回归用例 |
| D | 文档与收尾 | `docs/security/network-boundaries.md`（入口 × 策略 × 上限表；历史凭据检测与清理命令）；issue 处置表（12 行）；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 12 条 issue 落盘 + 开放 PR 守卫实现盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 74 |
| 2 | 工作包 B | 96 |
| 3 | 工作包 C | 80 |
| 4 | 工作包 D + 测试收口 + 认证 | 48 |
| 5 | 文档（CHANGELOG） | 16 |
| 6 | 交叉复核（3 只读子代理） | 14 |
| 7 | 复核发现修复 + Rebase + PR | 10 |

## Required planning files

`.planning/security-network-and-credentials-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 12 条 issue 表、`OWNED_BY_OPEN_PR` 表、入口盘点表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：三条回归用例 → `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2790|2791|2760)' -j1` → 100% passed（嵌套写法被拒绝、streaming 写法被规范化校验、非授权 domain 无法通过自治门）。
2. B：五条回归用例 → `ctest -R '_ocr_p1_(2778|2779|2780|2781|2846)' -j1` → 100% passed（超限响应在接收阶段被截断并返回类型化错误；WMS-T 单值 time 不越界；空 TileMatrixSet 被构造阶段拒绝）；测试全程只连接 loopback。
3. C：三条回归用例 → `ctest -R '_ocr_p1_(2776|2844|2849)' -j1` → 100% passed（四处输出均不含金丝雀 userinfo / 签名 query；跨源重定向请求不携带认证）。
4. 脱敏助手单一 → `git grep -n -i -E 'redact|scrub|sanitize' -- src/geospatial/util src/geospatial/remote src/geospatial/probe src/io src/data/providers` 的命中中，URL 脱敏均调用 `sicnu::url::redact()` 或其别名（EVIDENCE.md 列表）。
5. 文档存在 → `test -s docs/security/network-boundaries.md` → exit 0；表中入口数 ≥ 6。
6. issue 处置表完整 → PR_BODY.md 中 12 行，每行有且仅有一个状态；`open` 状态行数 = 0。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/security-network-and-credentials-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/security-network-and-credentials-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-security-network-and-credentials-202612 -b zcode/security-network-and-credentials-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/security-network-and-credentials-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/security-network-and-credentials-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/security-network-and-credentials-202612 --title "fix(security): 网络边界与凭据收口 —— SSRF 信任边界、响应接收上限、URL 脱敏（OCR 深审未认领 P1，12 条）" --body-file .planning/security-network-and-credentials-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、issue 处置现状、失败步骤原文、退出码），向用户报告后停止。
