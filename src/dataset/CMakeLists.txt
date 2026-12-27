# Scientific dataset foundation (Foundation 5.0, ADR 0134).
#
# sicnu_dataset owns dataset identity/versioning, samples, annotations, label
# ontology, splits/leakage, quality and catalog contracts. It depends on
# Sicnu::data for the shared Result/Diagnostic vocabulary and the canonical
# JSON serializer — it never re-derives either. Headers stay Qt-only (like
# sicnu_data); SQLite is a PRIVATE detail of the store.
#
# Phase 3 split into 3 independently compilable OBJECT sub-targets:
#   * sicnu_dataset_core  (12 TUs: pure value types, manifest, ontology, WKT — 0 SQLite3)
#   * sicnu_dataset_store ( 5 TUs: SQLite persistence & sample catalog)
#   * sicnu_dataset_qa    ( 7 TUs: QA, fold/leakage audit, patch generator, foundry — 0 SQLite3)

set(SICNU_DATASET_CORE_SOURCES
  annotation.cpp
  annotation.h
  dataset_ids.cpp
  dataset_ids.h
  dataset_types.cpp
  dataset_types.h
  dataset_manifest.cpp
  dataset_manifest.h
  dataset_fingerprint.cpp
  dataset_fingerprint.h
  dataset_version.cpp
  dataset_version.h
  deterministic_random.cpp
  deterministic_random.h
  label_schema.cpp
  label_schema.h
  sample.cpp
  sample.h
  split.cpp
  split.h
  wkt.cpp
  wkt.h
  feature_table.cpp
  feature_table.h
)

set(SICNU_DATASET_STORE_SOURCES
  dataset_store.cpp
  dataset_store.h
  dataset_store_impl.h
  dataset_store_samples.cpp
  dataset_store_splits.cpp
  dataset_store_facets.cpp
  sample_catalog.cpp
  sample_catalog.h
)

set(SICNU_DATASET_QA_SOURCES
  dataset_quality.cpp
  dataset_quality.h
  fold_audit.cpp
  fold_audit.h
  leakage_audit.cpp
  leakage_audit.h
  patch_generator.cpp
  patch_generator.h
  sample_promotion.cpp
  sample_promotion.h
  dataset_qa_report.cpp
  dataset_qa_report.h
  foundry_service.cpp
  foundry_service.h
)

add_library(sicnu_dataset_core OBJECT ${SICNU_DATASET_CORE_SOURCES})
target_include_directories(sicnu_dataset_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_dataset_core PUBLIC Qt6::Core Sicnu::data)

add_library(sicnu_dataset_store OBJECT ${SICNU_DATASET_STORE_SOURCES})
target_include_directories(sicnu_dataset_store PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_dataset_store
  PUBLIC
    Qt6::Core
    Sicnu::data
  PRIVATE
    SQLite::SQLite3
    sicnu_runtime
)

add_library(sicnu_dataset_qa OBJECT ${SICNU_DATASET_QA_SOURCES})
target_include_directories(sicnu_dataset_qa PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(sicnu_dataset_qa PUBLIC Qt6::Core Sicnu::data)

foreach(_sub_tgt sicnu_dataset_core sicnu_dataset_store sicnu_dataset_qa)
  set_target_properties(${_sub_tgt} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )
endforeach()

qt_add_library(sicnu_dataset STATIC
  $<TARGET_OBJECTS:sicnu_dataset_core>
  $<TARGET_OBJECTS:sicnu_dataset_store>
  $<TARGET_OBJECTS:sicnu_dataset_qa>
)

add_library(Sicnu::dataset ALIAS sicnu_dataset)

target_include_directories(sicnu_dataset
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_dataset
  PUBLIC
    Qt6::Core
    Sicnu::data
  PRIVATE
    SQLite::SQLite3
    # Unified trace + fault registry (Verification Platform 8.0): the store
    # commit seams emit exp.trace.v1 records and probe SICNU_FAULT_POINT.
    # PRIVATE keeps the science-core layer guards (no GUI/network) intact.
    sicnu_runtime
)

# The dataset layer must stay free of GUI and network dependencies, mirroring
# the sicnu_data layer guard: GUI couples the science core to the shell and
# network I/O belongs to the host. Also keep SQLite3 isolated in store.
foreach(_tgt sicnu_dataset_core sicnu_dataset_store sicnu_dataset_qa sicnu_dataset)
  foreach(SICNU_DATASET_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
    get_target_property(SICNU_DATASET_DIRECT_LINKS ${_tgt} LINK_LIBRARIES)
    if(SICNU_DATASET_FORBIDDEN_LINK IN_LIST SICNU_DATASET_DIRECT_LINKS)
      message(FATAL_ERROR
        "${_tgt} must not depend on forbidden target ${SICNU_DATASET_FORBIDDEN_LINK}"
      )
    endif()
  endforeach()
endforeach()

foreach(_pure_tgt sicnu_dataset_core sicnu_dataset_qa)
  get_target_property(_pure_links ${_pure_tgt} LINK_LIBRARIES)
  if("SQLite::SQLite3" IN_LIST _pure_links)
    message(FATAL_ERROR "${_pure_tgt} must not link SQLite::SQLite3 (isolated to sicnu_dataset_store)")
  endif()
endforeach()

set_target_properties(sicnu_dataset PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)
