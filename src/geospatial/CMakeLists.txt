# SICNU GEO RS — Geospatial I/O Foundation 4.0
# Qt-free core: canonical metadata, CRS policy, raster/vector I/O contracts,
# certified format profiles, COG validation/presets, STAC mapping, multidim
# views, product adapters, data doctor, atomic FS primitives.
# Deliberately depends only on: C++20 std, GDAL (incl. OSR/PROJ), jsoncpp.
#
# Phase 6 functional-domain split: 62 TUs partitioned into 5 OBJECT sub-targets
# (rs_geospatial_foundation, rs_geospatial_raster_io, rs_geospatial_vector_io,
# rs_geospatial_cloud_fabric, rs_geospatial_multidim_doctor) while preserving
# the backward-compatible sicnu_geospatial / Sicnu::Geospatial aggregate library.

find_package(EXPAT REQUIRED)

function(_sicnu_geospatial_configure_subtarget target_name)
    target_include_directories(${target_name} PUBLIC
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(${target_name} PUBLIC
        GDAL::GDAL
        Sicnu::Platform
        EXPAT::EXPAT
    )
    if(TARGET CURL::libcurl)
        target_link_libraries(${target_name} PUBLIC CURL::libcurl)
    else()
        target_include_directories(${target_name} SYSTEM PUBLIC ${CURL_INCLUDE_DIRS})
        target_link_libraries(${target_name} PUBLIC ${CURL_LIBRARIES})
    endif()
    if(WIN32)
        target_link_libraries(${target_name} PUBLIC ws2_32)
    endif()
    if(TARGET jsoncpp)
        target_link_libraries(${target_name} PUBLIC jsoncpp)
    elseif(JSONCPP_LIBRARIES)
        target_include_directories(${target_name} SYSTEM PUBLIC ${JSONCPP_INCLUDE_DIRS})
        target_link_libraries(${target_name} PUBLIC ${JSONCPP_LIBRARIES})
    else()
        target_link_libraries(${target_name} PUBLIC jsoncpp)
    endif()
    set_target_properties(${target_name} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
    )
    get_target_property(_direct_links ${target_name} LINK_LIBRARIES)
    foreach(_forbidden Qt6::Core Qt6::Gui Qt6::Widgets qgis_core qgis_gui Sicnu::app)
        if(_forbidden IN_LIST _direct_links)
            message(FATAL_ERROR
                "${target_name} must remain Qt-free and never link ${_forbidden}")
        endif()
    endforeach()
endfunction()

# Sub-target 1: Foundation — metadata, CRS, identity, catalog, locality, probe, utils (11 TU)
add_library(rs_geospatial_foundation OBJECT
    metadata/canonical_metadata.cpp
    crs/crs_policy.cpp
    crs/grid_descriptor.cpp
    identity/asset_identity.cpp
    catalog/asset_query.cpp
    hints/data_locality.cpp
    util/atomic_fs.cpp
    util/resource_uri.cpp
    util/url_redaction.cpp
    util/time_normalization.cpp
    probe/probe.cpp
)
_sicnu_geospatial_configure_subtarget(rs_geospatial_foundation)

# Sub-target 2: Raster Base I/O — raster R/W, formats, COG, convert, sensor products, IO contracts (19 TU)
add_library(rs_geospatial_raster_io OBJECT
    raster/raster_reader.cpp
    raster/raster_writer.cpp
    formats/format_profiles.cpp
    cog/cog_presets.cpp
    cog/cog_validator.cpp
    cog/cog_batch.cpp
    cog/cog_batch.h
    cog/cog_remote.cpp
    cog/cog_remote.h
    convert/raster_convert.cpp
    products/product_adapters.cpp
    products/product_registry.cpp
    products/sensor_profile.cpp
    products/cn_product_metadata.cpp
    products/cn_product_adapters.cpp
    io/param_guard.cpp
    io/finalize_manifest.cpp
    io/stage_ledger.cpp
    io/cog_options.cpp
    io/subdataset_inventory.cpp
    io/metadata_patch.cpp
)
_sicnu_geospatial_configure_subtarget(rs_geospatial_raster_io)

# Sub-target 3: Vector Base I/O — vector R/W, interchange, feature probe (4 TU)
add_library(rs_geospatial_vector_io OBJECT
    vector/vector_reader.cpp
    vector/vector_writer.cpp
    io/vector_interchange.cpp
    io/gdal_feature_probe.cpp
)
_sicnu_geospatial_configure_subtarget(rs_geospatial_vector_io)

# Sub-target 4: Cloud & Data Fabric — remote egress/cache/VSI, STAC, Data Fabric 10.0 (21 TU)
add_library(rs_geospatial_cloud_fabric OBJECT
    # ADR 0218: the repository's single SHA-256 (compiled in; no new link).
    remote/offline_gate.cpp
    remote/offline_gate.h
    remote/remote_identity_token.cpp
    remote/probe_remote.cpp
    remote/http_fetch.cpp
    remote/remote_source_validator.cpp
    remote/remote_identity_resolver.cpp
    remote/range_cache_disk.cpp
    remote/range_cache.cpp
    remote/safe_remote_open.cpp
    remote/process_network_policy.cpp
    remote/vsi_object_identity.cpp
    remote/vsi_object_identity.h
    stac/publish/stac_item_writer.cpp
    stac/stac_mapper.cpp
    stac/stac_client.cpp
    # Cloud-Native Data Fabric / Data Cube 10.0
    fabric/object_store.cpp
    fabric/catalog_service.cpp
    fabric/virtual_cube.cpp
    fabric/chunk_plan.cpp
    fabric/mirror.cpp
    fabric/query_planner.cpp
    fabric/prefetch.cpp
)
_sicnu_geospatial_configure_subtarget(rs_geospatial_cloud_fabric)

# Sub-target 5: Multidim & Doctor — multidim views/cubes, data/env doctor (7 TU)
add_library(rs_geospatial_multidim_doctor OBJECT
    doctor/data_doctor.cpp
    doctor/data_doctor_audit.cpp
    doctor/data_doctor_audit.h
    doctor/data_doctor_batch.cpp
    doctor/data_doctor_batch.h
    doctor/data_doctor_internal.h
    doctor/data_doctor_report_render.cpp
    doctor/data_doctor_report_render.h
    doctor/env_doctor.cpp
    doctor/env_doctor.h
    multidim/multidim_view.cpp
    multidim/multidim_cube.cpp
)
_sicnu_geospatial_configure_subtarget(rs_geospatial_multidim_doctor)

# Backward-compatible aggregate static library (0 direct .cpp sources).
qt_add_library(sicnu_geospatial STATIC
    $<TARGET_OBJECTS:rs_geospatial_foundation>
    $<TARGET_OBJECTS:rs_geospatial_raster_io>
    $<TARGET_OBJECTS:rs_geospatial_vector_io>
    $<TARGET_OBJECTS:rs_geospatial_cloud_fabric>
    $<TARGET_OBJECTS:rs_geospatial_multidim_doctor>
)
add_library(Sicnu::Geospatial ALIAS sicnu_geospatial)

_sicnu_geospatial_configure_subtarget(sicnu_geospatial)
