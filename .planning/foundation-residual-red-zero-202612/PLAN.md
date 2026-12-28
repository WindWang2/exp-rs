# PLAN — foundation-residual-red-zero-202612

跟踪 GOAL 的阶段表；每轮内循环协议见 GOAL「内循环协议」。本文件记录轮次到工作包的映射与状态。

## 轮次映射

| 轮 | 工作包 | 条目 | 状态 |
| --- | --- | --- | --- |
| R0 | Phase 0 | 基线审计、11 项定向复现、链接失败定位、编译探针、GOAL/BASELINE 落盘 | 完成：基线审计/复现/探针落盘；基线漂移（#2994/#3000）识别并记 D-006 |
| R1 | A | item-5 `test_obia_main_window` 链接恢复 | 完成：obia 两层断链归因（#3003 gui + 归档序）；qgis_app_classify 直接依赖修复；11/11 绿（a42c62f224） |
| R2 | A | item-1 `test_m2_dialog_stress`、item-2 `test_batch_processing_dialog` | 完成：m2 3/3、batch 5/5 当前基线态全绿 → closed-as-passing（空匹配假绿已纠正，用注册名重跑） |
| R3 | A | item-3 `test_edit_roi_semantics`、item-4 `test_mission_runtime_parity` | 完成：edit_roi 夹具单哨兵修复（GeoTIFF 单 GDAL_NODATA 实证，D-008）5/5 绿；mission needle+编译面修复（D-007）4/4 绿（a42c62f224） |
| R4 | B | item-6 `qgis_python.cpp` ConvertInvalidToNull + 探针 | 完成：QStringConverterBase 修复 + 探针 rc=1→0（更早轮次提交 167658e6b1） |
| R5 | B | item-7 Rule 11/13、item-8 `--allowlist`、嵌入 lane `test_fixture_python_host` | 完成：门禁 6 缺陷 + 3 漂移修复（221→0，12 分节绿）；debt 8→2 + --allowlist 8 分支实测；test_fixture_python_host 落地，ci-full 嵌入 lane 链接验证在途（[447/3988]） |
| R6 | C | item-9 lab14 preflight 裁决 + 再生成 | 完成：编译器侧裁决（D-011）；lab14 再生成 13606B；--check 0 drifted；w6b 23/23 + drift-free 绿（更早轮次提交 167658e6b1） |
| R7 | C | item-12 `execution_id.h`、item-13 `test_gdal_errors.cpp`（两条 P2 随附清偿） | 完成：execution_id.h closed-as-passing（两路径均不适用 + 危害已结构性解决）；test_gdal_errors 残留 include 删除，×2 复跑绿 |
| R8 | C | item-10 mission 复跑判定、item-11 `test_network_probe` loopback 例 | 完成：mission 复跑判定=测试侧修复（非自愈，D-007）；network_probe loopback 用例落地并注册，9/9 绿（复验在途） |
| R9 | D | 台账 `docs/development/master-residuals.md` + 收尾全量快速套件（仅一次） | in_progress：台账 13 行已追加 master-residuals.md（open=0）；linux-dev 全图构建 7787 步 + 单次 fast suite 待排 |
| R10 | D | 缓冲轮 / PR_BODY | pending：缓冲轮 / PR_BODY |

## 台账行定义（gate 5 的"11 行"）

口径裁决见 DECISIONS D-005。主表 11 行 = item-1…item-11（5 基线红 + 3 P1 + lab14 + mission + network_probe）；
另 2 行 P2（item-12 `execution_id.h`、item-13 `test_gdal_errors.cpp`）随附清偿，同表记录，状态域相同。
`docs/development/master-residuals.md` 追加本 track 小节（#2991 已建 8 项表）。

## 验证入口

- configure/build/test：`cmake --preset linux-dev` / `cmake --build --preset linux-dev --target <t>` / `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<family>' -j1`
- 嵌入 Python 线：`cmake --preset ci-full`（SICNU_EMBED_PYTHON=ON，输出 `.build/ci-full`，见 DECISIONS D-003）
- 收尾全量（仅 R9）：`python scripts/dev/run_fast_suite.py`
- 门禁：`bash scripts/local-gate.sh --fast`
