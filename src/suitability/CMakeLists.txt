# Scene/Dataset Suitability Assessor (RS14).
#
# sicnu_suitability answers "does this dataset / scene set fit this
# experiment goal?" BEFORE any compute is spent. It is a pure science-core
# leaf: value-object DTOs in, versioned report out, no I/O of its own —
# scale queries go through the injected SuitabilityDataProvider. It reuses
# Sicnu::data's Result/Diagnostic vocabulary and Sicnu::dataset's
# BenchmarkTaskFamily; it never re-derives either.
#
# Phase 3 split into 3 independently compilable OBJECT sub-targets:
#   * sicnu_suitability_core     (10 TUs: DTOs, goals, profiles, assessor, report)
#   * sicnu_suitability_criteria ( 7 TUs: grid/labels/model/spatial/spectral/temporal/uncertainty)
#   * sicnu_suitability_adapters ( 3 TUs: store provider, teaching & agent adapters)

set(SICNU_SUITABILITY_CORE_SOURCES
  dataset_facts.cpp
  dataset_facts.h
  scene_candidate.cpp
  scene_candidate.h
  seasonality.cpp
  seasonality.h
  suitability_assessor.cpp
  suitability_assessor.h
  suitability_goal.cpp
  suitability_goal.h
  suitability_level.cpp
  suitability_level.h
  suitability_profiles.cpp
  suitability_profiles.h
  suitability_provider.cpp
  suitability_provider.h
  suitability_types.cpp
  suitability_types.h
  suitability_report.cpp
  suitability_report.h
)

set(SICNU_SUITABILITY_CRITERIA_SOURCES
  criteria_grid.cpp
  criteria_grid.h
  criteria_labels.cpp
  criteria_labels.h
  criteria_model.cpp
  criteria_model.h
  criteria_spatial.cpp
  criteria_spatial.h
  criteria_spectral.cpp
  criteria_spectral.h
  criteria_temporal.cpp
  criteria_temporal.h
  criteria_uncertainty.cpp
  criteria_uncertainty.h
)

set(SICNU_SUITABILITY_ADAPTER_SOURCES
  store_data_provider.cpp
  store_data_provider.h
  suitability_teaching.cpp
  suitability_teaching.h
  suitability_agent_adapter.cpp
  suitability_agent_adapter.h
)

# The three OBJECT sub-targets are spelled out explicitly (no foreach over a
# variable target name): the module-registry tooling parses CMake text, so
# sub-target names must be literal to be registrable in cmake/modules.json.
# Source lists, include dirs, links and properties are byte-identical to the
# former foreach body.
add_library(sicnu_suitability_core OBJECT ${SICNU_SUITABILITY_CORE_SOURCES})
target_include_directories(sicnu_suitability_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_suitability_core
  PUBLIC
    Qt6::Core
    Sicnu::data
    Sicnu::dataset
)
set_target_properties(sicnu_suitability_core PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)

add_library(sicnu_suitability_criteria OBJECT ${SICNU_SUITABILITY_CRITERIA_SOURCES})
target_include_directories(sicnu_suitability_criteria PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_suitability_criteria
  PUBLIC
    Qt6::Core
    Sicnu::data
    Sicnu::dataset
)
set_target_properties(sicnu_suitability_criteria PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)

add_library(sicnu_suitability_adapters OBJECT ${SICNU_SUITABILITY_ADAPTER_SOURCES})
target_include_directories(sicnu_suitability_adapters PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_suitability_adapters
  PUBLIC
    Qt6::Core
    Sicnu::data
    Sicnu::dataset
)
set_target_properties(sicnu_suitability_adapters PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)

qt_add_library(sicnu_suitability STATIC
  $<TARGET_OBJECTS:sicnu_suitability_core>
  $<TARGET_OBJECTS:sicnu_suitability_criteria>
  $<TARGET_OBJECTS:sicnu_suitability_adapters>
)

add_library(Sicnu::suitability ALIAS sicnu_suitability)

target_include_directories(sicnu_suitability
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_suitability
  PUBLIC
    Qt6::Core
    Sicnu::data
    Sicnu::dataset
)

# Same science-core layer guard as sicnu_dataset: no GUI, no network.
foreach(_tgt sicnu_suitability_core sicnu_suitability_criteria sicnu_suitability_adapters sicnu_suitability)
  foreach(SICNU_SUITABILITY_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
    get_target_property(SICNU_SUITABILITY_DIRECT_LINKS ${_tgt} LINK_LIBRARIES)
    if(SICNU_SUITABILITY_FORBIDDEN_LINK IN_LIST SICNU_SUITABILITY_DIRECT_LINKS)
      message(FATAL_ERROR
        "${_tgt} must not depend on forbidden target ${SICNU_SUITABILITY_FORBIDDEN_LINK}"
      )
    endif()
  endforeach()
endforeach()

set_target_properties(sicnu_suitability PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)
