# CAPABILITY MATRIX — track 02 (feature × access surface)

| Capability | GUI | MCP | Pi bridge | CLI | Gate scripts |
| --- | --- | --- | --- | --- | --- |
| Data Doctor (batch diagnosis) | `DataDoctorDock` (RsScanPool + Task Center repairs) | — | — | `data doctor` (pre-existing, single file) | `tests/test_data_doctor_*` |
| Recipe prompts | — | `prompts/list` + `prompts/get` (`recipe/<id>`) | `exprs_list_prompts` / `exprs_get_prompt` | — | `tests/agent/test_mcp_prompts.cpp`, `pi/test/prompts_bridge.test.mjs` |
| Runtime observability | `RuntimeObservabilityDock` (read-only, 1000 ms poll) | — | — | — | `tests/test_runtime_observability_dialog` |
| STAC COG validation | STAC browser badge column (5 states) + Load preview | — | — | — | `tests/test_stac_cog_validation` |
| Algorithm sidecar coverage | — | (toolbox ids visible via toolbox surface, pre-existing) | — | — | `coverage.py`, `validate.py`, `test_algorithm_meta_coverage` |

Notes:
- GUI entries register as hidden-by-default right docks tabified with the
  workflow dock; Window-menu toggles (existing shell convention).
- The MCP prompts surface requires a process where the recipe catalog can
  load (its own default-directory search); an unloaded catalog lists empty
  rather than erroring (D-001 principle).
- The doctor kernel batch API (`runBatch`) is also available to any future
  headless caller — Qt-free by construction.
