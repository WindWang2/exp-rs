# PR_BODY — swarm-p2p3-wave2-202612

（stub — R12 生成正式处置表;格式照 wave 1：每条一行的处置表,状态 ∈ {fixed, fixed-test, already-fixed, not-reproduced, wontfix-with-reason, deferred-owned-by-3002, deferred-qgis-vendored, needs-product-track},每行一个证据指针。）

## 顶部声明（收尾时填写）

- 未使用 CI,验收全部来自本地命令（命令+退出码见 EVIDENCE.md）。
- 未处置分片声明:REMAINDER 252 条（src/processing 112、src/operators 84、src/cli 31、scripts 21、杂项 4）——wave 3 续跑,清单与已处置集合见 `.planning/swarm-p2p3-wave2-202612/lists/`。
- `scripts/local-gate.sh` 在 origin/master(dec0e3d243) 不存在 → gate 7 如实记录 not-executed + 等价定向验证（D-6）。
