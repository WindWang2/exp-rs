# src/verification — the verification core (ADR 0218).
#
# One compiled home for the repository's verifiers: the three-valued
# scientific check packs (RS14-10: status_lattice + result_lattice) AND the
# ADR 0172 experiment verifier (engine, spec/report serde, packs, levels,
# locale, render, projections) that used to compile into the src/verify leaf.
# The src/verify forwarding layer and its sicnu_verifier compat alias were
# removed in arch-debt-layer2: this directory is the single verification
# core. Each side keeps its own namespace and wire
# formats; what they share is the verdict algebra and the single digest.
#
# Three-valued verification (Pass / Fail / Indeterminate) over declared
# expectations. Plain C++20 + jsoncpp; deliberately NO Qt, no QGIS, no I/O, no
# clock, no threads — the module must be usable from the CLI and testable
# headless, and a report has to be byte-reproducible across runs.
#
# The sha256 digest (verification/digest.cpp) and the shared sicnu_digest
# authority (ADR 0218, linked PRIVATE into the parent below) keep this module
# free of another digest implementation or a downstream library dependency.
#
# Phase 4 modular split: organized into 4 independently compilable OBJECT
# sub-targets (core / checks / packs / legacy_engine) while keeping
# sicnu_verification 100% backward compatible.

# Same jsoncpp resolution chain as sicnu_contracts / sicnu_operators: the
# canonical target when the vendored build provides one, pkg-config next, a
# CONFIG package last.
set( _SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS "" )
if ( TARGET jsoncpp )
    set( _SICNU_VERIFICATION_JSONCPP_TARGET jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        set( _SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS ${JSONCPP_INCLUDE_DIRS} )
        set( _SICNU_VERIFICATION_JSONCPP_TARGET ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        set( _SICNU_VERIFICATION_JSONCPP_TARGET jsoncpp_lib )
    endif()
endif()

# 1) Core semantics: lattice, closed code table, canonical JSON, evidence & sha256
add_library( sicnu_verification_core OBJECT
    status_lattice.cpp
    failure_codes.cpp
    canonical_json.cpp
    verification_types.cpp
    availability.cpp
    evidence.cpp
    spec.cpp
    digest.cpp
)

# 2) Runners & 7 scientific check families
add_library( sicnu_verification_checks OBJECT
    check_runner.cpp
    report.cpp
    checks_state.cpp
    checks_artifact.cpp
    checks_numeric.cpp
    checks_relational.cpp
    checks_provenance.cpp
    checks_reproducibility.cpp
    checks_cross_output.cpp
)

# 3) Pack composition, builtin contract-derived packs & teaching/agent renderers
add_library( sicnu_verification_packs OBJECT
    pack.cpp
    packs_builtin.cpp
    render_teaching.cpp
    render_agent.cpp
)

# 4) ADR 0172 experiment verifier (moved from src/verify, ADR 0218)
add_library( sicnu_verification_legacy_engine OBJECT
    verify_status.cpp
    verify_locale.cpp
    verify_error_codes.cpp
    verify_types.cpp
    verify_engine.cpp
    verify_pack.cpp
    verify_levels.cpp
    verify_render.cpp
    projections.cpp
)

set( _SICNU_VERIFICATION_SUBTARGETS
    sicnu_verification_core
    sicnu_verification_checks
    sicnu_verification_packs
    sicnu_verification_legacy_engine
)

foreach( _sub IN LISTS _SICNU_VERIFICATION_SUBTARGETS )
    target_include_directories( ${_sub} PUBLIC ${CMAKE_SOURCE_DIR}/src )
    if ( _SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS )
        target_include_directories( ${_sub} SYSTEM PUBLIC ${_SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS} )
    endif()
    target_link_libraries( ${_sub} PUBLIC ${_SICNU_VERIFICATION_JSONCPP_TARGET} )
    set_target_properties( ${_sub} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
endforeach()

# packs_builtin.cpp derives packs from the scientific-contract registry, which
# is the single source of truth for operator domains / scale offsets / NoData
# and provenance expectations. Only sicnu_verification_packs needs it.
target_link_libraries( sicnu_verification_packs PRIVATE sicnu_contracts )

# Per-sub-target isolation guards: Qt-free / QGIS-free / GDAL-free / SQLite-free,
# and non-pack sub-targets must not pull sicnu_contracts.
foreach( _sub IN LISTS _SICNU_VERIFICATION_SUBTARGETS )
    get_target_property( _sub_links ${_sub} LINK_LIBRARIES )
    foreach( _forbidden Qt6::Core Qt6::Widgets qgis_core qgis_gui GDAL::GDAL SQLite::SQLite3 )
        if ( _forbidden IN_LIST _sub_links )
            message( FATAL_ERROR "${_sub} must remain Qt/QGIS/GDAL/SQLite-free — found '${_forbidden}'" )
        endif()
    endforeach()
    if ( NOT _sub STREQUAL "sicnu_verification_packs" )
        if ( sicnu_contracts IN_LIST _sub_links )
            message( FATAL_ERROR "${_sub} must not link sicnu_contracts (isolated to sicnu_verification_packs)" )
        endif()
    endif()
endforeach()

add_library( sicnu_verification STATIC
    $<TARGET_OBJECTS:sicnu_verification_core>
    $<TARGET_OBJECTS:sicnu_verification_checks>
    $<TARGET_OBJECTS:sicnu_verification_packs>
    $<TARGET_OBJECTS:sicnu_verification_legacy_engine>
)

target_include_directories( sicnu_verification PUBLIC ${CMAKE_SOURCE_DIR}/src )

set_target_properties( sicnu_verification PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    # The ADR 0172 verifier objects (moved here from sicnu_verifier) reach
    # SHARED consumers through sicnu_verify_adapters(_gdal) — the
    # libsicnu_agent composer — so they must be PIC, as that leaf was (R21-E).
    POSITION_INDEPENDENT_CODE ON
)

target_link_libraries( sicnu_verification PRIVATE sicnu_contracts )
# ADR 0218: digest symbols ride the shared sicnu_digest authority instead of
# a compiled-in copy (standing-gates-green track).
target_link_libraries( sicnu_verification PRIVATE sicnu_digest )
if ( _SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS )
    target_include_directories( sicnu_verification SYSTEM PUBLIC ${_SICNU_VERIFICATION_JSONCPP_INCLUDE_DIRS} )
endif()
target_link_libraries( sicnu_verification PUBLIC ${_SICNU_VERIFICATION_JSONCPP_TARGET} )

# Layer guard — deliberately LAST in this file so it observes every link
# declared above. The verifier core stays dependency-light (jsoncpp +
# sicnu_contracts): facts arrive through the probe interfaces in
# verify_context.h; any sicnu/Qt/GDAL link would couple the verification
# contract to a second authority and re-create the
# workflow_run_coordinator library cycle the header forbids. This is the
# tripwire the former src/verify leaf carried (ADR 0172, ADR 0218); the
# contracts link is the one addition, and it reads the pack registry.
# Adding a link below this guard defeats it — keep new links in the
# resolution block above and let this check judge them.
get_target_property( SICNU_VERIFICATION_LINK_LIBRARIES sicnu_verification LINK_LIBRARIES )
# sicnu_digest: the shared std-only SHA-256 authority (ADR 0218) — carries
# the digest symbols the verifier previously compiled into itself.
set( SICNU_VERIFICATION_ALLOWED_LINKS jsoncpp jsoncpp_lib sicnu_contracts sicnu_digest ${JSONCPP_LIBRARIES} )
foreach( SICNU_VERIFICATION_LINK IN LISTS SICNU_VERIFICATION_LINK_LIBRARIES )
    if ( NOT SICNU_VERIFICATION_LINK IN_LIST SICNU_VERIFICATION_ALLOWED_LINKS )
        message( FATAL_ERROR
            "sicnu_verification must link jsoncpp + sicnu_contracts only — found '${SICNU_VERIFICATION_LINK}' (dependency-light core, ADR 0172 / ADR 0218)" )
    endif()
endforeach()
