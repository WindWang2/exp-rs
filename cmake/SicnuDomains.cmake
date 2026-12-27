# SicnuDomains.cmake — First-class functional-domain aggregate build targets.
#
# Provides `domain_<name>` custom targets aligned with the 8 functional domains
# (Foundation, Display, RasterBase, VectorBase, Preprocess, Classification,
# SpatialAnalysis, Extension) plus `domain_agent_headless` and
# `domain_headless_all` so developers can compile a single functional slice with
# `cmake --build <dir> --target domain_*`.
#
# Phase 6: wires Phase 4, Phase 5, and Phase 6 functional-domain OBJECT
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
    qgis_gui
    sicnu_help_core
    sicnu_help_diagnostics
    sicnu_help_providers
    sicnu_help_presenters
    sicnu_help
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
  )

  message(STATUS "SicnuDomains: registered 10 functional-domain aggregate targets (domain_foundation .. domain_headless_all)")
endfunction()
