# EVIDENCE — outputs-phase5-availability-and-restore-202612

政策：每条能力声明对应一条本地命令 + 退出码；跑不了的明确标 `not-executed`。禁止读取 CI/远端运行结果。

## Phase 0（2026-12-28）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 与 baseline 一致 | `git fetch origin --prune && git rev-parse origin/master` | exit 0，`12906c22f369301dbab64ea2630017aac7568027`；`git log --oneline 12906c22f..origin/master` 空 |
| gh 登录态 | `gh auth status` | exit 0，WindWang2 (keyring) |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | exit 0，8 个（#3002–#3009），文件清单见 BASELINE §0 |
| 本机 openssl | `openssl version; which openssl` | exit 0，`OpenSSL 4.1.1 1 Dec 2026`，`/usr/sbin/openssl` |
| 子代理 #1 基线审计 | Explore 子代理（只读），独立核对探测时机 / DC schema / 保留策略调用面 / 测试注册 / preset / 翻译 | 完成，报告全文并入 BASELINE §1–§5（关键修正：CLI 二进制路径 `.build/linux-dev/sicnu_geo_rs_cli`；Data Doctor 无 output catalog；`toArchive` 计数器非评估器自增） |
| 新接缝无撞名 | `grep -rn "sicnu.crypto-backend-status\|check-backend\|restore-point\|restorePoint" src tests` | 0 命中（子代理复核） |
| 事实表来源 | WebFetch openssl-library.org / github libsodium LICENSE / vcpkg.io / doc.qt.io qt-6.8 | 4 页取到（内容见 BASELINE §4）；包体增量与 OpenSSL 官方平台矩阵 = `not-verified` |
| gate 9 预检 | `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-phase5-availability-and-restore-202612/GOAL.md \| grep -vc "grep -E"` | `0` |
| worktree 创建 | `git worktree add ../exp-rs-outputs-phase5-availability-and-restore-202612 -b zcode/outputs-phase5-availability-and-restore-202612 origin/master` | exit 0，HEAD 12906c22f3 |

## Runbook 第 2 步：.gitignore 白名单与 check-ignore

- `.gitignore` 追加（三行模式，照 lab-spec-data-driven 先例）：`!.planning/outputs-phase5-availability-and-restore-202612/` + `.planning/outputs-phase5-availability-and-restore-202612/*` + `!.planning/outputs-phase5-availability-and-restore-202612/*.md`。
- `git check-ignore -v .planning/outputs-phase5-availability-and-restore-202612/GOAL.md` → 输出决定性负模式行（`!.planning/outputs-phase5-availability-and-restore-202612/*.md`）exit 0；`git check-ignore`（plain）→ **exit 1**（未忽略；D-10 判定基准：plain exit 1 + `git status` 可见 `??`）。前 track D-10 记录的 2.98 行为（-v 对负模式命中输出并 exit 0）与本次一致。
- 首次 commit：`0edc73fd04`（.gitignore + GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY），`git status --porcelain` 干净。
- runbook 第 4 步（首次）：`git fetch origin && git rebase origin/master` → "当前分支是最新的"（origin/master == 基线，零漂移）。

## 构建配置（Build entry 记录）

- `cmake --preset linux-dev`（D-1：`build-dev` 不存在）→ **configure exit 0**（82.5 s；`CMakeUserPresets` 生成完成，构建目录 `.build/linux-dev`）。日志：/tmp/phase5-configure.log。
- 构建资源监测：60 s 间隔采样 `uptime`（load）+ `ps -eo rss,comm`（RSS 前 4），写入 /tmp/phase5-build-resources.log（load 峰值 ≈ 13.9 < 1.5×16=24；RSS 无异常跃升）。`-j2` 全程（preset 钉死）。

## master 红缺陷记录（D-16）：qgis_gui moc 多重定义 —— 阻塞一切传递依赖 qgis_gui 的目标

- 失败：`FAILED: src/gui/libqgis_gui.so.1.0.0`（build2 :12853）——`QgsFeatureFilterWidget::staticMetaObject` 等 moc 符号在 `qgis_gui_autogen/KGL6C277NT/` 与 `rs_gui_attributetable_forms_autogen/KGL6C277NT/`、`rs_gui_layertree_browser_autogen/EWIEGA46WW/` 双重定义（moc_qgsfeaturefilterwidget_p.cpp:116 起、moc_qgsbrowserdockwidget_p.cpp:198/326/408/416 起）。
- **A/B 实证（与本 track 无关）**：`git stash push -u`（清空本 track 全部 25 个改动文件）后 `ninja -C .build/linux-dev src/gui/libqgis_gui.so.1.0.0` → **同一链接失败、同一符号**（"multiple definition of QgsDockBrowserTreeView::qt_metacall…"）→ 纯 origin/master 红缺陷；stash pop 恢复。`git diff --name-only origin/master -- src/gui` → 空。
- 归因：开放 PR #3003 标题即"fix(build): master 红热修 —— qgis_gui moc 多重定义"；该 PR 持有 `src/gui/CMakeLists.txt`（本 track read-only + 让位规则 → 不修）。
- 传导面（`ninja -t commands <target> | grep -c qgis_gui` 实测）：`sicnu_geo_rs_cli`=788（链接行含 `src/agent/libsicnu_agent.so` → `src/gui/libqgis_gui.so.1.0.0`，SICNU_EMBED_PYTHON=OFF 下仍经 sicnu_cli_agent_ops/agent_ops 拉入 sicnu_agent）、`test_cli_outputs_crypto_dispatch`=789、`test_download_center*` / `test_data_doctor_dialog`（qgis_gui 直链）/ `cli_outputs_fixture`（qgis_gui 直链 :11404）。**不受影响**（0 refs）：test_output_crypto_backend_probe / test_output_crypto / test_export_archive / test_output_catalog(+index) / test_output_export_convert / test_output_export_split_resume / test_output_export_ocr_p1_2834 / test_output_retention(+archive) / test_output_archived_read。
- 处置（DECISIONS D-16）：可运行集立即构建 + 全量 ctest；被阻塞集记 `blocked-by-master-defect`；每个工作包 commit 后 rebase（runbook 第 4 步）——若 #3003 合入 origin/master 则被阻塞集在收尾 rebase 后重跑，结果如实入档。

## Phase 1（工作包 A）— Qt-free 部分已验证；CLI 级验证 blocked-by-master-defect

- 构建：11 个 qgis_gui-free 测试目标 **build exit 0**（/tmp/phase5-build5.log，175 步，0 errors）。
- `ctest -R test_output_crypto_backend_probe -j1`（QT_QPA_PLATFORM=offscreen）→ **100% passed，3/3**（可用路径 / 空-目录假 PATH 不可用路径 / 探测不读缓存），0.73 s。
- gate 1 的 CLI 半边（`sicnu_geo_rs_cli outputs pack --check-backend` 退出码 + JSON + `cli_outputs_crypto` python 套件）：**blocked-by-master-defect**（CLI 链接行含 libsicnu_agent.so → libqgis_gui.so；见 master 红缺陷记录）。代码已编译（`src/cli/CMakeFiles/sicnu_cli_io.dir/outputs_crypto_commands.cpp.o` 已生成）。若收尾 rebase 后 #3003 已合入则补跑并回填。

## Phase 2/3（工作包 B/C）— Qt-free 部分已验证；GUI 视图测试 blocked-by-master-defect

- `ctest -R "test_output_export" -j1` → **100% passed，18/18**（含 `test_output_export_convert` 新增"三种结局各触发 started+ending"用例：completed/failed/cancelled；cancelled 断言 staging manifest 保留 + 目标未发布），13.8 s。
- `ctest -R "test_output_crypto|test_export_archive|test_output_catalog|test_output_retention" -j1` → **exit 0（84 tests，208.9 s，无失败行）**。
- `test_download_center_restore`（gate 4 全链断言 + gate 3 的 kind 映射）、`test_data_doctor_dialog`、`test_download_center`：**blocked-by-master-defect**（qgis_gui 直链/传递）。二进制未构建 → 不执行（避免 NOT_BUILT 假红）。

## Phase 4（工作包 D）— Qt-free 部分已验证；Doctor 用例 blocked-by-master-defect

- `ctest -R "test_output_retention" -j1` 已含于上条 exit 0 的 84 tests（新增 2 用例：temp 统计/delta 语义、sidecar 往返与外来 schema 拒绝——Catch2 发现数计入 84）。
- `tests/test_data_doctor_dialog` 的"摘要含 Recoverable temp products"用例：**blocked-by-master-defect**（同上）。

## Phase 5（收口验证 · 2026-12-28 最终）

- 存在性断言（goal-template 两条命令，最终复跑）→ **0 MISSING / 0 MISSING**（exit 0）。
- gate 7 零 diff 断言（最终复跑）：`.github` → 空；`vendor pi cmake` → 空；read-only sanity（src/gui src/core cmake src/platform/digest.* src/processing/CMakeLists.txt src/app/CMakeLists.txt）→ 全空。
- gate 9（最终复跑）→ **0**。gate 8 计数（最终）→ **0**（REVIEW_LOG 两表 P0/P1 无 open 行）。
- 最终新鲜 ctest（修复提交 3cd71d0665 之后）：`test_output_crypto_backend_probe` → **3/3**；`test_output_export` → **18/18**；`test_output_retention` → **31/31**（全部 100% passed）。`test_output_archived_read` → 8/8。
- GUI 侧 TUs 编译验证（ninja 图被 D-16 缺陷截断，改用提取的原始编译命令直接编译）：`download_center_widget.cpp.o` / `results_panel_widget.cpp.o` / `data_doctor_dialog.cpp.o` / `test_download_center_restore.cpp.o` / `test_data_doctor_dialog.cpp.o` → **全部 exit 0, 0 errors**（期间抓到并修复一处真实缺陷：data_doctor_dialog 缺 workspace_service.h 完整定义）。MOC 重生成随 master 修复后的真实构建自动进行。
- `bash scripts/local-gate.sh --fast`（逐字运行）→ **exit 1**；summary：configure PASS / build FAIL / ctest FAIL（构建失败故跳过）/ node PASS（153 tests: 133 pass, 0 fail, 20 skipped）/ translations FAIL / words PASS / github PASS。三项失败逐一定性：
  - build FAIL = **D-16 两项先行缺陷**（`plugin_host_process_runtime.cpp.o`: "invalid application of sizeof to incomplete type sicnu::operators::RSOperator" + `libqgis_gui.so.1.0.0` moc 多重定义）——均为 #3003 标题所指缺陷，其持有文件（src/gui、src/plugins/host）在本 track 只读/让位；失败目标为 gate 默认目标集（sicnu_geo_rs_cli、test_run_history_dialog 等）的传递依赖，与本 track 变更无交集。
  - translations FAIL 的 4 条（QgsAbstractContentCache ×2、QgsProjectStoredObjectManagerModel ×2 缺失于 .ts）来自 **src/core / src/gui 的 QGIS 字符串**——`git diff origin/master..HEAD -- src/core src/gui` 为空，即再生输入与我方提交逐位一致 ⇒ 该 4 条失败在纯 master 上等同存在（本轮的 stash 式 A/B 操作失误作废——详见下方事故记录——但源零 diff + 脚本确定性构成等效证明）。已按 writable 修复：.ts 补录 4 条 zh_CN 条目，`check_translation_freshness.py` 复跑 → PASS（见下）。
  - 另 20 条 stale WARN（含既有 DataDoctorDialog/QObject 旧字符串）为 WARN 级，非失败项。
- **事故记录（如实）**：translations 的 stash 式 A/B 执行时工作树已全量提交（本应为空操作），`git stash pop` 因此弹出了**他人 2026-12-07 的旧 stash**（w1-34）并产生两处冲突（task_center.cpp、tests/CMakeLists.txt——均非本 track 文件）。恢复：`git checkout HEAD -- <两路径>`，工作树回到 758a453514 干净态；旧 stash 未消耗（stash list 18 条不变）；本 track 无任何本地改动丢失（当时已全部提交）。教训：A/B 前必须验证 stash push 确实产生了新条目；树干净时改用 `git worktree` 只读检查。

## Phase 6（交叉复核 · 2026-12-28）

- #1（Phase 0 基线审计）→ 完成，结论并入 BASELINE。
- #2（对抗审查）→ **P0=0，P1=3，P2=3，P3=7**；gate 2 口令/环境变量泄漏判定 **CLEAN**（逐行确认，见 REVIEW_LOG 表 2-7 行）。P1×3（QDir::Hidden 两处、recordExport 陈旧列表覆盖）与 P2×3 全部 fixed（commit 3cd71d0665）；回归用例写入 test_download_center_restore.cpp（运行随 master 修复恢复）。
- #3（Standards/Spec）→ **P0=0，P1=1，P2=3，P3=8**；全部 runnable EVIDENCE 声明由子代理独立复现绿。P1×1（.ts 上下文错位）与 P2×3 全部 fixed；P3 逐条 fixed or justified（见 REVIEW_LOG 表）。
- gate 8 计数：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → **0**。

## Phase 7（rebase / push / PR · 2026-12-28）

- 最终 rebase（push 前）→ "当前分支是最新的"（origin/master 仍为 12906c22f，#3003 未合入）。
- `git push -u origin zcode/outputs-phase5-availability-and-restore-202612` → **成功**（new branch；stderr 无 hook/BLOCKED 字样，无重试需要）。
- `gh pr create --base master --head zcode/outputs-phase5-availability-and-restore-202612 --title "feat: 产物管理五期 —— 加密导出的后端探测、下载中心恢复点与可回收产物提示" --body-file PR_BODY.md` → **PR URL: https://github.com/WindWang2/exp-rs/pull/3013**。
- **未合并**；未读取任何 PR 检查状态 / workflow 运行结果（runbook 第 7 步）。
- worktree 保留至合并（GOAL Exit 条款）。
- reviewer 修改请求到达时按 runbook 第 8 步续跑；#3003 合入后按 PR_BODY「P0 (out of scope)」节重跑被阻塞验证集。

## OUT_OF_SCOPE（范围外发现，不修）

- 进程内加密后端的引入（OpenSSL::Crypto / vcpkg openssl / libsodium）——#2873 D-1 人工决策项；本 track 仅备齐事实表（docs/security/export-encryption.md）。
- MCP HTTP 的多会话与鉴权（mcp_http_bridge / mcp_server 只读）。
- **`verifyExportedTree` 对 symlink 声明文件按目标字节哈希**（审查 2-11，先于本 track 存在的 core 行为；输出诚实无泄漏）：修复属 `output_export` core（本 track write scope 仅限恢复点钩子）→ 记 02 层债务；本 track 已在 docs/cli/outputs.md 补披露句。
- **master 红缺陷 qgis_gui moc 多重定义**（D-16）与 `sicnu_agent`→qgis_gui 传递链——修复在 #3003（开放 PR，持有 src/gui/CMakeLists.txt）；本 track 让位。
- `scripts/local-gate.sh` 的 `words` 步骤仍指向前一 track 的 planning 目录（:310，`outputs-phase4-publish-convert-202612` 前身）——对本 track 打印 not-executed；gate 9 的 GOAL.md grep 由本 track 自行执行补位。属上轨遗留，不动 scripts（不在 write scope）。
- （后续发现在此追加）

## 预算行（phase 超 1.5× 分配时追加）

（暂无）
