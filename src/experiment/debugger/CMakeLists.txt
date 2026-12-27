# Phase 7 split: 9 TUs partitioned into 3 OBJECT sub-targets
# (sicnu_exp_debugger_snapshots, sicnu_exp_debugger_analysis,
# sicnu_exp_debugger_projections) while keeping sicnu_experiment_debugger /
# Sicnu::experiment_debugger 100% backward compatible.

function(_sicnu_exp_debugger_configure_target target_name)
  target_include_directories(${target_name}
    PUBLIC
      ${CMAKE_SOURCE_DIR}/src
  )

  # Layer contract (mirrors sicnu_experiment / sicnu_experiment_bridge):
  # the debugger is a read-only science-side projection. It links the science
  # core and the workflow core for their READ surfaces only (strict checkpoint
  # loader + provenance graph parser); nothing links into it except opt-in
  # consumers, and the science core never links back.
  target_link_libraries(${target_name}
    PUBLIC
      Qt6::Core
      Sicnu::dataset
      Sicnu::experiment
      sicnu_workflow
  )

  set_target_properties(${target_name} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )

  # Same layer guard as sicnu_experiment: the debugger must stay GUI-free and
  # network-free — it is a read-only projection, never an interactive surface.
  foreach(SICNU_DEBUGGER_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
    get_target_property(SICNU_DEBUGGER_DIRECT_LINKS ${target_name} LINK_LIBRARIES)
    if(SICNU_DEBUGGER_FORBIDDEN_LINK IN_LIST SICNU_DEBUGGER_DIRECT_LINKS)
      message(FATAL_ERROR
        "${target_name} must not depend on forbidden target ${SICNU_DEBUGGER_FORBIDDEN_LINK}"
      )
    endif()
  endforeach()
endfunction()

# Sub-target 1: Run snapshots, evidence sources & snapshot builder (3 TU)
add_library(sicnu_exp_debugger_snapshots OBJECT
  run_snapshot.cpp
  run_snapshot.h
  evidence_source.cpp
  evidence_source.h
  snapshot_builder.cpp
  snapshot_builder.h
  debugger_types.h
)
_sicnu_exp_debugger_configure_target(sicnu_exp_debugger_snapshots)

# Sub-target 2: Step alignment, divergence detection, equivalence & metrics (4 TU)
add_library(sicnu_exp_debugger_analysis OBJECT
  step_aligner.cpp
  step_aligner.h
  first_divergence.cpp
  first_divergence.h
  equivalence.cpp
  equivalence.h
  artifact_metrics.cpp
  artifact_metrics.h
)
_sicnu_exp_debugger_configure_target(sicnu_exp_debugger_analysis)

# Sub-target 3: Timeline model & agent diagnostic projection (2 TU)
add_library(sicnu_exp_debugger_projections OBJECT
  timeline_model.cpp
  timeline_model.h
  agent_diagnostic.cpp
  agent_diagnostic.h
)
_sicnu_exp_debugger_configure_target(sicnu_exp_debugger_projections)

# Backward-compatible aggregate static library (0 direct .cpp sources).
qt_add_library(sicnu_experiment_debugger STATIC
  $<TARGET_OBJECTS:sicnu_exp_debugger_snapshots>
  $<TARGET_OBJECTS:sicnu_exp_debugger_analysis>
  $<TARGET_OBJECTS:sicnu_exp_debugger_projections>
)
add_library(Sicnu::experiment_debugger ALIAS sicnu_experiment_debugger)
_sicnu_exp_debugger_configure_target(sicnu_experiment_debugger)
