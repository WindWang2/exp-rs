# UI3-03-F04 productization track: magic-wand growing core (Qt-free) +
# RsMagicWandTool map tool + asset:export split execution.
add_executable(test_magic_wand_core test_magic_wand_core.cpp)
target_link_libraries(test_magic_wand_core PRIVATE
  Catch2::Catch2WithMain
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_magic_wand_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_magic_wand_core TIMEOUT 120 TEST_PREFIX "test_magic_wand_core::")

# GuiJobHandle comes from test_fixture_dialog (its qt6_wrap_cpp marks the
# header SKIP_AUTOMOC directory-wide, so a target that compiles the TU itself
# must link the fixture for the moc — test_fixture_dialog comment above).
add_executable(test_magic_wand_map_tool test_magic_wand_map_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/rs_magic_wand_tool.cpp
)
target_link_libraries(test_magic_wand_map_tool PRIVATE
  Catch2::Catch2WithMain
  test_fixture_workbench_shell
  test_fixture_dialog
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  qgis_analysis
  GDAL::GDAL
  sicnu_task_center
  sicnu_processing
  sicnu_operators
)
target_include_directories(test_magic_wand_map_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_magic_wand_map_tool)
set_target_properties(test_magic_wand_map_tool PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_magic_wand_map_tool TIMEOUT 120 TEST_PREFIX "test_magic_wand_map_tool::")

# ExperimentStudioDock offscreen lifecycle fixture (R3 studio track): the real
# dock TU is compiled into the test (Package G pattern) and driven headlessly
# through the public seams — no file dialogs, no display server.
add_executable(test_experiment_studio_dock
  test_experiment_studio_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_experiment_studio_dock PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  # rs:threshold_raster resolves through the operator registry — link it
  # explicitly instead of leaning on sicnu_jobs' transitive PUBLIC link.
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_experiment_studio_dock PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# dock → studio_live → faultlab/jsoncpp headers
sicnu_link_jsoncpp(test_experiment_studio_dock)
set_target_properties(test_experiment_studio_dock PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_experiment_studio_dock TIMEOUT 300 TEST_PREFIX "test_experiment_studio_dock::")

target_link_libraries(test_experiment_studio_dock PRIVATE
  test_fixture_experiment_studio
)

# ── R29-T04 (Workbench、实验复现与教学交付) registration block ──────────────
# Studio spec unification (D1): the designer and the live run consume ONE
# normalized spec — real registry schema, real input raster field.
add_executable(test_r29_t04_studio_spec_unification
  test_r29_t04_studio_spec_unification.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r29_t04_studio_spec_unification PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r29_t04_studio_spec_unification PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r29_t04_studio_spec_unification)
set_target_properties(test_r29_t04_studio_spec_unification PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_studio_spec_unification TIMEOUT 300 TEST_PREFIX "test_r29_t04_studio_spec::")

target_link_libraries(test_r29_t04_studio_spec_unification PRIVATE
  test_fixture_experiment_studio
)

# Studio session persistence + offline bundle import through the dock (D4).
add_executable(test_r29_t04_studio_session_and_import
  test_r29_t04_studio_session_and_import.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r29_t04_studio_session_and_import PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r29_t04_studio_session_and_import PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r29_t04_studio_session_and_import)
set_target_properties(test_r29_t04_studio_session_and_import PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_studio_session_and_import TIMEOUT 300 TEST_PREFIX "test_r29_t04_studio_session::")

target_link_libraries(test_r29_t04_studio_session_and_import PRIVATE
  test_fixture_experiment_studio
)

# History action identity + selection restore + multi-artifact pick (D2).
add_executable(test_r29_t04_history_actions
  test_r29_t04_history_actions.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
)
target_link_libraries(test_r29_t04_history_actions PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r29_t04_history_actions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  sicnu_workflow
  sicnu_data
)
target_include_directories(test_r29_t04_history_actions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_history_actions PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_history_actions TIMEOUT 120 TEST_PREFIX "test_r29_t04_history::")

# Run comparison through the experiment layer's authority (D3).
add_executable(test_r29_t04_run_comparison
  test_r29_t04_run_comparison.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
)
target_link_libraries(test_r29_t04_run_comparison PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r29_t04_run_comparison PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::dataset
  Sicnu::experiment
)
target_include_directories(test_r29_t04_run_comparison PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_run_comparison PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_run_comparison TIMEOUT 120 TEST_PREFIX "test_r29_t04_compare::")

# CompletionLedger → course home loop (D5): real grading engine, real
# ledger, restart + artifact-drift demotion.
add_executable(test_r29_t04_completion_ledger_loop
  test_r29_t04_completion_ledger_loop.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.h
)
target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  sicnu_agent
  Sicnu::experiment
  Sicnu::dataset
  Sicnu::experiment_capsule
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  GDAL::GDAL
)
target_include_directories(test_r29_t04_completion_ledger_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r29_t04_completion_ledger_loop PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r29_t04_completion_ledger_loop PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t04_completion_ledger_loop TIMEOUT 300 TEST_PREFIX "test_r29_t04_ledger::")

target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  test_fixture_teaching
)

target_link_libraries(test_r29_t04_completion_ledger_loop PRIVATE
  test_fixture_teaching
)

# Step identity sync: why pane + per-step drafts (D6).
add_executable(test_r29_t04_step_sync
  test_r29_t04_step_sync.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
)
target_link_libraries(test_r29_t04_step_sync PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
)
target_include_directories(test_r29_t04_step_sync PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t04_step_sync PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r29_t04_step_sync PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
add_dependencies(test_r29_t04_step_sync sicnu_i18n)
sicnu_discover_tests(test_r29_t04_step_sync TIMEOUT 120 TEST_PREFIX "test_r29_t04_steps::")

target_link_libraries(test_r29_t04_step_sync PRIVATE
  test_fixture_teaching
)
# ── end R29-T04 registration block ─────────────────────────────────────────

# Package I: full-pipeline E2E + lab grading contracts (needs the agent
# grader seam, jsoncpp for the OutputVerifier header, GDAL for synthesis).
add_executable(test_d15_classification_change_e2e
  test_d15_classification_change_e2e.cpp
  ${CMAKE_SOURCE_DIR}/tests/support/d15_e2e_pipeline.cpp
)
target_link_libraries(test_d15_classification_change_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_agent
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_d15_classification_change_e2e PRIVATE jsoncpp)
endif()
target_include_directories(test_d15_classification_change_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_d15_classification_change_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_d15_classification_change_e2e TIMEOUT 600 TEST_PREFIX "test_d15_classification_change_e2e::")

# Execution Runtime Convergence 11.0 — authority gate, unified chunk contract,
# crash-safe resume, resource governor, worker lease, per-chunk telemetry,
# adoption kit, scale/fault matrix (all link the world via sicnu_add_test).
sicnu_add_test(test_execution_authority_11 TIMEOUT 300)
target_link_libraries(test_execution_authority_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_contract_11 TIMEOUT 120)
target_link_libraries(test_chunk_contract_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_resume_11 TIMEOUT 300)
target_link_libraries(test_chunk_resume_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_governor_11 TIMEOUT 180)
target_link_libraries(test_execution_governor_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_worker_lease_11 TIMEOUT 120)
target_link_libraries(test_worker_lease_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_telemetry_11 TIMEOUT 180)
target_link_libraries(test_execution_telemetry_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunk_adoption_11 TIMEOUT 300)
target_link_libraries(test_chunk_adoption_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_execution_scale_fault_11 TIMEOUT 600)
target_link_libraries(test_execution_scale_fault_11 PRIVATE sicnu_runtime)
sicnu_add_test(test_chunked_fabric_e2e TIMEOUT 300)
target_link_libraries(test_chunked_fabric_e2e PRIVATE sicnu_runtime)
sicnu_add_test(test_chunked_operators_parity TIMEOUT 300)
target_link_libraries(test_chunked_operators_parity PRIVATE sicnu_runtime)
# R35-T04 (t04-chunk-evidence): Phase A chunk-contract regressions — strict
# TileSpec admission, overflow-identifiable memory planning, cancel/close
# queue semantics, thread-start survival, typed graph topology; DiskTileStore
# read ceilings, journal corruption discrimination, resume bitmap caps and the
# strict identity-key parse.
sicnu_add_test(test_r35_t04_chunk_contracts TIMEOUT 180)
target_link_libraries(test_r35_t04_chunk_contracts PRIVATE sicnu_runtime)
sicnu_add_test(test_r35_t04_resume_store TIMEOUT 180)
target_link_libraries(test_r35_t04_resume_store PRIVATE sicnu_runtime)
sicnu_add_test(test_r35_t04_study_report_parse TIMEOUT 120)
target_link_libraries(test_r35_t04_study_report_parse PRIVATE Sicnu::study)
sicnu_add_test(test_r35_t04_promotion_admission TIMEOUT 120)
target_link_libraries(test_r35_t04_promotion_admission PRIVATE Sicnu::experiment)
# #1494: milestone-1 memory-governance challenger harness (own main(), no
# Catch2) — present in the tree but registered nowhere, so it never compiled
# or ran. Registered beside the other challenger harnesses; TIMEOUT bounds a
# hung stress suite instead of letting ctest wait forever.
qt_add_executable(test_challenger_m1_2_harness test_challenger_m1_2_harness.cpp)
target_link_libraries(test_challenger_m1_2_harness PRIVATE
  Qt6::Core
  sicnu_runtime
)
target_include_directories(test_challenger_m1_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m1_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m1_2_harness COMMAND test_challenger_m1_2_harness)
set_tests_properties(test_challenger_m1_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)
qt_add_executable(test_challenger_m3_2_harness test_challenger_m3_2_harness.cpp)
target_link_libraries(test_challenger_m3_2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_data
  sicnu_processing
  sicnu_operators
  sicnu_runtime
)
target_include_directories(test_challenger_m3_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m3_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m3_2_harness COMMAND test_challenger_m3_2_harness)
set_tests_properties(test_challenger_m3_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m2_1_harness test_challenger_m2_1_harness.cpp)
target_link_libraries(test_challenger_m2_1_harness PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m2_1_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m2_1_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m2_1_harness COMMAND test_challenger_m2_1_harness)
set_tests_properties(test_challenger_m2_1_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m2_2_harness test_challenger_m2_2_harness.cpp)
target_link_libraries(test_challenger_m2_2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m2_2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m2_2_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m2_2_harness COMMAND test_challenger_m2_2_harness)
set_tests_properties(test_challenger_m2_2_harness PROPERTIES TIMEOUT 300 LABELS SLOW)

qt_add_executable(test_challenger_m3_1_harness test_challenger_m3_1_harness.cpp)
target_link_libraries(test_challenger_m3_1_harness PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  sicnu_runtime
)
target_include_directories(test_challenger_m3_1_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_challenger_m3_1_harness PROPERTIES AUTOMOC ON)
add_test(NAME test_challenger_m3_1_harness COMMAND test_challenger_m3_1_harness)
set_tests_properties(test_challenger_m3_1_harness PROPERTIES TIMEOUT 300 LABELS SLOW)
# ---- F15: large-scale mosaic, fusion & quality composite (mosaic-fusion-11) ----
# Algorithm-layer tests: link sicnu_processing (+GDAL for fixture rasters and
# OGR CRS oracles) without the full operator/agent chain.
add_executable(test_mosaic_plan test_mosaic_plan.cpp)
target_link_libraries(test_mosaic_plan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_mosaic_plan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_mosaic_plan TEST_PREFIX "test_mosaic_plan::")

# F15: mosaic/fusion algorithm kernels — balancing, seamline, blend, quality,
# fusion quality report.
foreach(_f15_test
    test_mosaic_balancing
    test_mosaic_seamline
    test_mosaic_blend
    test_mosaic_quality
    test_fusion_quality_report
    test_mosaic_scale)
  add_executable(${_f15_test} ${_f15_test}.cpp)
  target_link_libraries(${_f15_test} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    GDAL::GDAL
  )
  if(TARGET jsoncpp)
    target_link_libraries(${_f15_test} PRIVATE jsoncpp)
  endif()
  target_include_directories(${_f15_test} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(${_f15_test} TEST_PREFIX "${_f15_test}::")
endforeach()

# F15: rs:quality_mosaic registry-path wiring test.
add_executable(test_quality_mosaic_registration test_quality_mosaic_registration.cpp)
target_link_libraries(test_quality_mosaic_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_quality_mosaic_registration PRIVATE jsoncpp)
endif()
target_include_directories(test_quality_mosaic_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_quality_mosaic_registration TEST_PREFIX "test_quality_mosaic_registration::")

# F15: rs:quality_mosaic operator E2E (GDAL fixtures, provenance, report).
add_executable(test_quality_mosaic_operator test_quality_mosaic_operator.cpp)
target_link_libraries(test_quality_mosaic_operator PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_quality_mosaic_operator PRIVATE jsoncpp)
endif()
target_include_directories(test_quality_mosaic_operator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_quality_mosaic_operator PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_quality_mosaic_operator TIMEOUT 300 TEST_PREFIX "test_quality_mosaic_operator::")
# ─── D13 · Radiometric Spectral Workbench ──────────────────────────────────
# Radiometric unit FSM (ADR 0158): transition law against the hand-written
# ADR truth table, preflight exception blocking, custom-property/GDAL
# metadata round-trip, fail-safe DN default.
qt_add_executable(test_radiometric_state
  test_radiometric_state.cpp
)
target_link_libraries(test_radiometric_state PRIVATE
  Catch2::Catch2
  Qt6::Core
  qgis_core
  sicnu_core
)
target_include_directories(test_radiometric_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_state)

# R8 #1450: cross-module radiometric vocabulary contract — every
# operator-written SICNU_RADIOMETRIC_STATE token pins against the single
# platform vocabulary (EO + SAR + derived + manifest spellings). Links
# sicnu_core (RadiometricState methods) and sicnu_processing (the writer
# constants the contract pins).
qt_add_executable(test_radiometric_vocabulary_contract
  test_radiometric_vocabulary_contract.cpp
)
target_link_libraries(test_radiometric_vocabulary_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_core
  sicnu_processing
)
target_include_directories(test_radiometric_vocabulary_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_radiometric_vocabulary_contract)

# 6S-style LUT atmospheric correction: closed-form inversion truth, physics
# invariants, DOS2 hand-worked arithmetic, sentinel discipline.
qt_add_executable(test_fast_6s_atmospheric
  test_fast_6s_atmospheric.cpp
)
target_link_libraries(test_fast_6s_atmospheric PRIVATE
  Catch2::Catch2WithMain
  sicnu_spectral_analysis
)
target_include_directories(test_fast_6s_atmospheric PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_fast_6s_atmospheric)

# Hyperspectral continuum removal: Gaussian closed-form truths (depth, FWHM,
# area), hull-vertex normalization, multi-trough isolation, invalid-grid guards.
qt_add_executable(test_continuum_removal
  test_continuum_removal.cpp
)
target_link_libraries(test_continuum_removal PRIVATE
  Catch2::Catch2WithMain
  sicnu_spectral_analysis
)
target_include_directories(test_continuum_removal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_continuum_removal)

# FCLS unmixing + endmember extraction (D13): synthetic mixture ground truth,
# simplex feasibility, degenerate refusals, PPI/VCA set recovery.
qt_add_executable(test_spectral_unmixing_fcls
  test_spectral_unmixing_fcls.cpp
)
target_link_libraries(test_spectral_unmixing_fcls PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_spectral_unmixing_fcls PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_unmixing_fcls)

# Agent spectral tools (D13): BOA physics audit laws, wavelength-driven band
# selection refusal, spectral inspect extraction + library match.
qt_add_executable(test_spectral_agent_tools
  test_spectral_agent_tools.cpp
)
target_link_libraries(test_spectral_agent_tools PRIVATE
  Catch2::Catch2
  Qt6::Core
  qgis_core
  sicnu_agent
  sicnu_processing
)
if(TARGET jsoncpp)
  target_link_libraries(test_spectral_agent_tools PRIVATE jsoncpp)
endif()
target_include_directories(test_spectral_agent_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_spectral_agent_tools PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_spectral_agent_tools)

# D13 end-to-end integration: DN→calibration→6S→BOA→indices→continuum→FCLS→
# library, plus the Lab02/Lab08 100-point rubric grading and the uncalibrated
# DN injection penalty contract (exactly −30).
qt_add_executable(test_d13_radiometric_spectral_e2e
  test_d13_radiometric_spectral_e2e.cpp
)
target_link_libraries(test_d13_radiometric_spectral_e2e PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  qgis_core
  sicnu_core
  sicnu_processing
  sicnu_spectral_analysis
  GDAL::GDAL
)
target_include_directories(test_d13_radiometric_spectral_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_d13_radiometric_spectral_e2e PROPERTIES AUTOMOC ON)
target_compile_definitions(test_d13_radiometric_spectral_e2e PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_d13_radiometric_spectral_e2e)
# F11 qgis-editing-annotation-11: editing platform tests. App TUs under test
# are compiled into the binaries (test_view_link / D15 pattern); only core is
# linked for the session suite, gui for the canvas-driven suites.
add_executable(test_edit_session
  test_edit_session.cpp
)
target_link_libraries(test_edit_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)

target_link_libraries(test_edit_session PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_session PROPERTIES AUTOMOC ON)
# D16 acceptance-gate registration: whole binary under its target name
# (ctest -R "^test_edit_session$" matches verbatim, -j1, headless).
add_test(NAME test_edit_session COMMAND test_edit_session)
set_tests_properties(test_edit_session PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

# F11 Phase 2: snapping / validity / sample tools / annotation.
add_executable(test_edit_snapping
  test_edit_snapping.cpp
)
target_link_libraries(test_edit_snapping PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)

target_link_libraries(test_edit_snapping PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_snapping PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_snapping PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_snapping COMMAND test_edit_snapping)
set_tests_properties(test_edit_snapping PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_validity
  test_edit_validity.cpp
)
target_link_libraries(test_edit_validity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
)

target_link_libraries(test_edit_validity PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_validity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_validity PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_validity COMMAND test_edit_validity)
set_tests_properties(test_edit_validity PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_sample_tools
  test_edit_sample_tools.cpp
)
target_link_libraries(test_edit_sample_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Qt6::Test
)

target_link_libraries(test_edit_sample_tools PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_sample_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_sample_tools PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_sample_tools COMMAND test_edit_sample_tools)
set_tests_properties(test_edit_sample_tools PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_annotation
  test_edit_annotation.cpp
)
target_link_libraries(test_edit_annotation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)

target_link_libraries(test_edit_annotation PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_annotation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/gui
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_annotation PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_annotation COMMAND test_edit_annotation)
set_tests_properties(test_edit_annotation PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

# F11 Phase 3: ROI semantics (windowed footprint/stats via qgis_analysis
# RsPixelRasterizer) + maintained spatial index.
add_executable(test_edit_roi_semantics
  test_edit_roi_semantics.cpp
)
target_link_libraries(test_edit_roi_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_edit_roi_semantics PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_roi_semantics)
target_include_directories(test_edit_roi_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_roi_semantics PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_roi_semantics COMMAND test_edit_roi_semantics)
set_tests_properties(test_edit_roi_semantics PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 300
  LABELS SLOW
)

add_executable(test_edit_index
  test_edit_index.cpp
)
target_link_libraries(test_edit_index PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
)

target_link_libraries(test_edit_index PRIVATE
  test_fixture_editing
)
target_include_directories(test_edit_index PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_index PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_index COMMAND test_edit_index)
set_tests_properties(test_edit_index PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)

# F11 Phase 4: agent facts surface + persistence/interchange.
add_executable(test_edit_agent_state
  test_edit_agent_state.cpp
)
target_link_libraries(test_edit_agent_state PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_agent
)

target_link_libraries(test_edit_agent_state PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_agent_state)
target_include_directories(test_edit_agent_state PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_agent_state PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_agent_state COMMAND test_edit_agent_state)
set_tests_properties(test_edit_agent_state PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 120)

add_executable(test_edit_persistence
  test_edit_persistence.cpp
)
target_link_libraries(test_edit_persistence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
)

target_link_libraries(test_edit_persistence PRIVATE
  test_fixture_atomic_fs
)

target_link_libraries(test_edit_persistence PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_edit_persistence)
target_include_directories(test_edit_persistence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_edit_persistence PROPERTIES AUTOMOC ON)
add_test(NAME test_edit_persistence COMMAND test_edit_persistence)
set_tests_properties(test_edit_persistence PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 300
  LABELS SLOW
)

# F11 Phase 6: offscreen interaction E2E over the composed editing platform.
add_executable(test_editing_e2e
  test_editing_e2e.cpp
)
target_link_libraries(test_editing_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Qt6::Test
  qgis_analysis
  GDAL::GDAL
  sicnu_agent
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_atomic_fs
)

target_link_libraries(test_editing_e2e PRIVATE
  test_fixture_editing
)
sicnu_link_jsoncpp(test_editing_e2e)
target_include_directories(test_editing_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_editing_e2e PROPERTIES AUTOMOC ON)
add_test(NAME test_editing_e2e COMMAND test_editing_e2e)
set_tests_properties(test_editing_e2e PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)
# deployment-packaging-11 (F19): bundle manifest conformance. Drives the
# canonical verifier (scripts/verify_bundle_manifest.py) as a subprocess
# against independently synthesized golden bundles — valid /1 and /2, tamper,
# missing, extra, unsafe path, empty required prefix, ceiling breach, future
# major refusal, min_reader_schema, symlink escape — plus the PS twin lane
# when pwsh exists. Python-only on purpose: no C++ tree rebuild is needed to
# hold the packaging contract, and the verifier is a standalone artifact.
if(Python_EXECUTABLE)
  add_test(NAME bundle_manifest_conformance
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/tests/fixtures/bundle_manifest/conformance.py"
            "--script" "${CMAKE_SOURCE_DIR}/scripts/verify_bundle_manifest.py")
endif()

# lab platform 12.0: classroom batch driver conformance. Python-only on
# purpose: scripts/run_classroom_batch.py is a standalone artifact, and the
# stub grader covers every isolation path (timeout kill, signal crash,
# corrupt artifact, usage errors, submission cap, concurrency cap,
# Unicode/space paths, byte-identical reruns). When the real CLI target
# exists one corrupt-artifact lane additionally runs through the genuine
# grading seam (typed exit-3 row).
if(Python_EXECUTABLE)
  if(TARGET sicnu_geo_rs_cli)
    add_test(NAME classroom_batch_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/classroom_batch/conformance.py"
              "--real-cli" "$<TARGET_FILE:sicnu_geo_rs_cli>")
  else()
    add_test(NAME classroom_batch_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/classroom_batch/conformance.py")
  endif()
  set_tests_properties(classroom_batch_conformance PROPERTIES TIMEOUT 300 LABELS SLOW)
endif()

# lab platform 12.0: launcher parity fixtures. Executes the POSIX launchers
# and locks the cross-platform contract (argument spellings, exit-code
# propagation, offline env wiring). The real foundry binary lane runs when
# the target exists; the Windows .cmd twins hold the same contract by
# construction and are reviewed statically (no Windows host here).
if(Python_EXECUTABLE)
  if(TARGET sicnu_generate_samples)
    add_test(NAME launcher_parity_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/launcher_parity/conformance.py"
              "--gen-bin" "$<TARGET_FILE:sicnu_generate_samples>"
              "--repo" "${CMAKE_SOURCE_DIR}")
  else()
    add_test(NAME launcher_parity_conformance
      COMMAND "${Python_EXECUTABLE}"
              "${CMAKE_SOURCE_DIR}/tests/fixtures/launcher_parity/conformance.py"
              "--repo" "${CMAKE_SOURCE_DIR}")
  endif()
  set_tests_properties(launcher_parity_conformance PROPERTIES TIMEOUT 600 LABELS SLOW)
endif()

# Deployment 11.0 (F19): environment self-check suite. Qt-free (geospatial
# doctor layer + offline gate) — the io-test link set, not the fat one.
sicnu_add_io_test(test_env_doctor)
target_compile_definitions(test_env_doctor PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# ds41-build-portability: configure-time feature-probe contract (compile-check
# results in ${CMAKE_BINARY_DIR}/sicnu_feature_probes.h, every macro defined
# 0/1, GDAL quieting / std::format cross-checked at runtime). Does not compile
# without cmake/SicnuFeatureProbes.cmake — that is the intended potency.
sicnu_add_io_test(test_feature_probes)
# Verification Platform 11.0 (F09 determinism truth): cross-family replay
# corpus — identical input twice must be byte-identical; corpus claims must
# be triple-published (class scan / schema stamp / sidecar), never
# self-certified (append-only block).
sicnu_add_test(test_contract_determinism_11)
target_link_libraries(test_contract_determinism_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_determinism_11)

# Verification Platform 11.0 (F09 packages C/D/E): metamorphic oracle
# relations with sensitivity controls, independent numeric references,
# oracle mutation-kill discrimination, and the failure/cancel/atomic lane
# (append-only block).
sicnu_add_test(test_verification_metamorphic_11 TEST_PREFIX "test_verification_metamorphic_11::")
target_link_libraries(test_verification_metamorphic_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_metamorphic_11)

sicnu_add_test(test_verification_numeric_reference_11 TEST_PREFIX "test_verification_numeric_reference_11::")
target_link_libraries(test_verification_numeric_reference_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_numeric_reference_11)

sicnu_add_test(test_mutation_kill_11)
target_link_libraries(test_mutation_kill_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_mutation_kill_11)

sicnu_add_test(test_verification_failure_11 TEST_PREFIX "test_verification_failure_11::")
target_link_libraries(test_verification_failure_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_failure_11)

sicnu_add_test(test_contract_cross_surface_11)
target_link_libraries(test_contract_cross_surface_11 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contract_cross_surface_11)


# ── Platform 12.0 · Scientific Verification 12 ────────────────────────────
# Append-only block (track glm53-scientific-verification-12). Do not reorder
# the blocks above; add new lanes at the end.
#
# These lanes close the loop on ERROR LISTS the platform already produces but
# never asserted were empty. The defects they gate were all live on master:
#   E-5   data/agent/capabilities/preprocess.json unparseable since #1024;
#         CapabilityKnowledge::loadProblems() had zero consumers.
#   E-8a  data/help/diagnostics.json duplicated two ids, one with an invalid
#         retry enum that caused the whole page to be dropped.
#   E-8b  the `env` diagnostic family is declared by env_doctor.h and emitted
#         by env_doctor.cpp but absent from DiagnosticFamily (out-of-scope fix;
#         the gate still reports it).
#   E-0   an unprovisioned PROJ_DATA made 5 healthy suites report RED with
#         product-defect-shaped exceptions.
sicnu_add_test(test_platform_integrity_12)
target_link_libraries(test_platform_integrity_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_platform_integrity_12)

sicnu_add_test(test_verification_env_12 TEST_PREFIX "test_verification_env_12::")
target_link_libraries(test_verification_env_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_verification_env_12)

# O-11 (help/diagnostic corpus integrity). The lane touches only Sicnu::help
# + jsoncpp + Qt Core: it reads data/help/** from the source tree through
# HelpContentStore and asserts on the load result. It used to ride the heavy
# sicnu_add_test link set (qgis_gui / sicnu_operators / sicnu_agent /
# sicnu_workflow_runtime), which is pure build cost for a corpus gate and
# made it one of the slowest executables in the suite. Same assertions,
# same tags — only the link inputs changed.
sicnu_add_help_test(test_help_integrity_12)
target_compile_definitions(test_help_integrity_12 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_help_integrity_12)

# E-13: a byte comparison cannot tell "content moved" from "the graph no longer
# holds together". This lane asserts the STRUCTURAL invariant (no dangling edge
# endpoint) on both the committed snapshot and a fresh live assembly, so a
# regeneration can never silently bless broken references into the baseline.
sicnu_add_test(test_snapshot_drift_12)
target_link_libraries(test_snapshot_drift_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_snapshot_drift_12)

# R4 processing-meta track: the byte gate itself as a Catch2 assertion.
# test_snapshot_drift_12 answers "is the graph sound / how does drift render?";
# this lane adds what it deliberately omits — committed-vs-live byte freshness
# for BOTH snapshots, double-run generator stability, and drift attribution —
# so a stale snapshot ("算子/元数据改了、快照没跟") is red locally without the
# CLI tool. Read-only: regeneration stays a reviewed commit, never a test
# side effect (see tests/test_snapshot_gate_r4.cpp header).
sicnu_add_test(test_snapshot_gate_r4)
target_link_libraries(test_snapshot_gate_r4 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_snapshot_gate_r4)

# R4 processing-meta track (hardening/r4-processing-meta): #1335 has landed.
# sicnu_agent's public edge now carries sicnu_agent_loop with WHOLE_ARCHIVE
# exactly once, together with sicnu_agent_ops (src/agent/CMakeLists.txt). Do
# not reapply a directory-wide test patch here: it forced the archive even
# into light lanes that do not consume sicnu_agent and can collide with the
# repaired central edge on CMake >= 3.24.

# E-16: `origin/master` ships 25 unparseable `data/**/*.json` files, landed by
# two EVIL MERGES (43dcf19cd truncated-capability-block x19, 4713528ef
# zero-byte x4). E-15 was the same defect in one file; E-16 is the census.
# Existing gates each miss it for a structural reason -- one inspects a
# different directory (test_capability_drift.cpp:63), one reads a failure list
# nothing asserts empty, one compares a snapshot against itself. This lane
# asserts the property every consumer assumes: every shipped data file parses.
sicnu_add_test(test_data_parse_integrity_12)
target_link_libraries(test_data_parse_integrity_12 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_data_parse_integrity_12)

# =============================================================================
# Track ds41-fuzz-boundaries — boundary fuzz/property lanes (append-only).
#
# Follows the 7.0/8.0 "bounded contract fuzz" convention: deterministic seeds,
# hard input caps (≤512 B, ≤300 iterations/seed), CI-safe total-function
# oracles. Mutators, the ddmin minimizer and the optional corpus recorder live
# in support/fuzz_corpus.h (this track adds them; support/bounded_fuzz.h stays
# untouched because it is shared with other tracks).
#
#   test_contract_fuzz_frame   — exprs::IpcFrame framing + exprs::Ipc envelope
#                                (known-answer legs: test_exprs_ipc.cpp)
#   test_contract_fuzz_payload — workflow schema, plugin UI schema + ui events,
#                                manifest ports, diagnostics, dependency version
#                                ranges, plugin index pins
#                                (known-answer legs: test_exprs_workflow_schema,
#                                test_plugin_ui_schema, test_exprs_plugin_system)
#   test_contract_fuzz_paths   — exprs::PathPolicy lexical/containment cage,
#                                asserted against an INDEPENDENT resolution
#
# All three link only Catch2 + sicnu_sdk (jsoncpp-only static library) — no Qt,
# no QGIS, no GDAL — so they build in seconds and run in well under a minute.
# The path lane creates its fixtures under std::filesystem::temp_directory_path.
sicnu_add_sdk_test(test_contract_fuzz_frame)
sicnu_link_jsoncpp(test_contract_fuzz_frame)
target_include_directories(test_contract_fuzz_frame PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

sicnu_add_sdk_test(test_contract_fuzz_payload)
sicnu_link_jsoncpp(test_contract_fuzz_payload)
target_include_directories(test_contract_fuzz_payload PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

sicnu_add_sdk_test(test_contract_fuzz_paths)
sicnu_link_jsoncpp(test_contract_fuzz_paths)
target_include_directories(test_contract_fuzz_paths PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ds41-performance-observatory: cross-module performance & memory observatory
# (append-only block). Two targets sharing tests/perf/perf_observatory.h:
#   * test_perf_io_observatory — Qt-free raster I/O + atomic-writer workloads
#     (links only Sicnu::Geospatial, matching the io test family).
#   * test_perf_observatory    — dataset catalog scaling, governance-store
#     paging, TaskCenter dispatch/DAG, temporal tile streaming, tiled
#     inference (execution-plane link set plus the workspace-browser panel
#     translation unit for the paging model).
# SICNU_OBS_SCALE=small|mid|scale selects the fixture ladder; ctest runs small.
# Records land in SICNU_OBS_OUT or a private temp directory, never the repo.
# All gates are structural (counts, complexity exponents, memory bounds,
# semantic equivalence) — no absolute millisecond budgets, so the suite stays
# low-flake on shared CI.
sicnu_add_io_test(test_perf_io_observatory)
target_include_directories(test_perf_io_observatory PRIVATE ${CMAKE_SOURCE_DIR}/tests)

sicnu_add_test(test_perf_observatory TIMEOUT 900 RUN_SERIAL TRUE)
target_link_libraries(test_perf_observatory PRIVATE Qt6::Test)
target_include_directories(test_perf_observatory PRIVATE
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_link_jsoncpp(test_perf_observatory)
if(TARGET Sicnu::session_map)
  target_link_libraries(test_perf_observatory PRIVATE Sicnu::session_map)
endif()
# Outside the guard: the fixture replaces the workspace_browser_panel.cpp source.
target_link_libraries(test_perf_observatory PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# Link-set note, recorded because it was measured rather than assumed: the
# observatory uses no agent API, but sicnu_data / sicnu_task_center /
# sicnu_operators all PUBLIC-reference sicnu_agent, and sicnu_agent links
# qgis_gui. Dropping qgis_gui from THIS target's own link list therefore does
# not remove it from the link (verified in build-obs/build.ninja), so the
# standard sicnu_add_test registration is kept and the vendored gui is built
# anyway. Anyone who wants to make the observatory gui-free has to break that
# transitive edge in production CMake, not here.

# Operator-path wing of the observatory (same harness, tests/perf/
# perf_observatory.h): real operator workloads (spectral index, qa_mask,
# recode, majority filter, temporal composite, change detection) as "obs op"
# baseline records, plus the "memory guard" O(tile) RSS guards for the
# documented streaming promises (ADR 0073 / USER_GUIDE temporal window /
# ADR 0089). RUN_SERIAL keeps the RSS measurements uncontended; the guards pin
# GDAL_CACHEMAX locally so the block cache is a constant, not a confounder.
sicnu_add_test(test_perf_operator_observatory TIMEOUT 900 RUN_SERIAL TRUE)
target_include_directories(test_perf_operator_observatory PRIVATE
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_link_jsoncpp(test_perf_operator_observatory)

# ---------------------------------------------------------------------------
# Data Scale 13.0 (Track C) — structural scale oracles for the DataManager
# catalog (O(1) snapshot publication, generation-scoped path index) and the
# GovernanceStore keyset pagination. Gates are structural counts and
# equivalence checks against a verbatim copy of the pre-change lookup
# algorithm; no absolute millisecond budgets. The 100k rungs are hermetic
# (in-memory provider) and complete in seconds, so they run in the standard
# lane; RUN_SERIAL keeps the shared build host quiet during the ladder.
# ---------------------------------------------------------------------------
qt_add_executable(test_data_scale
  test_data_scale.cpp
)
target_link_libraries(test_data_scale PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  # The governance plan oracle asserts SQLite's own query plan for the paged
  # SELECT, so the suite needs the SQLite C API directly (sicnu_data links it
  # PRIVATE, which does not propagate to consumers).
  SQLite::SQLite3
)
target_include_directories(test_data_scale PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_data_scale TIMEOUT 600 RUN_SERIAL TRUE)

# Platform 13.0: EO Model Runtime 13.0 ensemble execution (this track).
# All three suites share the model-runtime closure; appended at the tail so
# parallel tracks' append-only hunks stay conflict-free.
# ---------------------------------------------------------------------------
sicnu_add_test(test_ensemble_detection TIMEOUT 300)
target_link_libraries(test_ensemble_detection PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_detection)
target_include_directories(test_ensemble_detection PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

sicnu_add_test(test_ensemble_scene TIMEOUT 300)
target_link_libraries(test_ensemble_scene PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_scene)
target_include_directories(test_ensemble_scene PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

sicnu_add_test(test_ensemble_parallel TIMEOUT 600 RUN_SERIAL TRUE)
target_link_libraries(test_ensemble_parallel PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_ensemble_parallel)
target_include_directories(test_ensemble_parallel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# R35-T02 WP18: parent cancellation reaches ensemble member session
# acquisition (blocked in-flight waiter, fixed barriers).
sicnu_add_test(test_r35_t02_ensemble_acquire_cancel TIMEOUT 300 RUN_SERIAL TRUE)
target_link_libraries(test_r35_t02_ensemble_acquire_cancel PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r35_t02_ensemble_acquire_cancel)
target_include_directories(test_r35_t02_ensemble_acquire_cancel PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# Mission Runtime 13.0 — single-authority persistence, real mission:* tools,
# surface parity and scale gates.
#
# These targets compile the REAL mission domain sources (the same files the
# desktop shell and sicnu_agent compile) so the gates exercise production
# code. The Qt-Core-only task-space lanes above (test_mission_stage,
# test_mission_surface_parity, test_mission_scale_benchmark) stay untouched;
# these four add the persistence chain (which reaches QGIS through
# object_identity / selection_context, exactly like test_mission_context) and
# the agent tool objects (spatial_tool_registry + contracts + mission_tools,
# which are QGIS-free by construction).
# ---------------------------------------------------------------------------
# #1186: shared with mission-runtime-gate (cmake/SicnuMissionRuntimeSources.cmake)
# test-build-debt: SICNU_MISSION_RUNTIME_SOURCES_FULL (the 17-source gate list)
# decomposes into test_fixture_workbench_shell + test_fixture_agent_tools below;
# the tests-side set() line is gone because no tests target compiles the list
# directly anymore (mission-runtime-gate's own CMakeLists still includes this
# file and drives its own targets).
set(SICNU_MISSION_SRC_ROOT "${CMAKE_SOURCE_DIR}")
include("${CMAKE_SOURCE_DIR}/cmake/SicnuMissionRuntimeSources.cmake")
# Test fixture libraries (test-build-debt track): the workbench shell cluster
# (21 app-shell/mission TUs) and the agent tool objects (mission tools,
# spatial tool registry, contracts, harness actions) that the workbench
# family and the mission-runtime gates each compiled for themselves. The
# gate list SICNU_MISSION_RUNTIME_SOURCES (from
# cmake/SicnuMissionRuntimeSources.cmake, shared with mission-runtime-gate's
# own build) decomposes exactly into these two fixtures.
# MOC: per-header objects via qt6_wrap_cpp for the Q_OBJECT headers whose
# implementation TU lives in this fixture (D-017); headers implemented in
# production libraries keep their mocs there.
set(TEST_FIXTURE_WORKBENCH_SHELL_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/workbench/adapters.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/classification_studio_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/command_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/inspector_host.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_model.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/selection_context.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_host.h
)

qt6_wrap_cpp(TEST_FIXTURE_WORKBENCH_SHELL_MOC_SRCS
  ${TEST_FIXTURE_WORKBENCH_SHELL_MOC_HEADERS}
  TARGET test_fixture_workbench_shell
)

add_library(test_fixture_workbench_shell STATIC
  ${CMAKE_SOURCE_DIR}/src/app/workbench/adapters.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/agent_context_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/classification_studio_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/command_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/inspector_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_context_store.cpp
  ${SICNU_MISSION_TASK_SPACE_SOURCES}
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_run_authority.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_runtime_store.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_timeline_store.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/mission_tool_authority.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/object_identity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/selection_context.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/workbench_host.cpp
  ${TEST_FIXTURE_WORKBENCH_SHELL_MOC_SRCS}
)

set_target_properties(test_fixture_workbench_shell PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workbench_shell PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_jobs
  sicnu_task_center
  sicnu_processing
  sicnu_operators
  sicnu_agent
  Sicnu::Platform
)

target_include_directories(test_fixture_workbench_shell PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_workbench_shell PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

add_library(test_fixture_agent_tools STATIC
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/mission_tools.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/spatial_tool_registry.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/contracts/spatial_contracts.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/harness/harness_actions.cpp
)

set_target_properties(test_fixture_agent_tools PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_agent_tools PRIVATE
  Qt6::Core
  Qt6::Xml
  Sicnu::Platform
  sicnu_agent
  test_fixture_workbench_shell
)

sicnu_link_jsoncpp(test_fixture_agent_tools)
target_include_directories(test_fixture_agent_tools PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)

target_compile_definitions(test_fixture_agent_tools PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Test fixture library (test-build-debt track): test_fixture_workflow_narrow cluster.
add_library(test_fixture_workflow_narrow STATIC
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_ir_v2.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_dag_analyzer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/plan_optimizer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_cost_estimator.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_run_lock.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_composer.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/pipeline_run_coordinator.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_provenance.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/placeholder_grammar.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/contract_checker.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_checkpoint.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_definition.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_repair_engine.cpp
  ${CMAKE_SOURCE_DIR}/src/workflow/workflow_run.cpp
)

set_target_properties(test_fixture_workflow_narrow PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workflow_narrow PRIVATE
  Qt6::Core
  Qt6::Network
  sicnu_workflow_runtime
  Sicnu::Platform
)

target_include_directories(test_fixture_workflow_narrow PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_workflow_narrow PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_WF_NARROW_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/workflow/pipeline_run_coordinator.h
)

qt6_wrap_cpp(TEST_FIXTURE_WF_NARROW_MOC_HEADERS_SRCS ${TEST_FIXTURE_WF_NARROW_MOC_HEADERS} TARGET test_fixture_workflow_narrow)
target_sources(test_fixture_workflow_narrow PRIVATE ${TEST_FIXTURE_WF_NARROW_MOC_HEADERS_SRCS})
# Test fixture library (test-build-debt track): test_fixture_workflow_canvas cluster.
add_library(test_fixture_workflow_canvas STATIC
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_canvas_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_connection_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_node_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_port_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_scene.cpp
)

set_target_properties(test_fixture_workflow_canvas PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_workflow_canvas PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_workflow
  sicnu_workflow_runtime
  Sicnu::Platform
)

target_include_directories(test_fixture_workflow_canvas PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_workflow_canvas PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_WF_CANVAS_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_canvas_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_node_item.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_port_item.h
  ${CMAKE_SOURCE_DIR}/src/app/workflow/pipeline_scene.h
)
qt6_wrap_cpp(TEST_FIXTURE_WF_CANVAS_MOC_HEADERS_SRCS ${TEST_FIXTURE_WF_CANVAS_MOC_HEADERS} TARGET test_fixture_workflow_canvas)
target_sources(test_fixture_workflow_canvas PRIVATE ${TEST_FIXTURE_WF_CANVAS_MOC_HEADERS_SRCS})

add_library(test_fixture_experiment_studio STATIC
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.cpp
)

set_target_properties(test_fixture_experiment_studio PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_experiment_studio PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio
  sicnu_experiment_studio_live
)

target_include_directories(test_fixture_experiment_studio PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_experiment_studio PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)

qt6_wrap_cpp(TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS_SRCS ${TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS} TARGET test_fixture_experiment_studio)
target_sources(test_fixture_experiment_studio PRIVATE ${TEST_FIXTURE_EXPSTUDIO_MOC_HEADERS_SRCS})

add_library(test_fixture_display_stretch STATIC
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_apply.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_resolve.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/display_stretch_types.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/piecewise_linear_enhancement.cpp
  ${CMAKE_SOURCE_DIR}/src/app/display/qgs_display_stretch.cpp
)

set_target_properties(test_fixture_display_stretch PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_display_stretch PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  Sicnu::qgis_display
  sicnu_processing
)

target_include_directories(test_fixture_display_stretch PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_display_stretch PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

# Test fixture library (test-build-debt track): the GDAL dataset wrapper that
# the widget / ROI / editing / dialog lanes each compiled for themselves.
add_library(test_fixture_gdal_dataset_wrapper STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/gdal/gdal_dataset_wrapper.cpp
)
set_target_properties(test_fixture_gdal_dataset_wrapper PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_gdal_dataset_wrapper PRIVATE
  Qt6::Core
  GDAL::GDAL
  qgis_core
  Sicnu::Platform
)
# The w4-44 narrow lane compiles its units with section GC so that unused
# sibling functions (e.g. the fault-point close path) do not drag in the
# runtime fault registry; the shared TU keeps that compile surface.
if(UNIX AND NOT APPLE)
  target_compile_options(test_fixture_gdal_dataset_wrapper PRIVATE -ffunction-sections -fdata-sections)
endif()
target_include_directories(test_fixture_gdal_dataset_wrapper PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the Qt-free fault-point leaf
# registry that the light workflow / editing lanes compiled directly so they
# stay independent of sicnu_runtime (same isolation, now one archive).
add_library(test_fixture_fault_registry STATIC
  ${CMAKE_SOURCE_DIR}/src/runtime/observability/fault_registry.cpp
)
set_target_properties(test_fixture_fault_registry PROPERTIES AUTOMOC OFF)
target_include_directories(test_fixture_fault_registry PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): atomic file replacement used
# by the edit-persistence and workflow durability light lanes.
add_library(test_fixture_atomic_fs STATIC
  ${CMAKE_SOURCE_DIR}/src/geospatial/util/atomic_fs.cpp
)
set_target_properties(test_fixture_atomic_fs PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_atomic_fs PRIVATE
  Sicnu::Platform
)
target_include_directories(test_fixture_atomic_fs PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
sicnu_link_jsoncpp(test_fixture_atomic_fs)

# Test fixture library (test-build-debt track): the processing-framework
# algorithm descriptor compiled by the meta-store and schema-validator tests.
add_library(test_fixture_algorithm_descriptor STATIC
  ${CMAKE_SOURCE_DIR}/src/processing/framework/algorithm_descriptor.cpp
)
set_target_properties(test_fixture_algorithm_descriptor PROPERTIES AUTOMOC OFF)
target_include_directories(test_fixture_algorithm_descriptor PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})
sicnu_link_jsoncpp(test_fixture_algorithm_descriptor)

# Test fixture library (test-build-debt track): the D17 designer canvas
# (src/app/pipeline) that the d17 targets received through D17_CANVAS_SOURCES.
# Per-header mocs for the Q_OBJECT headers whose implementation TU is a member.
add_library(test_fixture_app_pipeline STATIC
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_canvas_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_scene.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_node_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_port_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_connection_item.cpp
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/labspec_workflow_lift.cpp
)
set_target_properties(test_fixture_app_pipeline PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_app_pipeline PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_workflow
)
sicnu_link_jsoncpp(test_fixture_app_pipeline)
target_include_directories(test_fixture_app_pipeline PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
set(TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_canvas_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_connection_item.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_node_item.h
  ${CMAKE_SOURCE_DIR}/src/app/pipeline/pipeline_scene.h
)
qt6_wrap_cpp(TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS_SRCS ${TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS} TARGET test_fixture_app_pipeline)
target_sources(test_fixture_app_pipeline PRIVATE ${TEST_FIXTURE_APP_PIPELINE_MOC_HEADERS_SRCS})


# Test fixture library (test-build-debt track): the concrete algorithm dialog
# forms (radiometric / filter / band-math / mosaic / classification / georeferencer
# dialogs, their shared CRS presets and the async runners) that the m2 dialog
# stress/batch suites and the per-dialog tests each compiled for themselves.
# Per-header mocs for the Q_OBJECT headers whose implementation TU is a member.
# sicnu_algorithm_dialog.cpp deliberately stays out: its bare
# `#include "main_window.h"` makes the build-wiring drift gate require the
# embedding target to link sicnu_geo_rs_shell (the only target compiling
# main_window.cpp), which a 25-consumer fixture must not drag in — its two
# consumers keep compiling it themselves.
add_library(test_fixture_dialog_forms STATIC
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_accuracy_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_merge_classes_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_task.cpp
  ${CMAKE_SOURCE_DIR}/src/app/crs_presets.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/apply_mask_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_algorithm_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_gdal_runner.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/atmospheric_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_math_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_ratio_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/batch_processing_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/change_detection_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/contrast_stretch_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/crs_preset_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/extract_band_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/fusion_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/help_viewer_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/mosaic_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/orthorectification_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/pca_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/post_classification_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/product_import_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/qa_mask_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/radiometric_calibration_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spatial_filter_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/speckle_filter_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_index_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_library_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/stac_browser_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/terrain_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_sift_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_template_match_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_stretch_widget.cpp
)

set_target_properties(test_fixture_dialog_forms PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_dialog_forms PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  GDAL::GDAL
  qgis_core
  qgis_gui
  qgis_analysis
  Sicnu::qgis_display
  Sicnu::Geospatial
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
  sicnu_ui_language
  # members reference app_shell (BandRoleCombo / StacClient / AsyncRunnerBase)
  # and dialog (SicnuUi / RsScanPool / RasterLayerCombo) symbols; both
  # archives are re-emitted after this one (rule 6).
  test_fixture_app_shell
  test_fixture_dialog
)

target_include_directories(test_fixture_dialog_forms PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_dialog_forms PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_DIALOG_FORMS_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_accuracy_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_merge_classes_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_post_process_task.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/apply_mask_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_algorithm_runner.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_gdal_runner.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/atmospheric_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_math_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/band_ratio_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/batch_processing_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/change_detection_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/contrast_stretch_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/crs_preset_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/extract_band_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/fusion_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/help_viewer_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/mosaic_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/orthorectification_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/pca_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/post_classification_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/product_import_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/qa_mask_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/radiometric_calibration_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spatial_filter_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/speckle_filter_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_index_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/spectral_library_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/stac_browser_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/terrain_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_sift_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_template_match_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_stretch_widget.h
)
qt6_wrap_cpp(TEST_FIXTURE_DIALOG_FORMS_MOC_SRCS ${TEST_FIXTURE_DIALOG_FORMS_MOC_HEADERS} TARGET test_fixture_dialog_forms)
target_sources(test_fixture_dialog_forms PRIVATE ${TEST_FIXTURE_DIALOG_FORMS_MOC_SRCS})

# Test fixture library (test-build-debt track): the vector-editing session
# cluster (session / snapping / ROI semantics / annotation / validity /
# persistence / sample tools) shared by the edit lanes. rs_edit_persistence
# writes through atomic_fs, so the archive is linked ahead of it.
add_library(test_fixture_editing STATIC
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_snapping_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_agent_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_roi_semantics.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_annotation_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_index.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_persistence.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_geometry_validity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_brush_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_erase_tool.cpp
)
set_target_properties(test_fixture_editing PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_editing PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
  test_fixture_atomic_fs
  sicnu_agent
)

target_include_directories(test_fixture_editing PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})
target_compile_definitions(test_fixture_editing PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set(TEST_FIXTURE_EDITING_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_snapping_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_agent_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_annotation_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_index.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_brush_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/editing/rs_sample_erase_tool.h
)
qt6_wrap_cpp(TEST_FIXTURE_EDITING_MOC_SRCS ${TEST_FIXTURE_EDITING_MOC_HEADERS} TARGET test_fixture_editing)
target_sources(test_fixture_editing PRIVATE ${TEST_FIXTURE_EDITING_MOC_SRCS})
# The sample-tool headers hold a QPointer to the forward-declared RsEditSession;
# in the consumers' bundled AUTOMOC TU the sibling moc_rs_edit_session included
# ahead of them completed the type — each per-header moc TU must be given it.
set_source_files_properties(
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/editing/moc_rs_sample_brush_tool.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/editing/moc_rs_sample_erase_tool.cpp
  PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_SOURCE_DIR}/src/app/editing/rs_edit_session.h")

# Test fixture library (test-build-debt track): the app-side teaching widgets
# and helpers (lab workspace, cockpit dock, course home page, operator launch,
# validation service) compiled by the teaching lanes and the jsonio sites.
add_library(test_fixture_teaching STATIC
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_operator_launch.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_validate_service.cpp
)
set_target_properties(test_fixture_teaching PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_teaching PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  Sicnu::teaching
  Sicnu::teaching_admin
  Sicnu::experiment
  Sicnu::experiment_capsule
  Sicnu::dataset
  Sicnu::Geospatial
  sicnu_processing
  sicnu_operators
  sicnu_agent
  sicnu_sample_foundry
)
sicnu_link_jsoncpp(test_fixture_teaching)

target_include_directories(test_fixture_teaching PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_BINARY_DIR})
set(TEST_FIXTURE_TEACHING_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/teaching/course_home_page.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/guided_lab_workspace.h
  ${CMAKE_SOURCE_DIR}/src/app/teaching/lab_cockpit_dock.h
)
qt6_wrap_cpp(TEST_FIXTURE_TEACHING_MOC_SRCS ${TEST_FIXTURE_TEACHING_MOC_HEADERS} TARGET test_fixture_teaching)
target_sources(test_fixture_teaching PRIVATE ${TEST_FIXTURE_TEACHING_MOC_SRCS})

# Test fixture library (test-build-debt track): the map-spec condition evaluator
# shared by the contract-fuzz lane and the quality benchmark.
add_library(test_fixture_mapspec STATIC
  ${CMAKE_SOURCE_DIR}/src/agent/mapspec/mapspec_conditions.cpp
)
set_target_properties(test_fixture_mapspec PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_mapspec PRIVATE
  Qt6::Core
)
sicnu_link_jsoncpp(test_fixture_mapspec)
target_include_directories(test_fixture_mapspec PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the CLI history commands compiled
# by the run-record export test and its seeding fixture executable.
add_library(test_fixture_cli_history STATIC
  ${CMAKE_SOURCE_DIR}/src/cli/history_commands.cpp
)
set_target_properties(test_fixture_cli_history PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_cli_history PRIVATE
  Qt6::Core
  Sicnu::run_history_core
  sicnu_data
  sicnu_processing
  sicnu_sdk
)
sicnu_link_jsoncpp(test_fixture_cli_history)
target_include_directories(test_fixture_cli_history PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the layer-tree context menu
# provider. It sits on top of the workbench command registry, so the three
# archives it references are re-emitted after it (rule 6).
add_library(test_fixture_layer_tree_menu STATIC
  ${CMAKE_SOURCE_DIR}/src/app/layer_tree_menu.cpp
)
set_target_properties(test_fixture_layer_tree_menu PROPERTIES AUTOMOC OFF)
target_link_libraries(test_fixture_layer_tree_menu PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  test_fixture_workbench_shell
  test_fixture_app_shell
  test_fixture_dialog
)
target_include_directories(test_fixture_layer_tree_menu PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR})

# Test fixture library (test-build-debt track): the app-shell surface
# cluster (widgets / shell adapters / dialogs / panels / preview / STAC
# browser / MCP server + bridge) that the dialog-family stragglers and the
# mcp lanes compiled each for themselves. Per-header mocs for the Q_OBJECT
# headers whose implementation TU is a member (D-017); cross-cutting headers
# implemented in production libraries (data_manager.h) are NOT moc'd here.
add_library(test_fixture_app_shell STATIC
  ${CMAKE_SOURCE_DIR}/src/app/shell/operator_preflight.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_empty_state_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/crs_selector.cpp
  ${CMAKE_SOURCE_DIR}/src/app/active_view_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/schema_form_builder.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_result_summary.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/lab_spec_loader.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/comparison_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/stac_client.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_role_combo.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/workbench_enum_provider.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/data_manager_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/asset_catalog_index.cpp
  ${CMAKE_SOURCE_DIR}/src/app/log_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/temporal_analysis_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/preferences_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/comparison_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_runner_base.cpp
  ${CMAKE_SOURCE_DIR}/src/app/preview/asset_preview_service.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_server.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_auth.cpp
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/swipe_map_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/task_panel_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/workflow_session_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/roi_statistics_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/data_doctor_dialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/layout/qgslayoutdesignerdialog.cpp
  ${CMAKE_SOURCE_DIR}/src/app/panels/workspace_browser_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_dual_viewport_sync_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/guided_workflow_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_toolbar_flow_host.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_workflow_controller.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_composite_palette.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/cross_section_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_profile_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_workbench_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/widgets/timeline_scrubber_widget.cpp
)
set(TEST_FIXTURE_APP_SHELL_MOC_HEADERS
  ${CMAKE_SOURCE_DIR}/src/app/active_view_host.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/async_runner_base.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/comparison_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/preferences_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/temporal_analysis_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/log_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/panels/data_manager_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/schema_form_builder.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/workbench_enum_provider.h
  ${CMAKE_SOURCE_DIR}/src/app/stac_client.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_role_combo.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/comparison_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/crs_selector.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/histogram_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_empty_state_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_result_summary.h
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_server.h
  ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.h
  ${CMAKE_SOURCE_DIR}/src/app/preview/asset_preview_service.h
  ${CMAKE_SOURCE_DIR}/src/app/map_tools/swipe_map_tool.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/task_panel_host.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/workflow_session_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/roi_statistics_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/data_doctor_dialog.h
  ${CMAKE_SOURCE_DIR}/src/app/layout/qgslayoutdesignerdialog.h
  ${CMAKE_SOURCE_DIR}/src/app/panels/workspace_browser_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/shell/rs_dual_viewport_sync_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/guided_workflow_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/rs_toolbar_flow_host.h
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classify_workflow_controller.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/band_composite_palette.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/cross_section_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_profile_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/spectral_workbench_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/widgets/timeline_scrubber_widget.h
)

qt6_wrap_cpp(TEST_FIXTURE_APP_SHELL_MOC_SRCS
  ${TEST_FIXTURE_APP_SHELL_MOC_HEADERS}
  TARGET test_fixture_app_shell
)

target_sources(test_fixture_app_shell PRIVATE
  ${TEST_FIXTURE_APP_SHELL_MOC_SRCS}
)

set_target_properties(test_fixture_app_shell PROPERTIES AUTOMOC ON)
target_link_libraries(test_fixture_app_shell PRIVATE
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  Qt6::Network
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_jobs
  sicnu_task_center
  sicnu_processing
  sicnu_operators
  sicnu_agent
  Sicnu::Platform
  # app_shell members reference dialog members (AsyncRunnerBase callers,
  # raster_processing_dialog_base); the dialog archive must follow this one.
  test_fixture_dialog
  sicnu_workflow_runtime
  test_fixture_workflow_canvas
)

sicnu_link_jsoncpp(test_fixture_app_shell)
target_include_directories(test_fixture_app_shell PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
# qt6_wrap_cpp mirrors the source tree under tests/__/src/... — async_runner_base.cpp's
# old-style `#include "moc_async_runner_base.cpp"` needs that output directory.
target_include_directories(test_fixture_app_shell PRIVATE
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/dialogs
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/panels
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/preview
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/shell
  ${CMAKE_CURRENT_BINARY_DIR}/__/src/app/widgets
)

target_compile_definitions(test_fixture_app_shell PUBLIC
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

function(sicnu_add_mission_runtime_test NAME)
  # The mission-runtime test sources live in mission-runtime-gate/tests/ (not
  # tests/): a bare ${NAME}.cpp fails to configure. Pre-existing master
  # breakage (mission-runtime 13.0, PR #1139); repaired minimally here because
  # this branch's union tree must configure.
  # test-build-debt: the SICNU_MISSION_RUNTIME_SOURCES list now rides
  # test_fixture_workbench_shell + test_fixture_agent_tools; the variable and
  # its include stay for mission-runtime-gate's own CMakeLists.
  add_executable(${NAME} ${CMAKE_SOURCE_DIR}/mission-runtime-gate/tests/${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    test_fixture_workbench_shell
    test_fixture_agent_tools
    Qt6::Core
    Qt6::Xml
    Qt6::Gui
    Qt6::Widgets
    qgis_core
    qgis_gui
    sicnu_data
    # R6: the shared mission sources write sidecars through the platform authority.
    Sicnu::Platform
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  # The parity gate parses the real MCP dispatch / provider / Pi bridge /
  # CMake registrations from the source tree, so a forgotten surface wiring
  # fails the test.
  target_compile_definitions(${NAME} PRIVATE
    SICNU_MISSION_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  sicnu_link_jsoncpp(${NAME})
  set_target_properties(${NAME} PROPERTIES AUTOMOC ON)
  sicnu_discover_tests(${NAME})
endfunction()

sicnu_add_mission_runtime_test(test_mission_runtime_persistence)
sicnu_add_mission_runtime_test(test_mission_tools)
sicnu_add_mission_runtime_test(test_mission_runtime_parity)
sicnu_add_mission_runtime_test(test_mission_runtime_scale)

# Spectral Intelligence 13.0 work package A: TCIMF / OSP detector kernels.
add_executable(test_spectral_tcimf test_spectral_tcimf.cpp)
target_link_libraries(test_spectral_tcimf PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_tcimf)
target_include_directories(test_spectral_tcimf PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_tcimf)

add_executable(test_spectral_osp test_spectral_osp.cpp)
target_link_libraries(test_spectral_osp PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_osp)
target_include_directories(test_spectral_osp PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_spectral_osp)

# Spectral Intelligence 13.0 work package A: TCIMF / OSP operator contracts.
add_executable(test_spectral_detection_13 test_spectral_detection_13.cpp)
target_link_libraries(test_spectral_detection_13 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_detection_13)
target_include_directories(test_spectral_detection_13 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_spectral_detection_13)

# Spectral Intelligence 13.0 work package B: independent background raster.
add_executable(test_spectral_background_raster test_spectral_background_raster.cpp)
target_link_libraries(test_spectral_background_raster PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_spectral_background_raster)
target_include_directories(test_spectral_background_raster PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_spectral_background_raster)

# RS14 suitability assessor tests (pure science-core leaf; no qgis/gdal).
qt_add_executable(test_suitability_core
  test_suitability_core.cpp
)
target_link_libraries(test_suitability_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_core TEST_PREFIX "test_suitability_core::")

qt_add_executable(test_suitability_spatial
  test_suitability_spatial.cpp
)
target_link_libraries(test_suitability_spatial PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_spatial PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_spatial TEST_PREFIX "test_suitability_spatial::")

qt_add_executable(test_suitability_spectral
  test_suitability_spectral.cpp
)
target_link_libraries(test_suitability_spectral PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_spectral PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_spectral TEST_PREFIX "test_suitability_spectral::")

qt_add_executable(test_suitability_temporal
  test_suitability_temporal.cpp
)
target_link_libraries(test_suitability_temporal PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_temporal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_temporal TEST_PREFIX "test_suitability_temporal::")

qt_add_executable(test_suitability_labels
  test_suitability_labels.cpp
)
target_link_libraries(test_suitability_labels PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_labels PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_labels TEST_PREFIX "test_suitability_labels::")

qt_add_executable(test_suitability_store_provider
  test_suitability_store_provider.cpp
)
target_link_libraries(test_suitability_store_provider PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_suitability_store_provider PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_store_provider TEST_PREFIX "test_suitability_store_provider::")

qt_add_executable(test_suitability_profiles
  test_suitability_profiles.cpp
)
target_link_libraries(test_suitability_profiles PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_profiles PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_profiles TEST_PREFIX "test_suitability_profiles::")

qt_add_executable(test_suitability_adversarial
  test_suitability_adversarial.cpp
)
target_link_libraries(test_suitability_adversarial PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_suitability_adversarial PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_adversarial TEST_PREFIX "test_suitability_adversarial::")

qt_add_executable(test_suitability_uncertainty
  test_suitability_uncertainty.cpp
)
target_link_libraries(test_suitability_uncertainty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_uncertainty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_uncertainty TEST_PREFIX "test_suitability_uncertainty::")

qt_add_executable(test_suitability_teaching
  test_suitability_teaching.cpp
)
target_link_libraries(test_suitability_teaching PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_teaching PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_teaching TEST_PREFIX "test_suitability_teaching::")

# RS14 Slice H3: the suitability agent adapter lives INSIDE sicnu_suitability
# precisely so this suite needs no qgis/agent link; the agent-side dispatch
# shell in data_platform_tools.cpp forwards here (surface parity is covered by
# the existing test_surface_parity suite; capability-drift files are
# deliberately untouched — #1151 avoidance).
qt_add_executable(test_suitability_agent_tools
  test_suitability_agent_tools.cpp
)
target_link_libraries(test_suitability_agent_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_suitability
)
target_include_directories(test_suitability_agent_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_discover_tests(test_suitability_agent_tools TEST_PREFIX "test_suitability_agent_tools::")
# =============================================================================
# RS14-01 Scientific Data Passport: unified scientific asset state layer.
# Core contracts run in the jsoncpp-only lane (no Qt, no QGIS, no GDAL);
# the GDAL facts collector gets its own io-lane target once it lands.
# =============================================================================
sicnu_add_sdk_test(test_scientific_state_core)
target_link_libraries(test_scientific_state_core PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_resolver)
target_link_libraries(test_scientific_state_resolver PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_geo)
target_link_libraries(test_scientific_state_geo PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_provenance)
target_link_libraries(test_scientific_state_provenance PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_diff)
target_link_libraries(test_scientific_state_diff PRIVATE Sicnu::ScientificState)

sicnu_add_sdk_test(test_scientific_state_teaching)
target_link_libraries(test_scientific_state_teaching PRIVATE Sicnu::ScientificState)

sicnu_add_io_test(test_scientific_state_gdal)
target_link_libraries(test_scientific_state_gdal PRIVATE Sicnu::ScientificStateGdal)

# RS14-01 Slice F4: catalog adapter — Qt lane (real DataManager + GDAL).
sicnu_add_test(test_scientific_state_catalog)
target_link_libraries(test_scientific_state_catalog PRIVATE
  Sicnu::ScientificState
  Sicnu::ScientificStateCatalog
  Sicnu::ScientificStateGdal
)
set_target_properties(test_scientific_state_catalog PROPERTIES AUTOMOC ON)
sicnu_add_sdk_test(test_scientific_state_fixtures)
target_link_libraries(test_scientific_state_fixtures PRIVATE Sicnu::ScientificState)
sicnu_add_sdk_test(test_scientific_state_review)
target_link_libraries(test_scientific_state_review PRIVATE Sicnu::ScientificState)

# R8 (#1465): enum token parsers must refuse NUL-carrying tokens (the 3-arg
# std::equal matcher read past C-string literal ends).
sicnu_add_sdk_test(test_scientific_state_nul_tokens_r8)
target_link_libraries(test_scientific_state_nul_tokens_r8 PRIVATE Sicnu::ScientificState)

# Science Context Broker & Skill Router (Qt-free; Sicnu::ScienceContext).
sicnu_add_sdk_test(test_science_context_broker TEST_PREFIX "test_science_context_broker::")
target_link_libraries(test_science_context_broker PRIVATE Sicnu::ScienceContext)

# 3. Science Context Concurrency & Cache Thread Safety
add_executable(test_science_context_concurrency
  test_science_context_concurrency.cpp
)
target_link_libraries(test_science_context_concurrency PRIVATE
  Sicnu::ScienceContext
  Catch2::Catch2WithMain
)
target_include_directories(test_science_context_concurrency PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_science_context_concurrency
  TEST_PREFIX "test_science_context_concurrency::"
  PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE
)

# Wave-5 (SP-07-F02 #2313): the broker lock must not span resolver disk IO.
add_executable(test_science_context_wave5_broker_lock test_science_context_wave5_broker_lock.cpp)
target_link_libraries(test_science_context_wave5_broker_lock PRIVATE
  Sicnu::ScienceContext
  Catch2::Catch2WithMain
)
target_include_directories(test_science_context_wave5_broker_lock PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_science_context_wave5_broker_lock
  TEST_PREFIX "test_science_context_wave5_broker_lock::"
  PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE
)

# Science context live-authority probes: broker + real ScientificRecipeRegistry
# (in-repo pack via CMAKE_SOURCE_DIR) + real GDAL facts collector (io lane).
add_executable(test_science_context_live_authorities test_science_context_live_authorities.cpp)
target_link_libraries(test_science_context_live_authorities PRIVATE
  Catch2::Catch2WithMain
  Sicnu::ScienceContext
  sicnu_recipes
  Sicnu::ScientificStateGdal
  Sicnu::PreflightStateAdapter
)
target_include_directories(test_science_context_live_authorities PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_science_context_live_authorities PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_science_context_live_authorities PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_science_context_live_authorities TEST_PREFIX "test_science_context_live_authorities::")

# R3 track 14 seam 2: science_context bundle → planner goal/context
# projection (Qt-free: ScienceContext + planner + planner_live read path);
# pins unknown-intent refusal, loud foreign-unit degradation, validated
# enrichment and byte-stable projection over the live capability authority.
add_executable(test_science_context_goal_projection test_science_context_goal_projection.cpp)
target_link_libraries(test_science_context_goal_projection PRIVATE
  Catch2::Catch2WithMain
  Sicnu::ScienceContext
  sicnu_planner_live
)
target_include_directories(test_science_context_goal_projection PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_science_context_goal_projection PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_science_context_goal_projection TEST_PREFIX "test_science_context_goal_projection::")
# RS14 agent-benchmark harness: pure-C++ trajectory benchmark lane
# (sicnu_agentbench; no Qt, no GDAL, no engine — see src/agentbench/CMakeLists.txt).
add_executable(test_agentbench_core test_agentbench_core.cpp)
target_link_libraries(test_agentbench_core PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_core)
target_include_directories(test_agentbench_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_core PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_core TEST_PREFIX "test_agentbench_core::")

# RS14 agent-benchmark Slice A: case schema contract.
add_executable(test_agentbench_case test_agentbench_case.cpp)
target_link_libraries(test_agentbench_case PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_case)
target_include_directories(test_agentbench_case PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_case PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_case TEST_PREFIX "test_agentbench_case::")

# RS14 agent-benchmark Slice B: trace schema + replay validation.
add_executable(test_agentbench_trace test_agentbench_trace.cpp)
target_link_libraries(test_agentbench_trace PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_trace)
target_include_directories(test_agentbench_trace PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_trace PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_trace TEST_PREFIX "test_agentbench_trace::")

# RS14 agent-benchmark Slice C: deterministic fake agent.
add_executable(test_agentbench_fake test_agentbench_fake.cpp)
target_link_libraries(test_agentbench_fake PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_fake)
target_include_directories(test_agentbench_fake PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_fake PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_fake TEST_PREFIX "test_agentbench_fake::")

# RS14 agent-benchmark Slice D: hidden-invariant oracle.
add_executable(test_agentbench_invariants test_agentbench_invariants.cpp)
target_link_libraries(test_agentbench_invariants PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_invariants)
target_include_directories(test_agentbench_invariants PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_invariants PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_invariants TEST_PREFIX "test_agentbench_invariants::")

# RS14 agent-benchmark Slice E: 8-metric evaluator + failure taxonomy.
add_executable(test_agentbench_evaluator test_agentbench_evaluator.cpp)
target_link_libraries(test_agentbench_evaluator PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_evaluator)
target_include_directories(test_agentbench_evaluator PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_evaluator PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_evaluator TEST_PREFIX "test_agentbench_evaluator::")

# RS14 agent-benchmark Slice G: JSON + Markdown reports.
add_executable(test_agentbench_report test_agentbench_report.cpp)
target_link_libraries(test_agentbench_report PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_report)
target_include_directories(test_agentbench_report PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_report PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_report TEST_PREFIX "test_agentbench_report::")

# RS14 agent-benchmark Slice H: suite runner.
add_executable(test_agentbench_suite test_agentbench_suite.cpp)
target_link_libraries(test_agentbench_suite PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agentbench_suite)
target_include_directories(test_agentbench_suite PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agentbench_suite PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_suite TEST_PREFIX "test_agentbench_suite::")

# RS14 agent-benchmark Slice H: corpus validation (reads data/agent/bench).
add_executable(test_agentbench_corpus test_agentbench_corpus.cpp)
target_link_libraries(test_agentbench_corpus PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
  sicnu_operators
)
sicnu_link_jsoncpp(test_agentbench_corpus)
target_include_directories(test_agentbench_corpus PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_agentbench_corpus PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_agentbench_corpus PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agentbench_corpus TEST_PREFIX "test_agentbench_corpus::")

# Provider error-path regression lane (processing-provider-atomic-errors
# track): fail-closed contracts for external tool wrappers, short writes and
# flush failures. Append-only per the shared-tests-file convention.
add_executable(test_processing_error_paths test_processing_error_paths.cpp)
target_link_libraries(test_processing_error_paths PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_processing_error_paths PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_processing_error_paths)

# Evidence-semantics seam (hardening/verifier-grader-explain-evidence):
# composes the verifier and grader leaves ABOVE themselves — a real
# verifier report projected into a grader verifier_verdict evidence
# item. The leaf libraries stay unlinked from each other (layer guards in
# src/grader + src/explain); this is the only place they meet. Test-lane
# registration for the three schema files arrives via PR #1246.
add_executable(test_evidence_seam test_evidence_seam.cpp)
target_link_libraries(test_evidence_seam PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
  sicnu_verification
)
sicnu_link_jsoncpp(test_evidence_seam)
target_include_directories(test_evidence_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_evidence_seam TEST_PREFIX "test_evidence_seam::")

# ── Undergraduate Lab Cockpit projections (Catch2 + Sicnu::teaching) ──────
# Qt-free leaf suite: course/timeline/readiness/autonomy/feedback/session.
function(sicnu_add_teaching_test NAME)
  cmake_parse_arguments(SAT "" "TEST_PREFIX;TEST_SPEC" "" ${ARGN})
  if(SAT_UNPARSED_ARGUMENTS OR SAT_KEYWORDS_MISSING_VALUES)
    message(FATAL_ERROR
      "sicnu_add_teaching_test(${NAME}): unrecognized or incomplete arguments "
      "${SAT_UNPARSED_ARGUMENTS} ${SAT_KEYWORDS_MISSING_VALUES}; only TEST_PREFIX and TEST_SPEC are supported")
  endif()
  set(_sat_discovery_args "")
  if(SAT_TEST_PREFIX)
    list(APPEND _sat_discovery_args TEST_PREFIX "${SAT_TEST_PREFIX}")
  endif()
  if(SAT_TEST_SPEC)
    list(APPEND _sat_discovery_args TEST_SPEC "${SAT_TEST_SPEC}")
  endif()
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${NAME} PRIVATE
    SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  sicnu_discover_tests(${NAME} ${_sat_discovery_args})
endfunction()

sicnu_add_teaching_test(test_teaching_lab_cockpit)

# Undergraduate Lab Cockpit offscreen widget smoke (completion
# teaching-cockpit-live-integration): drives the REAL dock widgets over the
# REAL authorities — runtime registry probe, OutputVerifier grading engine
# (real GTiff + shipped rules), ExperimentStore + CapsuleBuilder + CapsuleIO
# export, and the session file across a restart. Compiles the dock TUs;
# heavy deps (qgis/processing/operators) arrive transitively via sicnu_agent.
add_executable(test_teaching_cockpit_smoke
  test_teaching_cockpit_smoke.cpp
)
target_link_libraries(test_teaching_cockpit_smoke PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  sicnu_agent
  Sicnu::experiment
  Sicnu::dataset
  Sicnu::experiment_capsule
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_sample_foundry
)

target_link_libraries(test_teaching_cockpit_smoke PRIVATE
  test_fixture_teaching
)
target_include_directories(test_teaching_cockpit_smoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_teaching_cockpit_smoke PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_teaching_cockpit_smoke PROPERTIES
  AUTOMOC ON
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
set(_smoke_dl_paths "")
if(SICNU_TEST_DL_PATHS)
  set(_smoke_dl_paths DL_PATHS ${SICNU_TEST_DL_PATHS})
endif()
catch_discover_tests(test_teaching_cockpit_smoke
  DISCOVERY_MODE PRE_TEST
  TEST_PREFIX "teaching_cockpit_smoke: "
  ${_smoke_dl_paths}
  # Tier label (R6 WP-E): bypasses sicnu_discover_tests — label explicitly.
  PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS FAST
)
# ── Teacher Authoring & Assessment Console (Catch2 + Sicnu::teaching_admin) ──
function(sicnu_add_teaching_admin_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching_admin
    Qt6::Core
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()
# Fake grading CLI (plain C++, no Qt): same exit/transcript contract as
# `sicnu_geo_rs_cli lab --grade` — lets test_teaching_admin_core drive the
# real-shaped grader path hermetically (see helper file header).
add_executable(test_teaching_fake_grader_cli helper_teaching_fake_grader_cli.cpp)
set_target_properties(test_teaching_fake_grader_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_add_teaching_admin_test(test_teaching_admin_core)
target_compile_definitions(test_teaching_admin_core PRIVATE
  FAKE_GRADER_CLI_DIR="${CMAKE_BINARY_DIR}"
)
# The core suite spawns the fake grader CLI by path: make a target-scoped
# build (no `all`) produce it too.
add_dependencies(test_teaching_admin_core test_teaching_fake_grader_cli)

# R8 (#1466): script adapter hardening — interpreter resolution must name a
# real executable (Windows python fallback) and runScript must bound captured
# output. New file (test_teaching_admin_core is concurrently modified by
# PR #1469; keep the diff disjoint).
sicnu_add_teaching_admin_test(test_teaching_admin_script_adapters_r8)

# R8 (WP02): GuidedLabWorkspace fail-closed affordances, standalone twin of
# the cockpit-smoke case — compiles only the workspace TU (Qt Widgets +
# Sicnu::teaching), no qgis, so the contract is verifiable on light lanes.
add_executable(test_guided_lab_workspace_r8
  test_guided_lab_workspace_r8.cpp
)
target_link_libraries(test_guided_lab_workspace_r8 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
)
target_include_directories(test_guided_lab_workspace_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app/teaching
)
set_target_properties(test_guided_lab_workspace_r8 PROPERTIES
  AUTOMOC ON
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_guided_lab_workspace_r8)

target_link_libraries(test_guided_lab_workspace_r8 PRIVATE
  test_fixture_teaching
)

# R8 (WP02/WP06): UI state-honesty source contracts (scan style, like
# test_classification_window) — guided-workflow Next gating and the teaching
# menu's registry projection.
add_executable(test_ui_state_honesty_r8 test_ui_state_honesty_r8.cpp)
target_link_libraries(test_ui_state_honesty_r8 PRIVATE
  Catch2::Catch2WithMain
)
target_compile_definitions(test_ui_state_honesty_r8 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_ui_state_honesty_r8)

# Offscreen widget smoke for the Teacher Authoring dock: compiles the dock TU
# into the test (no QGIS, no app binary) and drives one real batch-grade
# round trip through the fake grader CLI.
add_executable(test_teaching_admin_dock_smoke
  test_teaching_admin_dock_smoke.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin/teaching_admin_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin/teaching_admin_dock.h
)
target_link_libraries(test_teaching_admin_dock_smoke PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  Qt6::Widgets
)
target_include_directories(test_teaching_admin_dock_smoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/teaching_admin
)
target_compile_definitions(test_teaching_admin_dock_smoke PRIVATE
  FAKE_GRADER_CLI_DIR="${CMAKE_BINARY_DIR}"
)
add_dependencies(test_teaching_admin_dock_smoke test_teaching_fake_grader_cli)
set_target_properties(test_teaching_admin_dock_smoke PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_admin_dock_smoke TEST_PREFIX "test_teaching_admin_dock_smoke::")

# Teaching foundation E2E (hardening/curriculum-lab-recipes-foundry): foundry
# → lab documents → v3 runtime/checkpoint → recipe compile → pack/grading
# refs, over the existing authorities only. Qt-free; GDAL arrives through
# sicnu_sample_foundry, so discovery carries the same DL_PATHS / LSAN
# treatment as test_sample_fixtures (#730, sanitizer lanes).
add_executable(test_teaching_foundation_e2e test_teaching_foundation_e2e.cpp)
target_link_libraries(test_teaching_foundation_e2e PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
  sicnu_recipes
  sicnu_sample_foundry
)
target_include_directories(test_teaching_foundation_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_teaching_foundation_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_teaching_foundation_e2e PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
set(_e2e_dl_paths "")
if(SICNU_TEST_DL_PATHS)
  set(_e2e_dl_paths DL_PATHS ${SICNU_TEST_DL_PATHS})
endif()
set(_e2e_discovery_props "")
if(ENABLE_SANITIZERS)
  list(APPEND _e2e_discovery_props "ENVIRONMENT_MODIFICATION" "LSAN_OPTIONS=set:detect_leaks=0")
endif()
catch_discover_tests(test_teaching_foundation_e2e
  DISCOVERY_MODE PRE_TEST
  TEST_PREFIX "teaching_foundation_e2e: "
  ${_e2e_dl_paths}
  # Tier label (R6 WP-E): bypasses sicnu_discover_tests — label explicitly.
  PROPERTIES ${_e2e_discovery_props} LABELS FAST
)

# ── Workbench/Project lifecycle shell track (completion/workbench-project-lifecycle-shell-fixtures) ──
# The openProject transaction (probe → clear → story boundary → store → read
# + failure rollback), testable headless via ProjectContext::createHeadless.
add_executable(test_project_session_boundary
  test_project_session_boundary.cpp
)
target_link_libraries(test_project_session_boundary PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
  qgis_core
)
target_include_directories(test_project_session_boundary PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_project_session_boundary)
set_target_properties(test_project_session_boundary PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_project_session_boundary)

# B4: the layout designer must retire itself when its layout dies (project
# clear, layout removal, direct destruction) instead of rendering a dead
# scene.
add_executable(test_layout_designer_lifecycle
  test_layout_designer_lifecycle.cpp
)
target_link_libraries(test_layout_designer_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_agent
)
target_include_directories(test_layout_designer_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_layout_designer_lifecycle)
set_target_properties(test_layout_designer_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_layout_designer_lifecycle)

target_link_libraries(test_layout_designer_lifecycle PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# B2: the secondary view session (widget + engine view + pixel sync) —
# close→reopen must re-create the sync controller and land on a fresh
# engine view without duplicated connections.
add_executable(test_secondary_map_view_session
  test_secondary_map_view_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/secondary_map_view_session.cpp
  ${CMAKE_SOURCE_DIR}/src/app/shell/secondary_map_view_widget.cpp
)
target_link_libraries(test_secondary_map_view_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::qgis_display
  qgis_core
  qgis_gui
)
target_include_directories(test_secondary_map_view_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_secondary_map_view_session)
set_target_properties(test_secondary_map_view_session PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_secondary_map_view_session)

target_link_libraries(test_secondary_map_view_session PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

# R3 full-shell recovery: the workflow run-state mirror must be connected
# exactly once per ProjectContext (it used to stack a connection per
# openWorkspaceStore call — open + Save As ⇒ N deliveries per transition).
add_executable(test_project_context_run_mirror
  test_project_context_run_mirror.cpp
)
target_link_libraries(test_project_context_run_mirror PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::qgis_display
  sicnu_task_center
  sicnu_jobs
  sicnu_workflow_runtime
  qgis_core
)
target_include_directories(test_project_context_run_mirror PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_project_context_run_mirror)
sicnu_discover_tests(test_project_context_run_mirror)

# R3 full-shell recovery: the full QgisDesktopWindow lifecycle fixture —
# open/open-fail/save/new/close, Save As store+watcher rebind, secondary
# view reopen, designer retirement and the shutdown policy, driven offscreen
# through the real window's dialog-free entry points. Links the SAME shell
# library the product executable links (sicnu_geo_rs_shell) — no embedded
# TU copy, so central-file drift breaks this suite loudly.
add_executable(test_workbench_full_shell_lifecycle
  test_workbench_full_shell_lifecycle.cpp
)
target_link_libraries(test_workbench_full_shell_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  # qgis usage requirements (include dirs for moc + TU) must come from a
  # direct link: the shell library's PRIVATE deps propagate symbols only.
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  # PR #1335 (pending): resolve sicnu_agent's agent_loop/OpsDriver undefineds
  # at final link — the parity-r4 track carries the same explicit links as
  # its own suites until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_workbench_full_shell_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_workbench_full_shell_lifecycle)
set_target_properties(test_workbench_full_shell_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_workbench_full_shell_lifecycle)

# Scoped SpatialTool registrations: the process-wide registry gains
# unregister/token semantics so session hosts release their tools.
add_executable(test_spatial_tool_registration
  test_spatial_tool_registration.cpp
)

target_link_libraries(test_spatial_tool_registration PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_spatial_tool_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_spatial_tool_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_spatial_tool_registration)
set_target_properties(test_spatial_tool_registration PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_spatial_tool_registration)
# ── Explainable Workflow (RS14-15): live adapters + guidance corpus ───────
# The explain core (sicnu_explain) stays Qt/engine/operator free; these tests
# cover the adapter layer that attaches authoritative sources to it, the
# authored guidance corpus on disk, and the consumers (builder/validator/
# view model/agent tool) that were designed in
# .planning/rs14-explainable-workflow/slices.md (Slices B–G).
function(sicnu_add_explain_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::explain
  )
  sicnu_link_jsoncpp(${NAME})
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()

# Core semantics over fakes: builder composition, validator matrix, guidance
# store loader, deterministic view model.
sicnu_add_explain_test(test_explain_builder)
sicnu_add_explain_test(test_explain_validator)
sicnu_add_explain_test(test_explain_guidance_store)
sicnu_add_explain_test(test_explain_view_model)

# Live adapters: real RSOperatorRegistry, real WorkflowDocument/StepDef IR,
# real provenance_<runId>.json envelopes.
add_executable(test_explain_registry_adapter test_explain_registry_adapter.cpp)
target_link_libraries(test_explain_registry_adapter PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
)
sicnu_link_jsoncpp(test_explain_registry_adapter)
target_include_directories(test_explain_registry_adapter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_explain_registry_adapter PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_registry_adapter TEST_PREFIX "test_explain_registry_adapter::")

add_executable(test_explain_projection test_explain_projection.cpp)
target_link_libraries(test_explain_projection PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
  Qt6::Core
)
sicnu_link_jsoncpp(test_explain_projection)
target_include_directories(test_explain_projection PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_explain_projection PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_projection TEST_PREFIX "test_explain_projection::")

# Coverage oracle: the authored guidance corpus must stay in lockstep with
# the live registry (operator ids resolve, rationale parameters exist in the
# live schema).
add_executable(test_explain_guidance_coverage test_explain_guidance_coverage.cpp)
target_link_libraries(test_explain_guidance_coverage PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
)
sicnu_link_jsoncpp(test_explain_guidance_coverage)
target_include_directories(test_explain_guidance_coverage PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_explain_guidance_coverage PRIVATE
  SICNU_EXPLAIN_GUIDANCE_DIR="${CMAKE_SOURCE_DIR}/data/explain/guidance"
)
set_target_properties(test_explain_guidance_coverage PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_guidance_coverage TEST_PREFIX "test_explain_guidance_coverage::")

# explain:step tool logic: the tool TU is compiled directly (it holds no
# SpatialToolRegistry symbols by design); registry registration and catalog
# visibility are exercised by the heavy agent tool lane (test_agent_tools_3).
add_executable(test_explain_agent_tool
  test_explain_agent_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/explain_step_tool.cpp
)
target_link_libraries(test_explain_agent_tool PRIVATE
  Catch2::Catch2WithMain
  Sicnu::explain_adapters
  Qt6::Core
  sicnu_agent
  sicnu_operators_core
)
sicnu_link_jsoncpp(test_explain_agent_tool)
target_include_directories(test_explain_agent_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_explain_agent_tool PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_explain_agent_tool PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_explain_agent_tool TEST_PREFIX "test_explain_agent_tool::")
# Completion 13/15: the in-process plugin model runtime bridge — first
# direct coverage of the IModelRuntime forward-serialization contract at
# the plugin adapter gate (model_runtime.h: implementations serialize).
# Narrow target: links only the bridge + operators seams, never the app.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
  add_executable(test_plugin_model_bridge test_plugin_model_bridge.cpp)
  target_link_libraries(test_plugin_model_bridge PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_plugins_framework
    sicnu_operators
    ${OpenCV_LIBS}
  )
  sicnu_link_jsoncpp(test_plugin_model_bridge)
  target_include_directories(test_plugin_model_bridge PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_plugin_model_bridge)
endif()
# RS14-09 Scientific Task Planner recovery (PR #1193 implementation never
# landed; this restores it on the current contracts/capability API).
# Qt-free leaves: Catch2 + sicnu_planner (jsoncpp + sicnu_contracts only) —
# no Qt, no QGIS — so planner suites build and run in seconds.
add_executable(test_scientific_planner_vocab test_scientific_planner_vocab.cpp)
target_link_libraries(test_scientific_planner_vocab PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_vocab PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_vocab TEST_PREFIX "test_scientific_planner_vocab::")

add_executable(test_scientific_planner_schema test_scientific_planner_schema.cpp)
target_link_libraries(test_scientific_planner_schema PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_schema PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_schema TEST_PREFIX "test_scientific_planner_schema::")

add_executable(test_scientific_planner_core test_scientific_planner_core.cpp)
target_link_libraries(test_scientific_planner_core PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_core PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_core TEST_PREFIX "test_scientific_planner_core::")

add_executable(test_scientific_planner_constraints test_scientific_planner_constraints.cpp)
target_link_libraries(test_scientific_planner_constraints PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_constraints PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_constraints PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_constraints TEST_PREFIX "test_scientific_planner_constraints::")

add_executable(test_scientific_planner_teaching test_scientific_planner_teaching.cpp)
target_link_libraries(test_scientific_planner_teaching PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_teaching PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_teaching PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_teaching TEST_PREFIX "test_scientific_planner_teaching::")

add_executable(test_scientific_planner_proposal test_scientific_planner_proposal.cpp)
target_link_libraries(test_scientific_planner_proposal PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_proposal PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_proposal PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_proposal TEST_PREFIX "test_scientific_planner_proposal::")

add_executable(test_scientific_planner_ir test_scientific_planner_ir.cpp)
target_link_libraries(test_scientific_planner_ir PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_ir PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_ir PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_ir TEST_PREFIX "test_scientific_planner_ir::")

add_executable(test_scientific_planner_golden test_scientific_planner_golden.cpp)
target_link_libraries(test_scientific_planner_golden PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_golden PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_scientific_planner_golden PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scientific_planner_golden TEST_PREFIX "test_scientific_planner_golden::")

add_executable(test_scientific_planner_drift test_scientific_planner_drift.cpp)
target_link_libraries(test_scientific_planner_drift PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
  sicnu_scientific_state
)
target_include_directories(test_scientific_planner_drift PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_drift TEST_PREFIX "test_scientific_planner_drift::")

add_executable(test_scientific_planner_review test_scientific_planner_review.cpp)
target_link_libraries(test_scientific_planner_review PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_scientific_planner_review PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_scientific_planner_review TEST_PREFIX "test_scientific_planner_review::")

# R3 track 14: the live capability seam for the planner. Qt-free leaf test
# over sicnu_planner_live (planner + preflight mirror read path); pins the
# REAL data/agent/capabilities documents, authority deletion/replan and
# byte-stable replanning.
add_executable(test_planner_live_capability test_planner_live_capability.cpp)
target_link_libraries(test_planner_live_capability PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner_live
)
target_include_directories(test_planner_live_capability PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_planner_live_capability PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_planner_live_capability TEST_PREFIX "test_planner_live_capability::")

# R3 track 14: the handoff chain up to the WorkflowIR document boundary —
# bundle → planner inputs → plan (live capability authority) → projectPlanToIr
# → preflight (real rules/mirror) → repair planning → proposal/teaching/
# identity round-trips. Qt-free (planner leaves + ScienceContext + repair);
# the steps beyond the document boundary (readWorkflowIr → AgentPlan v2 →
# engine JSON) need the harness link and live in test_workflow_planner.
add_executable(test_planner_handoff_e2e test_planner_handoff_e2e.cpp)
target_link_libraries(test_planner_handoff_e2e PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner_live
  Sicnu::ScienceContext
  sicnu_repair_planner
)
target_include_directories(test_planner_handoff_e2e PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(test_planner_handoff_e2e PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_planner_handoff_e2e TEST_PREFIX "test_planner_handoff_e2e::")
# RS14-02 Scientific Preflight Engine slice B: deterministic rule engine,
# builtin rule families, provider seam and teaching/agent projections —
# Qt/GDAL-free leaf tests over sicnu_preflight; the provider test adds the
# sicnu_preflight_state_adapter (passport projection) over sicnu_scientific_state.
add_executable(test_preflight_engine test_preflight_engine.cpp)
target_link_libraries(test_preflight_engine PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_engine TEST_PREFIX "test_preflight_engine::")

add_executable(test_preflight_rules test_preflight_rules.cpp)
target_link_libraries(test_preflight_rules PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_rules TEST_PREFIX "test_preflight_rules::")

add_executable(test_preflight_render test_preflight_render.cpp)
target_link_libraries(test_preflight_render PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_render TEST_PREFIX "test_preflight_render::")

add_executable(test_preflight_provider test_preflight_provider.cpp)
target_compile_definitions(test_preflight_provider PRIVATE
  SICNU_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_preflight_provider PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight_state_adapter
  sicnu_scientific_state
)
sicnu_discover_tests(test_preflight_provider TEST_PREFIX "test_preflight_provider::")

add_executable(test_preflight_golden test_preflight_golden.cpp)
target_link_libraries(test_preflight_golden PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
)
sicnu_discover_tests(test_preflight_golden TEST_PREFIX "test_preflight_golden::")

# Track 04 preflight live integration: the Qt-free runtime adapter oracle —
# real passports (canonical scientific_state reader), an injected capability
# authority, and the temporal collection provider driving ONE engine run.
add_executable(test_preflight_runtime_adapter test_preflight_runtime_adapter.cpp)
target_link_libraries(test_preflight_runtime_adapter PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight_state_adapter
  sicnu_scientific_state
)
sicnu_discover_tests(test_preflight_runtime_adapter TEST_PREFIX "test_preflight_runtime_adapter::")

# Track 04 preflight live integration: the preflight:check data-platform
# tool dispatched through handleDataPlatformTool with the live harness
# CapabilityKnowledge (variant/extends parity) and the workspace temporal
# catalog (series facts).
add_executable(test_preflight_check_tool test_preflight_check_tool.cpp)
target_link_libraries(test_preflight_check_tool PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  Sicnu::data
  sicnu_processing
  sicnu_agent
  sicnu_preflight_state_adapter
)
target_include_directories(test_preflight_check_tool PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_preflight_check_tool)
sicnu_discover_tests(test_preflight_check_tool TEST_PREFIX "test_preflight_check_tool::")
# ── AUTOMOC for embed targets whose production TUs touch a Q_OBJECT metaobject ──
# (build_wiring_drift rule 13: the moc definitions must exist in the target that
# compiles the emitting code; borrowing from a linked AUTOMOC-on target is fine,
# silence is not).
if(TARGET surface_mcp_host)
  set_target_properties(surface_mcp_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_accuracy_panel_wiring)
  set_target_properties(test_accuracy_panel_wiring PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_adversarial_m4)
  set_target_properties(test_adversarial_m4 PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_algorithm_search)
  set_target_properties(test_algorithm_search PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_async_algorithm_runner)
  set_target_properties(test_async_algorithm_runner PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_capability_surface_parity)
  set_target_properties(test_capability_surface_parity PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_command_palette)
  set_target_properties(test_command_palette PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_command_registry)
  set_target_properties(test_command_registry PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_comparison_widget)
  set_target_properties(test_comparison_widget PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_crs_selector)
  set_target_properties(test_crs_selector PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_gui_job_adapter)
  set_target_properties(test_gui_job_adapter PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_inspector_host)
  set_target_properties(test_inspector_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_interaction_tools)
  set_target_properties(test_interaction_tools PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_layer_sync_contract)
  set_target_properties(test_layer_sync_contract PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_mcp_server)
  set_target_properties(test_mcp_server PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_measure_tool)
  set_target_properties(test_measure_tool PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_pipeline_runner)
  set_target_properties(test_pipeline_runner PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_processing_history_model)
  set_target_properties(test_processing_history_model PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_progress_dialog)
  set_target_properties(test_progress_dialog PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_provenance_section)
  set_target_properties(test_provenance_section PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_raster_display_tools)
  set_target_properties(test_raster_display_tools PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_raster_layer_combo)
  set_target_properties(test_raster_layer_combo PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_selection_context)
  set_target_properties(test_selection_context PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_shortcut_hosting)
  set_target_properties(test_shortcut_hosting PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_spectral_profile_widget)
  set_target_properties(test_spectral_profile_widget PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_spectral_workbench_panel)
  set_target_properties(test_spectral_workbench_panel PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_surface_parity)
  set_target_properties(test_surface_parity PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_surface_protocol)
  set_target_properties(test_surface_protocol PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_swipe_map_tool)
  set_target_properties(test_swipe_map_tool PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_render_job_settlement_r6)
  set_target_properties(test_render_job_settlement_r6 PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_temporal_scene_model)
  set_target_properties(test_temporal_scene_model PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_ui_scale_benchmark)
  set_target_properties(test_ui_scale_benchmark PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_ui_task_center_contract)
  set_target_properties(test_ui_task_center_contract PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workbench_host)
  set_target_properties(test_workbench_host PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workbench_shutdown_policy)
  set_target_properties(test_workbench_shutdown_policy PROPERTIES AUTOMOC ON)
endif()
if(TARGET test_workflow_resume_provenance)
  set_target_properties(test_workflow_resume_provenance PROPERTIES AUTOMOC ON)
endif()

# ---- Track 15: model runtime & python integration hardening R4 -------------
# Boundary suites for the four src/runtime subdomains (worker/gpu/chunk/exec),
# the bounded session pool stress lane, the P1-8 manifest validation contract,
# and the python worker channel. Append-only block (shared-file convention).
sicnu_add_test(test_runtime_worker_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_worker_boundaries_r4::")
target_link_libraries(test_runtime_worker_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_gpu_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_gpu_boundaries_r4::")
target_link_libraries(test_runtime_gpu_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_exec_boundaries_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_exec_boundaries_r4::")
target_link_libraries(test_runtime_exec_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_chunk_boundaries_r4 TIMEOUT 300 TEST_PREFIX "test_runtime_chunk_boundaries_r4::")
target_link_libraries(test_runtime_chunk_boundaries_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_runtime_pool_stress_r4 TIMEOUT 300 RUN_SERIAL TRUE TEST_PREFIX "test_runtime_pool_stress_r4::")
target_link_libraries(test_runtime_pool_stress_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_model_manifest_r4 TIMEOUT 120 TEST_PREFIX "test_model_manifest_r4::")
target_link_libraries(test_model_manifest_r4 PRIVATE sicnu_operators)
sicnu_add_test(test_runtime_publish_orphan_r4 TIMEOUT 180 RUN_SERIAL TRUE TEST_PREFIX "test_runtime_publish_orphan_r4::")
target_link_libraries(test_runtime_publish_orphan_r4 PRIVATE sicnu_operators)
if(TARGET jsoncpp)
  target_link_libraries(test_runtime_publish_orphan_r4 PRIVATE jsoncpp)
endif()
qt_add_executable(test_runtime_python_channel_r4
  test_runtime_python_channel_r4.cpp
)
target_link_libraries(test_runtime_python_channel_r4 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  # sicnu_python_isolated references app-side symbols (ProjectContext,
  # JobEngine) that resolve through these targets — same link set every
  # other consumer of the isolated lib uses.
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_runtime_python_channel_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_runtime_python_channel_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_runtime_python_channel_r4 TEST_PREFIX "test_runtime_python_channel_r4::" TIMEOUT 180 RUN_SERIAL TRUE)
sicnu_add_test(test_runtime_oom_ladder_r4 TIMEOUT 120 TEST_PREFIX "test_runtime_oom_ladder_r4::")
target_link_libraries(test_runtime_oom_ladder_r4 PRIVATE sicnu_runtime)
sicnu_add_test(test_provider_guard_r4 TIMEOUT 120 TEST_PREFIX "test_provider_guard_r4::")
target_link_libraries(test_provider_guard_r4 PRIVATE sicnu_operators)
# hardening/r4-teaching-lab (Track 12): teaching-chain boundary matrix.
# Light links (teaching_admin + lab_pack + Qt Core). See file header for the
# B01..B22 boundary classes and the independent canonical-bytes oracle.
sicnu_add_teaching_admin_test(test_lab_pack_boundaries_r4)

# hardening/r4-teaching-lab (Track 12): batch failure semantics (empty run,
# all-fail typing, throw isolation, duplicate discovery, corrupt/foreign
# checkpoint degradation, cancel-then-resume, atomic publish + BOM).
sicnu_add_teaching_admin_test(test_teaching_batch_r4)

# hardening/r10-ui-teaching (#1466 tail): discovery skip accounting — every
# file the discovery heuristics refuse must surface in the published
# report/CSV instead of vanishing without a trace.
sicnu_add_teaching_admin_test(test_teaching_batch_discovery_r10)

# hardening/r4-teaching-lab (Track 12): authoring-family failure paths +
# fixture/pack asset consistency through the SAME inventory entry.
sicnu_add_teaching_admin_test(test_teaching_authoring_failures_r4)

# #1387 digest-authority convergence — the cross-path parity lock: the ONE
# canonical serializer reached through the Qt authority (A), the
# teaching-admin fork (B, now a delegate), the jsoncpp-family adapter (C)
# and the plan-optimizer lineage digest (D, now a delegate) must hash one
# fixed document to one golden hex. Links sicnu_data directly (the
# authority) on top of the teaching-admin profile, plus jsoncpp for the
# C-side tree. The D path compiles plan_optimizer.cpp + workflow_ir_v2.cpp
# directly (the D17 pattern) so the lock exercises the real lineage code
# without linking the sicnu_workflow shared library.
add_executable(test_canonical_digest_parity test_canonical_digest_parity.cpp
)
target_link_libraries(test_canonical_digest_parity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  sicnu_data
  Qt6::Core
)
target_include_directories(test_canonical_digest_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
sicnu_link_jsoncpp(test_canonical_digest_parity)
set_target_properties(test_canonical_digest_parity PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_canonical_digest_parity TEST_PREFIX "test_canonical_digest_parity::")

target_link_libraries(test_canonical_digest_parity PRIVATE
  test_fixture_workflow_narrow
)

# hardening/r4-teaching-lab (Track 12): transcript parity residuals +
# session-family failure paths (restore byte-stability, order invariance,
# partial-failure integrity, concurrency == sequential replay).
sicnu_add_teaching_test(test_teaching_parity_r4)

# hardening/r4-teaching-lab (Track 12) WP-E: cockpit authority under
# registry drift — compiles the app-side launcher TU (the
# test_teaching_cockpit_smoke pattern); heavy deps arrive via sicnu_agent.
add_executable(test_teaching_cockpit_authority_r4
  test_teaching_cockpit_authority_r4.cpp
)
target_link_libraries(test_teaching_cockpit_authority_r4 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
  Sicnu::teaching_admin
  sicnu_agent
  # sicnu_agent.so does not carry its agent_loop dependency on this base
  # (#1335 P0-3); the harness seams reference its types — link directly.
  # Redundant (harmless) once #1335 lands.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
target_include_directories(test_teaching_cockpit_authority_r4 PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(test_teaching_cockpit_authority_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_cockpit_authority_r4)

target_link_libraries(test_teaching_cockpit_authority_r4 PRIVATE
  test_fixture_teaching
)

# hardening/r4-teaching-lab (Track 12) WP-D: teacher-credential fail-closed
# CONSISTENCY across the three harness seams (lab_ask / autonomy_status /
# lab_reference) — Catch2 + sicnu_agent + jsoncpp, the pattern of the
# token-credential suites.
add_executable(test_teaching_credential_paths_r4 test_teaching_credential_paths_r4.cpp)
target_link_libraries(test_teaching_credential_paths_r4 PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent
  # Same agent_loop gap as above (#1335 P0-3) — see the comment there.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Qt6::Core
)
sicnu_link_jsoncpp(test_teaching_credential_paths_r4)
target_include_directories(test_teaching_credential_paths_r4 PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(test_teaching_credential_paths_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_teaching_credential_paths_r4)
# ---------------------------------------------------------------------------
# Track 10 band-aid removed (R5 core/platform): the workflow-durability R4
# whole-archive band-aid that lived here forced sicnu_agent_loop into 22
# workflow lane targets because libsicnu_agent.so did not link its
# VerificationReport seam. #1335 landed that library-level fix, so the
# executables resolve it transitively again and the band-aid is reverted per
# its own REVERT note.
# ---------------------------------------------------------------------------

###############################################################################
# Track R4 (plugin lifecycle & exprs registry rollback)
add_library(broken_plugin MODULE fixtures/broken_plugin/broken_plugin.cpp)
target_include_directories(broken_plugin PRIVATE
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(broken_plugin PRIVATE sicnu_operators sicnu_operators_core jsoncpp)
set_target_properties(broken_plugin PROPERTIES
  LIBRARY_OUTPUT_NAME broken_plugin
  PREFIX "lib"
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/plugin_fixtures/broken_plugin
)

sicnu_add_sdk_test(test_plugin_lifecycle_halffail_r4)
target_link_libraries(test_plugin_lifecycle_halffail_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_lifecycle_halffail_r4 PRIVATE
  SICNU_TEST_BROKEN_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/broken_plugin"
)
# #1186 rule: target-scoped builds must build runtime-loaded fixtures first.
add_dependencies(test_plugin_lifecycle_halffail_r4 broken_plugin)

sicnu_add_sdk_test(test_plugin_lifecycle_unload_order_r4)
target_link_libraries(test_plugin_lifecycle_unload_order_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_lifecycle_unload_order_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_lifecycle_unload_order_r4 hello_plugin)

sicnu_add_sdk_test(test_plugin_host_boundary_r4)
target_link_libraries(test_plugin_host_boundary_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_host_boundary_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_host_boundary_r4 hello_plugin)

sicnu_add_sdk_test(test_plugin_channel_parity_r4)
target_link_libraries(test_plugin_channel_parity_r4 PRIVATE
  sicnu_plugins_hostprocess sicnu_operators_core)
target_compile_definitions(test_plugin_channel_parity_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
  SICNU_TEST_PARITY_WORKER="$<TARGET_FILE:exprs_plugin_host_worker>"
)
add_dependencies(test_plugin_channel_parity_r4 hello_plugin exprs_plugin_host_worker)

sicnu_add_sdk_test(test_plugin_pollution_gate_r4)
target_link_libraries(test_plugin_pollution_gate_r4 PRIVATE sicnu_operators_core)
target_compile_definitions(test_plugin_pollution_gate_r4 PRIVATE
  SICNU_TEST_HELLO_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/hello_plugin"
)
add_dependencies(test_plugin_pollution_gate_r4 hello_plugin)
# === ui-backend-state-parity-r4 (Track 3 R4): parity oracle suites ==========
# Each suite drives the real shell library (#1312 full-shell precedent — no
# embedded TU copies) against landing-policy / mirror contracts. The pairs,
# drift registry and race classes live in
# .planning/ui-backend-state-parity-r4/PARITY_MAP.md.
add_executable(test_parity_async_late_arrival_r4
  test_parity_async_late_arrival_r4.cpp
)
target_link_libraries(test_parity_async_late_arrival_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  # qgis usage requirements must come from a direct link: the shell library's
  # PRIVATE deps propagate symbols only (same reasoning as the full-shell suite).
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_async_late_arrival_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_async_late_arrival_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_async_late_arrival_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_async_late_arrival_r4 TEST_PREFIX test_parity_async_late_arrival_r4:: TIMEOUT 300)

add_executable(test_parity_selection_authority_r4
  test_parity_selection_authority_r4.cpp
)

target_link_libraries(test_parity_selection_authority_r4 PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_parity_selection_authority_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
set_target_properties(test_parity_selection_authority_r4 PROPERTIES AUTOMOC ON)
target_include_directories(test_parity_selection_authority_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_selection_authority_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_selection_authority_r4 TEST_PREFIX test_parity_selection_authority_r4:: TIMEOUT 300)

add_executable(test_parity_state_mirror_r4
  test_parity_state_mirror_r4.cpp
)
target_link_libraries(test_parity_state_mirror_r4 PRIVATE
  Catch2::Catch2WithMain
  test_fixture_dialog
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_jobs
  sicnu_operators
  sicnu_task_center
  sicnu_processing
  sicnu_data
  # guided_workflow_widget.cpp (embedded) uses spatial_tool.h, whose body
  # lives in sicnu_agent (build wiring drift: companion bodies).
  sicnu_agent
)
target_include_directories(test_parity_state_mirror_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_state_mirror_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_state_mirror_r4)
set_target_properties(test_parity_state_mirror_r4 PROPERTIES AUTOMOC ON)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_state_mirror_r4 TEST_PREFIX test_parity_state_mirror_r4:: TIMEOUT 300)

target_link_libraries(test_parity_state_mirror_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_parity_restore_failsafe_r4
  test_parity_restore_failsafe_r4.cpp
)
target_link_libraries(test_parity_restore_failsafe_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_restore_failsafe_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_restore_failsafe_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_restore_failsafe_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_restore_failsafe_r4 TEST_PREFIX test_parity_restore_failsafe_r4:: TIMEOUT 300)

add_executable(test_parity_stress_r4
  test_parity_stress_r4.cpp
)
target_link_libraries(test_parity_stress_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  sicnu_processing
  # PR #1335 (pending): sicnu_agent leaves agent_loop/OpsDriver undefined —
  # resolve them at final link here until the central fix merges.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_parity_stress_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_parity_stress_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_parity_stress_r4)
# TEST_PREFIX (D15): track-gate selection by binary name — every
  # parity case must be selectable by `ctest -R "parity|..."`.
  sicnu_discover_tests(test_parity_stress_r4 TEST_PREFIX test_parity_stress_r4:: TIMEOUT 300)

# Living-documentation gate: PARITY_MAP.md rows must resolve to real oracle
# tags in the parity suites (WP-G). No Qt needed.
add_executable(test_parity_map_gate_r4
  test_parity_map_gate_r4.cpp
)
target_link_libraries(test_parity_map_gate_r4 PRIVATE
  Catch2::Catch2WithMain
)
target_compile_definitions(test_parity_map_gate_r4 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_parity_map_gate_r4 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_parity_map_gate_r4 TEST_PREFIX test_parity_map_gate_r4::)

# ---------------------------------------------------------------------------
# track-16 verify-chain closure (hardening/r4-verify-chain) — new test targets
# Append-only; each block is independent so sibling-track rebase conflicts
# stay line-local.
# ---------------------------------------------------------------------------

# WP-B: dual-locale byte-stability matrix over every chain digest production
# point (verify / grader / preflight / science_context / suitability).
add_executable(test_verify_chain_locale_matrix test_verify_chain_locale_matrix.cpp)
target_link_libraries(test_verify_chain_locale_matrix PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
  sicnu_grader
  sicnu_preflight
  sicnu_faultlab
  Sicnu::ScienceContext
  sicnu_recipes
  Sicnu::ScientificState
  sicnu_suitability
  Qt6::Core
)
sicnu_link_jsoncpp(test_verify_chain_locale_matrix)
target_include_directories(test_verify_chain_locale_matrix PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_verify_chain_locale_matrix TEST_PREFIX "test_verify_chain_locale_matrix::")

# WP-D: preflight <-> science_context invalidation linkage matrix (shared
# authority, fail-closed transitions, no stale facts).
add_executable(test_preflight_authority_invalidation test_preflight_authority_invalidation.cpp)
target_link_libraries(test_preflight_authority_invalidation PRIVATE
  Catch2::Catch2WithMain
  sicnu_preflight
  sicnu_preflight_state_adapter
  sicnu_scientific_state
  Sicnu::ScienceContext
  sicnu_recipes
)
sicnu_link_jsoncpp(test_preflight_authority_invalidation)
target_include_directories(test_preflight_authority_invalidation PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_preflight_authority_invalidation TEST_PREFIX "test_preflight_authority_invalidation::")
# ── Track 2 (R4 Deep, cluster A): teardown lifecycle fixtures (WP-C) ──────
# Every binary here registers the shared ordered-teardown listener
# (tests/support/qt_lifecycle.h) and must survive glibc exit() with no
# std::_Exit defense. TEST_CASE names carry "teardown" for the ctest gate.

add_executable(test_canvas_teardown_r4 test_canvas_teardown_r4.cpp)
target_link_libraries(test_canvas_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_canvas_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
set_target_properties(test_canvas_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_canvas_teardown_r4)

add_executable(test_dual_viewport_teardown_r4 test_dual_viewport_teardown_r4.cpp
   )
target_link_libraries(test_dual_viewport_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_dual_viewport_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_dual_viewport_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_dual_viewport_teardown_r4)

target_link_libraries(test_dual_viewport_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_timeline_scrubber_teardown_r4 test_timeline_scrubber_teardown_r4.cpp
   )
target_link_libraries(test_timeline_scrubber_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_timeline_scrubber_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_timeline_scrubber_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_timeline_scrubber_teardown_r4)

target_link_libraries(test_timeline_scrubber_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_roi_statistics_teardown_r4 test_roi_statistics_teardown_r4.cpp
  ${CMAKE_SOURCE_DIR}/src/processing/algorithms/math_utils.cpp)
target_link_libraries(test_roi_statistics_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_roi_statistics_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_roi_statistics_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_roi_statistics_teardown_r4)

target_link_libraries(test_roi_statistics_teardown_r4 PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_maptool_teardown_r4 test_maptool_teardown_r4.cpp)
target_link_libraries(test_maptool_teardown_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test
  qgis_core qgis_gui
)
target_include_directories(test_maptool_teardown_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR})
set_target_properties(test_maptool_teardown_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_maptool_teardown_r4)

add_executable(test_exit_path_contracts_r4 test_exit_path_contracts_r4.cpp)
target_link_libraries(test_exit_path_contracts_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Test
  sicnu_task_center sicnu_jobs
  qgis_core
)
target_include_directories(test_exit_path_contracts_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
target_compile_definitions(test_exit_path_contracts_r4 PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_exit_path_contracts_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_exit_path_contracts_r4)

add_executable(test_teardown_retirement_gate_r4 test_teardown_retirement_gate_r4.cpp)
target_link_libraries(test_teardown_retirement_gate_r4 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core Qt6::Test
  qgis_core
)
target_include_directories(test_teardown_retirement_gate_r4 PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
target_compile_definitions(test_teardown_retirement_gate_r4 PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_teardown_retirement_gate_r4 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_teardown_retirement_gate_r4)
# ---------------------------------------------------------------------------
# Track 7 R4 (rs-operator-oracles): NoData/mask semantics, tolerance chains,
# determinism digests, preflight refusals, known-answer gap-filling.
# ---------------------------------------------------------------------------
# R4 operator-oracle suites run on the LIGHT lane (Catch2 + Qt6::Core +
# sicnu_operators -> sicnu_processing): they exercise the registry/run seam
# directly and need no qgis_gui chain.
foreach(_r4_test
    test_operator_nodata_semantics
    test_operator_chain_tolerance
    test_operator_determinism_digest
    test_operator_preflight_refusals
    test_known_answer_corpus_r4)
  add_executable(${_r4_test} ${_r4_test}.cpp)
  target_link_libraries(${_r4_test} PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_operators
    sicnu_processing
  )
  target_include_directories(${_r4_test} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  target_compile_definitions(${_r4_test} PRIVATE
    CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
endforeach()
# TEST_PREFIX r4:: lets track gates select the R4 operator-oracle cases
# with `ctest -R "^r4::"` (D15 selection convention).
sicnu_discover_tests(test_operator_nodata_semantics TEST_PREFIX r4:: TIMEOUT 300)
sicnu_discover_tests(test_operator_chain_tolerance TEST_PREFIX r4:: TIMEOUT 300)
sicnu_discover_tests(test_operator_determinism_digest TEST_PREFIX r4:: TIMEOUT 600)
sicnu_discover_tests(test_operator_preflight_refusals TEST_PREFIX r4:: TIMEOUT 300)
sicnu_discover_tests(test_known_answer_corpus_r4 TEST_PREFIX r4:: TIMEOUT 300)

# ---------------------------------------------------------------------------
# Track 02 R5 (rs-gdal-fused-correctness): NoData/lifecycle contract oracles
# for the R5 audit fixes (enhancement windows, warp void contract,
# register/similarity/OBIA per-band sentinels, SAR void declarations).
# Light lane like the r4 suites: registry/run seam, no qgis_gui chain.
# ---------------------------------------------------------------------------
add_executable(test_r5_nodata_contracts test_r5_nodata_contracts.cpp)
target_link_libraries(test_r5_nodata_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  sicnu_processing
  Sicnu::Geospatial
)
target_include_directories(test_r5_nodata_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r5_nodata_contracts PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# TEST_PREFIX r5:: lets track gates select these with `ctest -R "^r5::"`.
sicnu_discover_tests(test_r5_nodata_contracts TEST_PREFIX r5:: TIMEOUT 300)

# Track 17 R4 (WP-D): commands.json schema / entry-floor / EOL gate. Light —
# Catch2 + Qt6::Core only (QJsonDocument); the registry bidirectional diff
# stays in test_help_coverage, the corpus shape gate in test_help_integrity_12.
add_executable(test_help_commands_schema test_help_commands_schema.cpp)
target_link_libraries(test_help_commands_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_help_commands_schema PRIVATE
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_help_commands_schema PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_help_commands_schema PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
# Static registration: 3 fast cases, no need for per-case discovery.
add_test(NAME test_help_commands_schema
  COMMAND test_help_commands_schema
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# Track 17 R4 (WP-F): extraction/no-regression gate. Runs the single-source
# string audit scanner over the frozen Phase 0 file list and asserts the
# frozen baseline (tests/fixtures/i18n_string_baseline.json — the time anchor;
# do not recompute at close): hard classes at 0 steady state, non-UI Chinese
# ceiling, tr()-extraction floor. Selftest-gated scanner (constructive pos/neg).
if(Python_EXECUTABLE)
  add_test(NAME test_i18n_string_audit
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/scripts/audit_i18n_strings.py"
            "--files" "${CMAKE_SOURCE_DIR}/tests/fixtures/i18n_audit_files.txt"
            "--gate" "${CMAKE_SOURCE_DIR}/tests/fixtures/i18n_string_baseline.json"
            "--selftest")
  # X-UI-02 follow-up: no SLOW label — the scan finishes in well under a
  # minute, and the SLOW label is exactly what kept the gate out of CI
  # (ctest -LE SLOW) while caps and hard classes silently rotted. A gate
  # that never runs protects nothing.
  # TIMEOUT stays < 300 so test_buildci_swarm_w6b_55 (minute-scale direct
  # add_test gates need LABELS SLOW) leaves this fast gate in the FAST tier.
  set_tests_properties(test_i18n_string_audit PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  )
endif()

# Track 17 R4 (WP-F guard): the WP-B zh_CN backfill entries live under moc
# short-name contexts, which today's lupdate attributes to namespace-qualified
# names — a sicnu_i18n_update run would -no-obsolete them away silently.
# Pin a representative (context, source, translation) sample. Light target.
add_executable(test_i18n_migrated_translations test_i18n_migrated_translations.cpp)
target_link_libraries(test_i18n_migrated_translations PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_compile_definitions(test_i18n_migrated_translations PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_i18n_migrated_translations PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_i18n_migrated_translations
  COMMAND test_i18n_migrated_translations
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# R5 track 07 (hardening/r5-model-runtime-workers) — REAL worker/pool restart
# recovery oracles for the python worker channel, publish-fence path identity,
# and the provider wire error contract. Append-only block; TEST_PREFIX keeps
# every case selectable by `ctest -R`.
# ---------------------------------------------------------------------------
# POSIX-only: the fake-worker fixture and the recovery oracles drive process
# control directly (unistd.h, pid_t, kill(..., SIGKILL)) — gate them out of
# the Windows lane instead of porting the crash physics.
if(NOT WIN32)
add_executable(sicnu_fake_python_worker
  fixtures/fake_python_worker.cpp
)
target_link_libraries(sicnu_fake_python_worker PRIVATE
  Qt6::Core
  Qt6::Network
)
set_target_properties(sicnu_fake_python_worker PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

qt_add_executable(test_runtime_pool_recovery_r5
  test_runtime_pool_recovery_r5.cpp
)
target_link_libraries(test_runtime_pool_recovery_r5 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  Qt6::Widgets
  sicnu_python_isolated
  sicnu_jobs
  # sicnu_python_isolated references app-side symbols (ProjectContext,
  # JobEngine) that resolve through these targets — same link set every
  # other consumer of the isolated lib uses.
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_runtime_pool_recovery_r5 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_runtime_pool_recovery_r5 PRIVATE
  FAKE_WORKER_BIN="${CMAKE_BINARY_DIR}/sicnu_fake_python_worker"
)
add_dependencies(test_runtime_pool_recovery_r5 sicnu_fake_python_worker)
set_target_properties(test_runtime_pool_recovery_r5 PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_runtime_pool_recovery_r5 TEST_PREFIX "test_runtime_pool_recovery_r5::" TIMEOUT 300 RUN_SERIAL TRUE)
endif()

# R5 track 07: publish-fence path identity + detection-guard occupancy.
sicnu_add_test(test_model_publish_fence_r5 TIMEOUT 180 RUN_SERIAL TRUE TEST_PREFIX "test_model_publish_fence_r5::")
target_link_libraries(test_model_publish_fence_r5 PRIVATE sicnu_operators)
if(TARGET jsoncpp)
  target_link_libraries(test_model_publish_fence_r5 PRIVATE jsoncpp)
endif()

# R6 model-manifest generator parity gate: the committed manifests under
# models/*/model.json must stay byte-identical to scripts/gen_model_library.py
# output (the SPEC is the stale side historically — disk-newer manifests were
# lost to a regenerate once already). Skipped where no interpreter exists.
# Interpreter policy (TEST_INFRA.md #730): use the build-pinned Python_EXECUTABLE,
# NOT a FindPython3 rediscovery. CTestCustom.cmake pins PYTHONHOME/PYTHONPATH to
# the interpreter sicnu_configure_test_harness_env discovered; running a
# different FindPython3 interpreter under that pin fails with
# "AssertionError: SRE module mismatch" (hostedtoolcache python vs system).
if(Python_EXECUTABLE)
  add_test(NAME test_model_library_generator_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_model_library.py --check)
  sicnu_set_test_env(test_model_library_generator_parity)
  # R13-I WP-04 / #1494: orphan-test census gate — every tests/test_*.cpp must
  # be registered in CMake. Static text scan (no build tree needed, so it runs
  # everywhere ctest runs); foreach-computed families resolve through
  # template_registrations() in the script, expanded from live CMake text.
  add_test(NAME test_registration_census
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_test_registration.py
            --tests-dir ${CMAKE_SOURCE_DIR}/tests)
  set_tests_properties(test_registration_census PROPERTIES TIMEOUT 60)
  # #2321 X-UI-01/X-UI-02: icon resource consistency + theme/scaling bypass
  # drift gates. Static text scans — no build tree needed, seconds to run.
  add_test(NAME test_xui01_icons_consistency
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/X-UI-01/check_icons_consistency.py)
  set_tests_properties(test_xui01_icons_consistency PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_xui01_icons_consistency)
  add_test(NAME test_xui02_theme_scaling_bypass
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/X-UI-02/check_theme_scaling_bypass.py)
  set_tests_properties(test_xui02_theme_scaling_bypass PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_xui02_theme_scaling_bypass)
  # #1751: sleep-then-assert ratchet gate — ceiling only goes down, never up.
  # Static text scan (no build tree needed, seconds to run).
  add_test(NAME test_sleep_assert_ratchet
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/test_hygiene/scan_sleep_assert.py
            --root ${CMAKE_SOURCE_DIR}/tests
            --max-sleep-assert 59)
  set_tests_properties(test_sleep_assert_ratchet PROPERTIES TIMEOUT 60)
  sicnu_set_test_env(test_sleep_assert_ratchet)
  sicnu_set_test_env(test_registration_census)
endif()
# ===========================================================================
# Unified Scientific Verifier (RS14-10, ADR 0172)
#
# These lanes link sicnu_verification rather than recompiling the module's
# sources per test. The library is Qt-free and QGIS-free, so unlike most lanes
# in this file these need neither Qt6::Core nor qgis_core -- which is the point
# of the module and worth keeping true by construction.
#
# The suite is split by concern so a failure names a layer:
#   core         the lattice, the closed code table, canonical bytes, digests
#   checks       the seven check families, one TEST_CASE group each
#   provenance   provenance / reproducibility / cross-output, two-level roll-up
#   packs        pack composition: conflicts, overrides, empty compositions
#   render       the teaching and agent renderers
#   drift        the mirrored kFactKeys vocabulary still matches the harness
#   adversarial  the fail-open battery: a Pass must be impossible without evidence
# ===========================================================================

# Explicit target names (not lane suffixes): the build-wiring drift gate
# matches test file stems textually against this file, and a name produced
# only by string interpolation inside the loop is invisible to it — the six
# interpolated lanes were reported "not registered" while being registered.
set( SICNU_VERIFIER_LANE_TARGETS
    test_verifier_core_14
    test_verifier_checks_14
    test_verifier_provenance_14
    test_verifier_packs_14
    test_verifier_render_14
    test_verifier_drift_14
    test_verifier_adversarial_14
)

foreach( LANE_TARGET ${SICNU_VERIFIER_LANE_TARGETS} )
    add_executable( ${LANE_TARGET} ${LANE_TARGET}.cpp )
    target_link_libraries( ${LANE_TARGET} PRIVATE
        Catch2::Catch2WithMain
        sicnu_verification
    )
    target_include_directories( ${LANE_TARGET} PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
        ${CMAKE_SOURCE_DIR}/tests
    )
    # TEST_PREFIX is the repo's D15 convention (see sicnu_discover_tests above):
    # without it, track gating cannot select these cases by binary name --
    # `ctest -R "test_verifier_core_14::"` matches nothing and a gate that
    # selects nothing reports success. Every other lane in this file passes it.
    sicnu_discover_tests( ${LANE_TARGET} TEST_PREFIX "${LANE_TARGET}::" )
endforeach()

# R16-A-T01: #1488/#1447 follow-up hardening lane (canonical budgets, jsoncpp
# untyped-access escapes, digest determinism, locale independence). Source file
# name follows the r16-a convention, so it is registered explicitly beside the
# lane loop rather than by extending SICNU_VERIFIER_LANES (whose entries derive
# the file name from the lane name).
add_executable( test_verifier_r16a_14 test_r16_a_verifier.cpp )
target_link_libraries( test_verifier_r16a_14 PRIVATE
    Catch2::Catch2WithMain
    sicnu_verification
)
target_include_directories( test_verifier_r16a_14 PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
    ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests( test_verifier_r16a_14 TEST_PREFIX "test_verifier_r16a_14::" )

# The drift guard reads src/agent/harness/workflow_ir.cpp at run time and
# compares its kFactKeys table against the mirror in the verifier, so it needs
# to know where the source tree is. CMAKE_SOURCE_DIR is baked in as a define
# because the guard must read the REAL file: the whole point is to notice that
# another file changed, which a fixture could never do.
target_compile_definitions( test_verifier_drift_14 PRIVATE
    "CMAKE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
)

# R14-D (Qt/QGIS workbench hardening): vector-editing honesty + durable writes.
# Recipes mirror test_workbench_full_shell_lifecycle (direct qgis link so the
# shell library's PRIVATE usage requirements reach these TUs; whole-archive
# sicnu_agent_loop per the pending #1335 central fix).
add_executable(test_r14_D_vector_edit_honesty
  test_r14_D_vector_edit_honesty.cpp
)
target_link_libraries(test_r14_D_vector_edit_honesty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r14_D_vector_edit_honesty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r14_D_vector_edit_honesty)
set_target_properties(test_r14_D_vector_edit_honesty PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r14_D_vector_edit_honesty TEST_PREFIX "test_r14_D_vector_edit_honesty::")

add_executable(test_r14_D_durable_writes test_r14_D_durable_writes.cpp)
target_link_libraries(test_r14_D_durable_writes PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r14_D_durable_writes PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/workflow
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r14_D_durable_writes)
set_target_properties(test_r14_D_durable_writes PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r14_D_durable_writes TEST_PREFIX "test_r14_D_durable_writes::")

# ---------------------------------------------------------------------------
# R16-E T09 (hardening/r16-e-t09-help-i18n) — Help knowledge hints + i18n
# consistency lane. Append-only block; every target is light: Catch2 +
# Qt6::Core + Sicnu::help (same link set as test_i18n) so the gates run
# without the GUI shell or the operator runtime.
# ---------------------------------------------------------------------------
# WP1: data/help cross-file audit (unique ids, resolvable references in the
# composed universe, title/summary floor, diagnostics code<->catalog/bridge
# mapping, doc refs).
add_executable(test_r16_E_help_data_integrity test_r16_E_help_data_integrity.cpp)
target_link_libraries(test_r16_E_help_data_integrity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_compile_definitions(test_r16_E_help_data_integrity PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r16_E_help_data_integrity PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_data_integrity
  COMMAND test_r16_E_help_data_integrity
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_data_integrity PROPERTIES TIMEOUT 300 LABELS SLOW)

# WP3: parsing robustness oracles (deep nesting, BOMs, invalid UTF-8, huge
# fields, hostile regex input). The deep-nesting terminology case is RED on
# master (uncaught Json::LogicError) — fixed in this track.
add_executable(test_r16_E_help_parsing_robustness test_r16_E_help_parsing_robustness.cpp)
target_link_libraries(test_r16_E_help_parsing_robustness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_compile_definitions(test_r16_E_help_parsing_robustness PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r16_E_help_parsing_robustness PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_parsing_robustness
  COMMAND test_r16_E_help_parsing_robustness
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_parsing_robustness PROPERTIES TIMEOUT 300 LABELS SLOW)

# WP4: search index performance + scoring determinism oracle (fixed synthetic
# corpus, CJK+EN mixed; generous ceilings, exact measurements printed to
# stderr and recorded in .planning/r16-e-t09/PERFORMANCE.md).
add_executable(test_r16_E_help_search_perf test_r16_E_help_search_perf.cpp)
target_link_libraries(test_r16_E_help_search_perf PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
# Review R1 P0-1: ASan+UBSan (CI tier2, ENABLE_SANITIZERS=ON) slows the
# wall-clock loops ~3.5x (measured 40445 ms vs 11580 ms) — scale the budgets
# the same way instead of letting the tier fail deterministically. The
# determinism and correctness assertions are unscaled on every lane.
if(ENABLE_SANITIZERS)
  target_compile_definitions(test_r16_E_help_search_perf PRIVATE
    SICNU_PERF_QUERY_BUDGET_MS=52000
    SICNU_PERF_TOKENIZE_BUDGET_MS=35000
  )
endif()
set_target_properties(test_r16_E_help_search_perf PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_search_perf
  COMMAND test_r16_E_help_search_perf
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_search_perf PROPERTIES TIMEOUT 600 LABELS SLOW)

# WP5: #1465 terminology dedup regression pins.
add_executable(test_r16_E_help_terminology_regression
  test_r16_E_help_terminology_regression.cpp)
target_link_libraries(test_r16_E_help_terminology_regression PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
set_target_properties(test_r16_E_help_terminology_regression PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
add_test(NAME test_r16_E_help_terminology_regression
  COMMAND test_r16_E_help_terminology_regression
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
set_tests_properties(test_r16_E_help_terminology_regression PROPERTIES TIMEOUT 120)

# WP2: #1489 residual — .ts freshness gate. Re-runs the exact lupdate
# invocation from the sicnu_i18n_update target into a temp file and fails on
# new untranslated messages / unfinished entries beyond the baseline (0).
if(Python_EXECUTABLE)
  add_test(NAME test_r16_E_i18n_translation_freshness
    COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/scripts/check_translation_freshness.py"
            "--repo-root" "${CMAKE_SOURCE_DIR}")
  set_tests_properties(test_r16_E_i18n_translation_freshness PROPERTIES
    TIMEOUT 900
    LABELS SLOW
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
# ── r16-c-t05: student lab session & learning-state hardening (append-only) ─
# New suites for this track register ONLY here (repo issue #1494: orphan
# unregistered tests). Patterns copied from test_lab_runtime (line ~11007)
# and sicnu_add_teaching_test (line ~14273).
add_executable(test_lab_session_store_r16_c_t05 test_lab_session_store_r16_c_t05.cpp)
target_link_libraries(test_lab_session_store_r16_c_t05 PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
target_include_directories(test_lab_session_store_r16_c_t05 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_lab_session_store_r16_c_t05 TEST_PREFIX "test_lab_session_store_r16_c_t05::")
set_target_properties(test_lab_session_store_r16_c_t05 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)


add_executable(test_teaching_restore_r16_c_t05 test_teaching_restore_r16_c_t05.cpp)
target_link_libraries(test_teaching_restore_r16_c_t05 PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching
)
target_include_directories(test_teaching_restore_r16_c_t05 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_teaching_restore_r16_c_t05 TEST_PREFIX "test_teaching_restore_r16_c_t05::")
set_target_properties(test_teaching_restore_r16_c_t05 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# ── R16-C/T06: teacher batch assessment & classroom management hardening ──
# Append-only registration block for this hardening track's new suites; one
# line per work package, added in RED→GREEN order (docs: .planning/r16-c-t06).
sicnu_add_teaching_admin_test(test_teaching_admin_checkpoint_stamp_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_grader_cli_budget_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_rubric_weights_r16_c_t06)
sicnu_add_teaching_admin_test(test_teaching_admin_student_id_authority_r16_c_t06)

# ── R18-E: teaching/verification state truth & evidence feedback loop ──
# Append-only registration block for the R18-E track's suites (docs:
# .planning/r18-e-teaching). Added in RED→GREEN order per work package.
function(sicnu_add_r18_e_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE
    Catch2::Catch2WithMain
    Sicnu::teaching
    sicnu_lab_runtime
  )
  target_include_directories(${NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  set_target_properties(${NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
  )
  sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")
endfunction()
sicnu_add_r18_e_test(test_r18_e_teaching_state)

add_executable(test_r18_e_verifier_rules test_r18_e_verifier_rules.cpp)
target_link_libraries(test_r18_e_verifier_rules PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r18_e_verifier_rules PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_verifier_rules PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_verifier_rules TEST_PREFIX "test_r18_e_verifier_rules::")

sicnu_add_r18_e_test(test_r18_e_recovery)

sicnu_add_experiment_studio_test(test_r18_e_studio_session)

# R18-E E03: CLI batch discovery parity + rubric/grader authority parity.
add_executable(test_r18_e_batch_cli test_r18_e_batch_cli.cpp)
target_link_libraries(test_r18_e_batch_cli PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  sicnu_lab_batch
)
target_include_directories(test_r18_e_batch_cli PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_batch_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_batch_cli TEST_PREFIX "test_r18_e_batch_cli::")

sicnu_add_teaching_admin_test(test_r18_e_rubric_parity)

# R18-E E04/E06: grader AtMost window, faultlab baseline/verifier/identity.
add_executable(test_r18_e_grader_faultlab test_r18_e_grader_faultlab.cpp)
target_link_libraries(test_r18_e_grader_faultlab PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
  sicnu_faultlab
)
target_include_directories(test_r18_e_grader_faultlab PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_grader_faultlab PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r18_e_grader_faultlab TEST_PREFIX "test_r18_e_grader_faultlab::")

# R18-E E07: help severity fail-closed + presenter JSON/astral contracts.
# Same helper/link shape as the r16-E help lane (Qt6::Core + Sicnu::help,
# AUTOMOC ON, embedded help content) — the presenter and content store are
# exercised exactly the way production loads them.
add_executable(test_r18_e_help_contracts test_r18_e_help_contracts.cpp
  ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
)
target_link_libraries(test_r18_e_help_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::help
)
target_include_directories(test_r18_e_help_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r18_e_help_contracts PROPERTIES
  AUTOMOC ON
)
sicnu_discover_tests(test_r18_e_help_contracts TEST_PREFIX "test_r18_e_help_contracts::")

# R18-E E05: sensitivity projection association + replicate-evidence flag.
sicnu_add_experiment_studio_test(test_r18_e_studio_projections)

# R18-E E03: checkpoint TOCTOU degradation + adopted-row visibility.
sicnu_add_teaching_admin_test(test_r18_e_batch_checkpoint)

# R18-E E01: teaching-side completion authority (D1 teaching half).
sicnu_add_r18_e_test(test_r18_e_completion_ledger)

# R18-E E10: the closed feedback loop (artifact → verdict → restart → ledger
# → re-submission downgrade → re-validation) on the light closure.
sicnu_add_r18_e_test(test_r18_e_golden_loop)
# ── R19-02: Pi/MCP harness, workflow and plugin contract closure ──
# Append-only registration block for this track's new suites (docs:
# .planning/r19-02). One line per work package, added in RED→GREEN order.
add_executable(test_r19_02_workflow_cancel_order test_r19_02_workflow_cancel_order.cpp)
target_link_libraries(test_r19_02_workflow_cancel_order PRIVATE
    Catch2::Catch2WithMain
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_operators
    sicnu_processing
    sicnu_task_center
    sicnu_jobs
    Sicnu::data
    Qt6::Core
    qgis_core
    GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r19_02_workflow_cancel_order PRIVATE jsoncpp)
endif()
target_include_directories(test_r19_02_workflow_cancel_order PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_r19_02_workflow_cancel_order)

# --- R20-05 (zcode-r20-05) restored merge-loss tests (merge c8f5e0805422) ---
# Append-only registration; see tests/test_r15_E_teaching_stats_honesty.cpp
# and tests/test_r15_E_batch_refusal_accounting.cpp headers for provenance.
sicnu_add_teaching_test(test_r15_E_teaching_stats_honesty)
sicnu_add_teaching_admin_test(test_r15_E_batch_refusal_accounting)
# --- end R20-05 restored registrations ---

# --- R21-E (zcode-r21-E): verifier evidence + faultlab verifier wiring ---
# W1 (#1601): the ADR 0172 authority reaches the production grade report.
sicnu_add_test(test_r21_e_verifier_evidence TIMEOUT 300)
sicnu_link_jsoncpp(test_r21_e_verifier_evidence)
target_link_libraries(test_r21_e_verifier_evidence PRIVATE sicnu_agent)

# W2 (#1613): the schema-documented expected.verifier becomes a loadable,
# enforced contract (loader acceptance + typed refusals; runner folding tests
# join with the W2 runner change).
add_executable(test_r21_e_faultlab_verifier test_r21_e_faultlab_verifier.cpp)
target_link_libraries(test_r21_e_faultlab_verifier PRIVATE
  Catch2::Catch2WithMain
  sicnu_faultlab
  Qt6::Core # QTemporaryDir blocker fixture for the aborted-run case
)
sicnu_discover_tests(test_r21_e_faultlab_verifier)
# --- end R21-E registrations ---

# R21-E W5 (O-E2): course-scale batch invariants with time/RSS evidence.
sicnu_add_test(test_r21_e_batch_stress TIMEOUT 600)
sicnu_link_jsoncpp(test_r21_e_batch_stress)
target_link_libraries(test_r21_e_batch_stress PRIVATE sicnu_lab_batch)

# R21-E W2 (#1613): the PRODUCTION verifier hook end-to-end through the
# studio composition layer (rules really run over the faulted artifact).
sicnu_add_test(test_r21_e_studio_verifier_hook TIMEOUT 300)
sicnu_link_jsoncpp(test_r21_e_studio_verifier_hook)
target_link_libraries(test_r21_e_studio_verifier_hook PRIVATE Sicnu::experiment_studio_live)

# --- R21-B track (append-only block) -----------------------------------------
sicnu_add_test(test_r21_b_end_to_end TIMEOUT 300)
target_link_libraries(test_r21_b_end_to_end PRIVATE
    Sicnu::experiment Sicnu::dataset Sicnu::data SQLite::SQLite3)

# --- R22-05 (r22-workbench) async runner lifecycle contract (#1695 item 1) ---
# Append-only registration. The runner implementations are compiled directly
# into the test (deprecated legacy types not built into any library), mirroring
# test_async_algorithm_runner / test_ui_task_center_contract.
add_executable(test_r22_workbench_async_runner
  test_r22_workbench_async_runner.cpp
)
target_link_libraries(test_r22_workbench_async_runner PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  sicnu_jobs
  sicnu_task_center
)
target_include_directories(test_r22_workbench_async_runner PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r22_workbench_async_runner PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r22_workbench_async_runner)
target_link_libraries(test_r22_workbench_async_runner PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r22_workbench_async_runner PRIVATE
  test_fixture_dialog_forms
)
# --- end R22-05 registration ---

# --- R22-05 (r22-workbench) W2/W3/W4/W5 + source contracts -------------------
# Append-only registrations. W3/W4 drive ActiveViewHost + LayerTreeMenuProvider
# against a real QgisDisplayManager fixture (mirrors test_qgis_display_manager).
qt_add_executable(test_r22_workbench_view_tree
  test_r22_workbench_view_tree.cpp
)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r22_workbench_view_tree PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  GDAL::GDAL
)
target_include_directories(test_r22_workbench_view_tree PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_workbench_view_tree)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r22_workbench_view_tree PRIVATE
  test_fixture_layer_tree_menu
)
# W2: temporal dialog parameter-page routing (Temporal Intelligence 11.0 gap).
# NO_DEFAULT_MAIN: the test file carries its own QgsApplication-aware main.
sicnu_add_dialog_test(test_r22_workbench_temporal_pages NO_DEFAULT_MAIN
  EXTRA_LIBS Sicnu::qgis_display GDAL::GDAL
)
target_link_libraries(test_r22_workbench_temporal_pages PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)


# W5: log panel typed-tag filter (shares the QgsApplication-aware main).
add_executable(test_r22_workbench_log_tagfilter
  test_r22_workbench_log_tagfilter.cpp
  ${CMAKE_SOURCE_DIR}/tests/test_log_panel_main.cpp
)
# Embeds rs_empty_state_widget.cpp (its header has Q_OBJECT and the TU emits
# actionClicked). qt_standard_project_setup already turns AUTOMOC ON by
# default; state it explicitly so the build-wiring drift gate's per-target
# model (set_target_properties AUTOMOC ON) sees the moc output provider.
set_target_properties(test_r22_workbench_log_tagfilter PROPERTIES AUTOMOC ON)
target_link_libraries(test_r22_workbench_log_tagfilter PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
)
target_include_directories(test_r22_workbench_log_tagfilter PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_workbench_log_tagfilter)

target_link_libraries(test_r22_workbench_log_tagfilter PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# W4/W6/W7/W8/W9/extras: source-level UI contracts (readSource pattern).
add_executable(test_r22_workbench_ui_contract
  test_r22_workbench_ui_contract.cpp
)
target_link_libraries(test_r22_workbench_ui_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r22_workbench_ui_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r22_workbench_ui_contract PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r22_workbench_ui_contract)
# --- end R22-05 registrations ---

# --- R22-01 science track (r22-science): append-only registration ---
# Numerical-correctness anchors for #1707 (distance transform) and #1684
# (accumulator stats), portable-random golden sequences for #1685, and
# resampler footprint semantics for #1686.
qt_add_executable(test_r22_science_numerics test_r22_science_numerics.cpp)
target_link_libraries(test_r22_science_numerics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_numerics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_numerics)

qt_add_executable(test_r22_science_random test_r22_science_random.cpp)
target_link_libraries(test_r22_science_random PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_random PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_random)

qt_add_executable(test_r22_science_resampler test_r22_science_resampler.cpp)
target_link_libraries(test_r22_science_resampler PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r22_science_resampler PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_science_resampler)
# --- end R22-01 science track registrations ---

# --- R22-06 teaching track (r22-teaching): batch regrade identity + guard ---
# Append-only registration block; docs: .planning/r22-teaching.
sicnu_add_teaching_admin_test(test_r22_teaching_batch_regrade)

# R33-T04: batch resume progress monotonicity (WP15/#1953)
sicnu_add_teaching_admin_test(test_r33_t04_batch_progress TEST_PREFIX "test_r33_t04_batch_progress::")

# R33-T04: sidecar stem naming authority (WP03/#2124)
sicnu_add_test(test_r33_t04_sidecar_naming TEST_PREFIX "test_r33_t04_sidecar_naming::" TIMEOUT 120)
target_link_libraries(test_r33_t04_sidecar_naming PRIVATE sicnu_workflow)

add_executable(test_r22_teaching_guard_hygiene test_r22_teaching_guard_hygiene.cpp)
target_link_libraries(test_r22_teaching_guard_hygiene PRIVATE
  Catch2::Catch2WithMain
  Sicnu::teaching_admin
  sicnu_lab_runtime
)
target_include_directories(test_r22_teaching_guard_hygiene PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
set_target_properties(test_r22_teaching_guard_hygiene PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r22_teaching_guard_hygiene)
# --- end R22-06 registrations ---

# ── R22-02 (r22-data): data-access security, remote COG cache identity,
# atomic publish consistency and dataset provenance closure (#1679/#1700/
# #1701/#1680/#1702/#1703). Append-only registration block for this track;
# docs: .planning/r22-data. ──
sicnu_add_test(test_r22_data_security_consistency TIMEOUT 300)
target_link_libraries(test_r22_data_security_consistency PRIVATE
    Sicnu::Geospatial
    Sicnu::dataset
    Sicnu::data
    SQLite::SQLite3
)
# ── end R22-02 registrations ──

# ── R22-07 (r22-infra): build/install/test-credibility hardening ──
# Append-only registration block for this track's suites (docs:
# .planning/r22-infra). #1697: pins build_offline_bundle.sh's --version
# guard (traversal battery + legal/space/symlink/incremental legs). Pure
# POSIX shell invoked through the interpreter (repo precedent for script
# tests; no exec-bit dependency), POSIX-only hosts only — the Windows twin
# (.cmd) is smoke-checked in the tier3 CI job instead.
if(UNIX)
  add_test(NAME test_r22_infra_bundle_guard
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_r22_infra_bundle_guard.sh" --repo-root "${CMAKE_SOURCE_DIR}")
  set_tests_properties(test_r22_infra_bundle_guard PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()

# Build two tiny linked libraries in the same nested layout as project DSOs.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_test(NAME test_offline_bundle_libraries
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_offline_bundle_libraries.sh")
  set_tests_properties(test_offline_bundle_libraries PROPERTIES
    TIMEOUT 180 RUN_SERIAL TRUE LABELS FAST)
endif()

# Verify CPack on a small install tree without rebuilding the desktop app.
add_test(NAME test_release_packaging
  COMMAND "${CMAKE_COMMAND}"
    "-DPACKAGE_MODULE=${CMAKE_SOURCE_DIR}/cmake/Bundle.cmake"
    "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/release-package-probe"
    -P "${CMAKE_SOURCE_DIR}/tests/cmake/test_release_packaging.cmake")
set_tests_properties(test_release_packaging PROPERTIES
  TIMEOUT 60 RUN_SERIAL TRUE LABELS FAST)

# local-gate-green-202612 WP A: exit-code semantics self-test for
# scripts/local-gate.sh (pass / failure / tool-missing not-executed /
# empty selection, plus the lifecycle skip-vs-fail accounting). Sandbox
# copies + --skip isolation; the only real-repo invocations are ctest -N
# registry queries and an lupdate-less checker call — nothing builds.
# TIMEOUT 600 is minute-scale, so the tier is SLOW (the w6b_55 rule:
# every direct add_test with TIMEOUT in [300, 900] carries an explicit
# slow label; the fast suite selects with -LE SLOW|LONG_RUN|tier=platform).
if(UNIX)
  add_test(NAME test_local_gate_semantics
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_local_gate_semantics.sh")
  set_tests_properties(test_local_gate_semantics PROPERTIES
    TIMEOUT 600
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    LABELS SLOW)
endif()

# GOAL-02 I1 (#3002 §6): PRE_TEST discovery writes the shared per-binary
# registries inside every ctest process; concurrent ctests on one tree raced
# writers/readers and burned two full-suite baselines. SicnuCatchAddTests now
# serializes generation behind a lock and publishes atomically; this harness
# takes a serial baseline, then races two full `ctest -N` processes for 20
# rounds and requires both lists to equal that baseline byte for byte.
# SLOW tier: it must never overlap another ctest on the same build tree
# (single-ctest rule), and it performs 21 full discovery passes — its TIMEOUT
# is budgeted for a fully built tree.
if(UNIX)
  add_test(NAME test_catch_discovery_concurrency
    COMMAND bash "${CMAKE_SOURCE_DIR}/tests/test_catch_discovery_concurrency.sh" "${CMAKE_BINARY_DIR}")
  set_tests_properties(test_catch_discovery_concurrency PROPERTIES
    TIMEOUT 14400
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    LABELS SLOW)
endif()

# --- R22-04 (r22-agent, #1704): GDAL driver-prefix connection strings vs the
# workspace sandbox. Light binary: the containment policy is header-only, so
# Catch2 + Qt Core suffice (no qgis/GDAL chain) — mirrors the CLI pipeline
# runner's use of the same header.
qt_add_executable(test_r22_agent_containment test_r22_agent_containment.cpp)
target_link_libraries(test_r22_agent_containment PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r22_agent_containment PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_containment)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1690): env-key splice validation + manifest-time
# env-name charset gate. Light SDK binary (Catch2 + sicnu_sdk).
sicnu_add_sdk_test(test_r22_agent_env_keys)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1692): oversized IPC response lines must fail their
# pending request immediately instead of hanging to the caller timeout.
# Own main (QCoreApplication + Catch::Session), same link set as the python
# channel tests (test_runtime_python_channel_r4).
qt_add_executable(test_r22_agent_ipc test_r22_agent_ipc.cpp)
target_link_libraries(test_r22_agent_ipc PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Network
  sicnu_python_isolated
  sicnu_jobs
  sicnu_qgis_display
  sicnu_processing
  sicnu_operators
  qgis_core
)
target_include_directories(test_r22_agent_ipc PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_ipc)
# R1-F6 note: test_r22_agent_ghost_algo spawns the REAL worker daemon
# (subprocess python via PythonWorkerProcessPool) and needs a python with
# numpy — set SICNU_PYTHON_EXECUTABLE when the system python lacks it.
# test_r22_agent_ipc drives PythonIpcServer through an in-process fake
# QLocalSocket worker (no daemon). Neither uses the embedded interpreter, so
# both stay outside the if(SICNU_EMBED_PYTHON) gate; on a lane without any
# numpy-capable python, expect ghost_algo to fail on daemon startup rather
# than be skipped.
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1705): bounded JobEngine log retention. Same link
# shape as test_job_engine (jobs + operators registry chain).
add_executable(test_r22_agent_job_logs test_r22_agent_job_logs.cpp)
target_link_libraries(test_r22_agent_job_logs PRIVATE Catch2::Catch2WithMain sicnu_jobs)
if(TARGET sicnu_operators)
  target_link_libraries(test_r22_agent_job_logs PRIVATE sicnu_operators)
endif()
target_include_directories(test_r22_agent_job_logs PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_r22_agent_job_logs)
# --- end R22-04 registration ---

# --- R22-04 (r22-agent, #1691): timed-out plugin loads must revoke their
# py: registrations. Spawns the real worker daemon (RUN_SERIAL, mirrors
# test_python_plugin_host).
qt_add_executable(test_r22_agent_ghost_algo test_r22_agent_ghost_algo.cpp)
target_link_libraries(test_r22_agent_ghost_algo PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_python_isolated
  Sicnu::qgis_display
  sicnu_processing
  sicnu_operators
  Sicnu::data
  qgis_core
  GDAL::GDAL
)
target_include_directories(test_r22_agent_ghost_algo PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/python/isolated
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r22_agent_ghost_algo RUN_SERIAL TRUE)
# --- end R22-04 registration ---

# --- r23-C (C05): TaskCenter cumulative/delta absolute-index-space contract
# (R22-agent REVIEW_R2 R2-F3/R2-F6 closure). Same link shape as
# test_task_center (TaskCenter + JobEngine + operator context).
sicnu_add_test(test_r23_c_task_center_log_spaces)
# --- end r23-C registration ---

# --- r23-C (C10): gradebook pair publish atomicity (#1695-17e) ---
sicnu_add_teaching_admin_test(test_r23_c_teaching_pair_publish)
# --- end r23-C registration ---
# --- R23-D (r23-d, CT-6 closure): the repo-documented lab-1 student flow
# (foundry scene -> rs:spectral_index -> grade) regression. Links the
# in-process foundry + the production spectral-index core + the teaching
# grader (OutputVerifier). Rules authority: data/labs/grading/ndvi_landsat.
# rules.json (foundry-calibrated) alongside the untouched fixture authority
# ndvi_basics.rules.json.
qt_add_executable(test_r23_d_ct6_lab_flow test_r23_d_ct6_lab_flow.cpp)
target_link_libraries(test_r23_d_ct6_lab_flow PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  GDAL::GDAL
  sicnu_agent
  sicnu_operators
  sicnu_sample_foundry
)
sicnu_link_jsoncpp(test_r23_d_ct6_lab_flow)
target_include_directories(test_r23_d_ct6_lab_flow PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tools
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r23_d_ct6_lab_flow PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r23_d_ct6_lab_flow TEST_PREFIX test_r23_d_ct6_lab_flow:: TIMEOUT 300)
# --- end R23-D registration ---

# --- R23-D (r23-d, hardening pair): src/lab fail-closed contracts —
# session-store depth bombs degrade to the typed lab.session.corrupt refusal
# (jsoncpp's stackLimit contract is an exception), and expected_numeric
# bounds must be finite (jsoncpp maps 1e999 literals to ±inf).
add_executable(test_r23_d_lab_hardening test_r23_d_lab_hardening.cpp)
target_link_libraries(test_r23_d_lab_hardening PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
target_include_directories(test_r23_d_lab_hardening PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r23_d_lab_hardening TEST_PREFIX test_r23_d_lab_hardening::)
# --- end R23-D hardening registration ---
# --- R23-E WP2: optional Python worker compat-layer regression guards
# (#1608/#1609 + daemon typed-error contracts). Pure-python unittest that
# spawns the REAL worker daemon over a private unix socket; skips loudly on
# hosts without numpy or AF_UNIX (the daemon is POSIX-only by design).
if(Python_EXECUTABLE)
  add_test(NAME r23_e_python_worker_typed
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r23_e_python_worker_typed.py)
  set_tests_properties(r23_e_python_worker_typed PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r23_e_python_worker_typed)
endif()
# --- end R23-E WP2 registration ---

# --- R23-E WP3: merge-integrity gate — registration subset vs origin/master,
# conflict markers in the shared merge surface, duplicate test registrations
# (the #1715-class pre-push defense; static fallback when refs are missing).
if(Python_EXECUTABLE)
  add_test(NAME r23_e_merge_registration_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_merge_registration_integrity.py
            --repo-root ${CMAKE_SOURCE_DIR} --base origin/master --head HEAD --require-refs
            --allow-removed cli_outputs_crypto_shim)
  set_tests_properties(r23_e_merge_registration_integrity PROPERTIES TIMEOUT 120)
  sicnu_set_test_env(r23_e_merge_registration_integrity)
endif()
# --- end R23-E WP3 registration ---

# --- R23-E registration (r23-e-platform-plugin-release): typed-contract
# regression guards for the #1662 sweep fixes (#1551/#1592) — hostile-typed
# plugin.load/execution frames must be refused typed by the REAL
# out-of-process worker, which must survive them (no std::terminate, no
# unanswered-request timeout, no burned restart).
sicnu_add_sdk_test(test_r23_e_plugin_typed_gates TEST_PREFIX "test_r23_e_plugin_typed_gates::")
target_link_libraries(test_r23_e_plugin_typed_gates PRIVATE sicnu_plugins_hostprocess)
target_compile_definitions(test_r23_e_plugin_typed_gates PRIVATE
  SICNU_TEST_ISOLATION_PLUGIN_DIR="${CMAKE_BINARY_DIR}/plugin_fixtures/isolation_plugin"
  SICNU_TEST_PLUGIN_HOST_WORKER="$<TARGET_FILE:exprs_plugin_host_worker>"
)
add_dependencies(test_r23_e_plugin_typed_gates isolation_plugin exprs_plugin_host_worker)
# --- end R23-E registration ---

# --- swarm-review 2026-11-04 SDK-series registration (SWARM_REVIEW.md
# SDK-1/SDK-2/SDK-3): an out-of-int-domain manifest_version must be refused
# TYPED (never a Json::LogicError escaping discovery/startup), a forged
# host-process registration report must fail the load typed (never kill the
# host through the isolation boundary), and a SIGCHLD=SIG_IGN embedder must
# never see a failed external tool reported as exit code 0. The SDK-2 cases
# drive a python3 forged worker written into a scratch dir at run time (the
# REAL worker never forges its own report), so they SKIP on lanes without
# python3 rather than pass vacuously.
sicnu_add_sdk_test(test_swarm_fix_sdk TEST_PREFIX "test_swarm_fix_sdk::")
target_link_libraries(test_swarm_fix_sdk PRIVATE sicnu_plugins_hostprocess)
# --- end swarm-review SDK-series registration ---

# --- R23-E WP5: native terminal lifecycle contract (#1618 guard) — Linux
# only (QgsLinuxNative compiles nowhere else). Probe terminals on PATH
# record argv + cwd; startDetached is async, hence RUN_SERIAL.
if(UNIX AND NOT APPLE)
  qt_add_executable(test_r23_e_native_terminal test_r23_e_native_terminal.cpp)
  target_link_libraries(test_r23_e_native_terminal PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    qgis_native
  )
  target_include_directories(test_r23_e_native_terminal PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r23_e_native_terminal RUN_SERIAL TRUE
    TEST_PREFIX "test_r23_e_native_terminal::")
endif()
# --- end R23-E WP5 registration ---

# BEGIN R24-C (agent/r24_c-20261027T022556Z): harness/workbench closed-loop
# WP1 — workspace-state contract projects the live ChartRegistry (stable
# entity ids, bounded 25) instead of a hardcoded empty "charts" array.
qt_add_executable(test_r24_c_workspace_charts
  test_r24_c_workspace_charts.cpp
)
target_link_libraries(test_r24_c_workspace_charts PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_data
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_r24_c_workspace_charts PRIVATE jsoncpp)
endif()
target_include_directories(test_r24_c_workspace_charts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_c_workspace_charts TEST_PREFIX "test_r24_c_workspace_charts::")
# END R24-C

# ===========================================================================
# BEGIN R24-B (r24_b data/model/experiment track) — append-only block.
# Every target in this block is prefixed test_r24_b_ and registered with an
# explicit TEST_PREFIX so ctest -R 'r24_b' selects the whole track.
# ===========================================================================

# --- R24-B WP-B6 (P1): detection lane must not feed declared NoData
# sentinels raw (raster-lane parity: sentinel → NaN → 0). ---
sicnu_add_test(test_r24_b_detection_nodata TIMEOUT 300 TEST_PREFIX "r24_b_detection_nodata::")
target_link_libraries(test_r24_b_detection_nodata PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_detection_nodata)
target_include_directories(test_r24_b_detection_nodata PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B detection-nodata registration ---

# --- R24-B WP-B3 (P1): dataset store draft gates run inside the write
# transaction (#811 playbook extended to samples/annotations/stage/commit/
# addSourceAssetsToDraft). Barrier racer over two connections on one file. ---
sicnu_add_test(test_r24_b_dataset_txn_gate TIMEOUT 300 TEST_PREFIX "r24_b_dataset_txn_gate::")
target_link_libraries(test_r24_b_dataset_txn_gate PRIVATE
    Catch2::Catch2WithMain
    Sicnu::dataset
    Sicnu::data
    Qt6::Core
    SQLite::SQLite3
)
target_include_directories(test_r24_b_dataset_txn_gate PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B dataset-txn-gate registration ---

# --- R24-B WP-B7/B8 (#1581 residual): direction-preserving lineage slice
# export + import re-attachment (run-id rewrite, legacy compat, hostile
# items, dataset-side edges). ---
sicnu_add_test(test_r24_b_lineage_reattach TIMEOUT 300 TEST_PREFIX "r24_b_lineage_reattach::")
target_link_libraries(test_r24_b_lineage_reattach PRIVATE
    Sicnu::experiment
    Sicnu::dataset
    SQLite::SQLite3
)
target_include_directories(test_r24_b_lineage_reattach PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B lineage-reattach registration ---

# --- R24-B WP-B5: eo_preflight honesty (window-without-roles advisory,
# WAVELENGTH_UNITS normalization) + detection-lane NoData parity is in
# test_r24_b_detection_nodata. ---
sicnu_add_test(test_r24_b_eo_preflight TIMEOUT 300 TEST_PREFIX "r24_b_eo_preflight::")
target_link_libraries(test_r24_b_eo_preflight PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_eo_preflight)
target_include_directories(test_r24_b_eo_preflight PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B1 (GAP-G1): literal-'%' filename resolution positives. ---
sicnu_add_test(test_r24_b_uri_percent TIMEOUT 120 TEST_PREFIX "r24_b_uri_percent::")
target_link_libraries(test_r24_b_uri_percent PRIVATE
    Catch2::Catch2WithMain
    Sicnu::Geospatial
)
target_include_directories(test_r24_b_uri_percent PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r24_b_uri_percent PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

# --- R24-B WP-B7: publish occupancy (cross-process QLockFile fence),
# unique stage paths + age-gated sweep, stage cleanup on fence refusal. ---
sicnu_add_test(test_r24_b_publish_fence TIMEOUT 300 TEST_PREFIX "r24_b_publish_fence::")
target_link_libraries(test_r24_b_publish_fence PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    sicnu_processing
    sicnu_operators
)
target_include_directories(test_r24_b_publish_fence PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B4: leakage grid bucket-cast guard + open() schema-gate
# tri-state. ---
sicnu_add_test(test_r24_b_leakage_bucket TIMEOUT 300 TEST_PREFIX "r24_b_leakage_bucket::")
target_link_libraries(test_r24_b_leakage_bucket PRIVATE
    Catch2::Catch2WithMain
    Sicnu::dataset
    Sicnu::data
    Qt6::Core
    SQLite::SQLite3
)
target_include_directories(test_r24_b_leakage_bucket PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)

# --- R24-B WP-B6 (oracle O-B3): tile-size / feather / re-run invariance
# oracles for the raster classification lane. ---
sicnu_add_test(test_r24_b_metamorphic TIMEOUT 600 TEST_PREFIX "r24_b_metamorphic::")
target_link_libraries(test_r24_b_metamorphic PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r24_b_metamorphic)
target_include_directories(test_r24_b_metamorphic PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
)
# --- end R24-B block tail ---

# --- BEGIN R24-A (zcode-r24-A-science) registration ---
# R24-A science track: #1687 nodata/negative-reflectance semantics for the
# shared normalized-difference kernel family.
qt_add_executable(test_r24_a_nodata_semantics test_r24_a_nodata_semantics.cpp)
target_link_libraries(test_r24_a_nodata_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_nodata_semantics)
target_include_directories(test_r24_a_nodata_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_nodata_semantics)

# R24-A WP-A2: Whittaker n==3/n==4 golden pins (audit mis-flag disproven;
# the pins document the verified-correct aliased-diagonal values).
qt_add_executable(test_r24_a_temporal_pins test_r24_a_temporal_pins.cpp)
target_link_libraries(test_r24_a_temporal_pins PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_temporal_pins PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_temporal_pins)

# R24-A WP-A4: viewshed ring bucketing vs cell size (sub-metre + degree grids).
qt_add_executable(test_r24_a_terrain_viewshed test_r24_a_terrain_viewshed.cpp)
target_link_libraries(test_r24_a_terrain_viewshed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_terrain_viewshed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_terrain_viewshed)

# R24-A WP-A4: D8 chain resolves filled flats (crater oracle, operator E2E).
qt_add_executable(test_r24_a_terrain_flow_flats test_r24_a_terrain_flow_flats.cpp)
target_link_libraries(test_r24_a_terrain_flow_flats PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_terrain_flow_flats)
target_include_directories(test_r24_a_terrain_flow_flats PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_terrain_flow_flats)

# R24-A WP-A2: rs:temporal_phenology_multi duplicate-instant typed guard.
qt_add_executable(test_r24_a_temporal_guards test_r24_a_temporal_guards.cpp)
target_link_libraries(test_r24_a_temporal_guards PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_temporal_guards)
target_include_directories(test_r24_a_temporal_guards PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_temporal_guards)

# R24-A WP-A3: SAR terrain flatten/correction incidence-angle domain gate.
qt_add_executable(test_r24_a_sar_incidence test_r24_a_sar_incidence.cpp)
target_link_libraries(test_r24_a_sar_incidence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_sar_incidence)
target_include_directories(test_r24_a_sar_incidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_sar_incidence)

# R24-A WP-A7: help-catalog key <-> registered-name drift gate (#1646-5
# second half: the rot guard the issue asked for).
qt_add_executable(test_r24_a_help_drift test_r24_a_help_drift.cpp)
target_link_libraries(test_r24_a_help_drift PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
)
target_include_directories(test_r24_a_help_drift PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_help_drift)

# R24-A WP-A8: temporal-chain E2E (dated stack -> rs:temporal_smooth ->
# reopenable stacked raster; reproducibility oracle).
qt_add_executable(test_r24_a_e2e_temporal test_r24_a_e2e_temporal.cpp)
target_link_libraries(test_r24_a_e2e_temporal PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r24_a_e2e_temporal)
target_include_directories(test_r24_a_e2e_temporal PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_e2e_temporal)

# R24-A WP-A6: performance evidence harness (timings printed, no gate).
qt_add_executable(test_r24_a_perf_viewshed test_r24_a_perf_viewshed.cpp)
target_link_libraries(test_r24_a_perf_viewshed PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
)
target_include_directories(test_r24_a_perf_viewshed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r24_a_perf_viewshed)
# --- END R24-A registration ---

# ── R23-B (zcode r23-b) registration blocks (union-merged with r23-D/E and r24_a) ──
# ── R23-B (zcode r23-b) registration blocks (union-merged with r23-D/E) ──
# ── R23-B (zcode r23-b): provider TU stub-compile gate (#1576/#1577) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# The optional TensorRT/OpenVINO provider TUs compile nowhere by default
# (both options default OFF in every lane), so union-merge code loss in them
# ships silently — this happened in 9988aa15a9 (dangling selectDevice()
# call, undeclared m_artifactPath, const method locking a non-mutable
# mutex). Gate: -fsyntax-only both TUs against tests/fixtures/provider_stubs.
if(UNIX AND OpenCV_FOUND)
  get_target_property(_r23b_qt_core_incs Qt6::Core INTERFACE_INCLUDE_DIRECTORIES)
  # This standalone syntax check does not inherit the production target's
  # transitive jsoncpp include path (e.g. /usr/include/jsoncpp on Ubuntu).
  find_path(_r23b_jsoncpp_include json/json.h HINTS ${JSONCPP_INCLUDE_DIRS} PATH_SUFFIXES jsoncpp REQUIRED)
  set(_r23b_stub_inc_args)
  foreach(_r23b_dir IN ITEMS ${OpenCV_INCLUDE_DIRS} ${_r23b_qt_core_incs} ${_r23b_jsoncpp_include})
    if(_r23b_dir AND NOT _r23b_dir MATCHES "\\$<" AND EXISTS "${_r23b_dir}")
      list(APPEND _r23b_stub_inc_args -I "${_r23b_dir}")
    endif()
  endforeach()
  add_test(NAME test_r23_b_provider_stub_compile
    COMMAND sh "${CMAKE_SOURCE_DIR}/tests/test_r23_b_provider_stub_compile.sh"
            --repo-root "${CMAKE_SOURCE_DIR}"
            --cxx "${CMAKE_CXX_COMPILER}"
            ${_r23b_stub_inc_args})
  set_tests_properties(test_r23_b_provider_stub_compile PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
endif()
# --- end R23-B provider stub-compile registration ---

# ── R23-B: derived output.format head-role/confidence gate (B5 residual) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# Preflight refusal suite for the derived collapse consuming a typed head
# whose role/confidence contract it violates; same link surface as
# test_model_runtime (engine + registry live in sicnu_operators).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r23_b_derived_output_roles test_r23_b_derived_output_roles.cpp)
    target_link_libraries(test_r23_b_derived_output_roles PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r23_b_derived_output_roles)
    target_include_directories(test_r23_b_derived_output_roles PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r23_b_derived_output_roles TEST_PREFIX test_r23_b_derived_output_roles::)
endif()
# --- end R23-B derived-output-roles registration ---

# ── R23-B: run+metric single-transaction oracle (risk A5 closure) ──
# Append-only registration block for this track (docs: .planning/zcode-r23-B).
# Atomicity of upsertRunWithMetric under injected run-write failure, conflict/
# mismatch refusals, and the pre-fix crash-window A/B (forked child, UNIX
# only). Same light link surface as test_experiment_consistency_r4.
qt_add_executable(test_r23_b_run_metric_transaction test_r23_b_run_metric_transaction.cpp)
target_link_libraries(test_r23_b_run_metric_transaction PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r23_b_run_metric_transaction PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r23_b_run_metric_transaction TEST_PREFIX test_r23_b_run_metric_transaction:: TIMEOUT 180)
# --- end R23-B run-metric-transaction registration ---

# BEGIN R25-B (r25-B data/model/experiment track) — append-only block.
# --- R25-B feature 1: import preflight explanation report --------------------
qt_add_executable(test_r25_b_import_preflight test_r25_b_import_preflight.cpp)
target_link_libraries(test_r25_b_import_preflight PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r25_b_import_preflight PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_b_import_preflight TEST_PREFIX test_r25_b_import_preflight::)
# --- end R25-B import-preflight registration ---
# --- R25-B feature 2: explainable inference plan + quality summary -----------
# OpenCV-gated (same condition as src/operators compiles the runtime TUs and
# the test_model_runtime precedent): the plan/engine headers pull opencv2.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
sicnu_add_test(test_r25_b_inference_plan TIMEOUT 300 TEST_PREFIX "test_r25_b_inference_plan::")
target_link_libraries(test_r25_b_inference_plan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r25_b_inference_plan)
target_include_directories(test_r25_b_inference_plan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
endif()
# --- end R25-B inference-plan registration ---
# --- R25-B feature 3: typed replay deviation entries (schema v2) ------------
sicnu_add_test(test_r25_b_replay_deviation_v2 TEST_PREFIX "test_r25_b_replay_deviation_v2::" TIMEOUT 300)
target_link_libraries(test_r25_b_replay_deviation_v2 PRIVATE
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r25_b_replay_deviation_v2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
# --- end R25-B replay-deviation-v2 registration ---
# --- R25-B W7: cross-seam end-to-end (preflight → register → plan → run →
# quality → experiment record → deviation v2) over production code paths. ---
# OpenCV-gated (engine headers; same condition as the inference-plan test).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND AND OpenCV_imgproc_FOUND)
sicnu_add_test(test_r25_b_end_to_end TEST_PREFIX "test_r25_b_end_to_end::" TIMEOUT 300)
target_link_libraries(test_r25_b_end_to_end PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_data
  sicnu_geospatial
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r25_b_end_to_end)
target_include_directories(test_r25_b_end_to_end PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
endif()
# --- end R25-B end-to-end registration ---
# END R25-B
# ── R25-E: free-text answer hygiene at both session boundaries (#1695-17d) ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
# Same Qt-free link surface as test_lab_runtime: Catch2 + sicnu_lab_runtime
# (jsoncpp transitively); the layer guard is the link graph.
add_executable(test_r25_e_answer_hygiene test_r25_e_answer_hygiene.cpp)
target_link_libraries(test_r25_e_answer_hygiene PRIVATE
  Catch2::Catch2WithMain
  sicnu_lab_runtime
)
sicnu_discover_tests(test_r25_e_answer_hygiene TEST_PREFIX "test_r25_e_answer_hygiene::")
# --- end R25-E answer-hygiene registration ---

# ── R25-E: cooperative discovery cancellation + CT-C6 single-walk seam ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_discovery_cancel)
# --- end R25-E discovery-cancel registration ---

# ── R25-E: repo student-flow script ↔ grading authority coherence (CT-D1) ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
add_executable(test_r25_e_repo_flow_contract test_r25_e_repo_flow_contract.cpp)
target_link_libraries(test_r25_e_repo_flow_contract PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r25_e_repo_flow_contract PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)
target_compile_definitions(test_r25_e_repo_flow_contract PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r25_e_repo_flow_contract PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
)
sicnu_discover_tests(test_r25_e_repo_flow_contract TEST_PREFIX "test_r25_e_repo_flow_contract::")
# --- end R25-E repo-flow-contract registration ---

# ── R25-E: feedback pack grading evidence + class summary run integrity ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_feedback_evidence)
# --- end R25-E feedback-evidence registration ---

# ── R25-E: teacher whole-class E2E on the production seams ──
# Append-only registration block for this track (docs: .planning/zcode-r25-E).
sicnu_add_teaching_admin_test(test_r25_e_teacher_e2e)

# ── R25-E: batch durable state under hostile input (fail-closed matrix) ──
sicnu_add_teaching_admin_test(test_r25_e_adversarial_checkpoint)
# --- end R25-E e2e+adversarial registration ---
# ── R25-D (zcode r25-D qt/qgis workbench cartography track) ──────────────────
# Append-only registration block. Union rule: never reorder/dedupe/delete
# other tracks' blocks (scripts/check_merge_registration_integrity.py guards).
# END R25-D
# BEGIN R25-D
# Light surface: pure ContextRules for the cartography.* availability family
# + source scans of the production wiring (same direct-TU embed shape as
# test_command_registry).
add_executable(test_r25_d_cartography_ux
  test_r25_d_cartography_ux.cpp
)

target_link_libraries(test_r25_d_cartography_ux PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r25_d_cartography_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_r25_d_cartography_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_cartography_ux PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r25_d_cartography_ux PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_d_cartography_ux TEST_PREFIX test_r25_d_cartography_ux::)

# Full-shell surface: the REAL CartographyDock (template registry, TaskCenter
# connections) against the button-gating contract — #1312 full-shell link
# precedent (same explicit links as test_workbench_full_shell_lifecycle).
add_executable(test_r25_d_cartography_dock
  test_r25_d_cartography_dock.cpp
)
target_compile_definitions(test_r25_d_cartography_dock PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r25_d_cartography_dock PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r25_d_cartography_dock PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r25_d_cartography_dock)
set_target_properties(test_r25_d_cartography_dock PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_d_cartography_dock TEST_PREFIX test_r25_d_cartography_dock::)
# R25-D Loop 2: pre-run preflight derivation (AlgorithmMetaStore sidecars →
# the task panel's estimate seam) + wiring source scan. Direct-TU embed.
add_executable(test_r25_d_operator_preflight
  test_r25_d_operator_preflight.cpp
)
target_link_libraries(test_r25_d_operator_preflight PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  sicnu_processing
)
target_include_directories(test_r25_d_operator_preflight PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_operator_preflight PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_r25_d_operator_preflight)
sicnu_discover_tests(test_r25_d_operator_preflight TEST_PREFIX test_r25_d_operator_preflight::)
target_link_libraries(test_r25_d_operator_preflight PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R25-D Loop 6: result→layer linkage source pin (vector artifacts must open
# through the kind-inferring seam on every manual result surface).
add_executable(test_r25_d_result_open_link
  test_r25_d_result_open_link.cpp
)
target_link_libraries(test_r25_d_result_open_link PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r25_d_result_open_link PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r25_d_result_open_link PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r25_d_result_open_link TEST_PREFIX test_r25_d_result_open_link::)
# R25-D W7: end-to-end display/cartography contract test — every step rides
# the production seam the shell uses (DataManager → QgisDisplayManager →
# TaskCenter/JobEngine → cartography operators → QgsProject roundtrip).
add_executable(test_r25_d_e2e_display_cartography
  test_r25_d_e2e_display_cartography.cpp
)
target_compile_definitions(test_r25_d_e2e_display_cartography PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r25_d_e2e_display_cartography PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
  sicnu_task_center
  sicnu_operators
  sicnu_agent
)
target_include_directories(test_r25_d_e2e_display_cartography PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r25_d_e2e_display_cartography)
sicnu_discover_tests(test_r25_d_e2e_display_cartography TEST_PREFIX test_r25_d_e2e_display_cartography:: TIMEOUT 300)
# R25-D W3: canvas invalidation discipline pin — counts, not wall time.
add_executable(test_r25_d_canvas_invalidation
  test_r25_d_canvas_invalidation.cpp
)
target_link_libraries(test_r25_d_canvas_invalidation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
)
target_include_directories(test_r25_d_canvas_invalidation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_d_canvas_invalidation TEST_PREFIX test_r25_d_canvas_invalidation::)
# BEGIN R25-C
# R25-C (Pi/MCP harness, workflow execution & plugin tool contracts):
# capability-honesty entry projection (prerequisites/limitations/guarantees).
  add_executable(test_r25_c_capability_honesty test_r25_c_capability_honesty.cpp )
target_link_libraries(test_r25_c_capability_honesty PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r25_c_capability_honesty PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r25_c_capability_honesty PRIVATE jsoncpp)
endif()
target_include_directories(test_r25_c_capability_honesty PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r25_c_capability_honesty PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_c_capability_honesty TEST_PREFIX test_r25_c_capability_honesty:: TIMEOUT 300)
target_link_libraries(test_r25_c_capability_honesty PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# R25-C W3: workflow resume diagnostics over the real tools/call dispatch.
  add_executable(test_r25_c_workflow_resume_diagnostics test_r25_c_workflow_resume_diagnostics.cpp )
target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  sicnu_workflow
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE jsoncpp)
endif()
target_include_directories(test_r25_c_workflow_resume_diagnostics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r25_c_workflow_resume_diagnostics PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r25_c_workflow_resume_diagnostics TEST_PREFIX test_r25_c_workflow_resume_diagnostics:: TIMEOUT 300)
target_link_libraries(test_r25_c_workflow_resume_diagnostics PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# END R25-C

# ── R25-A: science algorithms & processing chains (this track) ──
# Append-only registration block (.planning/zcode-r25-A). DEF-1: terrain_solar
# latitude provenance (CRS-derived / explicit / fail-closed).
add_executable(test_r25_a_terrain_solar_latitude test_r25_a_terrain_solar_latitude.cpp)
target_link_libraries(test_r25_a_terrain_solar_latitude PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_terrain_solar_latitude)
target_include_directories(test_r25_a_terrain_solar_latitude PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_terrain_solar_latitude TEST_PREFIX test_r25_a_terrain_solar_latitude::)
# --- end R25-A terrain-solar-latitude registration ---
# ── R25-A DEF-2: exact D8 flow accumulation counts (Float64 product) ──
add_executable(test_r25_a_terrain_flow_precision test_r25_a_terrain_flow_precision.cpp)
target_link_libraries(test_r25_a_terrain_flow_precision PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_terrain_flow_precision)
target_include_directories(test_r25_a_terrain_flow_precision PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_terrain_flow_precision TEST_PREFIX test_r25_a_terrain_flow_precision::)
# --- end R25-A terrain-flow-precision registration ---
# ── R25-A DEF-4/DEF-5: wavelength-unit honouring + SID disjoint supports ──
add_executable(test_r25_a_spectral_guards test_r25_a_spectral_guards.cpp)
target_link_libraries(test_r25_a_spectral_guards PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_spectral_guards)
target_include_directories(test_r25_a_spectral_guards PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_spectral_guards TEST_PREFIX test_r25_a_spectral_guards::)
# --- end R25-A spectral-guards registration ---
# ── R25-A FEAT-1: SAR terrain geometry param > metadata > default chain ──
add_executable(test_r25_a_sar_geometry_fallback test_r25_a_sar_geometry_fallback.cpp)
target_link_libraries(test_r25_a_sar_geometry_fallback PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_sar_geometry_fallback)
target_include_directories(test_r25_a_sar_geometry_fallback PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_sar_geometry_fallback TEST_PREFIX test_r25_a_sar_geometry_fallback::)
# --- end R25-A sar-geometry-fallback registration ---
# ── R25-A FEAT-2: qa_mask cloud_confidence + SCL class histogram ──
add_executable(test_r25_a_qa_confidence test_r25_a_qa_confidence.cpp)
target_link_libraries(test_r25_a_qa_confidence PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_qa_confidence)
target_include_directories(test_r25_a_qa_confidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_qa_confidence TEST_PREFIX test_r25_a_qa_confidence::)
# --- end R25-A qa-confidence registration ---
# ── R25-A FEAT-3: post-classification change class-area table ──
add_executable(test_r25_a_change_area_table test_r25_a_change_area_table.cpp)
target_link_libraries(test_r25_a_change_area_table PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_change_area_table)
target_include_directories(test_r25_a_change_area_table PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_change_area_table TEST_PREFIX test_r25_a_change_area_table::)
# --- end R25-A change-area-table registration ---
# ── R25-A W7: optical preprocessing chain E2E (qa_mask -> apply_mask -> NDVI) ──
add_executable(test_r25_a_optical_chain_e2e test_r25_a_optical_chain_e2e.cpp)
target_link_libraries(test_r25_a_optical_chain_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_optical_chain_e2e)
target_include_directories(test_r25_a_optical_chain_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_optical_chain_e2e TEST_PREFIX test_r25_a_optical_chain_e2e::)
# --- end R25-A optical-chain-e2e registration ---
# ── R25-A W5: performance baselines (report-only, no wall-clock gate) ──
add_executable(test_r25_a_perf_baseline test_r25_a_perf_baseline.cpp)
target_link_libraries(test_r25_a_perf_baseline PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
)
sicnu_link_jsoncpp(test_r25_a_perf_baseline)
target_include_directories(test_r25_a_perf_baseline PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r25_a_perf_baseline TEST_PREFIX test_r25_a_perf_baseline:: TIMEOUT 900)
# --- end R25-A perf-baseline registration ---

# ── BEGIN R26-harness: evidence integrity / planner fact gates / family drift ──
# Append-only registration block for this track (docs: .planning/zcode-r26-harness).
sicnu_add_test(test_r26_harness_evidence_integrity)
sicnu_link_jsoncpp(test_r26_harness_evidence_integrity)
add_executable(test_r26_planner_fact_gates test_r26_planner_fact_gates.cpp)
target_link_libraries(test_r26_planner_fact_gates PRIVATE
  Catch2::Catch2WithMain
  sicnu_planner
)
target_include_directories(test_r26_planner_fact_gates PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_r26_planner_fact_gates TEST_PREFIX "test_r26_planner_fact_gates::")
sicnu_add_test(test_r26_capability_family_drift)
sicnu_link_jsoncpp(test_r26_capability_family_drift)
# ── END R26-harness ──

# ── BEGIN R26-workbench (R26-02): workbench UX regression tests ─────────────
# Append-only block for the R26-02 workbench track. Sources are compiled
# directly (existing widget-test pattern) to keep the link surface small.
# WP5: spectral profile NoData honesty
add_executable(test_r26_workbench_spectral_ux
  test_r26_workbench_spectral_ux.cpp
)
target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
  sicnu_runtime
)
target_include_directories(test_r26_workbench_spectral_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_spectral_ux PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_spectral_ux)

target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_r26_workbench_spectral_ux PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP6/WP7: ROI statistics state recovery + histogram stretch re-anchoring
add_executable(test_r26_workbench_roi_histogram
  test_r26_workbench_roi_histogram.cpp
)
target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  GDAL::GDAL
  sicnu_runtime
)
target_include_directories(test_r26_workbench_roi_histogram PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_roi_histogram PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_roi_histogram)
target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_display_stretch
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_gdal_dataset_wrapper
)

target_link_libraries(test_r26_workbench_roi_histogram PRIVATE
  test_fixture_dialog_forms
)

# WP1–WP4: classification studio interaction honesty (full window)
add_executable(test_r26_workbench_classification_ux
  test_r26_workbench_classification_ux.cpp
)
target_link_libraries(test_r26_workbench_classification_ux PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r26_workbench_classification_ux PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r26_workbench_classification_ux PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r26_workbench_classification_ux PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r26_workbench_classification_ux)
target_link_libraries(test_r26_workbench_classification_ux PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP8: change-detection dialog terminal-state honesty (+ real operator E2E)
sicnu_add_dialog_test(test_r26_workbench_dialogs
)

target_link_libraries(test_r26_workbench_dialogs PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r26_workbench_dialogs PRIVATE
  test_fixture_dialog_forms
)
# WP9: guided workflow completion honesty
add_executable(test_r26_workbench_guided
  test_r26_workbench_guided.cpp
)
target_link_libraries(test_r26_workbench_guided PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  jsoncpp
  sicnu_agent
)
target_include_directories(test_r26_workbench_guided PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r26_workbench_guided PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r26_workbench_guided PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r26_workbench_guided)
target_link_libraries(test_r26_workbench_guided PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# WP10: HelpCompact extreme-budget regression (#1614 residual)
sicnu_add_help_test(test_r26_workbench_help)
# ── END R26-workbench ────────────────────────────────────────────────────────

# ── R26-science: correctness oracle suite (RED→GREEN per work package) ──
# Append-only registration block for this track (docs: .planning/zcode-r26-science).
# Covers classification sampling/evaluation, segmentation tie-break/
# polygonize, change log-ratio/area units, temporal trend statistics and
# enhancement degenerate-input contracts on master's production kernels.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r26_science_oracles test_r26_science_oracles.cpp)
    target_link_libraries(test_r26_science_oracles PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        sicnu_processing
        sicnu_operators
        sicnu_temporal_timeline
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r26_science_oracles)
    target_include_directories(test_r26_science_oracles PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r26_science_oracles COMMAND test_r26_science_oracles)
    set_tests_properties(test_r26_science_oracles PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300
        LABELS SLOW
    )
endif()
# --- end R26-science oracle registration ---


# ── BEGIN R27-T01 (zcode-r27-t01) science numeric-quality oracles ────────────
# Append-only registration block for this track (docs: .planning/r27-t01).
# Covers #1738/#1739/#1740/#1752-#1759/#1801: terrain Inf parity, DEM unit
# fail-closed, SICNU_NUMERIC_OFFSET calibration chain, changeMask/stretch/
# fusion Inf, DOS DN0 fill, gdal:reproject NoData+categorical, thermal DN0.
add_executable(test_r27_t01_science_quality test_r27_t01_science_quality.cpp)
target_link_libraries(test_r27_t01_science_quality PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_r27_t01_science_quality)
target_include_directories(test_r27_t01_science_quality PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
add_test(NAME test_r27_t01_science_quality COMMAND test_r27_t01_science_quality)
set_tests_properties(test_r27_t01_science_quality PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TIMEOUT 600
  LABELS SLOW
)
# ── END R27-T01 ──────────────────────────────────────────────────────────────

# ── BEGIN R28-T01 (zcode-r28-t01) sampling memory + re-publish oracles ───────
# Append-only registration block for this track (docs: .planning/r28-t01-science).
# A: training-sample extraction contracts after the two-pass restructure
# (kept-set/order/values/group ids, AnyBand vs AllBands, NoData-heavy cap,
# read-phase cancellation). B: rs:change_detection(makeMask) registry
# re-publish from the execution cache + persisted mask stat record.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r28_t01_science test_r28_t01_science.cpp)
    target_link_libraries(test_r28_t01_science PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        sicnu_processing
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r28_t01_science)
    target_include_directories(test_r28_t01_science PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r28_t01_science COMMAND test_r28_t01_science)
    set_tests_properties(test_r28_t01_science PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 300
        LABELS SLOW
    )
    # WP02/WP11 sampling memory curve: report-only (VmHWM), SLOW lane.
    add_executable(test_r28_t01_memory_bench test_r28_t01_memory_bench.cpp)
    target_link_libraries(test_r28_t01_memory_bench PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        qgis_core
        qgis_analysis
        GDAL::GDAL
        ${OpenCV_LIBS}
    )
    target_include_directories(test_r28_t01_memory_bench PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/analysis
        ${CMAKE_SOURCE_DIR}/src/analysis/classification
        ${OpenCV_INCLUDE_DIRS}
        ${CMAKE_BINARY_DIR}
    )
    add_test(NAME test_r28_t01_memory_bench COMMAND test_r28_t01_memory_bench)
    set_tests_properties(test_r28_t01_memory_bench PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        RUN_SERIAL TRUE
        LABELS SLOW
        TIMEOUT 900)
endif()
# ── END R28-T01 ──────────────────────────────────────────────────────────────

# ── BEGIN R27-T3: agent approval/sandbox/SDK-plugin hardening (this track) ──
# Append-only registration block (.planning/r27-t03). P0 #1733 approval gate,
# P1 #1741/#1742 containment & dock lifecycle, P2 #1760-1763/#1796-1799 hardening.
add_executable(test_r27_t03_approval_gate test_r27_t03_approval_gate.cpp)
target_link_libraries(test_r27_t03_approval_gate PRIVATE
  Catch2::Catch2WithMain
  Sicnu::agent_ops
  jsoncpp
)
target_include_directories(test_r27_t03_approval_gate PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
)
sicnu_discover_tests(test_r27_t03_approval_gate TEST_PREFIX "test_r27_t03_approval_gate::")

add_executable(test_r27_t03_dock_lifecycle test_r27_t03_dock_lifecycle.cpp
  ${CMAKE_SOURCE_DIR}/src/app/agent_ops/agent_ops_control_center_dock.cpp
  ${CMAKE_SOURCE_DIR}/src/app/agent_ops/agent_ops_control_center_panel.cpp
)
target_link_libraries(test_r27_t03_dock_lifecycle PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::agent_ops
)
target_include_directories(test_r27_t03_dock_lifecycle PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
)
set_target_properties(test_r27_t03_dock_lifecycle PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t03_dock_lifecycle TEST_PREFIX "test_r27_t03_dock_lifecycle::" TIMEOUT 180)

add_executable(test_r27_t03_containment_gdal_prefix test_r27_t03_containment_gdal_prefix.cpp)
target_link_libraries(test_r27_t03_containment_gdal_prefix PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_r27_t03_containment_gdal_prefix PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t03_containment_gdal_prefix TEST_PREFIX "test_r27_t03_containment_gdal_prefix::")

add_executable(test_r27_t03_secret_redaction test_r27_t03_secret_redaction.cpp)
target_link_libraries(test_r27_t03_secret_redaction PRIVATE
  Catch2::Catch2WithMain
  Sicnu::agent_ops
  jsoncpp
)
target_include_directories(test_r27_t03_secret_redaction PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_r27_t03_secret_redaction TEST_PREFIX "test_r27_t03_secret_redaction::")

sicnu_add_sdk_test(test_r27_t03_external_env_guard TEST_PREFIX "test_r27_t03_external_env_guard::")

add_executable(test_r27_t03_copilot_gate test_r27_t03_copilot_gate.cpp)
target_link_libraries(test_r27_t03_copilot_gate PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  jsoncpp
)
target_include_directories(test_r27_t03_copilot_gate PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t03_copilot_gate TEST_PREFIX "test_r27_t03_copilot_gate::")

add_test(NAME r27_t03_cli_invalid_input
  COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:sicnu_geo_rs_cli>
          -P ${CMAKE_CURRENT_SOURCE_DIR}/r27_t03_cli_invalid_input.cmake)
set_tests_properties(r27_t03_cli_invalid_input PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(r27_t03_cli_invalid_input)

if(Python_EXECUTABLE)
  add_test(NAME r27_t03_python_worker
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r27_t03_python_worker.py)
  set_tests_properties(r27_t03_python_worker PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r27_t03_python_worker)
endif()
# ── END R27-T3 ──

# ── BEGIN R27-T05 ────────────────────────────────────────────────────────────
# R27-T05 append-only block (workflow/experiment/teaching-grading track).
# Grader window semantics (#1744) + requiredStages verdict gate (#1773):
# light lane — Catch2 + sicnu_grader only (same as test_grader_schema).
add_executable(test_r27_t05_grader_window test_r27_t05_grader_window.cpp)
target_link_libraries(test_r27_t05_grader_window PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
sicnu_discover_tests(test_r27_t05_grader_window TEST_PREFIX "test_r27_t05_grader_window::")

# R27-T05: placeholder policy (#1775/#1776/#1780 detector) — light lane,
# same link surface as test_placeholder_grammar.
add_executable(test_r27_t05_workflow_placeholders test_r27_t05_workflow_placeholders.cpp)
target_link_libraries(test_r27_t05_workflow_placeholders PRIVATE
  Catch2::Catch2WithMain
  sicnu_workflow
  sicnu_workflow_runtime
)
target_include_directories(test_r27_t05_workflow_placeholders PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t05_workflow_placeholders TEST_PREFIX "test_r27_t05_workflow_placeholders::")

# R27-T05: experiment integrity oracles (#1768/#1781/#1782/#1785/#1786/#1787/#1770)
# — same link surface as test_experiment_evaluation.
add_executable(test_r27_t05_experiment_integrity test_r27_t05_experiment_integrity.cpp)
target_link_libraries(test_r27_t05_experiment_integrity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  # cmake/FindSqlite3.cmake defines SQLite::SQLite3; the deprecated
  # SQLite3::SQLite3 alias is not provided by every CMake the CI matrix
  # uses, and its absence failed the generate step on master (Tier 1/2).
  SQLite::SQLite3
)
target_include_directories(test_r27_t05_experiment_integrity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t05_experiment_integrity TEST_PREFIX "test_r27_t05_experiment_integrity::")
# ── END R27-T05 ──────────────────────────────────────────────────────────────

# ── BEGIN R27-T2 (data assets / RS I/O / chunk-model runtime reliability) ──
# Append-only registration block for this track (docs: .planning/r27-t02).
sicnu_add_test(test_r27_t02_chunk_graph TIMEOUT 120)
target_link_libraries(test_r27_t02_chunk_graph PRIVATE sicnu_runtime)

sicnu_add_test(test_r27_t02_resume_lock TIMEOUT 300)
target_link_libraries(test_r27_t02_resume_lock PRIVATE sicnu_runtime)

sicnu_add_test(test_r27_t02_job_engine TIMEOUT 300)
target_link_libraries(test_r27_t02_job_engine PRIVATE sicnu_jobs)

# R33-T04: JobEngine deadline scheduling (#2122)
sicnu_add_test(test_r33_t04_job_deadline TEST_PREFIX "test_r33_t04_job_deadline::" TIMEOUT 300)
target_link_libraries(test_r33_t04_job_deadline PRIVATE sicnu_jobs)

# R33-T04: retry identity binding (#2123) — sicnu_add_test's default link set
# already carries sicnu_task_center/sicnu_workflow_runtime/sicnu_jobs.
sicnu_add_test(test_r33_t04_retry_identity TEST_PREFIX "test_r33_t04_retry_identity::" TIMEOUT 300)

# R33-T04: ScienceContext cache key framing (WP17) — mirrors the
# test_science_context_broker registration (sdk-test link shape).
sicnu_add_sdk_test(test_r33_t04_context_cache_key TEST_PREFIX "test_r33_t04_context_cache_key::")
target_link_libraries(test_r33_t04_context_cache_key PRIVATE Sicnu::ScienceContext)

# R33-T04: ScienceContext bundle admission typing (WP18)
sicnu_add_sdk_test(test_r33_t04_bundle_admission TEST_PREFIX "test_r33_t04_bundle_admission::")
target_link_libraries(test_r33_t04_bundle_admission PRIVATE Sicnu::ScienceContext)

# R33-T04: teaching readiness passport typing + percent bounds (WP12/#1953)
sicnu_add_teaching_test(test_r33_t04_teaching_readiness_types TEST_PREFIX "test_r33_t04_teaching_readiness_types::")

# R33-T04: teaching feedback projection reason row (WP14/#1953)
sicnu_add_teaching_test(test_r33_t04_teaching_feedback TEST_PREFIX "test_r33_t04_teaching_feedback::")

# R33-T04: verdict stamp single-pass streaming digest (WP13/#1953);
# the test uses QTemporaryDir, so Qt6::Core joins the teaching link set.
sicnu_add_teaching_test(test_r33_t04_verdict_stamp TEST_PREFIX "test_r33_t04_verdict_stamp::")
target_link_libraries(test_r33_t04_verdict_stamp PRIVATE Qt6::Core)

# R33-T04: experiment metric admission + equivalent-run query typing (WP16)
sicnu_add_test(test_r33_t04_experiment_admission TEST_PREFIX "test_r33_t04_experiment_admission::" TIMEOUT 180)
target_link_libraries(test_r33_t04_experiment_admission PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)

# R33-T04: verify canonical evidence round-trip (WP07/#2115) — mirrors the
# test_verifier_engine registration (direct sicnu_verification link).
# R33-T04: workflow document typing across schema + engine (#2110/WP06)
add_executable(test_r33_t04_workflow_typing test_r33_t04_workflow_typing.cpp)
target_link_libraries(test_r33_t04_workflow_typing PRIVATE
  Catch2::Catch2WithMain
  sicnu_sdk
  sicnu_workflow
)
target_include_directories(test_r33_t04_workflow_typing PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/sdk
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t04_workflow_typing PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r33_t04_workflow_typing TEST_PREFIX "test_r33_t04_workflow_typing::")

add_executable(test_r33_t04_verify_roundtrip test_r33_t04_verify_roundtrip.cpp)
target_link_libraries(test_r33_t04_verify_roundtrip PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r33_t04_verify_roundtrip PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t04_verify_roundtrip PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r33_t04_verify_roundtrip TEST_PREFIX "test_r33_t04_verify_roundtrip::")

# R35-T04 (t04-chunk-evidence): Phase B verifier regressions — exact integer
# equality/ordering above 2^53 in the state evaluator and the composition
# spec budget enforced at the accumulation point.
add_executable(test_r35_t04_verifier_evidence test_r35_t04_verifier_evidence.cpp)
target_link_libraries(test_r35_t04_verifier_evidence PRIVATE
  Catch2::Catch2WithMain
  sicnu_verification
)
target_include_directories(test_r35_t04_verifier_evidence PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r35_t04_verifier_evidence PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_r35_t04_verifier_evidence TEST_PREFIX "test_r35_t04_verifier_evidence::")

sicnu_add_test(test_r27_t02_safe_remote TIMEOUT 120)
target_link_libraries(test_r27_t02_safe_remote PRIVATE sicnu_geospatial sicnu_data)

# Milestone D: four-state import session over ImportPreflight + DataManager
# (same link surface as the r25_b import-preflight test).
add_executable(test_r27_t02_import_session test_r27_t02_import_session.cpp)
target_link_libraries(test_r27_t02_import_session PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r27_t02_import_session PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r27_t02_import_session TEST_PREFIX "test_r27_t02_import_session::")

# P3 hardening oracles (WHERE guard / audit retention / CRS no-net / mirror
# downgrade refusal); same link surface as the io/governance suites.
sicnu_add_test(test_r27_t02_p3_hardening TIMEOUT 300)
target_link_libraries(test_r27_t02_p3_hardening PRIVATE SQLite::SQLite3)

# Milestone E: tail-batch exactness + injected journal/cancel recovery.
sicnu_add_test(test_r27_t02_tail_fault TIMEOUT 300)
target_link_libraries(test_r27_t02_tail_fault PRIVATE sicnu_runtime)

# Real worker processes (SICNU_WORKER_EXE), same harness as test_worker_host.
sicnu_add_test(test_r27_t02_worker_lease TIMEOUT 300 RUN_SERIAL TRUE)
target_compile_definitions(test_r27_t02_worker_lease PRIVATE
    SICNU_WORKER_EXE="$<TARGET_FILE:sicnu_worker>"
)
add_dependencies(test_r27_t02_worker_lease sicnu_worker)
# ── END R27-T2 ──

# ── R27-T04 (Qt/QGIS workbench: ROI/spectral/classification safety, STAC
#    pagination honesty, GUI-thread IO, atomic persistence) ───────────────
add_executable(test_r27_t04_roi_spectrum_reinvoke
  test_r27_t04_roi_spectrum_reinvoke.cpp
)
target_link_libraries(test_r27_t04_roi_spectrum_reinvoke PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_roi_spectrum_reinvoke PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_roi_spectrum_reinvoke)
set_target_properties(test_r27_t04_roi_spectrum_reinvoke PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_roi_spectrum_reinvoke)

add_executable(test_r27_t04_classification_orphan
  test_r27_t04_classification_orphan.cpp
)
target_link_libraries(test_r27_t04_classification_orphan PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_classification_orphan PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_classification_orphan PROPERTIES AUTOMOC ON)
target_compile_definitions(test_r27_t04_classification_orphan PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r27_t04_classification_orphan)

target_link_libraries(test_r27_t04_classification_orphan PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_recompute_async
  test_r27_t04_recompute_async.cpp
)
target_link_libraries(test_r27_t04_recompute_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_recompute_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_recompute_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_recompute_async)

target_link_libraries(test_r27_t04_recompute_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_export_atomic
  test_r27_t04_export_atomic.cpp
)
target_link_libraries(test_r27_t04_export_atomic PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_export_atomic PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_export_atomic PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_export_atomic)

target_link_libraries(test_r27_t04_export_atomic PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_project_downgrade
  test_r27_t04_project_downgrade.cpp
)
target_link_libraries(test_r27_t04_project_downgrade PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_project_downgrade PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_project_downgrade)
set_target_properties(test_r27_t04_project_downgrade PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_project_downgrade)

add_executable(test_r27_t04_stac_pagination
  test_r27_t04_stac_pagination.cpp
)
target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  Sicnu::Geospatial
)
target_include_directories(test_r27_t04_stac_pagination PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_stac_pagination)
set_target_properties(test_r27_t04_stac_pagination PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_stac_pagination)

target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r27_t04_stac_pagination PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_r27_t04_cross_section_async
  test_r27_t04_cross_section_async.cpp
)
target_link_libraries(test_r27_t04_cross_section_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_r27_t04_cross_section_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_cross_section_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_cross_section_async)

target_link_libraries(test_r27_t04_cross_section_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_magicwand_async
  test_r27_t04_magicwand_async.cpp
)
target_link_libraries(test_r27_t04_magicwand_async PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
)
target_include_directories(test_r27_t04_magicwand_async PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_magicwand_async PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_magicwand_async)

target_link_libraries(test_r27_t04_magicwand_async PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
add_executable(test_r27_t04_pipeline_json
  test_r27_t04_pipeline_json.cpp
)
target_link_libraries(test_r27_t04_pipeline_json PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r27_t04_pipeline_json PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r27_t04_pipeline_json)
set_target_properties(test_r27_t04_pipeline_json PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_pipeline_json)

add_executable(test_r27_t04_mission_sidecar
  test_r27_t04_mission_sidecar.cpp
)

target_link_libraries(test_r27_t04_mission_sidecar PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r27_t04_mission_sidecar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  sicnu_data
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_r27_t04_mission_sidecar PRIVATE jsoncpp)
endif()
target_include_directories(test_r27_t04_mission_sidecar PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_mission_sidecar PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_mission_sidecar)

add_executable(test_r27_t04_network_policy_gui
  test_r27_t04_network_policy_gui.cpp
)
target_link_libraries(test_r27_t04_network_policy_gui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Sicnu::Geospatial
)
target_include_directories(test_r27_t04_network_policy_gui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r27_t04_network_policy_gui PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
set_target_properties(test_r27_t04_network_policy_gui PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_network_policy_gui)
add_executable(test_r27_t04_async_bench
  test_r27_t04_async_bench.cpp
)
target_link_libraries(test_r27_t04_async_bench PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  qgis_analysis
  qgis_app_classify
  Sicnu::session_map
  sicnu_jobs
  sicnu_task_center
  sicnu_data
)
target_include_directories(test_r27_t04_async_bench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r27_t04_async_bench PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r27_t04_async_bench)
target_link_libraries(test_r27_t04_async_bench PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── END R27-T04 ────────────────────────────────────────────────────────────

# ─────────────────────────────────────────────────────────────────────────────
# swarm-review 2026-11-04 (SWARM_REVIEW.md) — regression suites for the 131
# fixed findings. One suite per finding family; every case is authored to FAIL
# against the pre-fix tree (see each file's header for the red/green evidence).
# ─────────────────────────────────────────────────────────────────────────────

# operators/rs — OPS-R1/R2 series (incl. the P0 sar_network_inversion guard).
add_executable(test_swarm_fix_ops_rs test_swarm_fix_ops_rs.cpp)
target_link_libraries(test_swarm_fix_ops_rs PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_ops_rs)
target_include_directories(test_swarm_fix_ops_rs PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_ops_rs TIMEOUT 300)

# operators/runtime+framework+io — OPS-RT series (incl. the P1 ensemble member
# derived-contract gate). Model runtime suites need the OpenCV providers.
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
  add_executable(test_swarm_fix_ops_rt test_swarm_fix_ops_rt.cpp)
  target_link_libraries(test_swarm_fix_ops_rt PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    ${OpenCV_LIBS}
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_swarm_fix_ops_rt)
  target_include_directories(test_swarm_fix_ops_rt PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_swarm_fix_ops_rt TIMEOUT 300)
endif()

# processing algorithms — PROC-F/A1/A2 series (incl. the P1 hillshade
# degrees→metres conversion and the P1 resolveFlats float32 epsilon).
add_executable(test_swarm_fix_processing test_swarm_fix_processing.cpp)
target_link_libraries(test_swarm_fix_processing PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_processing)
target_include_directories(test_swarm_fix_processing PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_processing TIMEOUT 300)

# agent harness — AG-H series (incl. the P1 confirmMapOutput repair loop).
# Compiles the stdio MCP server + shell job adapter into the suite (own main).
qt_add_executable(test_swarm_fix_agent_harness
  test_swarm_fix_agent_harness.cpp
)
target_link_libraries(test_swarm_fix_agent_harness PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_processing
  sicnu_jobs
  sicnu_task_center
  sicnu_agent
  sicnu_operators
  sicnu_workflow_runtime
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_swarm_fix_agent_harness PRIVATE jsoncpp)
endif()
target_include_directories(test_swarm_fix_agent_harness PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/stubs
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_swarm_fix_agent_harness PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
sicnu_discover_tests(test_swarm_fix_agent_harness TIMEOUT 300)

target_link_libraries(test_swarm_fix_agent_harness PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# agent cartography/mapspec/layout — AG-M series (ramp/point/colorbar/atlas).
qt_add_executable(test_swarm_fix_agent_cartography test_swarm_fix_agent_cartography.cpp)
target_link_libraries(test_swarm_fix_agent_cartography PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_agent
)
if(TARGET jsoncpp)
  target_link_libraries(test_swarm_fix_agent_cartography PRIVATE jsoncpp)
endif()
target_include_directories(test_swarm_fix_agent_cartography PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_agent_cartography TIMEOUT 300)

# geospatial I/O foundation — GEO series (incl. the P1 OGR geometry-type
# dialect mismatch that made vectorConvert fail for every non-Point/Polygon
# layer). Light Qt-free target (sicnu_add_io_test).
sicnu_add_io_test(test_swarm_fix_geospatial)

# core first-party (plugin_host / temporal_cube / spatial_split) — CORE series
# (incl. the geotransform-mismatch refusal and the NaN-cloud BestPixel gate).
add_executable(test_swarm_fix_core test_swarm_fix_core.cpp)
target_link_libraries(test_swarm_fix_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_core
  sicnu_processing
  sicnu_temporal_timeline
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_swarm_fix_core PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_core TIMEOUT 300)

# app shell/dialogs/workflow — APP series (incl. the preferences-CRS silent
# rewrite and the canvas↔runtime desync on Run).
qt_add_executable(test_swarm_fix_app
  test_swarm_fix_app.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_georef_params_panel.cpp
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer/rs_rms_scatter_widget.cpp
  ${CMAKE_SOURCE_DIR}/src/app/obia/rs_segment_select_tool.cpp
  ${CMAKE_SOURCE_DIR}/src/app/classification/rs_classifier_setup_bar.cpp
)
target_link_libraries(test_swarm_fix_app PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  Sicnu::help
)
target_include_directories(test_swarm_fix_app PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/app/obia
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_swarm_fix_app PROPERTIES AUTOMOC ON)
sicnu_link_jsoncpp(test_swarm_fix_app)
sicnu_discover_tests(test_swarm_fix_app TIMEOUT 300)

target_link_libraries(test_swarm_fix_app PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_swarm_fix_app PRIVATE
  test_fixture_workflow_canvas
)

# data/dataset foundations — DAT series (incl. the leakage-audit audited_checks
# overclaim and the VRT single-write-authority migration).
sicnu_add_test(test_swarm_fix_data TIMEOUT 180)
target_link_libraries(test_swarm_fix_data PRIVATE
  Sicnu::dataset
  SQLite::SQLite3
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_data)

# experiment/analysis — EXP series (incl. the reproduction-bundle
# software_revision loss and the benchmark protocol write/read asymmetry).
qt_add_executable(test_swarm_fix_experiment test_swarm_fix_experiment.cpp)
target_link_libraries(test_swarm_fix_experiment PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
sicnu_link_jsoncpp(test_swarm_fix_experiment)
target_include_directories(test_swarm_fix_experiment PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_experiment TIMEOUT 300)

# workflow/cli/contracts — WFC series (incl. the fail-open non-object params
# and the hardcoded 30-minute pipeline timeout).
if(NOT WIN32)
  sicnu_add_test(test_swarm_fix_workflow_cli TIMEOUT 300)
  target_link_libraries(test_swarm_fix_workflow_cli PRIVATE
    sicnu_workflow
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_swarm_fix_workflow_cli)
  target_include_directories(test_swarm_fix_workflow_cli PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_BINARY_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}
  )
  target_compile_definitions(test_swarm_fix_workflow_cli PRIVATE
    SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
  )
  add_dependencies(test_swarm_fix_workflow_cli sicnu_geo_rs_cli)
endif()

# tail modules (planner/scientific_state/faultlab/agent_loop/teaching/…)
# — LT1/LT2 series (incl. the planner multi-domain data-flow break and the
# empty-artifact verification fail-open).
qt_add_executable(test_swarm_fix_tail test_swarm_fix_tail.cpp)
target_link_libraries(test_swarm_fix_tail PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_planner
  sicnu_scientific_state
  sicnu_faultlab
  sicnu_explain
  Sicnu::teaching
  sicnu_lab_runtime
  Sicnu::teaching_admin
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_swarm_fix_tail)
target_include_directories(test_swarm_fix_tail PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_swarm_fix_tail PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
sicnu_discover_tests(test_swarm_fix_tail TEST_PREFIX "test_swarm_fix_tail::" TIMEOUT 300)

# vendored QGIS local modifications — VD series (zip bomb ceiling, stat
# guards, render-job registry disconnect, settle semantics).
qt_add_executable(test_swarm_fix_vendored test_swarm_fix_vendored.cpp)
target_link_libraries(test_swarm_fix_vendored PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
)
target_include_directories(test_swarm_fix_vendored PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_swarm_fix_vendored TIMEOUT 300)
# --- end swarm-review 2026-11-04 registration ---

# ── R28-T04: Qt/QGIS workbench & cartography ─────────────────────────────
# Dock lifetimes (#1805 F14 cartography watchdog / F18 studio teardown),
# layout template load safety (#1805 F12), batch import preflight UX (WP03),
# workflow canvas↔panel consistency (WP04/05). F7 rides the existing
# test_orthorectification_dialog target (cases appended in place).
add_executable(test_r28_t04_cartography_watchdog
  test_r28_t04_cartography_watchdog.cpp
)
target_compile_definitions(test_r28_t04_cartography_watchdog PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r28_t04_cartography_watchdog PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_r28_t04_cartography_watchdog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_cartography_watchdog)
set_target_properties(test_r28_t04_cartography_watchdog PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_cartography_watchdog TIMEOUT 300)

add_executable(test_r28_t04_experiment_teardown
  test_r28_t04_experiment_teardown.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
)
target_link_libraries(test_r28_t04_experiment_teardown PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r28_t04_experiment_teardown PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_experiment_teardown)
set_target_properties(test_r28_t04_experiment_teardown PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_experiment_teardown TIMEOUT 900 TEST_PREFIX "test_r28_t04_experiment_teardown::")

target_link_libraries(test_r28_t04_experiment_teardown PRIVATE
  test_fixture_experiment_studio
)

add_executable(test_r28_t04_layout_template_safety
  test_r28_t04_layout_template_safety.cpp
   )
target_link_libraries(test_r28_t04_layout_template_safety PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  sicnu_processing
  sicnu_agent
  qgis_core
  qgis_gui
)
target_include_directories(test_r28_t04_layout_template_safety PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r28_t04_layout_template_safety PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_layout_template_safety TIMEOUT 300)

target_link_libraries(test_r28_t04_layout_template_safety PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

add_executable(test_r28_t04_import_batch
  test_r28_t04_import_batch.cpp
  ${CMAKE_SOURCE_DIR}/src/app/dialogs/import_batch_dialog.cpp)
target_link_libraries(test_r28_t04_import_batch PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r28_t04_import_batch PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r28_t04_import_batch PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_import_batch TIMEOUT 300)

add_executable(test_r28_t04_workflow_panel_consistency
  test_r28_t04_workflow_panel_consistency.cpp
   )

target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_operators
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_task_center
  sicnu_core
)
target_include_directories(test_r28_t04_workflow_panel_consistency PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r28_t04_workflow_panel_consistency)
set_target_properties(test_r28_t04_workflow_panel_consistency PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r28_t04_workflow_panel_consistency TIMEOUT 600 TEST_PREFIX "test_r28_t04_workflow_panel::")
target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r28_t04_workflow_panel_consistency PRIVATE
  test_fixture_workflow_canvas
)

# ── end R28-T04 registration ─────────────────────────────────────────────
# --- begin R28-T05 (t05-workflow-teaching-delivery) registrations ---
# Placeholder integrity + metric semantics + planner context guards
# (#1804 WE-18/24/25/26, #1772-adjacent). Light lanes on the owning libs.
add_executable(test_r28_t05_placeholder_metrics test_r28_t05_placeholder_metrics.cpp)
target_link_libraries(test_r28_t05_placeholder_metrics PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  sicnu_planner
  sicnu_workflow
)
target_include_directories(test_r28_t05_placeholder_metrics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_placeholder_metrics TEST_PREFIX "test_r28_t05_placeholder_metrics::")

# Grader conflict semantics (#1804 WE-19: band-epsilon conflict compare +
# index-owned evidence items).
add_executable(test_r28_t05_grader_semantics test_r28_t05_grader_semantics.cpp)
target_link_libraries(test_r28_t05_grader_semantics PRIVATE
  Catch2::Catch2WithMain
  sicnu_grader
)
target_include_directories(test_r28_t05_grader_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_grader_semantics TEST_PREFIX "test_r28_t05_grader_semantics::")

# Reproduction-bundle import safety (#1804 WE-29/30 + WP07 dry-run mode).
add_executable(test_r28_t05_bundle_import_safety test_r28_t05_bundle_import_safety.cpp)
target_link_libraries(test_r28_t05_bundle_import_safety PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  # cmake/FindSqlite3.cmake defines SQLite::SQLite3 (see the R27-T05 note
  # above: the deprecated alias broke the generate step on master once).
  SQLite::SQLite3
)
target_include_directories(test_r28_t05_bundle_import_safety PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_bundle_import_safety TEST_PREFIX "test_r28_t05_bundle_import_safety::" TIMEOUT 120)

# Replay deviation: environment is an identity pin only under mutual
# Strict determinism (#1772 / WE-09).
add_executable(test_r28_t05_replay_env_identity test_r28_t05_replay_env_identity.cpp)
target_link_libraries(test_r28_t05_replay_env_identity PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
  Sicnu::dataset
  SQLite::SQLite3
)
target_include_directories(test_r28_t05_replay_env_identity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t05_replay_env_identity TEST_PREFIX "test_r28_t05_replay_env_identity::")
# --- end R28-T05 registrations ---
# --- r28-t02 data-runtime registration (append-only track block) ---
# WP03: stepwise cooperative import session driving + journal fault matrix +
# resume fact-check (replaced/moved sources). Event-loop test needs AUTOMOC
# for the in-file Q_OBJECT cancel poster.
add_executable(test_r28_t02_import_session_runtime test_r28_t02_import_session_runtime.cpp)
set_target_properties(test_r28_t02_import_session_runtime PROPERTIES AUTOMOC ON)
target_link_libraries(test_r28_t02_import_session_runtime PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
)
target_include_directories(test_r28_t02_import_session_runtime PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t02_import_session_runtime TEST_PREFIX "test_r28_t02_import_session_runtime::" TIMEOUT 300)
# --- end r28-t02 registration ---

# R28-T02 WP07: geospatial interop facts round trip (NoData/scale/offset/role,
# #1579 literal-percent pin, typed CRS refusals). Light link surface: the
# geospatial foundation only.
add_executable(test_r28_t02_geospatial_interop test_r28_t02_geospatial_interop.cpp)
target_link_libraries(test_r28_t02_geospatial_interop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_geospatial
)
target_include_directories(test_r28_t02_geospatial_interop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t02_geospatial_interop TEST_PREFIX "test_r28_t02_geospatial_interop::" TIMEOUT 300)
# --- end r28-t02 registration ---

# R28-T02 WP10: REAL CPU inference closed loop (committed identity ONNX
# fixture through the OpenCV DNN provider). The whole file is gated on
# SICNU_HAS_OPENCV — without OpenCV the target still builds (empty TU
# contract) and the lane records NOT_EXECUTED, never a faked provider.
add_executable(test_r28_t02_infer_cpu_loop test_r28_t02_infer_cpu_loop.cpp)
target_link_libraries(test_r28_t02_infer_cpu_loop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r28_t02_infer_cpu_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t02_infer_cpu_loop PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r28_t02_infer_cpu_loop TEST_PREFIX "test_r28_t02_infer_cpu_loop::" TIMEOUT 600)
# --- end r28-t02 registration ---

# R28-T02 WP12 scenario A: production-shaped closed loop over batch preflight,
# stepwise import (queued cancel), resume, REAL CPU inference (OpenCV DNN on
# the committed identity ONNX fixture), artifact reopen, and the journal-fault
# variant. Gated on SICNU_HAS_OPENCV like the WP10 loop (no faked providers).
add_executable(test_r28_t02_closed_loop test_r28_t02_closed_loop.cpp)
set_target_properties(test_r28_t02_closed_loop PROPERTIES AUTOMOC ON)
target_link_libraries(test_r28_t02_closed_loop PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_data
  sicnu_geospatial
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r28_t02_closed_loop PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t02_closed_loop PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r28_t02_closed_loop TEST_PREFIX "test_r28_t02_closed_loop::" TIMEOUT 600 LABELS SLOW)
# --- end r28-t02 registration ---

# R28-T02 WP12 scenario B: mixed-batch lifecycle interleave over TaskCenter +
# JobEngine — queued/running cancel, watchdog-finalized hang, late cancel
# after success (RIO-10 at the TaskCenter layer), bounded shutdown with an
# OBSERVABLE stuck count. Uses the shared TestGate helper (bounded_wait.h).
sicnu_add_test(test_r28_t02_task_lifecycle_batch TIMEOUT 300)
# --- end r28-t02 registration ---

# --- r29-t02 registration (append-only) ---
# R29-T02 WP02/WP03: the chunked-run PUBLISHED claim must be backed by a
# current, verifiable artifact (D-T05-CHAIN1) — a marker hit with a deleted/
# replaced output demotes to a rebuild; the spectral-index identity stamp
# (SICNU_SPECTRAL_IDENTITY) and the input size/mtime revision token anchor
# the claim. Also covers ResumableTileRun R8 (demote keeps committed tiles).
sicnu_add_test(test_r29_t02_published_claim TEST_PREFIX "test_r29_t02_published_claim::" TIMEOUT 300)
target_link_libraries(test_r29_t02_published_claim PRIVATE sicnu_runtime)

# R33-T04: spectral published-claim full data contract (WP10)
sicnu_add_test(test_r33_t04_spectral_claim_contract TEST_PREFIX "test_r33_t04_spectral_claim_contract::" TIMEOUT 300)
target_link_libraries(test_r33_t04_spectral_claim_contract PRIVATE sicnu_runtime)
target_sources(test_r33_t04_spectral_claim_contract PRIVATE support/http_range_server.cpp)
if(WIN32)
  target_link_libraries(test_r33_t04_spectral_claim_contract PRIVATE ws2_32)
endif()

# --- r30-t04 registration (append-only) ---
# R30-T04 WP04/WP05 (D3): a PUBLISHED-marker cache hit must restore the FULL
# delivery state — the asset reference reconciles with the catalog (same
# catalog → same ID untouched; new catalog → fresh registration from the
# standing file), and the result summary reports its stats COVERAGE instead
# of fabricating zero counters over an unmeasured artifact.
sicnu_add_test(test_r30_t04_cache_delivery TEST_PREFIX "test_r30_t04_cache_delivery::" TIMEOUT 300)
target_link_libraries(test_r30_t04_cache_delivery PRIVATE sicnu_runtime)

# R30-T04 WP03 (D2): waitForTask boundary contracts — worker-originated
# waits return immediate truthful snapshots (#862), unknown ids are not
# fabricated, timeout expiry on a running task reports "still running",
# zero/negative timeouts return current state, and an app-thread wait
# services the host lane to completion.
sicnu_add_test(test_r30_t04_wait_boundaries TEST_PREFIX "test_r30_t04_wait_boundaries::" TIMEOUT 300)
target_link_libraries(test_r30_t04_wait_boundaries PRIVATE sicnu_runtime)

# R30-T04 WP07 (D4): resume-safety guards — out-of-range checkpoint attempt
# refused typed (#1955 P2-3), relative run-directory spellings anchor the
# checkpoint absolutely (#1955 P2-2).
sicnu_add_test(test_r30_t04_workflow_resume_guards TEST_PREFIX "test_r30_t04_workflow_resume_guards::" TIMEOUT 300)
target_link_libraries(test_r30_t04_workflow_resume_guards PRIVATE sicnu_runtime Qt6::Test)
# --- end r30-t04 registration ---

# R29-T02 WP05/WP06: virtual raster target-grid behavior — preflight flags a
# differing explicit target CRS; the provider WARPS rotated/CRS-differing
# inputs onto the target grid with independent pixel/extent oracles (the
# pre-WP06 path re-tagged the SRS label and left the input grid layout).
sicnu_add_test(test_r29_t02_virtual_warp TEST_PREFIX "test_r29_t02_virtual_warp::" TIMEOUT 300)

# R30-T03 WP02/WP03/WP05: the warp-backed VRT generation contract — a failed
# final publish keeps the previous generation's dependencies readable;
# same-second/same-size input replacement is separated by content-proven
# identity; unchanged inputs reuse the prepared intermediate and one asset
# with several BandRefs warps once. Base-compilable (RED-capable) surface.
sicnu_add_test(test_r30_t03_generations TEST_PREFIX "test_r30_t03_generations::" TIMEOUT 300)
target_link_libraries(test_r30_t03_generations PRIVATE sicnu_runtime)

# R30-T03 WP06: warp void/grid oracle — union coverage holes read declared
# NoData, FillValue realizes holes as the declared fill, valid zeros survive,
# and the preflight warns when a warp has no declared void contract.
sicnu_add_test(test_r30_t03_warp_oracle TEST_PREFIX "test_r30_t03_warp_oracle::" TIMEOUT 300)

# R30-T03 WP07: explicit container-member selection through the existing
# preflight/registration/journal chain (real netCDF fixture).
sicnu_add_test(test_r30_t03_import_selection TEST_PREFIX "test_r30_t03_import_selection::" TIMEOUT 300)

# R30-T03 WP04: VRT preparation progress/cancel (new ConvertProgress surface —
# staged progress, typed cancellation, previous generation preserved).
sicnu_add_test(test_r30_t03_vrt_prepare_control TEST_PREFIX "test_r30_t03_vrt_prepare_control::" TIMEOUT 300)

# R29-T02 WP11 chains ② and ③: import cancel→restart resume→virtual target
# grid→recipe reopen; TaskCenter cartography produce with real content and
# failure isolation. Custom main (QgsApplication host, like cp11).
qt_add_executable(test_r29_t02_chains test_r29_t02_chains.cpp)
target_compile_definitions(test_r29_t02_chains PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
)
target_link_libraries(test_r29_t02_chains PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_task_center
  sicnu_jobs
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r29_t02_chains PRIVATE jsoncpp)
endif()
target_include_directories(test_r29_t02_chains PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t02_chains TEST_PREFIX "test_r29_t02_chains::" TIMEOUT 600 LABELS SLOW)
# --- end r29-t02 registration ---

# --- r28-t03 production seams registration (append-only) ---
# R28-T03: the production session seam bundle over the real engines —
# science_context broker → planScientificWork → compileWorkflow →
# WorkflowRunCoordinator (real rs: operators) → harness verification.
add_executable(test_r28_t03_production_seams test_r28_t03_production_seams.cpp)
target_link_libraries(test_r28_t03_production_seams PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  sicnu_agent
  sicnu_agent_ops
  sicnu_workflow
  sicnu_workflow_runtime
  sicnu_data
  sicnu_processing
  sicnu_task_center
  sicnu_jobs
  sicnu_operators
  GDAL::GDAL
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_production_seams PRIVATE jsoncpp)
endif()
target_include_directories(test_r28_t03_production_seams PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r28_t03_production_seams PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_r28_t03_production_seams TIMEOUT 600)
# --- end r28-t03 production seams registration ---

# R28-T03 M2 (WP06): verification aggregation fail-closed matrix.
add_executable(test_r28_t03_verification_matrix test_r28_t03_verification_matrix.cpp)
target_link_libraries(test_r28_t03_verification_matrix PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_verification_matrix PRIVATE jsoncpp)
endif()
sicnu_discover_tests(test_r28_t03_verification_matrix)

# R28-T03 M6 (WP09/WP10): untrusted-input gates (SHM header validation,
# manifest external-tool numeric fields).
add_executable(test_r28_t03_shm_manifest_gates test_r28_t03_shm_manifest_gates.cpp)
target_link_libraries(test_r28_t03_shm_manifest_gates PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_python_isolated
  sicnu_sdk
)
if(TARGET jsoncpp)
  target_link_libraries(test_r28_t03_shm_manifest_gates PRIVATE jsoncpp)
endif()
target_include_directories(test_r28_t03_shm_manifest_gates PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r28_t03_shm_manifest_gates)

# ---------------------------------------------------------------------------
# R29-T03: production driver assembly (WP08 live repair provider) and
# scientific:agent_session explicit typed refs (WP05). Same compile-in-
# process pattern as test_mcp_server (mcp_server.cpp is app-side).
# ---------------------------------------------------------------------------
add_executable(test_r29_t03_production_driver
  test_r29_t03_production_driver.cpp
)
target_link_libraries(test_r29_t03_production_driver PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  GDAL::GDAL
  Sicnu::agent_ops
  Sicnu::agent_ops_ui
)
if(TARGET sicnu_operators)
  target_link_libraries(test_r29_t03_production_driver PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
elseif(PkgConfig_FOUND)
  pkg_check_modules(JSONCPP QUIET jsoncpp)
  if(JSONCPP_FOUND)
    target_include_directories(test_r29_t03_production_driver PRIVATE ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(test_r29_t03_production_driver PRIVATE ${JSONCPP_LIBRARIES})
  else()
    target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
  endif()
else()
  target_link_libraries(test_r29_t03_production_driver PRIVATE jsoncpp)
endif()
target_include_directories(test_r29_t03_production_driver PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r29_t03_production_driver PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r29_t03_production_driver)
target_link_libraries(test_r29_t03_production_driver PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# --- R29-T01 registration block (science/evaluation/training/inference) ---

# --- R30-T01 registration block (science/evaluation/sampling/postprocess) ---

# R30-T01 WP01/WP02/WP03: representable confusion-matrix totals, strict
# evaluation input shapes + entries budget, stable regression metrics.
add_executable(test_r30_t01_evaluation_limits test_r30_t01_evaluation_limits.cpp)
target_link_libraries(test_r30_t01_evaluation_limits PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
)
target_include_directories(test_r30_t01_evaluation_limits PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_evaluation_limits TEST_PREFIX "test_r30_t01_evaluation_limits::")

# R30-T01 WP04/WP05/WP06: cancellable bounded-window rasterization,
# candidate-budget admission, span reads, failure-state closure.
add_executable(test_r30_t01_sampling_budget test_r30_t01_sampling_budget.cpp)
target_link_libraries(test_r30_t01_sampling_budget PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_r30_t01_sampling_budget PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_sampling_budget TEST_PREFIX "test_r30_t01_sampling_budget::")

# R30-T01 WP08/WP09: cancel-aware clump + guard, global-labeling sieve
# equivalence vs the in-test legacy oracle.
add_executable(test_r30_t01_postprocess_windows test_r30_t01_postprocess_windows.cpp)
target_link_libraries(test_r30_t01_postprocess_windows PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_analysis
  ${OpenCV_LIBS}
)
target_include_directories(test_r30_t01_postprocess_windows PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_postprocess_windows TEST_PREFIX "test_r30_t01_postprocess_windows::")

# R30-T01 WP12: the three mandated E2E chains (A sampling/training/eval,
# B post-process operators + kernels + GDAL reopen, C evaluation documents).
add_executable(test_r30_t01_science_e2e test_r30_t01_science_e2e.cpp)
target_link_libraries(test_r30_t01_science_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  sicnu_operators
  Sicnu::experiment
  GDAL::GDAL
  ${OpenCV_LIBS}
  ${JSONCPP_LIBRARIES}
)
target_include_directories(test_r30_t01_science_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t01_science_e2e TEST_PREFIX "test_r30_t01_science_e2e::")

# --- end R30-T01 block ---

# R29-T01 WP02/WP03: sparse ConfusionMatrix read/mutation contracts +
# single-pass aggregation oracle.
add_executable(test_r29_t01_evaluation_boundaries test_r29_t01_evaluation_boundaries.cpp)
target_link_libraries(test_r29_t01_evaluation_boundaries PRIVATE
  Catch2::Catch2WithMain
  Sicnu::experiment
)
target_include_directories(test_r29_t01_evaluation_boundaries PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_evaluation_boundaries TEST_PREFIX "test_r29_t01_evaluation_boundaries::")

# R29-T01 WP07: multi-input feather blending — M5-mirrored known answers,
# A4 NoData contract, blended uncertainty band, typed refusals.
add_executable(test_r29_t01_multi_feather test_r29_t01_multi_feather.cpp)
target_link_libraries(test_r29_t01_multi_feather PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r29_t01_multi_feather)
target_include_directories(test_r29_t01_multi_feather PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_multi_feather TEST_PREFIX "test_r29_t01_multi_feather::")

# R29-T01 WP03: evaluation aggregation cost curve — report-only, SLOW lane.
add_executable(test_r29_t01_evaluation_bench test_r29_t01_evaluation_bench.cpp)
target_link_libraries(test_r29_t01_evaluation_bench PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment
)
target_include_directories(test_r29_t01_evaluation_bench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
add_test(NAME test_r29_t01_evaluation_bench COMMAND test_r29_t01_evaluation_bench)
set_tests_properties(test_r29_t01_evaluation_bench PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    RUN_SERIAL TRUE
    LABELS SLOW
    TIMEOUT 600)

# R29-T01 WP06: typed runtime readiness verdicts (refusal kinds + chain).
add_executable(test_r29_t01_typed_readiness test_r29_t01_typed_readiness.cpp)
target_link_libraries(test_r29_t01_typed_readiness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r29_t01_typed_readiness)
target_include_directories(test_r29_t01_typed_readiness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_typed_readiness TEST_PREFIX "test_r29_t01_typed_readiness::")

# R29-T01 WP08: REAL multi-input CPU lane — named feeds + feather blending on
# the committed two-input ONNX fixture via OpenCV DNN. Whole file gated on
# SICNU_HAS_OPENCV (absent lane = NOT_EXECUTED, never a faked provider).
add_executable(test_r29_t01_real_multi_infer test_r29_t01_real_multi_infer.cpp)
target_link_libraries(test_r29_t01_real_multi_infer PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r29_t01_real_multi_infer PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r29_t01_real_multi_infer PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r29_t01_real_multi_infer TEST_PREFIX "test_r29_t01_real_multi_infer::" TIMEOUT 600)

# R30-T02: model inference & session lifecycle — unified execution contracts
# (plan/run matrix), session identity (provider load contract + digest memo
# content probe), per-invocation forward cancellation, working-set/tile-count
# budgets, and the real E2E chains (A: two-input add + mask/morphology).
add_executable(test_r30_t02_plan_run_contracts test_r30_t02_plan_run_contracts.cpp)
target_link_libraries(test_r30_t02_plan_run_contracts PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r30_t02_plan_run_contracts)
target_include_directories(test_r30_t02_plan_run_contracts PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_plan_run_contracts TEST_PREFIX "test_r30_t02_plan_run_contracts::")

add_executable(test_r30_t02_cancel_isolation test_r30_t02_cancel_isolation.cpp)
target_link_libraries(test_r30_t02_cancel_isolation PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_operators
  ${OpenCV_LIBS}
)
target_include_directories(test_r30_t02_cancel_isolation PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_cancel_isolation TEST_PREFIX "test_r30_t02_cancel_isolation::" TIMEOUT 120)

add_executable(test_r30_t02_working_set test_r30_t02_working_set.cpp)
target_link_libraries(test_r30_t02_working_set PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_operators
  GDAL::GDAL
  ${OpenCV_LIBS}
)
sicnu_link_jsoncpp(test_r30_t02_working_set)
target_include_directories(test_r30_t02_working_set PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t02_working_set TEST_PREFIX "test_r30_t02_working_set::")

add_executable(test_r30_t02_real_e2e test_r30_t02_real_e2e.cpp)
target_link_libraries(test_r30_t02_real_e2e PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
  GDAL::GDAL
)
target_include_directories(test_r30_t02_real_e2e PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r30_t02_real_e2e PRIVATE
  TESTS_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data"
)
sicnu_discover_tests(test_r30_t02_real_e2e TEST_PREFIX "test_r30_t02_real_e2e::" TIMEOUT 600)

if(TARGET Qt6::Network)
  add_executable(test_r30_t02_session_identity test_r30_t02_session_identity.cpp)
  target_link_libraries(test_r30_t02_session_identity PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Network
    sicnu_operators
    ${OpenCV_LIBS}
  )
  target_include_directories(test_r30_t02_session_identity PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r30_t02_session_identity TEST_PREFIX "test_r30_t02_session_identity::" TIMEOUT 180)
endif()

# R29-T01 WP10: the three science scenarios (scenario 2 lives in
# test_r29_t01_real_multi_infer / test_r29_t01_multi_feather).
add_executable(test_r29_t01_science_scenarios test_r29_t01_science_scenarios.cpp)
target_link_libraries(test_r29_t01_science_scenarios PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Sicnu::experiment
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_r29_t01_science_scenarios PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r29_t01_science_scenarios TEST_PREFIX "test_r29_t01_science_scenarios::")

add_executable(test_p1_core_regressions test_p1_core_regressions.cpp)
target_link_libraries(test_p1_core_regressions PRIVATE Catch2::Catch2WithMain qgis_core)
if(WITH_EPT)
  target_compile_definitions(test_p1_core_regressions PRIVATE P1_TEST_EPT)
endif()
target_include_directories(test_p1_core_regressions PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_BINARY_DIR})
sicnu_discover_tests(test_p1_core_regressions)

add_test(NAME test_catch_forwarding
  COMMAND ${CMAKE_COMMAND}
    -DWRAPPER=${CMAKE_SOURCE_DIR}/cmake/SicnuCatchAddTests.cmake
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/catch_forwarding
    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/test_catch_forwarding.cmake)
# X-BUILD-01-F05: the script test ran without any timeout — a wedged
# execute_process inside it held the whole ctest queue forever.
set_tests_properties(test_catch_forwarding PROPERTIES TIMEOUT 120)

# ── R30-T07 (experiment reproduction / Studio / teaching) registration block ─
# Core leaf regressions: atomic bounded session IO, typed metric cells and
# bounded paging, submitted-design identity, ledger object/course checks,
# durable teaching drafts and guarded local feedback delivery. Qt Core only —
# no QGIS GUI host, no shell target needed.
add_executable(test_r30_t07_core
  test_r30_t07_core.cpp
)
target_link_libraries(test_r30_t07_core PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::experiment_studio
  Sicnu::study
  Sicnu::teaching
  Sicnu::teaching_admin
  Sicnu::Platform
  Sicnu::experiment
)
target_include_directories(test_r30_t07_core PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r30_t07_core)
set_target_properties(test_r30_t07_core PROPERTIES AUTOMOC OFF)
sicnu_discover_tests(test_r30_t07_core TIMEOUT 300 TEST_PREFIX "test_r30_t07_core::")

# GUI wiring regressions: real dock controls, real stores and real label
# schemas. Only the two T07-owned UI translation units are compiled in.
add_executable(test_r30_t07_gui
  test_r30_t07_gui.cpp
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/experiment_studio_dock.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/study_thread_registry.h
  ${CMAKE_SOURCE_DIR}/src/app/experiment_studio/sensitivity_chart_widget.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/dataset_experiment_panel.h
)
target_link_libraries(test_r30_t07_gui PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r30_t07_gui PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::experiment_studio_live
  Sicnu::dataset
  Sicnu::experiment
  Sicnu::experiment_studio
  sicnu_operators
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_r30_t07_gui PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r30_t07_gui)
set_target_properties(test_r30_t07_gui PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r30_t07_gui TIMEOUT 300 TEST_PREFIX "test_r30_t07_gui::")
target_link_libraries(test_r30_t07_gui PRIVATE
  test_fixture_experiment_studio
)

# ── end R30-T07 registration block ─────────────────────────────────────────

# ── R31-T01 compute/data/execution result-contract registration block ──
add_executable(test_r31_t01_result_semantics test_r31_t01_result_semantics.cpp)
target_link_libraries(test_r31_t01_result_semantics PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_r31_t01_result_semantics PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r31_t01_result_semantics)
sicnu_discover_tests(test_r31_t01_result_semantics TIMEOUT 300 TEST_PREFIX "test_r31_t01_result_semantics::")
sicnu_add_test(test_r31_t01_workflow_resume TEST_PREFIX "test_r31_t01_workflow_resume::" TIMEOUT 300)
target_link_libraries(test_r31_t01_workflow_resume PRIVATE sicnu_runtime Qt6::Test)
if(TARGET Qt6::Network)
  add_executable(test_r31_t01_model_identity test_r31_t01_model_identity.cpp)
  target_link_libraries(test_r31_t01_model_identity PRIVATE
    Catch2::Catch2WithMain
    Qt6::Core
    Qt6::Network
    sicnu_operators
    ${OpenCV_LIBS}
  )
  target_include_directories(test_r31_t01_model_identity PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/tests
    ${CMAKE_BINARY_DIR}
  )
  sicnu_discover_tests(test_r31_t01_model_identity TEST_PREFIX "test_r31_t01_model_identity::" TIMEOUT 180)
endif()
sicnu_add_test(test_r31_t01_vrt_reuse TEST_PREFIX "test_r31_t01_vrt_reuse::" TIMEOUT 300)
target_link_libraries(test_r31_t01_vrt_reuse PRIVATE sicnu_data qgis_core GDAL::GDAL)
sicnu_add_test(test_r31_t01_vrt_nodata TEST_PREFIX "test_r31_t01_vrt_nodata::" TIMEOUT 300)
target_link_libraries(test_r31_t01_vrt_nodata PRIVATE sicnu_data qgis_core GDAL::GDAL)
sicnu_add_test(test_r31_t01_sampling_admission TEST_PREFIX "test_r31_t01_sampling_admission::" TIMEOUT 300)
target_link_libraries(test_r31_t01_sampling_admission PRIVATE qgis_analysis GDAL::GDAL Qt6::Core)
# R31-T01 WP04: output identity across commit / cache-hit — reconcile
# convergence for externally-broken records, unchanged-hit stability, kind
# refusal, and the finalize-manifest content gate on marker hits.
add_executable(test_r31_t01_output_recovery test_r31_t01_output_recovery.cpp)
target_link_libraries(test_r31_t01_output_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  sicnu_data
  GDAL::GDAL
)
target_include_directories(test_r31_t01_output_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_r31_t01_output_recovery)
sicnu_discover_tests(test_r31_t01_output_recovery TIMEOUT 300 TEST_PREFIX "test_r31_t01_output_recovery::")
# ── end R31-T01 registration block ──

# ── R30-T06: Qt/QGIS workbench + cartography (F1 group zoom, F2 history parity) ──
# Track-owned targets only; no existing target is renamed or reformatted.
add_executable(test_r30_t06_history_action_parity
  test_r30_t06_history_action_parity.cpp
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_panel.h
  ${CMAKE_SOURCE_DIR}/src/app/workbench/processing_history_model.h
)
target_link_libraries(test_r30_t06_history_action_parity PRIVATE
  test_fixture_workbench_shell
)

target_link_libraries(test_r30_t06_history_action_parity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_task_center
  sicnu_workflow
  sicnu_data
)
target_include_directories(test_r30_t06_history_action_parity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r30_t06_history_action_parity PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r30_t06_history_action_parity TIMEOUT 120 TEST_PREFIX "test_r30_t06_history::")

qt_add_executable(test_r30_t06_group_zoom
  test_r30_t06_group_zoom.cpp
)

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r30_t06_group_zoom PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  Sicnu::qgis_display
  GDAL::GDAL
)
target_include_directories(test_r30_t06_group_zoom PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r30_t06_group_zoom TIMEOUT 120 TEST_PREFIX "test_r30_t06_group::")

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r30_t06_group_zoom PRIVATE
  test_fixture_layer_tree_menu
)
# Managed Python tasks through the real product MCP/TaskCenter/asset seam.
add_executable(test_python_agent_mvp
  test_python_agent_mvp.cpp
)
target_link_libraries(test_python_agent_mvp PRIVATE
  Catch2::Catch2WithMain Qt6::Core Qt6::Gui Qt6::Widgets
  qgis_core qgis_gui sicnu_processing sicnu_task_center sicnu_data
  sicnu_agent sicnu_operators Sicnu::experiment Sicnu::experiment_bridge
  Sicnu::agent_ops GDAL::GDAL
)
target_include_directories(test_python_agent_mvp PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_python_agent_mvp PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# #2106: CI executes this binary directly as build/test_python_agent_mvp;
# without an explicit output directory it lands in <build>/tests/ and the
# step cannot find it. The 15-minute TIMEOUT is minutes-scale coverage, so
# its discovered cases carry the SLOW tier label instead of default FAST.
set_target_properties(test_python_agent_mvp PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
set_target_properties(test_python_agent_mvp PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_python_agent_mvp TIMEOUT 900 LABELS SLOW TEST_PREFIX "test_python_agent_mvp::")

target_link_libraries(test_python_agent_mvp PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# #2106: 2200 s is a full-scale session — LONG_RUN tier per TEST_INFRA.md.
sicnu_add_test(test_python_agent_gui_delivery TIMEOUT 2200 LABELS LONG_RUN RUN_SERIAL TRUE TEST_PREFIX "python_gui::")
target_link_libraries(test_python_agent_gui_delivery PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language)
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
# pi-p4-p5-acceptance-default: the staged host-Node Pi acceptance fixture needs
# the same staged-prefix inputs as test_r31_t02_gui (source dir, recipe digest,
# host node path).
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}")
# pi-sdk-1-10-and-fixture-sync: the acceptance fixture reads the pinned Pi
# versions from their single sources at configure time (pi/product-runtime/
# version.mjs exports; vendor/node/runtime.lock.json) instead of drifted
# literals. An unparsable pin fails the configure, and CMAKE_CONFIGURE_DEPENDS
# re-runs it when either source moves.
file(READ "${CMAKE_SOURCE_DIR}/pi/product-runtime/version.mjs" _sicnu_pi_fixture_version_mjs)
string(REGEX MATCH "PI_VERSION = \"([0-9]+\\.[0-9]+\\.[0-9]+)\"" _sicnu_pi_fixture_version_match "${_sicnu_pi_fixture_version_mjs}")
if(NOT _sicnu_pi_fixture_version_match)
  message(FATAL_ERROR "Cannot read the pinned Pi version from pi/product-runtime/version.mjs")
endif()
file(READ "${CMAKE_SOURCE_DIR}/vendor/node/runtime.lock.json" _sicnu_pi_fixture_node_lock)
string(JSON _sicnu_pi_fixture_node_version GET "${_sicnu_pi_fixture_node_lock}" node_version)
if(NOT _sicnu_pi_fixture_node_version)
  message(FATAL_ERROR "Cannot read the pinned Node version from vendor/node/runtime.lock.json")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/pi/product-runtime/version.mjs"
  "${CMAKE_SOURCE_DIR}/vendor/node/runtime.lock.json")
target_compile_definitions(test_python_agent_gui_delivery PRIVATE
  # REGEX MATCH stores the whole match; the pinned literal is group 1.
  SICNU_PI_SDK_VERSION="${CMAKE_MATCH_1}"
  SICNU_PI_NODE_VERSION="${_sicnu_pi_fixture_node_version}")
find_program(_p4_acceptance_host_node NAMES node)
if(_p4_acceptance_host_node)
  file(TO_CMAKE_PATH "${_p4_acceptance_host_node}" _p4_acceptance_host_node_path)
  target_compile_definitions(test_python_agent_gui_delivery PRIVATE
    SICNU_TEST_HOST_NODE_EXECUTABLE="${_p4_acceptance_host_node_path}")
endif()
add_dependencies(test_python_agent_gui_delivery sicnu_i18n)

# pi-sdk-1-12-and-acceptance-closure-202612: the P5 visible-row harness
# (result-card show-on-map click, application-level exit/reopen, bilingual
# error dialog and Python task titles) is phase-selected per process via
# SICNU_PI_P5_VISIBLE_* env vars; the release probe drives it as the extra
# per-language delivery processes and enforces its screenshot inventory.
# Same staged-prefix and pinned-version inputs as the four-way harness above.
sicnu_add_test(test_pi_p5_visible_rows TIMEOUT 2200 LABELS LONG_RUN RUN_SERIAL TRUE TEST_PREFIX "visible_rows::")
# The show-on-map proof constructs a real ActiveViewHost and the task-title
# proof the real Task Center (RsJobPanel). Both live in the app shell static
# library the product executable links (sicnu_geo_rs_shell) — the SAME link
# test_workbench_full_shell_lifecycle uses, no embedded TU copy; the project
# data/display authorities come from Sicnu::qgis_display.
target_link_libraries(test_pi_p5_visible_rows PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language Sicnu::qgis_display sicnu_geo_rs_shell)
target_compile_definitions(test_pi_p5_visible_rows PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations"
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}"
  SICNU_PI_SDK_VERSION="${CMAKE_MATCH_1}"
  SICNU_PI_NODE_VERSION="${_sicnu_pi_fixture_node_version}")
add_dependencies(test_pi_p5_visible_rows sicnu_i18n)

add_executable(test_python_runtime_selection test_python_runtime_selection.cpp)
target_link_libraries(test_python_runtime_selection PRIVATE
  Catch2::Catch2WithMain sicnu_operators Qt6::Core)
sicnu_discover_tests(test_python_runtime_selection TIMEOUT 30 TEST_PREFIX "python_runtime::")

add_test(NAME test_python_runtime_packaging
  COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_python_runtime_packaging.py")
set_tests_properties(test_python_runtime_packaging PROPERTIES TIMEOUT 30 LABELS FAST)

# pi-p4-p5-acceptance-default: real-model P4 gate. Default-skip (exit 0 with a
# skip message) unless SICNU_PI_P4_REAL=1; a gated run drives one real-model
# acceptance pass through scripts/pi_p4_acceptance.py.
add_test(NAME test_pi_p4_real_model
  COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_pi_p4_real_model.py")
set_tests_properties(test_pi_p4_real_model PROPERTIES TIMEOUT 3600 LABELS LONG_RUN RUN_SERIAL TRUE)

if(Python_EXECUTABLE)
  add_executable(test_python_process_limits test_python_process_limits.cpp)
  target_link_libraries(test_python_process_limits PRIVATE Catch2::Catch2WithMain sicnu_sdk)
  file(TO_CMAKE_PATH "${Python_EXECUTABLE}" _python_mvp_interpreter)
  target_compile_definitions(test_python_process_limits PRIVATE SICNU_TEST_PYTHON_EXECUTABLE="${_python_mvp_interpreter}")
  sicnu_discover_tests(test_python_process_limits TIMEOUT 60 TEST_PREFIX "test_python_process_limits::")
endif()

# R31-T03 WP02/WP16/WP18 — desktop workbench, post-process cancellation and
# bilingual guide. Independent target block; no existing block is modified.
add_executable(test_r31_t03_desktop_delivery
  test_r31_t03_desktop_delivery.cpp
)
target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  Qt6::Concurrent
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_jobs
  sicnu_operators
  Sicnu::qgis_display
  Sicnu::Geospatial
  GDAL::GDAL
  sicnu_ui_language
)
target_include_directories(test_r31_t03_desktop_delivery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/tests
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r31_t03_desktop_delivery PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
set_target_properties(test_r31_t03_desktop_delivery PROPERTIES AUTOMOC ON)
sicnu_link_jsoncpp(test_r31_t03_desktop_delivery)
add_dependencies(test_r31_t03_desktop_delivery sicnu_i18n)
sicnu_discover_tests(test_r31_t03_desktop_delivery
  TIMEOUT 300 RUN_SERIAL TRUE
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r31_t03_desktop_delivery::")

target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_r31_t03_desktop_delivery PRIVATE
  test_fixture_dialog_forms
)
add_executable(test_r31_t03_post_process_cancel
  test_r31_t03_post_process_cancel.cpp
  test_r31_t03_post_process_cancel_main.cpp
)
target_link_libraries(test_r31_t03_post_process_cancel PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_r31_t03_post_process_cancel PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/classification
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r31_t03_post_process_cancel PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r31_t03_post_process_cancel
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r31_t03_post_process_cancel::")

target_link_libraries(test_r31_t03_post_process_cancel PRIVATE
  test_fixture_dialog_forms
)

add_test(NAME test_r31_t03_guide_packaging
  COMMAND "${Python_EXECUTABLE}"
          "${CMAKE_SOURCE_DIR}/tests/test_r31_t03_guide_packaging.py"
          --source-dir "${CMAKE_SOURCE_DIR}"
          --binary-dir "${CMAKE_BINARY_DIR}"
          --manifest "${CMAKE_BINARY_DIR}/r31_t03_guide_manifest.json")
set_tests_properties(test_r31_t03_guide_packaging PROPERTIES
  TIMEOUT 60 LABELS FAST)

# R32-T06 WP05/WP06: chart-spec shape validation and non-spatial symbology
# refusal, exercised through the real registry, the real renderer and real PNG
# output.
qt_add_executable(test_r32_t06_chart_and_symbology
  test_r32_t06_chart_and_symbology.cpp
)
target_link_libraries(test_r32_t06_chart_and_symbology PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
if(TARGET jsoncpp)
  target_link_libraries(test_r32_t06_chart_and_symbology PRIVATE jsoncpp)
endif()
target_include_directories(test_r32_t06_chart_and_symbology PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r32_t06_chart_and_symbology
  TIMEOUT 180
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r32_t06_")

# R32-T06 WP03 (#2083): the disabled-command reason must resolve through the
# context lupdate emitted, checked against the catalog the product builds.
# Compiles the pure availability layer directly (same recipe as
# test_selection_context) so the case stays cheap and self-contained.
add_executable(test_r32_t06_selection_context_i18n
  test_r32_t06_selection_context_i18n.cpp
)

target_link_libraries(test_r32_t06_selection_context_i18n PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r32_t06_selection_context_i18n PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
)
target_include_directories(test_r32_t06_selection_context_i18n PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_r32_t06_selection_context_i18n PRIVATE
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations"
)
set_target_properties(test_r32_t06_selection_context_i18n PROPERTIES AUTOMOC ON)
add_dependencies(test_r32_t06_selection_context_i18n sicnu_i18n)
sicnu_discover_tests(test_r32_t06_selection_context_i18n
  TIMEOUT 120
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  TEST_PREFIX "r32_t06_i18n::")

# R31-T02 Pi, managed Python & agent product closure verification tests.
sicnu_add_test(test_r31_t02_core TEST_PREFIX "r31_t02::")
target_link_libraries(test_r31_t02_core PRIVATE sicnu_sdk GDAL::GDAL Qt6::Network)
if(Python_EXECUTABLE)
  file(TO_CMAKE_PATH "${Python_EXECUTABLE}" _r31_t02_python_exe)
  target_compile_definitions(test_r31_t02_core PRIVATE SICNU_TEST_PYTHON_EXECUTABLE="${_r31_t02_python_exe}")
endif()

find_program(_r31_t02_host_node NAMES node)
sicnu_add_test(test_r31_t02_gui TIMEOUT 600 RUN_SERIAL TRUE TEST_PREFIX "r31_t02_gui::")
target_link_libraries(test_r31_t02_gui PRIVATE GDAL::GDAL Qt6::Network sicnu_ui_language)
target_compile_definitions(test_r31_t02_gui PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  SICNU_PI_RECIPE_DIGEST="${SICNU_PI_RECIPE_DIGEST}"
  SICNU_TEST_TRANSLATIONS_DIR="${CMAKE_BINARY_DIR}/resources/translations")
if(_r31_t02_host_node)
  file(TO_CMAKE_PATH "${_r31_t02_host_node}" _r31_t02_host_node_path)
  target_compile_definitions(test_r31_t02_gui PRIVATE SICNU_TEST_HOST_NODE_EXECUTABLE="${_r31_t02_host_node_path}")
endif()
add_dependencies(test_r31_t02_gui sicnu_i18n)
# ── R32-T05: Agent/Pi/managed-Python/SDK-plugin runtime regressions ──
sicnu_add_test(test_r32_t05_agent_dock TEST_PREFIX "r32_t05_dock::")
target_link_libraries(test_r32_t05_agent_dock PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)

# pi-p4-p5-acceptance-default: backend default/switchability oracle (D10/D12).
sicnu_add_test(test_agent_backend_default TIMEOUT 300 TEST_PREFIX "agent_backend::")
target_link_libraries(test_agent_backend_default PRIVATE
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)

# P5 release probe report contract: the Linux (.sh) and Windows (.ps1) probe
# forms must share one report schema, field set, step names and exit-code
# semantics (pi-acceptance-host-agnostic-202612 WP-C). Reads the two scripts
# as text; links no production library.
sicnu_add_source_contract_test(test_pi_p5_probe_schema)


add_executable(test_r32_t05_ops_sdk test_r32_t05_ops_sdk.cpp)
target_link_libraries(test_r32_t05_ops_sdk PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
  sicnu_sdk
  Sicnu::Geospatial
)
sicnu_discover_tests(test_r32_t05_ops_sdk TEST_PREFIX "r32_t05_ops::")

# R33-T06 WP02/WP03/WP04/WP05: preview generation identity (a file replaced
# mid-render is never cached, or answered, under the new identity), the
# non-finite display rule (±Inf/NaN are display misses, never range inputs)
# and the bounded pending-request contract under a selection burst.
# Compiles the service directly — same pattern as test_asset_preview_service —
# so the target does not pull the whole application.
add_executable(test_r33_t06_preview_identity
  test_r33_t06_preview_identity.cpp
)
target_link_libraries(test_r33_t06_preview_identity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Concurrent
  qgis_core
  qgis_gui
  Sicnu::Geospatial
  GDAL::GDAL
)
target_include_directories(test_r33_t06_preview_identity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t06_preview_identity PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t06_preview_identity)

target_link_libraries(test_r33_t06_preview_identity PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# ── R33-T02: model runtime admission & wire typing boundaries ──
# WP01: GPU session pool checked admission (Qt-free leaf, fake backend).
sicnu_add_test(test_r33_t02_gpu_pool_budget TEST_PREFIX "r33_t02_gpu::" TIMEOUT 120)
target_link_libraries(test_r33_t02_gpu_pool_budget PRIVATE sicnu_runtime)

# WP09/WP10: provider wire protocol typing + pre-decode admission, verified
# at the codec layer and through the real HTTP loopback / Python worker
# consumers (same registry seam as test_provider_http/python).
if(SICNU_HAS_OPENCV AND OpenCV_FOUND)
    add_executable(test_r33_t02_wire_admission test_r33_t02_wire_admission.cpp)
    target_link_libraries(test_r33_t02_wire_admission PRIVATE
        Catch2::Catch2WithMain
        Qt6::Core
        Qt6::Network
        qgis_core
        sicnu_processing
        sicnu_task_center
        sicnu_operators
        ${OpenCV_LIBS}
    )
    sicnu_link_jsoncpp(test_r33_t02_wire_admission)
    target_include_directories(test_r33_t02_wire_admission PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/tests
        ${CMAKE_BINARY_DIR}
    )
    sicnu_discover_tests(test_r33_t02_wire_admission TEST_PREFIX "r33_t02_wire::" SKIP_RETURN_CODE 77)
endif()

# ── R33-T05: AgentOps/Mission persistence, recovery and delivery gates ──
# Four self-contained targets; each pins one first-batch work package
# (WP02 paging contract, WP05/WP06 journal seq + compaction evidence,
# WP08/WP09 bounded sidecar reads + same-byte last-good, WP11/WP13 fault
# redaction + claim trust gates).

# WP02: Qt model contract under QAbstractItemModelTester (Qt Core + Test).
add_executable(test_r33_t05_mission_paging
  test_r33_t05_mission_paging.cpp
)
target_link_libraries(test_r33_t05_mission_paging PRIVATE
  Catch2::Catch2WithMain
  test_fixture_workbench_shell
  Qt6::Core
  Qt6::Test
)
target_include_directories(test_r33_t05_mission_paging PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t05_mission_paging PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t05_mission_paging TEST_PREFIX "r33_t05_paging::")

# Standalone Qt-tester reproduction also lives at
# tests/probes/r33_t05_modeltester (out-of-tree cmake). Building the same
# TU here puts it in compile_commands.json so the changed-file clang-tidy
# lane can resolve <QAbstractItemModelTester>. Not registered with ctest:
# the probe is a manual repro and some modes intentionally abort.
add_executable(r33_t05_modeltester_probe
  probes/r33_t05_modeltester/main.cpp)
target_link_libraries(r33_t05_modeltester_probe PRIVATE
  Qt6::Core
  Qt6::Test
)

# WP05/WP06: journal seq-space edges and compaction evidence (pure C++).
add_executable(test_r33_t05_journal_bounds test_r33_t05_journal_bounds.cpp)
target_link_libraries(test_r33_t05_journal_bounds PRIVATE
  Catch2::Catch2WithMain
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
)
sicnu_discover_tests(test_r33_t05_journal_bounds TEST_PREFIX "r33_t05_journal::")

# WP08/WP09: bounded sidecar reads + last-good same-byte rotation (same
# source pairing as test_mission_runtime_store).
add_executable(test_r33_t05_sidecar_recovery
  test_r33_t05_sidecar_recovery.cpp
)

target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE
  test_fixture_workbench_shell
)
target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  Sicnu::Platform
)
if(TARGET jsoncpp)
  target_link_libraries(test_r33_t05_sidecar_recovery PRIVATE jsoncpp)
endif()
target_include_directories(test_r33_t05_sidecar_recovery PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_r33_t05_sidecar_recovery PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_r33_t05_sidecar_recovery TEST_PREFIX "r33_t05_sidecar::")

# WP11/WP13: fault-slot redaction + delivery claim trust gates.
add_executable(test_r33_t05_redaction_delivery test_r33_t05_redaction_delivery.cpp)
target_link_libraries(test_r33_t05_redaction_delivery PRIVATE
  Catch2::Catch2WithMain
  sicnu_agent_ops
)
sicnu_discover_tests(test_r33_t05_redaction_delivery TEST_PREFIX "r33_t05_redact::")

# ── BEGIN R35-T05 ────────────────────────────────────────────────────────────
# R35-T05 (agent runtime) append-only block: request identity and input bounds
# on the worker daemon / SHM channel (per-call proxy ids, strict complete-line
# UTF-8, header-authoritative shm mount, JSON reply budget) and the SSE
# transport tail bound. The C++ bounds test mirrors the r28-t03 SHM gates.
add_executable(test_r35_t05_agent_runtime_bounds test_r35_t05_agent_runtime_bounds.cpp)
target_link_libraries(test_r35_t05_agent_runtime_bounds PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_python_isolated
)
target_include_directories(test_r35_t05_agent_runtime_bounds PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t05_agent_runtime_bounds TEST_PREFIX "r35_t05_bounds::")

if(Python_EXECUTABLE)
  add_test(NAME r35_t05_worker_daemon_identity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/test_r35_t05_worker_daemon_identity.py)
  set_tests_properties(r35_t05_worker_daemon_identity PROPERTIES TIMEOUT 180)
  sicnu_set_test_env(r35_t05_worker_daemon_identity)
endif()
# ── END R35-T05 ──────────────────────────────────────────────────────────────
# R35-T01 WP02–WP06: PCA/MNF parameter domains, MAD uninformative states,
# VCA valid-spectrum set, PPI exactly-requested contract, FCLS finite QA rows.
add_executable(test_r35_t01_science_validity test_r35_t01_science_validity.cpp)
target_link_libraries(test_r35_t01_science_validity PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r35_t01_science_validity PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t01_science_validity TEST_PREFIX "r35_t01_science::")

# R35-T01 WP01: Landsat C2L2 SR_Bn band identity binds MTL reflectance stamps.
add_executable(test_r35_t01_landsat_affine test_r35_t01_landsat_affine.cpp)
target_link_libraries(test_r35_t01_landsat_affine PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Test
  qgis_core
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_r35_t01_landsat_affine PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_r35_t01_landsat_affine TEST_PREFIX "r35_t01_landsat::")

# Presentation-only composer: intentionally independent of QGIS / execution.
add_executable(test_agent_prompt_edit test_agent_prompt_edit.cpp)
set_target_properties(test_agent_prompt_edit PROPERTIES AUTOMOC ON)
target_include_directories(test_agent_prompt_edit PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_agent_prompt_edit PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME test_agent_prompt_edit COMMAND test_agent_prompt_edit)
set_tests_properties(test_agent_prompt_edit PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "FAST" TIMEOUT 30)

# Tool feedback is read-only and independently testable without a model/host.
add_executable(test_agent_tool_call_card test_agent_tool_call_card.cpp)
set_target_properties(test_agent_tool_call_card PROPERTIES AUTOMOC ON)
target_include_directories(test_agent_tool_call_card PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(test_agent_tool_call_card PRIVATE Qt6::Widgets Qt6::Test)
add_test(NAME test_agent_tool_call_card COMMAND test_agent_tool_call_card)
set_tests_properties(test_agent_tool_call_card PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS "FAST" TIMEOUT 30)

# =========================================================================
# tier=platform lane (#1682, goal-01 foundation-hardening R1).
#
# Selected by `ctest -L tier=platform` from the windows-test-tier job in
# ci.yml and the macos-test-tier job in platform-tests-optin.yml. Registered
# as MONOLITHIC aliases on purpose: catch_discover_tests' TEST_PROPERTIES
# channel splits an escaped multi-label value when it generates the per-case
# file (the additive label lands as a separate token — verified in R1), while
# add_test + set_tests_properties sets LABELS exactly. The per-case
# discovery above is untouched, so existing lanes and case-name regexes keep
# working; the aliases are additive and bounded to five cross-platform-
# sensitive binaries.
# =========================================================================
function(sicnu_add_platform_tier_alias NAME)
  add_test(NAME platform_tier_${NAME} COMMAND ${NAME})
  set_tests_properties(platform_tier_${NAME} PROPERTIES
    LABELS "FAST;tier=platform"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 600)
  # Parity with sicnu_discover_tests: sanitizer lanes suppress leak checks on
  # discovered cases; the aliases must not diverge (review P2-2).
  if(ENABLE_SANITIZERS)
    set_tests_properties(platform_tier_${NAME} PROPERTIES
      ENVIRONMENT_MODIFICATION "LSAN_OPTIONS=set:detect_leaks=0")
  endif()
endfunction()
sicnu_add_platform_tier_alias(test_platform_portability)
sicnu_add_platform_tier_alias(test_portability_source_contract)
sicnu_add_platform_tier_alias(test_plugin_host_process)
sicnu_add_platform_tier_alias(test_workflow_run_lock_r4)
target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_workflow_narrow
)

target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_fault_registry
)

target_link_libraries(test_workflow_run_lock_r4 PRIVATE
  test_fixture_atomic_fs
)

sicnu_add_platform_tier_alias(test_agent_ops_ui_smoke)
# #2833: without this alias the macOS tier3 step never executed the 12
# cli_batch cases — the ctest regex matched a Catch2 TAG, not any test name.
sicnu_add_platform_tier_alias(test_cli_batch_manifest)

# =========================================================================
# goal-01 foundation-hardening (R2+): swarm P2 regression cases, issue #2163
# family. One binary per topic family; each case pins the master defect it
# contradicts (red) and the fixed contract (green). See
# .planning/foundation-hardening-202612/EVIDENCE.md for the round ledger.
# =========================================================================
add_executable(test_agent_swarm_p2_data_platform test_agent_swarm_p2_data_platform.cpp)
target_link_libraries(test_agent_swarm_p2_data_platform PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  Sicnu::dataset
  Sicnu::experiment
  SQLite::SQLite3
)
target_include_directories(test_agent_swarm_p2_data_platform PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_data_platform PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_data_platform TEST_PREFIX "test_agent_swarm_p2_data_platform::")

add_executable(test_agent_swarm_p2_harness test_agent_swarm_p2_harness.cpp)
target_link_libraries(test_agent_swarm_p2_harness PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
sicnu_link_jsoncpp(test_agent_swarm_p2_harness)
target_include_directories(test_agent_swarm_p2_harness PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_harness PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_harness TEST_PREFIX "test_agent_swarm_p2_harness::")

add_executable(test_agent_swarm_p2_spatial_tools test_agent_swarm_p2_spatial_tools.cpp)
target_link_libraries(test_agent_swarm_p2_spatial_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_agent_swarm_p2_spatial_tools)
target_include_directories(test_agent_swarm_p2_spatial_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_spatial_tools PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_spatial_tools TEST_PREFIX "test_agent_swarm_p2_spatial_tools::")

add_executable(test_agent_swarm_p2_agentbench test_agent_swarm_p2_agentbench.cpp)
target_link_libraries(test_agent_swarm_p2_agentbench PRIVATE
  Catch2::Catch2WithMain
  sicnu_agentbench
)
sicnu_link_jsoncpp(test_agent_swarm_p2_agentbench)
target_include_directories(test_agent_swarm_p2_agentbench PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_agentbench PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_agentbench TEST_PREFIX "test_agent_swarm_p2_agentbench::")

add_executable(test_agent_swarm_p2_tool_catalog test_agent_swarm_p2_tool_catalog.cpp)
target_link_libraries(test_agent_swarm_p2_tool_catalog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_agent_swarm_p2_tool_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_tool_catalog PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_tool_catalog TEST_PREFIX "test_agent_swarm_p2_tool_catalog::")

add_executable(test_processing_swarm_p2_registration test_processing_swarm_p2_registration.cpp)
target_link_libraries(test_processing_swarm_p2_registration PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_processing_swarm_p2_registration PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_registration PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_registration TEST_PREFIX "test_processing_swarm_p2_registration::")

add_executable(test_processing_swarm_p2_otb test_processing_swarm_p2_otb.cpp)
target_link_libraries(test_processing_swarm_p2_otb PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_otb PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_otb PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_otb TEST_PREFIX "test_processing_swarm_p2_otb::")

add_executable(test_processing_swarm_p2_cli test_processing_swarm_p2_cli.cpp)
target_link_libraries(test_processing_swarm_p2_cli PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_cli PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_cli PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_cli TEST_PREFIX "test_processing_swarm_p2_cli::")

add_executable(test_operators_swarm_p2_model_catalog test_operators_swarm_p2_model_catalog.cpp)
target_link_libraries(test_operators_swarm_p2_model_catalog PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_operators_swarm_p2_model_catalog)
target_include_directories(test_operators_swarm_p2_model_catalog PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_model_catalog PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_model_catalog TEST_PREFIX "test_operators_swarm_p2_model_catalog::")

add_executable(test_knowledge_schema_drift test_knowledge_schema_drift.cpp)
target_link_libraries(test_knowledge_schema_drift PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_knowledge_schema_drift)
target_include_directories(test_knowledge_schema_drift PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_knowledge_schema_drift PRIVATE SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_knowledge_schema_drift TEST_PREFIX "knowledge_drift::")

add_executable(test_operators_swarm_p2_schema test_operators_swarm_p2_schema.cpp)
target_link_libraries(test_operators_swarm_p2_schema PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_operators
)
sicnu_link_jsoncpp(test_operators_swarm_p2_schema)
target_include_directories(test_operators_swarm_p2_schema PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_schema PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_schema TEST_PREFIX "test_operators_swarm_p2_schema::")

add_executable(test_operators_swarm_p2_misc test_operators_swarm_p2_misc.cpp)
target_link_libraries(test_operators_swarm_p2_misc PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_operators_swarm_p2_misc)
target_include_directories(test_operators_swarm_p2_misc PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_operators_swarm_p2_misc PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_operators_swarm_p2_misc TEST_PREFIX "test_operators_swarm_p2_misc::")

add_executable(test_processing_swarm_p2_sar test_processing_swarm_p2_sar.cpp)
target_link_libraries(test_processing_swarm_p2_sar PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_processing_swarm_p2_sar)
target_include_directories(test_processing_swarm_p2_sar PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_sar PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_sar TEST_PREFIX "test_processing_swarm_p2_sar::")

add_executable(test_agent_swarm_p2_tools test_agent_swarm_p2_tools.cpp)
target_link_libraries(test_agent_swarm_p2_tools PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
target_include_directories(test_agent_swarm_p2_tools PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_tools PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_tools TEST_PREFIX "test_agent_swarm_p2_tools::")

add_executable(test_processing_swarm_p2_vector test_processing_swarm_p2_vector.cpp)
target_link_libraries(test_processing_swarm_p2_vector PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_processing
)
target_include_directories(test_processing_swarm_p2_vector PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_vector PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_vector TEST_PREFIX "test_processing_swarm_p2_vector::")

add_executable(test_agent_swarm_p2_mapspec test_agent_swarm_p2_mapspec.cpp)
target_link_libraries(test_agent_swarm_p2_mapspec PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_agent
)
sicnu_link_jsoncpp(test_agent_swarm_p2_mapspec)
target_include_directories(test_agent_swarm_p2_mapspec PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_agent_swarm_p2_mapspec PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_agent_swarm_p2_mapspec TEST_PREFIX "test_agent_swarm_p2_mapspec::")

add_executable(test_app_swarm_p2_georef test_app_swarm_p2_georef.cpp)
target_link_libraries(test_app_swarm_p2_georef PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_p2_georef PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_app_swarm_p2_georef PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_app_swarm_p2_georef TEST_PREFIX "test_app_swarm_p2_georef::")

add_executable(test_processing_swarm_p2_r8 test_processing_swarm_p2_r8.cpp)
target_link_libraries(test_processing_swarm_p2_r8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  sicnu_processing
  sicnu_operators
  sicnu_runtime
  GDAL::GDAL
)
sicnu_link_jsoncpp(test_processing_swarm_p2_r8)
target_include_directories(test_processing_swarm_p2_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_processing_swarm_p2_r8 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_swarm_p2_r8 TEST_PREFIX "test_processing_swarm_p2_r8::")

add_executable(test_geospatial_swarm_p2_probe test_geospatial_swarm_p2_probe.cpp)
target_link_libraries(test_geospatial_swarm_p2_probe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
)
sicnu_link_jsoncpp(test_geospatial_swarm_p2_probe)
target_include_directories(test_geospatial_swarm_p2_probe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_geospatial_swarm_p2_probe PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_geospatial_swarm_p2_probe TEST_PREFIX "test_geospatial_swarm_p2_probe::")

add_executable(test_geospatial_swarm_p2_products test_geospatial_swarm_p2_products.cpp)
target_link_libraries(test_geospatial_swarm_p2_products PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
)
sicnu_link_jsoncpp(test_geospatial_swarm_p2_products)
target_include_directories(test_geospatial_swarm_p2_products PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_geospatial_swarm_p2_products PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_geospatial_swarm_p2_products TEST_PREFIX "test_geospatial_swarm_p2_products::")

# Issue sweep 2026-12-07: analysis-cluster regression cases (cluster W1-07).
# Registration cloned from test_segment_features (same libraries/includes).
add_executable(test_analysis_swarm_w1_07 test_analysis_swarm_w1_07.cpp)
target_link_libraries(test_analysis_swarm_w1_07 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  qgis_core
  qgis_analysis
  GDAL::GDAL
)
target_include_directories(test_analysis_swarm_w1_07 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
if(SICNU_HAS_OPENCV)
  target_link_libraries(test_analysis_swarm_w1_07 PRIVATE ${OpenCV_LIBS})
  target_include_directories(test_analysis_swarm_w1_07 PRIVATE ${OpenCV_INCLUDE_DIRS})
endif()
sicnu_discover_tests(test_analysis_swarm_w1_07)

# Issue sweep 2026-12-07: agent/cartography regression cases (cluster W1-04).
# Libraries mirror test_mapspec (its cartography fixture) with Catch2WithMain.
add_executable(test_agent_swarm_w1_04 test_agent_swarm_w1_04.cpp app_swarm_main.cpp)
set_target_properties(test_agent_swarm_w1_04 PROPERTIES AUTOMOC ON)
target_compile_definitions(test_agent_swarm_w1_04 PRIVATE
  SICNU_CARTOGRAPHY_DATA_DIR="${CMAKE_SOURCE_DIR}/data/cartography"
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_agent_swarm_w1_04 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_agent
  sicnu_operators
  sicnu_workflow
  sicnu_processing
  sicnu_task_center
)
sicnu_link_jsoncpp(test_agent_swarm_w1_04)
target_include_directories(test_agent_swarm_w1_04 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/agent
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_agent_swarm_w1_04)

# Issue sweep 2026-12-07: app-cluster regression cases (cluster W1-08).
# Registration cloned from test_app_swarm_p2_georef plus the generated
# ${CMAKE_BINARY_DIR}/src/ui include that qgsmergeattributesdialog.h needs.
add_executable(test_app_swarm_w1_08 test_app_swarm_w1_08.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_08 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_08 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_08)
sicnu_discover_tests(test_app_swarm_w1_08)

# Issue sweep 2026-12-07: agent-harness regression cases (cluster W1-05).
# sicnu_add_test already links sicnu_processing / sicnu_workflow_runtime /
# qgis_core+gui and defines CMAKE_SOURCE_DIR, which the knowledge cases need.
sicnu_add_test(test_agent_swarm_w1_05)
sicnu_link_jsoncpp(test_agent_swarm_w1_05)

# Issue sweep 2026-12-07: agent recipe/capability/case data (cluster W2b-01).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_01)

# Issue sweep 2026-12-07: cartography/help/lab data (cluster W2b-02).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_02)

# Issue sweep 2026-12-07: capability and sensor profile data (cluster W2b-03).
# JSON/source-contract cases only; keep this lane off the full qgis monolith.
sicnu_add_source_contract_test(test_buildci_swarm_w2b_03)

# Issue sweep 2026-12-07: model manifest data (cluster W2b-04).
sicnu_add_source_contract_test(test_buildci_swarm_w2b_04)

# Issue sweep 2026-12-07: pi E2E/checkpoint data (cluster W2b-05).
sicnu_add_source_contract_test(test_buildci_swarm_w2b_05)

# Issue sweep 2026-12-07: gui/processing regressions (cluster W2b-06).
sicnu_add_test(test_mixed_swarm_w2b_06)

# Issue sweep 2026-12-07: app/georeferencer regression cases (cluster W1-10).
# Registration cloned from test_app_swarm_p2_georef.
add_executable(test_app_swarm_w1_10 test_app_swarm_w1_10.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_10 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_10 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_SOURCE_DIR}/src/app/georeferencer
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_app_swarm_w1_10)
sicnu_discover_tests(test_app_swarm_w1_10)

# Issue sweep 2026-12-07: app/classification+display regression cases (W1-09).
# Registration cloned from test_r14_D_durable_writes.
add_executable(test_app_swarm_w1_09 test_app_swarm_w1_09.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_09 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  Qt6::Test
  qgis_core
  qgis_gui
  sicnu_geo_rs_shell
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  Sicnu::agent_ops
)
target_include_directories(test_app_swarm_w1_09 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
sicnu_link_jsoncpp(test_app_swarm_w1_09)
sicnu_discover_tests(test_app_swarm_w1_09)

# Issue sweep 2026-12-07: app shell/vertextool/visual-analytics cases (W1-11).
# Registration cloned from test_app_swarm_w1_08.
add_executable(test_app_swarm_w1_11 test_app_swarm_w1_11.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_11 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
)
target_include_directories(test_app_swarm_w1_11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_11)
sicnu_discover_tests(test_app_swarm_w1_11)

# Issue sweep 2026-12-07: app widgets/workbench/workflow cases (cluster W1-12).
# Registration cloned from test_app_swarm_w1_08 plus GDAL/SQLite (the cases use
# both directly).
add_executable(test_app_swarm_w1_12 test_app_swarm_w1_12.cpp app_swarm_main.cpp)
target_link_libraries(test_app_swarm_w1_12 PRIVATE
  Catch2::Catch2
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  qgis_analysis
  sicnu_geo_rs_shell
  GDAL::GDAL
  SQLite::SQLite3
)
target_include_directories(test_app_swarm_w1_12 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
  ${CMAKE_BINARY_DIR}/src/ui
)
sicnu_link_jsoncpp(test_app_swarm_w1_12)
sicnu_discover_tests(test_app_swarm_w1_12)

# Issue sweep 2026-12-07: data-governance/cache cases (cluster W1-14).
# Registration mirrors test_governance_store/test_execution_fingerprint.
sicnu_add_test(test_data_swarm_w1_14 TIMEOUT 300)
target_link_libraries(test_data_swarm_w1_14 PRIVATE
  SQLite::SQLite3
  GDAL::GDAL
)

# Issue sweep 2026-12-07: dataset/foundry/leakage/patch cases (cluster W1-15).
# Registration mirrors test_split_leakage plus SQLite (DatasetStore cases).
sicnu_add_test(test_data_swarm_w1_15 TIMEOUT 300)
target_link_libraries(test_data_swarm_w1_15 PRIVATE
  Sicnu::dataset
  SQLite::SQLite3
  GDAL::GDAL
)

# Issue sweep 2026-12-07: experiment/explain cases (cluster W1-16).
# Registration mirrors test_swarm_fix_experiment plus the studio-export lib.
sicnu_add_test(test_mixed_swarm_w1_16 TIMEOUT 300)
target_link_libraries(test_mixed_swarm_w1_16 PRIVATE
  Sicnu::experiment
  Sicnu::experiment_studio
  Sicnu::dataset
  SQLite::SQLite3
)

# Issue sweep 2026-12-07: faultlab/geospatial cases (cluster W1-17).
sicnu_add_test(test_mixed_swarm_w1_17 TIMEOUT 300)
target_link_libraries(test_mixed_swarm_w1_17 PRIVATE
  Sicnu::faultlab
  Sicnu::Geospatial
)

# Issue sweep 2026-12-07: feature-cube sidecar/band-bound cases (cluster W1-32).
sicnu_add_test(test_processing_swarm_w1_32 TIMEOUT 300)
target_link_libraries(test_processing_swarm_w1_32 PRIVATE
  GDAL::GDAL
)

# Issue sweep 2026-12-07: projected-cell-unit conversion case (cluster W1-34).
sicnu_add_test(test_processing_swarm_w1_34 TIMEOUT 300)
target_link_libraries(test_processing_swarm_w1_34 PRIVATE
  GDAL::GDAL
)

# Issue sweep 2026-12-08: lightweight static build/CI contract regressions.
# These suites inspect repository text/config only; linking the full processing
# stack would waste the shared build host and obscure the contract they guard.
function(sicnu_add_buildci_static_test NAME)
  add_executable(${NAME} ${NAME}.cpp)
  target_link_libraries(${NAME} PRIVATE Catch2::Catch2WithMain Qt6::Core)
  target_compile_definitions(${NAME} PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  sicnu_discover_tests(${NAME})
endfunction()

foreach(_sicnu_w2b_test IN ITEMS
    test_buildci_swarm_w2b_07
    test_buildci_swarm_w2b_08
    test_buildci_swarm_w2b_09
    test_buildci_swarm_w2b_10
    test_buildci_swarm_w2b_11
    test_buildci_swarm_w2b_12
    test_buildci_swarm_w2b_14
    test_buildci_swarm_w2b_15
    test_buildci_swarm_w2b_16
    test_buildci_swarm_w2b_17
    test_buildci_swarm_w2b_18
    test_buildci_swarm_w2b_19
    test_buildci_swarm_w2b_20
    test_buildci_swarm_w2b_21
    test_buildci_swarm_w2b_22
    test_buildci_swarm_w2b_23
    test_buildci_swarm_w2b_24
    test_buildci_swarm_w2b_25
    test_buildci_swarm_w2b_26
    test_buildci_swarm_w2b_27
    test_buildci_swarm_w2b_28
    test_buildci_swarm_w2b_29
    test_buildci_swarm_w2b_30
    test_buildci_swarm_w2b_31
    test_buildci_swarm_w2b_32
    test_buildci_swarm_w2b_33
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w2b_test}.cpp")
    sicnu_add_buildci_static_test(${_sicnu_w2b_test})
  endif()
endforeach()

# Issue sweep 2026-12-08: io-test registration contract case (cluster W3-23).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test_tests_swarm_w3_23.cpp")
  sicnu_add_buildci_static_test(test_tests_swarm_w3_23)
endif()

# Issue sweep 2026-12-08: longtail/Pi bridge static contract cases.
foreach(_sicnu_w4_static_test IN ITEMS
    test_mixed_swarm_w4_01
    test_data_swarm_w4_02
    test_longtail_swarm_w4_03
    test_longtail_swarm_w4_04
    test_longtail_swarm_w4_05
    test_longtail_swarm_w4_53
    test_scripts_swarm_w4_54
    test_scripts_swarm_w4_55
    test_scripts_swarm_w4_56
    test_scripts_swarm_w4_57
    test_scripts_swarm_w4_58
    test_scripts_swarm_w4_59
    test_scripts_swarm_w4_60
    test_scripts_swarm_w4_61
    test_scripts_swarm_w4_62
    test_scripts_swarm_w4_63
    test_scripts_swarm_w4_64
    test_scripts_swarm_w4_65
    test_scripts_swarm_w4_66
    test_scripts_swarm_w4_67
    test_scripts_swarm_w4_68
    test_scripts_swarm_w4_69
    test_scripts_swarm_w4_70
    test_scripts_swarm_w4_71
    test_scripts_swarm_w4_72
    test_scripts_swarm_w4_73
    test_scripts_swarm_w4_74
    test_scripts_swarm_w4_75
    test_scripts_swarm_w4_76
    test_scripts_swarm_w4_77
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w4_static_test}.cpp")
    sicnu_add_buildci_static_test(${_sicnu_w4_static_test})
  endif()
endforeach()

# #2796 executes the ELF dependency reporter against corrupt bundles: the
# script itself is the seam under test (fixture ELF files + real binary).
add_executable(test_scripts_ocr_p1_2796 test_scripts_ocr_p1_2796.cpp)
target_link_libraries(test_scripts_ocr_p1_2796 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_scripts_ocr_p1_2796 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_scripts_ocr_p1_2796 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
sicnu_discover_tests(test_scripts_ocr_p1_2796)

# W4-57 executes the generator binary rather than only scanning its source.
if(TARGET test_scripts_swarm_w4_57 AND TARGET capability_knowledge_tool)
  add_dependencies(test_scripts_swarm_w4_57 capability_knowledge_tool)
endif()

# Issue sweep 2026-12-08: production P3 regression suites. These are
# registered lazily because swarm agents create the cluster files while the
# wave is in flight; the full-stack helper matches the existing model targets
# for the affected agent/app/analysis/operator/processing/workflow units.
foreach(_sicnu_w4_production_test IN ITEMS
    test_agent_swarm_w4_06
    test_agent_swarm_w4_07
    test_agent_swarm_w4_08
    test_agent_swarm_w4_09
    test_agent_swarm_w4_10
    test_agent_swarm_w4_11
    test_agent_swarm_w4_12
    test_agent_swarm_w4_13
    test_analysis_swarm_w4_14
    test_app_swarm_w4_15
    test_app_swarm_w4_16
    test_app_swarm_w4_17
    test_app_swarm_w4_18
    test_app_swarm_w4_19
    test_app_swarm_w4_20
    test_app_swarm_w4_21
    test_app_swarm_w4_22
    test_mixed_swarm_w4_23
    test_mixed_swarm_w4_24
    test_mixed_swarm_w4_25
    test_data_swarm_w4_26
    test_data_swarm_w4_27
    test_data_swarm_w4_28
    test_experiment_swarm_w4_29
    test_mixed_swarm_w4_30
    test_geospatial_swarm_w4_31
    test_geospatial_swarm_w4_32
    test_geospatial_swarm_w4_33
    test_mixed_swarm_w4_34
    test_operators_swarm_w4_35
    test_operators_swarm_w4_36
    test_operators_swarm_w4_37
    test_mixed_swarm_w4_38
    test_operators_swarm_w4_39
    test_mixed_swarm_w4_40
    test_mixed_swarm_w4_41
    test_processing_swarm_w4_42
    test_processing_swarm_w4_43
    test_processing_swarm_w4_44
    test_processing_swarm_w4_45
    test_processing_swarm_w4_46
    test_processing_swarm_w4_47
    test_mixed_swarm_w4_48
    test_mixed_swarm_w4_49
    test_mixed_swarm_w4_50
    test_mixed_swarm_w4_51
    test_mixed_swarm_w4_52
    test_mixed_swarm_w4_78
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w4_production_test}.cpp")
    if(_sicnu_w4_production_test STREQUAL "test_agent_swarm_w4_07")
      sicnu_add_autonomy_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test MATCHES "^(test_geospatial_swarm_w4_31|test_geospatial_swarm_w4_32|test_geospatial_swarm_w4_33|test_app_swarm_w4_17|test_app_swarm_w4_21|test_data_swarm_w4_27|test_data_swarm_w4_28)$")
      sicnu_add_io_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test MATCHES "^(test_mixed_swarm_w4_23|test_mixed_swarm_w4_24|test_mixed_swarm_w4_38|test_operators_swarm_w4_39|test_mixed_swarm_w4_40|test_processing_swarm_w4_42|test_mixed_swarm_w4_34|test_mixed_swarm_w4_41|test_processing_swarm_w4_43|test_processing_swarm_w4_47|test_mixed_swarm_w4_48|test_mixed_swarm_w4_50|test_mixed_swarm_w4_51)$")
      sicnu_add_source_contract_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_processing_swarm_w4_44")
      sicnu_add_w4_44_algorithm_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_78")
      sicnu_add_qgis_core_contract_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_49")
      sicnu_add_w4_49_mixed_test(${_sicnu_w4_production_test})
    elseif(_sicnu_w4_production_test STREQUAL "test_mixed_swarm_w4_30")
      sicnu_add_science_contract_test(${_sicnu_w4_production_test})
    else()
      sicnu_add_test(${_sicnu_w4_production_test} TIMEOUT 300)
    endif()
  endif()
endforeach()

# Issue sweep 2026-12-08: W5 vendored core/gui P3 regression suites. These
# lanes intentionally avoid the full application/processing monolith; agents
# own production evidence while the orchestrator owns this narrow link seam.
foreach(_sicnu_w5_core_test IN ITEMS
    test_core_swarm_w5_01
    test_core_swarm_w5_02
    test_core_swarm_w5_03
    test_core_swarm_w5_04
    test_core_swarm_w5_05
    test_core_swarm_w5_06
    test_core_swarm_w5_07
    test_core_swarm_w5_08
    test_core_swarm_w5_09
    test_core_swarm_w5_10
    test_core_swarm_w5_11
    test_core_swarm_w5_12
    test_core_swarm_w5_13
    test_core_swarm_w5_14
    test_core_swarm_w5_15
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w5_core_test}.cpp")
    if(_sicnu_w5_core_test MATCHES "^(test_core_swarm_w5_02|test_core_swarm_w5_12|test_core_swarm_w5_14|test_core_swarm_w5_15)$")
      sicnu_add_source_contract_test(${_sicnu_w5_core_test})
    else()
      sicnu_add_qgis_core_contract_test(${_sicnu_w5_core_test})
    endif()
    if(_sicnu_w5_core_test STREQUAL "test_core_swarm_w5_04")
      target_link_libraries(${_sicnu_w5_core_test} PRIVATE sicnu_core)
    endif()
  endif()
endforeach()

foreach(_sicnu_w5_gui_test IN ITEMS
    test_gui_swarm_w5_16
    test_gui_swarm_w5_17
    test_gui_swarm_w5_18
    test_gui_swarm_w5_19
    test_gui_swarm_w5_20
    test_gui_swarm_w5_21
    test_gui_swarm_w5_22
    test_gui_swarm_w5_23
    test_gui_swarm_w5_24
    test_gui_swarm_w5_25
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w5_gui_test}.cpp")
    if(_sicnu_w5_gui_test MATCHES "^(test_gui_swarm_w5_17|test_gui_swarm_w5_18|test_gui_swarm_w5_19|test_gui_swarm_w5_20|test_gui_swarm_w5_22|test_gui_swarm_w5_23|test_gui_swarm_w5_24|test_gui_swarm_w5_25)$")
      sicnu_add_source_contract_test(${_sicnu_w5_gui_test})
    else()
      sicnu_add_qgis_gui_contract_test(${_sicnu_w5_gui_test})
    endif()
  endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test_mixed_swarm_w5_26.cpp")
  sicnu_add_source_contract_test(test_mixed_swarm_w5_26)
endif()

# Issue sweep 2026-12-08: W6b build-ci/script regression suites. These are
# intentionally Qt-only source-contract lanes: most findings pin deterministic
# script/CMake/data text contracts and must not link the application monolith.
# Explicit literal test names (behaviour identical to the former RANGE
# loop, with if(EXISTS) kept) so text scanners also see literal stems.
foreach(_sicnu_w6b_test IN ITEMS
    test_buildci_swarm_w6b_01 test_buildci_swarm_w6b_02 test_buildci_swarm_w6b_03 test_buildci_swarm_w6b_04
    test_buildci_swarm_w6b_06 test_buildci_swarm_w6b_07 test_buildci_swarm_w6b_08 test_buildci_swarm_w6b_12
    test_buildci_swarm_w6b_16 test_buildci_swarm_w6b_21 test_buildci_swarm_w6b_22 test_buildci_swarm_w6b_23
    test_buildci_swarm_w6b_24 test_buildci_swarm_w6b_25 test_buildci_swarm_w6b_26 test_buildci_swarm_w6b_27
    test_buildci_swarm_w6b_28 test_buildci_swarm_w6b_29 test_buildci_swarm_w6b_30 test_buildci_swarm_w6b_31
    test_buildci_swarm_w6b_32 test_buildci_swarm_w6b_33 test_buildci_swarm_w6b_34 test_buildci_swarm_w6b_35
    test_buildci_swarm_w6b_36 test_buildci_swarm_w6b_37 test_buildci_swarm_w6b_38 test_buildci_swarm_w6b_39
    test_buildci_swarm_w6b_40 test_buildci_swarm_w6b_41 test_buildci_swarm_w6b_42 test_buildci_swarm_w6b_43
    test_buildci_swarm_w6b_44 test_buildci_swarm_w6b_45 test_buildci_swarm_w6b_46 test_buildci_swarm_w6b_47
    test_buildci_swarm_w6b_48 test_buildci_swarm_w6b_49 test_buildci_swarm_w6b_50 test_buildci_swarm_w6b_51
    test_buildci_swarm_w6b_52 test_buildci_swarm_w6b_53 test_buildci_swarm_w6b_54 test_buildci_swarm_w6b_55
    test_mixed_swarm_w6b_09 test_mixed_swarm_w6b_18 test_mixed_swarm_w6b_56 test_buildcitests_swarm_w6b_10
    test_buildcitests_swarm_w6b_13 test_buildcitests_swarm_w6b_14 test_buildcitests_swarm_w6b_15 test_buildcitests_swarm_w6b_17
    test_buildcitests_swarm_w6b_19 test_buildcitests_swarm_w6b_20 test_vendored_swarm_w6b_05 test_vendored_swarm_w6b_11
)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_sicnu_w6b_test}.cpp")
    sicnu_add_source_contract_test(${_sicnu_w6b_test})
  endif()
endforeach()

# W4 cluster-specific link augmentations. The lazy registration above uses the
# broad full-stack helper so agents do not race on central CMake; completed
# clusters with narrower or extra library requirements are patched here after
# target creation.
foreach(_sicnu_w4_agent_json_test IN ITEMS
    test_agent_swarm_w4_06
    test_agent_swarm_w4_08
    test_agent_swarm_w4_10
    test_agent_swarm_w4_11
    test_agent_swarm_w4_12
)
  if(TARGET ${_sicnu_w4_agent_json_test})
    sicnu_link_jsoncpp(${_sicnu_w4_agent_json_test})
  endif()
endforeach()

if(TARGET test_agent_swarm_w4_06)
  target_link_libraries(test_agent_swarm_w4_06 PRIVATE
    Sicnu::dataset
    Sicnu::experiment
    SQLite::SQLite3
  )
endif()

if(TARGET test_agent_swarm_w4_13)
  sicnu_link_jsoncpp(test_agent_swarm_w4_13)
  target_link_libraries(test_agent_swarm_w4_13 PRIVATE sicnu_agentbench)
endif()

if(TARGET test_analysis_swarm_w4_14)
  target_link_libraries(test_analysis_swarm_w4_14 PRIVATE
    qgis_analysis
    GDAL::GDAL
  )
  if(SICNU_HAS_OPENCV)
    target_compile_definitions(test_analysis_swarm_w4_14 PRIVATE SICNU_HAS_OPENCV=1)
    target_link_libraries(test_analysis_swarm_w4_14 PRIVATE ${OpenCV_LIBS})
    target_include_directories(test_analysis_swarm_w4_14 PRIVATE ${OpenCV_INCLUDE_DIRS})
  endif()
endif()

if(TARGET test_app_swarm_w4_15)
  target_link_libraries(test_app_swarm_w4_15 PRIVATE
    qgis_analysis
    sicnu_geo_rs_shell
  )
  target_include_directories(test_app_swarm_w4_15 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_15)
endif()

if(TARGET test_data_swarm_w4_26)
  target_link_libraries(test_data_swarm_w4_26 PRIVATE SQLite::SQLite3)
endif()

if(TARGET test_app_swarm_w4_17)
  target_link_libraries(test_app_swarm_w4_17 PRIVATE Qt6::Core)
endif()

if(TARGET test_app_swarm_w4_21)
  target_link_libraries(test_app_swarm_w4_21 PRIVATE Qt6::Core)
endif()

if(TARGET test_data_swarm_w4_27)
  target_link_libraries(test_data_swarm_w4_27 PRIVATE Sicnu::data Qt6::Core)
endif()

if(TARGET test_data_swarm_w4_28)
  target_link_libraries(test_data_swarm_w4_28 PRIVATE
    Sicnu::dataset
    SQLite::SQLite3
    Qt6::Core
  )
endif()

if(TARGET test_app_swarm_w4_16)
  target_sources(test_app_swarm_w4_16 PRIVATE
  )
  target_link_libraries(test_app_swarm_w4_16 PRIVATE qgis_analysis)
  if(TARGET qgis_app_classify)
    target_link_libraries(test_app_swarm_w4_16 PRIVATE qgis_app_classify)
  endif()
  target_link_libraries(test_app_swarm_w4_16 PRIVATE
    test_fixture_app_shell
    test_fixture_dialog
  )
  target_include_directories(test_app_swarm_w4_16 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
endif()

if(TARGET test_app_swarm_w4_19)
  target_link_libraries(test_app_swarm_w4_19 PRIVATE
    qgis_analysis
    qgis_app_georef
    GDAL::GDAL
  )
endif()

if(TARGET test_app_swarm_w4_20)
  target_link_libraries(test_app_swarm_w4_20 PRIVATE
    qgis_analysis
    sicnu_geo_rs_shell
    GDAL::GDAL
  )
  target_include_directories(test_app_swarm_w4_20 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_20)
endif()

if(TARGET test_app_swarm_w4_22)
  target_link_libraries(test_app_swarm_w4_22 PRIVATE
    sicnu_geo_rs_shell
    sicnu_temporal_timeline
    GDAL::GDAL
    Qt6::Concurrent
  )
  target_include_directories(test_app_swarm_w4_22 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_22)
endif()

if(TARGET test_mixed_swarm_w4_52)
  target_link_libraries(test_mixed_swarm_w4_52 PRIVATE sicnu_verify_adapters)
  sicnu_link_jsoncpp(test_mixed_swarm_w4_52)
endif()

if(TARGET test_app_swarm_w4_18)
  # The narrow editing units come from test_fixture_editing. Never link the
  # monolithic shell archive here: it makes ld.lld crash while decompressing
  # unrelated debug info.
  target_link_libraries(test_app_swarm_w4_18 PRIVATE
    qgis_analysis
    GDAL::GDAL
    test_fixture_editing
  )
  target_include_directories(test_app_swarm_w4_18 PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
    ${CMAKE_BINARY_DIR}/src/ui
  )
  sicnu_link_jsoncpp(test_app_swarm_w4_18)
endif()

if(TARGET test_geospatial_swarm_w4_31)
  target_link_libraries(test_geospatial_swarm_w4_31 PRIVATE Sicnu::Geospatial)
endif()

if(TARGET test_operators_swarm_w4_36)
  target_link_libraries(test_operators_swarm_w4_36 PRIVATE GDAL::GDAL)
  sicnu_link_jsoncpp(test_operators_swarm_w4_36)
endif()

if(TARGET test_processing_swarm_w4_45)
  target_link_libraries(test_processing_swarm_w4_45 PRIVATE
    sicnu_core
    Sicnu::Geospatial
    GDAL::GDAL
  )
  sicnu_link_jsoncpp(test_processing_swarm_w4_45)
endif()

# Issue sweep 2026-12-08: script gate wiring (clusters W2b-21/W2b-22/W2b-27).
# These entries are intentionally ctest lanes rather than workflow-only steps:
# they are deterministic, local, and run in the same build-pinned Python as the
# other repository contract gates.
if(Python_EXECUTABLE)
  add_test(NAME test_curriculum_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_curriculum.py)
  set_tests_properties(test_curriculum_integrity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_curriculum_integrity)

  add_test(NAME test_lab_registry_integrity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_lab_registry.py --strict-data)
  set_tests_properties(test_lab_registry_integrity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_lab_registry_integrity)


  add_test(NAME test_launcher_static_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_launcher_parity.py --check)
  set_tests_properties(test_launcher_static_parity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_launcher_static_parity)

  add_test(NAME test_csv_golden_parity
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_csv_golden.py --check)
  set_tests_properties(test_csv_golden_parity PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_csv_golden_parity)

  add_test(NAME test_capability_enrichment
    COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/capability_enrichment.py --check)
  set_tests_properties(test_capability_enrichment PROPERTIES TIMEOUT 60 LABELS FAST)
  sicnu_set_test_env(test_capability_enrichment)

  if(TARGET sicnu_geo_rs)
    add_test(NAME test_mcp_stdio_contract
      COMMAND ${Python_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/check_mcp_stdio.py
              --exe $<TARGET_FILE:sicnu_geo_rs> --timeout 90)
    set_tests_properties(test_mcp_stdio_contract PROPERTIES TIMEOUT 120 RUN_SERIAL TRUE LABELS FAST)
    sicnu_set_test_env(test_mcp_stdio_contract)
  endif()
endif()

# Issue sweep 2026-12-08: determinism-census vocabulary gate (cluster W2b-13).
sicnu_add_test(test_buildci_swarm_w2b_13)
target_link_libraries(test_buildci_swarm_w2b_13 PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_buildci_swarm_w2b_13)


# Last TEST_INCLUDE_FILES entry: stamp PYTHONHOME / LD_LIBRARY_PATH / QT_IM_MODULE
# onto every test after Catch PRE_TEST discovery has registered them (#730).
# The test-env applier was retired here (#2361): include-time stamping cannot
# reach PRE_TEST-discovered cases; the shared mods now stamp at birth inside
# the discovery wrapper's post-pass.



# Outputs management phase-2 (GOAL 05 二期 / WP-A): resources/subscribe +
# notifications/resources/* — subscription table/cap/merge-window core and
# the in-process JSON-RPC adapter. Same in-process mcp_server.cpp pattern as
# test_surface_protocol.
  add_executable(test_mcp_resources_subscribe test_mcp_resources_subscribe.cpp )
target_link_libraries(test_mcp_resources_subscribe PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_resources_subscribe PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_resources_subscribe PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_resources_subscribe PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_resources_subscribe PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mcp_resources_subscribe TEST_PREFIX "test_mcp_resources_subscribe::")

target_link_libraries(test_mcp_resources_subscribe PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs management phase-3 (GOAL 05 三期 / WP-B): subscription session-key
# isolation — dual instances generate distinct stdio-<pid>-<seq> keys and
# never cross-notify, one session's unsubscribe/drop leaves the other
# intact, the 64-cap is per session. Same compile recipe as
# test_mcp_resources_subscribe (the McpServer adapter TU compiled in).
  add_executable(test_mcp_resources_sessions test_mcp_resources_sessions.cpp )
target_link_libraries(test_mcp_resources_sessions PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  sicnu_processing
  sicnu_task_center
  sicnu_data
  sicnu_agent
  Sicnu::experiment
  Sicnu::experiment_bridge
  Sicnu::agent_ops
  GDAL::GDAL
)
if(TARGET sicnu_operators)
  target_link_libraries(test_mcp_resources_sessions PRIVATE sicnu_operators)
endif()
if(TARGET jsoncpp)
  target_link_libraries(test_mcp_resources_sessions PRIVATE jsoncpp)
endif()
target_include_directories(test_mcp_resources_sessions PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_mcp_resources_sessions PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_mcp_resources_sessions TEST_PREFIX "test_mcp_resources_sessions::")

target_link_libraries(test_mcp_resources_sessions PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)
# Outputs management phase-2 (GOAL 05 二期 / WP-B): persistent reverse index
# (sicnu.output-index/1) over OutputCatalog — O(1) execution lookup,
# invalidation on mutation, stale fallback with same-frame rebuild,
# on-disk round trip. Qt Core for the JSON assertions only (same recipe as
# test_output_catalog: framework TUs compiled directly).
add_executable(test_output_catalog_index
  test_output_catalog_index.cpp
  # phase-4 (WP A): output_export now verifies archived sources via the retention core
)
target_link_libraries(test_output_catalog_index PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_catalog_index PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_catalog_index PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_catalog_index TEST_PREFIX "test_output_catalog_index::")

# Outputs management phase-2 (GOAL 05 二期 / WP-C): split-volume export
# (<name>.partNN + <name>.manifest.json) and resume from validated bytes.
# Same Qt-free recipe as test_output_catalog.
add_executable(test_output_export_split_resume
  test_output_export_split_resume.cpp
  # phase-4 (WP A): output_export now verifies archived sources via the retention core
)
target_link_libraries(test_output_export_split_resume PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial # phase-7: output_export's conversion kernels (see test_output_catalog)
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_export_split_resume PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_export_split_resume PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_export_split_resume TEST_PREFIX "test_output_export_split_resume::")

# GOAL 05 WP D (#2834): split + non-native format is a typed refusal
# (EXPORT_SPLIT_FORMAT_CONFLICT) at the export seam — same Qt-free recipe.
add_executable(test_output_export_ocr_p1_2834
  test_output_export_ocr_p1_2834.cpp
)
target_link_libraries(test_output_export_ocr_p1_2834 PRIVATE
  Catch2::Catch2WithMain
  test_fixture_outputs_framework
  Qt6::Core
  jsoncpp
  Sicnu::Geospatial
)

# #2987 added SICNU_FAULT_POINT in output_retention.cpp; keep this narrow lane on
# the shared Qt-free fault_registry fixture rather than linking sicnu_runtime.
target_link_libraries(test_output_export_ocr_p1_2834 PRIVATE
  test_fixture_fault_registry
)
target_include_directories(test_output_export_ocr_p1_2834 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_output_export_ocr_p1_2834 TEST_PREFIX "test_output_export_ocr_p1_2834::")

# GOAL 05 WP D (#2795): behavioral regression for the verification-ladder
# resume identity — a stub ctest + fake build tree prove that an
# edit-and-rebuild invalidates the recorded pass. POSIX-only (shell stub;
# BASELINE §9).
add_executable(test_buildci_ocr_p1_2795
  test_buildci_ocr_p1_2795.cpp
)
target_compile_definitions(test_buildci_ocr_p1_2795 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(test_buildci_ocr_p1_2795 PRIVATE Catch2::Catch2WithMain Qt6::Core)
target_include_directories(test_buildci_ocr_p1_2795 PRIVATE ${CMAKE_SOURCE_DIR}/src)
sicnu_discover_tests(test_buildci_ocr_p1_2795 TEST_PREFIX "test_buildci_ocr_p1_2795::")

# Outputs management phase-2 (GOAL 05 二期 / WP-D): Dock outputs panel
# preview (raster thumbnail + read-only text view), row drag payload and the
# drop-to-export flow (governed-tree refusal, cooperative cancel, progress
# list). Offscreen; same recipe as test_results_panel.
qt_add_executable(test_results_panel_preview_dnd test_results_panel_preview_dnd.cpp)
target_link_libraries(test_results_panel_preview_dnd PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  sicnu_agent
  sicnu_data
  sicnu_processing
  GDAL::GDAL
)
target_include_directories(test_results_panel_preview_dnd PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_results_panel_preview_dnd TEST_PREFIX "test_results_panel_preview_dnd::" TIMEOUT 300)

# #2319 wave4: shared result-lattice adoption corpus — the algebra seams
# (status_lattice delegation, agent_loop aggregate, lab vacuous-grade refusal)
# plus the lattice header's own properties. Plain C++ core, no GUI paths.
sicnu_add_test(test_verification_wave4_lattice TEST_PREFIX "test_verification_wave4_lattice::")
target_link_libraries(test_verification_wave4_lattice PRIVATE sicnu_verification)
sicnu_link_jsoncpp(test_verification_wave4_lattice)


# Geospatial I/O Foundation 4.0: Qt's deferred finalizer runs qmlimportscanner at
# configure time for every executable. The test suite embeds no QML, and on the
# Windows dev/CI hosts the scanner tool can fail to initialize (0xc0000139)
# depending on DLL search-order pollution, breaking configure. No test imports
# QML, so skip the scan for every test executable (property must be set before
# the directory's deferred finalizer runs; this file's end is that point).
# JSON I/O defense-in-depth (#2862): per-site parse equivalence + depth-bomb
# typed rejection for the migrated CharReaderBuilder sites; one Catch2 TU per
# module, all selectable via `ctest -R _jsonio_sites`.
sicnu_add_test(test_agent_jsonio_sites TEST_PREFIX "test_agent_jsonio_sites::")
sicnu_link_jsoncpp(test_agent_jsonio_sites)
sicnu_add_test(test_contracts_jsonio_sites TEST_PREFIX "test_contracts_jsonio_sites::")
target_link_libraries(test_contracts_jsonio_sites PRIVATE sicnu_contracts)
sicnu_link_jsoncpp(test_contracts_jsonio_sites)
target_compile_definitions(test_contracts_jsonio_sites PRIVATE
  SICNU_CONTRACT_INVENTORY_BINARY="$<TARGET_FILE:contract_inventory>")
add_dependencies(test_contracts_jsonio_sites contract_inventory)
sicnu_add_io_test(test_geospatial_jsonio_sites)
sicnu_add_test(test_processing_jsonio_sites TEST_PREFIX "test_processing_jsonio_sites::")
sicnu_link_jsoncpp(test_processing_jsonio_sites)
sicnu_add_source_contract_test(test_operators_jsonio_sites)
sicnu_add_test(test_agentbench_jsonio_sites TEST_PREFIX "test_agentbench_jsonio_sites::")
target_link_libraries(test_agentbench_jsonio_sites PRIVATE Sicnu::agentbench)
sicnu_link_jsoncpp(test_agentbench_jsonio_sites)
# JSON I/O defense-in-depth R5 batch: lab / scientific_state / recipes /
# lab_pack / preflight per-site tests.
sicnu_add_test(test_lab_jsonio_sites TEST_PREFIX "test_lab_jsonio_sites::")
target_link_libraries(test_lab_jsonio_sites PRIVATE sicnu_lab_runtime)
sicnu_link_jsoncpp(test_lab_jsonio_sites)
sicnu_add_test(test_scientific_state_jsonio_sites TEST_PREFIX "test_scientific_state_jsonio_sites::")
target_link_libraries(test_scientific_state_jsonio_sites PRIVATE sicnu_scientific_state)
sicnu_link_jsoncpp(test_scientific_state_jsonio_sites)
sicnu_add_test(test_recipes_jsonio_sites TEST_PREFIX "test_recipes_jsonio_sites::")
target_link_libraries(test_recipes_jsonio_sites PRIVATE sicnu_recipes)
sicnu_link_jsoncpp(test_recipes_jsonio_sites)
sicnu_add_test(test_lab_pack_jsonio_sites TEST_PREFIX "test_lab_pack_jsonio_sites::")
target_link_libraries(test_lab_pack_jsonio_sites PRIVATE sicnu_lab_pack)
sicnu_link_jsoncpp(test_lab_pack_jsonio_sites)
sicnu_add_test(test_preflight_jsonio_sites TEST_PREFIX "test_preflight_jsonio_sites::")
target_link_libraries(test_preflight_jsonio_sites PRIVATE sicnu_preflight)
sicnu_link_jsoncpp(test_preflight_jsonio_sites)
sicnu_add_test(test_help_jsonio_sites TEST_PREFIX "test_help_jsonio_sites::")
target_link_libraries(test_help_jsonio_sites PRIVATE sicnu_help)
sicnu_link_jsoncpp(test_help_jsonio_sites)
sicnu_add_sdk_test(test_sdk_jsonio_sites TEST_PREFIX "test_sdk_jsonio_sites::")
sicnu_add_test(test_runtime_jsonio_sites TEST_PREFIX "test_runtime_jsonio_sites::")
sicnu_link_jsoncpp(test_runtime_jsonio_sites)
add_executable(test_cli_jsonio_sites test_cli_jsonio_sites.cpp)
target_link_libraries(test_cli_jsonio_sites PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  sicnu_cli_agent_ops
  sicnu_agent_ops
)
target_include_directories(test_cli_jsonio_sites PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_cli_jsonio_sites TEST_PREFIX "test_cli_jsonio_sites::")
# app-layer stac_client.cpp has a Q_OBJECT wrapper class — same recipe as
# test_stac_client.cpp (compile the one source, no sicnu_app link).
add_executable(test_app_jsonio_sites
  test_app_jsonio_sites.cpp
)
target_link_libraries(test_app_jsonio_sites PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::Geospatial
  sicnu_processing
  sicnu_operators
  jsoncpp
)
target_include_directories(test_app_jsonio_sites PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/app
  ${CMAKE_BINARY_DIR}
)
set_target_properties(test_app_jsonio_sites PROPERTIES AUTOMOC ON)
sicnu_discover_tests(test_app_jsonio_sites TEST_PREFIX "test_app_jsonio_sites::")

target_link_libraries(test_app_jsonio_sites PRIVATE
  test_fixture_app_shell
  test_fixture_dialog
)

target_link_libraries(test_app_jsonio_sites PRIVATE
  test_fixture_teaching
)

# Module registry gate: validates cmake/modules.json against the configured
# build graph (coverage of src/** library targets, layered acyclic depends_on,
# actual link edges ⊆ declared edges; see cmake/SicnuModules.cmake).
set(_sicnu_py_module_registry ${Python_EXECUTABLE})
if(NOT _sicnu_py_module_registry)
  set(_sicnu_py_module_registry python3)
endif()
add_test(
  NAME module_registry
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/scripts/dev/modules.py check
          --build-dir ${CMAKE_BINARY_DIR} --json
)
set_tests_properties(module_registry PROPERTIES TIMEOUT 120 LABELS FAST)
sicnu_set_test_env(module_registry)

# Include-root policy gate (ADR 0218): a module may only #include another
# module's header when that module declared it public in cmake/modules.json
# (per-module `public_headers`). scripts/dev/check_includes.py is the gate;
# the test file unit-tests the checker's rules first, then runs it on the tree.
add_test(
  NAME include_root_policy
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_include_root_policy.py
)
set_tests_properties(include_root_policy PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(include_root_policy)

# Standing phase-split gates (Phase 2-7 componentization + domain targets +
# module includes): tests/test_phase_gates.py drives the seven scripts in
# scripts/dev/ (check_phase3_assembly, check_phase4_domains,
# check_phase5_domains, check_phase6_heavy_domains, check_phase7_display_cli,
# check_domain_targets, check_module_includes), one static row each plus a
# build-graph row where supported, and fails if any row fails. The build rows
# only need the configured tree (build.ninja / compile_commands.json), not a
# completed build. Known-red rows on master are inventoried in the track's
# BASELINE.md "主干真实违规" table and owned by the include-direction track;
# run a single gate via --only <script-stem>.
add_test(
  NAME phase_gates
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_phase_gates.py
          --repo ${CMAKE_SOURCE_DIR} --build ${CMAKE_BINARY_DIR}
)
set_tests_properties(phase_gates PROPERTIES TIMEOUT 300 LABELS SLOW)
sicnu_set_test_env(phase_gates)

# CI/gate runner trustworthiness regressions (#2955/#2956/#2957/#2967/#2975):
# fast-suite ctest index coverage, bare-add_test resume identity, POSIX scanner
# ownership, platform-tier target parity, and local-gate fail-closed behavior.
add_test(
  NAME ci_gate_scripts
  COMMAND ${_sicnu_py_module_registry} ${CMAKE_SOURCE_DIR}/tests/test_ci_gate_scripts.py
)
set_tests_properties(ci_gate_scripts PROPERTIES TIMEOUT 120 LABELS FAST)
sicnu_set_test_env(ci_gate_scripts)

# Include-direction lane (arch-debt-layer2): reads the live module include
# report and fails when any operators -> processing/task_center include
# exists (the leaf operator layer must not reach up into the processing
# framework). Standalone: python3 -I -B tests/test_operators_processing_direction.py
add_test(
  NAME operators_processing_direction
  COMMAND ${_sicnu_py_module_registry} -I -B ${CMAKE_SOURCE_DIR}/tests/test_operators_processing_direction.py
)
set_tests_properties(operators_processing_direction PROPERTIES TIMEOUT 180 LABELS FAST)
sicnu_set_test_env(operators_processing_direction)
# GOAL 01 WP B (wiring follow-up): `history export|prune` routed through the
# REAL sicnu_geo_rs_cli dispatch; the store is seeded through the real store
# API via cli_history_export_fixture. POSIX-only (popen), like the r4 family.
if(NOT WIN32)
  sicnu_add_test(test_cli_history_dispatch TEST_PREFIX "test_cli_history_dispatch::")
  target_compile_definitions(test_cli_history_dispatch PRIVATE
    SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>"
    SICNU_TEST_HISTORY_FIXTURE="$<TARGET_FILE:cli_history_export_fixture>"
  )
  add_dependencies(test_cli_history_dispatch sicnu_geo_rs_cli cli_history_export_fixture)
endif()

# GOAL 01 WP C (wiring follow-up): the program entry `sicnu_geo_rs
# --mcp-http <port>` starts the loopback-only Streamable HTTP transport —
# child-process e2e (launch, initialize roundtrip, SIGTERM, port release).
# Loopback connections only. POSIX-only (fork/exec + sockets).
if(NOT WIN32)
  sicnu_add_test(test_mcp_http_entry TEST_PREFIX "test_mcp_http_entry::")
  target_compile_definitions(test_mcp_http_entry PRIVATE
    SICNU_TEST_APP="$<TARGET_FILE:sicnu_geo_rs>"
  )
  add_dependencies(test_mcp_http_entry sicnu_geo_rs)
endif()

# Derived-data freshness chain (GOAL 04): scripts/dev/check_derived_freshness.py
# answers "is the committed derived data fresh?" in one command (pre-PR tool;
# the per-category drift gates above stay the suite's enforcement). This test
# is the chain's hermetic self-test — verdict follows the data: fresh ⇒ 0,
# stale ⇒ 1, unknown/empty selection ⇒ 2 — against a throwaway repo root.
# Category generators and regeneration commands: docs/development/derived-data.md.
if(Python_EXECUTABLE)
  add_test(NAME test_derived_data_freshness
    COMMAND "${Python_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/test_derived_data_freshness.py")
  # Seconds-scale and build-tree independent: stays a FAST-tier gate
  # (a TIMEOUT in [300, 900] would need LABELS SLOW — w6b_55).
  set_tests_properties(test_derived_data_freshness PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  )
endif()

# --- swarm scripts-build-w1 ---
# EN-33-F03: bounded Catch2 discovery probe (cmake/SicnuCatchAddTests.cmake).
add_test(NAME test_catch_discovery_timeout
  COMMAND ${CMAKE_COMMAND}
    -DWRAPPER=${CMAKE_SOURCE_DIR}/cmake/SicnuCatchAddTests.cmake
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/catch_discovery_timeout
    -P ${CMAKE_CURRENT_SOURCE_DIR}/test_p2p3_scripts_build_w1_discovery_timeout.cmake)
set_tests_properties(test_catch_discovery_timeout PROPERTIES TIMEOUT 120)

# --- swarm scripts-build-w1 (wordcount streaming regression, EN-41-F10) ---
add_test(NAME test_p2p3_scripts_build_w1_wordcount
  COMMAND ${Python_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/test_p2p3_scripts_build_w1_wordcount.py)

# OCR deep-audit P2/P3 wave-2 (swarm-p2p3-wave2-202612) regression lanes.
sicnu_add_test(test_data_w2_r2 TIMEOUT 300 TEST_PREFIX "test_data_w2_r2::")
target_link_libraries(test_data_w2_r2 PRIVATE SQLite::SQLite3)
sicnu_add_test(test_runtime_w2_r2 TIMEOUT 300 TEST_PREFIX "test_runtime_w2_r2::")
target_link_libraries(test_runtime_w2_r2 PRIVATE sicnu_runtime)
# wave-2 R6: dataset contract guards + raster read budget + source pins.
sicnu_add_io_test(test_w2_r6 TIMEOUT 300)
target_link_libraries(test_w2_r6 PRIVATE Sicnu::dataset SQLite::SQLite3)
# wave-2 R7: leakage/split manifest guards + diff probe + corrupt-row naming.
sicnu_add_test(test_dataset_w2_r7 TIMEOUT 300 TEST_PREFIX "test_dataset_w2_r7::")
target_link_libraries(test_dataset_w2_r7 PRIVATE Sicnu::dataset SQLite::SQLite3)
# wave-2 R7: analysis typed guards + source-contract pins.
add_executable(test_analysis_w2_r7 test_analysis_w2_r7.cpp)
target_link_libraries(test_analysis_w2_r7 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_analysis_w2_r7 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${CMAKE_SOURCE_DIR}/src/analysis/georeferencing
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_analysis_w2_r7 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_analysis_w2_r7 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_analysis_w2_r7 TIMEOUT 300 TEST_PREFIX "test_analysis_w2_r7::")
# wave-2 R8: benchmark comparability/seed/capsule guards + experiment pins.
sicnu_add_test(test_experiment_w2_r8 TIMEOUT 300 TEST_PREFIX "test_experiment_w2_r8::")
target_link_libraries(test_experiment_w2_r8 PRIVATE Sicnu::experiment Sicnu::experiment_capsule Sicnu::dataset SQLite::SQLite3)
# wave-2 R9: legacy-seed typing + export/import/replay/replay-store pins.
sicnu_add_test(test_experiment_w2_r9 TIMEOUT 300 TEST_PREFIX "test_experiment_w2_r9::")
target_link_libraries(test_experiment_w2_r9 PRIVATE Sicnu::experiment Sicnu::dataset SQLite::SQLite3)
# wave-2 R8: analysis numeric/JSON guards + source-contract pins.
add_executable(test_analysis_w2_r8 test_analysis_w2_r8.cpp)
target_link_libraries(test_analysis_w2_r8 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  qgis_core
  qgis_analysis
  GDAL::GDAL
  ${OpenCV_LIBS}
)
target_include_directories(test_analysis_w2_r8 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/analysis
  ${CMAKE_SOURCE_DIR}/src/analysis/classification
  ${CMAKE_SOURCE_DIR}/src/analysis/segmentation
  ${OpenCV_INCLUDE_DIRS}
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_analysis_w2_r8 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_analysis_w2_r8 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_analysis_w2_r8 TIMEOUT 300 TEST_PREFIX "test_analysis_w2_r8::")
# wave-2 R10: agent/app/core source-contract pins (UI lifecycle, vendored
# label engine, exit-time waits).
add_executable(test_app_w2_r10 test_app_w2_r10.cpp)
target_link_libraries(test_app_w2_r10 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
)
target_include_directories(test_app_w2_r10 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_app_w2_r10 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_app_w2_r10 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_app_w2_r10 TIMEOUT 120 TEST_PREFIX "test_app_w2_r10::")
# wave-2 R11: processing/source-contract pins (parameter validation, report
# writes, OTB precision, export/archive guards, HTML-frame stub). Qt-free.
add_executable(test_processing_w2_r11 test_processing_w2_r11.cpp)
target_link_libraries(test_processing_w2_r11 PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_processing_w2_r11 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_processing_w2_r11 PRIVATE CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_target_properties(test_processing_w2_r11 PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)
sicnu_discover_tests(test_processing_w2_r11 TIMEOUT 120 TEST_PREFIX "test_processing_w2_r11::")

# --- standing-gates-green-202612: seam behavior pins -----------------------
# task_resource_budget2 must stay std-only/self-contained (no include of its
# sicnu_task_center sibling → no processing → task_center module edge).
add_executable(test_task_center_seam
  test_task_center_seam.cpp
)
target_link_libraries(test_task_center_seam PRIVATE
  Catch2::Catch2WithMain
)
target_include_directories(test_task_center_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_task_center_seam PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_discover_tests(test_task_center_seam TEST_PREFIX "test_task_center_seam::")

# app_help command-surface seam: CommandRegistry implements
# CommandSurfaceSeam; the help layer's read API + availability callback ride
# the seam (replaces the app_help → app_shell include edge).
add_executable(test_command_surface_seam
  test_command_surface_seam.cpp
)
set_target_properties(test_command_surface_seam PROPERTIES AUTOMOC ON)
# Same shape as test_ux_guidance_corpus: help_gui carries the app-side
# CommandHelpSource the fact-mapping case exercises. Fixture LAST so
# single-pass archive resolution sees the help libraries' undefined
# workbench symbols before the archive that satisfies them.
target_link_libraries(test_command_surface_seam PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Qt6::Gui
  Qt6::Widgets
  qgis_core
  qgis_gui
  Sicnu::help
  Sicnu::help_adapters
  Sicnu::help_gui
  test_fixture_workbench_shell
)
target_include_directories(test_command_surface_seam PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_command_surface_seam TEST_PREFIX "test_command_surface_seam::")

# standing-gates-green-202612: the last three digest wrappers (planner /
# preflight / repair_planner) are gone — pin the absence and the surviving
# sicnu::digest + 16-char fingerprint behavior.
add_executable(test_digest_wrappers_removed
  test_digest_wrappers_removed.cpp
)
target_link_libraries(test_digest_wrappers_removed PRIVATE
  Catch2::Catch2WithMain
  sicnu_digest
)
target_include_directories(test_digest_wrappers_removed PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
sicnu_discover_tests(test_digest_wrappers_removed TEST_PREFIX "test_digest_wrappers_removed::")

# Goal-03 p2p3-inline-a (OCR deep-audit A1 remainder): pins/completions for
# AG3-* items; cases carry the checklist id in the TEST_CASE name. Fat-lane
# macro (sicnu_add_test) because the cases drive the tool catalog search and
# the spatial-tool registry; GDAL + jsoncpp ride separately as in the narrow
# lane.
sicnu_add_test(test_a1_w2 TIMEOUT 300 TEST_PREFIX "test_a1_w2::")
sicnu_link_jsoncpp(test_a1_w2)
target_link_libraries(test_a1_w2 PRIVATE GDAL::GDAL)
target_compile_definitions(test_a1_w2 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# --- end goal-03 p2p3-inline-a registration ---

# Goal-03 p2p3-inline-a (OCR deep-audit A2 remainder): session-lane cases
# link Sicnu::session_core only; app-shell cases get explicit targets below.
add_executable(test_a2_w2
  test_a2_w2.cpp
)
target_link_libraries(test_a2_w2 PRIVATE
  Catch2::Catch2WithMain
  Qt6::Core
  Sicnu::session_core
)
target_include_directories(test_a2_w2 PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_BINARY_DIR}
)
target_compile_definitions(test_a2_w2 PRIVATE
  CMAKE_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
sicnu_link_jsoncpp(test_a2_w2)
sicnu_discover_tests(test_a2_w2 TEST_PREFIX "test_a2_w2::" TIMEOUT 120)
# --- end goal-03 p2p3-inline-a a2 registration ---

# Goal-03 p2p3-inline-a (OCR deep-audit A3 remainder, vendored local parts):
# qgis_core contract lane (behavioral where the API is public: reorderPolygon,
# QObjectUniquePtr, qgsDoubleToString; source contracts for the rest).
sicnu_add_qgis_core_contract_test(test_a3_w2)
# --- end goal-03 p2p3-inline-a a3 registration ---


# Finaliser sweeps (#2361 / #2355) — kept after EVERY registration in this file.
get_property(_sicnu_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_sicnu_test_target IN LISTS _sicnu_test_targets)
  get_target_property(_sicnu_test_target_type ${_sicnu_test_target} TYPE)
  if(_sicnu_test_target_type STREQUAL "EXECUTABLE")
    set_target_properties(${_sicnu_test_target} PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)
  endif()
endforeach()

# Modal-watchdog injection sweep (#2355): every test executable that links both
# Catch2 and Qt6::Widgets is a candidate for offscreen modal hangs, whichever
# registration flavor it used — several heavy shell tests (the worst offenders)
# register with raw add_executable and never pass through sicnu_add_test. Doing
# this as one sweep at the end of the file covers every flavor uniformly,
# including future registrations. Targets linking Widgets only transitively are
# out of scope: the objects need direct Catch2+Widgets symbols.
if(TARGET sicnu_test_modal_watchdog)
  get_property(_sicnu_modal_sweep_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_sicnu_modal_target IN LISTS _sicnu_modal_sweep_targets)
    get_target_property(_sicnu_modal_type ${_sicnu_modal_target} TYPE)
    if(NOT _sicnu_modal_type STREQUAL "EXECUTABLE")
      continue()
    endif()
    get_target_property(_sicnu_modal_libs ${_sicnu_modal_target} LINK_LIBRARIES)
    if(NOT _sicnu_modal_libs)
      continue()
    endif()
    if(_sicnu_modal_libs MATCHES "Qt6::Widgets" AND _sicnu_modal_libs MATCHES "Catch2")
      target_sources(${_sicnu_modal_target} PRIVATE $<TARGET_OBJECTS:sicnu_test_modal_watchdog>)
      add_dependencies(${_sicnu_modal_target} sicnu_test_modal_watchdog)
    endif()
  endforeach()
endif()

