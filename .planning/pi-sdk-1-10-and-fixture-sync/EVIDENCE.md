# EVIDENCE — pi-sdk-1-10-and-fixture-sync

政策：每条能力声明映射到本地命令 + 退出码，或如实标注 not-executed。无 CI 证据（GOAL 禁引）。

## Phase 0（2026-12-16）

| 命令 | 结果 |
| --- | --- |
| `git fetch origin --prune` | exit 0；origin/master `28d13f2ff8..9af771a925`（新分支 devin/1797434554/-4680/-4762 出现） |
| `git rev-parse origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd` |
| `git rev-list --count 239ce0303..origin/master` | `60` |
| `git log --oneline 239ce0303..origin/master -- <写范围 pathspecs>` | 空输出（60 提交零触碰写范围） |
| `gh auth status` | exit 0，`WindWang2` keyring 登录 |
| `gh pr list --state open --limit 50 --json number,title,headRefName` | 首查 `[]`；子代理复核时 `[{2542, devin/1797434909-cancel-notification}]`；files 交集 ∅ |
| `npm view @earendil-works/pi-coding-agent@1.10.0 dist.integrity dist.tarball dependencies --json` | exit 0（值见 BASELINE §5） |
| `npm view …@1.10.0 gitHead engines --json` | `{"node":">=22.19.0"}`（gitHead 未发布） |
| `npm view … dist-tags time --json` | latest=1.10.0；1.9.0/1.9.1/1.10.0/1.8.0 时间戳见 BASELINE §5 |
| npm tarball 下载 + `sha256sum` | `a8b6f0e05aa30d86a01151faea1a5571b894783fb4c2aefc181005a119f2a7f4` |
| SRI 复核（raw .tgz sha512-base64） | `sha512-9300XHCA+1ZeRH8QeDhA2JVKhDhRAtyUZ5/goIzDMy0dfmNH+K4/wtLZczrSy10KyULW3c2a6E8XLmHqr6rArg==` == registry dist.integrity |
| `git ls-remote --tags https://github.com/earendil-works/pi.git` | v1.8.0=`867444aa…` v1.9.0=`1a6ac0bd…` v1.9.1=`85d8aa11…` v1.10.0=`23b38e60…` |
| codeload v1.10.0 归档下载 + `sha256sum` | `1545d321b325bb6238df18be7bd8f0e28222265b500eccb22ea47ea564c9bafd` |
| v1.10.0 源内 `model-runtime.ts` sha256 | `0ef67e915213660f47f1f795bd609067ba4537c963b36d849a24d7f3e0412fa3`（≠ 1.8.0 `696c1d1a…`） |
| 1.10.0 dist 锚点 `grep -cF`（7 项） | 全部 == 1 |
| `dist/core/model-runtime.d.ts` sha256 | `9afd3e379b8fa12030075dbc6c983cc8652bd7c3a41ccd7e4d9e10b8c5017758`（== 1.8.0 before_sha256，字节级相同） |
| `dist/core/model-runtime.js` sha256 | `e1fda34a4e82e1062442b7bda82d8cf7d443cbf4a8a05d5d7a1b7bfa3111f0f5`（≠ 1.8.0） |
| `rg -n '1\.7\.0\|1\.8\.0\|pi-1\.[0-9]\.0-runtime\.lock\.json' <夹具四文件>` | 7 命中（BASELINE §7 命令 A 全表；子代理 #1 独立复核一致） |
| Node linux-x64 归档下载 + `sha256sum` | `061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2` == 锁钉定值 |
| `git worktree add …` | exit 0，HEAD `9af771a925` |
| `git check-ignore -v .planning/pi-sdk-1-10-and-fixture-sync/GOAL.md` | `.gitignore:942:!.planning/…/*.md` + exit 0（-v 负模式行为）；plain 形式 exit 1；`git status --porcelain` → `?? .planning/pi-sdk-1-10-and-fixture-sync/`（D-004） |
| gate 10 预检 `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | `0` |
| 子代理 #1（Phase 0 基线审计，只读） | 完成：CHANGELOG 三段独立解包核对（发现 1.10.0 BC 1 条）、registerPendingNamespace 签名与调用点、夹具清单独立一致、开放 PR 复核 |

资源日志：Phase 0 无编译/测试构建，仅网络与文本操作，无 60s RSS 日志需求。

git status --porcelain（Phase 0 commit 前）：见下方首 commit 记录。

## Phase 1（WP-A）

（进行中，证据随做随记）

## OUT_OF_SCOPE

（Phase 0 暂无；延续上波 O1-O4 登记惯例）
