# SicnuDomains.cmake — First-class functional-domain aggregate build targets.
#
# Provides `domain_<name>` custom targets aligned with the 8 functional domains
# (Foundation, Display, RasterBase, VectorBase, Preprocess, Classification,
# SpatialAnalysis, Extension) plus `domain_agent_headless` so developers can
# compile a single functional slice with `cmake --build <dir> --target domain_*`.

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
    sicnu_contracts
    sicnu_geospatial
    sicnu_data_core
    sicnu_data_governance
    sicnu_data
  )

  _sicnu_add_domain_target(display
    sicnu_qgis_display
    qgis_gui
  )

  _sicnu_add_domain_target(raster_base
    rs_data_raster_providers
    sicnu_data_core
    sicnu_geospatial
    sicnu_operators
  )

  _sicnu_add_domain_target(vector_base
    rs_data_vector_remote_providers
    sicnu_geospatial
  )

  _sicnu_add_domain_target(preprocess
    rs_analysis_georef
    sicnu_spectral_analysis
  )

  _sicnu_add_domain_target(classification
    rs_analysis_classification
    rs_analysis_segmentation
    sicnu_dataset
  )

  _sicnu_add_domain_target(spatial_analysis
    sicnu_suitability
    sicnu_workflow
    sicnu_science_context
  )

  _sicnu_add_domain_target(extension
    sicnu_agent_core
    sicnu_agent_ui
    sicnu_agent
  )

  # Headless agent slice: compiles sicnu_agent_core without qgis_gui/Qt6::Widgets.
  _sicnu_add_domain_target(agent_headless
    sicnu_agent_core
    sicnu_agent_loop
    sicnu_agent_ops
  )

  message(STATUS "SicnuDomains: registered 9 functional-domain aggregate targets (domain_foundation .. domain_agent_headless)")
endfunction()
