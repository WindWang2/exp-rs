# Parameter Sensitivity & Uncertainty Studio (RS14-07).
# Core study layer: spec, samplers, runner, analysis, export. Depends on the
# experiment authority (store/recorder/matrix) — never on a second store.
# Headers stay Qt Core only; SQLite arrives transitively (PRIVATE).
#
# Phase 7 split: 7 TUs partitioned into 2 OBJECT sub-targets
# (sicnu_study_core, sicnu_study_export) while keeping sicnu_study /
# Sicnu::study 100% backward compatible.

function(_sicnu_study_configure_target target_name)
  target_include_directories(${target_name}
    PUBLIC
      ${CMAKE_SOURCE_DIR}/src
  )

  target_link_libraries(${target_name}
    PUBLIC
      Qt6::Core
      Sicnu::experiment
    PRIVATE
      GDAL::GDAL # raster reading for the spatial difference adapter only
      # R6: sidecar-class writes route through the platform durable-sidecar authority.
      Sicnu::Platform
  )

  # Same science-core layer guard as sicnu_experiment: no GUI, no network.
  foreach(SICNU_STUDY_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
    get_target_property(SICNU_STUDY_DIRECT_LINKS ${target_name} LINK_LIBRARIES)
    if(SICNU_STUDY_FORBIDDEN_LINK IN_LIST SICNU_STUDY_DIRECT_LINKS)
      message(FATAL_ERROR
        "${target_name} must not depend on forbidden target ${SICNU_STUDY_FORBIDDEN_LINK}"
      )
    endif()
  endforeach()

  set_target_properties(${target_name} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC OFF
  )
endfunction()

# Sub-target 1: Spec, sampling, execution runner & sensitivity analysis (4 TU)
add_library(sicnu_study_core OBJECT
  study_spec.cpp
  study_spec.h
  study_sampling.cpp
  study_sampling.h
  study_execution.h
  study_runner.cpp
  study_runner.h
  study_analysis.cpp
  study_analysis.h
)
_sicnu_study_configure_target(sicnu_study_core)

# Sub-target 2: Spatial diff adapter, export & report generation (3 TU)
add_library(sicnu_study_export OBJECT
  study_spatial.cpp
  study_spatial.h
  study_export.cpp
  study_export.h
  study_report_export.cpp
  study_report_export.h
)
_sicnu_study_configure_target(sicnu_study_export)

# Backward-compatible aggregate static library (0 direct .cpp sources).
qt_add_library(sicnu_study STATIC
  $<TARGET_OBJECTS:sicnu_study_core>
  $<TARGET_OBJECTS:sicnu_study_export>
)
add_library(Sicnu::study ALIAS sicnu_study)
_sicnu_study_configure_target(sicnu_study)
