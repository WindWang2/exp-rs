# SicnuDomains.cmake — First-class functional-domain aggregate build targets.
#
# Provides `domain_<name>` custom targets aligned with the 8 functional domains
# (Foundation, Display, RasterBase, VectorBase, Preprocess, Classification,
# SpatialAnalysis, Extension) plus `domain_gui_all`, `domain_agent_headless`,
# and `domain_headless_all` so developers can compile a single functional slice
# with `cmake --build <dir> --target domain_*`.
#
# Phase 7: wires Phase 7 Display (rs_gui_*) and remaining Core/CLI OBJECT
# sub-targets alongside their aggregate libraries.

function(_sicnu_add_domain_target domain_name)
  set(_deps "")
  foreach(_t IN LISTS ARGN)
    if(TARGET "${_t}")
      list(APPEND _deps "${_t}")
    endif()
  endforeach()
  if(TARGET "domain_${domain_name}")
    return()
  endif()
  add_custom_target(domain_${domain_name} DEPENDS ${_deps})
endfunction()

function(sicnu_register_domain_targets)
  _sicnu_add_domain_target(foundation
    sicnu_platform
    sicnu_runtime
    sicnu_domain_assembly
    sicnu_app_component_bootstrap
    sicnu_contracts_scanners
    sicnu_contracts_graph
    sicnu_contracts_analysis
    sicnu_contracts
    rs_geospatial_foundation
    rs_geospatial_cloud_fabric
    rs_geospatial_multidim_doctor
    sicnu_geospatial
    sicnu_data_core
    sicnu_data_governance
    sicnu_data
    sicnu_verification_core
    sicnu_verification_checks
    sicnu_verification_packs
    sicnu_verification_legacy_engine
    sicnu_verification
    sicnu_verify_adapters_io
    sicnu_verify_adapters_views
    sicnu_verify_adapters
    sicnu_verify_adapters_gdal_probe
    sicnu_verify_adapters_gdal
    sicnu_faultlab_core
    sicnu_faultlab_transforms
    sicnu_faultlab_runner
    sicnu_faultlab
    sicnu_preflight_model
    sicnu_preflight_rules
    sicnu_preflight_engine
    sicnu_preflight
  )

  _sicnu_add_domain_target(display
    sicnu_qgis_display
    rs_gui_canvas_maptools
    rs_gui_layertree_browser
    rs_gui_symbology_styling
    rs_gui_attributetable_forms
    rs_gui_layout_elevation
    rs_gui_processing_modeler
    rs_gui_raster_vector_dialogs
    rs_gui_core_widgets
    qgis_gui
    sicnu_help_core
    sicnu_help_diagnostics
    sicnu_help_providers
    sicnu_help_presenters
    sicnu_help
  )

  # Dedicated Display GUI slice across all 8 rs_gui_* sub-targets + qgis_gui.
  _sicnu_add_domain_target(gui_all
    rs_gui_canvas_maptools
    rs_gui_layertree_browser
    rs_gui_symbology_styling
    rs_gui_attributetable_forms
    rs_gui_layout_elevation
    rs_gui_processing_modeler
    rs_gui_raster_vector_dialogs
    rs_gui_core_widgets
    qgis_gui
  )

  _sicnu_add_domain_target(raster_base
    rs_data_raster_providers
    sicnu_data_core
    rs_geospatial_foundation
    rs_geospatial_raster_io
    rs_geospatial_cloud_fabric
    sicnu_geospatial
    sicnu_operators_core
    rs_operators_framework
    rs_operators_io_gdal
    sicnu_operators
  )

  _sicnu_add_domain_target(vector_base
    rs_data_vector_remote_providers
    rs_geospatial_foundation
    rs_geospatial_vector_io
    sicnu_geospatial
    rs_operators_io_gdal
  )

  _sicnu_add_domain_target(preprocess
    rs_analysis_georef
    rs_georef_core
    rs_georef_canvas_tools
    rs_georef_ui
    qgis_app_georef
    rs_operators_preprocess
    rs_operators_sar
    sicnu_spectral_analysis
  )

  _sicnu_add_domain_target(classification
    rs_analysis_classification
    rs_analysis_segmentation
    rs_operators_classification
    rs_operators_model_runtime
    rs_classify_workflow
    rs_classify_roi_tools
    rs_classify_ui
    qgis_app_classify
    sicnu_dataset
  )

  _sicnu_add_domain_target(spatial_analysis
    rs_operators_spectral_spatial
    rs_operators_temporal_change
    sicnu_suitability
    sicnu_workflow
    sicnu_science_context_core
    sicnu_science_context_routing
    sicnu_science_context_assets
    sicnu_science_context_projections
    sicnu_science_context
    sicnu_planner_model
    sicnu_planner_engine
    sicnu_planner_projections
    sicnu_planner
    sicnu_recipes_model
    sicnu_recipes_compiler
    sicnu_recipes_registry
    sicnu_recipes
    sicnu_study_core
    sicnu_study_export
    sicnu_study
  )

  _sicnu_add_domain_target(extension
    sicnu_agent_core
    sicnu_agent_ui
    sicnu_agent
    sicnu_experiment_core
    sicnu_experiment_store
    sicnu_experiment_replay
    sicnu_experiment_benchmark
    sicnu_experiment
    sicnu_experiment_studio_core
    sicnu_experiment_studio_projections
    sicnu_experiment_studio_session
    sicnu_experiment_studio
    sicnu_explain_core
    sicnu_explain_render
    sicnu_explain
    sicnu_teaching_admin_authoring
    sicnu_teaching_admin_rubric_packs
    sicnu_teaching_admin_adapters
    sicnu_teaching_admin_assessment
    sicnu_teaching_admin
    sicnu_agentbench_schema
    sicnu_agentbench_eval
    sicnu_agentbench_reporting
    sicnu_agentbench
    sicnu_repair_planner_model
    sicnu_repair_planner_engine
    sicnu_repair_planner_projections
    sicnu_repair_planner
    sicnu_grader_model
    sicnu_grader_engine
    sicnu_grader_io
    sicnu_grader
    sicnu_autonomy_model
    sicnu_autonomy_engine
    sicnu_autonomy_observability
    sicnu_autonomy
    sicnu_cli_core
    sicnu_cli_commands
    sicnu_cli_io
  )

  # Headless agent slice: compiles sicnu_agent_core without qgis_gui/Qt6::Widgets.
  _sicnu_add_domain_target(agent_headless
    sicnu_agent_core
    sicnu_agent_loop
    sicnu_agent_ops
  )

  # Pure headless slice across all domains (ZERO Qt6::Widgets / qgis_gui / qgis_core).
  _sicnu_add_domain_target(headless_all
    sicnu_platform
    sicnu_runtime
    sicnu_domain_assembly
    sicnu_app_component_bootstrap
    rs_geospatial_foundation
    rs_geospatial_raster_io
    rs_geospatial_vector_io
    rs_geospatial_cloud_fabric
    rs_geospatial_multidim_doctor
    sicnu_geospatial
    sicnu_operators_core
    rs_operators_framework
    rs_operators_io_gdal
    rs_operators_preprocess
    rs_operators_spectral_spatial
    rs_operators_sar
    rs_operators_temporal_change
    rs_operators_classification
    rs_operators_model_runtime
    sicnu_study_core
    sicnu_study_export
    sicnu_study
    sicnu_explain_core
    sicnu_explain_render
    sicnu_explain
    sicnu_exp_debugger_snapshots
    sicnu_exp_debugger_analysis
    sicnu_exp_debugger_projections
    sicnu_experiment_debugger
    sicnu_verify_adapters_io
    sicnu_verify_adapters_views
    sicnu_verify_adapters
    sicnu_verify_adapters_gdal_probe
    sicnu_verify_adapters_gdal
  )

  # Phase 8: processing framework slice — all 10 rs_processing_* OBJECT
  # sub-targets plus the aggregate libraries. sicnu_processing links
  # qgis_core PUBLIC, so these stay OUT of domain_headless_all (guarded by
  # the check_phase7 gate).
  _sicnu_add_domain_target(processing
    rs_processing_framework
    rs_processing_algorithms
    rs_processing_algorithms_sar
    rs_processing_algorithms_temporal
    rs_processing_algorithms_registration
    rs_processing_gdal
    rs_processing_providers_gdal
    rs_processing_providers_otb
    rs_processing_providers_qgis
    rs_processing_providers_cli
    sicnu_processing
    sicnu_run_history_core
    sicnu_task_center
  )

  # Phase 8: desktop-shell slice — all 11 rs_app_shell_* OBJECT sub-targets
  # plus the aggregate shell library (the executable links it PRIVATE; the
  # full-shell offscreen lifecycle test consumes the same archive).
  _sicnu_add_domain_target(app_shell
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
    sicnu_geo_rs_shell
  )

  message(STATUS "SicnuDomains: registered 13 functional-domain aggregate targets (domain_foundation .. domain_headless_all, domain_processing, domain_app_shell)")
endfunction()
