###############################################################################
# src/plugins/framework/CMakeLists.txt — plugin host runtime (Phase D–S bridge)
#
# Phase 3 split into two OBJECT sub-targets while keeping `sicnu_plugins_framework`
# 100% backward compatible:
#   * sicnu_plugins_framework_core (OBJECT, headless Qt6::Core — 0 Qt6::Widgets)
#   * sicnu_plugins_framework_ui   (OBJECT, Qt6::Widgets UI host & schema renderer)
#   * sicnu_plugins_framework      (STATIC aggregate + sicnu_domain_assembly)
###############################################################################

set(EXPRS_FRAMEWORK_CORE_SOURCES
  plugin_operator_adapter.cpp
  external_tool_operator.cpp
  data_provider_registry.cpp
  plugin_agent_tool_provider.cpp
  plugin_execution_barrier.cpp
  plugin_model_runtime_bridge.cpp
  plugin_runtime_host.cpp
)

set(EXPRS_FRAMEWORK_UI_SOURCES
  plugin_ui_host.cpp
  plugin_ui_schema_host.cpp
)

add_library(sicnu_plugins_framework_core OBJECT ${EXPRS_FRAMEWORK_CORE_SOURCES})
target_include_directories(sicnu_plugins_framework_core
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
)
target_link_libraries(sicnu_plugins_framework_core
  PUBLIC
    sicnu_sdk
    sicnu_plugins_hostprocess
    sicnu_operators
    sicnu_processing
    sicnu_agent
    jsoncpp
    Qt6::Core
)
target_compile_features(sicnu_plugins_framework_core PUBLIC cxx_std_20)
set_target_properties(sicnu_plugins_framework_core PROPERTIES
  AUTOMOC ON
  POSITION_INDEPENDENT_CODE ON
)

# Headless guard: plugin framework core must never link Qt6::Widgets or qgis_gui.
foreach(_forbidden Qt6::Widgets qgis_gui Sicnu::app)
  get_target_property(_direct_links sicnu_plugins_framework_core LINK_LIBRARIES)
  if(_forbidden IN_LIST _direct_links)
    message(FATAL_ERROR
      "sicnu_plugins_framework_core must remain headless and never link ${_forbidden}")
  endif()
endforeach()

add_library(sicnu_plugins_framework_ui OBJECT ${EXPRS_FRAMEWORK_UI_SOURCES})
target_include_directories(sicnu_plugins_framework_ui
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
)
target_link_libraries(sicnu_plugins_framework_ui
  PUBLIC
    sicnu_sdk
    jsoncpp
    Qt6::Core
    Qt6::Widgets
)
target_compile_features(sicnu_plugins_framework_ui PUBLIC cxx_std_20)
set_target_properties(sicnu_plugins_framework_ui PROPERTIES
  AUTOMOC ON
  POSITION_INDEPENDENT_CODE ON
)

add_library(sicnu_plugins_framework STATIC
  $<TARGET_OBJECTS:sicnu_plugins_framework_core>
  $<TARGET_OBJECTS:sicnu_plugins_framework_ui>
  $<TARGET_OBJECTS:sicnu_domain_assembly>
)

target_include_directories(sicnu_plugins_framework
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
)

target_link_libraries(sicnu_plugins_framework
  PUBLIC
    sicnu_sdk
    sicnu_plugins_hostprocess
    sicnu_operators
    sicnu_processing
    sicnu_agent
    jsoncpp
    Qt6::Core
    Qt6::Widgets
)

target_compile_features(sicnu_plugins_framework PUBLIC cxx_std_20)
set_target_properties(sicnu_plugins_framework PROPERTIES
  AUTOMOC ON
  POSITION_INDEPENDENT_CODE ON
)
