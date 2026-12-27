# src/agent/autonomy — RS14-12 Teaching Autonomy Ladder Policy Leaf
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / engine / observability) while keeping sicnu_autonomy
# (Sicnu::autonomy) 100% backward compatible and strictly Qt/QGIS/GDAL-free.

set(_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS "")
if(NOT TARGET jsoncpp AND NOT TARGET jsoncpp_lib)
  find_package(jsoncpp QUIET)
endif()
if(TARGET jsoncpp)
  set(_SICNU_AUTONOMY_JSONCPP_TARGET jsoncpp)
elseif(TARGET jsoncpp_lib)
  set(_SICNU_AUTONOMY_JSONCPP_TARGET jsoncpp_lib)
elseif(JSONCPP_LIBRARIES)
  set(_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS})
  set(_SICNU_AUTONOMY_JSONCPP_TARGET ${JSONCPP_LIBRARIES})
else()
  set(_SICNU_AUTONOMY_JSONCPP_TARGET jsoncpp)
endif()

# 1) Autonomy levels, capabilities & action classification
add_library(sicnu_autonomy_model OBJECT
  autonomy_level.cpp
  autonomy_level.h
  autonomy_capability.cpp
  autonomy_capability.h
  autonomy_classification.cpp
  autonomy_classification.h
)

# 2) Policy rules, decision engine & state holder
add_library(sicnu_autonomy_engine OBJECT
  autonomy_policy.cpp
  autonomy_policy.h
  autonomy_decision.cpp
  autonomy_decision.h
  autonomy_holder.cpp
  autonomy_holder.h
  fake_action_provider.h
)

# 3) Audit trail & UI/agent projections
add_library(sicnu_autonomy_observability OBJECT
  autonomy_audit.cpp
  autonomy_audit.h
  autonomy_projection.cpp
  autonomy_projection.h
)

foreach(_aut_obj
  sicnu_autonomy_model
  sicnu_autonomy_engine
  sicnu_autonomy_observability
)
  target_include_directories(${_aut_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src)
  if(_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS)
    target_include_directories(${_aut_obj} PRIVATE ${_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS})
  endif()
  target_link_libraries(${_aut_obj} PRIVATE ${_SICNU_AUTONOMY_JSONCPP_TARGET})
  set_target_properties(${_aut_obj} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )
  get_target_property(_aut_links ${_aut_obj} LINK_LIBRARIES)
  foreach(_forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL)
    if(_forbidden IN_LIST _aut_links)
      message(FATAL_ERROR "${_aut_obj} must not depend on forbidden target ${_forbidden}")
    endif()
  endforeach()
endforeach()

add_library(sicnu_autonomy STATIC
  $<TARGET_OBJECTS:sicnu_autonomy_model>
  $<TARGET_OBJECTS:sicnu_autonomy_engine>
  $<TARGET_OBJECTS:sicnu_autonomy_observability>
)
add_library(Sicnu::autonomy ALIAS sicnu_autonomy)

target_include_directories(sicnu_autonomy
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)
if(_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS)
  target_include_directories(sicnu_autonomy PUBLIC ${_SICNU_AUTONOMY_JSONCPP_INCLUDE_DIRS})
endif()
target_link_libraries(sicnu_autonomy PUBLIC ${_SICNU_AUTONOMY_JSONCPP_TARGET})

set_target_properties(sicnu_autonomy PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)
