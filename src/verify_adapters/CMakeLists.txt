# src/verify_adapters — REAL providers for the ADR 0172 verifier seam
# (verify_context.h): filesystem artifact probe, exp-rs-prov/1 +
# d17_provenance provenance view, d17_pipeline_checkpoint state view, and
# the GDAL-backed grid probe.
#
# These ADAPT existing authorities onto the verifier's provider interfaces;
# they judge nothing themselves (no verdict logic, no metrics — that is the
# engine's exclusive role) and they must never become a second verifier.
# Two libraries so consumers that need no GDAL can stay light:
#
#   sicnu_verify_adapters       — pure C++20 + jsoncpp + sicnu_verifier
#   sicnu_verify_adapters_gdal  — adds the grid probe over Sicnu::Geospatial
#
# Phase 7 split: partitions the 6 TUs into 3 OBJECT sub-targets
# (sicnu_verify_adapters_io, sicnu_verify_adapters_views,
# sicnu_verify_adapters_gdal_probe) while keeping both aggregate static libs
# and their strict configure-time ALLOWED_LINKS guards 100% intact.

function(_sicnu_verify_adapters_configure_base target_name)
    target_include_directories( ${target_name} PUBLIC ${CMAKE_SOURCE_DIR}/src )
    set_target_properties( ${target_name} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        # R21-E (#1601): the production composer (in the gdal variant) links into
        # libsicnu_agent.so (SHARED) — PIC like the verifier leaf.
        POSITION_INDEPENDENT_CODE ON
    )
    # jsoncpp arrives transitively through sicnu_verifier's PUBLIC link (the
    # compat target forwards to sicnu_verification); the adapter layer links the
    # core, never around it.
    target_link_libraries( ${target_name} PUBLIC sicnu_verifier )

    get_target_property( SICNU_VERIFY_ADAPTERS_LINK_LIBRARIES ${target_name} LINK_LIBRARIES )
    set( SICNU_VERIFY_ADAPTERS_ALLOWED_LINKS jsoncpp jsoncpp_lib sicnu_verifier )
    foreach( SICNU_VERIFY_ADAPTERS_LINK IN LISTS SICNU_VERIFY_ADAPTERS_LINK_LIBRARIES )
        if ( NOT SICNU_VERIFY_ADAPTERS_LINK IN_LIST SICNU_VERIFY_ADAPTERS_ALLOWED_LINKS )
            message( FATAL_ERROR
                "${target_name} must link jsoncpp + sicnu_verifier only — found '${SICNU_VERIFY_ADAPTERS_LINK}'" )
        endif()
    endforeach()
endfunction()

# Sub-target 1: Bounded filesystem I/O & artifact probe (2 TU)
add_library( sicnu_verify_adapters_io OBJECT
    bounded_io.cpp
    fs_artifact_probe.cpp
)
_sicnu_verify_adapters_configure_base( sicnu_verify_adapters_io )

# Sub-target 2: Provenance sidecar & checkpoint state views (2 TU)
add_library( sicnu_verify_adapters_views OBJECT
    provenance_sidecar_view.cpp
    checkpoint_state_view.cpp
)
_sicnu_verify_adapters_configure_base( sicnu_verify_adapters_views )

# Backward-compatible aggregate static library (0 direct .cpp sources).
add_library( sicnu_verify_adapters STATIC
    $<TARGET_OBJECTS:sicnu_verify_adapters_io>
    $<TARGET_OBJECTS:sicnu_verify_adapters_views>
)
_sicnu_verify_adapters_configure_base( sicnu_verify_adapters )

# GDAL-backed grid probe: same seam, one more authority (the geospatial I/O
# foundation — RasterReader, bandSentinelMatches, ensureGdalRegistered).
# lab_verify_composer (R21-E #1601) is the production bridge that composes
# the authority engine + both probes for one teaching artifact; it judges
# nothing itself (the engine does) so the "no second verifier" line holds.
function(_sicnu_verify_adapters_configure_gdal target_name)
    target_include_directories( ${target_name} PUBLIC ${CMAKE_SOURCE_DIR}/src )
    set_target_properties( ${target_name} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    target_link_libraries( ${target_name} PUBLIC
        sicnu_verify_adapters
        Sicnu::Geospatial
    )
    get_target_property( SICNU_VERIFY_ADAPTERS_GDAL_LINK_LIBRARIES ${target_name} LINK_LIBRARIES )
    set( SICNU_VERIFY_ADAPTERS_GDAL_ALLOWED_LINKS sicnu_verify_adapters Sicnu::Geospatial )
    foreach( SICNU_VERIFY_ADAPTERS_GDAL_LINK IN LISTS SICNU_VERIFY_ADAPTERS_GDAL_LINK_LIBRARIES )
        if ( NOT SICNU_VERIFY_ADAPTERS_GDAL_LINK IN_LIST SICNU_VERIFY_ADAPTERS_GDAL_ALLOWED_LINKS )
            message( FATAL_ERROR
                "${target_name} must link only sicnu_verify_adapters + Sicnu::Geospatial — found '${SICNU_VERIFY_ADAPTERS_GDAL_LINK}'" )
        endif()
    endforeach()
endfunction()

# Sub-target 3: GDAL grid probe & lab verify composer (2 TU)
add_library( sicnu_verify_adapters_gdal_probe OBJECT
    gdal_grid_probe.cpp
    lab_verify_composer.cpp
)
_sicnu_verify_adapters_configure_gdal( sicnu_verify_adapters_gdal_probe )

# Backward-compatible aggregate static library (0 direct .cpp sources).
add_library( sicnu_verify_adapters_gdal STATIC
    $<TARGET_OBJECTS:sicnu_verify_adapters_gdal_probe>
)
_sicnu_verify_adapters_configure_gdal( sicnu_verify_adapters_gdal )
