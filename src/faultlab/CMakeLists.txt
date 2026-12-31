# src/faultlab — Scientific Fault Injection Lab Framework (RS14-13)
#
# Qt-free C++20 leaf library: the framework's semantics (scenario schema,
# sandbox contract, fault transforms, observables, expectations, runner)
# must stay unit-testable in a small pure C++ binary, so the core links
# jsoncpp only. GeoTIFF fixture I/O lives in the gdal/ sub-library.
#
# Phase 4 modular split: 3 independently compilable OBJECT sub-targets
# (core / transforms / runner) while keeping sicnu_faultlab 100% backward compatible.

set( _SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_FAULTLAB_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_FAULTLAB_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_FAULTLAB_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Core types, scenario schema, deterministic helpers, canonical JSON & sha256
add_library( sicnu_faultlab_core OBJECT
    deterministic.cpp
    fault_types.cpp
    fault_scenario.cpp
    util/canonical_json.cpp
)

# 2) Fixtures, sandbox, transforms & observables
add_library( sicnu_faultlab_transforms OBJECT
    fault_fixtures.cpp
    fault_sandbox.cpp
    fault_transforms.cpp
    fault_observables.cpp
)

# 3) Registry, expectations, diagnosis, reporting & runner
add_library( sicnu_faultlab_runner OBJECT
    fault_registry.cpp
    fault_expectations.cpp
    fault_diagnosis.cpp
    fault_report.cpp
    fault_runner.cpp
)

set( _SICNU_FAULTLAB_SUBTARGETS
    sicnu_faultlab_core
    sicnu_faultlab_transforms
    sicnu_faultlab_runner
)

foreach( _sub IN LISTS _SICNU_FAULTLAB_SUBTARGETS )
    target_include_directories( ${_sub} PUBLIC ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_sub} SYSTEM PUBLIC ${_SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_sub} PUBLIC ${_SICNU_FAULTLAB_JSONCPP_TARGET} )
    set_target_properties( ${_sub} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _sub_links ${_sub} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_core qgis_gui GDAL::GDAL SQLite::SQLite3 )
        if ( _forbidden IN_LIST _sub_links )
            message( FATAL_ERROR "${_sub} must remain Qt/QGIS/GDAL/SQLite-free — found '${_forbidden}'" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_faultlab STATIC
    $<TARGET_OBJECTS:sicnu_faultlab_core>
    $<TARGET_OBJECTS:sicnu_faultlab_transforms>
    $<TARGET_OBJECTS:sicnu_faultlab_runner>
)

add_library( Sicnu::faultlab ALIAS sicnu_faultlab )

target_include_directories( sicnu_faultlab PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_faultlab PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_faultlab SYSTEM PUBLIC ${_SICNU_FAULTLAB_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_faultlab PUBLIC ${_SICNU_FAULTLAB_JSONCPP_TARGET} )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_faultlab PRIVATE sicnu_digest )
