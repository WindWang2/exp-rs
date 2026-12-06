# Issue sweep 2026-12-06 — disposition ledger

Source: 34 open swarm-review umbrella issues (#1930–#1954, #2159–#2172) and
the three plain issues (#1682, #1751, #1800). Findings were triaged against
HEAD `e1808321`; the 65 findings already disposed by PR #2257 are out of scope.

## Triage baseline

| State of the cited code at HEAD | Findings |
|---|---|
| file byte-identical to the review base | 4,088 |
| file changed, cited lines still present | 1,114 |
| file changed, some cited lines gone | 127 |
| file changed, all cited lines gone | 62 |
| path could not be parsed / not in tree | 87 |
| **total** | **5,478** |

## Per-issue status

| issue | module | open findings (P2/P3) | processed | fixed | already fixed | deferred | remaining |
|---|---|---|---|---|---|---|---|
| #1930 | _longtail | 63 (8/55) | 0 | 0 | 0 | 0 | 63 |
| #1931 | agent | 119 (24/95) | 8 | 4 | 4 | 0 | 111 |
| #1933 | analysis | 23 (5/18) | 1 | 0 | 1 | 0 | 22 |
| #1934 | app | 165 (32/133) | 0 | 0 | 0 | 0 | 165 |
| #1935 | build-ci-tests | 28 (8/20) | 0 | 0 | 0 | 0 | 28 |
| #1936 | cli | 18 (4/14) | 4 | 1 | 3 | 0 | 14 |
| #1937 | core | 939 (273/666) | 0 | 0 | 0 | 0 | 939 |
| #1938 | data | 40 (4/36) | 0 | 0 | 0 | 0 | 40 |
| #1940 | experiment | 26 (3/23) | 0 | 0 | 0 | 0 | 26 |
| #1941 | geospatial | 53 (12/41) | 0 | 0 | 0 | 0 | 53 |
| #1942 | gui | 553 (145/408) | 0 | 0 | 0 | 0 | 553 |
| #1944 | operators | 116 (37/79) | 5 | 1 | 3 | 1 | 111 |
| #1945 | plugins | 16 (6/10) | 0 | 0 | 0 | 0 | 16 |
| #1946 | processing | 200 (48/152) | 10 | 2 | 5 | 3 | 190 |
| #1947 | python | 31 (8/23) | 0 | 0 | 0 | 0 | 31 |
| #1951 | scripts | 35 (3/32) | 0 | 0 | 0 | 0 | 35 |
| #1952 | sdk | 23 (4/19) | 0 | 0 | 0 | 0 | 23 |
| #1954 | tests | 485 (85/400) | 0 | 0 | 0 | 0 | 485 |
| #2159 | operators | 189 (67/122) | 9 | 6 | 0 | 3 | 180 |
| #2160 | processing | 184 (66/118) | 18 | 9 | 0 | 9 | 166 |
| #2161 | analysis | 32 (10/22) | 0 | 0 | 0 | 0 | 32 |
| #2162 | geospatial | 112 (38/74) | 0 | 0 | 0 | 0 | 112 |
| #2163 | agent | 180 (26/154) | 8 | 3 | 2 | 3 | 172 |
| #2164 | app | 252 (46/206) | 0 | 0 | 0 | 0 | 252 |
| #2165 | data | 80 (27/53) | 0 | 0 | 0 | 0 | 80 |
| #2166 | experiment | 60 (12/48) | 0 | 0 | 0 | 0 | 60 |
| #2167 | sdk | 76 (18/58) | 1 | 0 | 0 | 1 | 75 |
| #2168 | workflow | 85 (19/66) | 11 | 7 | 3 | 1 | 74 |
| #2169 | longtail | 91 (11/80) | 1 | 1 | 0 | 0 | 90 |
| #2170 | tests | 878 (273/605) | 0 | 0 | 0 | 0 | 878 |
| #2171 | build-ci | 233 (86/147) | 0 | 0 | 0 | 0 | 233 |
| #2172 | vendored | 29 (5/24) | 0 | 0 | 0 | 0 | 29 |
| **total** | | **5414** | **76** | **34** | **21** | **21** | **5338** |

`remaining` counts every finding not dispositioned in this PR; the issue stays
open with that count. The resumable work packets are the 311 file-disjoint
cluster briefs described in `STATE.md` of the sweep scratch directory.

## Dispositions in this PR

| finding | issue | severity | verdict | action | test | note |
|---|---|---|---|---|---|---|
| `F-S-agent-04-01` | #2163 | P2 | confirmed | fixed | `artifact_read pages agree on the digest and a rewrite invalidates it [F-S-agent-04-01]` | artifact_read hashed the whole file on every page, so a cursor walk over an N-byte artifact read O(N²) bytes on the MCP loop. The whole-file digest is now cached by (canonical path, size, mtime), bounded to 8 entries, and a cache hit reads only the requested page; a rewrite changes size or mtime so a stale digest is never served. |
| `F-S-agent-symbology-01-02` | #2163 | P2 | confirmed | fixed | — | symbology:apply_graduated derived min/max from at most 20,000 features and never said so; values above the sampled maximum fall outside every class and are not drawn. The result now carries sampled (true when the scan hit the limit) and sample_limit. No test: exercising the limit needs a >20k-feature vector fixture; the disclosure is a pure output addition. |
| `F-S-agentbench-01-01` | #2163 | P2 | confirmed | fixed | `two same-kind faults do not share one recovery [F-S-agentbench-01-01]` | assessRecovery recomputed all markers of a kind for every FaultSpec, so two same-kind faults both claimed the same recovery (and a single fault with several markers needed ALL of them handled). Markers are now attributed per occurrence: fault k owns marker k, and each success consumes at most one marker. |
| `F-S-cli-02-02` | #2168 | P2 | confirmed | fixed | `R4-03: data cube window / mirror materialize never contact a loopback asset by default [F-S-cli-02-02]` | `data cube plan\|window` and `data mirror materialize` called planFabric(intent, {}, cancel): the planner identity probes kept blockPrivateNetworks=false even without --allow-private-network, unlike data identity/prefetch. Both now pass FabricPlanOptions{blockPrivateNetworks = !allowPrivateNetwork}; the private-network CLI case also checks `cube plan` makes zero loopback requests by default. |
| `F-S-cli-02-03` | #2168 | P2 | confirmed | fixed | — | commandPlugin() PT_CONCURRENCY probe (src/cli/cli_commands.cpp ~1577): `std::vector<bool> boundedOk` packed the three flags into one word while three std::threads assigned distinct indices concurrently. Replaced with `std::array<bool, kParallel> boundedOk {}` (one byte per probe = distinct memory locations, so the concurrent writes are well defined); added <array>. The indexing and the post-join read are unchanged. No regression test: the block is an inner scope of the plugin conformance command needing a loaded plugin with conformance.concurrencyTarget, and a data race has no deterministic Catch2 assertion (TSAN only). |
| `F-S-cli-03-01` | #2168 | P2 | confirmed | fixed | — | `experiment inspect` folded a failed listRuns into an empty `runs` array and exited 0. It now fails with kExecutionFailure and the query diagnostics, matching the equivalent-runs rule in the reproduce path (#R33-T04/WP16). No test: triggering a listRuns failure needs a store whose runs table is broken; the POSIX-only CLI test spawns the real binary and has no sqlite fixture for that, so the guard is pinned by code review only. |
| `F-S-cli-03-02` | #2168 | P2 | confirmed | fixed | `cli dataset family failure classes follow the contract [F-S-cli-03-02]` | `dataset stats` turned the --version id into a default id (value_or) and paged an unknown version, whose legal empty page produced sample_count 0 with exit 0. It now rejects a malformed id (kInvalidInput) and a version that versionById cannot find (kMissingDependency) before paging; samplesPage semantics are unchanged for other callers. |
| `F-S-cli-03-03` | #2168 | P2 | confirmed | fixed | `batch CSV write failure stops the run instead of reporting success [F-S-cli-03-03]` | Every CSV write/flush result was discarded: on ENOSPC/EIO the CSV was truncated while the summary counted in-memory rows and exited 0. writeCsv() now checks the byte count and flush, stops the run at the failing row, records csvWriteFailed/csvWriteMessage, maps to ExecutionFailure (3) and exposes csv_write_failed/csv_write_error in the JSON envelope. |
| `F-S-contracts-02-01` | #2168 | P2 | confirmed | fixed | `semantically load-bearing contracts are pinned (known answers) [F-S-contracts-02-01]` | The ten rs:change_* members inherited changeFamily()'s default outputDomain "features", which the planner's change goal does not allow, so a change goal could never select a change operator. All metric members now declare "index" (single continuous metric raster per rs_change_primitives.h); change_detection notes that its change_mask method yields a mask. |
| `F-S-contracts-02-03` | #2168 | P2 | confirmed | fixed | `semantically load-bearing contracts are pinned (known answers) [F-S-contracts-02-03]` | sar_geocode/terrain_correction/terrain_flatten now declare inputDomain sigma0 (they consume calibrated scenes, not DN) and the terrain products declare outputDomain gamma0 per their headers (band 1 = gamma0); geocode keeps sigma0 as its band-1 domain. sar_speckle/sar_texture also take sigma0. |
| `F-S-core-01-01` | #2169 | P2 | confirmed | fixed | `TemporalCube::readChunk refuses windows whose bounds overflow [F-S-core-01-01]` | validSpatialWindow checked `x + width <= mWidth`, an int overflow (UB) that wrapped the guard open; rewritten to per-bound checks (width <= mWidth, x <= mWidth - width), the same form as the #1450 time-axis guard in readChunk. |
| `F-S-operators-framework-02-05` | #2159 | P2 | confirmed | fixed | — | modelsByTask and rankModels compared raw task strings while the execution layer normalizes through canonicalEoTask, so an alias/differently-cased manifest task was judged incompatible. Both now compare canonical tasks (falling back to the raw equality) exactly like inference_plan.cpp. |
| `F-S-operators-gdal-01-01` | #2159 | P2 | confirmed | fixed | — | gdal:polygonize publishes through atomic_fs::publishStagedGroup, whose POSIX renameReplaceQuiet used bare rename(2): staged output in the work directory could not be published onto another mount (EXDEV). renameReplaceQuiet now falls back to copy-into-target-dir + rename, the same discipline publish() already uses (#807). |
| `F-S-operators-io-01-01` | #2159 | P2 | confirmed | fixed | `io:reproject refuses srcCrsOverride on an input that already has a CRS [F-S-operators-io-01-01]` | io:reproject only refused a CRS-less input without an override; on a CRS-bearing input it silently passed srcCrsOverride into the warp, reinterpreting georeferenced pixels — the exact contradiction io:clip refuses (#1001). It now refuses with the same typed details before any output. |
| `F-S-operators-opencv-01-01` | #2159 | P2 | confirmed | fixed | — | writeMatsToRaster ignored the final GDALClose return, so a flush failure (e.g. disk full) reported a truncated GeoTIFF as delivered. The close result is checked; failure returns false and the uncommitted cleanup guard removes the partial output. |
| `F-S-operators-opencv-01-02` | #2159 | P2 | confirmed | fixed | — | Sobel/Laplacian filled NoData taps with 0 before convolution and only re-marked the input NoData pixels, so valid pixels inside the kernel window got 0-contaminated gradients reported as data. The invalid mask is now dilated by the kernel radius and those outputs are NoData. |
| `F-S-operators-python-01-01` | #2159 | P2 | confirmed | fixed | — | The pybind run_operator called op->run() directly, bypassing RSOperator::execute(): no schema-declared parameter range validation and no operation-log entry. It now calls execute(), like every other production funnel. |
| `F-S-processing-14-04` | #2160 | P2 | confirmed | fixed | — | The sink was typed Qgis::WkbType::Point while the output carries the reference features' own geometry, so a line/polygon reference layer was rejected at addFeature. It is typed refSource->wkbType() now. |
| `F-S-processing-14-05` | #2160 | P2 | confirmed | fixed | — | Same defect as R1-processing-P2-46: expr.evaluate() was stored without checking hasEvalError(), so an unknown column produced a NULL column and a successful run. A runtime evaluation error now throws QgsProcessingException with evalErrorString(). |
| `F-S-processing-14-07` | #2160 | P2 | confirmed | fixed | — | extract_by_location's PREDICATE enum listed 'are within' at index 1 and 'contain' at 2, the reverse of select_by_location/spatial_query where 1=contains. The list and the switch are both aligned to the sibling order now. |
| `F-S-processing-14-08` | #2160 | P2 | confirmed | fixed | — | ITERATIONS reached QgsGeometry::smooth (unsigned) unvalidated; a negative direct-API value became ~4.3e9 iterations. The algorithm now refuses iterations < 1 and a non-positive/non-finite OFFSET before the feature loop. |
| `F-S-processing-algorithms-01-01` | #2160 | P1 | confirmed | fixed | — | parseLogicOr/parseLogicAnd built left-deep trees for flat \|\|/&& chains without the #1910 chain depth guard, so collectRefs/emitBytecode recursion could overflow on a long legal expression. Both loops now call chainWithinDepth() exactly like parseAdditive/parseMultiplicative. |
| `F-S-processing-algorithms-02-01` | #2160 | P2 | confirmed | fixed | — | processExtractBandsFile copied WAVELENGTH/FWHM but not WAVELENGTH_UNITS, so a micrometre product was read back as nanometres. The key is added to the band-metadata carry list. |
| `F-S-processing-algorithms-02-03` | #2160 | P2 | confirmed | fixed | — | samChangeAngle returned 0 (no change) when both spectra were zero-norm and pi/2 when only one was, inventing a verdict for zero-filled areas. A degenerate denominator now yields NaN. |
| `F-S-processing-algorithms-07-01` | #2160 | P2 | confirmed | fixed | — | BinnedSeamCost's maxCells came from the caller unbounded while the accumulators cost ~40 B/cell. The grid is clamped to 2048 cells per axis (<= ~4.2M cells, ~170 MB worst case). |
| `F-S-processing-algorithms-07-02` | #2160 | P2 | confirmed | fixed | — | A NaN quality score made the comparator's `!=` true while both `>` comparisons were false, so compositeOrder was not a strict weak order. NaN now ranks as the worst score, deterministically. |
| `R1-agent-P2-08` | #1931 | P2 | confirmed | fixed | `dataset:stats counts across the keyset page boundary [R1-agent-P2-08]` | datasetStats and assembleAuditSamples still paged with OFFSET (each page re-read O(offset) rows; #1184 migrated only loadCatalogRows). Both now walk samplesPageCursor keyset pages and fail with the store diagnostic instead of treating a failed page as end-of-scan. |
| `R1-agent-P2-20` | #1931 | P2 | confirmed | fixed | — | expectations.value_min/value_max called asDouble() on a present non-numeric member, so a malformed expectation escaped the tool as Json::LogicError. The value-range check now refuses a non-numeric bound with INVALID_PARAMETER/validation before any conversion. No test: reaching the check needs a raster target fixture; the guard is a three-line typed refusal in front of the same code the existing raster cases exercise. |
| `R1-agent-P2-22` | #1931 | P2 | confirmed | fixed | — | All 19 failure categories in the temporal workspace tools were upper-case (VALIDATION/IO/DATA) while spatial_tool.h documents "validation" \| "io" \| "runtime" and consumers key on it. Normalized to the vocabulary; the out-of-vocabulary DATA maps to io (an unusable catalog descriptor). |
| `R1-agent-P2-24` | #1931 | P2 | confirmed | fixed | — | cacheIsFresh() is shared by exportOpenAiToolDefinitions and exportMcpTools, but a rebuild in one path marked the catalog fresh without invalidating the OTHER path's cached array: the OpenAI export could make the MCP export serve tools from before the rebuild. Both rebuild branches now clear the sibling cache. |
| `R1-cli-P2-03` | #1936 | P2 | confirmed | fixed | `WFC-3: the data family refuses unknown flags and a trailing value flag [F-S/R1-cli-P2-03 verb-first grammar]` | The product branch consumed the path first and the verb second, the reverse of every published doc (and of inspect/doctor/stac/cube/mirror). The documented verb-first spelling is now normalized to the internal order, so both `data product describe\|plan <path>` and `data product <path> describe\|plan` work; the stale grammar note in the WFC-3 case is updated. |
| `R1-operators-P2-04` | #1944 | P2 | confirmed | fixed | — | The bundle PATH entry was joined with a hardcoded ':' — on Windows the list separator is ';', so the bundle bin directory never resolved. Now QDir::listSeparator(). |
| `R1-processing-P2-46` | #1946 | P2 | confirmed | fixed | — | expr.hasEvalError() was never checked; a failed formula was silently written as NULL. The loop now fails with the expression's own error text before writing the feature. |
| `R1-processing-P2-47` | #1946 | P2 | confirmed | fixed | — | The sink was typed exactly like INPUT while Part B writes OVERLAY geometries and difference results are often multi-geometries. Mixed input/overlay types are refused up front and the sink is typed QgsWkbTypes::multiType(shared type). |
| `F-S-agent-spatial-tools-03-01` | #2163 | P2 | confirmed | deferred | — | workflow:preflight checks declared output paths for existence, treats {{step.output}} placeholders as literal paths and requires inputs to appear in params, so a standard DAG workflow is reported blocked. Deferred: the fix needs the workflow IR's execution model (placeholder expansion + producer-before-consumer ordering) inside the preflight tool, i.e. an API-level change in workflow/ir2_registry rather than a local guard; proposal: compile the workflow first and preflight the COMPILED plan's external inputs only. |
| `F-S-agent-tools-01-02` | #2163 | P2 | confirmed | deferred | — | The evidence loop's HarnessVerifier takes only kind/crs from the output document and hard-codes requireProvenance=false, bypassing harness:execute_plan's deriveExpectations (finite/nodata/provenance/uncertainty from the intent's capability knowledge), so the same plan verifies differently on the two surfaces. Deferred: unifying the two verifiers changes the agent session adapter's contract and needs a shared expectation-derivation entry point; proposal: route the evidence loop through deriveExpectations and the same verifier options. |
| `F-S-contracts-02-02` | #2168 | P2 | confirmed | deferred | — | rs:infer declares outputDomain "features" and rs:detect "vector", neither in the detection/classification allowed tables, so the model runtime cannot be planned for the two goals it exists for. Deferred: the true output domain depends on the MODEL TASK at run time (classification -> classes, detection -> boxes/vector), so a static per-operator domain cannot express it. Proposal: make the contract task-keyed (one row per supported model task, or a domainByTask map consumed by planner_rules) rather than widening the allowed sets, which would let any feature producer be selected for detection. |
| `F-S-operators-framework-01-01` | #2159 | P2 | confirmed | deferred | — | The chunked-run identity is (operator id, params JSON) only; rs:change_detection does not add input fingerprints the way rs:spectral_index does, so an in-place input replacement can hit a stale marker. Deferred: the fix needs a fingerprint scheme for every operator's declared inputs (or a chunked-run-level input hash) and changes the marker format; proposal: hash the declared input paths' (size,mtime) into the identity, like the spectral-index precedent. |
| `F-S-operators-framework-01-02` | #2159 | P2 | confirmed | deferred | — | Pipeline-mode commit does not refresh the finalize manifest while the resumable mode does, so the same commit path protects 'the manifest declares other bytes' inconsistently. Deferred: the manifest refresh belongs to the chunked-run commit state machine; needs the finalize-manifest writer wired into the pipeline branch (one call site) plus a resumed-run test. |
| `F-S-operators-gdal-01-03` | #2159 | P2 | confirmed | deferred | — | The #1757 'holes must be declared, never silently zero-filled' contract is implemented in gdal:reproject only; gdal:clip and gdal:orthorectification still emit undeclared 0 fill for sources without declared NoData. Deferred: the fix must decide the declared NoData value per output (0 vs NaN) and mirror the reproject writer path in two operators; propose extracting the reproject NoData-declaration helper and reusing it. |
| `F-S-processing-14-09` | #2160 | P2 | confirmed | deferred | — | vector_merge derives the output fields from the FIRST layer only, so later layers' columns are dropped and same-name different-type columns are written unconverted. Deferred: the fix must build a union field set (with a documented promotion rule per type) and remap every layer's attributes; propose a shared mergeFieldUnion helper with an explicit conversion table. |
| `F-S-processing-algorithms-01-02` | #2160 | P2 | confirmed | deferred | — | BandMath::processFile creates the output directly at the target path instead of a staged publish, so a failed/cancelled run destroys the previous result at that path (#617). Deferred: switch the writer to atomic_fs::writeFileAtomic/staged group publish like the other raster writers; needs the writer's create path reworked and a cancellation test. |
| `F-S-processing-algorithms-02-02` | #2160 | P2 | confirmed | deferred | — | processContrastStretchFile declares the SOURCE sentinel as the output NoData; with sentinel 0 a valid pixel stretched to 0 becomes NoData. Deferred: the fix needs an output-domain-aware NoData choice (keep the source sentinel only when the stretch cannot produce it; otherwise write NaN), plus a sentinel-0 fixture. |
| `F-S-processing-algorithms-03-01` | #2160 | P2 | confirmed | deferred | — | pixelPurityIndex does not implement the header's zero-variance refusal: a constant image returns true with duplicate fabricated endmembers. Deferred: add a per-band variance check before extraction (and a constant-image case), but the refusal must be added where the header promises it (the extraction entry point), together with the existing endmember tests. |
| `F-S-processing-algorithms-04-01` | #2160 | P2 | confirmed | deferred | — | FusionQualityAccumulator counts a NoData-only tile as Q=0 and weights every tile equally, dragging qIndex down on partially masked imagery. Deferred: skip tiles with no valid pixels (or weight by valid count) and re-baseline the gate test; the change moves the quality gate's numbers. |
| `F-S-processing-algorithms-04-02` | #2160 | P2 | confirmed | deferred | — | universalQIndex uses each tile's own maximum as the dynamic range L, so Q (and the gate) depends on the tiling and differs from evaluateFusionQuality. Deferred: use the shared/global dynamic range and align both scorers; needs a cross-tile test with a known reference. |
| `F-S-processing-algorithms-05-01` | #2160 | P2 | confirmed | deferred | — | PercentClipSelector allocates dense endpoint bins by pixel count and only checks kRefineCap after collection, so a dense tile exceeds the O(tile) memory contract. Deferred: cap the histogram resolution up front (e.g. bin by rank or clamp the bin count) and re-run the percentile contract test. |
| `F-S-processing-algorithms-06-01` | #2160 | P2 | confirmed | deferred | — | processNativeFusion maps MS pixels with floor(xOff*scaleX), ignoring the MS grid origin offset, so fused pixels are misregistered without a diagnostic. Deferred: the mapping must include the MS geotransform origin (and the test needs a fixture whose MS origin is not on the PAN grid). |
| `F-S-processing-algorithms-06-02` | #2160 | P2 | confirmed | deferred | — | readMsWindow only cleans sentinels on exact equality; bilinear resampling mixes -9999 into finite values. Deferred: mask sentinels before resampling (or resample valid/invalid separately) and add a sentinel-adjacent bilinear fixture. |
| `F-S-python-03-01` | #2167 | P2 | confirmed | deferred | — | The Python API's openProject/removeLayer mutate QgsProject directly, bypassing DisplayManager's render settlement and session transactions (layer teardown under a live render job, stale DisplayManager records/asset leases). Deferred: route both calls through the DisplayManager/session APIs; that is an API-level change in the Python bridge plus the display manager. |
| `R1-operators-P2-03` | #1944 | P2 | confirmed | deferred | — | The OTB argument scan matches parameter NAMES by suffix, so a value ending in .out is taken for a parameter name. Deferred: the scanner must parse 'name=value' / '-name value' pairs (or use the declared parameter list) instead of suffix matching; a local patch would trade one misparse for another. |
| `R1-processing-P2-03` | #1946 | P2 | confirmed | deferred | — | StreamingPercentiles::prepareBins sizes the histogram from a sampled range, so a value outside the sampled min/max lands in an edge bin (percentile skew). Deferred: the fix needs a defined out-of-range policy (clamp vs re-bin) and a distribution-level test; propose clamping to the edge bins explicitly and documenting the approximation in the header. |
| `R1-processing-P2-06` | #1946 | P2 | confirmed | deferred | — | classification_postprocess's ring-collapse branch requires cur == comp, so a target chain that enters a cycle not containing comp is not collapsed. Deferred: needs a full cycle-detection pass over the label remap table and a cycle fixture; the local condition cannot be fixed without changing the collapse algorithm. |
| `R1-processing-P2-48` | #1946 | P2 | confirmed | deferred | — | The per-feature overlayCombined = overlayCombined.combine(...) copies the accumulated geometry each iteration (O(n²)). Deferred: replace the accumulation with a multi-geometry part append (or QgsGeos collectGeometries) and combine once; the change touches the Part A/B difference semantics, so it needs its own vector-fixture test. |
| `F-S-agent-autonomy-01-01` | #2163 | P2 | confirmed | cross-file | — | The course-layer autonomy policy is parsed in the Lab Cockpit for display only and never installed into AutonomyPolicyHolder, so lab_ask/execute_plan run the built-in L5 default. The fix spans src/app/teaching/lab_cockpit_dock.cpp, src/agent/harness/lab_copilot.cpp and plan_tools.cpp (all owned by other clusters in this sweep), so it is proposed rather than applied here: after parsing the course policy, call AutonomyPolicyHolder::instance().installCoursePolicy(parsed.policy), and include the labspec layer in the execute_plan gate for domain=lab sessions; add a 'displayed level == per-capability decision' regression. |
| `F-S-agent-04-02` | #2163 | P2 | already-fixed | none | — | mcp_server.cpp:603-617: a failed chdir into the workspace now sets SICNU_MCP_RELATIVE_DENY=1 and relative path arguments are refused, so validation and open can no longer disagree about the base. |
| `F-S-agentbench-01-02` | #2163 | P2 | already-fixed | none | — | trace.cpp:130-170 (comment names this finding): a degenerate root scans the RAW path components and refuses any ".." that climbs above the start, so "./../etc" is outside root ".". |
| `F-S-cli-02-01` | #2168 | P2 | already-fixed | none | — | HEAD e1808321 already scopes the existence guard to the run verb: src/cli/cli_commands.cpp:627 reads `if ( sub == "run" && !QFileInfo::exists( path ) )` (validate returns earlier at :606, resume falls through to runner.resumeRun(path) at :637-639; RsPipelineRunner::resumeRun(const std::string &runId) at rs_pipeline_runner.cpp:1075). The line was changed by commit c051bbd0 (2026-12-02, 'resume by run ID'), which is exactly the reviewer's suggested fix. |
| `F-S-contracts-01-01` | #2168 | P2 | already-fixed | none | — | data/contracts/contract_graph.snap.json at HEAD contains python:environment and python:run_script (4 occurrences each); the snapshot was regenerated after the review (git log: f381d7ee / the #2247 merge). |
| `F-S-contracts-01-02` | #2168 | P2 | already-fixed | none | — | src/contracts/determinism_census.cpp:121 now includes "python" in the first-party family whitelist, so the census and contract-or-exemption gates cover the python operators. |
| `R1-agent-P2-17` | #1931 | P2 | already-fixed | none | — | src/agent/lab_grader_kernels.cpp:670-689 now tracks hasMeanShiftBound and gates the ENL mean-shift check on it, and only writes max_relative_mean_shift into the expected block when the rule declared it (#2181). |
| `R1-agent-P2-19` | #1931 | P2 | already-fixed | none | — | asset:relink at HEAD reads verifyFingerprint (bool, guarded) at governance_tools.cpp:522-524 and passes it to RelinkService::relinkAsset(..., verifyFingerprint); the schema member is no longer inert. |
| `R1-agent-P2-21` | #1931 | P2 | already-fixed | none | — | src/agent/output_verifier.cpp:2123-2160 validates truth.inline rows are arrays of equal, non-empty width before flattening (the comment names the old last-row-width bug). |
| `R1-agent-P2-23` | #1931 | P2 | already-fixed | none | — | symbology_tools.cpp:610-612 rejects min without max ("min and max must be provided together") and :628-632 rejects max <= min, so a lone max is no longer silently dropped. |
| `R1-analysis-P2-01` | #1933 | P2 | already-fixed | none | `pipeline: a positive unclassifiedValue beyond the class ids escalates the output type instead of saturating [R1-analysis-P2-01]` | HEAD e1808321 already folds a positive sentinel into the upper bound: rs_classification_pipeline.cpp:861-867 widens maxClassId with the unclassified value before the GDT_Byte/UInt16/Int32 selection (:869-878). Introduced by commit 15642458 (#2007, 2026-11-12); that commit shipped no dedicated test, and this sweep added none (the guard is pinned by the pipeline's existing dtype cases). |
| `R1-cli-P2-01` | #1936 | P2 | already-fixed | none | — | HEAD e1808321 no longer uses legacy Json::Reader in the batch runner: parseJsonBounded() (src/cli/cli_batch_runner.cpp:38-61, CharReaderBuilder with stackLimit 128 + try/catch(Json::Exception)) is used for the JSONL line (:333), the whole .json manifest (:351) and params_file (:471). Introduced by commit dd4dfcce (#2011, 2026-11-12). Observation only, outside this finding: legacy Json::Reader remains at src/cli/cli_commands.cpp:165-178 and src/cli/cli_dataset_commands.cpp:193 (the latter parses a QJsonDocument re-serialisation of an in-memory value, not external text). |
| `R1-cli-P2-02` | #1936 | P2 | already-fixed | none | — | HEAD e1808321 already pins the limit and catches: parseRefs() sets builder["stackLimit"] = 128 and wraps reader->parse in try/catch(Json::Exception) at src/cli/cli_agent_ops_commands.cpp:48-60; readApprovalTokenFile() sets stackLimit 128 and catches Json::Exception into a typed refusal at :85-100. Introduced by commit dd4dfcce (#2011, 2026-11-12); nothing left to change. |
| `R1-cli-P2-04` | #1936 | P2 | already-fixed | none | — | src/cli/rs_pipeline_runner.cpp:538-540 now guards `recorded.diagnostics().isEmpty()` and logs "no diagnostic" instead of calling first() on an empty vector. |
| `R1-operators-P2-01` | #1944 | P2 | already-fixed | none | — | rs_json_params.cpp:66-88 tryNarrowToInt narrows through isInt64()+range check or a finite double range check, so asInt64()/asInt() are never called out of domain (the jsoncpp 1.9.6 assertion path). |
| `R1-operators-P2-02` | #1944 | P2 | already-fixed | none | — | model_catalog.cpp:1100-1112 guards the ensemble max_concurrent_members cast with isfinite + whole-number + int-domain checks before static_cast<int> (comment names the UB). |
| `R1-operators-P2-06` | #1944 | P2 | already-fixed | none | — | opencv_filter_operators.cpp:99-104 computes mask.rows*mask.cols in int64 (maskPixelArea) and checks the int domain before any int use. |
| `R1-processing-P2-04` | #1946 | P2 | already-fixed | none | — | image_enhancement.cpp:176-184 now stable_sorts the control points by x and filters non-finite pairs before the segment loop, so no pixel can fall through with an uninitialized output. |
| `R1-processing-P2-05` | #1946 | P2 | already-fixed | none | — | All four classifier predictOne/predictProbabilities sites (classifier_engine.cpp:173, 541, 724, 1045) validate sample.size() != m_dim before any index access. |
| `R1-processing-P2-07` | #1946 | P2 | already-fixed | none | — | image_fusion.cpp:155-159 guards msBands.size() < nBands before indexing (comment names the release-build UB). |
| `R1-processing-P2-44` | #1946 | P2 | already-fixed | none | — | vector_nearest_neighbor.cpp:59-79 now uniquifies the appended names (distance/distance_2...) and writes them by index after the attribute copy, so an input column can no longer shadow the computed distance. |
| `R1-processing-P2-45` | #1946 | P2 | already-fixed | none | — | vector_multipart_to_singlepart.h:42 already types the sink with QgsWkbTypes::singleType(source->wkbType()), so singlepart geometries are accepted. |

## Local runtime verification (2026-12-07, Windows MSVC debug build, real binaries)

The full build reached 10,944/10,956 edges; the only failures are pre-existing
POSIX-only test TUs (`unistd.h`/`execinfo.h`) that the Windows configuration does
not exclude. The ten targets touched by this PR were rebuilt incrementally
(36 edges, 0 errors) and executed with the project's runtime environment
(Qt, vcpkg debug bin, PROJ_DATA/GDAL_DATA, offscreen):

| binary | filter | result |
|---|---|---|
| test_surface_snapshot | (all) | All tests passed (18,099 assertions in 7 cases) |
| test_capability_knowledge | (all) | All tests passed (1,654 assertions in 18 cases) |
| test_scientific_contract_10 | (all) | All tests passed (1,771 assertions in 5 cases) |
| test_swarm_fix_core | (all) | All tests passed (117 assertions in 5 cases) |
| test_lab_batch | (all) | All tests passed (55 assertions in 9 cases) |
| test_opencv_operators | `Streamed Sobel and Laplacian*` | All tests passed (20 assertions) |
| test_data_platform_surface | `dataset:stats counts across*` | All tests passed (12 assertions) |
| test_agentbench_evaluator | `two same-kind faults*` | All tests passed (6 assertions) |
| test_io_operators | `io:reproject refuses*` | All tests passed (11 assertions) |
| test_mcp_server | `MCP sandbox is default-deny*` | All tests passed (72 assertions) |

The D8 sidecar default is a STRING in the generator's format
(`"default": "true"`), not a JSON boolean; the earlier hand edit used a boolean
and the drift test caught the type difference — the parses-diff loop on the
Catch2 expansion is what identified it.

## Plain issues

- #1682 — verified fixed at HEAD: Windows (`ci.yml:526/540/569`) and macOS
  (`ci.yml:755/775/792`) configure with `ENABLE_TESTS=ON`, run the
  platform-sensitive ctest subset and an install + CLI `--help` smoke; a
  dispatch-only Windows test tier and the macOS opt-in lane exist.
- #1800 — every checklist item verified fixed at HEAD: BCT-14 (leak detection
  on, ODR off with a written reason), BCT-15 (#798 case has real assertions),
  BCT-18 (dead download code gone, SHA256, commit pin), BCT-19 (manifest after
  linuxdeploy + CI job), BCT-21 (tier 2 sets the strict SHA flag), UIR-11
  (RAII palette/font scopes, sizeHint-based scroll oracle, root-permission note).
- #1751 — sleep-then-assert sites 171 → 128 (scanner `--window 2`); the
  remaining sites need per-site judgement (survival / negative waits keep a
  bounded fixed window) and stay tracked on the issue.

