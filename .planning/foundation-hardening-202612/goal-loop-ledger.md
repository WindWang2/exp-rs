# goal-loop ledger — foundation-hardening-202612

（goal-loop 技能的轮次账本；详细证据在 EVIDENCE.md，处置在 BASELINE.md）

| 轮 | 改动 | 验证 | 通过? | 下一步 |
| --- | --- | --- | --- | --- |
| P0 | 基线审计 + worktree + 规划落盘（commit 3d720d34dc） | origin/master=c728cf9a 0 新提交；307 P2 解析=声明；11 PR 重叠判定 | ✅ | R1 |
| R1.1 | scan_sleep_assert.py（window=2 口径=171 基线） | `--root tests` → 171/554 | ✅ | R1.2 替换 |
| R1.2 | 14 文件 66 处机械转换 + 5 负向回退 = 61 净 | 重扫 → 110 ≤ 127 | ✅ | R1.3 CI |
| R1.3 | tier=platform 标签×5、windows/macos-test-tier job、run_test_tier.{ps1,sh}、diagnose_flake.ps1 | YAML 解析 OK；rg ≥2 命中；--list OK；pwsh 无→ps1 运行 not-executed | ✅ | R1d 本地 ctest |
| R2-pre | 5 个 swarm_p2 测试二进制（10 条 P2 的红用例）+ pathInsideRoot 导出 | 待构建后跑红 | ⏳ | 红 → 修 10 条 → 绿 |
| 阻塞 | 全量构建 -j2 进行中（827/10844） | 资源日志：load≈5/16核，RSS≈1.4G | ⏳ | 通知后继续 |

卡壳升级计数：0。预算：Phase 0+R1 内时间远低于包线（无超支行）。

| R2–R9 | 8 轮 P2 清偿：65 条处置（43 fixed 红→绿、1 already-fixed、20 deferred、1 wontfix） | 每轮定向 ctest + 相邻回归全绿；swarm_p2 套件 47/47 | ✅（数量未达 80，已声明） | R10 |
| R10 | ADR 19 组 33 重命名 + README 映射 + CLAUDE.md/goal-template 注记 + build.cmd 移出 | uniq -d 空；rg 0 命中；三脚本缺失 | ✅ | Phase 5–8 |
| P5–P8 | 三份独立审查（P0/P1 全处置：3+1+5 P1）→ 派生快照重生成 → rebase(259ec4bfb5) → push → PR #2257 | tier 5/5 · swarm 47/47 · modules 567/567 · scan 126；build 0 | ✅ | 结束（PR 不合并） |
