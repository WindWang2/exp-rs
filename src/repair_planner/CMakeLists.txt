# src/repair_planner — Scientific Repair Planning & Remediation Leaf
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / engine / projections) while keeping sicnu_repair_planner
# 100% backward compatible and strictly Qt/QGIS/GDAL-free.

set( _SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_REPAIR_PLANNER_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_REPAIR_PLANNER_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_REPAIR_PLANNER_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Digest, repair schema, requirements & provider interfaces
add_library( sicnu_repair_planner_model OBJECT
    repair_schema.cpp
    repair_requirement.cpp
    repair_provider.cpp
)

# 2) Repair policy & remediation planner engine
add_library( sicnu_repair_planner_engine OBJECT
    repair_policy.cpp
    repair_planner.cpp
)

# 3) Repair view & state projections
add_library( sicnu_repair_planner_projections OBJECT
    repair_view.cpp
    repair_state.cpp
)

foreach( _rp_obj
    sicnu_repair_planner_model
    sicnu_repair_planner_engine
    sicnu_repair_planner_projections
)
    target_include_directories( ${_rp_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_rp_obj} SYSTEM PRIVATE ${_SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_rp_obj} PRIVATE ${_SICNU_REPAIR_PLANNER_JSONCPP_TARGET} )
    set_target_properties( ${_rp_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _rp_links ${_rp_obj} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _rp_links )
            message( FATAL_ERROR "${_rp_obj} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_repair_planner STATIC
    $<TARGET_OBJECTS:sicnu_repair_planner_model>
    $<TARGET_OBJECTS:sicnu_repair_planner_engine>
    $<TARGET_OBJECTS:sicnu_repair_planner_projections>
)

target_include_directories( sicnu_repair_planner PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_repair_planner PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_repair_planner SYSTEM PUBLIC ${_SICNU_REPAIR_PLANNER_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_repair_planner PUBLIC ${_SICNU_REPAIR_PLANNER_JSONCPP_TARGET} )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_repair_planner PRIVATE sicnu_digest )
