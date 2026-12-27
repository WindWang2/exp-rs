###############################################################################
# src/plugins/assembly/CMakeLists.txt — Phase 3 feature-flagged UI / workbench
# component assembly host (headless Qt6::Core OBJECT library + unit test).
###############################################################################

add_library(sicnu_domain_assembly OBJECT
  domain_feature_flags.cpp
  domain_feature_flags.h
  workbench_component_host.cpp
  workbench_component_host.h
)

target_include_directories(sicnu_domain_assembly
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
)

target_link_libraries(sicnu_domain_assembly
  PUBLIC
    Qt6::Core
)

target_compile_features(sicnu_domain_assembly PUBLIC cxx_std_20)
set_target_properties(sicnu_domain_assembly PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  AUTOUIC OFF
)

# Headless layer guard: assembly planner must never link Widgets, QGIS, or app.
foreach(_forbidden Qt6::Widgets qgis_gui qgis_core Sicnu::app)
  get_target_property(_direct_links sicnu_domain_assembly LINK_LIBRARIES)
  if(_forbidden IN_LIST _direct_links)
    message(FATAL_ERROR
      "sicnu_domain_assembly must stay headless and never link ${_forbidden}")
  endif()
endforeach()

if(ENABLE_TESTS)
  add_executable(test_domain_assembly
    test_domain_assembly.cpp
    $<TARGET_OBJECTS:sicnu_domain_assembly>
  )
  target_include_directories(test_domain_assembly
    PRIVATE
      ${CMAKE_SOURCE_DIR}/src
      ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
  )
  target_link_libraries(test_domain_assembly
    PRIVATE
      Qt6::Core
  )
  target_compile_features(test_domain_assembly PRIVATE cxx_std_20)
  add_test(NAME test_domain_assembly COMMAND test_domain_assembly)
endif()
