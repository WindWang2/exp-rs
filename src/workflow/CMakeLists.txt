# SICNU GEO RS — Workflow engine.
#
# Two registered targets (plus Phase 3 OBJECT sub-targets for fast domain builds):
#  - sicnu_workflow (SHARED): composed from
#      * sicnu_workflow_core_obj (8 TUs: definitions, gates, sessions, run/checkpoint, ArtifactGC)
#      * sicnu_workflow_ir2_obj  (11 TUs: Workflow IR 2.0 designer, DAG analyzer, repair, optimizer)
#  - sicnu_workflow_runtime (STATIC): WorkflowRuntime + built-in workflow
#    registrations. These reference ExecutionPlane (sicnu_task_center) and
#    OutputVerifier (sicnu_agent) and deliberately keep the historical
#    static-deferral contract: symbols resolve at final link time in the
#    executables/tests, which link those libs directly.
set(SICNU_WORKFLOW_CORE_BASE_SOURCES
  artifact_gc.cpp
  workflow_definition.cpp
  workflow_gate.cpp
  workflow_session.cpp
  placeholder_grammar.cpp
  workflow_run.cpp
  workflow_checkpoint.cpp
  workflow_run_lock.cpp
)

set(SICNU_WORKFLOW_IR2_SOURCES
  # D17 (ADR 0162): Workflow IR 2.0 designer layer (Qt Core value types;
  # no new link deps). DAG analyzer / contract repair / optimizer /
  # coordinator (A..E).
  workflow_ir_v2.cpp
  workflow_composer.cpp
  workflow_dag_analyzer.cpp
  workflow_provenance.cpp
  contract_checker.cpp
  workflow_repair_engine.cpp
  plan_optimizer.cpp
  workflow_cost_estimator.cpp
  pipeline_run_coordinator.cpp
  ir2_port_param_mapping.cpp
  ir2_registry_node_executor.cpp
)

set(SICNU_WORKFLOW_RUNTIME_SOURCES
  workflow_runtime.cpp
  builtin_definitions.cpp
)

add_library(sicnu_workflow_core_obj OBJECT ${SICNU_WORKFLOW_CORE_BASE_SOURCES})
add_library(sicnu_workflow_ir2_obj OBJECT ${SICNU_WORKFLOW_IR2_SOURCES})

# D17: pipeline_run_coordinator.h carries Q_OBJECT — moc the IR2 sub-target.
set_target_properties(sicnu_workflow_ir2_obj PROPERTIES AUTOMOC ON)

foreach(_wf_obj sicnu_workflow_core_obj sicnu_workflow_ir2_obj)
  target_include_directories(${_wf_obj} PUBLIC
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/processing
    ${CMAKE_CURRENT_SOURCE_DIR}
  )
  target_link_libraries(${_wf_obj} PUBLIC Sicnu::Platform sicnu_runtime)
  if(TARGET jsoncpp)
    target_link_libraries(${_wf_obj} PUBLIC jsoncpp)
  elseif(JSONCPP_LIBRARIES)
    target_include_directories(${_wf_obj} PUBLIC ${JSONCPP_INCLUDE_DIRS})
    target_link_libraries(${_wf_obj} PUBLIC ${JSONCPP_LIBRARIES})
  else()
    target_link_libraries(${_wf_obj} PUBLIC jsoncpp)
  endif()
  if(TARGET sicnu_operators)
    target_link_libraries(${_wf_obj} PUBLIC sicnu_operators)
  endif()
  target_link_libraries(${_wf_obj} PRIVATE sicnu_data)
  set_target_properties(${_wf_obj} PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
  )
endforeach()

add_library(sicnu_workflow SHARED
  $<TARGET_OBJECTS:sicnu_workflow_core_obj>
  $<TARGET_OBJECTS:sicnu_workflow_ir2_obj>
)
# R6: checkpoint writes route through the platform durable-sidecar authority.
# The link edge lives HERE (sicnu_workflow compiles workflow_checkpoint.cpp);
# putting it on sicnu_workflow_runtime left the shared library resolving the
# symbols only transitively.
target_link_libraries(sicnu_workflow PUBLIC Sicnu::Platform)
add_library(sicnu_workflow_runtime STATIC ${SICNU_WORKFLOW_RUNTIME_SOURCES})
target_link_libraries(sicnu_workflow_runtime PUBLIC sicnu_workflow)
# D17: keep AUTOMOC on sicnu_workflow as well for backward compatibility.
set_target_properties(sicnu_workflow PROPERTIES AUTOMOC ON)
target_include_directories(sicnu_workflow PUBLIC
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR}/src/processing
  ${CMAKE_CURRENT_SOURCE_DIR}
)
set_target_properties(sicnu_workflow PROPERTIES
  WINDOWS_EXPORT_ALL_SYMBOLS ON
)
install(TARGETS sicnu_workflow
  RUNTIME DESTINATION ${QGIS_BIN_DIR}
  LIBRARY DESTINATION ${QGIS_LIB_SUBDIR}
  ARCHIVE DESTINATION ${QGIS_LIB_DIR}
)
# Link jsoncpp the same way sicnu_operators does in this repo
if(TARGET jsoncpp)
  target_link_libraries(sicnu_workflow PUBLIC jsoncpp)
elseif(JSONCPP_LIBRARIES)
  target_include_directories(sicnu_workflow PUBLIC ${JSONCPP_INCLUDE_DIRS})
  target_link_libraries(sicnu_workflow PUBLIC ${JSONCPP_LIBRARIES})
else()
  target_link_libraries(sicnu_workflow PUBLIC jsoncpp)
endif()

# Runner executes RSOperators; operators pull Qt6::Core (OK — no Widgets in headers).
if(TARGET sicnu_operators)
  target_link_libraries(sicnu_workflow PUBLIC sicnu_operators)
endif()

# Fault-injection probes (Verification 7.0) resolve in sicnu_runtime (Qt-free
# leaf); sicnu_runtime itself never links back into workflow — no cycle.
target_link_libraries(sicnu_workflow PUBLIC sicnu_runtime)

# #1387 digest-authority convergence: plan_optimizer.cpp's lineage signatures
# canonicalize node parameters through the ONE canonical serializer in
# sicnu_data. PRIVATE: no workflow header exposes the data layer. No cycle —
# sicnu_data links only leaves (Qt6::Core, GDAL, sicnu_runtime,
# sicnu_geospatial, jsoncpp).
target_link_libraries(sicnu_workflow PRIVATE sicnu_data)

# Deliberately NO link from sicnu_workflow itself to task_center/processing/
# agent: task_center PUBLIC-links sicnu_workflow, so adding the reverse edge
# would form a cycle. workflow_runtime.cpp's ExecutionPlane/OutputVerifier
# references stay unresolved in that archive and are resolved at final link
# time; the PUBLIC provider links below propagate the resolving libraries to
# every executable that uses the runtime (the "final executables link those
# libs directly" contract, encoded once instead of per-consumer). Static ->
# static propagation only puts archive/library paths on exe link lines:
# nothing is embedded into a shared library (no state duplication), and
# task_center never references sicnu_workflow_runtime, so the graph stays
# acyclic.
if(TARGET sicnu_task_center)
  target_link_libraries(sicnu_workflow_runtime PUBLIC sicnu_task_center sicnu_processing)
endif()
if(TARGET sicnu_agent)
  target_link_libraries(sicnu_workflow_runtime PUBLIC sicnu_agent)
endif()

set_target_properties(sicnu_workflow PROPERTIES
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON
  WINDOWS_EXPORT_ALL_SYMBOLS ON
)
