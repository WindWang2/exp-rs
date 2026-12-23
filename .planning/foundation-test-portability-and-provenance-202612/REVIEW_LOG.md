# REVIEW_LOG — foundation-test-portability-and-provenance-202612

三份独立审查（子代理 ≤3 额度：#1 Phase 0 基线审计已消耗，#2 对抗审查，#3 Standards/Spec 审查）。

## Review #3 · Standards/Spec 审查（子代理 #3，Phase 6）

范围：AGENTS.md 四准则 · 14 条 issue 验收逐条 · Completion gate 1–10 静态预核验。结论：§3.1/§3.3 通过；14 条中 13 满足、#2813 部分满足（P0-1）；gate 预核验 8 有望 + gate 3 阻塞于 P0-1 + gate 9 待回填。

| ID | 级 | 发现 | 处置 |
| --- | --- | --- | --- |
| R3-P0-1 | P0（已修） | `test_r35_t04_resume_store.cpp` 调 `sicnu_test::pid()` 但缺 `sicnu_test_portability.h` include（批处理脚本只覆盖了 r29）→ 编译必失败 | **fixed（审查当天即时修）**：补 include；全量 `git diff --name-only origin/master -- 'tests/*.cpp'` × `sicnu_test::` 交叉验证归零（此前按名单抽验漏了 r35，改为全量交叉验证） |
| R3-P1-1 | P1 | PR_BODY 引用尚不存在的 EVIDENCE「Phase 5 节」且 windows_gated 数字取校准前值（7，实际 9） | **fixed**：数字更正（9/4/2）；Phase 5 节随 ctest 实跑落盘（见 EVIDENCE Phase 5） |
| R3-P2-1 | P2 | gate 3/4/5/6 字面正则不覆盖全部就地迁移目标（r35、safe_mode、stac 系等） | **justified + 补齐**：gate 命令按 GOAL 原文执行（字面正则），另跑扩展正则覆盖全部迁移/回归目标族，两者均落盘 EVIDENCE；字面正则的覆盖缺口是 GOAL 文本固有，如实记 scope note |
| R3-P3-1 | P3 | `_sicnu_py_ladder_2795` 死变量 + 注释与实际注册形态不符 | **fixed**：删除（2795 测试直接用 python3，POSIX-only 已登记） |
| R3-P3-2 | P3 | DECISIONS D-10 残留 `terminateProcessTree`（D-15 已裁决不实现） | **fixed**：D-10 回填勘误（terminateProcessTree 与 getEnv 均未实现及原因） |
| R3-P3-3 | P3 | #2812 未按 issue 附带建议恢复旧环境值 | **justified**：全局初始化器的意图是二进制级恒开门（HttpAllowPrivateEnv 无析构恢复语义），保持等价形态；RAII 恢复由 ScopedEnv 在用例级承担 |
| R3-P3-4 | P3 | gate 2 逐文件清单默认仅在非零/--verbose 时输出 | **fixed（流程）**：EVIDENCE 附 `--verbose` 全量输出节 |
| R3-P3-5 | P3 | `tool-contracts.md` 前向引用 `docs/security/network-boundaries.md`（随 #2866 落地） | **justified**：GOAL 明示互链目标；正文已文字披露"随安全 track 落地" |

## Review #2 · 对抗审查（子代理 #2，Phase 6）

范围：可移植层语义/竞态/回收、resume 身份绕过面、surface 对调度影响、#2834 拒绝面、#2803 独立推导、#2815 fixture 有效性。结论：**P0 = 1，P1 = 0**；#2803 新期望经独立推导确认正确（系数序 [const, Lat, Lon, H]，Δlat=−5e-5/Δlon=0）；surface 透传无调度影响实锤（latencyClass 钉死 Background、显式 lane 优先、JobRequest.source 无消费者）；#2834 NOTHING-created 位置确认。

| ID | 级 | 发现 | 处置 |
| --- | --- | --- | --- |
| R2-P0-1 | P0（已修） | `sicnu_test_portability.h unsetEnv` Windows 分支 `_putenv_s(name, nullptr)` 触发 UCRT invalid-parameter handler → 进程终止 + mini-dump（MSDN 明文）；命中的是本 track 要解锁的 Windows lane 本身 | **fixed（审查当天即时修）**：改为文档化的删除形态 `_putenv_s(name, "")`；头注释记录 MSVC 空串=删除语义及 `setEnv(name,"")` 在 Windows 同义于 unset 的行为差异（全部 src 侧 flag 读取器对空值/缺席同判，跨平台行为等价） |
| R2-P2-1 | P2 | `setEnv(name,"")` 在 MSVC 是删除而非设空 | **fixed（随 P0）**：头注释明示；现有调用点读侧语义等价，无行为后果 |
| R2-P2-2 | P2 | `warper_test_helpers.h makeSyntheticRpcRasterRealistic` 注释声称系数序 index1=经度（pre-existing 注释错误，与 #2803 修正的正确序矛盾） | **OUT_OF_SCOPE**：该文件不在本 track 写范围（tests 公共 fixture 只读属追溯性修正）；已在本表记录，供后续 track 认领 |
| R2-P3-1 | P3 | ladder `_add_file_stat(digest, binary, build_dir)` 在 TEST_EXECUTABLE 解析到 build_dir 外时 `relative_to` 抛未捕获 ValueError | **fixed**：try/except 兜底整路径哈希；`--help` exit 0 + 语法校验通过 |
| R2-P3-2 | P3 | `_sicnu_py_ladder_2795` 死变量（与 R3-P3-1 同源） | **fixed**：已在 Review #3 处置中删除 |
| R2-P3-3 | P3 | `resumeRunImpl` 的 surface 注释对"GUI 恢复 CLI run"路径言过其实（GUI 调用传空 → gui，与 master 相同） | **fixed**：注释改写为"CALLER's surface：CLI resume 传 cli，其余调用者保持空 fallback，与 master 一致" |

## Review #1 · Phase 0 基线审计（子代理 #1，Phase 0）

独立复算 POSIX 分类（21 unconditional / 7 partial / 63 guarded）与开放 PR 交集；其 `::` 前缀 grep 漏裸调用由主代理以 GOAL 原文模式修正（D-02）。完整报告已归纳进 BASELINE §5/§10。
