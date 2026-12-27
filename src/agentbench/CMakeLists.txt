# src/agentbench — Deterministic Agent Evaluation & Benchmark Harness
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (schema / eval / reporting) while keeping sicnu_agentbench
# (Sicnu::agentbench) 100% backward compatible and strictly Qt/QGIS/GDAL-free.

set( _SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_AGENTBENCH_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_AGENTBENCH_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_AGENTBENCH_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Benchmark case schema, failure taxonomy, trace & JSON writer
add_library( sicnu_agentbench_schema OBJECT
    case_schema.cpp
    case_schema.h
    errors.h
    failure_taxonomy.cpp
    failure_taxonomy.h
    json_writer.cpp
    json_writer.h
    trace.cpp
    trace.h
    version.h
)

# 2) Evaluation engine, invariants & deterministic fake agent
add_library( sicnu_agentbench_eval OBJECT
    evaluator.cpp
    evaluator.h
    invariants.cpp
    invariants.h
    fake_agent.cpp
    fake_agent.h
)

# 3) Suite orchestration & report synthesis
add_library( sicnu_agentbench_reporting OBJECT
    report.cpp
    report.h
    suite.cpp
    suite.h
)

foreach( _ab_obj
    sicnu_agentbench_schema
    sicnu_agentbench_eval
    sicnu_agentbench_reporting
)
    target_include_directories( ${_ab_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_ab_obj} SYSTEM PRIVATE ${_SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_ab_obj} PRIVATE ${_SICNU_AGENTBENCH_JSONCPP_TARGET} )
    set_target_properties( ${_ab_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _ab_links ${_ab_obj} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _ab_links )
            message( FATAL_ERROR "${_ab_obj} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_agentbench STATIC
    $<TARGET_OBJECTS:sicnu_agentbench_schema>
    $<TARGET_OBJECTS:sicnu_agentbench_eval>
    $<TARGET_OBJECTS:sicnu_agentbench_reporting>
)
add_library( Sicnu::agentbench ALIAS sicnu_agentbench )

target_include_directories( sicnu_agentbench PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_agentbench PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_agentbench SYSTEM PUBLIC ${_SICNU_AGENTBENCH_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_agentbench PUBLIC ${_SICNU_AGENTBENCH_JSONCPP_TARGET} )
