# EVIDENCE — teaching-magic-wand-and-background-export-202612

证据纪律：每条能力声明 → 本地命令 + 退出码；未执行项显式标 not-executed。无 CI 读取。

## Phase 0 — 基线（2027-01-01）

| 命令 | 结果 |
| --- | --- |
| `git fetch origin --prune` | exit 0；`origin/master` = `f4ac91982bba75a003942fe069fea6143cb6db0d`（较 GOAL 基线 `8610e22ff` 前进 10 提交，清单见 BASELINE §1） |
| `gh auth status` | Logged in (WindWang2, https, keyring) |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]` → 0 条开放 PR |
| `gh pr view 3022 --json title,body` | AG3-02-F06 裁决原文在案（asset:export 不下放 / 两工具下放 + 两项对等保障） |
| `cmake --preset linux-dev` | exit 0（worktree `.build/linux-dev`） |
| `ctest -N -R '^phase_gates$'` | 匹配 1（#1779） |
| `ctest -N -R '^module_registry$'` | 匹配 1（#1777） |
| `ctest -N -R 'test_classification_studio_widget::'`（二进制未建时） | 匹配 0（发现依赖目标构建；构建后重记） |
| `ctest -N -R 'test_asset_output_tools::'`（二进制未建时） | 匹配 0（同上） |

基线定向构建：`cmake --build --preset linux-dev -j2 --target test_classification_studio_widget
test_asset_output_tools test_swipe_map_tool test_roi_spectrum_tool` → 结果与退出码见下
（构建资源监测：load/RSS 每 60 s → /tmp/track05_buildlog.txt，摘要粘本节）。

（待补：基线构建退出码；基线 `ctest -N` 匹配数；基线首轮定向运行结果；
夹具 dump 记录；各工作包 commit 后 `git status --porcelain`。）

## OUT_OF_SCOPE

（待补：魔棒形态学后处理、多种子生长；导出增量/断点续传；其余随记）

## Budget log

（超 1.5× 阶段配额时按 GOAL 规定追加行；当前：无）
