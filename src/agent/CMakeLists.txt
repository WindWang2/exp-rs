# src/agent/CMakeLists.txt
#
# Phase 2 headless/UI split (ADR D2):
#   * sicnu_agent_core (OBJECT, headless — ZERO Qt6::Widgets / qgis_gui / src/app)
#   * sicnu_agent_ui   (OBJECT, Qt GUI / qgis_gui / src/app host-coupled seams)
#   * sicnu_agent      (SHARED, composed from both OBJECT libraries for 100%
#                       backward compatibility with existing consumers)

# Bind runtime verification to the reviewed vendor recipe independently of the
# receipt shipped beside Node. This calculation reads only the small locks.
if(NOT Python_EXECUTABLE)
  find_package(Python REQUIRED COMPONENTS Interpreter)
endif()
# Pi vendor recipe binding: the digest + freshness list live in the Pi
# authority module (cmake/PiRecipe.cmake) — the vendor lock paths belong in
# one place (upstream renamed the pi lock to its versioned filename).
include("${CMAKE_SOURCE_DIR}/cmake/PiRecipe.cmake")
sicnu_pi_recipe_digest(_pi_recipe_digest)
set(SICNU_PI_RECIPE_DIGEST "${_pi_recipe_digest}" PARENT_SCOPE)

add_library(sicnu_agent_core OBJECT
  # TLS-terminating listener for the MCP HTTP bridge (tls-and-push track,
  # DECISIONS D-4): registered here because gate 8 keeps
  # src/app/CMakeLists.txt untouched; the symbol reaches sicnu_geo_rs and
  # the mcp_http tests through sicnu_agent (SHARED), which embeds this
  # object library and is linked by both.
  mcp_http_tls.cpp
  mcp_http_tls.h
  output_verifier.cpp
  output_verifier.h
  lab_data_pack.cpp
  lab_data_pack.h
  lab_grader_kernels.cpp
  lab_grader_kernels.h
  tools/classification_tool.cpp
  tools/agent_session_adapter.cpp
  tools/agent_session_adapter.h
  tools/classification_tool.h
  data_platform_tools.cpp
  data_platform_tools.h
  interaction_tool_registry.cpp
  interaction_tool_registry.h
  runtime/pi_process.cpp
  runtime/pi_process.h
  runtime/agent_conversation_runtime.h
  runtime/conversation_metrics.cpp
  runtime/conversation_metrics.h
  runtime/native_conversation_runtime.cpp
  runtime/native_conversation_runtime.h
  runtime/pi_conversation_runtime.cpp
  runtime/pi_conversation_runtime.h
  runtime/agent_tool_host.cpp
  runtime/agent_tool_host.h
  runtime/python_approval_snapshot.cpp
  runtime/python_approval_snapshot.h
  runtime/conversation_checkpoint_store.cpp
  runtime/conversation_checkpoint_store.h
  llm_config_manager.cpp
  llm_config_manager.h
  llm_streaming_client.cpp
  llm_streaming_client.h
  contracts/spatial_contracts.cpp
  contracts/spatial_contracts.h
  harness/band_facts.cpp
  harness/workflow_facts.cpp
  harness/grounding_probes.cpp
  harness/provenance_projection.cpp
  harness/workflow_explain.cpp
  harness/band_facts.h
  harness/workflow_facts.h
  harness/grounding_probes.h
  harness/provenance_projection.h
  harness/workflow_explain.h
  harness/workflow_ir.cpp
  harness/workflow_ir.h
  harness/workflow_analysis.cpp
  harness/workflow_analysis.h
  harness/workflow_repair.cpp
  harness/workflow_repair.h
  harness/workflow_planner.cpp
  harness/workflow_planner.h
  harness/context_checkpoint.cpp
  harness/context_checkpoint.h
  harness/tool_shortlist.cpp
  harness/tool_shortlist.h
  harness/capability_knowledge.cpp
  harness/capability_knowledge.h
  harness/repair_capability_source.cpp
  harness/repair_capability_source.h
  harness/curriculum_catalog.cpp
  harness/curriculum_catalog.h
  harness/curriculum_progress.cpp
  harness/curriculum_progress.h
  harness/curriculum_availability.cpp
  harness/curriculum_availability.h
  harness/curriculum_registry_probe.cpp
  harness/curriculum_registry_probe.h
  harness/capability_catalog.cpp
  harness/capability_catalog.h
  harness/capability_relations.cpp
  harness/capability_relations.h
  harness/capability_pages.cpp
  harness/capability_pages.h
  harness/capability_graph.cpp
  harness/evidence.cpp
  harness/capability_graph.h
  harness/context_ledger.cpp
  harness/context_ledger.h
  harness/harness_error.cpp
  harness/harness_error.h
  harness/harness_actions.cpp
  harness/harness_actions.h
  harness/run_loop.cpp
  harness/run_loop.h
  harness/tool_taxonomy.cpp
  harness/tool_taxonomy.h
  harness/tool_manifest.cpp
  harness/tool_manifest.h
  harness/harness_tools.cpp
  harness/harness_tools.h
  harness/entity_resolver.cpp
  harness/entity_resolver.h
  harness/grounding_tools.cpp
  harness/grounding_tools.h
  harness/intent_vocabulary.h
  harness/lab_intent.cpp
  harness/lab_intent.h
  harness/lab_spec.cpp
  harness/lab_spec.h
  harness/lab_glossary.cpp
  harness/lab_glossary.h
  harness/lab_diagnostics.cpp
  harness/lab_diagnostics.h
  harness/lab_copilot.cpp
  harness/lab_copilot.h
  harness/lab_tools.cpp
  harness/lab_tools.h
  harness/autonomy_tools.cpp
  harness/autonomy_tools.h
  harness/lab_injection_corpus.cpp
  harness/lab_injection_corpus.h
  harness/agent_plan.cpp
  harness/agent_plan.h
  harness/scientific_preflight.cpp
  harness/scientific_preflight.h
  harness/harness_verification.cpp
  harness/harness_verification.h
  harness/plan_tools.cpp
  harness/plan_tools.h
  harness/recipe_catalog.cpp
  harness/recipe_catalog.h
  harness/recipe_tools.cpp
  harness/recipe_tools.h
  harness/solution_tools.cpp
  harness/solution_tools.h
  tool_catalog/agent_tool.cpp
  tool_catalog/agent_tool.h
  tool_catalog/tool_provider.h
  tool_catalog/algorithm_tool_provider.cpp
  tool_catalog/algorithm_tool_provider.h
  tool_catalog/interaction_tool_provider.cpp
  tool_catalog/interaction_tool_provider.h
  tool_catalog/data_tool_provider.cpp
  tool_catalog/data_tool_provider.h
  tool_catalog/agent_tool_catalog.cpp
  tool_catalog/agent_tool_catalog.h
  tool_catalog/meta_protocol_tools.cpp
  tool_catalog/meta_protocol_tools.h
  tool_catalog/surface_registry.cpp
  tool_catalog/surface_registry.h
  tool_catalog/surface_progress.cpp
  tool_catalog/surface_progress.h
  tool_catalog/surface_redaction.cpp
  tool_catalog/surface_redaction.h
  mcp_resources.cpp
  mcp_resources.h
  spatial_tools/governance_tools.cpp
  spatial_tools/governance_tools.h
  spatial_tools/spatial_tool_registry.cpp
  spatial_tools/explain_step_tool.cpp
  ../app/workbench/mission_stage.cpp
  ../app/workbench/mission_projection.cpp
  ../app/workbench/mission_run_authority.cpp
  tools/geometric_tool.cpp
  spatial_tools/explain_step_tool.h
  spatial_tools/raster_inspect_tool.cpp
  spatial_tools/raster_inspect_tool.h
  spatial_tools/spectral_spatial_tools.cpp
  spatial_tools/spectral_spatial_tools.h
  spatial_tools/geometric_spatial_tool.cpp
  spatial_tools/geometric_spatial_tool.h
  spatial_tools/vector_inspect_tool.cpp
  spatial_tools/vector_inspect_tool.h
  spatial_tools/model_catalog_tool.cpp
  spatial_tools/temporal_collection_tools.cpp
  spatial_tools/temporal_workspace_tools.cpp
  spatial_tools/model_catalog_tool.h
  spatial_tools/spatial_tool_provider.cpp
  spatial_tools/spatial_tool_provider.h
  spatial_tools/sample_tools.cpp
  spatial_tools/sample_tools.h
  spatial_tools/result_assessment_tool.cpp
  spatial_tools/result_assessment_tool.h
  spatial_tools/io_tools.cpp
  spatial_tools/terrain_spatial_tools.cpp
  spatial_tools/terrain_spatial_tools.h
  spatial_tools/workflow_preflight_tool.cpp
  spatial_tools/workflow_preflight_tool.h
  cartography/cartography_tools.cpp
  cartography/cartography_tools.h
  cartography/chart_registry.cpp
  cartography/chart_registry.h
  cartography/composition.cpp
  cartography/composition.h
  cartography/design_tokens.cpp
  cartography/design_tokens.h
  cartography/export.cpp
  cartography/export.h
  cartography/export_manifest.cpp
  cartography/export_manifest.h
  cartography/produce.cpp
  cartography/produce.h
  cartography/quality.cpp
  cartography/quality.h
  cartography/registry.cpp
  cartography/registry.h
  cartography/solution_registry.cpp
  cartography/solution_registry.h
  cartography/style_compiler.cpp
  cartography/style_compiler.h
  cartography/style_spec.cpp
  cartography/style_spec.h
  cartography/typography.cpp
  cartography/typography.h
  symbology/symbology_tools.cpp
  symbology/symbology_tools.h
  commands/workspace_commands.cpp
  commands/workspace_commands.h
  mapspec/mapspec.cpp
  mapspec/mapspec.h
  mapspec/mapspec_compiler.cpp
  mapspec/mapspec_compiler.h
  mapspec/mapspec_conditions.cpp
  mapspec/mapspec_conditions.h
  mapspec/series_planner.cpp
  mapspec/series_planner.h
  layout_tools/layout_service.cpp
  layout_tools/layout_service.h
  layout_tools/layout_tools.cpp
  layout_tools/layout_tools.h
  layout_tools/layout_tool_provider.cpp
  layout_tools/layout_tool_provider.h
)

target_compile_definitions(sicnu_agent_core PRIVATE
  SICNU_PI_RECIPE_DIGEST="${_pi_recipe_digest}"
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

target_include_directories(sicnu_agent_core
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${JSONCPP_INCLUDE_DIRS}
)

# Headless compile-time usage requirements ONLY — no Qt6::Widgets, no qgis_gui,
# no sicnu_qgis_display, and no src/app include path.
target_link_libraries(sicnu_agent_core
  PUBLIC
    Qt6::Core
    Sicnu::Platform
    Qt6::Network
    Qt6::Xml
    qgis_core
    sicnu_data
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    Sicnu::dataset
    Sicnu::experiment
    Sicnu::suitability
    Sicnu::ScienceContext
    Sicnu::experiment_bridge
    sicnu_workflow
    Sicnu::help
    Sicnu::help_adapters
    sicnu_verify_adapters_gdal
    Sicnu::autonomy
    Sicnu::PlannerLive
    sicnu_agent_loop
    Sicnu::explain_adapters
    sicnu_preflight_state_adapter
    sicnu_repair_planner
    sicnu_lab_pack
    sicnu_agent_ops
    ${JSONCPP_LIBRARIES}
  PRIVATE
    Qt6::Concurrent
    sicnu_sdk
    sicnu_runtime
)

set_target_properties(sicnu_agent_core PROPERTIES
  AUTOMOC ON
  POSITION_INDEPENDENT_CODE ON
)

# Configure-time headless boundary guard for sicnu_agent_core.
get_target_property(SICNU_AGENT_CORE_DIRECT_LINKS sicnu_agent_core LINK_LIBRARIES)
foreach(SICNU_AGENT_CORE_FORBIDDEN_LINK Qt6::Widgets qgis_gui sicnu_qgis_display)
  if(SICNU_AGENT_CORE_FORBIDDEN_LINK IN_LIST SICNU_AGENT_CORE_DIRECT_LINKS)
    message(FATAL_ERROR
      "sicnu_agent_core must stay headless and must not depend on forbidden target ${SICNU_AGENT_CORE_FORBIDDEN_LINK}"
    )
  endif()
endforeach()

add_library(sicnu_agent_ui OBJECT
  workspace_snapshot.cpp
  workspace_snapshot.h
  workspace_state.cpp
  workspace_state.h
  view_control_service.cpp
  view_control_service.h
  raster_display_service.cpp
  raster_display_service.h
  agent_copilot_dock_widget.cpp
  agent_copilot_dock_widget.h
  llm_settings_dialog.cpp
  llm_settings_dialog.h
  widgets/output_preview_widget.cpp
  widgets/output_preview_widget.h
  widgets/results_panel_model.cpp
  widgets/results_panel_model.h
  widgets/results_panel_widget.cpp
  widgets/results_panel_widget.h
  widgets/conversation_list_widget.cpp
  widgets/conversation_list_widget.h
  widgets/download_center_widget.cpp
  widgets/download_center_widget.h
  widgets/lineage_graph_widget.cpp
  widgets/lineage_graph_widget.h
  spatial_tools/spatial_tool.cpp
  spatial_tools/mission_tools.cpp
  spatial_tools/spatial_tool.h
  spatial_tools/mission_tools.h
  spatial_tools/notifications_tool.cpp
  spatial_tools/notifications_tool.h
  spatial_tools/workspace_tools.cpp
  spatial_tools/workspace_tools.h
  spatial_tools/capability_tools.cpp
  spatial_tools/capability_tools.h
  cartography/cartography_operators.cpp
  cartography/cartography_operators.h
)

target_compile_definitions(sicnu_agent_ui PRIVATE
  SICNU_PI_RECIPE_DIGEST="${_pi_recipe_digest}"
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

target_include_directories(sicnu_agent_ui
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${JSONCPP_INCLUDE_DIRS}
  PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
)

target_link_libraries(sicnu_agent_ui
  PUBLIC
    Qt6::Core
    Sicnu::Platform
    Qt6::Network
    Qt6::Widgets
    Qt6::Xml
    qgis_core
    qgis_gui
    sicnu_data
    sicnu_qgis_display
    sicnu_processing
    sicnu_task_center
    sicnu_operators
    Sicnu::dataset
    Sicnu::experiment
    Sicnu::suitability
    Sicnu::ScienceContext
    Sicnu::experiment_bridge
    sicnu_workflow
    Sicnu::help
    Sicnu::help_adapters
    sicnu_verify_adapters_gdal
    Sicnu::autonomy
    Sicnu::PlannerLive
    sicnu_agent_loop
    Sicnu::explain_adapters
    sicnu_preflight_state_adapter
    sicnu_repair_planner
    sicnu_lab_pack
    sicnu_agent_ops
    ${JSONCPP_LIBRARIES}
  PRIVATE
    Qt6::Concurrent
    sicnu_sdk
    sicnu_runtime
)

set_target_properties(sicnu_agent_ui PROPERTIES
  AUTOMOC ON
  POSITION_INDEPENDENT_CODE ON
)

add_library(sicnu_agent SHARED
  $<TARGET_OBJECTS:sicnu_agent_core>
  $<TARGET_OBJECTS:sicnu_agent_ui>
)

target_compile_definitions(sicnu_agent PRIVATE SICNU_PI_RECIPE_DIGEST="${_pi_recipe_digest}")
target_link_libraries(sicnu_agent PRIVATE Qt6::Concurrent sicnu_sdk sicnu_runtime)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # PlannerLive also supplies these static leaves to consumers. Keep the
  # agent's copies local so ELF interposition cannot initialize or destroy
  # the same vocabulary tables from both the executable and the shared library.
  target_link_options(sicnu_agent PRIVATE
    "LINKER:--exclude-libs,$<TARGET_FILE_NAME:sicnu_contracts>:$<TARGET_FILE_NAME:sicnu_planner>")
endif()

target_link_libraries(sicnu_agent PUBLIC
  Qt6::Core
  # R6: harness sidecar writers route through the platform authority.
  Sicnu::Platform
  Qt6::Network
  Qt6::Widgets
  # mission_tools.h takes/returns QDomDocument across the MissionAuthority
  # interface — that type lives in Qt Xml, not Qt Core.
  Qt6::Xml
  qgis_core
  qgis_gui
  sicnu_data
  sicnu_qgis_display
  sicnu_processing
  sicnu_task_center
  sicnu_operators
  Sicnu::dataset
  Sicnu::experiment
  Sicnu::suitability
  Sicnu::ScienceContext
  Sicnu::experiment_bridge
  sicnu_workflow
  Sicnu::help
  Sicnu::help_adapters
  # R21-E (#1601): the ADR 0172 authority (via its adapter-side composer)
  # reaches the teaching grade report — additive evidence, the verifier leaf
  # itself gains no downstream link.
  sicnu_verify_adapters_gdal
  # RS14-12: teaching autonomy policy leaf (Qt-free); hosts the L0..L5
  # decision engine the lab copilot and the plan executor gate on.
  Sicnu::autonomy
  # R28-T03: the production session seam planner (agent_session_adapter)
  # plans over the live capability mirror — the same Qt-free leaf the
  # planner tests link (planner + preflight mirror read path).
  Sicnu::PlannerLive
  # agent_session_adapter (tools/) implements the agent_loop seams and its
  # public header exposes agent_loop types, hence PUBLIC: without this link
  # every consumer of libsicnu_agent.so failed to link on the undefined
  # VerificationReport::aggregate (the #1335 link-graph repair; three
  # parallel-track copies of this one entry were converged here by the R5
  # core/platform track now that #1335 has landed).
  # WHOLE_ARCHIVE lives on THIS edge (R6 master-unblock): CMake >= 3.24
  # refuses the same link item arriving with two different link features,
  # and tests/CMakeLists.txt's sicnu_add_test used to add a second
  # WHOLE_ARCHIVE occurrence next to this plain one. One edge, one feature.
  $<LINK_LIBRARY:WHOLE_ARCHIVE,sicnu_agent_loop>
  # RS14-15 Explainable Workflow: explain core + live adapters (registry
  # knowledge, workflow projection) behind the explain:step tool surface.
  Sicnu::explain_adapters
  # Track 04 preflight live integration: the preflight:check data-platform
  # tool resolves facts through the passport adapter (which transitively
  # links sicnu_preflight + sicnu_scientific_state) and capabilities through
  # the harness CapabilityKnowledge — the engine stays the only evaluator.
  sicnu_preflight_state_adapter
  # repair_capability_source adapts the live knowledge to the repair
  # planner's provider seam (Qt-free leaf).
  sicnu_repair_planner
  # sicnu.lab-pack/1: lab_data_pack is a Qt façade over the Qt-free shared
  # leaf — the ONE parser/validator shared with sicnu::teaching_admin.
  sicnu_lab_pack
  # mcp_server.h routes agent:ops through OpsDriver — the OpsDriver::apply
  # seam rides the same sicnu_agent_loop/agent_ops link edge above.
  sicnu_agent_ops
  ${JSONCPP_LIBRARIES}
)

target_include_directories(sicnu_agent
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${JSONCPP_INCLUDE_DIRS}
  PRIVATE
    ${CMAKE_SOURCE_DIR}/src/app
)

set_target_properties(sicnu_agent PROPERTIES
  AUTOMOC ON
  WINDOWS_EXPORT_ALL_SYMBOLS ON
)

# Harness 4.0: recipe catalog source-tree fallback (same policy as ModelCatalog).
target_compile_definitions(sicnu_agent PRIVATE
  SICNU_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

install(TARGETS sicnu_agent
  RUNTIME DESTINATION ${QGIS_BIN_DIR}
  LIBRARY DESTINATION ${QGIS_LIB_DIR}
  ARCHIVE DESTINATION ${QGIS_LIB_DIR})
