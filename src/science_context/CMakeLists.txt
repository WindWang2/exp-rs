# Science Context Broker & Skill Router — Qt-free, jsoncpp + scientific_state.
# Projects passport / capability / recipe truths into exp.science_context.v1.
# No GUI, no network, no Control Center UI.
#
# Phase 4 modular split: 4 independently compilable OBJECT sub-targets
# (core / routing / assets / projections) with GDAL strictly isolated to _assets.

set( _SICNU_SC_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_SC_JSONCPP_TARGET jsoncpp )
elseif ( JSONCPP_LIBRARIES )
    set( _SICNU_SC_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
    set( _SICNU_SC_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
else()
    set( _SICNU_SC_JSONCPP_TARGET jsoncpp )
endif()

# 1) Core bundle, budget, cache, observability, observed state & sha256
add_library( sicnu_science_context_core OBJECT
    bundle.cpp
    context_budget.cpp
    context_cache.cpp
    observability.cpp
    observed_state.cpp
)

# 2) Broker & capability/recipe routing
add_library( sicnu_science_context_routing OBJECT
    broker.cpp
    capability_router.cpp
    recipe_router.cpp
)

# 3) Asset state provider, live resolver & optional GDAL facts collector
add_library( sicnu_science_context_assets OBJECT
    asset_state_provider.cpp
    live_asset_resolver.cpp
)

# 4) Agent adapter & planner/goal projections
add_library( sicnu_science_context_projections OBJECT
    agent_adapter.cpp
    planner_projection.cpp
    planner_goal_projection.cpp
)

set( _SICNU_SC_SUBTARGETS
    sicnu_science_context_core
    sicnu_science_context_routing
    sicnu_science_context_assets
    sicnu_science_context_projections
)

foreach( _sub IN LISTS _SICNU_SC_SUBTARGETS )
    target_include_directories( ${_sub} PUBLIC ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_SC_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_sub} SYSTEM PUBLIC ${_SICNU_SC_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_sub} PUBLIC Sicnu::ScientificState ${_SICNU_SC_JSONCPP_TARGET} )
    set_target_properties( ${_sub} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        CXX_STANDARD 17
    )
endforeach()

# Planner & live recipe authorities for routing and projections only.
target_link_libraries( sicnu_science_context_routing PUBLIC sicnu_planner )
target_link_libraries( sicnu_science_context_projections PUBLIC sicnu_planner )
if ( TARGET sicnu_recipes )
    target_link_libraries( sicnu_science_context_routing PUBLIC sicnu_recipes )
    target_link_libraries( sicnu_science_context_projections PUBLIC sicnu_recipes )
endif()

# Live GDAL facts collector (Qt-free; isolated strictly to _assets).
if ( TARGET Sicnu::ScientificStateGdal )
    target_sources( sicnu_science_context_assets PRIVATE gdal_asset_source.cpp )
    target_link_libraries( sicnu_science_context_assets PUBLIC Sicnu::ScientificStateGdal )
endif()

# Per-sub-target isolation guards: Qt/QGIS-free everywhere, GDAL isolated to _assets.
foreach( _sub IN LISTS _SICNU_SC_SUBTARGETS )
    get_target_property( _sub_links ${_sub} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_core qgis_gui Qt6::Network )
        if ( _forbidden IN_LIST _sub_links )
            message( FATAL_ERROR "${_sub} must remain Qt/QGIS/Network-free — found '${_forbidden}'" )
        endif()
    endforeach()
    if ( NOT _sub STREQUAL "sicnu_science_context_assets" )
        if ( Sicnu::ScientificStateGdal IN_LIST _sub_links )
            message( FATAL_ERROR "${_sub} must not link Sicnu::ScientificStateGdal (isolated to sicnu_science_context_assets)" )
        endif()
    endif()
endforeach()

add_library( sicnu_science_context STATIC
    $<TARGET_OBJECTS:sicnu_science_context_core>
    $<TARGET_OBJECTS:sicnu_science_context_routing>
    $<TARGET_OBJECTS:sicnu_science_context_assets>
    $<TARGET_OBJECTS:sicnu_science_context_projections>
)

add_library( Sicnu::ScienceContext ALIAS sicnu_science_context )

target_include_directories( sicnu_science_context PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries( sicnu_science_context PUBLIC
    Sicnu::ScientificState
    # R3 track 14: bundle -> ScientificGoal/PlanningContext projection. The
    # planner is a Qt-free leaf (contracts + jsoncpp), so this stays inside
    # the module's no-GUI discipline.
    sicnu_planner
)
# ADR 0218: goal fingerprints ride the shared sicnu_digest authority instead
# of a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_science_context PRIVATE sicnu_digest
)

# Live recipe authority: the registry stays the only store; the broker's
# RecipeRouter is a bounded projection synced from it (Qt-free, jsoncpp only).
if ( TARGET sicnu_recipes )
    target_link_libraries( sicnu_science_context PUBLIC sicnu_recipes )
endif()

# Live GDAL facts collector (Qt-free; the target is added unconditionally by
# src/scientific_state/gdal alongside this module).
if ( TARGET Sicnu::ScientificStateGdal )
    target_link_libraries( sicnu_science_context PUBLIC Sicnu::ScientificStateGdal )
endif()

if ( _SICNU_SC_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_science_context SYSTEM PUBLIC ${_SICNU_SC_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_science_context PUBLIC ${_SICNU_SC_JSONCPP_TARGET} )

set_target_properties( sicnu_science_context PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_STANDARD 17
)
