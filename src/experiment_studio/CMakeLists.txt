# Experiment Exploration Studio — projection leaf (Qt Core only).
#
# Projects study / faultlab / debugger / verifier evidence into machine-readable
# view models. Owns NO second sweep, NO thread pool, NO silent resample.
#
# Phase 4 modular split: 3 independently compilable OBJECT sub-targets
# (core / projections / session) with Platform durable-sidecar I/O isolated
# to sicnu_experiment_studio_session.

# 1) Core errors, study designer, typed metric cells & submission identity
add_library(sicnu_experiment_studio_core OBJECT
  studio_types.h
  studio_json_numeric.h
  studio_errors.cpp
  studio_errors.h
  study_designer.cpp
  study_designer.h
  run_matrix_metric.cpp
  run_matrix_metric.h
  studio_submission.cpp
  studio_submission.h
)

# 2) Evidence view-model projections (run matrix, spatial compare, sensitivity,
#    fault teaching, first divergence)
add_library(sicnu_experiment_studio_projections OBJECT
  run_matrix_projection.cpp
  run_matrix_projection.h
  spatial_compare_projection.cpp
  spatial_compare_projection.h
  sensitivity_projection.cpp
  sensitivity_projection.h
  fault_teaching_projection.cpp
  fault_teaching_projection.h
  first_divergence_projection.cpp
  first_divergence_projection.h
)

# 3) Session persistence & export (owns Sicnu::Platform durable-sidecar I/O)
add_library(sicnu_experiment_studio_session OBJECT
  studio_session.cpp
  studio_session.h
  studio_session_io.cpp
  studio_session_io.h
  studio_export.cpp
  studio_export.h
)

set(_SICNU_STUDIO_SUBTARGETS
  sicnu_experiment_studio_core
  sicnu_experiment_studio_projections
  sicnu_experiment_studio_session
)

foreach(_sub IN LISTS _SICNU_STUDIO_SUBTARGETS)
  target_include_directories(${_sub} PUBLIC ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(${_sub} PUBLIC Qt6::Core Sicnu::study)
  set_target_properties(${_sub} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC OFF
  )
endforeach()

# R6: sidecar-class writes route through the platform durable-sidecar authority.
target_link_libraries(sicnu_experiment_studio_session PUBLIC Sicnu::Platform)

# Per-sub-target isolation guards: no GUI/network anywhere, Platform isolated to _session.
foreach(_sub IN LISTS _SICNU_STUDIO_SUBTARGETS)
  get_target_property(_sub_links ${_sub} LINK_LIBRARIES)
  foreach(_forbidden Qt6::Widgets qgis_gui Qt6::Network Sicnu::app)
    if(_forbidden IN_LIST _sub_links)
      message(FATAL_ERROR "${_sub} must not depend on forbidden target ${_forbidden}")
    endif()
  endforeach()
  if(NOT _sub STREQUAL "sicnu_experiment_studio_session")
    if(Sicnu::Platform IN_LIST _sub_links)
      message(FATAL_ERROR "${_sub} must not link Sicnu::Platform (isolated to sicnu_experiment_studio_session)")
    endif()
  endif()
endforeach()

qt_add_library(sicnu_experiment_studio STATIC
  $<TARGET_OBJECTS:sicnu_experiment_studio_core>
  $<TARGET_OBJECTS:sicnu_experiment_studio_projections>
  $<TARGET_OBJECTS:sicnu_experiment_studio_session>
)

add_library(Sicnu::experiment_studio ALIAS sicnu_experiment_studio)

target_include_directories(sicnu_experiment_studio
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_experiment_studio
  PUBLIC
    Qt6::Core
    Sicnu::study
    # R6: sidecar-class writes route through the platform durable-sidecar authority.
    Sicnu::Platform
)

foreach(SICNU_STUDIO_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network Sicnu::app)
  get_target_property(SICNU_STUDIO_DIRECT_LINKS sicnu_experiment_studio LINK_LIBRARIES)
  if(SICNU_STUDIO_FORBIDDEN_LINK IN_LIST SICNU_STUDIO_DIRECT_LINKS)
    message(FATAL_ERROR
      "sicnu_experiment_studio must not depend on forbidden target ${SICNU_STUDIO_FORBIDDEN_LINK}"
    )
  endif()
endforeach()

set_target_properties(sicnu_experiment_studio PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
  AUTOMOC OFF
)
