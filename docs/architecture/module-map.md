# Module map — SICNU GEO RS

The module partition is declared in [`cmake/modules.json`](../../cmake/modules.json) — the single
machine-readable truth shared by CMake (`cmake/SicnuModules.cmake`, configure-time validation and
the `module_<name>` aggregate targets), [`scripts/dev/modules.py`](../../scripts/dev/modules.py)
(`check`/`list`/`show`/`closure`/`graph`) and [`scripts/dev/build_module.py`](../../scripts/dev/build_module.py).

This file is generated from the registry — do not edit the tables by hand; regenerate with
`python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md`
after changing `cmake/modules.json`.

## Rules

- A **module** owns a set of CMake library targets under `src/` (one directory or a small group of
  related directories). `exprs_sdk` (INTERFACE) and the dlopen plugins (`layer_tree_plugin`,
  `processing_plugin`) are listed in `excluded_targets` with a reason.
- **Layers**: a module may only depend on modules in the **same or a lower layer**; the module
  dependency graph must be **acyclic**. Both are enforced at configure time by
  `cmake/SicnuModules.cmake` (configure fails on drift) and by `scripts/dev/modules.py check`.
- **Link edges**: every `target_link_libraries` edge between two modules must be a declared
  `depends_on` edge of the linking module; the configure step writes the actual edges to
  `<build>/sicnu-module-graph.json` and validates them.
- **Includes**: `scripts/dev/modules.py includes` reports cross-module `#include` edges whose
  target module is not in the including module's declared `depends_on` closure (burn-down report,
  not a configure gate). Header-only includes such as `platform/jsonio.h` are declared in
  `depends_on` without adding a link edge.

## Building a module

```bash
cmake --preset linux-dev                                # configure once
python3 scripts/dev/build_module.py platform            # one module's targets only
python3 scripts/dev/build_module.py processing --with-deps   # + declared depends_on closure
python3 scripts/dev/build_module.py --list              # all modules
cmake --build --preset linux-dev --target module_engine # aggregate CMake target per module
python3 scripts/dev/modules.py check                    # validate registry vs build graph
python3 scripts/dev/modules.py closure engine           # dependency-first closure
```

Each module also has an aggregate CMake target `module_<name>` (e.g. `module_processing`);
`cmake --build --preset linux-dev --target module_<name>` builds exactly the targets the module owns
(CMake resolves their dependencies).

## Layers

| Rank | Layer | Modules |
| ---: | --- | --- |
| 0 | **platform** | contracts, faultlab, geospatial, grader, operators_core, platform, qgis_core, qgis_native, recipes, repair_planner, ui |
| 1 | **foundation** | data, lab, lab_pack, qgis_gui, runtime, sdk, verification |
| 2 | **engine** | analysis, dataset, operators, planner, preflight, processing, scientific_state, suitability, teaching_admin |
| 3 | **services** | app_help, display, experiment, explain, help, jobs, python, science_context, study, task_center, workflow |
| 4 | **application** | agent, app_agent_ops, cli, core_bridge, experiment_studio, plugins, session, teaching, workflow_runtime |
| 5 | **shell** | app_classify, app_georef, app_obia, app_shell |

## Modules

| Module | Layer | Directory | Targets | Depends on | Description |
| --- | ---: | --- | --- | --- | --- |
| `contracts` | 0 | `src/contracts` | `sicnu_contracts`, `sicnu_contracts_scanners`, `sicnu_contracts_graph`, `sicnu_contracts_analysis` | `platform` | Contract inventory: versioned contract descriptors + snapshot generator support. |
| `faultlab` | 0 | `src/faultlab` | `sicnu_faultlab`, `sicnu_faultlab_core`, `sicnu_faultlab_transforms`, `sicnu_faultlab_runner` | `platform` | Fault lab: deterministic fault injection harness. |
| `geospatial` | 0 | `src/geospatial` | `sicnu_geospatial`, `rs_geospatial_foundation`, `rs_geospatial_raster_io`, `rs_geospatial_vector_io`, `rs_geospatial_cloud_fabric`, `rs_geospatial_multidim_doctor` | `platform` | Qt-free geospatial I/O foundation: canonical metadata, CRS policy, reader/writer contracts, certified formats, remote fetch + range cache. |
| `grader` | 0 | `src/grader` | `sicnu_grader`, `sicnu_grader_model`, `sicnu_grader_engine`, `sicnu_grader_io` | `platform` | Process-aware experiment grader (Qt-free leaf). |
| `operators_core` | 0 | `src/operators` | `sicnu_operators_core` | — | RSOperator framework core: operator base, JSON params, model catalog (the leaf operators and processing both consume). |
| `platform` | 0 | `src/platform` | `sicnu_platform`, `sicnu_digest` | — | Durable sidecar/atomic-fs leaf (Qt-free): the single sidecar write authority. |
| `qgis_core` | 0 | `src/core` | `qgis_core` | — | QGIS core (vendored upstream): core classes, providers/wms, geometry, expression, layout, providers. |
| `qgis_native` | 0 | `src/native` | `qgis_native` | — | QGIS native platform integration (vendored upstream). |
| `recipes` | 0 | `src/recipes` | `sicnu_recipes`, `sicnu_recipes_model`, `sicnu_recipes_compiler`, `sicnu_recipes_registry` | `platform` | Scientific recipe compiler: LabSpec -> versioned ScientificRecipe. |
| `repair_planner` | 0 | `src/repair_planner` | `sicnu_repair_planner`, `sicnu_repair_planner_model`, `sicnu_repair_planner_engine`, `sicnu_repair_planner_projections` | `platform` | Scientific repair planner: explicit, auditable repair candidate plans. |
| `ui` | 0 | `src/app` | `sicnu_ui_language` | — | UI language/translation strings. |
| `data` | 1 | `src/data` | `sicnu_data`, `sicnu_data_core`, `sicnu_data_governance`, `rs_data_raster_providers`, `rs_data_vector_remote_providers` | `geospatial`, `platform`, `runtime` | Data Manager: Data Asset identity, revision, leases, relocation, GDAL/OGR source providers. |
| `lab` | 1 | `src/lab` | `sicnu_lab_runtime` | `platform` | Lab runtime. |
| `lab_pack` | 1 | `src/lab_pack` | `sicnu_lab_pack` | `grader`, `platform` | sicnu.lab-pack/1 data pack contract parser/validator (Qt-free leaf). |
| `qgis_gui` | 1 | `src/gui` | `qgis_gui`, `rs_gui_canvas_maptools`, `rs_gui_layertree_browser`, `rs_gui_symbology_styling`, `rs_gui_attributetable_forms`, `rs_gui_layout_elevation`, `rs_gui_processing_modeler`, `rs_gui_raster_vector_dialogs`, `rs_gui_core_widgets` | `qgis_core`, `qgis_native` | QGIS GUI library (vendored upstream): map canvas, map tools, layer tree, dialogs. |
| `runtime` | 1 | `src/runtime` | `sicnu_runtime` | `platform` | Execution runtime: chunked tile pipeline, GPU plane, telemetry/fault registry, worker protocol. |
| `sdk` | 1 | `src/sdk` | `sicnu_sdk` | `platform` | Headless/plugin SDK: plugin discovery/loader/registry, external process, IPC framing, workflow schema/builder. |
| `verification` | 1 | `src/verification` | `sicnu_verify_adapters`, `sicnu_verify_adapters_gdal`, `sicnu_verification`, `sicnu_verification_core`, `sicnu_verification_checks`, `sicnu_verification_packs`, `sicnu_verification_legacy_engine`, `sicnu_verify_adapters_io`, `sicnu_verify_adapters_views`, `sicnu_verify_adapters_gdal_probe` | `contracts`, `geospatial`, `platform` | Unified Scientific Verifier (ADR 0172): verifier, verify adapters (+ gdal), result lattice. |
| `analysis` | 2 | `src/analysis` | `qgis_analysis`, `sicnu_spectral_analysis`, `rs_analysis_georef`, `rs_analysis_classification`, `rs_analysis_segmentation` | `data`, `geospatial`, `platform`, `processing`, `qgis_core` | QGIS analysis (vendored) + spectral analysis library. |
| `dataset` | 2 | `src/dataset` | `sicnu_dataset`, `sicnu_dataset_core`, `sicnu_dataset_store`, `sicnu_dataset_qa` | `data`, `runtime` | Dataset foundation: SQLite store for datasets/versions/samples/splits, label schemas, fingerprints, leakage/fold audits. |
| `operators` | 2 | `src/operators` | `sicnu_operators`, `rs_operators_framework`, `rs_operators_io_gdal`, `rs_operators_preprocess`, `rs_operators_spectral_spatial`, `rs_operators_sar`, `rs_operators_temporal_change`, `rs_operators_classification`, `rs_operators_model_runtime` | `analysis`, `data`, `geospatial`, `operators_core`, `processing`, `runtime`, `sdk` | RSOperator families (rs:, gdal:, otb:, opencv:) + operator runtime providers. |
| `planner` | 2 | `src/planner` | `sicnu_planner`, `sicnu_planner_live`, `sicnu_planner_model`, `sicnu_planner_engine`, `sicnu_planner_projections` | `contracts`, `platform`, `preflight` | Planner: plan proposals/validation (+ live planner). |
| `preflight` | 2 | `src/preflight` | `sicnu_preflight`, `sicnu_preflight_state_adapter`, `sicnu_preflight_model`, `sicnu_preflight_rules`, `sicnu_preflight_engine` | `data`, `platform`, `scientific_state` | Scientific preflight engine: typed findings + versioned PreflightReport (+ state adapter). |
| `processing` | 2 | `src/processing` | `sicnu_processing`, `rs_processing_framework`, `rs_processing_algorithms`, `rs_processing_algorithms_sar`, `rs_processing_algorithms_temporal`, `rs_processing_algorithms_registration`, `rs_processing_gdal`, `rs_processing_providers_gdal`, `rs_processing_providers_otb`, `rs_processing_providers_qgis`, `rs_processing_providers_cli`, `sicnu_run_history_core`, `sicnu_temporal_timeline` | `data`, `geospatial`, `operators_core`, `platform`, `qgis_core`, `runtime`, `sdk` | Processing framework: algorithms, GDAL/OTB/CLI wrappers, registry, run history core, temporal timeline. |
| `scientific_state` | 2 | `src/scientific_state` | `sicnu_scientific_state`, `sicnu_scientific_state_gdal`, `sicnu_scientific_state_catalog` | `data` | Scientific state store (+ gdal, catalog). |
| `suitability` | 2 | `src/suitability` | `sicnu_suitability`, `sicnu_suitability_core`, `sicnu_suitability_criteria`, `sicnu_suitability_adapters` | `data`, `dataset` | Scene/dataset suitability assessor. |
| `teaching_admin` | 2 | `src/teaching_admin` | `sicnu_teaching_admin`, `sicnu_teaching_admin_authoring`, `sicnu_teaching_admin_rubric_packs`, `sicnu_teaching_admin_adapters`, `sicnu_teaching_admin_assessment` | `data`, `geospatial`, `grader`, `lab_pack`, `platform` | Teacher authoring & assessment console: batch assessment, rubric weights, grader CLI. |
| `app_help` | 3 | `src/app/help` | `sicnu_help_gui` | `help` | Help GUI layer. |
| `display` | 3 | `src/app` | `sicnu_qgis_display`, `sicnu_notification_core` | `data`, `geospatial`, `processing`, `qgis_core`, `qgis_gui`, `runtime`, `task_center` | Display Manager + notification core: display views, display layers, notifications. |
| `experiment` | 3 | `src/experiment` | `sicnu_experiment`, `sicnu_experiment_capsule`, `sicnu_experiment_bridge`, `sicnu_experiment_debugger`, `sicnu_experiment_core`, `sicnu_experiment_store`, `sicnu_experiment_replay`, `sicnu_experiment_benchmark`, `sicnu_exp_debugger_snapshots`, `sicnu_exp_debugger_analysis`, `sicnu_exp_debugger_projections` | `dataset`, `platform`, `runtime`, `workflow` | Experiment foundation: run identity/recording, metrics/evaluation, comparison, lineage, reproduction bundles, promotion (+capsule/bridge/debugger). |
| `explain` | 3 | `src/explain` | `sicnu_explain`, `sicnu_explain_adapters`, `sicnu_explain_core`, `sicnu_explain_render` | `operators`, `workflow` | Explain engine: machine facts + authored guidance + explain adapters. |
| `help` | 3 | `src/help` | `sicnu_help`, `sicnu_help_adapters`, `sicnu_help_core`, `sicnu_help_diagnostics`, `sicnu_help_providers`, `sicnu_help_presenters` | `data`, `operators` | Help registry + help adapters. |
| `jobs` | 3 | `src/jobs` | `sicnu_jobs` | `operators`, `runtime` | Job engine: bounded job log buffer, job lifecycle. |
| `python` | 3 | `src/python` | `sicnu_python_isolated` | `data`, `display`, `jobs`, `processing`, `qgis_core`, `qgis_gui`, `sdk` | Isolated Python plugin host (out-of-process workers, IPC, app interface bridge). |
| `science_context` | 3 | `src/science_context` | `sicnu_science_context`, `sicnu_science_context_core`, `sicnu_science_context_routing`, `sicnu_science_context_assets`, `sicnu_science_context_projections` | `planner`, `platform`, `recipes`, `scientific_state` | Science context assembly over planner/recipes/scientific_state. |
| `study` | 3 | `src/study` | `sicnu_study`, `sicnu_study_bridge`, `sicnu_study_core`, `sicnu_study_export` | `experiment`, `geospatial`, `platform`, `task_center` | Parameter sensitivity & uncertainty studio (+ bridge). |
| `task_center` | 3 | `src/processing` | `sicnu_task_center` | `data`, `geospatial`, `jobs`, `processing`, `qgis_core`, `runtime`, `workflow` | Task Center: the single execution authority for long-running tasks and its workflow executor. |
| `workflow` | 3 | `src/workflow` | `sicnu_workflow`, `sicnu_workflow_core_obj`, `sicnu_workflow_ir2_obj` | `data`, `operators`, `platform`, `runtime` | Workflow core: workflow document/IR, run coordinator, builtin definitions. |
| `agent` | 4 | `src/agent` | `sicnu_agent`, `sicnu_autonomy`, `sicnu_agent_loop`, `sicnu_agent_ops`, `sicnu_agentbench`, `sicnu_agent_core`, `sicnu_agent_ui`, `sicnu_autonomy_model`, `sicnu_autonomy_engine`, `sicnu_autonomy_observability`, `sicnu_agentbench_schema`, `sicnu_agentbench_eval`, `sicnu_agentbench_reporting` | `data`, `dataset`, `display`, `experiment`, `explain`, `help`, `lab_pack`, `operators`, `planner`, `platform`, `preflight`, `processing`, `qgis_core`, `qgis_gui`, `repair_planner`, `runtime`, `science_context`, `sdk`, `suitability`, `task_center`, `verification`, `workflow` | AI agent infrastructure: MCP server, LLM copilot, unified Agent Tool Catalog, spatial tools, cartography, harness. |
| `app_agent_ops` | 4 | `src/app/agent_ops` | `sicnu_agent_ops_ui` | `agent`, `experiment` | Agent ops UI layer. |
| `cli` | 4 | `src/cli` | `sicnu_lab_batch`, `sicnu_cli_agent_ops`, `sicnu_cli_batch`, `sicnu_lab_report`, `sicnu_lab_self_check`, `sicnu_cli_core`, `sicnu_cli_commands`, `sicnu_cli_io` | `agent`, `contracts`, `data`, `dataset`, `display`, `experiment`, `geospatial`, `help`, `jobs`, `operators`, `platform`, `plugins`, `processing`, `python`, `qgis_gui`, `scientific_state`, `sdk`, `task_center`, `workflow`, `workflow_runtime` | CLI: sicnu_geo_rs_cli, sicnu_worker and lab CLI libraries. |
| `core_bridge` | 4 | `src/core` | `sicnu_core` | `display`, `python`, `qgis_core` | sicnu_core facade library (QGIS core bridge + plugin host). |
| `experiment_studio` | 4 | `src/experiment_studio` | `sicnu_experiment_studio`, `sicnu_experiment_studio_live`, `sicnu_experiment_studio_core`, `sicnu_experiment_studio_projections`, `sicnu_experiment_studio_session` | `agent`, `experiment`, `faultlab`, `platform`, `study` | Experiment exploration studio projection leaf (+ live). |
| `plugins` | 4 | `src/plugins` | `sicnu_plugins_framework`, `sicnu_plugins_hostprocess`, `sicnu_plugins_framework_core`, `sicnu_plugins_framework_ui`, `sicnu_domain_assembly` | `agent`, `operators`, `operators_core`, `processing`, `sdk` | Plugin platform: lifecycle/adapter framework + out-of-process host process. |
| `session` | 4 | `src/app` | `sicnu_session_core`, `sicnu_session_map` | `display`, `qgis_core`, `qgis_gui` | Session layer: session core, session map. |
| `teaching` | 4 | `src/teaching` | `sicnu_teaching` | `agent`, `lab`, `platform` | Teaching layer: course policy, lab runtime integration, teaching orchestration. |
| `workflow_runtime` | 4 | `src/workflow` | `sicnu_workflow_runtime` | `agent`, `processing`, `task_center`, `workflow` | Workflow runtime executor (top of the workflow stack; depends on agent + task_center + workflow). |
| `app_classify` | 5 | `src/app/classification` | `qgis_app_classify`, `rs_classify_workflow`, `rs_classify_roi_tools`, `rs_classify_ui` | `analysis`, `jobs`, `processing`, `qgis_core`, `qgis_gui`, `session`, `task_center`, `workflow`, `workflow_runtime` | Classification app layer (qgis_app_classify). |
| `app_georef` | 5 | `src/app/georeferencer` | `qgis_app_georef`, `rs_georef_core`, `rs_georef_canvas_tools`, `rs_georef_ui` | `analysis`, `jobs`, `processing`, `qgis_core`, `qgis_gui`, `session`, `task_center`, `workflow`, `workflow_runtime` | Georeferencer app layer (qgis_app_georef). |
| `app_obia` | 5 | `src/app/obia` | `qgis_app_obia` | `analysis`, `app_classify`, `jobs`, `operators`, `processing`, `qgis_core`, `qgis_gui`, `session`, `task_center` | OBIA app layer (qgis_app_obia). |
| `app_shell` | 5 | `src/app` | `sicnu_geo_rs_shell`, `rs_app_shell_core`, `rs_app_shell_workbench`, `rs_app_shell_dialogs`, `rs_app_shell_maptools`, `rs_app_shell_widgets`, `rs_app_shell_shell`, `rs_app_shell_editing`, `rs_app_shell_workflow`, `rs_app_shell_pipeline`, `rs_app_shell_studio`, `rs_app_shell_teaching`, `sicnu_app_component_bootstrap` | `agent`, `analysis`, `app_agent_ops`, `app_classify`, `app_georef`, `app_help`, `app_obia`, `core_bridge`, `dataset`, `display`, `experiment`, `experiment_studio`, `geospatial`, `help`, `jobs`, `operators`, `plugins`, `processing`, `python`, `qgis_core`, `qgis_gui`, `qgis_native`, `runtime`, `sdk`, `session`, `study`, `task_center`, `teaching`, `teaching_admin`, `workflow`, `workflow_runtime` | Application shell: main window, docks, workbench host, dialogs (sicnu_geo_rs_shell). |

Excluded targets (not modules): `exprs_sdk`, `layer_tree_plugin`, `processing_plugin`, `_sicnu_operators`.

## Dependency graph

```mermaid
graph LR
  subgraph L0[0 · platform]
    contracts
    faultlab
    geospatial
    grader
    operators_core
    platform
    qgis_core
    qgis_native
    recipes
    repair_planner
    ui
  end
  subgraph L1[1 · foundation]
    data
    lab
    lab_pack
    qgis_gui
    runtime
    sdk
    verification
  end
  subgraph L2[2 · engine]
    analysis
    dataset
    operators
    planner
    preflight
    processing
    scientific_state
    suitability
    teaching_admin
  end
  subgraph L3[3 · services]
    app_help
    display
    experiment
    explain
    help
    jobs
    python
    science_context
    study
    task_center
    workflow
  end
  subgraph L4[4 · application]
    agent
    app_agent_ops
    cli
    core_bridge
    experiment_studio
    plugins
    session
    teaching
    workflow_runtime
  end
  subgraph L5[5 · shell]
    app_classify
    app_georef
    app_obia
    app_shell
  end
  contracts --> platform
  faultlab --> platform
  geospatial --> platform
  grader --> platform
  recipes --> platform
  repair_planner --> platform
  data --> geospatial
  data --> platform
  data --> runtime
  lab --> platform
  lab_pack --> grader
  lab_pack --> platform
  qgis_gui --> qgis_core
  qgis_gui --> qgis_native
  runtime --> platform
  sdk --> platform
  verification --> contracts
  verification --> geospatial
  verification --> platform
  analysis --> data
  analysis --> geospatial
  analysis --> platform
  analysis --> processing
  analysis --> qgis_core
  dataset --> data
  dataset --> runtime
  operators --> analysis
  operators --> data
  operators --> geospatial
  operators --> operators_core
  operators --> processing
  operators --> runtime
  operators --> sdk
  planner --> contracts
  planner --> platform
  planner --> preflight
  preflight --> data
  preflight --> platform
  preflight --> scientific_state
  processing --> data
  processing --> geospatial
  processing --> operators_core
  processing --> platform
  processing --> qgis_core
  processing --> runtime
  processing --> sdk
  scientific_state --> data
  suitability --> data
  suitability --> dataset
  teaching_admin --> data
  teaching_admin --> geospatial
  teaching_admin --> grader
  teaching_admin --> lab_pack
  teaching_admin --> platform
  app_help --> help
  display --> data
  display --> geospatial
  display --> processing
  display --> qgis_core
  display --> qgis_gui
  display --> runtime
  display --> task_center
  experiment --> dataset
  experiment --> platform
  experiment --> runtime
  experiment --> workflow
  explain --> operators
  explain --> workflow
  help --> data
  help --> operators
  jobs --> operators
  jobs --> runtime
  python --> data
  python --> display
  python --> jobs
  python --> processing
  python --> qgis_core
  python --> qgis_gui
  python --> sdk
  science_context --> planner
  science_context --> platform
  science_context --> recipes
  science_context --> scientific_state
  study --> experiment
  study --> geospatial
  study --> platform
  study --> task_center
  task_center --> data
  task_center --> geospatial
  task_center --> jobs
  task_center --> processing
  task_center --> qgis_core
  task_center --> runtime
  task_center --> workflow
  workflow --> data
  workflow --> operators
  workflow --> platform
  workflow --> runtime
  agent --> data
  agent --> dataset
  agent --> display
  agent --> experiment
  agent --> explain
  agent --> help
  agent --> lab_pack
  agent --> operators
  agent --> planner
  agent --> platform
  agent --> preflight
  agent --> processing
  agent --> qgis_core
  agent --> qgis_gui
  agent --> repair_planner
  agent --> runtime
  agent --> science_context
  agent --> sdk
  agent --> suitability
  agent --> task_center
  agent --> verification
  agent --> workflow
  app_agent_ops --> agent
  app_agent_ops --> experiment
  cli --> agent
  cli --> contracts
  cli --> data
  cli --> dataset
  cli --> display
  cli --> experiment
  cli --> geospatial
  cli --> help
  cli --> jobs
  cli --> operators
  cli --> platform
  cli --> plugins
  cli --> processing
  cli --> python
  cli --> qgis_gui
  cli --> scientific_state
  cli --> sdk
  cli --> task_center
  cli --> workflow
  cli --> workflow_runtime
  core_bridge --> display
  core_bridge --> python
  core_bridge --> qgis_core
  experiment_studio --> agent
  experiment_studio --> experiment
  experiment_studio --> faultlab
  experiment_studio --> platform
  experiment_studio --> study
  plugins --> agent
  plugins --> operators
  plugins --> operators_core
  plugins --> processing
  plugins --> sdk
  session --> display
  session --> qgis_core
  session --> qgis_gui
  teaching --> agent
  teaching --> lab
  teaching --> platform
  workflow_runtime --> agent
  workflow_runtime --> processing
  workflow_runtime --> task_center
  workflow_runtime --> workflow
  app_classify --> analysis
  app_classify --> jobs
  app_classify --> processing
  app_classify --> qgis_core
  app_classify --> qgis_gui
  app_classify --> session
  app_classify --> task_center
  app_classify --> workflow
  app_classify --> workflow_runtime
  app_georef --> analysis
  app_georef --> jobs
  app_georef --> processing
  app_georef --> qgis_core
  app_georef --> qgis_gui
  app_georef --> session
  app_georef --> task_center
  app_georef --> workflow
  app_georef --> workflow_runtime
  app_obia --> analysis
  app_obia --> app_classify
  app_obia --> jobs
  app_obia --> operators
  app_obia --> processing
  app_obia --> qgis_core
  app_obia --> qgis_gui
  app_obia --> session
  app_obia --> task_center
  app_shell --> agent
  app_shell --> analysis
  app_shell --> app_agent_ops
  app_shell --> app_classify
  app_shell --> app_georef
  app_shell --> app_help
  app_shell --> app_obia
  app_shell --> core_bridge
  app_shell --> dataset
  app_shell --> display
  app_shell --> experiment
  app_shell --> experiment_studio
  app_shell --> geospatial
  app_shell --> help
  app_shell --> jobs
  app_shell --> operators
  app_shell --> plugins
  app_shell --> processing
  app_shell --> python
  app_shell --> qgis_core
  app_shell --> qgis_gui
  app_shell --> qgis_native
  app_shell --> runtime
  app_shell --> sdk
  app_shell --> session
  app_shell --> study
  app_shell --> task_center
  app_shell --> teaching
  app_shell --> teaching_admin
  app_shell --> workflow
  app_shell --> workflow_runtime
```

