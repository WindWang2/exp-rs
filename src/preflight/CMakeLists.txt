# src/preflight — Scientific Preflight Engine (RS14-02)
#
# Execution-gate layer: judges whether an operation SHOULD be run
# scientifically before it runs, as typed findings + a versioned,
# deterministic PreflightReport. Plain C++20 + jsoncpp with ONE recorded
# exception: the digest paths (engine.cpp / report.cpp / render.cpp) compile
# the Qt-side canonical-JSON authority header and link sicnu_data so report
# and request digests ride the platform's single serializer (R12-E D8).
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (model / rules / engine), strictly isolating sicnu_data to
# sicnu_preflight_engine while keeping sicnu_preflight_model and
# sicnu_preflight_rules pure Qt/QGIS/GDAL-free C++20 + jsoncpp leaves and
# keeping sicnu_preflight (Sicnu::Preflight) 100% backward compatible.

# Same jsoncpp resolution as sicnu_contracts: canonical target when it
# exists, pkg-config fallback otherwise.
set( _SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_PREFLIGHT_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_PREFLIGHT_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_PREFLIGHT_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Pure C++20 + jsoncpp domain model: findings, provider contracts, rule base
add_library( sicnu_preflight_model OBJECT
    finding.cpp
    provider.cpp
    rule.cpp
)

# 2) Pure C++20 + jsoncpp rule catalog, capability mirror & runtime adapter
add_library( sicnu_preflight_rules OBJECT
    rules.cpp
    capability_mirror.cpp
    runtime_adapter.cpp
)

# 3) Evaluation engine, canonical-JSON digest report & renderer (isolates sicnu_data R12-E D8)
add_library( sicnu_preflight_engine OBJECT
    report.cpp
    engine.cpp
    render.cpp
)

foreach( _pf_obj
    sicnu_preflight_model
    sicnu_preflight_rules
    sicnu_preflight_engine
)
    target_include_directories( ${_pf_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_pf_obj} SYSTEM PRIVATE ${_SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_pf_obj} PRIVATE ${_SICNU_PREFLIGHT_JSONCPP_TARGET} )
    set_target_properties( ${_pf_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
endforeach()

target_link_libraries( sicnu_preflight_engine PRIVATE sicnu_data )

# Enforce pure Qt/GDAL/sicnu_data-free leaf discipline on model & rules sub-targets
foreach( _pf_leaf sicnu_preflight_model sicnu_preflight_rules )
    get_target_property( _pf_links ${_pf_leaf} LINK_LIBRARIES )
    foreach( _forbidden sicnu_data Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _pf_links )
            message( FATAL_ERROR "${_pf_leaf} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

get_target_property( _pf_engine_links sicnu_preflight_engine LINK_LIBRARIES )
foreach( _forbidden Qt6::Widgets qgis_gui )
    if ( _forbidden IN_LIST _pf_engine_links )
        message( FATAL_ERROR "sicnu_preflight_engine must not depend on forbidden UI target ${_forbidden}" )
    endif()
endforeach()

add_library( sicnu_preflight STATIC
    $<TARGET_OBJECTS:sicnu_preflight_model>
    $<TARGET_OBJECTS:sicnu_preflight_rules>
    $<TARGET_OBJECTS:sicnu_preflight_engine>
)

# Slice B: the facts adapter consumes the scientific_state passport types and
# reuses its vocabulary writers (single source of the modality/kind wire
# strings). Both libraries stay Qt/QGIS/GDAL-free jsoncpp leaves; CMake
# resolves the target name at generate time (it is add_subdirectory'ed later
# in the root file — see src/study/bridge for the precedent).
add_library( sicnu_preflight_state_adapter STATIC
    asset_state_adapter.cpp
)
target_link_libraries( sicnu_preflight_state_adapter PUBLIC
    sicnu_preflight
    sicnu_scientific_state
)
set_target_properties( sicnu_preflight_state_adapter PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)
add_library( Sicnu::PreflightStateAdapter ALIAS sicnu_preflight_state_adapter )

target_include_directories( sicnu_preflight PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_preflight PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    # Consumers include the shared sicnu_agent library (preflight:check tool
    # shell) — same PIC requirement the recipes libraries carry for the same
    # reason (fix/build precedent 39cd3f862).
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_preflight SYSTEM PUBLIC ${_SICNU_PREFLIGHT_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_preflight PUBLIC ${_SICNU_PREFLIGHT_JSONCPP_TARGET} )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_preflight PRIVATE sicnu_digest )

# R12-E D8 — the ONE recorded exception to the no-Qt/GDAL leaf rule above:
# the report/request digests must ride the platform's single canonical JSON
# authority, sicnu::data::canonicalizeJsonRfc8785 (#1387), not a module-local
# jsoncpp writer; a second serializer is exactly how evidence doubles beyond
# 12 significant digits came to digest differently from every other path.
# PUBLIC, not PRIVATE: the canonicalizer's declaration lives in a Qt header,
# so consumers verifying digests against the authority need the include path
# through this edge. Acyclic by inspection: sicnu_data links Qt6::Core, GDAL,
# SQLite, sicnu_runtime, sicnu_geospatial, Sicnu::Platform and jsoncpp —
# nothing in that closure links back to sicnu_preflight.
target_link_libraries( sicnu_preflight PUBLIC sicnu_data )

add_library( Sicnu::Preflight ALIAS sicnu_preflight )
