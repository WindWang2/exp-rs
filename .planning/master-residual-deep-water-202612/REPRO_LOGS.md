# REPRO_LOGS — 8 项定向复现的 CTest/Catch2 原始输出摘录

> 由 `scripts` 外的一次性提取器从本机 ctest 日志生成：每个家族一张逐例结果表 + 失败用例的 Catch2 输出原文块（未改动）。完整日志仅存于本机 `/tmp`，此处是可持久化的摘录。

## A. 基线 `8e5b6a3688`（#2883 合入前）—— 2026-12-27 00:1x–00:3x

环境：`cmake --preset linux-dev` exit 0；`cmake --build --preset linux-dev -j 2 --target <9 目标>` exit 0（冷构建）；`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<regex>' -j1`。

### `repro-R1.log` — 12 tests, 3 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 1006 | 1/12 | PASS | build wiring drift gate |
| 1007 | 2/12 | PASS | build wiring drift: no duplicate target definitions |
| 1008 | 3/12 | PASS | build wiring drift: registered test sources exist |
| 1009 | 4/12 | PASS | build wiring drift: listed sources exist |
| 1010 | 5/12 | PASS | build wiring drift: link closure |
| 1011 | 6/12 | PASS | build wiring drift: platform link guards |
| 1012 | 7/12 | PASS | build wiring drift: no duplicate add_subdirectory |
| 1013 | 8/12 | PASS | build wiring drift: embedded sources' named dependencies are linked |
| 1014 | 9/12 | **FAIL** | build wiring drift: embedded sources' companion bodies are provided |
| 1015 | 10/12 | **FAIL** | build wiring drift: test TUs include the Qt classes they use |
| 1016 | 11/12 | **FAIL** | build wiring drift: Q_OBJECT embeds have moc output available |
| 1017 | 12/12 | PASS | wiring oracle rules kill injected faults (mutation) |

失败原文：

```text
Filters: "build wiring drift: embedded sources' companion bodies are provided"
Randomness seeded to: 1159706618

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_build_wiring_drift is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
build wiring drift: embedded sources' companion bodies are provided
-------------------------------------------------------------------------------
../../tests/test_build_wiring_drift.cpp:3110
...............................................................................

../../tests/test_build_wiring_drift.cpp:3115: FAILED:
  REQUIRE( v.empty() )
with expansion:
  false
with message:
  embed companion bodies:
  embedded outputs_crypto_commands.cpp uses cli_commands.h but its body
  cli_commands.cpp is neither embedded nor linked by cli_outputs_crypto_shim
  (compiled by: sicnu_geo_rs_cli)

===============================================================================
test cases: 1 | 1 failed
assertions: 1 | 1 failed
Filters: "build wiring drift: test TUs include the Qt classes they use"
Randomness seeded to: 2679476813

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_build_wiring_drift is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
build wiring drift: test TUs include the Qt classes they use
-------------------------------------------------------------------------------
../../tests/test_build_wiring_drift.cpp:3118
...............................................................................

../../tests/test_build_wiring_drift.cpp:3123: FAILED:
  REQUIRE( v.empty() )
with expansion:
  false
with message:
  missing direct includes:
  test TU uses QJsonValue without including <QJsonValue>: /home/kevin/projects/
  rs-studio/exp-rs-master-residual-deep-water-202612/tests/
  test_scripts_ocr_p1_2796.cpp
  test TU uses QJsonValue without including <QJsonValue>: /home/kevin/projects/
  rs-studio/exp-rs-master-residual-deep-water-202612/tests/
  test_conversation_fork_export.cpp
  test TU uses QJsonValue without including <QJsonValue>: /home/kevin/projects/
  rs-studio/exp-rs-master-residual-deep-water-202612/tests/
  test_conversation_list.cpp

===============================================================================
test cases: 1 | 1 failed
assertions: 1 | 1 failed
Filters: "build wiring drift: Q_OBJECT embeds have moc output available"
Randomness seeded to: 353907913

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_build_wiring_drift is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
build wiring drift: Q_OBJECT embeds have moc output available
-------------------------------------------------------------------------------
../../tests/test_build_wiring_drift.cpp:3126
...............................................................................

../../tests/test_build_wiring_drift.cpp:3131: FAILED:
  REQUIRE( v.empty() )
with expansion:
  false
with message:
  automoc drift:
  embedded rs_empty_state_widget.cpp touches a Q_OBJECT metaobject but
  test_log_panel has AUTOMOC off and no AUTOMOC-on linked target compiles the
  class
  embedded mcp_http_bridge.cpp touches a Q_OBJECT metaobject but
  test_mcp_http_bridge has AUTOMOC off and no AUTOMOC-on linked target compiles
  the class
  embedded rs_empty_state_widget.cpp touches a Q_OBJECT metaobject but
  test_r22_workbench_log_tagfilter has AUTOMOC off and no AUTOMOC-on linked
  target compiles the class

===============================================================================
test cases: 1 | 1 failed
assertions: 1 | 1 failed
```

- `75% tests passed, 3 tests failed out of 12`
- `Total Test time (real) = 623.21 sec`

### `repro-R2.log` — 19 tests, 2 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 385 | 1/19 | PASS | Slice C: identical checkpoint pipelines are identical |
| 386 | 2/19 | **FAIL** | Slice C: digest-less identical pipelines are incomplete, not identical (#2786) |
| 387 | 3/19 | PASS | Slice C: parameter divergence is located with high confidence |
| 388 | 4/19 | PASS | Slice C: missing preprocessing is located at the consumer |
| 389 | 5/19 | PASS | Slice C: different raw input state is located before any step |
| 390 | 6/19 | PASS | Slice C: dataset identity difference is non-comparable, no step walk |
| 391 | 7/19 | PASS | Slice C: absent step evidence degrades honestly to incomplete |
| 392 | 8/19 | PASS | Slice C: result divergence without process divergence, honest confidence |
| 393 | 9/19 | PASS | Slice C: mixed digest modes are unknown, never guessed |
| 394 | 10/19 | PASS | Slice C: student-only terminal step keeps the verdict equivalent |
| 395 | 11/19 | PASS | Slice C: analysis is deterministic across repeated runs |
| 396 | 12/19 | **FAIL** | Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787) |
| 397 | 13/19 | PASS | Slice D: operator group acceptance without output evidence is incomplete (#2787) |
| 398 | 14/19 | PASS | Slice D: without a profile the same difference is a real divergence |
| 399 | 15/19 | PASS | Slice D: parameter tolerance accepts within-window and reports outside-window |
| 400 | 16/19 | PASS | Slice D: geometry-key differences classify as geometry divergence |
| 401 | 17/19 | PASS | Slice D: profile documents are strict and versioned |
| 402 | 18/19 | PASS | Slice D: invariant reference evaluates honestly, gaps are named |
| 423 | 19/19 | PASS | Slice C: identical pipeline but a failed student run is never 'identical' |

失败原文：

```text
Filters: "Slice C: digest-less identical pipelines are incomplete\, not identical (#2786)"
Randomness seeded to: 2063710416

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_experiment_debugger is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
Slice C: digest-less identical pipelines are incomplete, not identical (#2786)
-------------------------------------------------------------------------------
../../tests/test_experiment_debugger.cpp:695
...............................................................................

../../tests/test_experiment_debugger.cpp:718: FAILED:
  REQUIRE( gapNamed )
with expansion:
  false

===============================================================================
test cases: 1 | 1 failed
assertions: 6 | 5 passed | 1 failed
Filters: "Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787)"
Randomness seeded to: 2699239862

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_experiment_debugger is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
Slice D: operator group rule accepts a different but declared-equal operator
         (_ocr_p1_2787)
-------------------------------------------------------------------------------
../../tests/test_experiment_debugger.cpp:1037
...............................................................................

../../tests/test_experiment_debugger.cpp:1085: FAILED:
  REQUIRE( withProfile->verdict == (QString(QtPrivate::qMakeStringPrivate(u"" "incomplete"))) )
with expansion:
  { {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?} }
  ==
  { {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?}, {?} }

===============================================================================
test cases: 1 | 1 failed
assertions: 8 | 7 passed | 1 failed
```

- `89% tests passed, 2 tests failed out of 19`
- `Total Test time (real) =   4.56 sec`

### `repro-R3a.log` — 11 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 868 | 1/11 | PASS | QgisNetworkProbe reports Ready for a reachable WMS service |
| 869 | 2/11 | PASS | QgisNetworkProbe reports AuthenticationRequired on 401/403 |
| 870 | 3/11 | PASS | QgisNetworkProbe reports Offline on network error / timeout |
| 871 | 4/11 | PASS | QgisNetworkProbe reports Error on a non-capabilities 200 body |
| 872 | 5/11 | PASS | QgisNetworkProbe forwards authConfigId to the fetcher (credential discipline) |
| 873 | 6/11 | PASS | QgisNetworkProbe reports Ready for a reachable XYZ tile template |
| 874 | 7/11 | PASS | QgisNetworkProbe reports Offline when XYZ tile returns 404 |
| 875 | 8/11 | PASS | QgisNetworkProbe with no fetcher reports Offline (NoNetworkProbe parity) |
| 876 | 9/11 | PASS | probe refuses cloud-metadata and private hosts before any request (#2842) |
| 877 | 10/11 | PASS | probe refuses non-http(s) schemes before any request (#2842) |
| 878 | 11/11 | PASS | probe still reaches public http services (#2842 control) |

- `100% tests passed out of 11`
- `Total Test time (real) =   2.54 sec`

### `repro-R3b.log` — 2 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 879 | 1/2 | PASS | ProjectContext wires the NetworkProbe so a reachable WMS registers Ready |
| 880 | 2/2 | **FAIL** | ProjectContext default create() builds its own probe (production path) |

失败原文：

```text
Filters: "ProjectContext default create() builds its own probe (production path)"
Randomness seeded to: 2763286038

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_project_context_remote_probe is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
ProjectContext default create() builds its own probe (production path)
-------------------------------------------------------------------------------
../../tests/test_project_context_remote_probe.cpp:244
...............................................................................

../../tests/test_project_context_remote_probe.cpp:285: FAILED:
  CHECK( wmsSnapshot->state() == AssetState::Ready )
with expansion:
  7 == 2

../../tests/test_project_context_remote_probe.cpp:289: FAILED:
  CHECK( wmsStructure->valid )
with expansion:
  false

../../tests/test_project_context_remote_probe.cpp:291: FAILED:
  CHECK( wmsStructure->layerNames == QStringList{ (QString(QtPrivate::qMakeStringPrivate(u"" "imagery"))) } )
with expansion:
  {  }
  ==
  { { {?}, {?}, {?}, {?}, {?}, {?}, {?} } }

../../tests/test_project_context_remote_probe.cpp:292: FAILED:
  CHECK( wmsServer.connections() >= 1 )
with expansion:
  0 >= 1

===============================================================================
test cases:  1 |  0 passed | 1 failed
assertions: 14 | 10 passed | 4 failed
```

- `50% tests passed, 1 tests failed out of 2`
- `Total Test time (real) =   0.78 sec`

### `repro-R4.log` — 1 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 1553 | 1/1 | **FAIL** | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities |

失败原文：

```text
Filters: "R31-T01 WP15: directed unload understands package and load identities"
Randomness seeded to: 1814472610

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_r31_t01_model_identity is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
R31-T01 WP15: directed unload understands package and load identities
-------------------------------------------------------------------------------
../../tests/test_r31_t01_model_identity.cpp:148
...............................................................................

../../tests/test_r31_t01_model_identity.cpp:192: FAILED:
  CHECK( registry.cachedSessionCount() == 1 )
with expansion:
  2 == 1

../../tests/test_r31_t01_model_identity.cpp:195: FAILED:
  CHECK( directedReloadA.get() != reloadA.get() )
with expansion:
  0x0000561a872579d0 != 0x0000561a872579d0

===============================================================================
test cases:  1 |  0 passed | 1 failed
assertions: 20 | 18 passed | 2 failed
```

- `0% tests passed, 1 tests failed out of 1`
- `Total Test time (real) =   1.22 sec`

### `repro-R5.log` — 1 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 704 | 1/1 | **FAIL** | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |

失败原文：

```text
Filters: "RS kmeans scale=false clusters on raw DN\, scale=true on z-scores (AG5-1)"
Randomness seeded to: 1318877830

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_rs_operators is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)
-------------------------------------------------------------------------------
../../tests/test_rs_operators.cpp:4647
...............................................................................

../../tests/test_rs_operators.cpp:4708: FAILED:
  REQUIRE( zs[1] == zs[3] )
with expansion:
  1.0f == 2.0f

===============================================================================
test cases:  1 |  0 passed | 1 failed
assertions: 14 | 13 passed | 1 failed
```

- `0% tests passed, 1 tests failed out of 1`
- `Total Test time (real) =   0.35 sec`

### `repro-R6.log` — 8 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 442 | 1/8 | PASS | test_experiment_benchmark_r4::duplicate truth rows are refused by typed code (r4) |
| 443 | 2/8 | PASS | test_experiment_benchmark_r4::duplicate prediction rows are refused by typed code (r4) |
| 444 | 3/8 | PASS | test_experiment_benchmark_r4::distinct rows still evaluate to the exact known answer (r4 control) |
| 445 | 4/8 | PASS | test_experiment_benchmark_r4::missing predictions extend the accuracy denominator (#2785) |
| 446 | 5/8 | PASS | test_experiment_benchmark_r4::benchmark coverage record exposes a low match rate instead of silently completing (#1582) |
| 447 | 6/8 | **FAIL** | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) |
| 448 | 7/8 | PASS | test_experiment_benchmark_r4::missing predictions count in the headline denominator (_ocr_p1_2785) |
| 449 | 8/8 | PASS | test_experiment_benchmark_r4::benchmark abstentions count once and ignore labels stay out of denominator (_ocr_p1_2785) |

失败原文：

```text
Filters: "benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582)"
Randomness seeded to: 246537720

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_experiment_benchmark_r4 is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
benchmark coverage record names every skip reason and sums to
unmatched_prediction_rows (#1582)
-------------------------------------------------------------------------------
../../tests/test_experiment_benchmark_r4.cpp:222
...............................................................................

../../tests/test_experiment_benchmark_r4.cpp:269: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "matched_samples"))) ).toInteger() == 1 )
with expansion:
  2 == 1

../../tests/test_experiment_benchmark_r4.cpp:274: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "predictions_with_unknown_predicted_label"))) ) .toInteger() == 1 )
with expansion:
  0 == 1

../../tests/test_experiment_benchmark_r4.cpp:279: FAILED:
  CHECK( coverage.value( (QString(QtPrivate::qMakeStringPrivate(u"" "unmatched_truth_rows"))) ).toInteger() == 4 )
with expansion:
  3 == 4

../../tests/test_experiment_benchmark_r4.cpp:285: FAILED:
  CHECK( result->metrics().front().value == Catch::Approx( 0.5 ) )
with expansion:
  0.33333333333333331 == Approx( 0.5 )

===============================================================================
test cases:  1 |  0 passed | 1 failed
assertions: 16 | 12 passed | 4 failed
```

- `88% tests passed, 1 tests failed out of 8`
- `Total Test time (real) =   0.35 sec`

### `repro-R7.log` — 3 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 826 | 1/3 | PASS | cn_fixtures: manifest matches the committed file set (drift gate) |
| 827 | 2/3 | **FAIL** | cn_fixtures: golden products parse to their recorded metadata |
| 828 | 3/3 | PASS | cn_fixtures: corrupt fixtures are typed refusals |

失败原文：

```text
Filters: "cn_fixtures: golden products parse to their recorded metadata"
Randomness seeded to: 771713176

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_cn_product_fixtures is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
cn_fixtures: golden products parse to their recorded metadata
-------------------------------------------------------------------------------
../../tests/test_cn_product_fixtures.cpp:190
...............................................................................

../../tests/test_cn_product_fixtures.cpp:337: FAILED:
  REQUIRE( band != nullptr )
with expansion:
  nullptr != nullptr
with messages:
  fixture: cbers4_mux_inpe.xml
  band: B1

===============================================================================
test cases:   1 |   0 passed | 1 failed
assertions: 256 | 255 passed | 1 failed
```

- `67% tests passed, 1 tests failed out of 3`
- `Total Test time (real) =   0.48 sec`

### `repro-R8.log` — 1 tests, 1 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 780 | 1/1 | **FAIL** | test_wms_provider_ocr_p1_2781::a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781) |

失败原文：

```text
Filters: "a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781)"
Randomness seeded to: 3935599000

~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
test_wms_provider_ocr_p1_2781 is a Catch2 v3.7.1 host application.
Run with -? for options

-------------------------------------------------------------------------------
a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781)
-------------------------------------------------------------------------------
../../tests/test_wms_provider_ocr_p1_2781.cpp:57
...............................................................................

../../tests/test_wms_provider_ocr_p1_2781.cpp:81: FAILED:
  CHECK( provider.error().summary().contains( (QString(QtPrivate::qMakeStringPrivate(u"" "tile matrices"))) ) )
with expansion:
  false
with message:
  provider error summary: Tile layer or tile matrix set not found

===============================================================================
test cases: 1 | 1 failed
assertions: 4 | 3 passed | 1 failed
```

- `0% tests passed, 1 tests failed out of 1`
- `Total Test time (real) =   0.26 sec`


## B. 重基线 `343362fdc4`（#2883 合入后）—— 2026-12-27

环境：rebase 后 `cmake --build --preset linux-dev -j 2 --target <9 目标>` **exit 0**（增量构建，ccache 命中；60 s 采样 `/tmp/goal02/rss2.log`：load 4.5–5.8 / 16 cores。采样器的内存列为空——本机 `free` 为中文输出；构建期间另以 `/proc/meminfo` 抽测一次 ≈19%）。运行方式同 A 节。用例集合与 A 节逐家族相同（R1 12 / R2 19 / R3a 11 / R3b 2 / R4 1 / R5 1 / R6 8 / R7 3 / R8 1）。

### B.1 第一遍：直接 ctest

### `post-R1.log` — 12 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 1007 | 1/12 | PASS | build wiring drift gate |
| 1008 | 2/12 | PASS | build wiring drift: no duplicate target definitions |
| 1009 | 3/12 | PASS | build wiring drift: registered test sources exist |
| 1010 | 4/12 | PASS | build wiring drift: listed sources exist |
| 1011 | 5/12 | PASS | build wiring drift: link closure |
| 1012 | 6/12 | PASS | build wiring drift: platform link guards |
| 1013 | 7/12 | PASS | build wiring drift: no duplicate add_subdirectory |
| 1014 | 8/12 | PASS | build wiring drift: embedded sources' named dependencies are linked |
| 1015 | 9/12 | PASS | build wiring drift: embedded sources' companion bodies are provided |
| 1016 | 10/12 | PASS | build wiring drift: test TUs include the Qt classes they use |
| 1017 | 11/12 | PASS | build wiring drift: Q_OBJECT embeds have moc output available |
| 1018 | 12/12 | PASS | wiring oracle rules kill injected faults (mutation) |

- `100% tests passed out of 12`
- `Total Test time (real) = 613.64 sec`

### `post-R2.log` — 19 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 385 | 1/19 | PASS | Slice C: identical checkpoint pipelines are identical |
| 386 | 2/19 | PASS | Slice C: digest-less identical pipelines are incomplete, not identical (#2786) |
| 387 | 3/19 | PASS | Slice C: parameter divergence is located with high confidence |
| 388 | 4/19 | PASS | Slice C: missing preprocessing is located at the consumer |
| 389 | 5/19 | PASS | Slice C: different raw input state is located before any step |
| 390 | 6/19 | PASS | Slice C: dataset identity difference is non-comparable, no step walk |
| 391 | 7/19 | PASS | Slice C: absent step evidence degrades honestly to incomplete |
| 392 | 8/19 | PASS | Slice C: result divergence without process divergence, honest confidence |
| 393 | 9/19 | PASS | Slice C: mixed digest modes are unknown, never guessed |
| 394 | 10/19 | PASS | Slice C: student-only terminal step keeps the verdict equivalent |
| 395 | 11/19 | PASS | Slice C: analysis is deterministic across repeated runs |
| 396 | 12/19 | PASS | Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787) |
| 397 | 13/19 | PASS | Slice D: operator group acceptance without output evidence is incomplete (#2787) |
| 398 | 14/19 | PASS | Slice D: without a profile the same difference is a real divergence |
| 399 | 15/19 | PASS | Slice D: parameter tolerance accepts within-window and reports outside-window |
| 400 | 16/19 | PASS | Slice D: geometry-key differences classify as geometry divergence |
| 401 | 17/19 | PASS | Slice D: profile documents are strict and versioned |
| 402 | 18/19 | PASS | Slice D: invariant reference evaluates honestly, gaps are named |
| 423 | 19/19 | PASS | Slice C: identical pipeline but a failed student run is never 'identical' |

- `100% tests passed out of 19`
- `Total Test time (real) =   4.68 sec`

### `post-R3a.log` — 11 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 868 | 1/11 | PASS | QgisNetworkProbe reports Ready for a reachable WMS service |
| 869 | 2/11 | PASS | QgisNetworkProbe reports AuthenticationRequired on 401/403 |
| 870 | 3/11 | PASS | QgisNetworkProbe reports Offline on network error / timeout |
| 871 | 4/11 | PASS | QgisNetworkProbe reports Error on a non-capabilities 200 body |
| 872 | 5/11 | PASS | QgisNetworkProbe forwards authConfigId to the fetcher (credential discipline) |
| 873 | 6/11 | PASS | QgisNetworkProbe reports Ready for a reachable XYZ tile template |
| 874 | 7/11 | PASS | QgisNetworkProbe reports Offline when XYZ tile returns 404 |
| 875 | 8/11 | PASS | QgisNetworkProbe with no fetcher reports Offline (NoNetworkProbe parity) |
| 876 | 9/11 | PASS | probe refuses cloud-metadata and private hosts before any request (#2842) |
| 877 | 10/11 | PASS | probe refuses non-http(s) schemes before any request (#2842) |
| 878 | 11/11 | PASS | probe still reaches public http services (#2842 control) |

- `100% tests passed out of 11`
- `Total Test time (real) =   2.78 sec`

### `post-R3b.log` — 2 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 879 | 1/2 | PASS | ProjectContext wires the NetworkProbe so a reachable WMS registers Ready |
| 880 | 2/2 | PASS | ProjectContext default create() builds its own probe (production path) |

- `100% tests passed out of 2`
- `Total Test time (real) =   0.89 sec`

### `post-R4.log` — 1 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 1555 | 1/1 | PASS | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities |

- `100% tests passed out of 1`
- `Total Test time (real) =   1.28 sec`

### `post-R5.log` — 1 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 704 | 1/1 | PASS | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |

- `100% tests passed out of 1`
- `Total Test time (real) =   0.40 sec`

### `post-R6.log` — 8 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 442 | 1/8 | PASS | test_experiment_benchmark_r4::duplicate truth rows are refused by typed code (r4) |
| 443 | 2/8 | PASS | test_experiment_benchmark_r4::duplicate prediction rows are refused by typed code (r4) |
| 444 | 3/8 | PASS | test_experiment_benchmark_r4::distinct rows still evaluate to the exact known answer (r4 control) |
| 445 | 4/8 | PASS | test_experiment_benchmark_r4::missing predictions extend the accuracy denominator (#2785) |
| 446 | 5/8 | PASS | test_experiment_benchmark_r4::benchmark coverage record exposes a low match rate instead of silently completing (#1582) |
| 447 | 6/8 | PASS | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) |
| 448 | 7/8 | PASS | test_experiment_benchmark_r4::missing predictions count in the headline denominator (_ocr_p1_2785) |
| 449 | 8/8 | PASS | test_experiment_benchmark_r4::benchmark abstentions count once and ignore labels stay out of denominator (_ocr_p1_2785) |

- `100% tests passed out of 8`
- `Total Test time (real) =   0.40 sec`

### `post-R7.log` — 3 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 826 | 1/3 | PASS | cn_fixtures: manifest matches the committed file set (drift gate) |
| 827 | 2/3 | PASS | cn_fixtures: golden products parse to their recorded metadata |
| 828 | 3/3 | PASS | cn_fixtures: corrupt fixtures are typed refusals |

- `100% tests passed out of 3`
- `Total Test time (real) =   0.55 sec`

### `post-R8.log` — 1 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 780 | 1/1 | PASS | test_wms_provider_ocr_p1_2781::a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781) |

- `100% tests passed out of 1`
- `Total Test time (real) =   0.27 sec`

### B.2 R5 判别实验：`kKMeansAttempts` 3 → 10（#2882 剩余增量）叠加 #2883 的 8 点夹具

三组各跑 `-R 'RS kmeans'`（`test_rs_operators`，2 例）与 `-R 'KMeans'`（`test_classifier_kmeans`，4 例）：基线（master，attempts=3）→ 临时改 10 → 还原。

**基线 attempts=3**

### `exp0-ag5.log` — 2 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 653 | 1/2 | PASS | RS kmeans classification runs on multi-band raster |
| 707 | 2/2 | PASS | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |

- `100% tests passed out of 2`
- `Total Test time (real) =   0.68 sec`

### `exp0-clf.log` — 4 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 580 | 1/4 | PASS | KMeans: 3 Gaussians, centres within tolerance of true means |
| 581 | 2/4 | PASS | KMeans: predict returns empty matrix on feature dimension mismatch (#405) |
| 582 | 3/4 | PASS | KMeans: same data trains bit-identical centers and labels [r14a] |
| 583 | 4/4 | PASS | KMeans: repeated fits of identical data agree (RNG seed discipline, R10-A/AN-4) |

- `100% tests passed out of 4`
- `Total Test time (real) =   2.00 sec`

**叠加 attempts=10**

### `exp1-ag5.log` — 2 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 653 | 1/2 | PASS | RS kmeans classification runs on multi-band raster |
| 707 | 2/2 | PASS | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |

- `100% tests passed out of 2`
- `Total Test time (real) =   0.73 sec`

### `exp1-clf.log` — 4 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 580 | 1/4 | PASS | KMeans: 3 Gaussians, centres within tolerance of true means |
| 581 | 2/4 | PASS | KMeans: predict returns empty matrix on feature dimension mismatch (#405) |
| 582 | 3/4 | PASS | KMeans: same data trains bit-identical centers and labels [r14a] |
| 583 | 4/4 | PASS | KMeans: repeated fits of identical data agree (RNG seed discipline, R10-A/AN-4) |

- `100% tests passed out of 4`
- `Total Test time (real) =   1.97 sec`

**还原 attempts=3**

### `exp2-ag5.log` — 2 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 653 | 1/2 | PASS | RS kmeans classification runs on multi-band raster |
| 707 | 2/2 | PASS | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |

- `100% tests passed out of 2`
- `Total Test time (real) =   0.65 sec`

### `exp2-clf.log` — 4 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 580 | 1/4 | PASS | KMeans: 3 Gaussians, centres within tolerance of true means |
| 581 | 2/4 | PASS | KMeans: predict returns empty matrix on feature dimension mismatch (#405) |
| 582 | 3/4 | PASS | KMeans: same data trains bit-identical centers and labels [r14a] |
| 583 | 4/4 | PASS | KMeans: repeated fits of identical data agree (RNG seed discipline, R10-A/AN-4) |

- `100% tests passed out of 4`
- `Total Test time (real) =   1.90 sec`


### B.3 第二遍：经 `scripts/local-gate.sh --fast`（runbook 第 5 步；调用口径见 DECISIONS D-008）

命令：`bash scripts/local-gate.sh --fast --targets "<本 track 的 9 个目标 + test_classifier_kmeans>" --tests "<8 项用例正则 + KMeans>"`。gate 的 ctest 步以单一正则一次选中 62 例（空选择守卫：`-N` 匹配 62）。

### `gate1-ctest.log` — 62 tests, 0 failed

| # | n/N | 结果 | 用例 |
| --- | --- | --- | --- |
| 385 | 1/62 | PASS | Slice C: identical checkpoint pipelines are identical |
| 386 | 2/62 | PASS | Slice C: digest-less identical pipelines are incomplete, not identical (#2786) |
| 387 | 3/62 | PASS | Slice C: parameter divergence is located with high confidence |
| 388 | 4/62 | PASS | Slice C: missing preprocessing is located at the consumer |
| 389 | 5/62 | PASS | Slice C: different raw input state is located before any step |
| 390 | 6/62 | PASS | Slice C: dataset identity difference is non-comparable, no step walk |
| 391 | 7/62 | PASS | Slice C: absent step evidence degrades honestly to incomplete |
| 392 | 8/62 | PASS | Slice C: result divergence without process divergence, honest confidence |
| 393 | 9/62 | PASS | Slice C: mixed digest modes are unknown, never guessed |
| 394 | 10/62 | PASS | Slice C: student-only terminal step keeps the verdict equivalent |
| 395 | 11/62 | PASS | Slice C: analysis is deterministic across repeated runs |
| 396 | 12/62 | PASS | Slice D: operator group rule accepts a different but declared-equal operator (_ocr_p1_2787) |
| 397 | 13/62 | PASS | Slice D: operator group acceptance without output evidence is incomplete (#2787) |
| 398 | 14/62 | PASS | Slice D: without a profile the same difference is a real divergence |
| 399 | 15/62 | PASS | Slice D: parameter tolerance accepts within-window and reports outside-window |
| 400 | 16/62 | PASS | Slice D: geometry-key differences classify as geometry divergence |
| 401 | 17/62 | PASS | Slice D: profile documents are strict and versioned |
| 402 | 18/62 | PASS | Slice D: invariant reference evaluates honestly, gaps are named |
| 423 | 19/62 | PASS | Slice C: identical pipeline but a failed student run is never 'identical' |
| 442 | 20/62 | PASS | test_experiment_benchmark_r4::duplicate truth rows are refused by typed code (r4) |
| 443 | 21/62 | PASS | test_experiment_benchmark_r4::duplicate prediction rows are refused by typed code (r4) |
| 444 | 22/62 | PASS | test_experiment_benchmark_r4::distinct rows still evaluate to the exact known answer (r4 control) |
| 445 | 23/62 | PASS | test_experiment_benchmark_r4::missing predictions extend the accuracy denominator (#2785) |
| 446 | 24/62 | PASS | test_experiment_benchmark_r4::benchmark coverage record exposes a low match rate instead of silently completing (#1582) |
| 447 | 25/62 | PASS | test_experiment_benchmark_r4::benchmark coverage record names every skip reason and sums to unmatched_prediction_rows (#1582) |
| 448 | 26/62 | PASS | test_experiment_benchmark_r4::missing predictions count in the headline denominator (_ocr_p1_2785) |
| 449 | 27/62 | PASS | test_experiment_benchmark_r4::benchmark abstentions count once and ignore labels stay out of denominator (_ocr_p1_2785) |
| 580 | 28/62 | PASS | KMeans: 3 Gaussians, centres within tolerance of true means |
| 581 | 29/62 | PASS | KMeans: predict returns empty matrix on feature dimension mismatch (#405) |
| 582 | 30/62 | PASS | KMeans: same data trains bit-identical centers and labels [r14a] |
| 583 | 31/62 | PASS | KMeans: repeated fits of identical data agree (RNG seed discipline, R10-A/AN-4) |
| 707 | 32/62 | PASS | RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1) |
| 783 | 33/62 | PASS | test_wms_provider_ocr_p1_2781::a WMTS TileMatrixSet without tile matrices is rejected at construction (#2781) |
| 829 | 34/62 | PASS | cn_fixtures: manifest matches the committed file set (drift gate) |
| 830 | 35/62 | PASS | cn_fixtures: golden products parse to their recorded metadata |
| 831 | 36/62 | PASS | cn_fixtures: corrupt fixtures are typed refusals |
| 871 | 37/62 | PASS | QgisNetworkProbe reports Ready for a reachable WMS service |
| 872 | 38/62 | PASS | QgisNetworkProbe reports AuthenticationRequired on 401/403 |
| 873 | 39/62 | PASS | QgisNetworkProbe reports Offline on network error / timeout |
| 874 | 40/62 | PASS | QgisNetworkProbe reports Error on a non-capabilities 200 body |
| 875 | 41/62 | PASS | QgisNetworkProbe forwards authConfigId to the fetcher (credential discipline) |
| 876 | 42/62 | PASS | QgisNetworkProbe reports Ready for a reachable XYZ tile template |
| 877 | 43/62 | PASS | QgisNetworkProbe reports Offline when XYZ tile returns 404 |
| 878 | 44/62 | PASS | QgisNetworkProbe with no fetcher reports Offline (NoNetworkProbe parity) |
| 879 | 45/62 | PASS | probe refuses cloud-metadata and private hosts before any request (#2842) |
| 880 | 46/62 | PASS | probe refuses non-http(s) schemes before any request (#2842) |
| 881 | 47/62 | PASS | probe still reaches public http services (#2842 control) |
| 882 | 48/62 | PASS | ProjectContext wires the NetworkProbe so a reachable WMS registers Ready |
| 883 | 49/62 | PASS | ProjectContext default create() builds its own probe (production path) |
| 1010 | 50/62 | PASS | build wiring drift gate |
| 1011 | 51/62 | PASS | build wiring drift: no duplicate target definitions |
| 1012 | 52/62 | PASS | build wiring drift: registered test sources exist |
| 1013 | 53/62 | PASS | build wiring drift: listed sources exist |
| 1014 | 54/62 | PASS | build wiring drift: link closure |
| 1015 | 55/62 | PASS | build wiring drift: platform link guards |
| 1016 | 56/62 | PASS | build wiring drift: no duplicate add_subdirectory |
| 1017 | 57/62 | PASS | build wiring drift: embedded sources' named dependencies are linked |
| 1018 | 58/62 | PASS | build wiring drift: embedded sources' companion bodies are provided |
| 1019 | 59/62 | PASS | build wiring drift: test TUs include the Qt classes they use |
| 1020 | 60/62 | PASS | build wiring drift: Q_OBJECT embeds have moc output available |
| 1021 | 61/62 | PASS | wiring oracle rules kill injected faults (mutation) |
| 1558 | 62/62 | PASS | test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities |

- `100% tests passed out of 62`
- `Total Test time (real) = 601.14 sec`


同式第二遍（`--skip node,translations`）：`100% tests passed out of 62`，`Total Test time (real) = 595.89 sec`，`GATE_EXIT=0`（日志 `/tmp/goal02/local-gate-2.log`）。
