# src/planner — RS14-09 Scientific Task Planner (recovery of PR #1193)
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / engine / projections) while keeping sicnu_planner 100%
# backward compatible and strictly Qt/QGIS/GDAL-free.

set( _SICNU_PLANNER_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_PLANNER_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_PLANNER_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_PLANNER_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_PLANNER_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Planner vocabulary, digest, goal, context & plan schema
add_library( sicnu_planner_model OBJECT
    planner_vocab.cpp
    scientific_goal.cpp
    planning_context.cpp
    scientific_plan.cpp
)

# 2) Deterministic planning rules, core solver, constraints & proposal synthesis
add_library( sicnu_planner_engine OBJECT
    planner_rules.cpp
    planner_core.cpp
    planner_constraints.cpp
    planner_proposal.cpp
)

# 3) IR & teaching projections
add_library( sicnu_planner_projections OBJECT
    plan_ir_projection.cpp
    plan_teaching.cpp
)

foreach( _pl_obj
    sicnu_planner_model
    sicnu_planner_engine
    sicnu_planner_projections
)
    target_include_directories( ${_pl_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_PLANNER_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_pl_obj} SYSTEM PRIVATE ${_SICNU_PLANNER_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_pl_obj} PRIVATE sicnu_contracts ${_SICNU_PLANNER_JSONCPP_TARGET} )
    set_target_properties( ${_pl_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _pl_links ${_pl_obj} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _pl_links )
            message( FATAL_ERROR "${_pl_obj} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_planner STATIC
    $<TARGET_OBJECTS:sicnu_planner_model>
    $<TARGET_OBJECTS:sicnu_planner_engine>
    $<TARGET_OBJECTS:sicnu_planner_projections>
)

target_include_directories( sicnu_planner PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_planner PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

target_link_libraries( sicnu_planner PUBLIC sicnu_contracts )
if ( _SICNU_PLANNER_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_planner SYSTEM PUBLIC ${_SICNU_PLANNER_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_planner PUBLIC ${_SICNU_PLANNER_JSONCPP_TARGET} )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_planner PRIVATE sicnu_digest )
