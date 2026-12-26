# src/verification — the verification core (ADR 0218).
#
# One compiled home for the repository's verifiers: the three-valued
# scientific check packs (RS14-10: status_lattice + result_lattice) AND the
# ADR 0172 experiment verifier (engine, spec/report serde, packs, levels,
# locale, render, projections) that used to compile into the src/verify leaf.
# src/verify keeps forwarding headers plus the sicnu_verifier compat target
# (see src/verify/CMakeLists.txt). Each side keeps its own namespace and wire
# formats; what they share is the verdict algebra and the single digest.
#
# Three-valued verification (Pass / Fail / Indeterminate) over declared
# expectations. Plain C++20 + jsoncpp; deliberately NO Qt, no QGIS, no I/O, no
# clock, no threads — the module must be usable from the CLI and testable
# headless, and a report has to be byte-reproducible across runs.
#
# Beyond jsoncpp this library compiles src/platform/digest.cpp into itself
# so it does not grow another digest implementation or a downstream library
# dependency (ADR 0218).

add_library( sicnu_verification STATIC
    # --- core semantics: the lattice, the closed code table, canonical bytes
    status_lattice.cpp
    failure_codes.cpp
    canonical_json.cpp
    verification_types.cpp
    availability.cpp
    evidence.cpp
    spec.cpp
    digest.cpp

    # --- runners: provider dispatch, budget enforcement, roll-up
    check_runner.cpp
    report.cpp

    # --- check families (one TU per family so a family can be read alone)
    checks_state.cpp
    checks_artifact.cpp
    checks_numeric.cpp
    checks_relational.cpp
    checks_provenance.cpp
    checks_reproducibility.cpp
    checks_cross_output.cpp

    # --- composition and presentation
    pack.cpp
    packs_builtin.cpp
    render_teaching.cpp
    render_agent.cpp

    # --- the ADR 0172 experiment verifier (moved from src/verify, ADR 0218)
    verify_status.cpp
    verify_locale.cpp
    verify_error_codes.cpp
    verify_types.cpp
    verify_engine.cpp
    verify_pack.cpp
    verify_levels.cpp
    verify_render.cpp
    projections.cpp

    # --- the repository's single sha256, compiled in (see header comment)
    ${CMAKE_SOURCE_DIR}/src/platform/digest.cpp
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

# packs_builtin.cpp derives packs from the scientific-contract registry, which
# is the single source of truth for operator domains / scale offsets / NoData
# and provenance expectations. Reading the registry is the whole point: a copy
# of those literals here would drift the moment a contract is corrected.
target_link_libraries( sicnu_verification PRIVATE sicnu_contracts )

# Same jsoncpp resolution chain as sicnu_contracts / sicnu_operators: the
# canonical target when the vendored build provides one, pkg-config next, a
# CONFIG package last.
if ( TARGET jsoncpp )
    target_link_libraries( sicnu_verification PUBLIC jsoncpp )
else()
    find_package( PkgConfig QUIET )
    if ( PkgConfig_FOUND )
        pkg_check_modules( JSONCPP QUIET jsoncpp )
    endif()
    if ( JSONCPP_FOUND )
        target_include_directories( sicnu_verification SYSTEM PUBLIC ${JSONCPP_INCLUDE_DIRS} )
        target_link_libraries( sicnu_verification PUBLIC ${JSONCPP_LIBRARIES} )
    else()
        find_package( jsoncpp CONFIG QUIET )
        target_link_libraries( sicnu_verification PUBLIC jsoncpp_lib )
    endif()
endif()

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
set( SICNU_VERIFICATION_ALLOWED_LINKS jsoncpp jsoncpp_lib sicnu_contracts ${JSONCPP_LIBRARIES} )
foreach( SICNU_VERIFICATION_LINK IN LISTS SICNU_VERIFICATION_LINK_LIBRARIES )
    if ( NOT SICNU_VERIFICATION_LINK IN_LIST SICNU_VERIFICATION_ALLOWED_LINKS )
        message( FATAL_ERROR
            "sicnu_verification must link jsoncpp + sicnu_contracts only — found '${SICNU_VERIFICATION_LINK}' (dependency-light core, ADR 0172 / ADR 0218)" )
    endif()
endforeach()
