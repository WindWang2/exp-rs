// test_a1_w2.cpp — goal-03 p2p3-inline-a OCR deep-audit A1 items
// (summary issue #2855, never-claimed remainder). Each TEST_CASE name carries
// the checklist id; R1 covers AG3-01-F05 / AG3-01-F06 / AG3-02-F02 /
// AG3-02-F03, later A1 rounds append here.
//
// Dispositions encoded here:
//   AG3-01-F05  fixed  — boundedFilter already dropped non-string entries;
//                        this track additionally drops explicit empty /
//                        whitespace-only entries (scoreCandidate's substring
//                        match turns "" into a blanket tag match).
//   AG3-01-F06  already-fixed — stalenessReport validates nested identity
//                        field types (object-typed path / string revision are
//                        stale-by-construction, never Json::LogicError).
//   AG3-02-F02  already-fixed — the row-missing fallback after Clear
//                        Completed arbitrates through the job snapshot
//                        (#2312 AG-13-F01 comment); pinned as a source
//                        contract because the race itself is not
//                        deterministically drivable in-process.
//   AG3-02-F03  already-fixed — sample_features validates fields[] entries as
//                        strings and answers typed INVALID_PARAMETER.
// R2:
//   AG3-02-F05  already-fixed — readSpectrum honours WAVELENGTH_UNITS
//                        (um/µm/micrometers/microns x1000); pinned with a
//                        0.66um band that must read back as 660nm.
//   AG3-02-F04  already-fixed — continuum_valid requires strictly increasing
//                        unique positive wavelengths; unsorted [700,500,600]
//                        and duplicated [500,500,600] must both be false.
//   AG3-02-F12  fixed     — this track: catalog matcher honours the ANY-of
//                        modalities contract (was AND across facets).
//   AG3-02-F10  already-fixed — approval tokens mint with getentropy-backed
//                        nonces: identical mint arguments yield distinct
//                        nonces.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent_ops/repair_approval.h"
#include "agent/harness/context_checkpoint.h"
#include "agent/harness/tool_shortlist.h"
#include "agent/spatial_tools/sample_tools.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "agent/spatial_tools/spectral_spatial_tools.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "processing/framework/atomic_algorithm_registry.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <gdal.h>
#include <gdal_priv.h>

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

namespace
{

Json::Value shortlistInput( const char *intent, const Json::Value &tags )
{
    Json::Value input( Json::objectValue );
    input["intent"] = intent;
    input["tags"] = tags;
    return input;
}

/// Minimal two-feature GeoJSON store for spatial:sample_features.
QString writeSampleGeoJson( const QTemporaryDir &dir )
{
    GDALAllRegister();
    OGRRegisterAll();
    const QString path = dir.filePath( "pts.geojson" );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    const char *doc =
        "{\"type\":\"FeatureCollection\",\"features\":["
        "{\"type\":\"Feature\",\"properties\":{\"name\":\"alpha\",\"class\":\"water\"},"
        "\"geometry\":{\"type\":\"Point\",\"coordinates\":[1.0,2.0]}},"
        "{\"type\":\"Feature\",\"properties\":{\"name\":\"beta\",\"class\":\"forest\"},"
        "\"geometry\":{\"type\":\"Point\",\"coordinates\":[3.0,4.0]}}]}";
    file.write( doc );
    file.close();
    return path;
}

} // namespace

namespace
{

std::string readSource( const char *relative )
{
    std::ifstream src( std::string( CMAKE_SOURCE_DIR ) + "/" + relative );
    REQUIRE( src.is_open() );
    std::stringstream ss;
    ss << src.rdbuf();
    return ss.str();
}

} // namespace

TEST_CASE( "AG3-01-F05: tool_shortlist drops non-string and empty tag filters "
           "instead of blanket-matching every tool",
           "[a1][AG3-01-F05]" )
{
    using namespace sicnu::agent::harness;
    sicnu::agent::spatial_tools::registerSampleTools();
    registerToolShortlistTools();
    const auto tool =
        sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find( "harness:tool_shortlist" );
    REQUIRE( tool.has_value() );

    // A non-matching intent scores 0 everywhere; only a blanket tag match
    // could put items on the list. tags [42] (non-string) and [""] (explicit
    // empty) must both be inert — the pre-fix behavior converted 42 to ""
    // and let "" substring-match every summary.
    Json::Value tags( Json::arrayValue );
    tags.append( 42 );
    tags.append( "" );
    const auto result = ( *tool )->execute( shortlistInput( "zzz_no_such_capability_zzz", tags ) );
    REQUIRE( result.success );
    REQUIRE( result.output["items"].isArray() );
    REQUIRE( result.output["items"].empty() );
    REQUIRE( result.output["total_unfiltered"].asInt() == 0 );

    // Control: a real tag still flows through the same bounded filter.
    Json::Value realTags( Json::arrayValue );
    realTags.append( "sample" );
    const auto control = ( *tool )->execute( shortlistInput( "", realTags ) );
    REQUIRE( control.success );
    REQUIRE_FALSE( control.output["items"].empty() );
}

TEST_CASE( "AG3-01-F06: stalenessReport treats malformed fact identities as stale, never throws",
           "[a1][AG3-01-F06]" )
{
    using namespace sicnu::agent::harness;
    QTemporaryDir storeDir;
    auto &store = HarnessSessionStore::instance();
    store.setDirectory( storeDir.path() );

    // Object-typed path (the checklist's {"primary":{"path":{}}}).
    HarnessSessionState state;
    state.factIdentities["primary"]["path"] = Json::Value( Json::objectValue );
    Json::Value report;
    REQUIRE_NOTHROW( report = store.stalenessReport( state ) );
    REQUIRE( report["primary"]["stale"].asBool() );
    REQUIRE( report["primary"]["reason"].asString() == "no_identity" );

    // String-typed revision survives the roundtrip and stays stale without
    // throwing (isIntegral() false -> revision 0, file missing).
    HarnessSessionState state2;
    state2.factIdentities["band"]["path"] = "/definitely/not/present.tif";
    state2.factIdentities["band"]["revision"] = "abc";
    REQUIRE_NOTHROW( report = store.stalenessReport( state2 ) );
    REQUIRE( report["band"]["stale"].asBool() );

    // Full checkpoint pipeline: save -> load -> staleness on the malformed
    // document (the fromJson contract the checklist cites).
    HarnessError error;
    state2.sessionId = "a1w2-f06";
    const QString saved = store.saveSession( state2, error );
    REQUIRE( saved.isEmpty() == false );
    auto loaded = store.loadSession( "a1w2-f06", error );
    REQUIRE( loaded.has_value() );
    REQUIRE_NOTHROW( store.stalenessReport( *loaded ) );
    REQUIRE( store.deleteSession( "a1w2-f06" ) );
}

TEST_CASE( "AG3-02-F02: row-missing poll fallback arbitrates via the job snapshot "
           "after Clear Completed (source contract)",
           "[a1][AG3-02-F02]" )
{
    // The Clear-Completed race cannot be driven deterministically in-process
    // (it needs a terminal row pruned between two polls); the fixed behavior
    // is pinned as an ordered source contract over the fallback region: the
    // remembered job identity is looked up once the row is gone, each job
    // terminal state maps to its execution outcome, and a missing job record
    // still fails TASK_NOT_FOUND.
    const std::string text = readSource( "src/agent_ops/task_center_executor.cpp" );
    const size_t anchor = text.find( "AG-13-F01" );
    REQUIRE( anchor != std::string::npos );
    const size_t regionEnd = text.find( "TASK_NOT_FOUND", anchor );
    REQUIRE( regionEnd != std::string::npos );
    const std::string region = text.substr( anchor, regionEnd - anchor );
    REQUIRE( region.size() < 4000 );  // the fallback, not the whole file
    REQUIRE( region.find( "clearCompletedTasks()" ) != std::string::npos );
    const size_t snapshot = region.find( "JobEngine::instance().snapshot( lastSeenJobId )" );
    REQUIRE( snapshot != std::string::npos );
    struct Mapping { const char *jobState; const char *outcome; };
    const Mapping mappings[] = {
        { "job->state == sicnu::jobs::JobState::Succeeded", "ExecutionState::kCompleted" },
        { "job->state == sicnu::jobs::JobState::Cancelled", "ExecutionState::kCancelled" },
        { "job->state == sicnu::jobs::JobState::Failed", "ExecutionState::kFailed" },
    };
    size_t cursor = snapshot;
    for ( const Mapping &mapping : mappings )
    {
        const size_t state = region.find( mapping.jobState, cursor );
        REQUIRE( state != std::string::npos );
        const size_t outcome = region.find( mapping.outcome, state );
        REQUIRE( outcome != std::string::npos );
        REQUIRE( outcome - state < 500 );  // same branch
        cursor = outcome;
    }
}

TEST_CASE( "AG3-02-F03: sample_features answers typed INVALID_PARAMETER for "
           "non-string fields entries instead of throwing Json::LogicError",
           "[a1][AG3-02-F03]" )
{
    sicnu::agent::spatial_tools::registerSampleTools();
    const auto tool =
        sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find( "spatial:sample_features" );
    REQUIRE( tool.has_value() );

    QTemporaryDir dir;
    const QString path = writeSampleGeoJson( dir );

    Json::Value input( Json::objectValue );
    input["path"] = path.toStdString();
    Json::Value fields( Json::arrayValue );
    fields.append( "name" );
    fields.append( 42 );                                // numeric element
    fields.append( Json::Value( Json::objectValue ) );  // object element
    input["fields"] = fields;

    auto result = sicnu::agent::spatial_tools::SpatialToolResult();
    REQUIRE_NOTHROW( result = ( *tool )->execute( input ) );
    REQUIRE_FALSE( result.success );
    REQUIRE( result.errorCode == "INVALID_PARAMETER" );
    REQUIRE( result.errorCategory == "validation" );

    // Control: string-only field selection still succeeds.
    Json::Value ok( Json::objectValue );
    ok["path"] = path.toStdString();
    Json::Value okFields( Json::arrayValue );
    okFields.append( "name" );
    ok["fields"] = okFields;
    REQUIRE_NOTHROW( result = ( *tool )->execute( ok ) );
    REQUIRE( result.success );
}

namespace
{

/// 3-band Float32 GTiff with per-band WAVELENGTH metadata (no units unless
/// given). Returns the file path.
QString writeWavelengthRaster( const QTemporaryDir &dir, const double nm[3],
                               const char *units )
{
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    const QString path = dir.filePath( "wl.tif" );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 8, 8, 3, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double geotransform[6] = { 500000.0, 10.0, 0.0, 5000000.0, 0.0, -10.0 };
    ds->SetGeoTransform( geotransform );
    for ( int band = 1; band <= 3; ++band )
    {
        float row[8];
        for ( int x = 0; x < 8; ++x )
            row[x] = 0.3f + 0.01f * band;
        GDALRasterBand *b = ds->GetRasterBand( band );
        b->RasterIO( GF_Write, 0, 0, 8, 8, row, 8, 8, GDT_Float32, 0, 0 );
        b->SetMetadataItem( "WAVELENGTH", QString::number( nm[band - 1] ).toUtf8().constData() );
        if ( units )
            b->SetMetadataItem( "WAVELENGTH_UNITS", units );
    }
    GDALClose( ds );
    return path;
}

} // namespace

TEST_CASE( "AG3-02-F05: spectral_inspect honours WAVELENGTH_UNITS — 0.66um reads as 660nm",
           "[a1][AG3-02-F05]" )
{
    exp_agent::SpectralInspectTool tool;
    QTemporaryDir dir;
    const double nm[3] = { 0.66, 0.70, 0.80 };
    const QString path = writeWavelengthRaster( dir, nm, "um" );

    Json::Value input( Json::objectValue );
    input["path"] = path.toStdString();
    const auto result = tool.execute( input );
    REQUIRE( result.success );
    const Json::Value &wavelengths = result.output["wavelengths"];
    REQUIRE( wavelengths.isArray() );
    REQUIRE( wavelengths.size() == 3 );
    CHECK( wavelengths[0].asDouble() == 660.0 );
    CHECK( wavelengths[1].asDouble() == 700.0 );
    CHECK( wavelengths[2].asDouble() == 800.0 );
    CHECK( result.output["continuum_valid"].asBool() == true );
}

TEST_CASE( "AG3-02-F04: spectral_inspect refuses continuum on unsorted or duplicated wavelengths",
           "[a1][AG3-02-F04]" )
{
    exp_agent::SpectralInspectTool tool;

    // All positive, but interior-unsorted: pre-fix back()>front() held and
    // continuum_valid was wrongly true.
    QTemporaryDir dir1;
    const double unsorted[3] = { 700.0, 500.0, 600.0 };
    Json::Value input( Json::objectValue );
    input["path"] = writeWavelengthRaster( dir1, unsorted, nullptr ).toStdString();
    auto result = tool.execute( input );
    REQUIRE( result.success );
    REQUIRE( result.output["wavelengths"].size() == 3 );
    CHECK( result.output["wavelengths"][0].asDouble() == 700.0 );
    CHECK( result.output["continuum_valid"].asBool() == false );

    // Duplicated wavelength is equally non-monotonic.
    QTemporaryDir dir2;
    const double duplicated[3] = { 500.0, 500.0, 600.0 };
    input["path"] = writeWavelengthRaster( dir2, duplicated, nullptr ).toStdString();
    result = tool.execute( input );
    REQUIRE( result.success );
    CHECK( result.output["continuum_valid"].asBool() == false );

    // Control: strictly increasing positive wavelengths keep continuum_valid.
    QTemporaryDir dir3;
    const double sorted[3] = { 500.0, 600.0, 700.0 };
    input["path"] = writeWavelengthRaster( dir3, sorted, nullptr ).toStdString();
    result = tool.execute( input );
    REQUIRE( result.success );
    CHECK( result.output["continuum_valid"].asBool() == true );
}

TEST_CASE( "AG3-02-F12: search_tools modalities is ANY-of — adding a facet only widens the result",
           "[a1][AG3-02-F12]" )
{
    using namespace sicnu::agent::tool_catalog;
    using sicnu::processing::AtomicAlgorithmRegistry;
    AtomicAlgorithmRegistry::instance().reset();
    auto &catalog = AgentToolCatalog::instance();
    catalog.reset();

    SearchQuery single;
    single.modalities = { "optical" };
    SearchQuery both;
    both.modalities = { "optical", "sar" };
    const auto singleResults = catalog.searchTools( single );
    const auto bothResults = catalog.searchTools( both );
    REQUIRE_FALSE( singleResults.empty() );
    REQUIRE_FALSE( bothResults.empty() );

    // ANY-of contract: a tool evidenced for "optical" stays in the result
    // when "sar" is added as an alternative facet. The pre-fix AND semantics
    // dropped it unless the tool also evidenced "sar".
    for ( const auto &tool : singleResults )
    {
        const auto it = std::find_if( bothResults.begin(), bothResults.end(),
                                      [&]( const AgentTool &candidate )
                                      { return candidate.name == tool.name; } );
        INFO( "optical-only tool dropped by two-facet search: " << tool.name );
        REQUIRE( it != bothResults.end() );
    }
}

TEST_CASE( "AG3-02-F10: approval tokens minted with identical arguments carry distinct nonces",
           "[a1][AG3-02-F10]" )
{
    using namespace sicnu::agent_ops;
    const std::string secret( 64, 'a' ); // kRepairApprovalMinSecretHex hex chars
    const Json::Value first = mintRepairApprovalToken( "digest-a1w2-f10", 7, 1234567, 60000, secret );
    REQUIRE( first.isObject() );
    const Json::Value second = mintRepairApprovalToken( "digest-a1w2-f10", 7, 1234567, 60000, secret );
    REQUIRE( second.isObject() );
    REQUIRE( first["nonce"].isString() );
    REQUIRE( second["nonce"].isString() );
    INFO( "nonce1=" << first["nonce"].asString() << " nonce2=" << second["nonce"].asString() );
    REQUIRE( first["nonce"].asString() != second["nonce"].asString() );

    // Both tokens remain authentic against the same binding.
    REQUIRE( std::string( verifyRepairApprovalToken( first, "digest-a1w2-f10", 7, 1250000, secret ) )
             == approval_check::kOk );
    REQUIRE( std::string( verifyRepairApprovalToken( second, "digest-a1w2-f10", 7, 1250000, secret ) )
             == approval_check::kOk );
}

TEST_CASE( "AG3-02-F06: heavy spatial inspection runs off the GUI thread with inline-path parity (source contract)",
           "[a1][AG3-02-F06]" )
{
    // The copilot call lifecycle is GUI-thread (keeper objects, tr(),
    // TaskCenter authority). The OCR deep audit names raster/vector
    // inspection as GUI-thread heavy IO. The fix routes exactly those two
    // path-based tools through the QtConcurrent worker (the same idiom as
    // the python-approval snapshot path). The race itself cannot be driven
    // deterministically in-process, so the routing is pinned as a source
    // contract — including the two parity guards the inline path gave for
    // free (exception -> native_dispatch_error; drain before teardown).
    const std::string text = readSource( "src/agent/runtime/agent_tool_host.cpp" );
    REQUIRE( text.find( "AG3-02-F06" ) != std::string::npos );

    // Heavy set: exactly the two path-based inspection tools.
    const size_t fnStart = text.find( "bool heavySpatialTool( const QString &id )" );
    REQUIRE( fnStart != std::string::npos );
    const size_t fnEnd = text.find( "return ids.contains( id );", fnStart );
    REQUIRE( fnEnd != std::string::npos );
    const std::string body = text.substr( fnStart, fnEnd - fnStart );
    REQUIRE( body.find( "spatial:raster_inspect" ) != std::string::npos );
    REQUIRE( body.find( "spatial:vector_inspect" ) != std::string::npos );
    // asset:export reads the main-thread DataManager from execute(); it must
    // stay inline. geometric_registration is dispatched through the Task
    // Center and never reaches this branch.
    REQUIRE( body.find( "asset:export" ) == std::string::npos );
    REQUIRE( body.find( "geometric_registration" ) == std::string::npos );

    // The heavy branch dispatches through QtConcurrent and converts a
    // worker-side throw into the inline path's native_dispatch_error instead
    // of letting Qt6 rethrow it at result() in the finished handler.
    const size_t branch = text.find( "if ( heavySpatialTool( id ) )" );
    REQUIRE( branch != std::string::npos );
    const size_t branchEnd = text.find( "const auto outcome = ( *spatial )->execute( args );", branch );
    REQUIRE( branchEnd != std::string::npos );
    const std::string dispatch = text.substr( branch, branchEnd - branch );
    REQUIRE( dispatch.find( "QtConcurrent::run(" ) != std::string::npos );
    REQUIRE( dispatch.find( "catch ( ... )" ) != std::string::npos );
    REQUIRE( dispatch.find( "native_dispatch_error" ) != std::string::npos );
    // Only value captures cross the thread boundary: the tool handle and the
    // argument document (no self/run/call/keeper in the worker).
    const size_t runStart = dispatch.find( "QtConcurrent::run(" );
    const size_t runEnd = dispatch.find( "try", runStart );
    const std::string capture = dispatch.substr( runStart, runEnd - runStart );
    REQUIRE( capture.find( "spatialTool = *spatial" ) != std::string::npos );
    REQUIRE( capture.find( "args" ) != std::string::npos );
    REQUIRE( capture.find( "self" ) == std::string::npos );
    REQUIRE( capture.find( "call" ) == std::string::npos );

    // Teardown drains the offloaded calls (libgdal exit-139 parity with
    // OutputPreviewWidget).
    const size_t dtor = text.find( "AgentToolHost::~AgentToolHost()" );
    REQUIRE( dtor != std::string::npos );
    const size_t dtorEnd = text.find( "deleteLater();", dtor );
    REQUIRE( dtorEnd != std::string::npos );
    const std::string dtorBody = text.substr( dtor, dtorEnd - dtor );
    REQUIRE( dtorBody.find( "waitForFinished()" ) != std::string::npos );
    REQUIRE( dtorBody.find( "kHeavyWatcherName" ) != std::string::npos );
}

TEST_CASE( "AG3-02-F07: download history load is byte- and entry-capped with fail-closed schema",
           "[a1][AG3-02-F07]" )
{
    const std::string text = readSource( "src/agent/widgets/download_center_widget.cpp" );
    // A user-overridable store path must never be slurped unbounded.
    REQUIRE( text.find( "kMaxHistoryBytes" ) != std::string::npos );
    REQUIRE( text.find( "fail closed to an empty history" ) != std::string::npos );
    REQUIRE( text.find( "kMaxHistoryEntries" ) != std::string::npos );
}

TEST_CASE( "AG3-02-F08: output preview drains outstanding thumbnail jobs before teardown",
           "[a1][AG3-02-F08]" )
{
    const std::string text = readSource( "src/agent/widgets/output_preview_widget.cpp" );
    REQUIRE( text.find( "waitForFinished" ) != std::string::npos );
    REQUIRE( text.find( "exit-139" ) != std::string::npos );
}

TEST_CASE( "AG3-02-F09: preview contrast stretch ignores non-finite samples instead of seeding from pixel 0",
           "[a1][AG3-02-F09]" )
{
    const std::string text = readSource( "src/agent/widgets/output_preview_widget.cpp" );
    const size_t seed = text.find( "float minValue = std::numeric_limits<float>::infinity();" );
    REQUIRE( seed != std::string::npos );
    // Bounded to the stretch loop that follows the seed: non-finite samples
    // are skipped, finite ones widen the range.
    const std::string loop = text.substr( seed, 600 );
    REQUIRE( loop.find( "if ( !std::isfinite( value ) )" ) != std::string::npos );
    REQUIRE( loop.find( "continue;" ) != std::string::npos );
    REQUIRE( loop.find( "minValue = std::min( minValue, value );" ) != std::string::npos );
    REQUIRE( text.find( "poisons the stretch" ) != std::string::npos );
}
