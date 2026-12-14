// tests/test_harness_evidence.cpp
//
// Harness 8.0 (Areas E/F/G): evidence sidecars, plan pins, and the
// deterministic plan fingerprint. Unit-level, deterministic, runtime-written
// fixtures only.

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <json/json.h>
#include <json/reader.h>

#include "agent/harness/agent_plan.h"
#include "agent/harness/context_ledger.h"
#include "agent/harness/evidence.h"
#include "agent/harness/harness_verification.h"
#include "agent/harness/plan_tools.h"

#include <workflow/workflow_run.h>

#include <gdal_priv.h>

#include <fstream>

using namespace sicnu::agent::harness;

namespace {

/// Minimal valid single-band raster so verifyArtifact exercises real GDAL
/// paths (bounded 8x8).
std::string writeTinyRaster( const QString &path )
{
    static const bool kRegistered = [] {
        GDALAllRegister();
        return true;
    }();
    ( void )kRegistered;
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
        return {};
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 8, 8, 1, GDT_Float32, nullptr );
    if ( !ds )
        return {};
    double geoTransform[6] = { 500000.0, 30.0, 0.0, 5000000.0, 0.0, -30.0 };
    ds->SetGeoTransform( geoTransform );
    OGRSpatialReference srs;
    if ( srs.importFromEPSG( 32650 ) == OGRERR_NONE )
    {
        char *wkt = nullptr;
        srs.exportToWkt( &wkt );
        ds->SetProjection( wkt );
        CPLFree( wkt );
    }
    float row[8] = {};
    for ( int y = 0; y < 8; ++y )
    {
        for ( int x = 0; x < 8; ++x )
            row[x] = static_cast<float>( x + y ) / 16.0f;
        ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, y, 8, 1, row, 8, 1, GDT_Float32, 0, 0 );
    }
    GDALClose( ds );
    return path.toStdString();
}

Json::Value parseFile( const std::string &path )
{
    QFile file( QString::fromStdString( path ) );
    if ( !file.open( QIODevice::ReadOnly ) )
        return Json::Value();
    const QByteArray raw = file.readAll();
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    if ( !reader->parse( raw.constData(), raw.constData() + raw.size(), &parsed, &errors ) )
        return Json::Value();
    return parsed;
}

} // namespace

TEST_CASE( "plan fingerprint is deterministic and science-sensitive",
           "[harness][evidence8]" )
{
    Json::Value docA( Json::objectValue );
    docA["schema_version"] = "2.0";
    docA["kind"] = "execution_plan";
    docA["plan_id"] = "plan-a";
    docA["intent"] = "ndvi";
    Json::Value stepsA( Json::arrayValue );
    Json::Value step( Json::objectValue );
    step["id"] = "s1";
    step["operator_id"] = "rs:ndvi";
    step["params"]["scale"] = 1.0;
    stepsA.append( step );
    docA["steps"] = stepsA;

    AgentPlan a;
    HarnessError error;
    REQUIRE( readAgentPlan( docA, a, error ) );
    const std::string fingerprintA = planFingerprint( a );

    // Same science, different plan id: identical fingerprint.
    docA["plan_id"] = "plan-renamed";
    AgentPlan renamed;
    REQUIRE( readAgentPlan( docA, renamed, error ) );
    CHECK( planFingerprint( renamed ) == fingerprintA );

    // Changed science: different fingerprint.
    Json::Value docB = docA;
    docB["steps"][0]["params"]["scale"] = 0.0001;
    AgentPlan b;
    REQUIRE( readAgentPlan( docB, b, error ) );
    CHECK( planFingerprint( b ) != fingerprintA );
}

TEST_CASE( "compiled workflow carries run metadata (cleanup, pins, fingerprint)",
           "[harness][evidence8]" )
{
    Json::Value doc( Json::objectValue );
    doc["schema_version"] = "2.0";
    doc["kind"] = "execution_plan";
    doc["plan_id"] = "plan-meta";
    doc["intent"] = "ndvi";
    doc["cleanup"] = "keep_outputs";
    Json::Value pins( Json::objectValue );
    Json::Value datasets( Json::objectValue );
    Json::Value pin( Json::objectValue );
    pin["asset_entity_id"] = "asset-7";
    datasets["primary"] = pin;
    pins["datasets"] = datasets;
    doc["pins"] = pins;
    Json::Value steps( Json::arrayValue );
    Json::Value step( Json::objectValue );
    step["id"] = "s1";
    step["operator_id"] = "rs:ndvi";
    steps.append( step );
    doc["steps"] = steps;
    doc["inputs"] = Json::Value( Json::arrayValue );
    Json::Value input( Json::objectValue );
    input["name"] = "primary";
    input["ref"] = "asset-7";
    doc["inputs"].append( input );

    AgentPlan plan;
    HarnessError error;
    REQUIRE( readAgentPlan( doc, plan, error ) );
    REQUIRE( validateAgentPlan( plan ).empty() );
    HarnessError compileError;
    const std::string workflowJson = compilePlanToWorkflowJson( plan, compileError );
    REQUIRE_FALSE( workflowJson.empty() );

    Json::Value compiled;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    REQUIRE( reader->parse( workflowJson.c_str(), workflowJson.c_str() + workflowJson.size(),
                            &compiled, &errors ) );
    CHECK( compiled["metadata"]["cleanup"].asString() == "keep_outputs" );
    CHECK( compiled["metadata"]["plan_fingerprint"].asString() == planFingerprint( plan ) );
    CHECK( compiled["metadata"]["pins"]["datasets"]["primary"]["asset_entity_id"].asString()
           == "asset-7" );
}

TEST_CASE( "plan pins refuse mismatched input identity", "[harness][evidence8]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string raster = writeTinyRaster( dir.filePath( QStringLiteral( "scene.tif" ) ) );

    Json::Value doc( Json::objectValue );
    doc["schema_version"] = "2.0";
    doc["kind"] = "execution_plan";
    doc["plan_id"] = "plan-pins";
    Json::Value steps( Json::arrayValue );
    Json::Value step( Json::objectValue );
    step["id"] = "s1";
    step["operator_id"] = "rs:ndvi";
    steps.append( step );
    doc["steps"] = steps;
    Json::Value input( Json::objectValue );
    input["name"] = "primary";
    input["ref"] = raster;
    doc["inputs"].append( input );
    Json::Value pins( Json::objectValue );
    Json::Value datasets( Json::objectValue );
    Json::Value pin( Json::objectValue );
    pin["path"] = raster;
    datasets["primary"] = pin;
    pins["datasets"] = datasets;
    doc["pins"] = pins;

    AgentPlan plan;
    HarnessError error;
    REQUIRE( readAgentPlan( doc, plan, error ) );

    // Pin matches the resolved input: identity holds.
    CHECK( validatePlanIdentity( plan ).code.empty() );

    // Pin to a different path: typed identity mismatch.
    Json::Value swappedPin( Json::objectValue );
    swappedPin["path"] = dir.filePath( QStringLiteral( "other.tif" ) ).toStdString();
    plan.pins["datasets"]["primary"] = swappedPin;
    const HarnessError mismatch = validatePlanIdentity( plan );
    CHECK( mismatch.code == "IDENTITY_MISMATCH" );
    CHECK( mismatch.recoverable );
}

TEST_CASE( "uncertainty sidecars are written only from operator-declared facts",
           "[harness][evidence8]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string raster = writeTinyRaster( dir.filePath( QStringLiteral( "rx_out.tif" ) ) );

    sicnu::workflow::StepPlan step;
    step.stepId = "detect";
    step.operatorId = "rs:rx_anomaly";
    step.outputLayerPath = raster;
    step.resultPayload["uncertainty"]["threshold"] = 3.5;
    step.resultPayload["uncertainty"]["method"] = "rx";

    const std::vector<sicnu::workflow::StepPlan> steps{ step };
    const evidence::UncertaintyHarvest harvest =
        evidence::harvestUncertainty( steps, raster );
    CHECK( harvest.declared );

    // No fabrication for an artifact no step declared uncertainty about.
    const evidence::UncertaintyHarvest none =
        evidence::harvestUncertainty( steps, "/other/path.tif" );
    CHECK_FALSE( none.declared );
    const evidence::SidecarResult skipped = evidence::writeUncertaintySidecar(
        "/other/path.tif", none );
    CHECK_FALSE( skipped.written );
    CHECK( skipped.error.empty() );
    CHECK_FALSE( QFileInfo::exists( QString::fromStdString( "/other/path.tif" ) ) );

    const evidence::SidecarResult written =
        evidence::writeUncertaintySidecar( raster, harvest );
    REQUIRE( written.written );
    CHECK( written.path == raster + ".uncertainty.json" );

    const Json::Value sidecar = parseFile( written.path );
    CHECK( sidecar["kind"].asString() == "uncertainty_sidecar" );
    CHECK( sidecar["source"].asString() == "operator_declared" );
    CHECK( sidecar["facts"][0]["operator_id"].asString() == "rs:rx_anomaly" );

    // Verification now sees the sidecar the harness wrote.
    VerificationExpectations expectations;
    expectations.requireUncertainty = true;
    const ArtifactVerification verified = verifyArtifact( raster, expectations );
    bool uncertaintyPresent = false;
    for ( const VerificationCheck &check : verified.checks )
        uncertaintyPresent |= check.check == "uncertainty_present" && check.passed;
    CHECK( uncertaintyPresent );
}

TEST_CASE( "run-identity provenance never overwrites the engine sidecar",
           "[harness][evidence8]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string artifact = dir.filePath( QStringLiteral( "product.tif" ) ).toStdString();
    {
        std::ofstream stream( artifact, std::ios::binary );
        stream << "placeholder";
    }

    Json::Value identity( Json::objectValue );
    identity["run_id"] = "run-1";
    identity["plan_fingerprint"] = "abcdef0123456789";

    const evidence::SidecarResult written =
        evidence::writeProvenanceSidecarIfAbsent( artifact, identity );
    REQUIRE( written.written );

    const Json::Value harnessSidecar = parseFile( artifact + ".provenance.json" );
    CHECK( harnessSidecar["kind"].asString() == "harness_provenance" );
    CHECK( harnessSidecar["run"]["run_id"].asString() == "run-1" );

    // Replace the harness envelope with the shape the workflow engine itself
    // writes: derivation provenance, no harness "kind" envelope. The second
    // write attempt must recognize that this is authoritative provenance and
    // leave the bytes untouched; merely calling the writer twice would only
    // test harness-on-harness idempotence.
    const QString sidecarPath = QString::fromStdString( artifact + ".provenance.json" );
    REQUIRE( QFile::remove( sidecarPath ) );
    const QByteArray engineBytes = R"json({"derivation":{"operator":"rs:engine","inputs":["input.tif"],"created_by":"workflow-engine"}})json";
    {
        QFile engineSidecar( sidecarPath );
        REQUIRE( engineSidecar.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        REQUIRE( engineSidecar.write( engineBytes ) == engineBytes.size() );
    }

    const evidence::SidecarResult second =
        evidence::writeProvenanceSidecarIfAbsent( artifact, identity );
    CHECK_FALSE( second.written );
    CHECK( second.error.empty() );

    QFile after( sidecarPath );
    REQUIRE( after.open( QIODevice::ReadOnly ) );
    CHECK( after.readAll() == engineBytes );
}

TEST_CASE( "verification evidence sidecar records verdict and quality",
           "[harness][evidence8]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string raster = writeTinyRaster( dir.filePath( QStringLiteral( "final.tif" ) ) );

    VerificationExpectations expectations;
    const ArtifactVerification verified = verifyArtifact( raster, expectations );
    REQUIRE( verified.verdict != Verdict::Fail );

    Json::Value identity( Json::objectValue );
    identity["run_id"] = "run-2";
    const evidence::UncertaintyHarvest noFacts;
    const evidence::SidecarResult written = evidence::writeVerificationEvidence(
        raster, verified, expectations, identity, noFacts );
    REQUIRE( written.written );

    const Json::Value evidence = parseFile( written.path );
    CHECK( evidence["kind"].asString() == "verification_evidence" );
    CHECK( evidence["verification"]["verdict"].asString() ==
           verdictToStringWire( verified.verdict ) );
    CHECK( evidence["quality"]["verdict"].asString() == verdictToStringWire( verified.verdict ) );
    CHECK( evidence["quality"]["uncertainty_declared"].asBool() == false );
    CHECK( evidence["run"]["run_id"].asString() == "run-2" );
}

TEST_CASE( "adversarial-review remediations hold", "[harness][evidence8][review]" )
{
    SECTION( "duplicate input slot names are rejected (pin bypass)" )
    {
        Json::Value doc( Json::objectValue );
        doc["schema_version"] = "2.0";
        doc["kind"] = "execution_plan";
        doc["plan_id"] = "plan-dup";
        Json::Value steps( Json::arrayValue );
        Json::Value step( Json::objectValue );
        step["id"] = "s1";
        step["operator_id"] = "rs:ndvi";
        steps.append( step );
        doc["steps"] = steps;
        Json::Value a( Json::objectValue );
        a["name"] = "primary";
        a["ref"] = "/data/a.tif";
        doc["inputs"].append( a );
        Json::Value b( Json::objectValue );
        b["name"] = "primary";
        b["ref"] = "/data/b.tif";
        doc["inputs"].append( b );

        AgentPlan plan;
        HarnessError error;
        REQUIRE( readAgentPlan( doc, plan, error ) );
        const auto issues = validateAgentPlan( plan );
        bool dupReported = false;
        for ( const auto &issue : issues )
            dupReported |= issue.error.summary.find( "Duplicate input slot name" )
                           != std::string::npos;
        CHECK( dupReported );
    }

    SECTION( "a non-object pins block is a typed error, never silently dropped" )
    {
        Json::Value doc( Json::objectValue );
        doc["schema_version"] = "2.0";
        doc["kind"] = "execution_plan";
        doc["plan_id"] = "plan-bad-pins";
        Json::Value steps( Json::arrayValue );
        Json::Value step( Json::objectValue );
        step["id"] = "s1";
        step["operator_id"] = "rs:ndvi";
        steps.append( step );
        doc["steps"] = steps;
        doc["pins"] = "primary=/data/a.tif";

        AgentPlan plan;
        HarnessError error;
        CHECK_FALSE( readAgentPlan( doc, plan, error ) );
        CHECK( error.code == "INVALID_PLAN" );
    }

    SECTION( "model pins that do not resolve are MODEL_NOT_READY" )
    {
        Json::Value doc( Json::objectValue );
        doc["schema_version"] = "2.0";
        doc["kind"] = "execution_plan";
        doc["plan_id"] = "plan-model-pin";
        Json::Value steps( Json::arrayValue );
        Json::Value step( Json::objectValue );
        step["id"] = "s1";
        step["operator_id"] = "rs:ndvi";
        steps.append( step );
        doc["steps"] = steps;
        doc["inputs"] = Json::Value( Json::arrayValue );
        Json::Value pins( Json::objectValue );
        pins["model"] = "no-such-model-in-catalog@1";
        doc["pins"] = pins;

        AgentPlan plan;
        HarnessError error;
        REQUIRE( readAgentPlan( doc, plan, error ) );
        const HarnessError mismatch = validatePlanIdentity( plan );
        CHECK( mismatch.code == "MODEL_NOT_READY" );
    }

    SECTION( "fingerprint covers pins and cleanup" )
    {
        Json::Value doc( Json::objectValue );
        doc["schema_version"] = "2.0";
        doc["kind"] = "execution_plan";
        doc["plan_id"] = "plan-fp";
        Json::Value steps( Json::arrayValue );
        Json::Value step( Json::objectValue );
        step["id"] = "s1";
        step["operator_id"] = "rs:ndvi";
        steps.append( step );
        doc["steps"] = steps;
        AgentPlan plan;
        HarnessError error;
        REQUIRE( readAgentPlan( doc, plan, error ) );
        const std::string base = planFingerprint( plan );

        plan.cleanup = "keep_outputs";
        const std::string afterCleanup = planFingerprint( plan );
        CHECK( afterCleanup != base );

        Json::Value pins( Json::objectValue );
        Json::Value datasets( Json::objectValue );
        Json::Value pin( Json::objectValue );
        pin["path"] = "/data/a.tif";
        datasets["primary"] = pin;
        pins["datasets"] = datasets;
        plan.pins = pins;
        CHECK( planFingerprint( plan ) != afterCleanup );
    }

    SECTION( "verification evidence read-back is run-scoped" )
    {
        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        const std::string raster = writeTinyRaster( dir.filePath( QStringLiteral( "reuse.tif" ) ) );
        VerificationExpectations expectations;
        const ArtifactVerification verified = verifyArtifact( raster, expectations );
        Json::Value identity( Json::objectValue );
        identity["run_id"] = "run-A";
        const evidence::UncertaintyHarvest noFacts;
        const auto written = evidence::writeVerificationEvidence( raster, verified, expectations,
                                                                  identity, noFacts );
        REQUIRE( written.written );

        // Same run: authoritative reuse. Different run: fresh evaluation.
        const auto reused = evidence::readVerificationEvidence( raster, "run-A" );
        REQUIRE( reused.has_value() );
        CHECK( reused->verdict == verified.verdict );
        CHECK( reused->checks.size() == verified.checks.size() );
        CHECK_FALSE( evidence::readVerificationEvidence( raster, "run-B" ).has_value() );
    }
}

TEST_CASE( "an unverifiable extent degrades to a warning, never a false FAIL",
           "[harness][evidence][extent]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    // A ROTATED geotransform is not an error: the coverage check simply
    // cannot answer for it. The check must ride as an honest warning
    // (PASS_WITH_WARNINGS) — escalating it to error severity fails a valid
    // product for a property it never claimed.
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    const QString path = dir.filePath( QStringLiteral( "rotated.tif" ) );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 8, 8, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double rotatedGt[6] = { 500000.0, 30.0, 10.0, 5000000.0, 5.0, -30.0 };
    ds->SetGeoTransform( rotatedGt );
    OGRSpatialReference srs;
    if ( srs.importFromEPSG( 32650 ) == OGRERR_NONE )
    {
        char *wkt = nullptr;
        srs.exportToWkt( &wkt );
        ds->SetProjection( wkt );
        CPLFree( wkt );
    }
    float row[8] = {};
    for ( int y = 0; y < 8; ++y )
        ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, y, 8, 1, row, 8, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );

    VerificationExpectations expectations;
    expectations.crs = "EPSG:32650";
    Json::Value extent( Json::objectValue );
    extent["xmin"] = 499990.0;
    extent["ymin"] = 4999760.0;
    extent["xmax"] = 500250.0;
    extent["ymax"] = 5000010.0;
    expectations.expectedExtent = extent;

    const ArtifactVerification verified = verifyArtifact( path.toStdString(), expectations );
    bool extentCheckFound = false;
    for ( const VerificationCheck &check : verified.checks )
        if ( check.check == "extent_covers_aoi" )
        {
            extentCheckFound = true;
            INFO( "severity: " << check.severity );
            CHECK( check.passed == false );
            CHECK( check.severity == "warning" );
        }
    CHECK( extentCheckFound );
    CHECK( verified.verdict == Verdict::PassWithWarnings );
}

TEST_CASE( "a completed run with no verifiable artifacts never reads as success",
           "[harness][evidence][integrity]" )
{
    using namespace sicnu::workflow;
    auto run = std::make_shared<WorkflowRun>();
    REQUIRE( run->setRunId( "run-empty-outputs" ) );
    StepPlan step;
    step.stepId = "s1";
    step.operatorId = "rs:contrast_stretch";
    step.status = "Completed";
    step.outputLayerPath = ""; // completed without an output path
    run->setStepPlans( { step } );
    run->forceSetState( WorkflowRunState::Completed );

    // Observation surface (persistEvidence=false): strictly read-only.
    const Json::Value doc = runResultDocument( run, nullptr, false );
    CHECK( doc["status"].asString() == "failed" );
    CHECK( doc["verification"]["verdict"].asString() == "FAIL" );
    CHECK( doc["verification"]["reason"].asString().find( "claim without evidence" )
           != std::string::npos );
}

TEST_CASE( "a failed-run observation does not rewrite the plan binding",
           "[harness][evidence][integrity]" )
{
    using namespace sicnu::workflow;
    ContextLedger::instance().recordPlanBinding( "run-explain-failed", "plan-keep", "keep goal",
                                                 "ndvi", "pending", "fp-keep" );
    auto run = std::make_shared<WorkflowRun>();
    REQUIRE( run->setRunId( "run-explain-failed" ) );
    run->forceSetState( WorkflowRunState::Failed );
    run->setErrorMessage( "engine stopped" );

    const Json::Value observed = runResultDocument( run, nullptr, false );
    CHECK( observed["status"].asString() == "failed" );
    CHECK( observed["error"].asString() == "engine stopped" );

    bool sawBinding = false;
    for ( const Json::Value &binding : ContextLedger::instance().planBindings() )
    {
        if ( binding["run_id"].asString() != "run-explain-failed" )
            continue;
        sawBinding = true;
        CHECK( binding["plan_id"].asString() == "plan-keep" );
        CHECK( binding["goal"].asString() == "keep goal" );
        CHECK( binding["verification_status"].asString() == "pending" );
    }
    REQUIRE( sawBinding );

    const Json::Value persisted = runResultDocument( run, nullptr, true );
    CHECK( persisted["status"].asString() == "failed" );
    bool sawFail = false;
    for ( const Json::Value &binding : ContextLedger::instance().planBindings() )
    {
        if ( binding["run_id"].asString() != "run-explain-failed" )
            continue;
        sawFail = true;
        CHECK( binding["plan_id"].asString() == "plan-keep" );
        CHECK( binding["verification_status"].asString() == "FAIL" );
    }
    REQUIRE( sawFail );
}

TEST_CASE( "class-domain probe overflow surfaces INDETERMINATE, never a false pass",
           "[harness][evidence][lattice][2319]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    // More distinct values than the bounded probe (4096) means the declared
    // class domain cannot be evaluated — partial evidence is the lattice's
    // Indeterminate state, not PASS_WITH_WARNINGS comfort (#2319 X-AG-04-F01).
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    const QString path = dir.filePath( QStringLiteral( "continuous.tif" ) );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 100, 100, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double geoTransform[6] = { 500000.0, 30.0, 0.0, 5000000.0, 0.0, -30.0 };
    ds->SetGeoTransform( geoTransform );
    OGRSpatialReference srs;
    REQUIRE( srs.importFromEPSG( 32650 ) == OGRERR_NONE );
    char *wkt = nullptr;
    srs.exportToWkt( &wkt );
    ds->SetProjection( wkt );
    CPLFree( wkt );
    std::vector<float> values( 100u * 100u );
    for ( int y = 0; y < 100; ++y )
        for ( int x = 0; x < 100; ++x )
            values[static_cast<size_t>( y ) * 100 + x] = static_cast<float>( y * 100 + x );
    REQUIRE( ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 100, 100, values.data(),
                                               100, 100, GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
    VerificationExpectations expectations;
    expectations.kind = "raster";
    expectations.classValues = Json::Value( Json::arrayValue );
    expectations.classValues.append( 1.0 );
    expectations.classValues.append( 2.0 );
    const ArtifactVerification verified = verifyArtifact( path.toStdString(), expectations );
    REQUIRE( verified.verdict == Verdict::Indeterminate );
    bool sawIndeterminateClassCheck = false;
    for ( const VerificationCheck &check : verified.checks )
        if ( check.check == "class_values" && !check.passed && check.severity == "indeterminate" )
            sawIndeterminateClassCheck = true;
    CHECK( sawIndeterminateClassCheck );
}

TEST_CASE( "aggregateVerdict honours the shared result lattice",
           "[harness][evidence][lattice][2319]" )
{
    // Empty evidence is never a vacuous PASS.
    CHECK( aggregateVerdict( {} ) == Verdict::Indeterminate );
    const auto artifactWith = []( Verdict verdict ) {
        ArtifactVerification artifact;
        artifact.verdict = verdict;
        return artifact;
    };
    // Failure dominates every other state.
    CHECK( aggregateVerdict( { artifactWith( Verdict::Pass ), artifactWith( Verdict::Indeterminate ),
                               artifactWith( Verdict::Fail ) } ) == Verdict::Fail );
    // Indeterminate outranks pass-family outcomes — partial evidence surfaces.
    CHECK( aggregateVerdict( { artifactWith( Verdict::Pass ),
                               artifactWith( Verdict::Indeterminate ) } ) == Verdict::Indeterminate );
    CHECK( aggregateVerdict( { artifactWith( Verdict::PassWithWarnings ),
                               artifactWith( Verdict::Indeterminate ) } ) == Verdict::Indeterminate );
    // Warning tier survives only when nothing worse is present.
    CHECK( aggregateVerdict( { artifactWith( Verdict::Pass ),
                               artifactWith( Verdict::PassWithWarnings ) } ) == Verdict::PassWithWarnings );
    CHECK( aggregateVerdict( { artifactWith( Verdict::Pass ) } ) == Verdict::Pass );
}
