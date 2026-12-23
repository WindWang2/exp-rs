# EVIDENCE — security-network-and-credentials-202612

No CI. Every capability claim below maps to a local command + exit code.

## Phase 0 — baseline audit (2026-12-24)

| Step | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| baseline SHA | `git rev-parse origin/master` | `8de0c23f442541b1599363d40c254c8ed5978e65`（与 GOAL 记录一致） |
| new commits since 8de0c23f4 | `git log --oneline 8de0c23f44..origin/master` | empty |
| gh auth | `gh auth status` | exit 0（WindWang2, keyring） |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | exit 0 → #2863, #2864（#2864 base = #2863 head，栈式） |
| issue states ×12 | `gh issue view <n> --json number,state,title`（2790 2791 2760 2778 2779 2780 2781 2846 2776 2844 2849 2847） | 全部 OPEN；#2791/#2849/#2863 元数据遇 `TLS handshake timeout`/`unexpected EOF`，同命令重试 ≤3 次成功 |
| PR bodies/diffs | `gh pr view/diff` → `/tmp/pr_286{3,4}_*` | exit 0；只读正文/文件清单/diff，未读取任何 CI 状态 |
| worktree | `git worktree add ../exp-rs-security-network-and-credentials-202612 -b zcode/security-network-and-credentials-202612 origin/master` | exit 0 |

- 子代理 #1（read-only，Phase 0 基线审计）完成：12 条 issue 位置逐一实测核实（行号见 BASELINE.md §4）、开放 PR hunk 清单、重复性分析（12 条互不重复）。报告结论与主代理盘点一致；补充：#2844 的 tile retry 站点 `qgswmsprovider.cpp:5165`、#2849 的 SQLite 列站点（governance_store.cpp schema:411/upsert:1049、workspace_catalog.cpp:308-312）、`isPrivateHost` master 版为解析型且已剥嵌套 `/vsi*` 前缀（offline_gate.cpp:509-515）。

## Build / Test evidence

- `cmake --preset linux-dev` → exit **0**（configure，一次性记录；`.build/linux-dev`）。
- 构建资源：本机 16 核；preset 固定 `-j2`。宿主上另有 2 个并发 track 的 `-j2` 构建（exp-rs-foundation-fast-suite-green-202612、exp-rs-security-output-transactions-and-contracts-202612，ps 实测）；load/RSS 触发降 `-j1` 的阈值（load > 24 / RSS > 43GB）未触发 → 未降档。
- WP A：
  - #2790 RED（master 代码）：`QT_QPA_PLATFORM=offscreen tests/test_data_providers_ocr_p1_2790` → FAILED（`CHECK( server.count() == 0 )` 实测 **5 == 0**——嵌套 `/vsizip//vsicurl/` 在 policy-off 路径真实拨号 loopback；`sawPrivateRefusal` false）。GREEN（修复后）：`All tests passed (5 assertions)`。
  - #2791 RED（master 代码）：FAILED（`sawSchemeRefused` true / `sawNormalizedOutcome` false）。GREEN：`All tests passed (4 assertions)`。
  - 回归：`ctest -R "test_data_source_providers|test_io_remote_validator" -j1` → **100% tests passed out of 27**。
  - #2760：red 由 master 源码构建产出（见下），修复随后。
- 测试注册：`tests/CMakeLists.txt`（12 个新测试目标，CTest 名称含 `_ocr_p1_<issue>`）。


## WP B / WP C — red→green sweep (2026-12-24)

- RED sweep（master 代码 = 修复 stash 后逐二进制实测）：#2778 / #2779 / #2846 / #2776 / #2849 / #2844 全部 FAILED（断言细节见各测试文件头注释）；#2781 在 master 上仅"valid provider"（无关路径已 invalid），故以判别式收紧断言后重跑 RED：`provider.error().summary().contains("tile matrices")` → false = FAILED ✓；#2780 RED 见下。
- #2780 RED（master 代码）：`QT_QPA_PLATFORM=offscreen tests/test_wms_provider_ocr_p1_2780` → **exit 134（SIGABRT）**，崩溃栈 `qt_assert_x → QList<QString>::at(long long) qlist.h:522` —— 正是 issue #2780 描述的单时刻 URI 触发的越界 `timeParts.at(1)` 读。修复恢复后同测试：`All tests passed (8 assertions)`。
- #2780 测试最终形态（DECISIONS D-012 补充）：全栈回归 —— 内存 capabilities（parseResponse 注入 loopback 地址）+ CapturingMapServer（随机端口，捕获首个 GET 查询并回 1×1 PNG）+ 主线程 `provider.block()`（draw() 仅 QgsDebugError 警告；handler 嵌套事件循环服务 loopback socket）。断言捕获查询 `TIME` 解码后含 `2026-01-01T00:00:00Z`（start==end 单时刻）。
- GREEN sweep（修复后）：8 个二进制全部 All tests passed：2778 / 2779 / 2780 / 2781 / 2846 / 2844 / 2776 / 2849。

### WP B 提交时 porcelain 快照（staging 前，`git status --porcelain`）

```
 M .planning/security-network-and-credentials-202612/DECISIONS.md
 M .planning/security-network-and-credentials-202612/EVIDENCE.md
 M .planning/security-network-and-credentials-202612/PR_BODY.md
 M src/app/display/remote_map_capabilities_parser.cpp
 M src/data/governance/repro_bundle.cpp
 M src/data/governance/workspace_service.cpp
 M src/geospatial/CMakeLists.txt
 M src/geospatial/probe/probe.cpp
 M src/geospatial/remote/http_fetch.cpp
 M src/providers/wms/qgswmscapabilities.cpp
 M src/providers/wms/qgswmscapabilities.h
 M src/providers/wms/qgswmsprovider.cpp
 M tests/CMakeLists.txt
?? docs/security/
?? src/geospatial/util/url_redaction.cpp
?? src/geospatial/util/url_redaction.h
?? tests/test_geospatial_probe_ocr_p1_2776.cpp
?? tests/test_governance_ocr_p1_2849.cpp
?? tests/test_io_remote_ocr_p1_2778.cpp
?? tests/test_remote_map_parser_ocr_p1_2846.cpp
?? tests/test_wms_capabilities_ocr_p1_2779.cpp
?? tests/test_wms_provider_ocr_p1_2780.cpp
?? tests/test_wms_provider_ocr_p1_2781.cpp
?? tests/test_wms_redirect_ocr_p1_2844.cpp
```

### WP B 提交验证（staged 树实建实测）

- staged B 树（stash --keep-index 切换）实建 5 个测试目标 → exit 0；`ctest -R '_ocr_p1_(2778|2779|2780|2781|2846)'` → **100% tests passed out of 9**。
- 提交：`0e11cbe32d`（14 files, +1083/−46）。stash pop 恢复 WP C 改动；tests/CMakeLists.txt 冲突以 stash 侧（B+C 全量注册）解决；provider.cpp 4 处 sameOrigin 守卫合并恢复（grep 计 9 处 sameOrigin/wmsRedirectSameOrigin）。

### WP C 提交时 porcelain 快照（staging 前，`git status --porcelain`）

```
\`M  src/data/governance/repro_bundle.cpp
\`M  src/data/governance/workspace_service.cpp
\`M  src/geospatial/CMakeLists.txt
\`M  src/geospatial/probe/probe.cpp
\`M  src/providers/wms/qgswmsprovider.cpp
\`M  tests/CMakeLists.txt
\`?? docs/security/
\`?? src/geospatial/util/url_redaction.cpp
\`?? src/geospatial/util/url_redaction.h
\`?? tests/test_geospatial_probe_ocr_p1_2776.cpp
\`?? tests/test_governance_ocr_p1_2849.cpp
\`?? tests/test_wms_redirect_ocr_p1_2844.cpp
```

- WP C 全树复验：Gate 3 `ctest -R '_ocr_p1_(2776|2844|2849)'` → **100% tests passed out of 4**；Gate 2 复跑 → **9/9**。

## Gate 1–9 预检记录（WP C 后，评审子代理运行中）

| Gate | 命令/证据 | 结果 |
| --- | --- | --- |
| 1 WP A | `ctest -R '_ocr_p1_(2790|2791|2760)'` | 5/5 passed（WP A 提交时实测；见上文） |
| 2 WP B | `ctest -R '_ocr_p1_(2778|2779|2780|2781|2846)'` | **100% tests passed out of 9**（B staged 树 + WP C 全树复跑各一次） |
| 3 WP C | `ctest -R '_ocr_p1_(2776|2844|2849)'` | **100% tests passed out of 4** |
| 4 脱敏唯一性 | `grep -rn "ResourceUri::parse" src/`（canonical 委托）+ `grep -rn withoutUrlCredentials src/ \| grep -v url_redaction` | 新增 sink 全部走 sicnu::url::redact()→ResourceUri::display()；旧调用点同为 canonical 实现；**0 处**平行脱敏残留 |
| 5 边界文档 | `test -s docs/security/network-boundaries.md` + 表行计数 | 10638 字节；15 个入口点行（≥6 ✓） |
| 6 处置表 | `grep -c "| open |" BASELINE.md` | **0**（12 行全部 resolved，#2847→track 04） |
| 7 无 CI 域 | `git diff origin/master..HEAD --name-only \| grep -c .github` + PR_BODY 声明 | diff 中 **0** 个 .github 路径；PR_BODY 含"无 CI/未读取任何 CI"声明 |
| 8 评审记录 | REVIEW_LOG.md 三方评审 P0/P1 计数 | 评审子代理进行中（本节更新时未回） |
| 9 GOAL 词 | GOAL 规定命令 `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | **0** |

- 存在性断言（runbook 步骤 5）：12 个测试文件 + docs/security/network-boundaries.md + url_redaction.{h,cpp} + 7 个规划文件，`test -s` 全部通过（无 MISSING 行）。
- fetch/rebase（runbook 步骤 4，WP C 提交后）：`git fetch origin` → origin/master 新增 0 提交；`git rebase origin/master` → "当前分支是最新的"，rc=0。

### WP C 后回归扫描（既有测试族，防 WP B/C 改动伤及无辜）

- `ctest -N` 全量 757（含 NOT_BUILT）；按 governance/probe/remote/wms/redact/http/parser 关键词选出**已构建**的 43 条 → `ctest -I` 显式索引运行 → **100% tests passed out of 43**（FAST 72.34s*proc）。

### Phase 6 规范评审（子代理 #3）返回后的修订证据（2026-12-24）

- **P1-1（CHANGELOG 前提错误）**：已修复——`git show origin/master:CHANGELOG.md` 实存（2502 行）；按 sibling 格式前置本 track `## [Unreleased] - Network & credential hardening` 块（+37 行，纯追加）；D-014 前提纠错记入 D-017。
- Gate 1 现场复验（补录进 EVIDENCE）：`ctest -R '_ocr_p1_(2790|2791|2760)'` → **100% tests passed out of 5**（评审期间重跑）。
- P2-2/D-005 谓词漂移、P2-4 PR_BODY 措辞：修订记入 DECISIONS D-017 与 PR_BODY。

### Phase 6 对抗评审（子代理 #2）返回后的修复证据（2026-12-24）

- **P1-1 `/vsicurl?url=` 绕过**：unwrap 增加 option-form 分支（`url=` 参数提取为载荷）；`isNetworkRasterSource` 增加 `/vsicurl?` 前缀。RED（修复 stash 后）：新 case `the /vsicurl?url= option form is gated like the slash form` FAILED（master 形态真实拨号）；GREEN：修复后 PASS（private_target 拒绝 + 0 拨号）。
- **P1-2 深度界穿透**：unwrap/分类器深度穷尽后残量仍为 `/vsi` → `remote.open.unwrap_depth_exceeded` 拒绝（fail-closed）。RED：8×`/vsizip/`+`/vsicurl/` 新 case FAILED（raw-open 拨号）；GREEN：PASS（深度拒绝 + 0 拨号）。
- **P1-3 `/vsirangecache/` 外层双重包装**：`/vsirangecache/` 从 outerPrefixes 重组装中剔除（guarded path 自带该包装）。可判别性受限：公共目标无法在 loopback-only 宿主上服务、loopback 目标被私网拒绝先行遮蔽 → 落地为契约守卫 case（`/vsirangecache/` 包装保持 gate 私网拒绝 + 0 拨号，修复前后均绿），测试注释与 docs R 残留如实声明。
- **P1-4 重定向锚点漂移**：capabilities（`mBaseUrl`）、identify（`QNetworkRequest::User` 携带原始 URL 并跨跳传播）、tile hop（`TileUrl` 属性）三站点改锚原始 authority。RED：两跳链新 case FAILED（攻击者第二跳 `Authorization: Basic Q0FOQVJZ...` 回放实证，:218）；GREEN：PASS（第二跳 0 凭据）。
- **P2-5 裸 `<!entity` needle**：按各自长度比较修复。新 case 因 Qt 自身拒绝畸形 XML（裸 entity 非 well-formed）而修复前后均绿 —— 如实记为契约钉（needle bug 无法在 well-formed 输入上行为化显红）。
- **P2-8 probe 诊断脱敏**：两处 `error.what()` note 经 `sicnu::url::redact()`；2776 二进制复跑 GREEN。
- **P2-6/P2-7/P2-9**：文档侧修订（entry 2 撤销 "DNS-free" 表述、entry 8 深度门语义改述、residuals 增 R1 再绑定窗口/R2 私网无逃生门/R3 深度门次序）。
- 复验：Gate 1 `ctest -R '_ocr_p1_(2790|2791|2760)'` → **8/8**（新 case 计入）；Gate 2 → **9/9**；Gate 3 → **5/5**（2844 新 case 计入）。
