# src/repair_planner — RS14-03 Scientific Repair Planner (ADR 0174)
#
# Explicit, auditable, rejectable repair candidate plans over preflight
# findings. Plain C++20 + jsoncpp; deliberately no Qt and no sicnu library
# dependencies so the planner stays a portable leaf (same discipline as
# src/contracts). Planning-only: nothing here executes a repair.

add_library( sicnu_repair_planner STATIC
    # ADR 0218: the repository's single SHA-256 (compiled in; no new link).
    ${CMAKE_SOURCE_DIR}/src/platform/digest.cpp
    repair_schema.cpp
    repair_requirement.cpp
    repair_provider.cpp
    repair_policy.cpp
    repair_planner.cpp
    repair_view.cpp
    repair_state.cpp
)

target_include_directories( sicnu_repair_planner PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_repair_planner PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    # Embedded into SHARED consumers (sicnu_agent's live capability adapter):
    # the leaf must stay linkable into shared libraries.
    POSITION_INDEPENDENT_CODE ON
)

# Same jsoncpp resolution as sicnu_contracts: the canonical target when the
# vendored/built target exists, pkg-config fallback otherwise.
if ( TARGET jsoncpp )
    target_link_libraries( sicnu_repair_planner PUBLIC jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        target_include_directories( sicnu_repair_planner SYSTEM PUBLIC ${JSONCPP_INCLUDE_DIRS} )
        target_link_libraries( sicnu_repair_planner PUBLIC ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        target_link_libraries( sicnu_repair_planner PUBLIC jsoncpp_lib )
    endif()
endif()
