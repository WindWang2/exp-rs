# Phase 2 functional-domain split of sicnu_data:
#   * sicnu_data_core                 (OBJECT, Foundation — asset/store/catalog)
#   * sicnu_data_governance           (OBJECT, Foundation/Governance)
#   * rs_data_raster_providers        (OBJECT, Raster Base — GDAL + virtual raster)
#   * rs_data_vector_remote_providers (OBJECT, Vector Base & Remote Map providers)
#   * sicnu_data                      (STATIC, composed from all four OBJECT targets)

function(_sicnu_configure_data_obj_target tgt)
  target_include_directories(${tgt}
    PUBLIC
      ${CMAKE_SOURCE_DIR}/src
  )
  target_link_libraries(${tgt}
    PUBLIC
      Qt6::Core
      GDAL::GDAL
    PRIVATE
      SQLite::SQLite3
      sicnu_runtime
      sicnu_geospatial
      jsoncpp
      Sicnu::Platform
  )
  set_target_properties(${tgt} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )
  get_target_property(_direct_links ${tgt} LINK_LIBRARIES)
  foreach(_forbidden Qt6::Widgets qgis_gui Qt6::Network)
    if(_forbidden IN_LIST _direct_links)
      message(FATAL_ERROR
        "${tgt} must not depend on forbidden target ${_forbidden}"
      )
    endif()
  endforeach()
endfunction()

add_library(sicnu_data_core OBJECT
  scientific_contracts.cpp
  artifact_object_pool.cpp
  artifact_object_pool.h
  artifact_store.cpp
  artifact_store.h
  asset_types.cpp
  asset_types.h
  band_role.h
  collection_types.cpp
  collection_types.h
  data_asset.cpp
  data_asset.h
  data_manager.cpp
  data_manager.h
  import_preflight.cpp
  import_preflight.h
  import_session.cpp
  import_session.h
  data_result.h
  derivation_record.cpp
  derivation_record.h
  execution_fingerprint.cpp
  execution_identity_resolver.cpp
  execution_identity_bridge.cpp
  execution_identity_bridge.h
  execution_fingerprint.h
  internal/source_provider.h
  internal/catalog_record_store.cpp
  internal/catalog_record_store.h
  internal/source_provider_registry.cpp
  internal/source_provider_registry.h
  offline_mode.cpp
  offline_mode.h
  workspace_catalog.cpp
  workspace_catalog.h
  processing_asset_resolver.cpp
  processing_asset_resolver.h
  query_cursor.cpp
  query_cursor.h
  source_descriptor.cpp
  source_descriptor.h
  temporal_workspace_types.h
)
_sicnu_configure_data_obj_target(sicnu_data_core)

add_library(sicnu_data_governance OBJECT
  governance/governance_store.cpp
  governance/secret_locator_store.cpp
  governance/governance_store.h
  governance/secret_locator_store.h
  governance/retention_records.cpp
  governance/retention_records.h
  governance/governance_types.cpp
  governance/governance_types.h
  governance/workspace_service.cpp
  governance/workspace_service.h
  governance/relink_service.cpp
  governance/relink_service.h
  governance/workspace_validator.cpp
  governance/workspace_validator.h
  governance/metadata_pipeline.cpp
  governance/metadata_pipeline.h
  governance/import_center.cpp
  governance/import_center.h
  governance/repro_bundle.cpp
  governance/repro_bundle.h
  governance/workspace_lifecycle.cpp
  governance/workspace_lifecycle.h
)
_sicnu_configure_data_obj_target(sicnu_data_governance)

add_library(rs_data_raster_providers OBJECT
  providers/gdal_runtime.cpp
  providers/gdal_runtime.h
  providers/gdal_raster_source_provider.cpp
  providers/gdal_raster_source_provider.h
  providers/virtual_raster_source_provider.cpp
  providers/virtual_raster_source_provider.h
  providers/virtual_raster_generation_lease.cpp
  providers/virtual_raster_generation_lease.h
  raster_grid_compat.cpp
  raster_grid_compat.h
  virtual_raster_preflight.cpp
  virtual_raster_preflight.h
  virtual_raster_recipe.cpp
  virtual_raster_recipe.h
)
_sicnu_configure_data_obj_target(rs_data_raster_providers)

add_library(rs_data_vector_remote_providers OBJECT
  providers/ogr_vector_source_provider.cpp
  providers/remote_source_cache.cpp
  providers/remote_source_cache.h
  providers/ogr_vector_source_provider.h
  providers/remote_map_provider_common.cpp
  providers/remote_map_provider_common.h
  providers/tms_source_provider.cpp
  providers/tms_source_provider.h
  providers/wms_source_provider.cpp
  providers/wms_source_provider.h
  providers/wmts_source_provider.cpp
  providers/wmts_source_provider.h
  providers/xyz_source_provider.cpp
  providers/xyz_source_provider.h
)
_sicnu_configure_data_obj_target(rs_data_vector_remote_providers)

qt_add_library(sicnu_data STATIC
  $<TARGET_OBJECTS:sicnu_data_core>
  $<TARGET_OBJECTS:sicnu_data_governance>
  $<TARGET_OBJECTS:rs_data_raster_providers>
  $<TARGET_OBJECTS:rs_data_vector_remote_providers>
)

add_library(Sicnu::data ALIAS sicnu_data)

target_include_directories(sicnu_data
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(sicnu_data
  PUBLIC
    Qt6::Core
    GDAL::GDAL
  # ArtifactStore (Data Plane 3.0) uses the SQLite C API directly for its
  # metadata database; PRIVATE keeps the dependency out of the data layer's
  # public interface (headers stay Qt-only).
  PRIVATE
    SQLite::SQLite3
  # Fault-injection probes (Verification 7.0) live in sicnu_runtime (Qt-free
  # leaf); PRIVATE keeps the leaf out of the data layer's public interface.
    sicnu_runtime
  # Geospatial Data Fabric 8.0: the execution identity bridge (Qt adapter)
  # resolves remote inputs through the Qt-free sicnu_geospatial foundation;
  # PRIVATE keeps the foundation out of the data layer's public interface
  # (headers stay Qt-only, no GUI/QtNetwork dependency is added).
    sicnu_geospatial
  # jsoncpp adapter overload of canonicalizeJsonRfc8785 (#1387): the platform's
  # ONE canonical serializer reached from the jsoncpp side (harness projection
  # digest, cartography export manifest digest). jsoncpp's read API is
  # out-of-line in libjsoncpp, hence the PRIVATE link; the public interface
  # stays Qt-only (the overload takes a forward-declared Json::Value).
    jsoncpp
  # R6/WP09 single write authority: relocate's dependent-VRT rewrite publishes
  # through the sidecar write (temp+fsync+rename, read-back verify) instead of
  # a truncating QFile; PRIVATE keeps the platform leaf out of the data
  # layer's public interface (headers stay Qt-only).
    Sicnu::Platform
)

get_target_property(SICNU_DATA_DIRECT_LINKS sicnu_data LINK_LIBRARIES)
# src/data must stay free of GUI AND network dependencies: GUI couples the data
# layer to the shell, and network I/O belongs to the host (src/app) so the data
# layer's remote-map providers probe through an injected NetworkProbe rather
# than touching Qt Network directly. Guard both here so a regression fails the
# build rather than silently widening the layer's dependency surface.
foreach(SICNU_DATA_FORBIDDEN_LINK Qt6::Widgets qgis_gui Qt6::Network)
  if(SICNU_DATA_FORBIDDEN_LINK IN_LIST SICNU_DATA_DIRECT_LINKS)
    message(FATAL_ERROR
      "sicnu_data must not depend on forbidden target ${SICNU_DATA_FORBIDDEN_LINK}"
    )
  endif()
endforeach()

set_target_properties(sicnu_data PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
)
