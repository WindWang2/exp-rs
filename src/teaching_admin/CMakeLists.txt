# Teacher Authoring & Assessment Console — headless domain library.
# Phase 5 modular split: organized into 4 independently compilable OBJECT
# sub-targets (authoring / rubric_packs / adapters / assessment) while keeping
# sicnu_teaching_admin (Sicnu::teaching_admin) 100% backward compatible.

# 1) Curriculum & LabSpec authoring, operator catalog, student projection
add_library(sicnu_teaching_admin_authoring OBJECT
  admin_types.h
  admin_errors.h
  json_util.h
  curriculum_editor.cpp
  curriculum_editor.h
  labspec_authoring.cpp
  labspec_authoring.h
  operator_catalog.cpp
  operator_catalog.h
  student_projection.cpp
  student_projection.h
)

# 2) Rubric builder & data pack manager (isolates sicnu_grader)
add_library(sicnu_teaching_admin_rubric_packs OBJECT
  rubric_builder.cpp
  rubric_builder.h
  data_pack_manager.cpp
  data_pack_manager.h
)

# 3) Script & grader CLI adapters + release preflight gate
add_library(sicnu_teaching_admin_adapters OBJECT
  script_adapters.cpp
  script_adapters.h
  grader_cli_adapter.cpp
  grader_cli_adapter.h
  release_preflight.cpp
  release_preflight.h
)

# 4) Batch assessment, feedback pack/delivery & class summary (isolates sicnu_geospatial + Sicnu::Platform)
add_library(sicnu_teaching_admin_assessment OBJECT
  batch_assessment.cpp
  batch_assessment.h
  feedback_pack.cpp
  feedback_pack.h
  feedback_delivery.cpp
  feedback_delivery.h
  class_summary.cpp
  class_summary.h
)

foreach(_ta_obj
  sicnu_teaching_admin_authoring
  sicnu_teaching_admin_rubric_packs
  sicnu_teaching_admin_adapters
  sicnu_teaching_admin_assessment
)
  target_include_directories(${_ta_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(${_ta_obj} PRIVATE
    Qt6::Core
    sicnu_lab_pack
    sicnu_data
  )
  set_target_properties(${_ta_obj} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC OFF
  )
endforeach()

target_link_libraries(sicnu_teaching_admin_rubric_packs PRIVATE sicnu_grader)
target_link_libraries(sicnu_teaching_admin_assessment PRIVATE
  Sicnu::Platform
  sicnu_geospatial
)

# Sub-target dependency isolation guards
foreach(_ta_no_geo
  sicnu_teaching_admin_authoring
  sicnu_teaching_admin_rubric_packs
  sicnu_teaching_admin_adapters
)
  get_target_property(_ta_links ${_ta_no_geo} LINK_LIBRARIES)
  foreach(_forbidden sicnu_geospatial Qt6::Widgets qgis_gui Qt6::Network Sicnu::app)
    if(_forbidden IN_LIST _ta_links)
      message(FATAL_ERROR "${_ta_no_geo} must not depend on forbidden target ${_forbidden}")
    endif()
  endforeach()
endforeach()

foreach(_ta_no_grader
  sicnu_teaching_admin_authoring
  sicnu_teaching_admin_adapters
  sicnu_teaching_admin_assessment
)
  get_target_property(_ta_links ${_ta_no_grader} LINK_LIBRARIES)
  if("sicnu_grader" IN_LIST _ta_links)
    message(FATAL_ERROR "${_ta_no_grader} must not depend on sicnu_grader (isolated to sicnu_teaching_admin_rubric_packs)")
  endif()
endforeach()

qt_add_library(sicnu_teaching_admin STATIC
  $<TARGET_OBJECTS:sicnu_teaching_admin_authoring>
  $<TARGET_OBJECTS:sicnu_teaching_admin_rubric_packs>
  $<TARGET_OBJECTS:sicnu_teaching_admin_adapters>
  $<TARGET_OBJECTS:sicnu_teaching_admin_assessment>
)
add_library(Sicnu::teaching_admin ALIAS sicnu_teaching_admin)

target_include_directories(sicnu_teaching_admin
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_teaching_admin
  PUBLIC
    Qt6::Core
    sicnu_lab_pack
    Sicnu::Platform
    sicnu_data
    sicnu_grader
)
# Only batch_assessment.cpp uses atomic_fs.h from sicnu_geospatial; kept PRIVATE
# so consumers of teaching_admin do not inherit geospatial headers.
target_link_libraries(sicnu_teaching_admin PRIVATE sicnu_geospatial)

# Guard against UI/network/app leakage into the headless teaching_admin domain.
foreach(SICNU_TA_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network Sicnu::app)
  get_target_property(SICNU_TA_DIRECT_LINKS sicnu_teaching_admin LINK_LIBRARIES)
  if(SICNU_TA_FORBIDDEN_LINK IN_LIST SICNU_TA_DIRECT_LINKS)
    message(FATAL_ERROR
      "sicnu_teaching_admin must not depend on forbidden target ${SICNU_TA_FORBIDDEN_LINK}"
    )
  endif()
endforeach()

set_target_properties(sicnu_teaching_admin PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
  AUTOMOC OFF
)
