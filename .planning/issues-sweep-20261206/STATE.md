# Issue sweep 2026-12-06/07 — handoff state (switch-machine ready)

Goal: dispose every finding in the 34 open swarm-review umbrellas
(#1930–#1954, #2159–#2172) plus #1682 / #1751 / #1800.

## Where things stand

- **W4-17/W4-28 complete**: app dialogs/display hardening (43 rows) and
  dataset-store/annotation/sample/split/WKT correctness (23 rows) are disposed;
  narrow regression lanes `test_app_swarm_w4_17` and `test_data_swarm_w4_28`
  pass locally.

- **W4-16/W4-19..W4-22/W4-25/W4-27/W4-29/W4-52 complete**: nine second-wave
  production clusters (295 rows) are disposed across app classification,
  georeferencer, widgets/panels/pipelines, contracts/core, data governance,
  experiment reproducibility, verifier adapters, and workflow durability. Their
  narrow regression lanes all build and pass locally.

- **W4-23 complete**: workbench shell/commands, mission/model/history,
  provenance/scientific/selection, and temporal projection correctness (45 rows)
  are disposed. The source-contract regression lane passes and every edited
  translation unit was object-compiled individually.

- **Phase 1 (merged)**: PR #2261 merged into master as `2ce21996` — 76
  dispositions, plus repairs of three pre-existing master reds (surface
  snapshot, D8 capability sidecar, cli_outputs partial export) and the
  i18n translations.
- **Phase 2 (branch `track/issues-all-20261207`)**: 10 clusters complete and
  committed — W1-04, W1-05, W1-07, W1-08, W1-09, W1-10, W1-11, W1-12
  (127 findings) plus W1-14 (data, 17) and W1-15 (dataset, 14) resumed from
  the WIP handoff and re-verified (158 findings dispositioned; every cluster
  has a ledger in `ledgers/` with a `.done` marker).
- **W1-14/15 handoff resolved**: the interrupted edits were re-read against
  the regenerated briefs, the missing findings were implemented (relink
  fail-closed, remote-locator cleanup, annotation tip, leakage pair dedupe/
  budget, patch NoData modes + random cap, promotePair source guard), and
  regression suites `tests/test_data_swarm_w1_14.cpp` /
  `tests/test_data_swarm_w1_15.cpp` were added (plus cases in
  `test_workspace_services`, `test_virtual_raster_preflight`,
  `test_split_leakage`).
- **Continuation (stacked branch `track/issues-w1-16-20261207`)**: W1-16
  (experiment/explain, 18 findings) complete — 15 fixed (seed-summary
  population grouping, strict evaluation-protocol types, secret redaction
  before recursion, lineage existence marker, missing-fingerprint honesty,
  determinism/metrics/result identity on import, capsule export content
  gate, divergence rule-id guard, CSV formula/CR guard, 2^64 seed bounds,
  never-throws directory scans) and 3 already fixed upstream (#2007 /
  #R33-T04). New suite: `tests/test_mixed_swarm_w1_16.cpp`.
- **W1-17 complete on the same branch**: 3/3 fixed — fault transforms refuse
  identity/zero-mutation no-ops, GdalDatasetGuard::reset() reports close
  failures and the translate/warp/makeCog publish paths treat them as write
  failures, and checkResamplingPolicy is wired into translate/warp/overviews.
  New suite: `tests/test_mixed_swarm_w1_17.cpp`.
- **W1-34 complete**: fused-chain head fingerprints include every stage's
  params, the worker-frame soft-timeout latch resets per call, projected cell
  sizes convert linear units to metres, and a failed georeference setter drops
  the dataset/file instead of returning a half-built output.
- **W1-32 complete**: the feature-cube sidecar locator is constrained to an
  adjacent conventional name and a 4 MiB read bound, and FeatureBand::band is
  validated against the raster band count (not the feature-list length).
- **W1-25 complete**: solar cadence is bounded before track generation, the
  DEM halo reads the real 1-pixel neighbourhood (no seams at internal tile
  boundaries), and zonal CSV failures are detected via the text-stream/QFile
  status instead of publishing a truncated file.
- **W1-01/W1-02 complete**: the census coverage line counts only truly
  covered rows (a missing family now moves the number), and the Pi MCP
  bridge forwards the non-secret Windows system variables (SYSTEMROOT,
  WINDIR, COMSPEC, PATHEXT, …).
- **W1-18 complete (geospatial fabric, stacked branch
  `track/issues-w1-18-20261207`)**: 18 findings — 12 fixed, 6 already fixed
  upstream. Catalog pages honor maxRecordsPerPage and surface
  skipped/unreadable/truncated walk health; the link-following walk carries
  depth and marks the visited cap; malformed intent arrays refuse instead of
  degrading to unfiltered queries; EO/multidim spatial slices refuse
  zero-scale and out-of-grid maths; cross-CRS negotiation refuses mixed
  authids (and the refusal is no longer swallowed as an unreadable-asset
  probe error); cube window bounds use overflow-safe subtraction; window
  execution prices/reports origin source bytes; the mirror refuses corrupt
  manifests, caps its manifest at the reader's 64 MiB/200k-entry contract,
  and georeferences chunks at the clamped source-window origin. New suite:
  `tests/test_geospatial_swarm_w1_18.cpp` (13 cases).
- **W1-19 complete (geospatial io/metadata/products, same stacked branch)**:
  16/16 fixed — COG option keys replace case-insensitively; metadata patch
  read-back compares NaN/Inf numerically and color interpretations by GDAL
  enum; the stage sweep never removes a live transaction's companion
  (even when its name is itself staged-shaped); canonical metadata JSON and
  errors use display paths and redact credential-bearing SUBDATASET lines;
  multidim inspection fills CRS (indexing-variable/data-variable SRS) and
  bounded variable attributes; CF unit counts scale resolved instants;
  bounded axes refuse coordinate resolution; the probe fallback restores
  the declared HTTP timeouts and nested remote VSI payloads enter the #809
  scope; CN per-band enumeration refuses an absent TIFF and bare relative
  filenames resolve siblings; Sentinel-1/2 climb to their SAFE roots and an
  unparseable S2 MTD degrades the verdict; RasterWriter gates Int8 range.
  New suite: `tests/test_geospatial_swarm_w1_19.cpp` (13 cases, netCDF
  fixtures).
- **W1-20 complete (remote/STAC/atomic-fs/help, same stacked branch)**:
  15 findings — 12 fixed, 3 already fixed upstream. Redirect hops no longer
  shadow the final answer's Content-Type/Length; egress-refusal hop chains
  use display URLs; the offline GDAL backstop denies by exact filename (an
  extension allowlist was bypassable); DNS-pin entries bracket IPv6 hosts
  and addresses; cache identity refresh invalidates blocks on a changed
  validator/size; the disk clear uses separate error codes; revalidation
  compares only LIVE captured validators; safe-remote-open messages redact
  credentials; canonicalToStacItem reprojects projected extents to WGS84;
  a failed group rollback keeps its journal and a new generation removes
  stale target sidecars; operator help tolerates foreign-typed schema
  members. New suite: `tests/test_mixed_swarm_w1_20.cpp` (8 cases).
- **W1-22 complete (rs operators, same stacked branch)**: 18 findings — 13
  fixed, 2 already fixed upstream, 2 intended, 1 duplicate. `apply_mask`
  promotes the output dtype when NoData is unrepresentable; automatic change
  thresholds refuse a variance-free magnitude and output closes check
  CPLErr; MNF registers its close-first hook before the error-out create;
  OBIA classify refuses sparse UInt32 label ids before the dense allocation
  (P1 heap OOB) and foreign-typed segmentClasses; obia_label validates the
  label grid/CRS; hierarchy parents CSV is published atomically with write
  checks; post-classification change reports an unknown area basis instead
  of a fabricated 30 m cell; quality mosaic checks the output close and
  hoists the per-pixel scratch vector; radiometric calibration removes an
  output whose state stamp failed; proximity keeps mask NoData as NoData.
  New suite: `tests/test_mixed_swarm_w1_22.cpp` (7 cases).
- **W1-23 complete (SAR/registration operators, same stacked branch)**: 18
  findings — 16 fixed, 1 already fixed upstream, 1 false positive. Recode
  refuses fractional labels and bounds target ids; register_images requires
  a georeferenced reference and scales both rotation terms on decimation;
  RX needs two background pixels; coregister validates minPeakRatio in
  [1,10] (default 1.2); polsar's explicit branch honors assumeReciprocity;
  speckle validates every band's geocode state when band=0; topographic
  phase's transform is RAII; terrain flatten rejects non-finite heading/look
  azimuth; terrain masks stamps only explicit geometry and rejects NaN
  aliases; unwrap validates the provider timeout; sparse unmixing guards
  both outputs from create through close; spectral derivative validates
  explicit wavelengths. New suite:
  `tests/test_operators_swarm_w1_23.cpp` (12 cases).
- **W1-24 complete (spectral/temporal operators, same stacked branch)**: 18
  findings — 17 fixed, 1 already fixed upstream. MF/ACE gets the CEM-family
  minimum-sample floor; inline spectral tables honor kMaxCells; resample
  bounds both wavelength axes and its tile working set; unmixing reports
  unknown QA as null; stack_register refuses malformed JSON-string params;
  temporal anomaly refuses min_observations < 2 and oversized tiles;
  provenance rasters are grid/CRS checked and an explicit band override no
  longer demands the role metadata; decompose/harmonic guards price their
  real buffer sets; extract_regions bounds total geometry; region features
  use the model's degrees of freedom and NaN on unusable fits and escape
  CSV ids; regularize enforces ascending times; SAR fusion applies band
  scale/offset; seasonal-breaks bootstrap uses the same estimator as
  break_mag. New suite: `tests/test_operators_swarm_w1_24.cpp` (7 cases).
- **W1-26 complete (model runtime, same stacked branch)**: 18 findings — 13
  fixed, 2 already fixed upstream, 2 duplicates, 1 unverifiable (truncated
  catalog claim outside owned files). Detection accumulation is bounded per
  batch; the plan dtype gate checks exactly the fed bands and mirrors the
  multi-input feed-count/dynamic-frame refusals; the ensemble enforces its
  own EO contract and detection override bounds and tallies vote classes;
  publish orphan-recovery checks every remove/rename; FlightGuard unlocks
  before finishing an aborted flight (no self-deadlock); cv::dnn named
  inference forwards only the requested heads in order; OpenVINO GPU reports
  an honest plugin device; provenance docs match the identity/digest
  contract; a python-worker replay crash marks the session permanently dead;
  TensorRT refuses CPU resolutions. New suite:
  `tests/test_operators_swarm_w1_26.cpp` (4 cases).
- **W1-27 complete (runtime scene lane + planner chain, same stacked
  branch)**: 18/18 confirmed and fixed. classifyScene packs the HWC scene
  into the 4-D NCHW contract and reduces the 4-D head through explicit N-D
  indexing; an all-NoData scene refuses classification; feather blending
  refuses mask_threshold; the morphology pass owns its source via RAII and
  checks the destination close; single-input runs record the feed
  fingerprint; heterogeneous heads validate their own class counts;
  FeatherAccumulator refuses a >2 GiB working set; readBipWindow uses
  int64 window ends; mean_std refuses non-positive std on all three lanes;
  quality masks are geotransform-checked; per-input pads must match the
  global pad; headUncertainty honours probability vs logit semantics; every
  temporal frame is dtype- and sentinel-checked. The planner now wires the
  alignment step into calibration (and into analysis only for aligned
  assets that skipped calibration, never mixing domains), and candidate
  ranking reads goal.quantity/subject as a tiebreak inside a cost class
  (cost stays ahead so a token hit cannot promote a costlier gappy
  candidate; modality filtering is deferred to a cross-file capability
  change). New suite: `tests/test_mixed_swarm_w1_27.cpp` (13 cases); the
  existing feather uncertainty expectation was updated to probability
  semantics.

- **W1-28 complete (plugin framework/host, layer tree, preflight mirror,
  same stacked branch)**: 14 findings — 12 fixed, 1 duplicate, 1 already
  fixed upstream. Agent-tool executors and stored model factories are
  first-owner-wins (a later plugin cannot substitute another plugin's
  execution code); the execution barrier resets its drainer count on a
  successful unload and refuses a reload that races an active drain; the
  model-runtime bridge materializes non-continuous inputs and validates the
  plugin's output buffer before cloning; binary-registered operator adapters
  keep their precomputed id and no longer treat a missing ensureLoaded hook
  as unavailable; unattached plugin menu actions are deleted by the host; a
  non-object delegate payload cannot kill the UI delivery thread; every
  host-side Ok reply root is shape-gated before indexing (load report,
  ui.invoke, operator proxy); model runtimes are addressed by a
  (framework, model, artifact) session handle instead of framework alone;
  the worker's serve loop refuses a non-object params root typed; the
  layer-tree plugin unload installs an empty model instead of passing
  nullptr to the dereferencing API; and a dangling extends chain / missing
  family default flags the capability entry's policies as unconsultable
  (typed unknown in the rules) without poisoning the projection. Host-side
  manifest-declaration validation and a dedicated dropped-inheritance field
  remain cross-file (plugin_runtime_host.cpp / provider.h are read-only).
  New suite: `tests/test_mixed_swarm_w1_28.cpp` (8 cases).

- **W1-30 complete (processing algorithms, same stacked branch)**: 18
  findings — 13 fixed, 4 already fixed upstream, 1 false positive.
  Registration quality reports signed post-fit residuals (H·src − dst) from
  an inlier-refitted homography instead of the displacement-minus-median
  trend, and local support is grid-bucketed (O(n)); calibration no longer
  synthesises B<i> names and refuses an un-mappable metadata band range;
  declared-but-unrecognized/derived/conflicting SAR states are not
  backscatter power; a reflectance stamp is withheld from mixed
  thermal/QA/SCL band selections; MODIS sinusoidal georeferencing refuses
  in-place output and publishes through staging; spectral-library writes
  use QSaveFile; ROI windows are capped at 4e7 pixels and self-intersecting
  polygons count each covered pixel once; the external unwrap provider
  catches allocation/exception failures into its status contract;
  terrainFlattenRaster uses the shared terrainGeometry layover/shadow
  classes and always NaN-marks them (applyShadowMask only gates the mask
  band); InSAR pair truth checks each acquisition against its own orbit
  window (repeat-pass pairs pass). PolSAR's 2/3 volume convention is the
  Freeman-Durden matrix reparameterised (false positive). The pair-network
  duplicate overlap check is a cross-file follow-up
  (sar_pair_network.cpp is not owned here). New suite:
  `tests/test_processing_swarm_w1_30.cpp` (9 cases); the pre-existing
  registration and pair-truth expectations were updated.

- **W1-31 complete (temporal/terrain/TPS, same stacked branch)**: 16
  findings — 11 fixed, 3 already fixed upstream, 1 unverifiable (truncated
  performance claim with no report chunk). Unmixing normalizes the normal
  equations by the mean Gram diagonal with a relative ridge (small-scale
  endmembers recover their true abundances) and reuses the VCA projection
  buffer; positional band fallback returns 0 when a role has no in-range
  slot (swir2 no longer collides with swir1 on 5-band stacks); seasonal-break
  pruning uses a finite unfittable sentinel and never trades a fittable
  layout for an unfit one; STAC asset selection scores analysis bands and
  excludes qa/scl/aot/wvp/visual with an optional explicit assetKey, and
  "dem" matches tokens not substrings; collection fingerprints append
  instead of overwriting other raster inputs; dInfReceiver bounds its input
  and routes edge facets to the in-grid base; a direction-less geomorphon
  cell is NoData, not flat; horizon sectors use the effective 360/sectors
  width and report centres; the TPS bending energy is 8π·WᵀKW and fit() is
  capped at 2048 control points. tps_interpolator.h (read-only) still
  documents the old 16π formula and the MCP STAC tool does not yet expose
  assetKey — cross-file follow-ups. New suite:
  `tests/test_processing_swarm_w1_31.cpp` (9 cases).

- **W1-33 complete (processing framework, same stacked branch)**: 18
  findings — 15 fixed, 3 already fixed upstream. The blocking agent-plan path
  reports a waitForPipeline timeout as a typed failure (never success) and
  drops async results whose context object died; AlgorithmEngine provider
  registration is first-wins; sidecar filenames sanitize path characters and
  disambiguate non-injective/case-folded collisions; local inputs that exist
  but cannot be opened are preflight blockers; an explicit property
  required:false overrides the root list; fused NDVI subtracts the declared
  numeric offset; the local worker applies the shared frame-shape gate;
  postProcess cancellations keep their typed cancelled classification; the
  P1 unresolved-placeholder failure defers to markTaskFailed (descendants
  cascade, callbacks fire); submitPipeline re-checks shutdown under the
  lock; auto-retry retires the dead job id and drops its staged launch; the
  cancel watchdog/stranded paths rerun admission; chained fingerprints keep
  one producer reference per placeholder occurrence. New suite:
  `tests/test_processing_swarm_w1_33.cpp` (5 cases).

- **W1-35 complete (GDAL/OTB/QGIS provider wrappers, same stacked
  branch)**: 18 findings — 14 fixed, 1 already fixed upstream, 1 duplicate,
  2 unverifiable (truncated R1 titles). gdaldem exposes -s/-z; rasterize
  stamps the template CRS with -a_srs; warp/rasterize transform
  CRS-suffixed extents into the destination CRS and refuse untransformable
  values (bare numeric extents keep the legacy mapping without a CRS);
  gdal wrapper FileDestinations are always rewritten (stale outputs cannot
  pass); generic-CLI failures carry a bounded captured stdout/stderr tail;
  OTB ExtractROI transforms its extent to the image CRS and refuses an
  unparseable one; Haralick emits the required -texture; segmentation
  refuses the mutually-exclusive vector+raster request; hillshade declares
  NaN NoData, fails on invalid DEM blocks and publishes through staging
  (raster_clip too); reproject refuses a missing CRS instead of silently
  copying coordinates; merge_bands checks CRS and grid; difference and
  distance-matrix guard one-sided CRS; distance-matrix ID fields resolve
  once and refuse a missing name. New suite:
  `tests/test_processing_swarm_w1_35.cpp` (5 cases). Remaining read-only
  wrappers (native_clip_raster, raster_resample, atmospheric correction,
  six vector algorithms, otb_tool_wrapper, gdal_grid) still need the same
  guards cross-file.

- **W1-37 complete (python isolated/SDK, recipes, trace, science context,
  same stacked branch)**: 17 findings — 9 fixed, 4 already fixed upstream,
  4 deferred with concrete proposals. Python algorithm registration is
  first-owner-wins (builtin/shared ids refused before the sink; unload
  releases only own ids); the bridge unbinds its IPC server immediately on
  worker loss; a server-less acquired node is released; the pool no longer
  restores a stale isBusy after a backoff-time unload; recipe compilation
  emits only asset-vocabulary modalities (legacy theme values normalized in
  the router; lab05 artifacts regenerated); Trace's sink/mutex live on a
  never-destroyed holder and publish re-checks enabled under the lock; the
  capability router treats an unknown modality as typed unknown (conflict
  verdicts keep precedence); the recipe router drops zero-score matches for
  any signal and stops excluding unknown/thermal assets. Deferred: IPC
  server thread-safety, async worker start, SDK progress/cancel plumbing and
  the broker lock-scope restructure (proposals recorded in the ledger). New
  suite: none separate — recipe/science-context/trace/python-channel suites
  cover the changes.


- **W2b-06 complete (cartography hist/processing/gui, same stacked
  branch)**: 6 findings — 3 fixed, 3 cross-file. The raster map tip
  template loads as plain text (verbatim round-trip, fixes the P1) and
  vector geometry statistics fetch no attributes and bound the walk with
  an explicit sample note. Cross-file: TokenSetRegistry loadProblems,
  AlgRunnerTask caller-context transfer (header owned elsewhere) and the
  history provider stub. New suite: `tests/test_mixed_swarm_w2b_06.cpp`
  (2 cases).
- **W2b-05 complete (pi E2E/checkpoint, same stacked branch)**: 2
  findings — 1 fixed, 1 cross-file. The restart-durable E2E now probes
  both build-dev and build for surface_mcp_host. The checkpoint
  protocol/migrate/redaction suites still need CI/CMake registration
  (cross-file). New suite: `tests/test_buildci_swarm_w2b_05.cpp` (2 cases).
- **W2b-04 complete (model manifest, same stacked branch)**: 1 finding
  fixed. The yolo-airplane template declares a 640x640 fixed input,
  resize to_input and a full xywh_objectness detection contract. The
  yolo-building twin needs the same fields (cross-file). New suite:
  `tests/test_buildci_swarm_w2b_04.cpp` (1 case).
- **W2b-03 complete (capability sidecars and sensor profiles, same
  stacked branch)**: 15 findings — 14 fixed, 1 cross-file. The change,
  feature-stack, interferogram, segment-stats and topographic-correction
  sidecars require a shared grid; detect publishes a GPKG vector;
  image-enhancement is streaming/large-raster safe; piecewise contrast
  points are numeric; proximity documents pixel distances (CRS failure
  mode removed); resample remedies name the resampling parameter;
  threshold/zonal summaries match the real operators; CBERS uses INPE
  band numbers (MUX B5-B8, WFI B13-B16 at 73 m, PAN B10) and the
  fabricated Gaofen FWHM values are gone. Cross-file: the custom-tool id
  rename needs its manifest test. New suite:
  `tests/test_buildci_swarm_w2b_03.cpp` (4 cases).
- **W2b-02 complete (cartography/help/lab data, same stacked branch)**:
  13 findings — 11 fixed, 2 cross-file. Chart bar variants write
  defaults.chart.kind; the DEM style declares a percentile stretch; the
  poster no longer recommends an unplaced chart; the A3L vegetation
  template explicitly places chart.profile (and shortens the legend); the
  dark print variant carries a full light palette; help key parameters
  match operator schemas (numComponents, input/expression/output,
  bands/method, cosine/c_correction/minnaert); lab12 gained six guided
  steps; lab10 data-spec is 256x256 with 86/94/171/179 stripes; lab11
  grading expects lab11_thematic_map.png; SAR grading requires
  EPSG:32648/10 m; the OBIA pipeline uses training_samples.shp with
  class_id. Cross-file: lab13/14 still need step merges and the SAR
  ground-truth generator still writes a 4326 grid. New suite:
  `tests/test_buildci_swarm_w2b_02.cpp` (5 cases).
- **W2b-01 complete (agent bench/capabilities/evals/recipes/benchmarks,
  same stacked branch)**: 22 findings — 13 fixed, 2 already fixed,
  2 cross-file, 5 deferred. The CRS-refusal case forbids map export;
  orthorectification inherits the preprocess family; knowledge-budget
  cases assert values; flood/optical-change recipes use before/after and
  lowercase input/output; mosaic+clip passes a required AOI cutline;
  terrain declares only the slope output; temporal extraction is a
  report with no map_output; lab11 preflights training samples; the owned
  fused solution expects the fused output; qa_scene_report describes the
  product it builds. Cross-file: $tmp/<subpath> fixture substitution and
  typed numeric recipe bindings (runner-side); remaining solution
  artifacts. Deferred: shadowed twin recipe cleanup (28 files cross
  cluster + loader rule), conditional index mask chaining, phenology
  chain wiring, a missing union/max operator, and benchmark verdict/
  model-selection policy. New suite:
  `tests/test_buildci_swarm_w2b_01.cpp` (6 cases).
- **W2-23 complete (vendored QGIS gui vector form/diagram/properties P2,
  same stacked branch)**: 10 findings fixed. Action names are deduplicated
  against the description column; form-layout MIME/drop paths own their
  temporary editor elements; action removal announces a valid closed
  row range; the saved reuse-last-value policy is read back (with the
  legacy integer fallback); diagram categories iterate the shortest list;
  the legend widget passes its attribute-restricted request; join editing
  removes the resolved top-level row; Save Multiple Styles reaches the
  original-style restore instead of returning mid-loop; multi-style export
  paths are rebuilt from QFileInfo instead of string replacement. New
  suite: `tests/test_gui_swarm_w2_23.cpp` (1 case).
- **W2-22 complete (vendored QGIS gui symbology/table editor P2, same
  stacked branch)**: 21 findings — 16 fixed, 1 deferred, 2 intended/false
  positive, 2 false positive. Character widgets keep >=1 column; the 2.5D
  widget defaults its renderer; renderer properties stack the dialog;
  rule counting guards unknown feature counts and the rule symbol is owned
  by its selector; style SVG export sanitizes the entity name; SVG
  parameter insertion/removal follow the model protocol and remove
  scattered rows correctly; symbol-level column checks are corrected;
  currentLayerItem guards a null item; symbols-list copies symbol-level
  properties, guards a null layer and an absent advanced menu; table
  editor clipboard imports are bounded, numeric-format lookups and
  vertical alignment are fixed, and selection row heights account for the
  header. Deferred: SymbolLayerItem's raw layer lifetime needs a
  dedicated ownership rework (proposal recorded). False positive: rule
  add-layer index arithmetic; mNumericFormats destructor already deletes
  its values. New suite: `tests/test_gui_swarm_w2_22.cpp` (3 cases).
- **W2-21 complete (vendored QGIS gui raster/sensor/settings/stac P2,
  same stacked branch)**: 14 findings — 13 fixed, 1 false positive. The
  RAT load dialog's Cancel return keeps the local flag but publishes
  nothing (no change). Paletted colour/opacity/label actions guard an
  empty selection; the RAT add-column dialog skips clamping an empty
  field list; RAT dialogs reject directly when the layer dies and the
  widget guards a missing model; the raster properties page deletes the
  replaced RAT widget; sensor widgets use the baud-rate index and no
  longer clear the found-port details; the settings proxy parents its
  source model; STAC context menus hold QPointer/QPersistentModelIndex
  guards, download lambdas hold a QPointer message bar, the thumbnail row
  counter advances once per item, open-ended temporal filters count as
  enabled, and only true rectangles are sent as bbox. New suite:
  `tests/test_gui_swarm_w2_21.cpp` (1 case).
- **W2-20 complete (vendored QGIS gui processing/ogr P2, same stacked
  branch)**: 19 findings fixed. Model link colors reject negative indices;
  pasted parameters of unknown type are skipped; the batch dialog deletes
  an unowned pre-canceled task, clears the runner pointer on cancel/
  failure and queues executeNext instead of re-entering from the task
  completion signal; DXF values and result-layer configuration guard null
  layers; the matrix widget uses string "0" cells and refuses zero-column
  input; mesh time steps are cleared before rebuilding; modeler static
  widgets and append destinations guard null state; TIN rows insert at
  the correct index, guard a missing layer and reset on clear; the CRS
  model notifies CurrentCrs; owned raster source layers are released on
  GeoPackage import; the project-name flag survives selecting an existing
  project; GRASS paths no longer accumulate /head. New suite:
  `tests/test_gui_swarm_w2_20.cpp` (2 cases).
- **W2-19 complete (vendored QGIS gui layout/map tools/mesh P2, same
  stacked branch)**: 18 findings fixed. Guides are removed bottom-up;
  layout metadata ids continue after the highest key; the marker widget
  accepts LayoutMarker; the move-content item is a QPointer; Bézier
  negative indices are refused and Poly-Bézier/undo refresh the extra
  snap layer; the duplicated NURBS undo block and control-point guard are
  consolidated; blank segments tolerate a segment starting at vertex 0;
  identify catches CRS exceptions inside its per-feature lambda; mesh
  dataset removal guards invalid state and defaults its layer pointer;
  the mesh anchor connection is unique; the stroke width dialog is
  stack-owned and its defaults initialized; the numeric format widget is
  deleted on type change; point cloud percentages guard a null layer.
  New suite: `tests/test_gui_swarm_w2_19.cpp` (3 cases).
- **W2-18 complete (vendored QGIS gui editor widgets/labeling P2, same
  stacked branch)**: 19 findings fixed. The auth dialog guards its
  not-yet-built button box; code editor replace/search pass byte lengths
  and refuse zero-length regex matches; the network logger reads
  Content-Type; editor config dialogs restore FileWidgetButton, seed the
  lowest double and guard empty selections/unordered row removal; HTML and
  QML expression bridges are reused instead of leaked per feature; the
  key-value wrapper guards a null widget; relation filtering uses
  filterExpression and bounded chain filter loops; the search menu
  reorders only with >1 action; text edit guards mForm; the history
  detail page is replaced and freed; labeling rule/callout creation
  handles ownership and a missing callout. New suite:
  `tests/test_gui_swarm_w2_18.cpp` (4 cases).
- **W2-17 complete (vendored QGIS gui canvas/dialogs/tabs P2, same stacked
  branch)**: 22 findings — 21 fixed, 1 already fixed. Legend-patch menu
  actions are menu-owned; the numeric delegate guards the cast result; OWS
  credentials use the service's lowercase key; the world-file suffix falls
  back to the save format; the DPI fallback checks windowHandle/screen;
  the options dialog guards a destroyed settings object and frees
  created highlight widgets; malformed bbox/scheme/scale inputs are
  skipped; the panel fallback dialog is stack-owned; non-file project
  URIs fill the displayed path; OSM tile counts round up; relation
  editor feature ids read as qint64; slider connections move to the
  constructors and a zero step is refused; stacked-widget minimumSizeHint
  calls the base minimum; substitution rows are replaced; symbol drops
  ignore a null symbol; tab hides/shows ignore unknown widgets; the
  point-text handler is parented; bulk-edit removal uses rowToId(i). The
  canvas destructor already tears down tools before qDeleteAll (no
  double free). New suite: `tests/test_gui_swarm_w2_17.cpp` (5 cases).
- **W2-16 complete (vendored QGIS gui widgets/dialogs P2, same stacked
  branch)**: 22 findings — 21 fixed, 1 already fixed. The M focus watcher
  tracks M; the attribute editor context applies a provided distance area
  (dead mLayer removed); updateIcon guards a missing join layer and both
  attribute-update loops bounds-check field indices; the browser cast
  result is null-checked; color ramp menu actions are owned by their menus;
  the max-label edit tests DefaultMaximum; the compound colour dialog
  clamps the scheme index; the shortcuts PDF document is RAII-owned; data
  source pages and list rows are deleted together; QgsDial connects its
  base signal once; readXml reads d_y; empty filter lists are tolerated;
  the expression builder guards a null item and reports write failures;
  validation prepares with the generated context; the external storage
  widget refuses a missing URL expression; the feature combo forwards key
  presses correctly; the field-values gatherer is deleted after join;
  malformed .ui loads are refused; the cancel-all dialog is stack-owned.
  The leftover GUI event-filter stub already returns a typed false.
  New suite: `tests/test_gui_swarm_w2_16.cpp` (4 cases).
- **W2-15 complete (vendored QGIS core vector tile P2, same stacked
  branch)**: 14 findings fixed. Mapbox Point expressions read the Y
  component; sprite zoom stops use each intermediate stop; label stops use
  the current stop's field; line-offset no longer clobbers line width; the
  raster URI writes tilePixelRatio; failed label sub-providers are
  deleted; setStyle bounds-checks its index; the matrix-set availability
  lambda captures the replacement function by value; MVT ClosePath
  tolerates an unopened ring; the ./ sprite branch is restored; VTPK
  rejects short index entries, out-of-bounds gzip ranges and non-positive
  packetSize; xyz encodeUri reads extra url_N entries from the input map.
  New suite: `tests/test_core_swarm_w2_15.cpp` (3 cases).
- **W2-14 complete (vendored QGIS core text/tiledscene/vector/symbology
  P2, same stacked branch)**: 21 findings fixed. A failed SVG subsymbol
  load upgrades without a subsymbol; vector-field layers delete a refused
  non-line symbol; the font manager keeps its write lock across directory
  installation and sanitizes the Content-Disposition file name; text
  metrics guard zero original image dimensions; curved placement refuses
  an empty line; Cesium fixes the fetch comma operator and catches JSON
  exceptions; I3S refuses a missing/zero nodesPerPage and leaves the index
  inert; glTF validates bufferView/buffer indices, strided spans and the
  truncated magic; quantized-mesh clamps zoom to 30 and rejects
  out-of-range indices/extension lengths; the tiled-scene renderer bounds
  checks vertex/texture indices and advances strided indices by three
  strides; the vector provider escapes ILIKE quotes; layer cache
  invalidation includes mFullCache; profile snap compares |delta|; vector
  tools writes errorMsg through the pointer; tools-context assignment
  clears an absent additional scope. New suite:
  `tests/test_core_swarm_w2_14.cpp` (3 cases).
- **W2-13 complete (vendored QGIS core symbology P2, same stacked branch)**:
  22 findings fixed. Categorized renderers skip null-symbol categories; the
  CptCity ramp collector only deletes items it still owns; ellipse width/DXF
  height use the right properties; point-pattern height and density-area
  expressions are wired correctly; graduated renderers fall back on unknown
  classification methods, tolerate null symbols in sizes/addClass and use a
  strict weak ordering; heatmap quality clamps to 1 and legend creation
  tolerates a null ramp; interpolated ramps clamp past-the-end indices;
  linear referencing avoids base[-1]/base[size]; SLD rotateMarker is keyed
  correctly; animated markers handle zero frame metadata; merged polygons
  skip empty parts; point displacement tolerates a null center symbol;
  point-distance multiparts get unique ids; style favourites and
  rename/tag deletion use the right maps/tables; reference parsing requires
  a value pair. New suite: `tests/test_core_swarm_w2_13.cpp` (4 cases).
- **W2-12 complete (vendored QGIS core raster/settings P2, same stacked
  branch)**: 19 findings fixed. The OpenCL hillshade program cache is locked;
  hue/saturation tolerates null feedback; multiband fetch failure frees every
  block and deduplicates the alpha band; insertRamp returns on the wrong
  table type and Discrete rows match their 7 fields; all-NoData blocks
  report no min/max (bounds + sentinel checks); the image middle-left copy
  uses the right width; raster providers reject band <= 0; the file writer
  checks each band's type and maps UInt32/Int32 correctly; raster elevation
  ranges keep negative upper bounds and match candidates case-insensitively;
  legacy resampling assigns the outer image; single-colour alpha fetches its
  own band; gray/pseudocolor SLD export tolerate null enhancement/shader;
  settings minValue is correct and removeSubRegistry removes children. New
  suite: `tests/test_core_swarm_w2_12.cpp` (5 cases).
- **W2-11 complete (vendored QGIS core providers P2, same stacked branch)**:
  18 findings — 17 fixed, 1 already fixed. ArcGIS async queries decrement the
  pending count on auth failure and curved geometry uses curveRings and flat
  multipolygon rings; the GDAL negative-scale histogram guard is already in
  place; memory rollback removes spatial-index ghosts, mesh-memory bounds use
  OR, GeoPackage exec checks its result and frees errmsg, OGR extent3D guards
  a null 2D extent, field domains are destroyed on success, wildcard regexes
  are per-pattern, createEmptyLayer releases its SRS on every path, the
  curve-polygon count is used, GPKG SQL result sets are released, sublayer
  path lookup stops at a missing group, a null created provider is reported,
  and SensorThings/VPC JSON type errors are caught per response/item. New
  suite: `tests/test_core_swarm_w2_11.cpp` (3 cases).
- **W2-10 complete (vendored QGIS core PROJ P2, same stacked branch)**: 11
  findings fixed. createFromUserInput destroys its OSR handle on both paths;
  WKT-cache writes use sCRSWktLock; the ellipsoid is parsed with its own
  +ellps regex; derived projected CRS are accepted; recent CRS fall back to
  their proj string; addUserCrs returns -1 on database failure; crsDbRecords
  re-checks its populated flag after the lock upgrade; remove/write of
  coordinate operations detach and lock; malformed custom ellipsoid strings
  keep defaults; and isDynamic checks the horizontal candidate. New suite:
  `tests/test_core_swarm_w2_10.cpp` (3 cases).
- **W2-09 complete (vendored QGIS core pal/pointcloud/processing P2, same
  stacked branch)**: 18 findings fixed. PAL empty geoms skip minmax, a zero
  search step ends line candidate generation, nearest-point distance is not
  squared, split line FeatureParts own their GEOS geometry, bar values use
  the X range, pie slices clamp category indices and totals, COPC hierarchy
  copies its page position before re-unlocking and parses only received
  bytes, the EPT mean guard checks "mean", LAZ header/VLR reads validate
  file lengths and offsets, edited nodes require a COPC backing index,
  exporter/undo commands handle null blocks, the RGB renderer queries the
  right channels, async stat requests are owned, toJsonSchema skips hidden
  params and emits JSON-safe enum defaults, and the DXF layer validator reads
  each list element. New suite: `tests/test_core_swarm_w2_09.cpp` (2 cases).
- **W2-08 complete (vendored QGIS core mesh/network P2, same stacked
  branch)**: 20 findings fixed. Unknown averaging methods deserialise to
  null; advanced/topological mesh triangulation failures free their p2t
  points and log; temporal capabilities keep the earliest start; mesh layer
  guards the native-face bounds, a failed provider, a null triangular mesh
  and reports the save result; per-group Z ranges keep negative upper bounds;
  trace tail length is read as double; wind-barb min/max are no longer
  swapped; virtual dataset bounds use `||`; triangle conversion returns the
  converted point; the NAM main-thread guard, redirect custom headers, the
  fetcher registry temp path and fetched() notification, the task's fetcher
  mutex, the news fetcher lifetime and numeric-format replacement deletion
  are all fixed. New suite: `tests/test_core_swarm_w2_08.cpp` (4 cases).
- **W2-07 complete (vendored QGIS core layout/maprenderer P2, same stacked
  branch)**: 17 findings fixed. Composition conversion reads the SVG start
  marker and per-frame section attributes from the right elements and guards
  page=0; layout uuid cleanup walks each multiframe's own frame list; the
  elevation profile retracts its background-task count on early return and
  its replacement cleanup no longer depends on the item's lifetime; layout
  groups skip null children; label VCenter shifts divide the full difference;
  legend atlas filtering seeds/intersects correctly; manual tables write
  every cell; the map atlas scale guard is inverted correctly; grid offsetY
  copies offsetY; item/multiframe undo restore and the layout drag-drop
  predecessor handle null/row 0; the map renderer cache readers lock; and
  erasing layer results removes its annotation entries from the R-tree. New
  suite: `tests/test_core_swarm_w2_07.cpp` (2 cases).
- **W2-06 complete (vendored QGIS core geometry/layertree P2, same stacked
  branch)**: 14 findings fixed. Empty polyhedral/TIN patches are skipped by
  snappedToGrid; SFCGAL releases validity locations and centroids, reads
  vector3 parameters as QgsVector3D, checks primitive conversions before
  dereferencing and applies translate/scale once around the right centre;
  triangle rings use a checked cast; WKB polygon reads validate the declared
  point count against the buffer before resizing; labeling uses the bottom
  margin and forwards the symbol into child rules; layer-tree filter models
  handle NodeCustom and rejected custom nodes are deleted; legend patches
  persist scaleToTargetSize. SFCGAL is OFF in this build, so those five
  fixes compile only in SFCGAL configurations (noted in the ledger). New
  suite: `tests/test_core_swarm_w2_06.cpp` (6 cases).
- **W2-05 complete (vendored QGIS core geometry P2, same stacked branch)**:
  22 findings fixed. Three-tangent circles pass the correct second point of
  the crossing line; compound/curve-polygon/polyhedral assignment replaces
  (and frees) their old parts; polyhedral/TIN supports deletePart/deleteRing;
  empty curve polygons are guarded in vertexIndexInfo and JSON export;
  asMultiPolygon owns its toPolygon result; closestPoint guards M division;
  distToInfiniteLine handles coincident points; GEOS centroid/pointOnSurface
  validate coordinates, lineLocatePoint returns -1, polygon/reshape/isValid
  error paths release their GEOS objects, and MultiCurve extrusion uses
  curveToLine; the 2D line bbox caches NaN Z; zero-length measuredLine stays
  finite; NURBS generates default knots/weights, clamps the segmentation
  tolerance and guards the weight rotate. Cross-file note: qgsmultisurface's
  JSON writer needs the same empty-shell guard (READ-ONLY here). New suite:
  `tests/test_core_swarm_w2_05.cpp` (10 cases).
- **W2-04 complete (vendored QGIS core P2, same stacked branch)**: 12
  findings fixed. Container/spacer clones keep the background colour and
  drawLine flag; the effect stack only short-circuits ForceVector when an
  effect really needs rasterization; profile export skips failed curve
  interpolations and the plot renderer copies job->context under its mutex;
  referencedVariables advances past each placeholder and the no-timezone
  preview returns a value; overlay internals append the scalar radius, clamp
  the whole result tail, serialize the counter cache and free an uncached
  materialized layer; the Google geocoder's bounds use east longitude. New
  suite: `tests/test_core_swarm_w2_04.cpp` (4 cases).
- **W2-03 complete (vendored QGIS core P2, same stacked branch)**: 21
  findings fixed. Profile create/delete validate the name before touching the
  root; ZIP extraction closes directory/traversal handles, validates stat and
  rejects short reads, and files() initialises its stat; the temporal cube
  filters NoData through bandSentinelMatches; action downloads keep only the
  header basename; annotation line symbols keep the default on a failed load
  and the rect item catches all five CRS transforms; QgsHtmlAnnotation owns
  its web page; PEM temp files are unique/restricted/traversal-safe; auth
  config parsing validates section counts, clearTables compares correctly,
  SQLite read-only upgrades with OR, erase/import paths reach their tails and
  fail closed, and NetworkProxy is its own 0x10 flag; the browser scheme regex
  and first-scan throttle are fixed; Jenks truncates its sample to what was
  filled and handles empty input; Up/Down histograms scale by height. New
  suite: `tests/test_core_swarm_w2_03.cpp` (8 cases).
- **W2-02 complete (vendored QGIS core P2, same stacked branch)**: 22
  findings fixed. Magnetic-model evaluation catches GeographicErr under the
  bool contract; map-layer models watch willBeDeleted for every tracked
  layer; the proxy model honours HasGeometry; offline editing rolls back a
  dangling BEGIN and refuses a null OGROpen datasource; GML treats
  srsDimension 0/<2 as 2D and PropertyIsLike refuses non-literal operands;
  OSRSetFromUserInput's success condition is corrected; style parsing checks
  toolMatch; the point-locator catch deletes only unconsumed RTree data;
  polymorphic-relation logging no longer dereferences the failed cast;
  setTransformer deletes the old transformer; relation requests skip
  unresolved referencing fields; rendered statistics bound mMin; snapping
  config compares both extra flags and reset() reads the new units; index
  init is called as init(-1, relaxed) and all extra-snap loops null-check
  their locator; empty string statistics finalize safely; TitleCase uses
  magic statics; animation templates require a '#'; MilNATO->Turn uses 6400.
  New suite: `tests/test_core_swarm_w2_02.cpp` (10 cases).
- **W2-01 complete (vendored QGIS core P2, same stacked branch)**: 22
  findings — 21 fixed, 1 already fixed. PluginHost now deletes the root
  component and unloads on every load failure; the private-qgis DROP VIEW
  error is freed; ArrowArray/ArrowArrayStream move assignment releases the
  overwritten buffer; auxiliary deleteTable ANDs DROP with VACUUM and
  parseOgrUri trims instead of deleting path spaces; CAD line-extension
  rejects a parallel intersection; discrete gradient invert tolerates empty
  stops; CMYK XML writes channels in (c,m,y,k) order; short SDE URIs are not
  indexed; diagram copy assignment calls the base operator and clones a
  possibly-null legend, and interpolation settings are value-initialised;
  picker filter values escape single quotes; field-model editable role
  guards a cleared layer; findFile restores the CWD via QScopeGuard; the GML
  schema frees expat and pops the Feature mode on close; the histogram
  handles IQR==0 and counts all max-edge duplicates; JSON attribute-cache
  lookups use `> i`; layer-definition rewind copies firstElement and the
  replaceChild loop saves nextSibling. iconForField's index guard was
  already present. New suite: `tests/test_core_swarm_w2_01.cpp` (11 cases).
- **W1-42 complete (processing, same stacked branch)**: 6 findings with an
  empty owned-file list — 2 already fixed (rpc_bias_model's held-out fold
  guard and morphology's aliased scratch guards, both pinned/verified at
  their real paths), 2 confirmed-but-unowned vendored QGIS core defects
  deferred to the W2 wave (mesh dataset valueAsPythonString unchecked at(),
  setMinimumNumberInputs stale-member guard), 1 cross-file (four of the five
  OTB wrappers are wired — MIN_REGION_SIZE/SFACTOR/CHANNEL in 7751b51872 and
  TEXTURE in W1-35; only otb_binary_morphological CHANNEL remains, file not
  owned here), and 1 deferred (whole-raster materialization in
  raster_ndvi/calculator/merge_bands/hillshade needs windowed streaming).
  New case: `tests/test_processing_swarm_w1_42.cpp` pins Haralick's TEXTURE
  declaration/-texture forwarding and the morphology alias no-ops.
- **W1-41 complete (scripts, same stacked branch)**: 1/1 already fixed —
  verify_bundle_manifest.py snapshots os.walk's dirs (list(dirs)) before
  pruning, so two adjacent symlinked directories are both flagged instead of
  one being skipped. New case: `tests/test_scripts_swarm_w1_41.cpp`
  (a_link + b_link both reported as escaping the bundle).
- **W1-40 complete (scripts, same stacked branch)**: 1/1 already fixed —
  overlap_scan.py imports EXIT_FAILURE from dev_common, so an unresolvable
  --base returns its typed failure instead of a NameError. New case:
  `tests/test_scripts_swarm_w1_40.cpp` (runs the script with a bogus ref).
- **W1-39 complete (verify adapters/workflow, same stacked branch)**: 4/4
  fixed. The GDAL grid probe consults bandSentinelMatches before counting
  non-finite samples (a NaN-NoData raster reports its real nodata fraction);
  a run id is validated as a plain file-name component before joining the
  sidecar path (path traversal refused); the DAG cycle detector uses
  one-child-at-a-time DFS frames so sibling cross-edge cycles are found;
  checkpoint loading requires exactly one step plan per definition step and
  rejects empty/orphan ids. New suite:
  `tests/test_mixed_swarm_w1_39.cpp` (4 cases).

- **W1-38 complete (scientific-state/SDK/study/teaching/verification, same
  stacked branch)**: 18 findings — 12 fixed, 4 already fixed upstream, 2
  deferred (IPC handle TOCTOU and the blocking worker start, each with a
  concrete design proposal). Numeric metadata parsing is locale-independent
  (from_chars); a date-only catalog day and a same-day timestamp merge as
  one acquisition; unknown manifest runtimes keep their raw token across the
  cache round trip; quota 0 inherits the host ceiling instead of disabling
  it; unloadAll releases native plugin instances through a local loader and
  never tears down busy entries; commands-only UI schemas respect the
  contribution budget; the QWT stub derives yMin from data; study metrics
  resolve dotted paths through the analysis-side helper; batch reports
  require their schema; LabSpec's legal keys are the union of both schemas
  and the shipped labs; teaching fallbacks state budget/undecided reasons
  instead of claiming success; the spec-digest comparator is a strict weak
  order. Cross-file follow-ups: gdal_state_facts strtod,
  plugin_capabilities/plugin_index path decoding, UI host command cap.
  `test_study_e2e`'s capsule-export failure is pre-existing on this machine
  (reproduces with the study change stashed).

## W2b completion verification (2026-12-08)

- Configure: `cmake --preset dev-default` passes.
- Build: all `test_buildci_swarm_w2b_07..33` regression targets build.
- Direct binaries: all 27 W2b-07..33 regression binaries pass after correcting
  three over-broad static assertions in the tests themselves.
- Registered script ctests pass: `test_curriculum_integrity`,
  `test_lab_registry_integrity`, `test_launcher_static_parity`,
  `test_csv_golden_parity`.
- scripts/dev: 76 unittest tests pass; mutation checks pass 7/7.
- `capability_enrichment --check` intentionally remains unregistered: it
  currently reports missing authored enrichment for 42 newer operators.

## Resuming on another machine

1. Fetch `WindWang2/exp-rs`, check out the PR branch (see the open PR).
2. Recreate the sweep workspace (raw data is not committed; it is
   reproducible):
   - R2 (2026-11-23) gists: `gh api gists/<id> --jq '.files[].content'` for the
     14 gist ids listed in issue #2222 (index).
   - R1 (2026-11-11) module tables: the 20 open umbrellas' gists
     (#1930–#1954) or a local `review/swarm-full-2026-11-10/p23_modules/`.
   - `python -I tools/normalize.py <r23_dir> <r1_modules_dir> findings.jsonl`
   - `python -I tools/triage.py findings.jsonl <worktree> triage.jsonl R1=88ad45bf R2=d9920efafe`
   - `python -I tools/summarize.py triage.jsonl <BASELINE.md> prior.json`
   - `python -I tools/cluster.py triage.jsonl prior.json clusters <wave specs>`
     (wave specs: W1:self:P1/P2:18 W2:qgis:P2:22 W2b:build-ci/vendored:P1/P2:22
     W3:tests:P2:20 W4:self:P3:45 W5:qgis:P3:50 W6:tests:P3:50
     W6b:build-ci/vendored:P3:40)
3. Fix agents: `tools/AGENT_RULES.md` is the contract; one agent per cluster
   brief, one ledger per cluster. Concurrency ceiling observed: 2–3 agents.
4. Build/test locally: configure with
   `-DCMAKE_TOOLCHAIN_FILE=C:\deps\vcpkg\scripts\buildsystems\vcpkg.cmake`
   (Windows) and run the new `test_*_swarm_w1_*` binaries with the project's
   runtime env (Qt bin, vcpkg debug bin, PROJ_DATA/GDAL_DATA, offscreen).

## Remaining queue

- W1 (P2 self-developed): COMPLETE — all 42 clusters have ledgers and
  `.done` markers (01–42); W1-42 recorded the cross-wave follow-ups
  (vendored QGIS mesh dataset/setMinimumNumberInputs -> W2, remaining
  otb_binary_morphological CHANNEL, windowed raster streaming).
- W2: vendored QGIS core/gui P2 (23 clusters) — W2-01..W2-23 COMPLETE.
- W2b: agent data/capabilities/bench/build-ci P2 (33 clusters) — COMPLETE;
  W2b-07..33 disposed 40 findings (37 fixed, 2 already-fixed, 1 cross-file).
  The cross-file remainder is capability-enrichment domain data: 42 newer
  operator sidecars lack authored enrichment, so the check cannot yet be a
  truthful ctest gate.
- W3: tests P2 (24 clusters) — COMPLETE; all 358 findings dispositioned
  across 24 exact fid-validated ledgers (276 fixed, 25 deferred, 37
  cross-file, 20 no-op for already-fixed/false-positive findings).
- W4: self-developed P3 — IN PROGRESS; 45/78 clusters have exact ledgers
  (479 rows). W4-01..15, W4-18, W4-26, W4-31, W4-36, W4-45 and W4-53..77
  are complete. W4-16/17/19/25/28/29 are actively assigned; remaining
  unclosed clusters are W4-16..17, W4-19..25, W4-27..30, W4-32..35,
  W4-37..44, W4-46..52 and W4-78.
- W5–W6b: remaining P3 waves (QGIS / tests / build-ci).
- 34 umbrella issues stay open with per-issue remaining counts; #1682 and
  #1800 are closed; #1751 is at 128 sleep-then-assert sites.

## Verification already done in phase 2

- `test_agent_swarm_w1_04`, `test_agent_swarm_w1_05`,
  `test_analysis_swarm_w1_07` build and pass locally (MSVC debug build).
- The phase-1 batch has full local runtime evidence in `LEDGER.md`.
- Local Linux GCC debug verification of this branch: the 10 in-scope binaries
  (`test_agent_swarm_w1_04/05`, `test_analysis_swarm_w1_07`,
  `test_app_swarm_w1_08/09/10/11/12`, `test_data_swarm_w1_14/15`) all pass,
  along with the affected existing suites (`test_dataset_version_migration`,
  `test_workspace_services`, `test_virtual_raster_preflight`,
  `test_split_leakage`, `test_leakage_audit_coverage`, `test_governance_store`,
  `test_sample_label_annotation`, `test_platform7_library`,
  `test_r33_t03_patch_budget`, `test_execution_fingerprint`,
  `test_harness9_contracts`). W1-16 additionally passes
  `test_mixed_swarm_w1_16`, `test_experiment_evaluation`,
  `test_experiment_capsule`, `test_experiment_studio_core`,
  `test_explain_guidance_store`, `test_explain_guidance_coverage`,
  `test_swarm_fix_experiment`, `test_d19_benchmark`, `test_r15_B_stores`,
  `test_r24_b_lineage_reattach`, `test_r27_t05_experiment_integrity` and
  `test_r33_t04_experiment_admission`. This pass also repaired four latent test defects
  (W1-04 no QgsApplication harness, W1-05 ports/IR, W1-09 accuracy panel had
  zero columns, W1-12 ROI feature insert) and one production defect the tests
  exposed (per-class accuracy table column count). CI remains the
  cross-platform authority.

## W3 completion verification (2026-12-08)

- All 24 W3 cluster ledgers validate exactly against their generated fid sets
  (358 rows, no missing/extra/duplicate fids) and every `.done` marker exists.
- Actions: 276 fixed, 25 deferred, 37 cross-file, 20 none. Verdicts:
  338 confirmed, 18 already-fixed, 2 false-positive.
- Central/test-owner highlights: `sicnu_add_io_test` now preserves caller
  `SKIP_RETURN_CODE 77`; fake Python worker fixture failures are loud; echo
  payload and isolation-plugin writes are asserted; complexity exponent
  normalization uses actual endpoint sizes; workflow/crash-helper, SAR,
  agent-dock, MCP-server, histogram, perf, runtime-boundary and scan-pool
  oracle defects were repaired in-place.
- Compile/runtime spot verification completed for the highest-risk edited
  targets including W3-23 static regression, W2b-29 script oracle, both perf
  observatory targets, fake worker/plugin host/isolation plugin,
  runtime-pool recovery drain test, mcp/obia/orthorectification/spectral
  targets, mapspec aggregate, r32 agent dock (96/96 assertions), and the
  runtime chunk boundary target after correcting the Catch2 exception matcher.
- Full-suite validation remains for CI: 200+ existing test binaries were
  touched, so local validation was targeted rather than exhaustive.



## W4 geospatial batch verification (2026-12-08)

- W4-31 validates exactly against its generated fid set: 45 rows, no
  missing/extra/duplicate rows; `.done` exists. Actions: 33 fixed,
  1 cross-file, 7 deferred, 4 none. Verdicts: 41 confirmed, 4 already-fixed.
- `test_geospatial_swarm_w4_31` was moved to the lightweight
  `sicnu_add_io_test` registration pattern and passes locally: 30 assertions /
  11 cases.
- Existing affected geospatial suites all pass locally:
  `test_io_catalog_query` (50 assertions), `test_io_cog` (16),
  `test_io_crs_policy` (47), `test_io_grid_descriptor` (61),
  `test_io_doctor` (59), `test_env_doctor` (92), `test_io_fabric_plan` (98),
  `test_io_mirror_maintenance` (99), `test_r33_t03_prefetch` (5161) and
  `test_io_fabric_cube` (93).
- Integration repairs: bare network-VSI prefixes are refused in the owned
  doctor layer before GDALOpenEx because the system GDAL crashes inside its
  VSI handler for `/vsicurl/`; the W4-13 approval regression oracle was also
  updated to use shape-valid 64-hex MAC digests under the strengthened
  approval contract.

## W4 agent/editing/data batch verification (2026-12-08)

- W4-13, W4-18 and W4-26 validate exactly against their generated fid sets:
  69 rows, no missing/extra/duplicate rows; every `.done` marker exists.
- Batch actions: 58 fixed, 1 cross-file, 4 deferred, 6 none. Verdicts:
  60 confirmed, 8 already-fixed, 1 intended.
- Built and passed locally: `test_agent_swarm_w4_13` (89 assertions / 15
  cases), `test_app_swarm_w4_18` (27 assertions / 5 cases) and
  `test_data_swarm_w4_26` (85 assertions / 16 cases).
- Integration repairs: the W4-13 regression includes `agent_loop/fake_seams.h`
  before Qt headers because `FakeScenario` intentionally has a `slots` member;
  W4-18 links narrow editing TUs rather than the monolithic shell archive
  (lld crashed on unrelated compressed debug info); W4-26 qualifies the test
  seam's `sicnu::data::Result` type and links SQLite directly.
- W4-18 defers only lifecycle-policy work that needs explicit product
  semantics (destructor rollback ownership and save debouncing); W4-26 defers
  the two architectural data-store repairs recorded in its ledger.

## W4 production/scripts batch verification (2026-12-08)

- Current batch clusters W4-06, W4-08, W4-10, W4-11, W4-12, W4-14, W4-15,
  W4-36, W4-45 and W4-57..63 validate exactly against their generated fid
  sets: 327 rows, no missing/extra/duplicate rows; every `.done` marker exists.
- Batch actions: 259 fixed, 9 cross-file, 18 deferred, 41 none. Verdicts:
  285 confirmed, 25 already-fixed, 3 intended, 14 false-positive.
- Production library gate passed for `sicnu_agent`, `qgis_analysis`,
  `sicnu_processing` and `sicnu_operators`; the batch also repair-integrated
  the cartography export helper linkage and workflow repair `consumerNode`
  prepared-decision propagation.
- Built and passed locally: `test_agent_swarm_w4_06` (62 assertions),
  `test_agent_swarm_w4_08` (54), `test_agent_swarm_w4_10` (30),
  `test_agent_swarm_w4_11` (24), `test_agent_swarm_w4_12` (18),
  `test_analysis_swarm_w4_14` (25), `test_app_swarm_w4_15` (14),
  `test_operators_swarm_w4_36` (52), `test_processing_swarm_w4_45` (60), and
  `test_scripts_swarm_w4_57` through `test_scripts_swarm_w4_63`.
- Integration fixes made after agent completion: QByteArray canonical JSON in
  the W4-11 oracle, valid solution-template fixture inheritance, typography
  floor arithmetic, experiment corrupt-row listing fixture, classifier backend
  `name()` mock/ascending class-order oracle/factory fallback oracle,
  source-note expression validation, filesystem-independent AppPaths prefix
  normalization, QgsVectorLayer public `readOnly()` access, and the SDK include
  path for the W4-15 app-shell target.

## W4 experiment/operators verification batch (2026-12-08)

- W4-30, W4-35 and W4-37 validate exactly against their generated fid sets:
  131 rows, exact key order and sweep vocabulary; every `.done` marker exists.
- W4-30: 45 rows (32 fixed, 8 cross-file, 5 none); narrow science regression
  passed 50 assertions / 15 cases. The lane intentionally links experiment
  bridge/capsule/debugger directly so the completed science cluster is not
  hostage to unrelated in-flight processing/shell edits.
- W4-35: 41 rows (33 fixed, 1 cross-file, 1 deferred, 6 none); regression
  passed 62 assertions / 11 cases. Integration repaired the completed
  pipeline-mode `commitSucceeded` scope in `chunked_run.cpp`.
- W4-37: 45 rows (37 fixed, 4 cross-file, 1 deferred, 3 none); regression
  passed 106 assertions / 11 cases.

## W4 geospatial verification batch (2026-12-08)

- W4-32 and W4-33 validate exactly against their generated fid sets: 70 rows,
  exact key order and sweep vocabulary; every `.done` marker exists.
- W4-32: 35 rows (31 fixed, 4 none); regression passed 112 assertions / 35
  cases after correcting brittle source needles, forging the invalid stage
  ledger at the read-side trust boundary, and using PNG as the runtime
  CreateCopy-only driver because this GDAL build advertises Create for COG.
- W4-33: 35 rows (29 fixed, 6 none); regression passed 81 assertions / 25
  cases.
- Existing geospatial collateral gates passed: raster contract (2132/16),
  remote range (27/7), STAC client (300/42), vector contract (100351/14), and
  remote validator (232/27). Integration closed a real malformed-IPv6
  fail-open path in the offline private-host gate.

## W4 app CLI / processing-algorithms verification batch (2026-12-08)

- W4-24: 40 rows exact (36 fixed, 2 deferred, 2 none); source-contract
  regression passed 119 assertions / 30 cases after narrowing two brittle
  needles to the actual function definition and dead-condition shape.
- W4-42: 45 rows exact (38 fixed, 1 cross-file, 6 none); source-contract
  regression passed 77 assertions / 13 cases.

## W4 processing-framework verification (2026-12-08)

- W4-46: 42 rows exact (32 fixed, 2 cross-file, 2 deferred, 6 none);
  regression passed 65 assertions / 14 cases.

## W4 spectral/SAR operators verification batch (2026-12-08)

- W4-38 and W4-39 validate exactly against their generated fid sets: 78 rows,
  exact key order and sweep vocabulary; every `.done` marker exists.
- W4-38: 45 rows (37 fixed, 3 deferred, 2 cross-file, 3 none); source-contract
  regression passed 75 assertions / 4 cases.
- W4-39: 33 rows (8 fixed, 22 deferred, 2 cross-file, 1 none); source-contract
  regression passed 30 assertions / 3 cases. The high deferred count is explicit
  ledger truth, not a validation omission.
- All 51 affected operator translation units were direct compile-checked;
  integration repaired one `ifg`/`ds` typo in `rs_sar_unwrap_operator.cpp`.

## W4 SAR/spectral processing and study/verification batch (2026-12-08)

- W4-43 and W4-51 validate exactly against their generated fid sets: 89 rows,
  exact key order and sweep vocabulary; every `.done` marker exists.
- W4-43: 45 rows (30 fixed, 7 deferred, 7 cross-file, 1 none); source-contract
  regression passed 85 assertions / 24 cases. Integration completed the
  geodetic surface-normal implementation in `sar_orbit.cpp`.
- W4-51: 44 rows (23 fixed, 13 deferred, 6 cross-file, 2 none); source-contract
  regression passed 87 assertions / 15 cases.
- Eighty affected production translation units across processing, study,
  suitability, teaching-admin and verification were direct compile-checked;
  only the `sar_orbit.cpp` integration error above required repair.

## W4 plugins/preflight verification batch (2026-12-08)

- W4-41: 30 rows exact (27 fixed, 1 cross-file, 2 none); source-contract
  regression passed 101 assertions / 18 cases. All 14 affected production
  translation units direct compile-checked successfully.

## W4 grader/help/lab verification batch (2026-12-08)

- W4-34: 38 rows exact (33 fixed, 3 deferred, 1 cross-file, 1 none);
  source-contract regression passed 78 assertions / 9 cases. All Linux-compilable
  affected production translation units direct compile-checked; integration
  renamed a C++20 keyword-colliding local in `grader_types.cpp`. The Windows
  native file has no Linux compile object and remains inspection-only.

## W4 processing algorithms behavioral batch (2026-12-08)

- W4-44: 45 rows exact (30 fixed, 6 deferred, 4 cross-file, 5 none);
  narrow behavioral regression passed 74 assertions / 10 cases. Integration
  created a narrow algorithm lane that avoids unrelated in-flight provider
  edits, corrected the test's UTF-8 needle decoding and stale config field,
  and fixed a real modality-inference bug: bare `DEM` now requires token
  boundaries so `TanDEM-X` is not misclassified as elevation.

## W4 runtime/providers/SDK verification batch (2026-12-08)

- W4-40: 36 rows exact (33 fixed, 2 cross-file, 1 deferred); source-contract
  regression passed 77 assertions / 7 cases; 19 affected C++ production units
  direct compile-checked.
- W4-47: 45 rows exact (33 fixed, 7 cross-file, 3 deferred, 2 none);
  source-contract regression passed 114 assertions / 16 cases.
- W4-48: 45 rows exact (24 fixed, 12 deferred, 4 cross-file, 5 none);
  source-contract regression passed 78 assertions / 12 cases.
- W4-50: 43 rows exact (39 fixed, 2 cross-file, 2 none); source-contract
  regression passed 106 assertions / 8 cases.
- W4-47/48/50 affected production units direct compile-checked. Integration
  removed a duplicate `overlayCombined` declaration in vector difference;
  Python/optional build units without compile_commands entries were inspected
  but not object-compiled on Linux.
- W4-78 partial slice only: first 10 rows exact-prefix (9 fixed, 1 cross-file);
  qgis-core narrow regression passed 39 assertions / 4 cases and all affected
  C++ units direct compile-checked. The cluster is not complete and has no
  `.done` marker.

## W4 recipes/runtime/science-context verification batch (2026-12-08)

- W4-49: 40 rows exact (30 fixed, 7 cross-file, 3 none); narrow mixed regression
  passed 123 assertions / 25 cases. 25 affected C++ production units direct
  compile-checked. Integration corrected overfit test fixtures/needles and made
  the recipe-router synchronization documentation contiguous for the explicit
  cross-file ownership contract.

## W4 completion batch (2026-12-08)

- W4-78: completed from the validated first-10 slice to 29/29 rows exact
  (25 fixed, 2 none, 1 cross-file, 1 deferred; verdicts 26 confirmed,
  3 already-fixed). Final regression passed 163 assertions / 18 cases.
  43 related production translation units direct compile-checked, including
  GDAL/OTB/native algorithms, raster providers, processing parameter classes,
  and temporal workspace code. This closes the W4 wave.
