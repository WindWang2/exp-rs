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

（按工作包继续追加：build 命令、ctest -R 输出、red→green sweep 记录。）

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
