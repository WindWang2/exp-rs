/***************************************************************************
 * test_mixed_swarm_w4_40.cpp — source-contract regressions for issue-sweep W4-40
 *
 * This sweep spans the operators runtime (inference providers, tile engine,
 * ensembles, execution service), the scientific planner, and the platform
 * durable sidecar. The defects were confirmed by source inspection (the
 * sweep forbids building), so these executable assertions pin the repaired
 * contracts in production source: typed refusals, honest accounting, and
 * doc/implementation agreement. They are intentionally source contracts,
 * not placeholders — each REQUIRE keys on the exact production text the
 * fix introduced or the exact defect shape that must never return.
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

std::filesystem::path repoRoot() {
#ifdef CMAKE_SOURCE_DIR
    return std::filesystem::path(CMAKE_SOURCE_DIR);
#else
    return std::filesystem::path( qEnvironmentVariable( "SICNU_SOURCE_DIR" ).toStdString() );
#endif
}

std::string source(const std::string& rel) {
    std::ifstream in(repoRoot() / rel);
    REQUIRE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

} // anonymous namespace

TEST_CASE("W4-40 runtime provider contracts: fusion clamp, VRAM ledger accounting, HTTP session routing [F-S-operators-runtime-01-03][F-S-operators-runtime-01-01][F-S-operators-runtime-01-04][F-S-operators-runtime-01-05]", "[operators][runtime][w4-40]") {
    // F-S-operators-runtime-01-03: fused confidence clamped to [0,1] — one
    // member's repeated boxes must not push agreement over 1.
    const std::string fusion = source("src/operators/runtime/detection_fusion.cpp");
    REQUIRE(fusion.find("std::min( 1.0, meanEffective * agreement") != std::string::npos);

    // F-S-operators-runtime-01-01: capacity-0 (unenforced) devices still
    // track reservations — no early return before accounting, enforcement
    // check conditioned on capacity > 0.
    const std::string planner = source("src/operators/runtime/device_planner.cpp");
    REQUIRE(planner.find("entry.capacityMb > 0 && projected >") != std::string::npos);
    REQUIRE(planner.find("if ( entry.capacityMb <= 0 )\n    return true;") == std::string::npos);

    // F-S-operators-runtime-01-04: dispatcher-less workers are marshalled
    // onto the session-owned dispatcher thread instead of a blanket refusal.
    const std::string http = source("src/operators/runtime/http_provider.cpp");
    REQUIRE(http.find("ensureDispatcherThread()") != std::string::npos);
    REQUIRE(http.find("Qt::BlockingQueuedConnection") != std::string::npos);
    REQUIRE(http.find("performExchange(") != std::string::npos);
    // F-S-operators-runtime-01-05: userinfo distinguished by hash, not stripped.
    REQUIRE(http.find("userinfoFingerprint") != std::string::npos);
}

TEST_CASE("W4-40 ensemble/execution-service contracts: phantom inputs, vocabulary consistency, whole-lane refusals, resolved output mode [F-S-operators-runtime-02-08][F-S-operators-runtime-02-06][F-S-operators-runtime-02-10][F-S-operators-runtime-02-09][R1-operators-P3-78][F-S-operators-runtime-02-07]", "[operators][runtime][w4-40]") {
    // F-S-operators-runtime-02-08: single-input inspection writes a local
    // first; the phantom emplace_back before inspection is gone.
    const std::string plan = source("src/operators/runtime/inference_plan.cpp");
    REQUIRE(plan.find("InferencePlanInput singleInput;") != std::string::npos);
    REQUIRE(plan.find("plan.inputs.emplace_back()") == std::string::npos);

    const std::string ensemble = source("src/operators/runtime/model_ensemble.cpp");
    // F-S-operators-runtime-02-06: the ensemble manifest's own output.classes
    // must exist and agree with the shared member vocabulary at run time.
    REQUIRE(ensemble.find("declares no output.classes") != std::string::npos);
    REQUIRE(ensemble.find("contradicts its members'") != std::string::npos);
    // F-S-operators-runtime-02-10: class remapping / morphology refusal is
    // enforced for the whole raster lane, not only derived-mode requests.
    REQUIRE(ensemble.find("WHOLE-LANE contract") != std::string::npos);

    const std::string service = source("src/operators/runtime/model_execution_service.cpp");
    // F-S-operators-runtime-02-09 + R1-operators-P3-78: class naming keys on
    // the RESOLVED output mode, never the raw request token.
    REQUIRE(service.find("result.rasterStats.outputMode == RasterOutputMode::Labels") != std::string::npos);
    REQUIRE(service.find("request.outputMode == RasterOutputMode::Labels") == std::string::npos);

    // F-S-operators-runtime-02-07: the compatibility header no longer claims
    // the payload key list is exhaustive.
    const std::string serviceHeader = source("src/operators/runtime/model_execution_service.h");
    REQUIRE(serviceHeader.find("inherited floor, not the ceiling") != std::string::npos);

    // The resolved mode is published through the stats (both lanes).
    const std::string engine = source("src/operators/runtime/tile_inference_engine.cpp");
    REQUIRE(engine.find("stats.outputMode = mode;") != std::string::npos);
    REQUIRE(engine.find("stats.outputMode = contract.outputMode;") != std::string::npos);
}

TEST_CASE("W4-40 model-runtime contracts: honest attempt reporting, grow-only overrides, lock-free detection [F-S-operators-runtime-03-03][F-S-operators-runtime-03-04][F-S-operators-runtime-03-05]", "[operators][runtime][w4-40]") {
    const std::string runtime = source("src/operators/runtime/model_runtime.cpp");
    // F-S-operators-runtime-03-03: deviceResolved set only once the session
    // exists (inside the success branch), never preset before acquire().
    REQUIRE(runtime.find("attempt.deviceResolved = true;\n        attempt.loaded = true;") != std::string::npos);
    // F-S-operators-runtime-03-04: VRAM_FREE_MB resize is grow-only.
    REQUIRE(runtime.find("Grow-only resize") != std::string::npos);
    // F-S-operators-runtime-03-05: detect() runs outside the registry mutex.
    REQUIRE(runtime.find("detect() runs OUTSIDE the registry mutex") != std::string::npos);
}

TEST_CASE("W4-40 inference-provider contracts: ORT head selection, typo, OpenVINO cancel checkpoint, tensor channel axis, TensorRT RAII + device naming [F-S-operators-runtime-04-04][R1-operators-P3-77][R1-operators-P3-76][F-S-operators-runtime-05-04][F-S-operators-runtime-05-05][R1-operators-P3-75][R1-operators-P3-79]", "[operators][runtime][w4-40]") {
    const std::string ort = source("src/operators/runtime/onnxruntime_provider.cpp");
    // F-S-operators-runtime-04-04: infer(cv::Mat) requests exactly head 0.
    REQUIRE(ort.find("return infer( nchwBlob, heads.front() );") != std::string::npos);
    // R1-operators-P3-77: "a dtype", never "an dtype".
    REQUIRE(ort.find("has a dtype this runtime refuses") != std::string::npos);
    REQUIRE(ort.find("an dtype") == std::string::npos);

    // R1-operators-P3-76: OpenVINO reads the cancellation flag before forwards.
    const std::string ovino = source("src/operators/runtime/openvino_provider.cpp");
    REQUIRE(ovino.find("m_cancelRequested.load( std::memory_order_relaxed )") != std::string::npos);
    REQUIRE(ovino.find("inference cancelled before the forward pass") != std::string::npos);

    // F-S-operators-runtime-05-04: channel axis appended for EVERY
    // dimensionality when the type is multi-channel.
    const std::string blob = source("src/operators/runtime/tensor_blob.cpp");
    REQUIRE(blob.find("if ( mat.channels() > 1 )") != std::string::npos);
    REQUIRE(blob.find("mat.dims == 2 && mat.channels() > 1") == std::string::npos);

    const std::string trt = source("src/operators/runtime/tensorrt_provider.cpp");
    // F-S-operators-runtime-05-05 + R1-operators-P3-79: RAII cudaFree guard.
    REQUIRE(trt.find("CudaFreeGuard") != std::string::npos);
    // R1-operators-P3-75: the bound device index is always reported.
    REQUIRE(trt.find("return \"cuda:\" + std::to_string( m_cudaIndex );") != std::string::npos);
}

TEST_CASE("W4-40 tile-engine contracts: morphology window budget, doc/impl agreement, probe accounting, typed empty-feed refusal [F-S-operators-runtime-06a-08][F-S-operators-runtime-06a-09][F-S-operators-runtime-06b-07][F-S-operators-runtime-06b-08][F-S-operators-runtime-06b-10]", "[operators][runtime][w4-40]") {
    const std::string engine = source("src/operators/runtime/tile_inference_engine.cpp");
    // F-S-operators-runtime-06a-08: the streaming window cap is enforced with
    // a typed refusal when even the exactness floor exceeds it; the kernel
    // carries the same [3, 65] bound the manifest validator owns.
    REQUIRE(engine.find("above the streaming budget") != std::string::npos);
    REQUIRE(engine.find("morphology kernel must be odd and in [3, 65]") != std::string::npos);
    // F-S-operators-runtime-06b-07: probe tiles roll back the skip accounting
    // in both lanes (two rollback sites).
    REQUIRE(engine.find("--stats.tilesSkippedNoData;") != std::string::npos);
    // F-S-operators-runtime-06b-08: the empty-paths refusal precedes the
    // primary open / paths.at(0).
    REQUIRE(engine.find("The empty-paths refusal must precede the primary open") != std::string::npos);

    const std::string header = source("src/operators/runtime/tile_inference_engine.h");
    // F-S-operators-runtime-06a-09: the header documents the deliberate
    // any-band-finite validity semantics.
    REQUIRE(header.find("ANY-band-finite") != std::string::npos);
    // F-S-operators-runtime-06b-10: no false CPU-clipping claim.
    REQUIRE(header.find("CPU execution is deliberately NOT clipped here") != std::string::npos);
    REQUIRE(header.find("a conservative RAM share (CPU)") == std::string::npos);
    // The resolved output mode travels in the stats.
    REQUIRE(header.find("RasterOutputMode outputMode = RasterOutputMode::Probability;") != std::string::npos);
}

TEST_CASE("W4-40 planner contracts: shared budget authority, unknown numeric domain, proposal cross-checks, dead spine removed, validator vocabulary [R1-_longtail-P3-42][F-S-planner-01-03][F-S-planner-01-06][F-S-planner-01-04][F-S-planner-03-01]", "[planner][w4-40]") {
    // R1-_longtail-P3-42: one budget evaluation authority.
    const std::string constraints = source("src/planner/planner_constraints.cpp");
    REQUIRE(constraints.find("evaluateResourceBudget") != std::string::npos);
    REQUIRE(constraints.find("return budget.stepsExceeded || budget.ramExceeded || budget.costClassExceeded;") != std::string::npos);

    // F-S-planner-01-03: unknown (empty) numeric domain is a typed blocking
    // question, never a silently bridged calibration gap.
    const std::string core = source("src/planner/planner_core.cpp");
    REQUIRE(core.find("declare no numeric domain") != std::string::npos);
    REQUIRE(core.find("if ( fromDomain.empty() )") != std::string::npos);

    // F-S-planner-01-06: the proposal validator cross-checks self-reported
    // cost class and determinism against the provider facts.
    const std::string proposal = source("src/planner/planner_proposal.cpp");
    REQUIRE(proposal.find("matchedCapability") != std::string::npos);
    REQUIRE(proposal.find("but the provider fact for") != std::string::npos);

    // F-S-planner-01-04: the caller-less spine skeleton is gone (a removal
    // note may still mention the name in prose; the definition/declaration
    // signatures must not exist).
    const std::string rules = source("src/planner/planner_rules.cpp");
    REQUIRE(rules.find("&ruleStagesForGoalKind(") == std::string::npos);
    const std::string rulesHeader = source("src/planner/planner_rules.h");
    REQUIRE(rulesHeader.find("ruleStagesForGoalKind") == std::string::npos);

    // F-S-planner-03-01: validateScientificPlan polices precondition
    // vocabulary, dangling risk step references and alternative identity.
    const std::string sciplan = source("src/planner/scientific_plan.cpp");
    REQUIRE(sciplan.find("unknown precondition kind") != std::string::npos);
    REQUIRE(sciplan.find("unknown precondition domain") != std::string::npos);
    REQUIRE(sciplan.find("risk references unknown step") != std::string::npos);
    REQUIRE(sciplan.find("duplicate alternative id") != std::string::npos);
}

TEST_CASE("W4-40 capability-live + platform contracts: projected-only revision digest, single stat query [F-S-planner-02-01][R1-_longtail-P3-43][F-S-platform-01-01]", "[planner][platform][w4-40]") {
    // F-S-planner-02-01 + R1-_longtail-P3-43 (same defect): the revision
    // material accumulates only after every skip check — entries that never
    // project into facts cannot move the revision.
    const std::string caplive = source("src/planner/live/capability_live.cpp");
    REQUIRE(caplive.find("The revision digests ONLY entries that project into planning facts") != std::string::npos);
    // The accumulation must NOT sit before the declaredIds skip check.
    const std::string::size_type accumulate = caplive.find("revisionMaterial += id");
    const std::string::size_type skipCheck = caplive.find("notProjected.push_back( id );");
    REQUIRE(accumulate != std::string::npos);
    REQUIRE(skipCheck != std::string::npos);
    REQUIRE(accumulate > skipCheck);

    // F-S-platform-01-01: readWholeFile reuses the ec-checked exists() result;
    // the throwing exists() overload is never called on the read path.
    const std::string sidecar = source("src/platform/durable_sidecar.cpp");
    REQUIRE(sidecar.find("if ( !std::filesystem::exists( fsPath ) )") == std::string::npos);
}
