# Scientific experiment & reproducibility foundation (Foundation 5.0,
# ADR 0137/0138). Depends on Sicnu::dataset (which carries Sicnu::data for
# Result/Diagnostic + canonical JSON). Headers stay Qt-only; SQLite PRIVATE.
#
# Phase 4 modular split: 4 independently compilable OBJECT sub-targets
# (core / store / replay / benchmark) with SQLite3 & runtime fault-points
# strictly isolated to sicnu_experiment_store.

# 1) Pure experiment data model, evaluation, matrix, promotion & lineage (SQLite-free)
add_library(sicnu_experiment_core OBJECT
  evaluation.cpp
  evaluation.h
  experiment_ids.cpp
  experiment_ids.h
  experiment_types.cpp
  experiment_types.h
  evidence.cpp
  evidence.h
  experiment_matrix.cpp
  experiment_matrix.h
  metric_path.h
  promotion.cpp
  promotion.h
  comparison_ext.cpp
  comparison_ext.h
  lineage.cpp
  lineage.h
)

# 2) SQLite persistence store & run recording (owns SQLite3 + sicnu_runtime)
add_library(sicnu_experiment_store OBJECT
  experiment_store.cpp
  experiment_store.h
  run_recorder.cpp
  run_recorder.h
  run_bridge.cpp
  run_bridge.h
)

# 3) Replay readiness, deviation, repeat execution & reproduction bundles (SQLite-free)
add_library(sicnu_experiment_replay OBJECT
  replay_readiness.cpp
  replay_readiness.h
  replay_deviation.cpp
  replay_deviation.h
  repeat_execution.cpp
  repeat_execution.h
  reproduction_bundle.cpp
  reproduction_bundle.h
  reproduction_bundle_import.cpp
  reproduction_bundle_import.h
)

# 4) Benchmark definition, runner, compare & service (SQLite-free)
add_library(sicnu_experiment_benchmark OBJECT
  benchmark_definition.cpp
  benchmark_definition.h
  benchmark_runner.cpp
  benchmark_runner.h
  benchmark_compare.cpp
  benchmark_compare.h
  benchmark_service.cpp
  benchmark_service.h
)

set(_SICNU_EXPERIMENT_SUBTARGETS
  sicnu_experiment_core
  sicnu_experiment_store
  sicnu_experiment_replay
  sicnu_experiment_benchmark
)

foreach(_sub IN LISTS _SICNU_EXPERIMENT_SUBTARGETS)
  target_include_directories(${_sub} PUBLIC ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(${_sub} PUBLIC Qt6::Core Sicnu::dataset)
  set_target_properties(${_sub} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC OFF
  )
endforeach()

# SQLite3 and unified trace/fault registry stay isolated to the store sub-target.
target_link_libraries(sicnu_experiment_store PRIVATE SQLite::SQLite3 sicnu_runtime)

# R6: reproduction-bundle members/checksums write through durable sidecar authority.
target_link_libraries(sicnu_experiment_replay PRIVATE Sicnu::Platform jsoncpp)

# Per-sub-target isolation guards: no GUI/network anywhere, and no SQLite3 outside _store.
foreach(_sub IN LISTS _SICNU_EXPERIMENT_SUBTARGETS)
  get_target_property(_sub_links ${_sub} LINK_LIBRARIES)
  foreach(_forbidden Qt6::Widgets qgis_gui Qt6::Network)
    if(_forbidden IN_LIST _sub_links)
      message(FATAL_ERROR "${_sub} must not depend on forbidden target ${_forbidden}")
    endif()
  endforeach()
  if(NOT _sub STREQUAL "sicnu_experiment_store")
    if(SQLite::SQLite3 IN_LIST _sub_links)
      message(FATAL_ERROR "${_sub} must remain SQLite-free (isolated to sicnu_experiment_store)")
    endif()
  endif()
endforeach()

qt_add_library(sicnu_experiment STATIC
  $<TARGET_OBJECTS:sicnu_experiment_core>
  $<TARGET_OBJECTS:sicnu_experiment_store>
  $<TARGET_OBJECTS:sicnu_experiment_replay>
  $<TARGET_OBJECTS:sicnu_experiment_benchmark>
)

add_library(Sicnu::experiment ALIAS sicnu_experiment)

target_include_directories(sicnu_experiment
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_experiment
  PUBLIC
    Qt6::Core
    Sicnu::dataset
  PRIVATE
    SQLite::SQLite3
    # R6: reproduction-bundle members/checksums write through the platform
    # durable-sidecar authority.
    Sicnu::Platform
    # Unified trace + fault registry (Verification Platform 8.0): the store
    # commit seams emit exp.trace.v1 records and probe SICNU_FAULT_POINT.
    # PRIVATE keeps the science-core layer guards (no GUI/network) intact.
    sicnu_runtime
)

# Same layer guard as sicnu_dataset: no GUI, no network in the science core.
foreach(SICNU_EXPERIMENT_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
  get_target_property(SICNU_EXPERIMENT_DIRECT_LINKS sicnu_experiment LINK_LIBRARIES)
  if(SICNU_EXPERIMENT_FORBIDDEN_LINK IN_LIST SICNU_EXPERIMENT_DIRECT_LINKS)
    message(FATAL_ERROR
      "sicnu_experiment must not depend on forbidden target ${SICNU_EXPERIMENT_FORBIDDEN_LINK}"
    )
  endif()
endforeach()

set_target_properties(sicnu_experiment PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)

# RS14-17 reproducibility capsule: a projection module ON TOP of this
# library's recorded facts (never a second store). Kept as a separate
# target so the heavy experiment sources are not relinked when only the
# capsule changes.
add_subdirectory(capsule)
