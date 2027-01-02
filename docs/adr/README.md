# ADR index

Numbering was deduplicated in the goal-01 foundation-hardening track
(2026-12). Each former duplicate group keeps its earliest-filed ADR under
the original number; later files were renumbered from 0179 upward.
Filename and the first-line `# ADR NNNN` header were updated together;
cross-references to renamed files were updated in place.

A second collision — 0213, reserved by two fifth-wave tracks — was resolved
2026-12-27 (docs-adr-ledger-truth track). The two files landed in one
2026-12-21 batch merge; master's first-parent merge-commit order puts the
run-history ADR (#2742, 23:02:05+08:00) four minutes ahead of
session-resilience (#2744, 23:06:02+08:00), so the earlier-entered
run-history ADR keeps 0213 and session-resilience was renumbered to 0219
(slug unchanged, header notes `renumbered from 0213`). Numbering is unique
again; the check is `python scripts/dev/check_adr_ledger.py`.

| Original number | Kept | Renumbered to |
| --- | --- | --- |
| 0130 | `0130-scientific-algorithms-foundation-4.md` | `0130-unified-application-shell.md` → `0179-unified-application-shell.md`, `0130-cartography-design-tokens.md` → `0180-cartography-design-tokens.md`, `0130-data-plane-runtime-reliability-4.md` → `0181-data-plane-runtime-reliability-4.md`, `0130-plugin-lifecycle-unload-safety-and-containment.md` → `0182-plugin-lifecycle-unload-safety-and-containment.md`, `0130-harness-4.md` → `0183-harness-4.md`, `0130-model-runtime-platform-4.md` → `0184-model-runtime-platform-4.md`, `0130-geospatial-io-foundation-4.md` → `0185-geospatial-io-foundation-4.md` |
| 0131 | `0131-schema-driven-operator-ui.md` | `0131-mapspec-v2-composition.md` → `0186-mapspec-v2-composition.md` |
| 0134 | `0134-dataset-identity-versioning-store.md` | `0134-remote-sensing-io-foundation-5.md` → `0187-remote-sensing-io-foundation-5.md`, `0134-workbench-command-model.md` → `0188-workbench-command-model.md` |
| 0135 | `0135-sample-annotation-label-ontology.md` | `0135-resource-uri-identity.md` → `0189-resource-uri-identity.md` |
| 0136 | `0136-deterministic-splits-leakage-policy.md` | `0136-probe-contract-capabilities.md` → `0190-probe-contract-capabilities.md` |
| 0137 | `0137-experiment-run-identity-metrics-comparison.md` | `0137-product-adapter-registry.md` → `0191-product-adapter-registry.md` |
| 0138 | `0138-lineage-environment-reproduction-bundle.md` | `0138-multidimensional-policy.md` → `0192-multidimensional-policy.md` |
| 0142 | `0142-model-runtime-platform-7.md` | `0142-capability-knowledge-layer.md` → `0193-capability-knowledge-layer.md` |
| 0143 | `0143-workflow-experiment-auto-recording.md` | `0143-model-runtime-platform-8.md` → `0194-model-runtime-platform-8.md` |
| 0144 | `0144-execution-plane-8.md` | `0144-harness-8.md` → `0195-harness-8.md`, `0144-model-runtime-platform-9.md` → `0196-model-runtime-platform-9.md` |
| 0147 | `0147-offline-classroom-bundle.md` | `0147-sensor-product-physics-platform.md` → `0197-sensor-product-physics-platform.md` |
| 0148 | `0148-spectral-intelligence-platform.md` | `0148-large-scale-execution-engine-10.md` → `0198-large-scale-execution-engine-10.md`, `0148-eo-model-platform-10.md` → `0199-eo-model-platform-10.md`, `0148-temporal-platform-10.md` → `0200-temporal-platform-10.md` |
| 0159 | `0159-geometric-registration-workbench.md` | `0159-cn-sensor-registry-schema-2.md` → `0201-cn-sensor-registry-schema-2.md` |
| 0163 | `0163-spectral-intelligence-11.md` | `0163-mosaic-fusion-quality-composite.md` → `0202-mosaic-fusion-quality-composite.md`, `0163-editing-session-authority.md` → `0203-editing-session-authority.md`, `0163-scientific-workflow-compiler-grounding-11.md` → `0204-scientific-workflow-compiler-grounding-11.md` |
| 0165 | `0165-data-foundation-12.md` | `0165-spectral-intelligence-12.md` → `0205-spectral-intelligence-12.md` |
| 0166 | `0166-offline-labs-registry-and-classroom-safety-13.md` | `0166-mission-runtime-13-single-authority.md` → `0206-mission-runtime-13-single-authority.md`, `0166-workflow-durability-13.md` → `0207-workflow-durability-13.md`, `0166-data-scale-13.md` → `0208-data-scale-13.md` |
| 0172 | `0172-unified-scientific-verifier.md` | `0172-scientific-inspector-ui.md` → `0209-scientific-inspector-ui.md` |
| 0174 | `0174-process-aware-experiment-grader.md` | `0174-experiment-debugger-14.md` → `0210-experiment-debugger-14.md` |
| 0177 | `0177-workflow-durability-crash-lock-cache.md` | `0177-cli-error-contract-vs-agent-envelope-adapter.md` → `0211-cli-error-contract-vs-agent-envelope-adapter.md` |
| 0213 | `0213-run-history-record.md` | `0213-session-resilience.md` → `0219-session-resilience.md` |

## Complete index

Every ADR file under `docs/adr/`, last swept 2027-01-02 (track
autosave-background-write-202701; the previous full regeneration 2026-12-27
reached `0221`). Numbering is unique and this index lists every numbered
file except the one pre-existing omission `0225-mcp-http-tls-and-push.md`
(landed by its own track without a row — flagged for the maintainer;
`python scripts/dev/check_adr_ledger.py` reports `index_missing=1` for it
as of this sweep). Earlier number gaps (0011, 0013–0023, 0168–0170, 0173)
were never issued. **0215 and 0216 are 预留未用 (reserved, never issued)**
— declared reserved by earlier waves' GOALs and deliberately not
backfilled: new ADRs take max + 1, never a historical gap number.

| ADR | File | Title |
| --- | --- | --- |
| 0001 | [`0001-algorithm-engine-and-task-center.md`](0001-algorithm-engine-and-task-center.md) | 0001 Algorithm Engine and Task Center Integration Architecture |
| 0002 | [`0002-task-priority-and-resource-throttling.md`](0002-task-priority-and-resource-throttling.md) | 0002 Task Priority and Resource Throttling Architecture |
| 0003 | [`0003-dag-task-pipeline-dependencies.md`](0003-dag-task-pipeline-dependencies.md) | 0003 DAG Task Pipeline Dependencies Architecture |
| 0004 | [`0004-upstream-output-placeholder-substitution.md`](0004-upstream-output-placeholder-substitution.md) | 0004 Upstream Output Placeholder Substitution Architecture |
| 0005 | [`0005-task-center-dock-dag-and-priority-visualization.md`](0005-task-center-dock-dag-and-priority-visualization.md) | 0005 Task Center Dock DAG and Priority Visualization Architecture |
| 0006 | [`0006-unify-job-engine-behind-task-center-seam.md`](0006-unify-job-engine-behind-task-center-seam.md) | 0006 Unify JobEngine behind TaskCenter Seam Architecture |
| 0007 | [`0007-encapsulate-provider-loading-in-algorithm-engine.md`](0007-encapsulate-provider-loading-in-algorithm-engine.md) | 0007 Encapsulate Provider Loading in AlgorithmEngine Architecture |
| 0008 | [`0008-real-data-range-and-piecewise-linear-stretch.md`](0008-real-data-range-and-piecewise-linear-stretch.md) | 0008 Real Data Range and Piecewise Linear Contrast Stretch Architecture |
| 0009 | [`0009-separate-data-assets-from-display-layers.md`](0009-separate-data-assets-from-display-layers.md) | 0009 Separate Data Assets from Display Layers |
| 0010 | [`0010-view-oriented-main-shell.md`](0010-view-oriented-main-shell.md) | 0010 View-Oriented Main Shell (Data Manager elevated) |
| 0012 | [`0012-atomic-algorithm-adapter-spec.md`](0012-atomic-algorithm-adapter-spec.md) | ADR 0012: Atomic Algorithm Adapter & Agent Tool Calling Specification |
| 0024 | [`0024-unify-plugin-host-facade.md`](0024-unify-plugin-host-facade.md) | 0024 Unify Plugin Host Facade Architecture |
| 0025 | [`0025-consolidate-app-interface-bridge-ipc-seam.md`](0025-consolidate-app-interface-bridge-ipc-seam.md) | 0025 Consolidate AppInterfaceBridge IPC Seam Architecture |
| 0026 | [`0026-active-view-host-context-menu-seam.md`](0026-active-view-host-context-menu-seam.md) | 0026 ActiveViewHost Context Menu Seam Architecture |
| 0027 | [`0027-unify-georeferencing-session-state.md`](0027-unify-georeferencing-session-state.md) | 0027 Unify Georeferencing Session State Architecture |
| 0028 | [`0028-integrate-workflow-runtime-mirror-into-georeferencing-session.md`](0028-integrate-workflow-runtime-mirror-into-georeferencing-session.md) | ADR 0028: Integrate Workflow Runtime Mirror into Georeferencing Session |
| 0029 | [`0029-collapse-workflow-runner.md`](0029-collapse-workflow-runner.md) | ADR 0029: Collapse WorkflowRunner Pass-Through into WorkflowRuntime |
| 0030 | [`0030-absorb-workflow-registry.md`](0030-absorb-workflow-registry.md) | ADR 0030: Absorb WorkflowRegistry into WorkflowRuntime |
| 0031 | [`0031-integrate-placeholder-grammar-session.md`](0031-integrate-placeholder-grammar-session.md) | ADR 0031: Integrate PlaceholderGrammar into WorkflowSession |
| 0032 | [`0032-stateful-llm-config-manager.md`](0032-stateful-llm-config-manager.md) | ADR 0032: Stateful LlmConfigManager Facade Architecture |
| 0033 | [`0033-deepen-classify-workflow-bridge.md`](0033-deepen-classify-workflow-bridge.md) | ADR 0033: Deepen RsClassifyWorkflowBridge Signal Synchronization |
| 0034 | [`0034-consolidate-georef-session-executor.md`](0034-consolidate-georef-session-executor.md) | ADR 0034: Consolidate Georeferencing Session Warp Execution |
| 0035 | [`0035-collapse-python-app-interface-proxy.md`](0035-collapse-python-app-interface-proxy.md) | ADR 0035: Collapse PythonAppInterfaceProxy into AppInterfaceBridge |
| 0036 | [`0036-deepen-active-view-host-viewport.md`](0036-deepen-active-view-host-viewport.md) | ADR 0036: Deepen ActiveViewHost Canvas Viewport Seams |
| 0037 | [`0037-consolidate-workflow-session-controller-execution.md`](0037-consolidate-workflow-session-controller-execution.md) | ADR 0037: Consolidate WorkflowSessionController Execution & Task Center Signals |
| 0038 | [`0038-consolidate-classify-workflow-bridge-artifacts.md`](0038-consolidate-classify-workflow-bridge-artifacts.md) | ADR 0038: Consolidate RsClassifyWorkflowBridge Artifact Sync |
| 0039 | [`0039-deepen-rs-obia-main-window-execution.md`](0039-deepen-rs-obia-main-window-execution.md) | ADR 0039: Deepen RsObiaMainWindow Task Execution & Cancellation Seams |
| 0040 | [`0040-deepen-qgis-display-manager-visibility.md`](0040-deepen-qgis-display-manager-visibility.md) | ADR 0040: Deepen QgisDisplayManager Layer Tree & Visibility Seams |
| 0041 | [`0041-encapsulate-display-stretch-pipeline.md`](0041-encapsulate-display-stretch-pipeline.md) | ADR 0041: Encapsulate Raster Stretch Resolution in DisplayStretchPipeline |
| 0042 | [`0042-deepen-auth-resolver-credential-cache-seams.md`](0042-deepen-auth-resolver-credential-cache-seams.md) | ADR 0042: Deepen AuthResolver Credential Cache Seams |
| 0043 | [`0043-route-python-api-through-active-view-host.md`](0043-route-python-api-through-active-view-host.md) | ADR 0043: Route SicnuPythonApi Through ActiveViewHost |
| 0044 | [`0044-consolidate-plugin-load-context.md`](0044-consolidate-plugin-load-context.md) | ADR 0044: Consolidate Plugin Load Context |
| 0045 | [`0045-pool-health-snapshot.md`](0045-pool-health-snapshot.md) | ADR 0045: Add PythonWorkerProcessPool Health Snapshot |
| 0046 | [`0046-delete-agent-context-resolver-shim.md`](0046-delete-agent-context-resolver-shim.md) | ADR 0046: Delete AgentContextResolver Pass-Through Shim |
| 0047 | [`0047-async-agent-workflow-executor.md`](0047-async-agent-workflow-executor.md) | ADR 0047: Add Asynchronous Plan Execution to AgentWorkflowExecutor |
| 0048 | [`0048-consolidate-envelope-argument-extraction.md`](0048-consolidate-envelope-argument-extraction.md) | ADR 0048: Consolidate Tool-Call Envelope Argument Extraction |
| 0049 | [`0049-pure-transport-llm-streaming-client.md`](0049-pure-transport-llm-streaming-client.md) | ADR 0049: Make LlmStreamingClient a True Pure Transport |
| 0050 | [`0050-relocate-deepen-stac-client.md`](0050-relocate-deepen-stac-client.md) | ADR 0050: Relocate StacClient to src/app/ and Absorb COG Asset Selection |
| 0051 | [`0051-taskcenter-owns-jobengine-listener.md`](0051-taskcenter-owns-jobengine-listener.md) | ADR 0051: TaskCenter Owns the JobEngine Listener |
| 0052 | [`0052-jobengine-record-retention.md`](0052-jobengine-record-retention.md) | ADR 0052: JobEngine Record Retention Policy (Prune Completed Jobs) |
| 0053 | [`0053-delete-dead-classification-task-adapters.md`](0053-delete-dead-classification-task-adapters.md) | ADR 0053: Delete Dead Classification Task Adapters |
| 0054 | [`0054-segment-map-write-side-obia-task-convergence.md`](0054-segment-map-write-side-obia-task-convergence.md) | ADR 0054: Give RsSegmentMap a Write Side; Re-point RsObiaTask onto paint + classify |
| 0055 | [`0055-jm-extraction-classmap-writer-consolidation.md`](0055-jm-extraction-classmap-writer-consolidation.md) | ADR 0055: Move JM Sample Extraction into the Analysis Layer; Consolidate Class-Map Writing + Dtype Policy |
| 0056 | [`0056-unify-gcp-point-type.md`](0056-unify-gcp-point-type.md) | ADR 0056: Collapse the GCP type Duplication onto QgsGcpPoint |
| 0057 | [`0057-fit-residual-engine-rpc-seam.md`](0057-fit-residual-engine-rpc-seam.md) | ADR 0057: Consolidate the Fit/Residual Engine and Give RPC an Interface Seam |
| 0058 | [`0058-unify-otb-segmentation-adapter.md`](0058-unify-otb-segmentation-adapter.md) | ADR 0058: Delete the App Layer's Duplicate OTB Segmentation Adapter |
| 0059 | [`0059-delete-vector-warper-transform-numeric-tests.md`](0059-delete-vector-warper-transform-numeric-tests.md) | ADR 0059: Delete the Vendored Vector Warper Cluster; Add Helmert/Projective Numeric Tests |
| 0060 | [`0060-segmentation-operator-stack-convergence.md`](0060-segmentation-operator-stack-convergence.md) | ADR 0060: Converge the Segmentation Operator Stack onto the Analysis Layer |
| 0061 | [`0061-classification-operator-helper-consolidation.md`](0061-classification-operator-helper-consolidation.md) | ADR 0061: Consolidate Classification Operator Helper Duplications; Replace the KMeans Magic String with a Backend Virtual |
| 0062 | [`0062-unified-algorithm-execution-seam.md`](0062-unified-algorithm-execution-seam.md) | ADR 0062: Unify Algorithm Execution — Bridge the AtomicAlgorithmRegistry to JobEngine |
| 0063 | [`0063-task-center-rss-watermark-throttling.md`](0063-task-center-rss-watermark-throttling.md) | ADR 0063: TaskCenter RSS Watermark Throttling |
| 0064 | [`0064-shared-memory-zero-copy-data-channel.md`](0064-shared-memory-zero-copy-data-channel.md) | ADR 0064: Shared Memory Zero-Copy Data Channel |
| 0065 | [`0065-semantic-band-roles.md`](0065-semantic-band-roles.md) | ADR 0065: Semantic Band Roles for Product-Aware Workflows |
| 0066 | [`0066-raster-grid-compatibility.md`](0066-raster-grid-compatibility.md) | ADR 0066: Shared Raster-Grid Compatibility Service |
| 0067 | [`0067-qa-cloud-shadow-snow-masking.md`](0067-qa-cloud-shadow-snow-masking.md) | ADR 0067: QA / Cloud / Cloud-Shadow / Snow Masking |
| 0068 | [`0068-unified-product-import-dialog.md`](0068-unified-product-import-dialog.md) | ADR 0068: Unified Product Import Dialog |
| 0069 | [`0069-radiometric-calibration-workflow-integration.md`](0069-radiometric-calibration-workflow-integration.md) | ADR 0069: Radiometric Calibration Workflow Integration |
| 0070 | [`0070-atmospheric-correction-workflow-integration.md`](0070-atmospheric-correction-workflow-integration.md) | ADR 0070: Atmospheric Correction Workflow Integration |
| 0071 | [`0071-orthorectification-dialog.md`](0071-orthorectification-dialog.md) | ADR 0071: Dedicated Orthorectification Dialog |
| 0072 | [`0072-change-detection-2-methods-thresholds-cleanup-area.md`](0072-change-detection-2-methods-thresholds-cleanup-area.md) | ADR 0072: Change Detection 2.0 — Methods, Thresholds, Cleanup, Area |
| 0073 | [`0073-large-raster-memory-policy-classification.md`](0073-large-raster-memory-policy-classification.md) | ADR 0073: Large-Raster Memory Policy Classification |
| 0074 | [`0074-classification-model-metadata-compatibility.md`](0074-classification-model-metadata-compatibility.md) | ADR 0074: Classification Model Metadata and Compatibility Checks |
| 0075 | [`0075-minimum-noise-fraction.md`](0075-minimum-noise-fraction.md) | ADR 0075: Minimum Noise Fraction (MNF) Transform |
| 0076 | [`0076-spectral-information-divergence.md`](0076-spectral-information-divergence.md) | ADR 0076: Spectral Information Divergence (SID) Matching |
| 0077 | [`0077-linear-spectral-unmixing.md`](0077-linear-spectral-unmixing.md) | ADR 0077: Linear Spectral Unmixing |
| 0078 | [`0078-rx-anomaly-detection.md`](0078-rx-anomaly-detection.md) | ADR 0078: RX Anomaly Detection |
| 0079 | [`0079-spectral-resampling.md`](0079-spectral-resampling.md) | ADR 0079: Spectral Resampling |
| 0080 | [`0080-endmember-extraction-ppi.md`](0080-endmember-extraction-ppi.md) | ADR 0080: Endmember Extraction (Pixel Purity Index) |
| 0081 | [`0081-spectral-library-domain.md`](0081-spectral-library-domain.md) | ADR 0081: Spectral Library Domain |
| 0082 | [`0082-wavelength-aware-spectral-profile.md`](0082-wavelength-aware-spectral-profile.md) | ADR 0082: Wavelength-Aware Spectral Profile |
| 0083 | [`0083-reusable-preprocessing-dag.md`](0083-reusable-preprocessing-dag.md) | ADR 0083: Reusable Optical Preprocessing DAG |
| 0084 | [`0084-roi-mean-spectrum.md`](0084-roi-mean-spectrum.md) | ADR 0084: ROI Mean Spectrum Extraction |
| 0085 | [`0085-fusion-pca-scalability-review.md`](0085-fusion-pca-scalability-review.md) | ADR 0085: Fusion/PCA Scalability Review |
| 0086 | [`0086-provenance-lineage-in-data-manager-panel.md`](0086-provenance-lineage-in-data-manager-panel.md) | ADR 0086: Provenance and Lineage in the Data Manager Panel |
| 0087 | [`0087-semantic-band-roles-in-agent-workspace-snapshot.md`](0087-semantic-band-roles-in-agent-workspace-snapshot.md) | ADR 0087: Semantic Band Roles in the Agent Workspace Snapshot |
| 0088 | [`0088-apply-qa-mask-to-product.md`](0088-apply-qa-mask-to-product.md) | ADR 0088: Applying a QA Mask to a Product (`rs:apply_mask`) |
| 0089 | [`0089-post-classification-change.md`](0089-post-classification-change.md) | ADR 0089: Post-Classification Comparison (`rs:post_classification_change`) |
| 0090 | [`0090-semantic-band-roles-in-mcp-describe-dataset.md`](0090-semantic-band-roles-in-mcp-describe-dataset.md) | ADR 0090: Semantic Band Roles in the MCP `describe_dataset` Tool |
| 0091 | [`0091-grid-harmonization-reproject-reference.md`](0091-grid-harmonization-reproject-reference.md) | ADR 0091: Grid Harmonization via `gdal:reproject` Reference Alignment |
| 0092 | [`0092-spectral-library-matching-workbench.md`](0092-spectral-library-matching-workbench.md) | ADR 0092: Spectral Library Matching Workbench (D10 first slice) |
| 0093 | [`0093-per-class-classification-diagnostics.md`](0093-per-class-classification-diagnostics.md) | ADR 0093: Per-Class Classification Diagnostics and Imbalance Warnings |
| 0094 | [`0094-classification-probability-output.md`](0094-classification-probability-output.md) | ADR 0094: Classification Probability / Confidence Outputs |
| 0095 | [`0095-change-detection-align-dag.md`](0095-change-detection-align-dag.md) | ADR 0095: Reusable Align-and-Compare Change Detection DAG |
| 0096 | [`0096-wavelength-aware-library-matching.md`](0096-wavelength-aware-library-matching.md) | ADR 0096: Wavelength-Aware Spectral Library Matching |
| 0097 | [`0097-roi-mean-spectrum-tool.md`](0097-roi-mean-spectrum-tool.md) | ADR 0097: ROI Mean-Spectrum Tool (Spectral Workbench Input Side) |
| 0098 | [`0098-shared-grid-builder.md`](0098-shared-grid-builder.md) | ADR 0098: Shared `processing::gridFromDataset` (de-duplicate grid builders) |
| 0099 | [`0099-task-centric-rs-menu.md`](0099-task-centric-rs-menu.md) | ADR 0099: Task-Centric "遥感" Menu (C5) |
| 0100 | [`0100-continuum-removal-profile-view.md`](0100-continuum-removal-profile-view.md) | ADR 0100: Continuum-Removal View and FWHM in the Spectral Profile |
| 0101 | [`0101-post-classification-dialog.md`](0101-post-classification-dialog.md) | ADR 0101: Post-Classification Comparison Dialog |
| 0102 | [`0102-shared-band-role-combo.md`](0102-shared-band-role-combo.md) | ADR 0102: Shared Band-Role Selector Widget (C5) |
| 0103 | [`0103-spectral-index-adopts-band-role-combo.md`](0103-spectral-index-adopts-band-role-combo.md) | ADR 0103: Spectral Index Dialog Adopts the Shared Band-Role Combo |
| 0104 | [`0104-real-raster-previews-comparison-dialog.md`](0104-real-raster-previews-comparison-dialog.md) | ADR 0104: Real Raster Previews in the Comparison Dialog + Change-Detection Hook |
| 0105 | [`0105-code-review-remediation.md`](0105-code-review-remediation.md) | ADR 0105: Code-Review Remediation (qt-cpp-review pass over session slices) |
| 0106 | [`0106-apply-mask-offset-precompute.md`](0106-apply-mask-offset-precompute.md) | ADR 0106: Apply-Mask Mask-Offset Precompute (Review P-03 Remediation) |
| 0107 | [`0107-shared-raster-layer-combo.md`](0107-shared-raster-layer-combo.md) | ADR 0107: Shared Raster Layer Picker Widget (C5) |
| 0108 | [`0108-operator-result-summary-in-dialogs.md`](0108-operator-result-summary-in-dialogs.md) | ADR 0108: Operator Result Summary in Dialogs (`runOperatorTask` + onResult) |
| 0109 | [`0109-shared-crs-selector.md`](0109-shared-crs-selector.md) | ADR 0109: Shared CRS Selector Widget (C5) |
| 0110 | [`0110-batch-processing-rs-operators.md`](0110-batch-processing-rs-operators.md) | ADR 0110: Batch Processing Supports RS Operators |
| 0111 | [`0111-dialog-grid-preflight.md`](0111-dialog-grid-preflight.md) | ADR 0111: Dialog-Level Grid Preflight for Multi-Raster Operators |
| 0112 | [`0112-mcp-lineage-query.md`](0112-mcp-lineage-query.md) | ADR 0112: MCP/Agent Provenance Queries (`get_lineage`) |
| 0113 | [`0113-batch-parameter-overrides.md`](0113-batch-parameter-overrides.md) | ADR 0113: Batch-Processing Parameter Overrides for RS Operators |
| 0114 | [`0114-radiometric-state-metadata.md`](0114-radiometric-state-metadata.md) | ADR 0114: Radiometric State Metadata and Change-Detection Comparability |
| 0115 | [`0115-change-detection-statistical-threshold-mmu.md`](0115-change-detection-statistical-threshold-mmu.md) | ADR 0115: Change Detection Statistical Threshold and Minimum Mapping Unit |
| 0116 | [`0116-change-detection-dialog-alignment.md`](0116-change-detection-dialog-alignment.md) | ADR 0116: Change-Detection Dialog Aligned with the Backend |
| 0117 | [`0117-execution-estimates.md`](0117-execution-estimates.md) | ADR 0117: Execution-Resource Estimates in Agent Metadata |
| 0118 | [`0118-batch-qgis-parameters.md`](0118-batch-qgis-parameters.md) | ADR 0118: Batch-Processing QGIS Algorithm Parameters |
| 0119 | [`0119-review-remediation-round2.md`](0119-review-remediation-round2.md) | ADR 0119: Review Remediation Round 2 (Slices 52–60) |
| 0120 | [`0120-agent-ready-atomic-architecture.md`](0120-agent-ready-atomic-architecture.md) | ADR 0120 — Agent-Ready Atomic Algorithm Architecture |
| 0121 | [`0121-agent-interaction-layer.md`](0121-agent-interaction-layer.md) | ADR 0121 — Agent Interaction Layer |
| 0122 | [`0122-pi-spatial-intelligence-layer.md`](0122-pi-spatial-intelligence-layer.md) | ADR 0122: Pi-Based Spatial Intelligence Layer |
| 0123 | [`0123-workflow-engine-v2.md`](0123-workflow-engine-v2.md) | ADR 0123: Workflow Engine 2.0 (State Lifecycle, Deterministic Cache, Recovery, and Artifact GC) |
| 0124 | [`0124-per-operator-determinism-grades.md`](0124-per-operator-determinism-grades.md) | ADR 0124: Per-Operator Determinism Grades for Parallel Execution |
| 0125 | [`0125-temporal-workspace.md`](0125-temporal-workspace.md) | ADR 0125: Temporal Workspace — A DataManager-Owned Collection Record |
| 0126 | [`0126-obia-gui-operator-convergence.md`](0126-obia-gui-operator-convergence.md) | ADR 0126: Converge the OBIA GUI onto the rs:obia_* Operator Seam |
| 0127 | [`0127-mapspec-declarative-cartography.md`](0127-mapspec-declarative-cartography.md) | ADR 0127: MapSpec — Declarative Cartographic Document |
| 0128 | [`0128-spatial-scientist-contracts.md`](0128-spatial-scientist-contracts.md) | ADR 0128: Spatial Scientist 3.0 — Structured Agent Contracts & Capability Surfaces |
| 0129 | [`0129-workspace-governance-3.md`](0129-workspace-governance-3.md) | ADR 0129: Project Workspace, Data Governance & Reproducibility Platform 3.0 |
| 0130 | [`0130-scientific-algorithms-foundation-4.md`](0130-scientific-algorithms-foundation-4.md) | ADR 0130: Scientific Algorithms & Processing Foundation 4.0 |
| 0131 | [`0131-schema-driven-operator-ui.md`](0131-schema-driven-operator-ui.md) | ADR 0131: Schema-Driven Operator UI & Thin-Client Continuance (UX 4.0, Milestones B/C) |
| 0132 | [`0132-unified-task-result-surface.md`](0132-unified-task-result-surface.md) | ADR 0132: Unified Task & Result Surface (UX 4.0, Milestones D/E) |
| 0133 | [`0133-design-tokens-a11y.md`](0133-design-tokens-a11y.md) | ADR 0133: Design Token Layer & QSS Parity Contract (UX 4.0, Milestones F/G) |
| 0134 | [`0134-dataset-identity-versioning-store.md`](0134-dataset-identity-versioning-store.md) | ADR 0134: Dataset Identity, Versioning & Store |
| 0135 | [`0135-sample-annotation-label-ontology.md`](0135-sample-annotation-label-ontology.md) | ADR 0135: Sample, Annotation & Label Ontology Model |
| 0136 | [`0136-deterministic-splits-leakage-policy.md`](0136-deterministic-splits-leakage-policy.md) | ADR 0136: Deterministic Splits & Leakage Policy |
| 0137 | [`0137-experiment-run-identity-metrics-comparison.md`](0137-experiment-run-identity-metrics-comparison.md) | ADR 0137: Experiment/Run Identity, Metrics & Comparison |
| 0138 | [`0138-lineage-environment-reproduction-bundle.md`](0138-lineage-environment-reproduction-bundle.md) | ADR 0138: Lineage Graph, Environment Capture & Reproduction Bundles |
| 0139 | [`0139-remote-io-cache.md`](0139-remote-io-cache.md) | ADR 0139: Remote I/O, Range Access & Cache Taxonomy (5.0) |
| 0140 | [`0140-export-conversion-policy.md`](0140-export-conversion-policy.md) | ADR 0140: Export / Conversion Policy & Fidelity Negotiation (5.0) |
| 0141 | [`0141-io-error-model.md`](0141-io-error-model.md) | ADR 0141: I/O Error Model & GDAL Error Hygiene (5.0) |
| 0142 | [`0142-model-runtime-platform-7.md`](0142-model-runtime-platform-7.md) | ADR 0142: Model Runtime & Multimodal Inference Platform 7.0 |
| 0143 | [`0143-workflow-experiment-auto-recording.md`](0143-workflow-experiment-auto-recording.md) | ADR 0143: Workflow → Experiment auto-recording bridge |
| 0144 | [`0144-execution-plane-8.md`](0144-execution-plane-8.md) | ADR 0144: Execution Plane 8.0 — Indexed Admission, Worker Containment, Fail-Closed Resume & Cache Identity |
| 0145 | [`0145-harness-9.md`](0145-harness-9.md) | ADR 0145: Spatial Scientist Harness 9.0 — Typed Actions, Honest Plans, Bounded Repair |
| 0146 | [`0146-labspec.md`](0146-labspec.md) | ADR 0146: LabSpec — Data-Driven Lab Specifications |
| 0147 | [`0147-offline-classroom-bundle.md`](0147-offline-classroom-bundle.md) | ADR 0147: Offline Classroom Bundle — Deployment & Batch Grading Contract |
| 0148 | [`0148-spectral-intelligence-platform.md`](0148-spectral-intelligence-platform.md) | ADR 0148: Structured Spectral Artifacts, Library-Driven Operators and the Complete MNF Chain |
| 0149 | [`0149-workflow-compiler-10.md`](0149-workflow-compiler-10.md) | ADR 0149: Scientific Workflow Compiler 10.0 — Typed WorkflowIR, Static Analysis & Contract-Driven Repair |
| 0150 | [`0150-lab-auto-grading.md`](0150-lab-auto-grading.md) | ADR 0150: Lab Auto-Grading — Known-Answer Teaching Scores |
| 0151 | [`0151-unified-rs-terminology-contract.md`](0151-unified-rs-terminology-contract.md) | ADR 0151 — Unified bilingual terminology contract (RS glossary as single source) |
| 0152 | [`0152-lab-report-schema.md`](0152-lab-report-schema.md) | ADR 0152: Lab report schema (`sicnu.labreport.v1`) and the desktop lab recording surface |
| 0153 | [`0153-offline-degradation-contract.md`](0153-offline-degradation-contract.md) | ADR 0153: Offline Degradation Contract for Transport-Dependent Tests |
| 0154 | [`0154-capability-relation-graph.md`](0154-capability-relation-graph.md) | ADR 0154: Capability Relation Graph & Operator Capability Catalog (D8) |
| 0155 | [`0155-lab-copilot-teaching-constraint.md`](0155-lab-copilot-teaching-constraint.md) | ADR 0155: Lab Copilot — The Teaching Constraint Is a Code-Level Gate |
| 0156 | [`0156-spectral-library-material-priors.md`](0156-spectral-library-material-priors.md) | ADR 0156: Built-in Spectral Library and the Material-Prior Contract |
| 0157 | [`0157-cn-product-adapters.md`](0157-cn-product-adapters.md) | ADR 0157: Chinese Satellite Product Adapters (GF / ZY-3 / HJ-1 CCD) |
| 0158 | [`0158-radiometric-physics-state-system.md`](0158-radiometric-physics-state-system.md) | D13 · ADR 0158 — Radiometric Physics State System (FSM contract) |
| 0159 | [`0159-geometric-registration-workbench.md`](0159-geometric-registration-workbench.md) | ADR 0159: Geometric Registration Workbench — GCP Analysis, Closed-Form Transforms, TPS, RANSAC Matching, Resampling Pipeline & Pan-Sharpening |
| 0160 | [`0160-multimodal-registration.md`](0160-multimodal-registration.md) | ADR 0160 — Multimodal Registration & Geometric Accuracy (F13) |
| 0161 | [`0161-spatiotemporal-datacube-timeline.md`](0161-spatiotemporal-datacube-timeline.md) | ADR 0161: Spatiotemporal Data-Cube Tiling Protocol & Timeline Event-Stream Contract (Temporal Phenology Timeline Studio) |
| 0162 | [`0162-workflow-ir-v2-and-dag-engine.md`](0162-workflow-ir-v2-and-dag-engine.md) | ADR 0162 — Workflow IR 2.0, DAG Engine & Visual Pipeline Designer (D17) |
| 0163 | [`0163-spectral-intelligence-11.md`](0163-spectral-intelligence-11.md) | ADR 0163 — Spectral Intelligence 11.0: local RX, sparse unmixing, hybrid similarity, endmember analysis |
| 0164 | [`0164-lab-sample-foundry-manifest-contract.md`](0164-lab-sample-foundry-manifest-contract.md) | ADR 0164: Lab Sample Foundry Manifest, Spec-Intake and Truth Contract |
| 0165 | [`0165-data-foundation-12.md`](0165-data-foundation-12.md) | ADR 0165: Data Foundation 12.0 — Version Tags, Scale Cursors, Retention and Bundle Import |
| 0166 | [`0166-offline-labs-registry-and-classroom-safety-13.md`](0166-offline-labs-registry-and-classroom-safety-13.md) | ADR 0166: Offline Labs Registry, Canonical Lab Identity and Classroom CSV Safety 13.0 |
| 0167 | [`0167-spectral-intelligence-13.md`](0167-spectral-intelligence-13.md) | ADR 0167 — Spectral Intelligence 13.0: TCIMF/OSP detectors, independent background raster, edge-preserving fusion, library consolidation |
| 0171 | [`0171-model-runtime-13-ensemble-execution.md`](0171-model-runtime-13-ensemble-execution.md) | ADR 0171 — EO Model Runtime 13.0: ensemble execution semantics |
| 0172 | [`0172-unified-scientific-verifier.md`](0172-unified-scientific-verifier.md) | ADR 0172 — Unified Scientific Verifier (RS14-10) |
| 0174 | [`0174-process-aware-experiment-grader.md`](0174-process-aware-experiment-grader.md) | ADR 0174 — Process-aware Experiment Grader |
| 0175 | [`0175-evidence-first-agent-session.md`](0175-evidence-first-agent-session.md) | ADR 0175: Evidence-first Agent Session — one bounded, auditable loop |
| 0176 | [`0176-teaching-autonomy-ladder.md`](0176-teaching-autonomy-ladder.md) | ADR 0176 — Teaching Autonomy Ladder: the L0–L5 Gate Is Code, Before the Action |
| 0177 | [`0177-workflow-durability-crash-lock-cache.md`](0177-workflow-durability-crash-lock-cache.md) | ADR 0177: Workflow Durability — Crash Windows, Lock Semantics, Cache-Seeding Gate |
| 0178 | [`0178-one-canonical-json-serializer-1387.md`](0178-one-canonical-json-serializer-1387.md) | ADR 0178: One Canonical JSON Serializer — the Digest Authority (#1387) |
| 0179 | [`0179-unified-application-shell.md`](0179-unified-application-shell.md) | ADR 0179: Unified Application Shell (Desktop Workbench UX 4.0, Milestone A) |
| 0180 | [`0180-cartography-design-tokens.md`](0180-cartography-design-tokens.md) | ADR 0180: Cartography Design Tokens & Component/Template Schema v2 |
| 0181 | [`0181-data-plane-runtime-reliability-4.md`](0181-data-plane-runtime-reliability-4.md) | ADR 0181: Data Plane, Runtime, Governance & Reproducibility Reliability 4.0 |
| 0182 | [`0182-plugin-lifecycle-unload-safety-and-containment.md`](0182-plugin-lifecycle-unload-safety-and-containment.md) | ADR 0182: Plugin Lifecycle, Unload Safety & Path Containment |
| 0183 | [`0183-harness-4.md`](0183-harness-4.md) | ADR 0183: Pi Spatial Scientist & Agent Harness 4.0 |
| 0184 | [`0184-model-runtime-platform-4.md`](0184-model-runtime-platform-4.md) | ADR 0184: Model Runtime & AI Inference Platform 4.0 |
| 0185 | [`0185-geospatial-io-foundation-4.md`](0185-geospatial-io-foundation-4.md) | ADR 0185: Geospatial Data Interoperability & I/O Foundation 4.0 |
| 0186 | [`0186-mapspec-v2-composition.md`](0186-mapspec-v2-composition.md) | ADR 0186: MapSpec 2.0 — Compositional Constraints, Composition Solver & Visual Regression |
| 0187 | [`0187-remote-sensing-io-foundation-5.md`](0187-remote-sensing-io-foundation-5.md) | ADR 0187: Remote Sensing I/O & Interoperability Foundation 5.0 |
| 0188 | [`0188-workbench-command-model.md`](0188-workbench-command-model.md) | ADR 0188: Workbench Host, Selection Context and the Command Registry |
| 0189 | [`0189-resource-uri-identity.md`](0189-resource-uri-identity.md) | ADR 0189: Resource URI & Identity Model (5.0) |
| 0190 | [`0190-probe-contract-capabilities.md`](0190-probe-contract-capabilities.md) | ADR 0190: Probe Contract & Format Capability Negotiation (5.0) |
| 0191 | [`0191-product-adapter-registry.md`](0191-product-adapter-registry.md) | ADR 0191: Sensor Product Adapter Registry & Normalized Product Metadata (5.0) |
| 0192 | [`0192-multidimensional-policy.md`](0192-multidimensional-policy.md) | ADR 0192: Multidimensional Data Policy (5.0) |
| 0193 | [`0193-capability-knowledge-layer.md`](0193-capability-knowledge-layer.md) | ADR 0193: Capability Knowledge Layer & Intent Graph (Harness 7.0) |
| 0194 | [`0194-model-runtime-platform-8.md`](0194-model-runtime-platform-8.md) | ADR 0194: Model Runtime & Multimodal EO Inference Platform 8.0 |
| 0195 | [`0195-harness-8.md`](0195-harness-8.md) | ADR 0195: Spatial Scientist Harness 8.0 — Evidence-Driven Deepening |
| 0196 | [`0196-model-runtime-platform-9.md`](0196-model-runtime-platform-9.md) | ADR 0196: Model Runtime & Multimodal EO Inference Platform 9.0 |
| 0197 | [`0197-sensor-product-physics-platform.md`](0197-sensor-product-physics-platform.md) | ADR 0197: Sensor/Product Physics Platform (Registry, Generations, ImportPlan) |
| 0198 | [`0198-large-scale-execution-engine-10.md`](0198-large-scale-execution-engine-10.md) | ADR 0198: Large-Scale Execution Engine 10.0 — Tile DAG, Memory Planner, External Memory & Multi-Worker Hardening |
| 0199 | [`0199-eo-model-platform-10.md`](0199-eo-model-platform-10.md) | ADR 0199 — EO AI Model Runtime / Foundation Model Platform 10.0 |
| 0200 | [`0200-temporal-platform-10.md`](0200-temporal-platform-10.md) | ADR 0200: Temporal Platform 10.0 — Regular Calendars, Joint Change Models, Multi-Region Extraction |
| 0201 | [`0201-cn-sensor-registry-schema-2.md`](0201-cn-sensor-registry-schema-2.md) | ADR 0201: CN Sensor Registry Schema 2.0 & Extended Product Families (GF-3/4/5, ZY-1 02B/02D/02E, CBERS) |
| 0202 | [`0202-mosaic-fusion-quality-composite.md`](0202-mosaic-fusion-quality-composite.md) | ADR 0202: Large-Scale Mosaic, Fusion & Quality Composite — seamline, balancing, provenance |
| 0203 | [`0203-editing-session-authority.md`](0203-editing-session-authority.md) | ADR 0203 — Editing Session Authority |
| 0204 | [`0204-scientific-workflow-compiler-grounding-11.md`](0204-scientific-workflow-compiler-grounding-11.md) | ADR 0204: Scientific Workflow Compiler & Grounding 11.0 — Fact Model 2.0, Bounded Probes, Execution Provenance |
| 0205 | [`0205-spectral-intelligence-12.md`](0205-spectral-intelligence-12.md) | ADR 0205 — Spectral Intelligence 12.0: CEM detection, spectral-spatial fusion, library scale, coverage QA |
| 0206 | [`0206-mission-runtime-13-single-authority.md`](0206-mission-runtime-13-single-authority.md) | ADR 0206: Mission Runtime 13.0 — One Persisted Mission, One Tool Surface |
| 0207 | [`0207-workflow-durability-13.md`](0207-workflow-durability-13.md) | ADR 0207 — Workflow Durability 13.0: strong artifact identity, lineage envelope, affinity discipline |
| 0208 | [`0208-data-scale-13.md`](0208-data-scale-13.md) | ADR 0208: Data Scale 13.0 — Immutable Chunked Catalog, Path Index, Keyset Paging |
| 0209 | [`0209-scientific-inspector-ui.md`](0209-scientific-inspector-ui.md) | ADR 0209: Scientific Inspector UI — 科学状态与证据检查工作台 |
| 0210 | [`0210-experiment-debugger-14.md`](0210-experiment-debugger-14.md) | ADR 0210: Experiment Debugger — First-Divergence Localization over Recorded Run Evidence |
| 0211 | [`0211-cli-error-contract-vs-agent-envelope-adapter.md`](0211-cli-error-contract-vs-agent-envelope-adapter.md) | ADR 0211: CLI error contract vs the agent/MCP error envelope — adapter first, versioned bump later |
| 0212 | [`0212-result-lattice-shared-algebra.md`](0212-result-lattice-shared-algebra.md) | ADR 0212: The shared result lattice — converging the algebra, not the nouns |
| 0213 | [`0213-run-history-record.md`](0213-run-history-record.md) | ADR 0213: Run history — persisted cross-session run records at the TaskCenter terminal chokepoint |
| 0214 | [`0214-output-publish-and-convert.md`](0214-output-publish-and-convert.md) | ADR 0214 — Output publish (STAC) and export-as-convert |
| 0215 | — | 预留未用 (reserved, never issued) |
| 0216 | — | 预留未用 (reserved, never issued) |
| 0217 | [`0217-export-vault-and-mcp-http.md`](0217-export-vault-and-mcp-http.md) | ADR 0217 — Export vault (sicnu.export-vault/1) and MCP Streamable HTTP (loopback) |
| 0218 | [`0218-single-digest-and-verify-core.md`](0218-single-digest-and-verify-core.md) | ADR 0218 — Single digest implementation, single verification core, declared header privacy |
| 0219 | [`0219-session-resilience.md`](0219-session-resilience.md) | ADR 0219 — Session resilience: autosave, crash records, safe mode, recent projects, shortcut persistence (renumbered from 0213) |
| 0220 | [`0220-benchmark-label-vocabulary.md`](0220-benchmark-label-vocabulary.md) | ADR 0220: Benchmark coverage vocabulary — the truth side is authoritative |
| 0221 | [`0221-atomic-journal-graceful-recovery.md`](0221-atomic-journal-graceful-recovery.md) | ADR 0221: Torn atomic_fs journals are discarded gracefully, not failed closed |
| 0222 | [`0222-mcp-http-sessions-and-auth.md`](0222-mcp-http-sessions-and-auth.md) | ADR 0222: MCP Streamable HTTP — multiple sessions and bearer auth (opt-in network exposure) |
| 0223 | [`0223-mcp-http-scopes-rotation-origins.md`](0223-mcp-http-scopes-rotation-origins.md) | ADR 0223: MCP HTTP — per-token scopes, no-restart rotation, per-client caps, remote Origin allow-list |
| 0224 | [`0224-product-contract-rulings-2026-12.md`](0224-product-contract-rulings-2026-12.md) | ADR 0224: Product contract rulings — the 13 pending-product-ruling ledger entries resolved with provisional default readings |
| 0226 | [`0226-autosave-background-write.md`](0226-autosave-background-write.md) | ADR 0226: Autosave background write — serialize on the GUI thread, publish on a worker (lands ADR 0224 ruling #12(c), closes UI3-02-F13) |
| 0227 | [`0227-mcp-http-headless-execution.md`](0227-mcp-http-headless-execution.md) | ADR 0227: MCP HTTP — headless task execution pinned by tests, documented run_workflow sample, remote bridge endpoints under a pinned CA, committed-output notification after provenance |
| agent | [`agent-atomic-audit.md`](agent-atomic-audit.md) | ADR 0121 / Agent Atomic Audit: Algorithm Atomicity Audit & Primitive Decomposition |

## Related survey assets (review/r6, 2026-12-03 census)

The 12-03 full-tree survey lives in `review/r6/`; its four censuses are the
authoritative inventories behind this ledger:

- [`review/r6/census-models.md`](../../review/r6/census-models.md) — `models/*/model.json` vs generator manifests (WP-E).
- [`review/r6/census-operators.md`](../../review/r6/census-operators.md) — macro-registered vs explicit operator registry (WP-A).
- [`review/r6/census-vocabulary.md`](../../review/r6/census-vocabulary.md) — operator/capability/intent/tool/recipe/docs vocabularies (WP-B).
- [`review/r6/census-bench-corpus.md`](../../review/r6/census-bench-corpus.md) — `data/agent/bench` digest-pinned corpus (WP-C).
- [`review/r6/DECISIONS.md`](../../review/r6/DECISIONS.md) / [`review/r6/PR_BODY.md`](../../review/r6/PR_BODY.md) — survey dispositions.
