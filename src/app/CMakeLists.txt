add_library(sicnu_ui_language STATIC application_language.cpp application_language.h)
target_link_libraries(sicnu_ui_language PUBLIC Qt6::Core)
target_include_directories(sicnu_ui_language PUBLIC ${CMAKE_SOURCE_DIR}/src)

# Qt-free notification/support-bundle core (GOAL 02): the persistent
# notification history (sicnu.notification/1, governance-DB-backed) and the
# diagnostics bundle assembler/redactor (sicnu.support-bundle/1). It is
# reached by BOTH surfaces through Sicnu::qgis_display below — the CLI
# executable already links qgis_display, so src/cli/CMakeLists.txt stays
# untouched (DECISIONS D-011).
qt_add_library(sicnu_notification_core STATIC
    notification_store.cpp
    notification_store.h
    diagnostics_bundle.cpp
    diagnostics_bundle.h
)
add_library(Sicnu::notification_core ALIAS sicnu_notification_core)
target_include_directories(sicnu_notification_core
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
)
target_link_libraries(sicnu_notification_core
    PUBLIC
        SQLite::SQLite3
        jsoncpp
        # the bundle's collection kernels: env-doctor (geospatial), trace
        # sink + fault registry (runtime), member sha256 (output_export)
        Sicnu::Geospatial
        sicnu_runtime
        sicnu_processing
)
set_target_properties(sicnu_notification_core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

# Session-resilience core (GOAL 02, session-resilience track): Qt-free
# autosave sidecars, crash records, recent projects and safe-mode state —
# the same independence rules as sicnu_notification_core (std::string /
# Json::Value / filesystem; no Qt, no GUI), so the headless contract tests
# link the core alone. The dialog layer lives in sicnu_geo_rs_shell.
qt_add_library(sicnu_session_core STATIC
    session/autosave_store.cpp
    session/autosave_store.h
    session/crash_record.cpp
    session/crash_record.h
    session/safe_mode.cpp
    session/safe_mode.h
    session/recent_projects.cpp
    session/recent_projects.h
)
add_library(Sicnu::session_core ALIAS sicnu_session_core)
target_include_directories(sicnu_session_core
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_BINARY_DIR}
)
target_link_libraries(sicnu_session_core
    PUBLIC
        jsoncpp
)
set_target_properties(sicnu_session_core PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

qt_add_library(sicnu_qgis_display STATIC
    data_project_serializer.cpp
    data_project_serializer.h
    display/auth_resolver.cpp
    display/auth_resolver.h
    display/remote_map_uri.h
    display/network_probe.cpp
    display/network_probe.h
    display/remote_map_capabilities_parser.cpp
    display/remote_map_capabilities_parser.h
    display/qgis_display_manager.cpp
    display/qgis_display_manager.h
    display/display_stretch.h
    display/display_stretch_ports.h
    display/display_stretch_types.cpp
    display/display_stretch_types.h
    display/display_stretch_resolve.cpp
    display/display_stretch_apply.cpp
    display/piecewise_linear_enhancement.cpp
    display/piecewise_linear_enhancement.h
    display/qgs_display_stretch.cpp
    display/qgs_display_stretch.h
    project_context.cpp
    project_context.h
    active_view_host.cpp
    active_view_host.h
    python/sicnu_app_interface.cpp
    python/sicnu_app_interface.h
    workbench/project_session_boundary.cpp
    workbench/project_session_boundary.h
)
add_library(Sicnu::qgis_display ALIAS sicnu_qgis_display)
target_include_directories(sicnu_qgis_display
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/app
        ${CMAKE_BINARY_DIR}
)
target_link_libraries(sicnu_qgis_display
    PUBLIC
        Qt6::Core
        Sicnu::data
        # Notification history + support-bundle core rides along so the CLI
        # (`doctor bundle`) reaches it without a src/cli/CMakeLists.txt edit.
        Sicnu::notification_core
    PRIVATE
        Qt6::Gui
        Qt6::Widgets
        Qt6::Xml
        Qt6::Network
        qgis_core
        qgis_gui
        # ProjectContext mirrors workflow run states into the governance
        # service (issue #754): the coordinator lives in the task-center
        # library. PRIVATE on a static lib still propagates via LINK_ONLY,
        # so consumers (GUI shell + headless tests) resolve the symbols.
        sicnu_task_center
)
set_target_properties(sicnu_qgis_display PROPERTIES
    AUTOMOC ON
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

# Session map stack (store + tree + optional local bridge). Shared by classify,
# OBIA, georef, and the main shell so secondary Display Views share one object.
qt_add_library(sicnu_session_map STATIC
    shell/rs_session_map_workspace.cpp
    shell/rs_session_map_workspace.h
    dialogs/dialog_help_catalog.cpp
    dialogs/dialog_help_catalog.h
    dialogs/dialog_utils.cpp
    dialogs/dialog_utils.h
)
add_library(Sicnu::session_map ALIAS sicnu_session_map)
target_include_directories(sicnu_session_map
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/app
        ${CMAKE_BINARY_DIR}
)
target_link_libraries(sicnu_session_map
    PUBLIC
        Qt6::Core
        Qt6::Widgets
        qgis_core
        qgis_gui
        Sicnu::qgis_display
)
set_target_properties(sicnu_session_map PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC ON
)

# Session windows are built before this file (root order: georef/classify/obia → app).
# Attach the shared session-map library once it exists.
if(TARGET qgis_app_georef)
    target_link_libraries(qgis_app_georef PUBLIC Sicnu::session_map)
endif()
if(TARGET qgis_app_classify)
    target_link_libraries(qgis_app_classify PUBLIC Sicnu::session_map)
endif()
if(TARGET qgis_app_obia)
    target_link_libraries(qgis_app_obia PUBLIC Sicnu::session_map)
endif()

# Unified Help System 6.0 GUI projections (Help Center, F1, binders).
# Defined before the shell so Sicnu::help_gui resolves below.
add_subdirectory(help)

# Phase 6 — Headless-testable main shell componentization bridge.
# Unites sicnu_runtime (ComponentManager) + sicnu_domain_assembly
# (DomainFeatureRegistry + UiComponentHost) with ZERO qgis_core/qgis_gui/Widgets
# compile-time dependencies so it builds and tests in seconds.
add_library(sicnu_app_component_bootstrap OBJECT
    component_shell_bootstrap.cpp
    component_shell_bootstrap.h
)
target_include_directories(sicnu_app_component_bootstrap PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${SICNU_FEATURE_FLAGS_GENERATED_DIR}
)
target_link_libraries(sicnu_app_component_bootstrap PUBLIC
    sicnu_runtime
    sicnu_domain_assembly
    Qt6::Core
)
target_compile_features(sicnu_app_component_bootstrap PUBLIC cxx_std_20)
set_target_properties(sicnu_app_component_bootstrap PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    AUTOMOC OFF
    AUTOUIC OFF
)
get_target_property(_bootstrap_links sicnu_app_component_bootstrap LINK_LIBRARIES)
foreach(_forbidden Qt6::Widgets qgis_gui qgis_core)
    if(_forbidden IN_LIST _bootstrap_links)
        message(FATAL_ERROR
            "sicnu_app_component_bootstrap must stay headless and never link ${_forbidden}")
    endif()
endforeach()

# Phase 8 functional-domain split of the desktop shell (245 unconditional TUs
# -> 11 OBJECT sub-targets; the two .qrc resources stay on the parent so the
# RCC initializers keep flowing through initShellResources(), see below).
# The sicnu_geo_rs_shell static library keeps its target name, link interface
# and EXCLUDE_FROM_ALL status byte-identical; the split is build-graph-only
# (no source file changes). Partition mapping: DECISIONS D-02.
function(_sicnu_app_shell_configure_subtarget target_name)
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src/sdk
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/dialogs
        ${CMAKE_CURRENT_SOURCE_DIR}/map_tools
        ${CMAKE_CURRENT_SOURCE_DIR}/widgets
        ${CMAKE_CURRENT_SOURCE_DIR}/maptools
        ${CMAKE_CURRENT_SOURCE_DIR}/vertextool
        ${CMAKE_CURRENT_SOURCE_DIR}/selecttools
        ${CMAKE_SOURCE_DIR}/src/agent
        ${GDAL_INCLUDE_DIR}
    )
    # Compile-time usage requirements mirror the parent shell's PRIVATE
    # closure exactly so every TU keeps the environment it was compiled with
    # before the split. The parent keeps the same link line, so the final
    # link closure of the executable and the full-shell test is unchanged.
    target_link_libraries(${target_name} PRIVATE
        sicnu_plugins_framework
        sicnu_sdk
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        Qt6::Network
        Qt6::Xml
        Qt6::Svg
        Qt6::Sql
        Qt6::Concurrent
        qgis_core
        qgis_gui
        qgis_native
        qgis_analysis
        qgis_app_georef
        Sicnu::qgis_display
        Sicnu::session_core
        Sicnu::session_map
        Sicnu::help_gui
        Sicnu::dataset
        Sicnu::experiment
        Sicnu::study
        Sicnu::experiment_studio
        Sicnu::experiment_studio_live
        Sicnu::teaching_admin
        Sicnu::experiment_bridge
        Sicnu::experiment_capsule
        Sicnu::Geospatial
        sicnu_core
        sicnu_processing
        sicnu_operators
        sicnu_workflow
        sicnu_workflow_runtime
        sicnu_jobs
        sicnu_task_center
        sicnu_agent
        Sicnu::agent_ops
        Sicnu::agent_ops_ui
        sicnu_runtime
        Sicnu::run_history_core
        jsoncpp
        CURL::libcurl
        ${PCRE2_16}
        ${PCRE2_8}
    )
    set_target_properties(${target_name} PROPERTIES
        AUTOMOC ON
        AUTOUIC OFF
        POSITION_INDEPENDENT_CODE ON
        QT_QML_MODULE_NO_IMPORT_SCAN TRUE
    )
    # Isolation guard (configure time): these sub-targets ARE the GUI shell —
    # a sub-target that lost its GUI stack (e.g. by copy/paste drift into a
    # headless context) fails the configure instead of breaking the link.
    get_target_property(_direct_links ${target_name} LINK_LIBRARIES)
    foreach(_required Qt6::Widgets qgis_gui)
        if(NOT (_required IN_LIST _direct_links))
            message(FATAL_ERROR
                "${target_name} is a GUI-shell sub-target and must link ${_required}")
        endif()
    endforeach()
endfunction()

# Sub-target 1: Shell core — QgisApp facade window parts, plugin shell UI,
# project/STAC surface, MCP agent transport, durable-write anchor (19 TU)
add_library(rs_app_shell_core OBJECT
    main_window.cpp
    # ADR 0226: background autosave sidecar publisher (worker thread; the
    # GUI thread stages bytes and reads typed results).
    session/autosave_writer.cpp
    main_window_menus.cpp
    main_window_docks.cpp
    plugin_shell_ui.cpp
    main_window_connections.cpp
    main_window_vector.cpp
    main_window_project.cpp
    main_window_layers.cpp
    main_window_view.cpp
    main_window_misc.cpp
    main_window_processing.cpp
    # Workbench shell wiring (WorkbenchHost / SelectionContext /
    # CommandRegistry, ADR 0179 unified shell + ADR 0134 workbench command
    # model) — main_window_workbench.cpp was a root-level TU in the
    # pre-split list; grouped with the main_window* family here.
    main_window_workbench.cpp
    layer_tree_menu.cpp
    crs_presets.cpp
    log_panel.cpp
    # QgisApp facade
    qgis_app_facade.cpp
    # MCP server (src/agent) + STAC client (app-local)
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_server.cpp
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.cpp
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_bridge.h
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_auth.cpp
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_auth.h
    ${CMAKE_SOURCE_DIR}/src/agent/mcp_http_limits.h
    stac_client.cpp
    stac_client.h
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_core)
# R14-D WP-B (#1487 remainder): shared crash-or-valid durable-write authority
# used by the pipeline editor, python script editor, GCP .points codec and the
# CSV exporters. Implementation is header-only inline (see durable_file_write.h
# for the link-topology rationale); this TU anchors it in the shell core.
target_sources(rs_app_shell_core PRIVATE
    durable_file_write.cpp
    durable_file_write.h
)

# Sub-target 2: Workbench — workspace model, selection context, command
# surface, mission runtime, panels (34 TU)
add_library(rs_app_shell_workbench OBJECT
    # Workbench 5.0 (workspace model, selection context, command surface)
    workbench/workbench_host.cpp
    workbench/adapters.cpp
    workbench/selection_context.cpp
    workbench/workbench_state.cpp
    # Workbench 10.0 (unified object identity, agent context projection)
    workbench/object_identity.cpp
    # D18 mission / scientific workspace context
    workbench/mission_context.cpp
    workbench/mission_context_store.cpp
    # Unified Mission Workbench 12.0 — mission task space, projection, paged model.
    # mission_stage.cpp / mission_projection.cpp / mission_run_authority.cpp
    # are NOT compiled here: sicnu_agent owns them (the mission:* tools need
    # them) and the executable links sicnu_agent, so a second copy would be a
    # duplicate-definition hazard across the exe and the DLL on Windows.
    workbench/mission_timeline_model.cpp
    workbench/mission_timeline_store.cpp
    # Mission Runtime 13.0 — single-authority persistence, run resolution,
    # tool host wiring, timeline dock
    workbench/mission_timeline_bridge.cpp
    workbench/mission_runtime_store.cpp
    workbench/mission_run_resolver.cpp
    workbench/mission_tool_authority.cpp
    workbench/mission_tool_host_install.cpp
    workbench/mission_timeline_panel.cpp
    # D15 classification-change-studio studio seam
    workbench/classification_studio_widget.cpp
    workbench/agent_context_tool.cpp
    workbench/command_registry.cpp
    workbench/plugin_command_defs.cpp
    workbench/command_defs.cpp
    workbench/command_palette.cpp
    workbench/inspector_host.cpp
    workbench/layer_sections.cpp
    workbench/provenance_section.cpp
    # RS14-15 R3: why-this-step panel + inspector section
    workbench/step_explanation_panel.cpp
    workbench/step_explanation_section.cpp
    workbench/processing_history_model.cpp
    workbench/processing_history_panel.cpp
    workbench/shutdown_policy.cpp
    workbench/temporal_scene_model.cpp
    workbench/temporal_workbench_panel.cpp
    workbench/georef_dual_window.cpp
    workbench/dataset_experiment_panel.cpp
    workbench/model_workbench_panel.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_workbench)

# Sub-target 3: Dialogs — RS processing / preferences / notification / run
# history dialogs + async runner infrastructure (41 TU)
add_library(rs_app_shell_dialogs OBJECT
    dialogs/band_math_dialog.cpp
    dialogs/spectral_index_dialog.cpp
    dialogs/spectral_library_dialog.cpp
    dialogs/post_classification_dialog.cpp
    dialogs/atmospheric_dialog.cpp
    dialogs/qa_mask_dialog.cpp
    dialogs/apply_mask_dialog.cpp
    dialogs/radiometric_calibration_dialog.cpp
    dialogs/orthorectification_dialog.cpp
    dialogs/product_import_dialog.cpp
    dialogs/import_batch_dialog.cpp
    dialogs/crs_preset_dialog.cpp
    dialogs/preferences_dialog.cpp
    dialogs/plugin_manager_dialog.cpp
    dialogs/contrast_stretch_dialog.cpp
    dialogs/spatial_filter_dialog.cpp
    dialogs/speckle_filter_dialog.cpp
    dialogs/pca_dialog.cpp
    dialogs/band_ratio_dialog.cpp
    dialogs/terrain_dialog.cpp
    dialogs/fusion_dialog.cpp
    dialogs/sicnu_algorithm_dialog.cpp
    dialogs/mosaic_dialog.cpp
    dialogs/temporal_analysis_dialog.cpp
    dialogs/change_detection_dialog.cpp
    dialogs/comparison_dialog.cpp
    dialogs/batch_processing_dialog.cpp
    dialogs/stac_browser_dialog.cpp
    dialogs/data_doctor_dialog.cpp
    dialogs/data_doctor_dialog.h
    dialogs/notification_center_dialog.cpp
    dialogs/notification_center_dialog.h
    dialogs/run_history_dialog.cpp
    dialogs/run_history_dialog.h
    # Outputs encryption track (GOAL 04 / WP-C): password input for
    # sicnu.export-vault/1 packing (calls ExportArchive).
    dialogs/export_crypto_dialog.cpp
    dialogs/export_crypto_dialog.h
    dialogs/runtime_observability_dialog.cpp
    dialogs/runtime_observability_dialog.h
    dialogs/raster_processing_dialog_base.cpp
    dialogs/extract_band_dialog.cpp
    dialogs/async_runner_base.cpp
    dialogs/async_algorithm_runner.cpp
    dialogs/async_gdal_runner.cpp
    dialogs/help_viewer_dialog.cpp
    dialogs/help_viewer_dialog.h
    layout/qgslayoutdesignerdialog.cpp
    # Image enhancement panel
    dialogs/image_enhancement_panel.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_dialogs)

# Sub-target 4: Map tools — measure/spectrum/swipe tools, QGIS shape tools,
# vertex and selection tools (32 TU)
add_library(rs_app_shell_maptools OBJECT
    map_tools/measure_tool.cpp
    map_tools/rs_roi_spectrum_tool.cpp
    map_tools/rs_magic_wand_tool.cpp
    map_tools/map_tool_manager.cpp
    map_tools/swipe_map_tool.cpp
    maptools/qgsavoidintersectionsoperation.cpp
    maptools/qgsmaptoolshapecircle2points.cpp
    maptools/qgsmaptoolshapecircle2tangentspoint.cpp
    maptools/qgsmaptoolshapecircle3points.cpp
    maptools/qgsmaptoolshapecircle3tangents.cpp
    maptools/qgsmaptoolshapecircleabstract.cpp
    maptools/qgsmaptoolshapecirclecenterpoint.cpp
    maptools/qgsmaptoolshapecircularstringabstract.cpp
    maptools/qgsmaptoolshapecircularstringradius.cpp
    # maptools/qgsmaptoolsdigitizingtechniquemanager.cpp  # needs deep QgisApp integration
    # maptools/qgsappmaptools.cpp  # needs deep QgisApp integration
    maptools/qgsmaptoolshapeellipseabstract.cpp
    maptools/qgsmaptoolshapeellipsecenter2points.cpp
    maptools/qgsmaptoolshapeellipsecenterpoint.cpp
    maptools/qgsmaptoolshapeellipseextent.cpp
    maptools/qgsmaptoolshapeellipsefoci.cpp
    maptools/qgsmaptoolshaperectangle3points.cpp
    maptools/qgsmaptoolshaperectangleabstract.cpp
    maptools/qgsmaptoolshaperectanglecenter.cpp
    maptools/qgsmaptoolshaperectangleextent.cpp
    maptools/qgsmaptoolshaperegularpolygon2points.cpp
    maptools/qgsmaptoolshaperegularpolygonabstract.cpp
    maptools/qgsmaptoolshaperegularpolygoncentercorner.cpp
    maptools/qgsmaptoolshaperegularpolygoncenterpoint.cpp
    # Vertex editing
    vertextool/qgslockedfeature.cpp
    vertextool/qgsvertexeditor.cpp
    vertextool/qgsvertextool.cpp
    # Selection tools
    selecttools/qgsmaptoolselect.cpp
    selecttools/qgsmaptoolselectionhandler.cpp
    selecttools/qgsmaptoolselectutils.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_maptools)

# Sub-target 5: Widgets & panels — RS widgets, data manager / workspace
# browser panels, preview service (24 TU)
add_library(rs_app_shell_widgets OBJECT
    widgets/annotation_widget.cpp
    widgets/cross_section_widget.cpp
    widgets/roi_statistics_widget.cpp
    widgets/rs_scan_pool.cpp
    widgets/histogram_widget.cpp
    widgets/histogram_stretch_widget.cpp
    widgets/rs_result_summary.cpp
    widgets/rs_toolbar_flow_host.cpp
    widgets/spectral_profile_widget.cpp
    # D13 · Radiometric Spectral Workbench: RGB composite palette (exp_gui)
    widgets/band_composite_palette.cpp
    widgets/spectral_workbench_panel.cpp
    widgets/band_role_combo.cpp
    widgets/raster_layer_combo.cpp
    widgets/resolution_widget.cpp
    widgets/crs_selector.cpp
    widgets/progress_dialog.cpp
    widgets/comparison_widget.cpp
    widgets/lab_spec_loader.cpp
    widgets/lab_spec_loader.h
    widgets/guided_workflow_widget.cpp
    widgets/rs_empty_state_widget.cpp
    panels/data_manager_panel.cpp
    panels/workspace_browser_panel.cpp
    panels/workspace_browser_panel.h
    panels/asset_catalog_index.cpp
    panels/asset_catalog_index.h
    # Professional Workbench 8.0: bounded async catalog previews (package E)
    preview/asset_preview_service.cpp
    preview/asset_preview_service.h
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_widgets)

# Sub-target 6: Shell controllers — session/resilience dialogs, schema-form
# ribbon controllers, dual viewport, run history panel wiring (20 TU)
add_library(rs_app_shell_shell OBJECT
    # Session resilience dialogs (GOAL 02, session-resilience track; the
    # Qt-free cores live in sicnu_session_core above).
    session/recovery_dialog.cpp
    session/recovery_dialog.h
    session/start_page_dialog.cpp
    session/start_page_dialog.h
    session/shortcut_editor_dialog.cpp
    session/shortcut_editor_dialog.h
    session/session_paths.h
    shell/schema_form_builder.cpp
    shell/workbench_enum_provider.cpp
    shell/task_panel_host.cpp
    shell/operator_preflight.cpp
    shell/workflow_session_controller.cpp
    shell/ribbon_controller.cpp
    shell/processing_job_adapter.cpp
    shell/view_link_controller.cpp
    shell/rs_operator_catalog_panel.cpp
    shell/rs_job_panel.cpp
    shell/secondary_map_view_widget.cpp
    shell/secondary_map_view_session.cpp
    shell/rs_dual_viewport_sync_controller.cpp
    shell/gui_job_adapter.cpp
    shell/gui_job_adapter.h
    # Run-history panel model/delegate layer (reads the Qt-free
    # sicnu.run-record/1 store through Sicnu::run_history_core).
    run_history/run_history_model.cpp
    run_history/run_history_model.h
    run_history/run_history_aggregate_model.cpp
    run_history/run_history_aggregate_model.h
    run_history/run_history_delegate.cpp
    run_history/run_history_delegate.h
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_shell)

# Sub-target 7: Editing — vector editing platform, edit map tools and QGIS
# vector-editing infrastructure (44 TU)
add_library(rs_app_shell_editing OBJECT
    # Vector editing map tools
    qgsmaptooladdfeature.cpp
    qgsmaptooladdpart.cpp
    qgsmaptooladdring.cpp
    qgsmaptoolchamferfillet.cpp
    qgsmaptooldeletepart.cpp
    qgsmaptooldeletering.cpp
    qgsmaptoolfeatureaction.cpp
    qgsmaptoolfeaturearray.cpp
    qgsmaptoolfillring.cpp
    qgsmaptoolmovefeature.cpp
    qgsmaptooloffsetcurve.cpp
    qgsmaptoolreshape.cpp
    qgsmaptoolreverseline.cpp
    qgsmaptoolrotatefeature.cpp
    qgsmaptoolscalefeature.cpp
    qgsmaptoolsimplify.cpp
    qgsmaptoolsplitfeatures.cpp
    qgsmaptoolsplitparts.cpp
    qgsmaptooltrimextendfeature.cpp
    qgsdisplayangle.cpp
    qgspointmarkeritem.cpp
    qgspointrotationitem.cpp
    # Editing platform (F11): session authority over vector edit state
    editing/rs_edit_session.cpp
    editing/rs_snapping_controller.cpp
    editing/rs_geometry_validity.cpp
    editing/rs_sample_brush_tool.cpp
    editing/rs_sample_erase_tool.cpp
    editing/rs_annotation_controller.cpp
    editing/rs_roi_semantics.cpp
    editing/rs_edit_index.cpp
    editing/rs_edit_agent_tool.cpp
    editing/rs_edit_persistence.cpp
    # Vector editing infrastructure
    qgsfeatureaction.cpp
    qgsguivectorlayertools.cpp
    qgsclipboard.cpp
    qgsundowidget.cpp
    qgsmergeattributesdialog.cpp
    qgsfixattributedialog.cpp
    qgsattributetabledialog.cpp
    qgssnappingwidget.cpp
    qgssnappinglayertreemodel.cpp
    qgsvariantdelegate.cpp
    qgsdelattrdialog.cpp
    qgsselectbyformdialog.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_editing)

# Sub-target 8: Workflow canvas — Workflow Engine 2.0 node editor stack (7 TU)
add_library(rs_app_shell_workflow OBJECT
    workflow/pipeline_port_item.cpp
    workflow/pipeline_connection_item.cpp
    workflow/pipeline_node_item.cpp
    workflow/pipeline_scene.cpp
    workflow/pipeline_canvas_widget.cpp
    workflow/preset_catalog_widget.cpp
    workflow/pipeline_editor_dock.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_workflow)

# Sub-target 9: Pipeline designer — D17 IR 2.0 designer stack, production
# mount (D18). Lives under app/pipeline/* and only includes workflow_ir_v2.h
# (not Engine 2.0 workflow_definition.h) to avoid the dual WorkflowDefinition
# name clash. (7 TU)
add_library(rs_app_shell_pipeline OBJECT
    pipeline/pipeline_port_item.cpp
    pipeline/pipeline_connection_item.cpp
    pipeline/pipeline_node_item.cpp
    pipeline/pipeline_scene.cpp
    pipeline/pipeline_canvas_widget.cpp
    pipeline/ir2_pipeline_designer_dock.cpp
    pipeline/labspec_workflow_lift.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_pipeline)

# Sub-target 10: Studios — experiment studio, visual analytics, cartography,
# teaching-admin dock projections (12 TU)
add_library(rs_app_shell_studio OBJECT
    # Experiment Exploration Studio (teaching projection UI over study/fault/debugger)
    experiment_studio/experiment_studio_dock.cpp
    experiment_studio/experiment_studio_dock.h
    experiment_studio/study_thread_registry.cpp
    experiment_studio/study_thread_registry.h
    experiment_studio/sensitivity_chart_widget.cpp
    experiment_studio/sensitivity_chart_widget.h
    # Teacher Authoring & Assessment Console (parallel-safe vs #1237/#1238)
    teaching_admin/teaching_admin_dock.cpp
    teaching_admin/teaching_admin_dock.h
    cartography/cartography_dock.cpp
    cartography/thematic_map_template.cpp
    # Workbench 10.0 — Visual Analytics component platform
    visualanalytics/va_source.cpp
    visualanalytics/va_chart_widget.cpp
    visualanalytics/va_workbench_panel.cpp
    # Linked Visual Analytics 11.0 — selection hub, cursor probe, layer link
    visualanalytics/va_selection_hub.cpp
    visualanalytics/va_cursor_probe.cpp
    visualanalytics/va_layer_link_controller.cpp
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_studio)

# Sub-target 11: Teaching cockpit — Undergraduate Lab Cockpit (student-facing
# projection UI). The 5 TUs were a target_sources block on the parent shell
# before the Phase 8 split (unconditional there, as here); Sicnu::teaching is
# defined unconditionally (root add_subdirectory(src/teaching)) — the
# defensive if(TARGET) below only wraps its link, matching the parent shell's
# historical guarded-link shape. (5 TU)
add_library(rs_app_shell_teaching OBJECT
    teaching/course_home_page.cpp
    teaching/course_home_page.h
    teaching/guided_lab_workspace.cpp
    teaching/guided_lab_workspace.h
    teaching/lab_cockpit_dock.cpp
    teaching/lab_cockpit_dock.h
    teaching/lab_operator_launch.cpp
    teaching/lab_operator_launch.h
    teaching/lab_validate_service.cpp
    teaching/lab_validate_service.h
    teaching/status_badge.h
)
_sicnu_app_shell_configure_subtarget(rs_app_shell_teaching)

# Every rs_app_shell_* sub-target. The conditional blocks below (teaching /
# classify / obia links, SICNU_EMBED_PYTHON) are applied to ALL of them: on the
# pre-split shell those links and defines reached every shell TU, and the
# sub-target helper only carries the parent's UNCONDITIONAL usage requirements
# — a conditional include dir lost on the way (src/app/obia via qgis_app_obia)
# is exactly how the first closing build failed. The list is also the gate's
# single source of truth for "all 11 sub-targets see the same macros".
set(SICNU_RS_APP_SHELL_SUBTARGETS
    rs_app_shell_core
    rs_app_shell_workbench
    rs_app_shell_dialogs
    rs_app_shell_maptools
    rs_app_shell_widgets
    rs_app_shell_shell
    rs_app_shell_editing
    rs_app_shell_workflow
    rs_app_shell_pipeline
    rs_app_shell_studio
    rs_app_shell_teaching
)

# The desktop shell's translation units live in ONE static library
# (sicnu_geo_rs_shell) that both the product executable and the
# full-shell offscreen lifecycle test link. A duplicated source list in the
# test was the alternative — that second truth source is exactly the
# direct-TU-embed drift class the #1295–#1309 CI run kept tripping.
# RCC initializers inside static libraries need the explicit initShellResources()
# call (main_window.cpp) to retain resources in the product and shell tests.
# Phase 8: every shell TU now compiles inside the rs_app_shell_* OBJECT
# sub-targets above; the parent aggregates them via $<TARGET_OBJECTS:> and
# keeps ONLY the two .qrc resources (their RCC initializers must stay in the
# parent static library — see the Unified Help 6.0 note below).
set(SICNU_ICON_RESOURCE_DIR "${CMAKE_SOURCE_DIR}/docs/design/ui/svg-icons")
add_library(sicnu_geo_rs_shell STATIC EXCLUDE_FROM_ALL
    $<TARGET_OBJECTS:sicnu_domain_assembly>
    $<TARGET_OBJECTS:sicnu_app_component_bootstrap>
    $<TARGET_OBJECTS:rs_app_shell_core>
    $<TARGET_OBJECTS:rs_app_shell_workbench>
    $<TARGET_OBJECTS:rs_app_shell_dialogs>
    $<TARGET_OBJECTS:rs_app_shell_maptools>
    $<TARGET_OBJECTS:rs_app_shell_widgets>
    $<TARGET_OBJECTS:rs_app_shell_shell>
    $<TARGET_OBJECTS:rs_app_shell_editing>
    $<TARGET_OBJECTS:rs_app_shell_workflow>
    $<TARGET_OBJECTS:rs_app_shell_pipeline>
    $<TARGET_OBJECTS:rs_app_shell_studio>
    $<TARGET_OBJECTS:rs_app_shell_teaching>
    ${SICNU_ICON_RESOURCE_DIR}/icons.qrc
    # Unified Help 6.0: both .qrc files live in the shell static library.
    # initShellResources() is called from main.cpp at startup and from the
    # window constructor, so the RCC initializers are retained in the product
    # and in shell-only test binaries (no duplicate qrc in the executable).
    ${CMAKE_SOURCE_DIR}/data/help/help_content.qrc
)

add_executable(sicnu_geo_rs main.cpp)
# The shell library is PRIVATE: the executable is its only production
# consumer, and static-library PRIVATE deps still resolve at final link.
target_link_libraries(sicnu_geo_rs PRIVATE sicnu_geo_rs_shell sicnu_ui_language)
# MSVC link closure: the shell references explain::adapters symbols
# (step_explanation_section) and the VS-generator link line for the
# executable did not carry the shell's PRIVATE static dep — LNK2019 on
# sicnu_geo_rs.exe while the GNU link resolves it. Declaring the archive
# on the executable pins the closure for every generator.
target_link_libraries(sicnu_geo_rs PRIVATE Sicnu::explain_adapters)
set_target_properties(sicnu_geo_rs_shell PROPERTIES
    # Phase 8: the aggregate compiles no .cpp sources of its own (the two
    # .qrc resources ride AUTORCC, not AUTOMOC) — AUTOMOC must stay OFF on
    # the parent, or it re-mocs every Q_OBJECT header whose moc is already
    # carried by an rs_app_shell_* OBJECT sub-target (duplicate
    # qt_metacast/qt_metacall symbols at link time; the Phase 7 orphan-rule
    # class the qgis_gui split hit, fixed upstream by PR #3003). AUTOMOC ON
    # moved with the sources into _sicnu_app_shell_configure_subtarget.
    AUTOMOC OFF
    # Same contract as the executable had: the dialog headers name ui_*.h
    # files that do not exist as .ui sources — AUTOUIC must not try.
    AUTOUIC OFF
    QT_QML_MODULE_NO_IMPORT_SCAN TRUE
)

target_include_directories(sicnu_geo_rs_shell PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/map_tools
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets
    ${CMAKE_CURRENT_SOURCE_DIR}/maptools
    ${CMAKE_CURRENT_SOURCE_DIR}/vertextool
    ${CMAKE_CURRENT_SOURCE_DIR}/selecttools
    ${CMAKE_SOURCE_DIR}/src/agent
    ${GDAL_INCLUDE_DIR}
)

# The shell library mirrors the executable's link interface (PRIVATE) so
# consumers that are not the executable — the full-shell test — resolve the
# whole closure through this one line.
target_link_libraries(sicnu_geo_rs_shell PRIVATE
    sicnu_plugins_framework
    sicnu_sdk
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Xml
    Qt6::Svg
    Qt6::Sql
    # GOAL 02: the notification center runs bundle collection on a worker
    # (QtConcurrent::run) so the GUI thread never freezes on the redaction.
    Qt6::Concurrent
    qgis_core
    qgis_gui
    qgis_native
    qgis_analysis
    qgis_app_georef
    Sicnu::qgis_display
    # Session resilience (GOAL 02): the Qt-free session cores the shell's
    # autosave/crash/safe-mode/recent wiring calls into.
    Sicnu::session_core
    Sicnu::session_map
    Sicnu::help_gui
    Sicnu::dataset
    Sicnu::experiment
    Sicnu::study
    Sicnu::experiment_studio
    # Studio live-execution bridge: dock runs real studies through the
    # ExecutionPlane spine, real GDAL compare, debugger evidence, faultlab
    # sandbox and capsule IO.
    Sicnu::experiment_studio_live
    Sicnu::teaching_admin
    # D5: desktop lab auto-recording surface + lab report builder (bridge
    # converts coordinator truth into experiment records).
    Sicnu::experiment_bridge
    # lab cockpit submit/export consumes the existing capsule contract
    Sicnu::experiment_capsule
    Sicnu::Geospatial
    sicnu_core
    sicnu_processing
    sicnu_operators
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_jobs
    sicnu_task_center
    sicnu_agent
    # agent-ops driver: mcp_server.cpp (compiled into this library) calls
    # OpsDriver::apply for `scientific:agent_session` — same as the
    # executable's list below; the full-shell test failed to link without it.
    Sicnu::agent_ops
    # R29-T03 WP09: the Control Center dock/panel live in this ui library;
    # linking it into the shell library (the executable links the shell at
    # :409) is the production mount that was missing — the sources existed
    # only in the ui-smoke test.
    Sicnu::agent_ops_ui
  # unified-trace bootstrap in main.cpp (Verification 7.0)
    sicnu_runtime
  # GOAL 04 WP B: the run-history panel reads the Qt-free
  # sicnu.run-record/1 store (RunHistoryDock shell wiring).
    Sicnu::run_history_core
    jsoncpp
    CURL::libcurl
    ${PCRE2_16}
    ${PCRE2_8}
)
if(TARGET Sicnu::teaching)
    target_link_libraries(sicnu_geo_rs_shell PRIVATE Sicnu::teaching)
    # Phase 8: Sicnu::teaching's interface include dirs (src/lab) reached
    # every shell TU before the split — keep that for every sub-target.
    foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)
        target_link_libraries(${_sub} PRIVATE Sicnu::teaching)
    endforeach()
endif()

# Desktop shell embeds no QML; skip Qt's configure-time qmlimportscanner pass
# (unreliable on Windows hosts — see the tail of tests/CMakeLists.txt).
if(TARGET Sicnu::teaching)
    target_link_libraries(sicnu_geo_rs PRIVATE Sicnu::teaching)
endif()

set_target_properties(sicnu_geo_rs PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)

target_include_directories(sicnu_geo_rs PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/sdk
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/map_tools
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets
    ${CMAKE_CURRENT_SOURCE_DIR}/maptools
    ${CMAKE_CURRENT_SOURCE_DIR}/vertextool
    ${CMAKE_CURRENT_SOURCE_DIR}/selecttools
    ${CMAKE_SOURCE_DIR}/src/agent
    ${GDAL_INCLUDE_DIR}
)

target_link_libraries(sicnu_geo_rs PRIVATE
    sicnu_plugins_framework
    sicnu_sdk
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Xml
    Qt6::Svg
    Qt6::Sql
    # GOAL 02: the notification center runs bundle collection on a worker
    # (QtConcurrent::run) so the GUI thread never freezes on the redaction.
    Qt6::Concurrent
    qgis_core
    qgis_gui
    qgis_native
    qgis_analysis
    qgis_app_georef
    Sicnu::qgis_display
    Sicnu::session_map
    Sicnu::help_gui
    Sicnu::dataset
    Sicnu::experiment
    Sicnu::study
    Sicnu::experiment_studio
    # Studio live-execution bridge: dock runs real studies through the
    # ExecutionPlane spine, real GDAL compare, debugger evidence, faultlab
    # sandbox and capsule IO.
    Sicnu::experiment_studio_live
    Sicnu::teaching_admin
    # D5: desktop lab auto-recording surface + lab report builder (bridge
    # converts coordinator truth into experiment records).
    Sicnu::experiment_bridge
    # lab cockpit submit/export consumes the existing capsule contract
    Sicnu::experiment_capsule
    Sicnu::Geospatial
    sicnu_core
    sicnu_processing
    sicnu_operators
    sicnu_workflow
    sicnu_workflow_runtime
    sicnu_jobs
    sicnu_task_center
    sicnu_agent
    # agent-ops driver: the MCP `scientific:agent_session` tool delegates to
    # an OpsDriver injected at startup (Qt-free core lib).
    Sicnu::agent_ops
  # RS14-15 R3: the why-this-step section composes through the explain
  # adapters directly (registry knowledge / workflow projection / provenance
  # evidence) — not via sicnu_agent's private link.
    Sicnu::explain_adapters
  # unified-trace bootstrap in main.cpp (Verification 7.0)
    sicnu_runtime
    jsoncpp
    CURL::libcurl
    ${PCRE2_16}
    ${PCRE2_8}
)

# Optional embedded Python console (Linux/CI-full lane). Phase 8: the four
# src/python TUs compile inside rs_app_shell_core and the editor inside
# rs_app_shell_widgets (conditional target_sources moved with the split);
# sicnu_app_interface.cpp is NOT compiled into the exe (#652): it already
# lives in sicnu_core (exported, WINDOWS_EXPORT_ALL_SYMBOLS ON) and this exe
# links sicnu_core - a second exe-side copy is the ODR hazard. The CLI keeps
# its own copy (it does not link sicnu_core).
if(SICNU_EMBED_PYTHON)
    target_sources(rs_app_shell_core PRIVATE
        ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_console.cpp
        ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_api.cpp
        ${CMAKE_SOURCE_DIR}/src/python/qgis_python.cpp
        ${CMAKE_SOURCE_DIR}/src/python/sicnu_python_runner.cpp
    )
    target_sources(rs_app_shell_widgets PRIVATE
        widgets/python_script_editor.cpp
        widgets/python_script_editor.h
    )
    # Phase 8: on the pre-split shell the define, the python include dirs
    # and the python link all reached EVERY shell TU. Keep exactly that on
    # every sub-target: SICNU_EMBED_PYTHON=1 guards five member declarations
    # in main_window.h (two macro values inside one static library = two
    # QgisDesktopWindow layouts, an ODR violation — RV-2 P1-1), and any TU
    # that includes a python header under the same ifdef needs the dirs.
    foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)
        target_compile_definitions(${_sub} PRIVATE SICNU_EMBED_PYTHON=1)
        target_include_directories(${_sub} PRIVATE
            ${CMAKE_SOURCE_DIR}/src/python
            ${CMAKE_SOURCE_DIR}/src/python/isolated
            ${CMAKE_SOURCE_DIR}/src/app/python
        )
        target_link_libraries(${_sub} PRIVATE Python::Python sicnu_python_isolated)
    endforeach()
endif()

# Phase 10A — Pixel-Based Classification. Link only when the static
# library was actually built (OpenCV ml component available).
if(TARGET qgis_app_classify)
    target_link_libraries(sicnu_geo_rs_shell PRIVATE qgis_app_classify)
    # Workbench 5.0 session adapter wraps the classification lab window.
    # Phase 8: the two TUs compile inside rs_app_shell_workbench (conditional
    # target_sources moved with the split).
    target_sources(rs_app_shell_workbench PRIVATE
        workbench/session_adapters.cpp
        workbench/interactive_session.cpp
    )
    # Phase 8: the classify link (its src/app/classification include dir)
    # and SICNU_HAS_CLASSIFY reached every shell TU before the split — the
    # zero-source parent can no longer carry them, so apply both to every
    # sub-target (RV-2 P0-1: the define must sit where the consumers compile).
    foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)
        target_link_libraries(${_sub} PRIVATE qgis_app_classify)
        target_compile_definitions(${_sub} PRIVATE SICNU_HAS_CLASSIFY=1)
    endforeach()
endif()

# Phase 10B — OBIA Classification. Link only when the static library
# was actually built (OpenCV ml component available).
if(TARGET qgis_app_obia)
    target_link_libraries(sicnu_geo_rs_shell PRIVATE qgis_app_obia)
    # Phase 8: the obia link (src/app/obia — main_window_view.cpp includes
    # rs_obia_main_window.h) and SICNU_HAS_OBIA reached every shell TU before
    # the split; losing the include dir was the first closing-build failure.
    foreach(_sub IN LISTS SICNU_RS_APP_SHELL_SUBTARGETS)
        target_link_libraries(${_sub} PRIVATE qgis_app_obia)
        target_compile_definitions(${_sub} PRIVATE SICNU_HAS_OBIA=1)
    endforeach()
endif()

set_target_properties(sicnu_geo_rs PROPERTIES
    AUTOUIC OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
    OUTPUT_NAME "sicnu_geo_rs"
)

# Split-drift guard: the executable is main.cpp + resources ONLY; every
# shell TU lives in sicnu_geo_rs_shell so the full-shell offscreen lifecycle
# test keeps linking the real shell through one library. A rebasing branch
# that appends target_sources(sicnu_geo_rs ...) would apply cleanly and
# silently bypass that test — fail the configure instead.
get_target_property(_sicnu_geo_rs_sources sicnu_geo_rs SOURCES)
foreach(_src ${_sicnu_geo_rs_sources})
    if(NOT _src MATCHES "(^|/)main\\.cpp$" AND NOT _src MATCHES "\\.qrc$")
        message(FATAL_ERROR
            "sicnu_geo_rs may contain only main.cpp and resource (.qrc) "
            "files, got '${_src}'. Shell translation units belong in "
            "sicnu_geo_rs_shell (see the split comment at the top of this "
            "file).")
    endif()
endforeach()
unset(_sicnu_geo_rs_sources)

install(TARGETS sicnu_geo_rs
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
)

if(IS_DIRECTORY ${CMAKE_SOURCE_DIR}/resources/fonts)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/resources/fonts
            DESTINATION share/sicnu_geo_rs/resources)
endif()
install(DIRECTORY ${SICNU_ICON_RESOURCE_DIR}/icons
        DESTINATION share/sicnu_geo_rs/resources)
install(FILES
        ${CMAKE_SOURCE_DIR}/resources/styles.qss
        ${CMAKE_SOURCE_DIR}/resources/styles-dark.qss
        DESTINATION share/sicnu_geo_rs/resources)
install(FILES ${SICNU_ICON_RESOURCE_DIR}/icons.qrc
        DESTINATION share/sicnu_geo_rs/resources)

# R31-T03 WP18: both locale manuals must ship with the installed data root.
# HelpViewerDialog resolves docs/USER_GUIDE*.md through AppPaths, which also
# checks <prefix>/share/sicnu_geo_rs/docs after a relocated install.
install(FILES
        ${CMAKE_SOURCE_DIR}/docs/USER_GUIDE.md
        ${CMAKE_SOURCE_DIR}/docs/USER_GUIDE.en.md
        DESTINATION share/sicnu_geo_rs/docs)

# Install QGIS reference data (symbology, projections)
# Source lives under refs/qgis/; install path stays qgis_ref for runtime compatibility.
if(EXISTS ${CMAKE_SOURCE_DIR}/refs/qgis/resources)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/refs/qgis/resources
            DESTINATION share/sicnu_geo_rs/qgis_ref
            PATTERN "*.db" EXCLUDE)
elseif(EXISTS ${CMAKE_SOURCE_DIR}/qgis_ref/resources)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/qgis_ref/resources
            DESTINATION share/sicnu_geo_rs/qgis_ref
            PATTERN "*.db" EXCLUDE)
endif()

# Install desktop file (only if packaging files exist)
if(EXISTS ${CMAKE_SOURCE_DIR}/packaging/sicnu_geo_rs.desktop)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/sicnu_geo_rs.desktop
            DESTINATION share/applications)
endif()

# Install app icon
if(EXISTS ${CMAKE_SOURCE_DIR}/packaging/sicnu_geo_rs.svg)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/sicnu_geo_rs.svg
            DESTINATION share/icons/hicolor/scalable/apps)
endif()

# Install data directory
if(EXISTS ${CMAKE_SOURCE_DIR}/data)
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/data
            DESTINATION share/sicnu_geo_rs)
endif()
