

qt_add_library(sicnu_data STATIC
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
  governance/governance_store.cpp
  governance/secret_locator_store.cpp
  governance/governance_store.h
  governance/secret_locator_store.h
  # Outputs management track (GOAL 05 / WP-E): retention audit records
  # (schema sicnu.retention-record/1) over the workspace audit trail.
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
  internal/source_provider.h
  internal/catalog_record_store.cpp
  internal/catalog_record_store.h
  internal/source_provider_registry.cpp
  internal/source_provider_registry.h
  offline_mode.cpp
  offline_mode.h
  providers/gdal_runtime.cpp
  providers/gdal_runtime.h
  providers/gdal_raster_source_provider.cpp
  providers/gdal_raster_source_provider.h
  providers/ogr_vector_source_provider.cpp
  providers/remote_source_cache.cpp
  workspace_catalog.cpp
  workspace_catalog.h
  providers/remote_source_cache.h
  providers/ogr_vector_source_provider.h
  providers/remote_map_provider_common.cpp
  providers/remote_map_provider_common.h
  providers/tms_source_provider.cpp
  providers/tms_source_provider.h
  providers/virtual_raster_source_provider.cpp
  providers/virtual_raster_source_provider.h
  providers/virtual_raster_generation_lease.cpp
  providers/virtual_raster_generation_lease.h
  providers/wms_source_provider.cpp
  providers/wms_source_provider.h
  providers/wmts_source_provider.cpp
  providers/wmts_source_provider.h
  providers/xyz_source_provider.cpp
  providers/xyz_source_provider.h
  processing_asset_resolver.cpp
  processing_asset_resolver.h
  query_cursor.cpp
  query_cursor.h
  raster_grid_compat.cpp
  raster_grid_compat.h
  source_descriptor.cpp
  source_descriptor.h
  temporal_workspace_types.h
  virtual_raster_preflight.cpp
  virtual_raster_preflight.h
  virtual_raster_recipe.cpp
  virtual_raster_recipe.h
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
