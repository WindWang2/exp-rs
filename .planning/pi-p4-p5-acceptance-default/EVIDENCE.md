# EVIDENCE — pi-p4-p5-acceptance-default

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。本地构建/测试证据仅存本文件与 `build-logs/`（本地目录，经 `.git/info/exclude` 排除）。SDK 版本标注：**1.5.2**（D1）。

## 预算计量

| Phase | 结束时间 | 工具调用次数（约） | 触及文件数 | 备注 |
| --- | --- | --- | --- | --- |
| 0 | 2026-12-03 | ~45 | 7（planning 5 + .gitignore + worktree） | 无超包线 |

## Phase 0 — 基线审计（2026-12-03）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| origin/master | `git rev-parse origin/master` | 0 | `c728cf9a8026d3f03070a6b755652cbc1a4e591e`（与基线一致） |
| 增量提交 | `git log --oneline c728cf9a..origin/master` | 0 | 空输出 |
| 03 合入检查 | `rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp` | 1 | 0 命中；`pi_process.cpp:250-251` 仍 pin 1.5.2 → 按 D1 以 1.5.2 执行 |
| 03 远端分支 | `git rev-parse --verify origin/zcode/pi-sdk-1-7-integration` | 非 0 | 不存在（仅本地分支 10ee82ff46） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | #2241–#2252 共 11 个，全部 fix/merge；文件清单见 BASELINE §3 |
| 默认常量 | `rg -n -i 'native' src/agent/agent_copilot_dock_widget.cpp` | 0 | 权威默认 = L204 QSettings fallback `"native"`；无 `src/app/preferences*` |
| 密钥探测 | `printenv` 逐变量存在性 | — | 8 个变量全 UNSET（BASELINE §8 表） |
| pwsh | `which pwsh powershell` | 非 0 | 均不存在 → P5 探针本机 not-executed（D6） |
| 系统 Node | `node --version` | 0 | v24.21.0 |
| 系统 Python | `python3 --version`；`import numpy, osgeo`；`import rasterio` | 0/0/1 | 3.14.10；gdal+numpy OK；rasterio 缺失 |
| CPython 3.12 | `command -v python3.11/3.12/3.13` | 非 0 | 均不存在 → 受管 Python 环境不可准备（D7） |
| worktree | `git worktree add ../exp-rs-pi-p4-p5-acceptance-default -b zcode/pi-p4-p5-acceptance-default c728cf9a` | 0 | 建立成功 |
| 白名单自检 | `git check-ignore -v .planning/pi-p4-p5-acceptance-default/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |

配置取证（D3）：

| 尝试 | 命令要点 | 退出码 | 结论 |
| --- | --- | --- | --- |
| configure-1 | `cmake --preset dev-default` | 1 | OpenCV 缺失（系统无 opencv cmake 包） |
| configure-2 | 加 `-DOpenCV_DIR/-DCMAKE_BUILD_RPATH` 指向主 checkout `.scratch/ui-build-deps/opencv`；复制 `_deps` subbuild | 1 | 复制缓存含旧绝对路径，pybind11 subbuild 失败 |
| configure-3 | 改用 `-DFETCHCONTENT_SOURCE_DIR_PYBIND11/_CATCH2` 指向主 checkout `build-dev/_deps/*-src`，删除 stale subbuild/build | 0 | 成功（Generating done 41.1s） |

构建资源：`build-logs/resource-monitor.log`（60 s 间隔：load、RSS、ninja 进程数）；本机 load/RSS 可测 → 降级触发器可执行，未记录 not-executed。构建并行固定 `-j2`。

### git status --porcelain（首次 commit 前）

```text
（此处粘贴首次 commit 后 Phase 0 小节的 porcelain 输出——见下方 Phase 0 commit 条目）
```

## P4-REAL（真实模型采样）

status: **not-executed**

- 依据：`SICNU_PI_P4_API_KEY` / `SICNU_PI_P4_BASE_URL` / `SICNU_PI_P4_MODEL` 全部 UNSET（2026-12-03 探测，BASELINE §8）；`llm_config_manager` 无产品级密钥环境变量（D5）。
- 真实开关分支已实现并在无密钥下验证 SKIP/失败语义（Phase 2 取证）；Windows 宿主全链路（SDK/product/python 三 stage + 真实端点）待密钥与 Windows 宿主，均 not-executed。
- 采样记录：无（0 次真实调用；不伪造）。

## 验收矩阵逐行（GOAL Mission 四行）

| 行 | 命令 | 退出码 | 截图 | 状态 |
| --- | --- | --- | --- | --- |
| SDK 与模型兼容 | Phase 1 取证 | — | — | pending |
| 离线·搬迁 | `pwsh scripts/pi_p5_release_probe.ps1 ...` | — | — | pending（本机预期 not-executed，guard 取证见 Phase 4） |
| 结果界面 | Phase 1 取证 | — | — | pending |
| 双语 | Phase 1 取证 | — | — | pending |

## OUT_OF_SCOPE

（空——发现即记）

## 存在性断言（runbook 第 6 步，Phase 8 前执行）

（pending）
