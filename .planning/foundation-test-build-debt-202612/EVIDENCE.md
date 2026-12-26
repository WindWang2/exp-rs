# EVIDENCE — foundation-test-build-debt-202612

政策：每条能力断言 = 本地命令 + 退出码；未执行的明记 not-executed。不读取任何 CI 状态。

## Phase 0

### fetch 与 SHA
- `git fetch origin --prune` → exit 0
- `git rev-parse origin/master` → `c1025a7d6ba29b4c8fefe40f88209f73c651c626`（GOAL 基线 `8e5b6a368` 之后 30+ 提交，清单见 BASELINE §1）
- `gh auth status` → 已登录（keyring），exit 0

### 开放 PR 文件级比对（只读正文/标题/文件清单，零 CI 读取）
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → 2 个：#2882、#2917
- `gh pr view 2882 --json files --jq '.files[].path'` → ~100 文件，含 24 个测试 `.cpp`、不含 `tests/CMakeLists.txt`；`gh pr view 2917 --json files` → 16 文件，含 `tests/CMakeLists.txt` 与 `tests/test_descriptor_outputs.cpp`
- `gh pr diff 2882`（读 `.planning/master-test-burndown-202612/TRIAGE.md`）→ 成功；关键经验句："实证树快速通道价值持续：test_rs_operators 大二进制构建 ~10min 一波"
- 两 PR 均不覆盖本 Mission ≥50% → 继续

### configure
- `cd worktree && CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --preset linux-dev` → **exit 0**（日志 /tmp/tbd-configure.log）
- 构建目录：`.build/linux-dev`（D-001）

### 度量脚本（红）
- `python3 -I scripts/dev/test_build_debt.py` → exit 1
  - 输出（经审计子代理 #1 的 2 个 P0 修复 + prefix 回归修复后，与其独立复算逐项一致）：`production sources compiled directly by test targets: 250 (1193 target compilations)`；`sources compiled by >= 2 targets: 174`
  - 口径：消费方只计可执行目标（D-013）；`range_cache_disk.cpp` 仅被库目标编译 → 出列
  - 修复轨迹：初版 236/1115/168（union、无 include）→ 修正口径 235/1114 → 审计 F01/F02 修复过程中一度 205（prefix 回归）→ 终版 **250/1193/174**（与独立复算一致）
- `python3 -I scripts/dev/test_build_debt.py --json` → exit 0（快照 /tmp/tbd-baseline.json：unique=250, hits=174）
- 审计抽样复验：`--file src/processing/algorithms/temporal/temporal_time.cpp` → 1 目标（w4_44）✓；`--file src/processing/gdal/gdal_dataset_wrapper.cpp` → 12 ✓；`--file src/app/workbench/mission_run_authority.cpp` → 4 ✓；`--file src/app/dialogs/atmospheric_dialog.cpp` → 2 ✓

### 资源监控
- 监控循环已启动（每 60s load + RSS → /tmp/tbd-resources.log）；构建期间未触发降级阈值（RSS 阈值 ≈43GB、load 阈值 24；实测峰值 RSS ~7GB / load ~9）

### 闭包构建（R1 范围前置，兼干跑基线载体）
- `ninja -j2 -C .build/linux-dev <dialog 族 23 目标>` → 进行中，完成后回填 exit code 与干跑数字

## 轮次表

| 轮 | 分组 | 改动目标 | 计数前→后 | 构建 exit | 测试前 | 测试后 | commit |
| --- | --- | --- | --- | --- | --- | --- | --- |
| R1 | `test_fixture_dialog`（7 源；23 helper 调用 + 1 仿写 `test_parity_state_mirror_r4`） | 24 个对话框族目标 | 编译 1193→1027；`rs_scan_pool` 66→42；hits 174→174（其余为直接站点簇，后续轮处理） | 初版 AUTOMOC ON 失败（4 处 moc 双定义，见 D-006）→ `qt6_wrap_cpp` 逐头 moc 重建 **exit 0**（61 步） | 24/24 rc=0 | 24/24 rc=0，用例集差集 0 | （本节下方） |

### R1 证据明细

- 夹具库前运行：`QT_QPA_PLATFORM=offscreen timeout 900 ./tests/<t>` ×24 → 全部 rc=0（/tmp/tbd-run-before-summary.txt，每个 1–5s）
- 夹具库前用例普查：`./tests/<t> --list-tests` ×24 → 24 份清单（/tmp/tbd-cases-<t>-before.txt）
- 重建：`/usr/bin/ninja -j2 <24 目标>` → R1b exit 0（/tmp/tbd-build-r1b.log，61 步，0 FAILED）
- 夹具库后运行：同命令 ×24 → 全部 rc=0（/tmp/tbd-run-after-summary.txt）
- 用例集合比对：24 组 before/after diff 全空（`grep -c CASE-DIFF` → 0）
- 干跑复测：`touch src/app/widgets/rs_scan_pool.cpp && ninja -n <族目标>` → **94 步 → 26 步**（1 对象 + 1 ar + 24 链接；基线为 23×4 步 + 2 噪声）
- nm 抽查（gate 5）：`nm --defined-only tests/libtest_fixture_dialog.a | grep -c _ZN5sicnu3app10RsScanPoolC1Ev` → **1**（夹具内恰一次定义）；`nm -C tests/test_data_doctor_dialog | grep "T sicnu::app::RsScanPool::RsScanPool"` → 单一定义（来自夹具档拉取）
- 债务脚本：`python3 -I scripts/dev/test_build_debt.py` → `250 (1027 target compilations)`、hits 174、`rs_scan_pool.cpp 42`

## 挂起噪声说明

干净树上有恒定 3 步挂起（`libsicnu_contracts.a` → `libsicnu_agent.so` → `test_parity_state_mirror_r4` 链接）——出现在所有干跑测量两侧，非本 track 改动引入；已从对比中双侧扣除叙述。

## OUT_OF_SCOPE（发现即记，不在本 track 处理）

- （待记录）
