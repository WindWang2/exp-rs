# change_detection.cpp and ir_mad_kernels.cpp compile cv::Mat math into
# this library unconditionally, so the root CMakeLists' historic "OpenCV
# not found — SIFT will be disabled" note is stale for sicnu_processing.
# Fail at CONFIGURE time with the remedy instead of letting a green
# configure die ~1100 files deep in "opencv2/core.hpp: No such file or
# directory" (R28-T05 redbase evidence, 2026-11-05).
# NOTE: the gate is the root's full-component find_package(OpenCV COMPONENTS
# core imgproc ml features calib dnn); sicnu_processing itself only needs
# core, but a partial install that satisfies core alone still fails that
# find (and the operator families need the rest) — hence this refusal.
if(NOT OpenCV_FOUND)
    message(FATAL_ERROR
        "sicnu_processing requires OpenCV (change-detection cv::Mat math, "
        "ir_mad_kernels). Point -DOpenCV_DIR at an OpenCV config prefix "
        "(<prefix>/lib/cmake/opencv4|opencv5) or install a system OpenCV "
        "CMake package.")
endif()

# Phase 8 functional-domain split (260 TUs -> 10 OBJECT sub-targets):
# rs_processing_framework / rs_processing_algorithms{,_sar,_temporal,_registration}
# / rs_processing_gdal / rs_processing_providers_{gdal,otb,qgis,cli}.
# The backward-compatible sicnu_processing SHARED aggregate keeps its target
# name, link interface, install rule and export properties byte-identical;
# the split is build-graph-only (no source file changes).
#
# Partition evidence (DECISIONS D-02): providers -> algorithms includes are
# one-way (96 refs, 0 reverse); algorithms/{sar,temporal,registration} are
# leaf families with zero sibling references; primitives stay with the
# algorithm root (sar -> primitives/dense_linalg.h).
function(_sicnu_processing_configure_subtarget target_name)
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}
    )
    # OpenCV arrives as a SYSTEM include on the parent (via the imported
    # ${OpenCV_LIBRARIES} targets' interface); keep it SYSTEM here so the
    # split does not turn OpenCV-header warnings on.
    target_include_directories(${target_name} SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
    target_compile_definitions(${target_name} PRIVATE
        SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        # CMake defines <name>_EXPORTS while compiling a SHARED library's own
        # sources; an OBJECT sub-target is not SHARED, so the split must carry
        # it explicitly. framework/sicnu_processing_export.h keys
        # SICNU_PROCESSING_EXPORT on it: without the define the processing
        # TUs compile their own API as dllimport (MSVC C2491 on Windows; a
        # no-op on Linux, which is why a green Linux link cannot catch it).
        sicnu_processing_EXPORTS
    )
    # Compile-time usage requirements mirror the parent library exactly so
    # every TU keeps the environment it was compiled with before the split.
    target_link_libraries(${target_name} PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Xml
        qgis_core
        GDAL::GDAL
        sicnu_operators_core
        Sicnu::Platform
    )
    target_link_libraries(${target_name} PRIVATE
        Sicnu::data
        sicnu_sdk
        sicnu_runtime
        Sicnu::Geospatial
        sicnu_run_history_core
    )
    # jsoncpp: same canonical-target fallback pattern as the parent (the
    # target is resolved once at the top level; see root CMakeLists.txt).
    if(TARGET jsoncpp)
        target_link_libraries(${target_name} PRIVATE jsoncpp)
    elseif(JSONCPP_LIBRARIES)
        target_include_directories(${target_name} PRIVATE ${JSONCPP_INCLUDE_DIRS})
        target_link_libraries(${target_name} PRIVATE ${JSONCPP_LIBRARIES})
    else()
        target_link_libraries(${target_name} PRIVATE jsoncpp)
    endif()
    set_target_properties(${target_name} PROPERTIES
        POSITION_INDEPENDENT_CODE ON
    )
    # Isolation guard (configure time): processing stays GUI-free — the
    # pre-split parent linked no GUI stack, so a sub-target that smuggles
    # Qt6::Widgets / qgis_gui / Sicnu::app in fails the configure instead of
    # silently widening the link interface.
    get_target_property(_direct_links ${target_name} LINK_LIBRARIES)
    foreach(_forbidden Qt6::Widgets qgis_gui Sicnu::app)
        if(_forbidden IN_LIST _direct_links)
            message(FATAL_ERROR
                "${target_name} must stay GUI-free and never link ${_forbidden}")
        endif()
    endforeach()
endfunction()

# Sub-target 1: Framework — algorithm engine, registry/adapters, tool-call
# dispatcher, outputs commit/catalog/export/crypto seam, contracts, tools (31 TU)
add_library(rs_processing_framework OBJECT
    algorithm_help_catalog.cpp
    # D15 classification-change-studio: spatial leakage defense seam.
    # Header lives at its spec-mandated src/core/ path; the translation
    # unit ships with this library to keep qgis_core relinks off the loop.
    ${CMAKE_SOURCE_DIR}/src/core/spatial_split.cpp
    tools/tool_path_manager.cpp
    tools/cli_tool_discovery.cpp
    # Foundation 6.0: canonical scientific contracts resolved once per
    # raster/dataset and passed explicitly to streaming kernels (never
    # re-derived per tile).
    contracts/scientific_contracts.cpp
    features/feature_cube.cpp
    framework/input_validator.cpp
    framework/worker_process_guard.h
    framework/worker_process_guard.cpp
    framework/algorithm_engine.cpp
    framework/algorithm_descriptor.cpp
    framework/schema_validator.cpp
    framework/algorithm_preflight.cpp
    framework/algorithm_descriptor_validator.cpp
    framework/algorithm_meta_store.cpp
    framework/algorithm_provider_adapter.h
    framework/qgs_processing_provider_adapter.cpp
    framework/qgs_processing_provider_adapter.h
    framework/atomic_algorithm_adapter.cpp
    framework/provider_algorithm_adapter.cpp
    framework/atomic_algorithm_registry.cpp
    framework/algorithm_search.cpp
    framework/json_params_converter.h
    framework/tool_call_dispatcher.cpp
    framework/python_algorithm_adapter.cpp
    framework/python_processing_provider_adapter.cpp
    framework/python_processing_provider_adapter.h
    framework/agent_tool_call_exporter.cpp
    framework/output_committer.cpp
    framework/output_catalog.cpp
    framework/output_export.cpp
    framework/output_crypto.cpp
    # ADR 0218: vault/export digests ride the repository's single SHA-256.
    ${CMAKE_SOURCE_DIR}/src/platform/digest.cpp
    framework/export_archive.cpp
    framework/output_retention.cpp
    framework/collection_import_service.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_framework)

# Sub-target 2: Algorithm core — optical/radar-generic algorithms + primitives
# (primitives are referenced by the algorithm root; see D-02) (75 TU)
add_library(rs_processing_algorithms OBJECT
    algorithms/glcm_texture.cpp
    algorithms/classifier_engine.cpp
    algorithms/classification_postprocess.cpp
    # F12 object-level thematic cleanup: segment adjacency graph,
    # min-area merge and iterative adjacency smoothing.
    algorithms/classification_object_postprocess.cpp
    algorithms/change_detector.cpp
    algorithms/confusion_matrix.cpp
    algorithms/primitives/raster_histogram.cpp
    algorithms/primitives/morphology.cpp
    algorithms/primitives/connected_components.cpp
    algorithms/primitives/distance_transform.cpp
    algorithms/primitives/dense_linalg.cpp
    algorithms/ir_mad_kernels.cpp
    algorithms/topographic_correction.cpp
    algorithms/spectral_derivative.cpp
    algorithms/spectral_detection.cpp
    algorithms/spectral_cem.cpp
    algorithms/spectral_osp.cpp
    algorithms/spectral_tcimf.cpp
    algorithms/spectral_library_scale.cpp
    algorithms/spectral_spatial_fusion.cpp
    algorithms/terrain_flow.cpp
    algorithms/terrain_hydrology.cpp
    algorithms/terrain_viewshed.cpp
    algorithms/terrain_solar.cpp
    algorithms/terrain_landform.cpp
    algorithms/spectral_indices.cpp
    algorithms/spectral_classification.cpp
    algorithms/band_math.cpp
    algorithms/band_tools.cpp
    algorithms/band_math_simd.cpp
    algorithms/atmospheric_correction.cpp
    algorithms/radiometric_calibration.cpp
    algorithms/solar_geometry.cpp
    algorithms/radiometric_transition.cpp
    algorithms/atmospheric_provider.cpp
    algorithms/brdf_normalization.cpp
    algorithms/radiometric_qa.cpp
    algorithms/change_detection.cpp
    algorithms/post_classification.cpp
    algorithms/qa_mask.cpp
    algorithms/math_utils.cpp
    algorithms/nodata_utils.cpp
    algorithms/patch_dataset_exporter.cpp
    algorithms/mosaic.cpp
    # F15 mosaic-fusion-11 (ADR 0163): quality-mosaic algorithm layer.
    algorithms/mosaic_plan.cpp
    algorithms/mosaic_balancing.cpp
    algorithms/mosaic_seamline.cpp
    algorithms/mosaic_blend.cpp
    algorithms/mosaic_quality.cpp
    algorithms/fusion_quality_report.cpp
    algorithms/image_enhancement.cpp
    algorithms/image_enhancement_streaming.cpp
    algorithms/chunked_processor.cpp
    algorithms/terrain_analysis.cpp
    algorithms/image_fusion.cpp
    algorithms/spectral_unmixing.cpp
    algorithms/spectral_anomaly.cpp
    algorithms/spectral_resampling.cpp
    algorithms/endmember_extraction.cpp
    algorithms/spectral_local_rx.cpp
    algorithms/spectral_sparse_unmixing.cpp
    algorithms/spectral_hybrid_similarity.cpp
    algorithms/endmember_analysis.cpp
    algorithms/spectral_library.cpp
    algorithms/spectral_table.cpp
    algorithms/spectral_wavelength.cpp
    algorithms/mnf_transform.cpp
    algorithms/spectral_roi.cpp
    algorithms/satellite_products.cpp
    algorithms/gcp_manager.cpp
    algorithms/geometric_transform.cpp
    algorithms/tps_interpolator.cpp
    algorithms/feature_matcher.cpp
    algorithms/resampler.cpp
    algorithms/pansharpening.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_algorithms)

# Sub-target 3: SAR family — leaf family, zero sibling references (23 TU)
add_library(rs_processing_algorithms_sar OBJECT
    algorithms/sar/sar_dualpol.cpp
    algorithms/sar/sar_terrain_geometry.cpp
    algorithms/sar/sar_orbit.cpp
    algorithms/sar/sar_geocoding.cpp
    algorithms/sar/sar_temporal.cpp
    algorithms/sar/sar_complex.cpp
    algorithms/sar/sar_hermitian3.cpp
    algorithms/sar/sar_polsar.cpp
    algorithms/sar/sar_insar.cpp
    algorithms/sar/sar_baseline.cpp
    algorithms/sar/sar_topographic_phase.cpp
    algorithms/sar/sar_coregistration.cpp
    algorithms/sar/sar_phase_closure.cpp
    algorithms/sar/sar_unwrap_provider.cpp
    algorithms/sar/sar_pair_network.cpp
    algorithms/sar/sar_network_inversion.cpp
    algorithms/sar/sar_temporal_events.cpp
    algorithms/sar/sar_metadata.cpp
    algorithms/sar/sar_calibration.cpp
    algorithms/sar/sar_terrain.cpp
    algorithms/sar/sar_speckle.cpp
    algorithms/sar/sar_texture.cpp
    algorithms/sar/sar_ratio.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_algorithms_sar)

# Sub-target 4: Temporal family — leaf family, zero sibling references (18 TU)
add_library(rs_processing_algorithms_temporal OBJECT
    algorithms/temporal/temporal_monitoring.cpp
    # Temporal (multi-date) remote sensing core: time semantics, collection
    # model, scientific preflight, bounded streaming reader, stable stats.
    algorithms/temporal/temporal_time.cpp
    algorithms/temporal/temporal_band_roles.cpp
    algorithms/temporal/temporal_collection.cpp
    algorithms/temporal/spatiotemporal_contracts.cpp
    algorithms/temporal/temporal_workspace.cpp
    algorithms/temporal/temporal_stac_adapter.cpp
    algorithms/temporal/temporal_fit.cpp
    algorithms/temporal/temporal_fusion.cpp
    algorithms/temporal/temporal_irregular.cpp
    algorithms/temporal/temporal_gapfill.cpp
    algorithms/temporal/temporal_calendar.cpp
    algorithms/temporal/temporal_change.cpp
    algorithms/temporal/temporal_selection.cpp
    algorithms/temporal/temporal_uncertainty.cpp
    algorithms/temporal/temporal_region_table.cpp
    algorithms/temporal/temporal_preflight.cpp
    algorithms/temporal/temporal_stream.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_algorithms_temporal)

# Sub-target 5: Registration family — F13 multimodal registration & geometric
# accuracy; leaf family, zero sibling references (7 TU)
add_library(rs_processing_algorithms_registration OBJECT
    algorithms/registration/registration_types.cpp
    algorithms/registration/fft2d.cpp
    algorithms/registration/multimodal_matcher.cpp
    algorithms/registration/model_selector.cpp
    algorithms/registration/rpc_bias_model.cpp
    algorithms/registration/stack_registrator.cpp
    algorithms/registration/registration_quality.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_algorithms_registration)

# Sub-target 6: GDAL block-stream foundation (7 TU)
add_library(rs_processing_gdal OBJECT
    gdal/gdal_dataset_wrapper.cpp
    gdal/gdal_grid_compat.cpp
    gdal/gdal_block_stream.cpp
    gdal/gdal_multiband_block_stream.cpp
    gdal/gdal_window_read.cpp
    gdal/gdal_error_handler.cpp
    gdal/gdal_cell_geometry.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_gdal)

# Sub-target 7: Provider family — GDAL CLI tools (28 TU)
add_library(rs_processing_providers_gdal OBJECT
    providers/gdal_tools/provider.cpp
    providers/gdal_tools/gdal_tool_wrapper.cpp
    providers/gdal_tools/algorithms/gdal_translate.cpp
    providers/gdal_tools/algorithms/gdal_warp.cpp
    providers/gdal_tools/algorithms/gdal_info.cpp
    providers/gdal_tools/algorithms/gdal_dem.cpp
    providers/gdal_tools/algorithms/gdal_contour.cpp
    providers/gdal_tools/algorithms/gdal_polygonize.cpp
    providers/gdal_tools/algorithms/gdal_merge.cpp
    providers/gdal_tools/algorithms/gdal_calc.cpp
    providers/gdal_tools/algorithms/gdal_retile.cpp
    providers/gdal_tools/algorithms/gdal_proximity.cpp
    providers/gdal_tools/algorithms/gdal_sieve.cpp
    providers/gdal_tools/algorithms/gdal_fillnodata.cpp
    providers/gdal_tools/algorithms/gdal_grid.cpp
    providers/gdal_tools/algorithms/gdal_rasterize.cpp
    providers/gdal_tools/algorithms/gdalbuildvrt.cpp
    providers/gdal_tools/algorithms/gdaltindex.cpp
    providers/gdal_tools/algorithms/gdalmanage.cpp
    providers/gdal_tools/algorithms/gdaladdo.cpp
    providers/gdal_tools/algorithms/gdaltransform.cpp
    providers/gdal_tools/algorithms/gdal_edit.cpp
    providers/gdal_tools/algorithms/pct2rgb.cpp
    providers/gdal_tools/algorithms/rgb2pct.cpp
    providers/gdal_tools/algorithms/gdal2xyz.cpp
    providers/gdal_tools/algorithms/ogr2ogr.cpp
    providers/gdal_tools/algorithms/ogrinfo.cpp
    providers/gdal_tools/algorithms/ogrtindex.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_providers_gdal)

# Sub-target 8: Provider family — OTB CLI tools (32 TU)
add_library(rs_processing_providers_otb OBJECT
    providers/otb_tools/provider.cpp
    providers/otb_tools/otb_tool_wrapper.cpp
    providers/otb_tools/algorithms/otb_band_math.cpp
    providers/otb_tools/algorithms/otb_segmentation.cpp
    providers/otb_tools/algorithms/otb_extract_roi.cpp
    providers/otb_tools/algorithms/otb_concatenate_images.cpp
    providers/otb_tools/algorithms/otb_dynamic_convert.cpp
    providers/otb_tools/algorithms/otb_rescale.cpp
    providers/otb_tools/algorithms/otb_convert.cpp
    providers/otb_tools/algorithms/otb_mean_shift_smoothing.cpp
    providers/otb_tools/algorithms/otb_lsms.cpp
    providers/otb_tools/algorithms/otb_train_vector_classifier.cpp
    providers/otb_tools/algorithms/otb_image_classifier.cpp
    providers/otb_tools/algorithms/otb_kmeans_classification.cpp
    providers/otb_tools/algorithms/otb_feature_extraction.cpp
    providers/otb_tools/algorithms/otb_haralick_texture.cpp
    providers/otb_tools/algorithms/otb_radiometric_indices.cpp
    providers/otb_tools/algorithms/otb_ortho_rectification.cpp
    providers/otb_tools/algorithms/otb_bundle_to_perfect_sensor.cpp
    providers/otb_tools/algorithms/otb_superimpose.cpp
    providers/otb_tools/algorithms/otb_binary_morphological.cpp
    providers/otb_tools/algorithms/otb_band_math_x.cpp
    providers/otb_tools/algorithms/otb_compute_images_statistics.cpp
    providers/otb_tools/algorithms/otb_multi_resolution_pyramid.cpp
    providers/otb_tools/algorithms/otb_gray_scale_morphological.cpp
    providers/otb_tools/algorithms/otb_pixel_info.cpp
    providers/otb_tools/algorithms/otb_read_image_info.cpp
    providers/otb_tools/algorithms/otb_gray_level_cooccurrence_matrix.cpp
    providers/otb_tools/algorithms/otb_local_statistic_extraction.cpp
    providers/otb_tools/algorithms/otb_multivariate_alteration_detector.cpp
    providers/otb_tools/algorithms/otb_svm_classification.cpp
    providers/otb_tools/algorithms/otb_stereo_rectification.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_providers_otb)

# Sub-target 9: Provider family — QGIS native/raster/vector/RS algorithms (37 TU)
add_library(rs_processing_providers_qgis OBJECT
    providers/qgis_algorithms/provider.cpp
    providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp
    providers/qgis_algorithms/algorithms/raster/raster_resample.cpp
    providers/qgis_algorithms/algorithms/raster/raster_clip.cpp
    providers/qgis_algorithms/algorithms/raster/raster_merge_bands.cpp
    providers/qgis_algorithms/algorithms/raster/raster_ndvi.cpp
    providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp
    providers/qgis_algorithms/algorithms/vector/vector_buffer.cpp
    providers/qgis_algorithms/algorithms/vector/vector_clip.cpp
    providers/qgis_algorithms/algorithms/vector/vector_dissolve.cpp
    providers/qgis_algorithms/algorithms/vector/vector_merge.cpp
    providers/qgis_algorithms/algorithms/vector/vector_spatial_query.cpp
    providers/qgis_algorithms/algorithms/vector/vector_attribute_query.cpp
    providers/qgis_algorithms/algorithms/vector/vector_reproject.cpp
    providers/qgis_algorithms/algorithms/vector/vector_difference.cpp
    providers/qgis_algorithms/algorithms/vector/vector_symmetrical_difference.cpp
    providers/qgis_algorithms/algorithms/vector/vector_select_by_location.cpp
    providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp
    providers/qgis_algorithms/algorithms/vector/vector_field_calculator.cpp
    providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp
    providers/qgis_algorithms/algorithms/vector/vector_distance_matrix.cpp
    providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp
    providers/qgis_algorithms/algorithms/remote_sensing/spectral_index_algorithm.cpp
    providers/qgis_algorithms/algorithms/remote_sensing/atmospheric_correction_algorithm.cpp
    providers/qgis_algorithms/algorithms/native/native_centroids.cpp
    providers/qgis_algorithms/algorithms/native/native_convex_hull.cpp
    providers/qgis_algorithms/algorithms/native/native_simplify.cpp
    providers/qgis_algorithms/algorithms/native/native_clip.cpp
    providers/qgis_algorithms/algorithms/native/native_intersection.cpp
    providers/qgis_algorithms/algorithms/native/native_union.cpp
    providers/qgis_algorithms/algorithms/native/native_difference.cpp
    providers/qgis_algorithms/algorithms/native/native_extract_by_attribute.cpp
    providers/qgis_algorithms/algorithms/native/native_clip_raster.cpp
    providers/qgis_algorithms/algorithms/native/native_raster_statistics.cpp
    providers/qgis_algorithms/algorithms/native/native_hillshade.cpp
    providers/qgis_algorithms/algorithms/native/native_reproject_layer.cpp
    providers/qgis_algorithms/algorithms/native/native_assign_projection.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_providers_qgis)

# Sub-target 10: Provider family — generic CLI tools (2 TU)
add_library(rs_processing_providers_cli OBJECT
    providers/generic_cli/provider.cpp
    providers/generic_cli/generic_cli_algorithm.cpp
)
_sicnu_processing_configure_subtarget(rs_processing_providers_cli)

# Backward-compatible aggregate SHARED library (0 direct .cpp sources; the
# target name, link interface, install rule and export properties below are
# byte-identical to the pre-split library).
add_library(sicnu_processing SHARED
    $<TARGET_OBJECTS:rs_processing_framework>
    $<TARGET_OBJECTS:rs_processing_algorithms>
    $<TARGET_OBJECTS:rs_processing_algorithms_sar>
    $<TARGET_OBJECTS:rs_processing_algorithms_temporal>
    $<TARGET_OBJECTS:rs_processing_algorithms_registration>
    $<TARGET_OBJECTS:rs_processing_gdal>
    $<TARGET_OBJECTS:rs_processing_providers_gdal>
    $<TARGET_OBJECTS:rs_processing_providers_otb>
    $<TARGET_OBJECTS:rs_processing_providers_qgis>
    $<TARGET_OBJECTS:rs_processing_providers_cli>
)

target_include_directories(sicnu_processing PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(sicnu_processing PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Xml
    qgis_core
    GDAL::GDAL
    sicnu_operators_core
    # R6: sidecar-class writes route through the platform durable-sidecar authority.
    Sicnu::Platform
)
# Sicnu::data is linked PRIVATE here: output_committer (in this target) is the
# only consumer of data headers from sicnu_processing. Downstream targets that
# need data headers (e.g. sicnu_operators' asset_index_pipeline) link
# Sicnu::data themselves.
target_link_libraries(sicnu_processing PRIVATE
    Sicnu::data
    sicnu_sdk
  # output_committer's fault-injection probes (Verification 7.0) resolve in
  # the Qt-free leaf sicnu_runtime.
    sicnu_runtime
  # Phase-4 (WP B): export-as-convert rides the EXISTING kernels
  # (geospatial/convert raster_translate + makeCog, cog_validator); GDAL
  # arrives transitively (Sicnu::Geospatial PUBLIC-links GDAL::GDAL).
    Sicnu::Geospatial
  # GOAL 04: the dispatcher's submit seam notes run-history surface
  # provenance (noteTaskSurface) — sicnu_processing is built with
  # --no-undefined, so the leaf must be linked here directly.
    sicnu_run_history_core
)
# jsoncpp: the canonical `jsoncpp` target (and JSONCPP_INCLUDE_DIRS/LIBRARIES)
# is resolved once at the top level (see root CMakeLists.txt) — distro configs
# export jsoncpp_lib/jsoncpp_static instead of `jsoncpp`, and re-running
# find_package(jsoncpp) here would re-create those imported targets in a child
# scope and error out ("another target with the same name already exists").
if(TARGET jsoncpp)
  target_link_libraries(sicnu_processing PRIVATE jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(sicnu_processing PRIVATE ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(sicnu_processing PRIVATE ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(sicnu_processing PRIVATE jsoncpp)
endif()

# OpenCV include/link wiring. The FATAL_ERROR at the top of this file makes
# OpenCV_FOUND an invariant here (R28-T05), so this block is unconditional;
# kept as a plain block so a future partial-OpenCV lane cannot silently
# compile without the include dirs.
target_include_directories(sicnu_processing PRIVATE ${OpenCV_INCLUDE_DIRS})
target_link_libraries(sicnu_processing PRIVATE ${OpenCV_LIBRARIES})

target_compile_definitions(sicnu_processing PRIVATE
    SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
# Phase 8: the aggregate compiles no sources of its own — AUTOMOC must stay
# OFF on the parent, or it re-mocs every Q_OBJECT header whose moc is already
# carried by an OBJECT sub-target (duplicate qt_metacast/qt_metacall symbols
# at link time; the same Phase 7 orphan-rule class the qgis_gui split hit,
# fixed upstream by PR #3003). AUTORCC/AUTOUIC are inert here (no .qrc/.ui).
set_target_properties(sicnu_processing PROPERTIES
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    AUTOMOC OFF
)

# Run history center (GOAL 04 WP A): sicnu.run-record/1 model + governance-DB
# store + terminal-hook machinery. The unit carries no QGIS/QObject dependency
# so CLI/tests can link it without JobEngine deps (sicnu_task_center links it
# for the terminal hook, DECISIONS D-10) — but it is NOT Qt-free: it links
# Qt6::Core PUBLIC (run_record_store.cpp consumes execution_id.h's QString
# wire form) and consumers get Qt transitively (EN-01-F22).
add_library(sicnu_run_history_core STATIC
    framework/run_record.cpp
    framework/run_record.h
    framework/run_record_store.cpp
    framework/run_record_store.h
    framework/run_record_export.cpp
    framework/run_record_export.h
)
add_library(Sicnu::run_history_core ALIAS sicnu_run_history_core)
target_include_directories(sicnu_run_history_core PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)
if(TARGET jsoncpp)
  target_link_libraries(sicnu_run_history_core PUBLIC jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(sicnu_run_history_core PUBLIC ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(sicnu_run_history_core PUBLIC ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(sicnu_run_history_core PUBLIC jsoncpp)
endif()
target_link_libraries(sicnu_run_history_core PUBLIC
    Qt6::Core
    SQLite::SQLite3
    Sicnu::Platform
)
set_target_properties(sicnu_run_history_core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

# Task Center (#26–#29): separate static lib so JobEngine can be linked without
# a processing↔jobs↔operators cycle. OutputCommitter keeps only a TaskCenter*
# and resolves symbols when final targets also link sicnu_task_center.
add_library(sicnu_task_center STATIC
    framework/task_center.cpp
    # Phase C fused-chain execution (intermediate materialization elimination)
    framework/fused_chain.cpp
    framework/local_worker_host.cpp
    framework/worker_process_io.h
    framework/local_worker_pool.h
    framework/local_worker_pool.cpp
    framework/worker_execution_route.h
    framework/worker_execution_route.cpp
    framework/execution_resource_bridge.h
    framework/execution_resource_bridge.cpp
    framework/resource_monitor.cpp
    framework/task_resource_budget.cpp
    framework/agent_workflow_executor.cpp
    # WorkflowRunCoordinator lives here (not in sicnu_workflow_runtime):
    # it bridges TaskCenter pipelines to the persisted Workflow v2 core, and
    # sicnu_agent (mcp_server) + every executor compiles against it — building
    # it in the runtime would form a library cycle (runtime's autogen depends
    # on agent headers).
    ${CMAKE_SOURCE_DIR}/src/workflow/workflow_run_coordinator.cpp
    framework/execution_plane.cpp
    # Task Center seam for OutputCommitter and ToolCallDispatcher default constructor
    # — kept out of sicnu_processing so that library does not need JobEngine / TaskCenter link deps.
    framework/output_committer_task_center.cpp
    framework/tool_call_dispatcher_task_center.cpp
)
target_include_directories(sicnu_task_center PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(sicnu_task_center PUBLIC
    Qt6::Core
    qgis_core
    sicnu_processing
    sicnu_jobs
    sicnu_workflow
    # Workflow Engine 2.0 wiring (#662): task_center.cpp fingerprints pipeline
    # steps via makeExecutionFingerprintV2 and AssetRevision.
    Sicnu::data
    # Execution Plane 8.0 WP-F: the TaskCenter constructor installs the
    # geospatial strong-ETag remote-identity resolver as the DEFAULT for the
    # execution_identity_resolver seam (host-installed resolvers keep
    # priority). geospatial is a lower layer (Qt-free + GDAL) — no cycle.
    Sicnu::Geospatial
    # Phase C fused-chain executor streams tiles via sicnu_runtime's
    # ChunkPipeline (bounded queues, cancel/failure propagation).
    sicnu_runtime
    # GOAL 04 run history: the terminal hook (fireTaskCompletionCallbacks)
    # writes sicnu.run-record/1 rows through this QGIS/QObject-free store
    # (it is not Qt-free: Qt6::Core is linked for execution_id.h's QString).
    sicnu_run_history_core
)
set_target_properties(sicnu_task_center PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
# Execution Plane 7.0: Windows RSS sampler (GetProcessMemoryInfo) so the
# memory watermark gates are live on Windows too (they silently returned 0
# before — the platform shipped with memory admission disabled).
if(WIN32)
  target_link_libraries(sicnu_task_center PRIVATE psapi)
endif()

install(TARGETS sicnu_processing
    RUNTIME DESTINATION ${QGIS_BIN_DIR}
    LIBRARY DESTINATION ${QGIS_LIB_SUBDIR}
    ARCHIVE DESTINATION ${QGIS_LIB_DIR}
)

# Temporal Phenology Timeline Studio (D16, ADR 0161): the D16 scientific
# core as its own static library. Deliberately NOT part of sicnu_processing
# (whose qgis_core PUBLIC link would force a heavy-chain build into every
# D16 test) and deliberately NOT pulling qgis_core itself: links the Qt-free
# geospatial foundation (RasterReader window contract) + Qt Core/Widgets +
# GDAL + jsoncpp only. Production wiring into operators/app is the declared
# follow-up integration (DECISIONS D-160-1).
set(SICNU_TEMPORAL_TIMELINE_SOURCES
    ${CMAKE_SOURCE_DIR}/src/core/temporal_cube.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/temporal_smoothing.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/phenology_metrics.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/breakpoint_detection.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/trend_analysis.cpp
    ${CMAKE_SOURCE_DIR}/src/processing/algorithms/spatiotemporal_filter.cpp
    ${CMAKE_SOURCE_DIR}/src/app/widgets/timeline_scrubber_widget.cpp
    ${CMAKE_SOURCE_DIR}/src/app/workbench/temporal_timeline_widget.cpp
    ${CMAKE_SOURCE_DIR}/src/agent/spatial_tools/temporal_spatial_tools.cpp
)
qt_add_library(sicnu_temporal_timeline STATIC ${SICNU_TEMPORAL_TIMELINE_SOURCES})
target_include_directories(sicnu_temporal_timeline PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(sicnu_temporal_timeline PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Sicnu::Geospatial
)
# GDAL arrives transitively (Sicnu::Geospatial PUBLIC-links GDAL::GDAL).
# jsoncpp for the agent temporal tools (top-level canonical target, same
# fallback pattern as sicnu_geospatial).
if(TARGET jsoncpp)
    target_link_libraries(sicnu_temporal_timeline PUBLIC jsoncpp)
elseif(JSONCPP_LIBRARIES)
    target_include_directories(sicnu_temporal_timeline SYSTEM PUBLIC ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(sicnu_temporal_timeline PUBLIC ${JSONCPP_LIBRARIES})
else()
    target_link_libraries(sicnu_temporal_timeline PUBLIC jsoncpp)
endif()
