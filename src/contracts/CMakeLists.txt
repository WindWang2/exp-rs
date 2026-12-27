# src/contracts — Machine-readable scientific contract layer (Phase 9)
#
# Phase 5 modular split: organized into 3 independently compilable OBJECT
# sub-targets (scanners / graph / analysis) while keeping sicnu_contracts and
# contract_inventory 100% backward compatible and strictly Qt/QGIS/GDAL-free.

set( _SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_CONTRACTS_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_CONTRACTS_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_CONTRACTS_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Lexical & source scanners (text, operator params, command refs, error codes)
add_library( sicnu_contracts_scanners OBJECT
    text_scan.cpp
    operator_param_scanner.cpp
    command_ref_scanner.cpp
    error_code_scanner.cpp
)

# 2) Contract descriptors & dependency graph assembly
add_library( sicnu_contracts_graph OBJECT
    contract_descriptor.cpp
    contract_graph.cpp
    graph_assembly.cpp
)

# 3) Scientific contract semantics, determinism census & snapshot diffing
add_library( sicnu_contracts_analysis OBJECT
    scientific_contract.cpp
    determinism_census.cpp
    snapshot_diff.cpp
)

foreach( _ct_obj
    sicnu_contracts_scanners
    sicnu_contracts_graph
    sicnu_contracts_analysis
)
    target_include_directories( ${_ct_obj} PRIVATE ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_ct_obj} SYSTEM PRIVATE ${_SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_ct_obj} PRIVATE ${_SICNU_CONTRACTS_JSONCPP_TARGET} )
    set_target_properties( ${_ct_obj} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property( _ct_links ${_ct_obj} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_gui GDAL::GDAL )
        if ( _forbidden IN_LIST _ct_links )
            message( FATAL_ERROR "${_ct_obj} must not depend on forbidden target ${_forbidden}" )
        endif()
    endforeach()
endforeach()

add_library( sicnu_contracts STATIC
    $<TARGET_OBJECTS:sicnu_contracts_scanners>
    $<TARGET_OBJECTS:sicnu_contracts_graph>
    $<TARGET_OBJECTS:sicnu_contracts_analysis>
)

target_include_directories( sicnu_contracts PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_contracts PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

if ( _SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_contracts SYSTEM PUBLIC ${_SICNU_CONTRACTS_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_contracts PUBLIC ${_SICNU_CONTRACTS_JSONCPP_TARGET} )

# Standalone inventory generator CLI (kept unchanged)
add_executable( contract_inventory tool/contract_inventory_main.cpp )
target_link_libraries( contract_inventory PRIVATE
    sicnu_contracts
    sicnu_operators
)
