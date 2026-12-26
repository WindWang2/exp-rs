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
| （R1 进行中） | | | | | | | |

## OUT_OF_SCOPE（发现即记，不在本 track 处理）

- （待记录）
