// test_c2_w3.cpp — OCR deep-audit wave 3, C2 (engine EN-05 shard).
//
// EN-05-F02 / EN-05-F03 are fixed in this track (tests written first — they
// fail on the unfixed tree); EN-05-F04/F05/F06/F07 are behavioral/source pins
// for fixes earlier batches shipped without ledgering. Every TEST_CASE name
// carries its list-item ID.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <QFile>
#include <QTemporaryDir>

#include <gdal.h>
#include <gdal_priv.h>

#include <array>
#include <string>
#include <vector>

#include "operators/algorithms/terrain_analysis.h"
#include "operators/features/feature_cube.h"
#include "processing/framework/algorithm_preflight.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/task_center.h"
#include "jobs/job_engine.h"
#include "operators/framework/rs_operator_context.h"

#include <QCoreApplication>

#include <atomic>
#include <chrono>
#include <thread>

// sicnu_task_center carries fused_chain.cpp; workflow types live in workflow/.
#include "processing/framework/fused_chain.h"
#include "workflow/workflow_definition.h"

using namespace sicnu::processing;
using namespace sicnu::operators;
using namespace sicnu::workflow;
using namespace sicnu::features;

namespace
{

class ContractStubAdapter : public AtomicAlgorithmAdapter
{
  public:
    ContractStubAdapter( std::string id, AlgorithmDescriptor desc )
      : mId( std::move( id ) )
      , mDesc( std::move( desc ) )
    {
    }

    std::string algorithmId() const override { return mId; }
    AlgorithmDescriptor descriptor() const override { return mDesc; }
    Json::Value execute( const Json::Value &, ProgressCallback, std::function<bool()> ) override
    {
        return Json::Value( Json::objectValue );
    }

  private:
    std::string mId;
    AlgorithmDescriptor mDesc;
};

AlgorithmDescriptor sameGridDescriptor( const std::string &id )
{
    AlgorithmDescriptor desc;
    desc.id = id;
    for ( const char *port : { "a", "b" } )
    {
        PortDescriptor in;
        in.name = port;
        in.type = DataType::Raster;
        in.required = true;
        in.rsContract["dataKind"] = "raster";
        in.rsContract["gridRelation"] = "same-grid";
        desc.inputs.push_back( in );
    }
    return desc;
}

/// Float32 16x16 raster with an explicit geotransform; CRS written only when
/// @p withCrs (the WGS84 WKT the runtime gate accepts).
void writeRasterGrid( const QString &path, const std::array<double, 6> &gt,
                      bool withCrs )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 16, 16, 1,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double mutableGt[6];
    for ( int i = 0; i < 6; ++i )
        mutableGt[i] = gt[i];
    REQUIRE( GDALSetGeoTransform( ds, mutableGt ) == CE_None );
    if ( withCrs )
    {
        REQUIRE( GDALSetProjection(
          ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
              "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" ) == CE_None );
    }
    std::vector<float> band( 16 * 16, 1.0f );
    GDALRasterBandH bandH = GDALGetRasterBand( ds, 1 );
    REQUIRE( GDALRasterIO( bandH, GF_Write, 0, 0, 16, 16, band.data(), 16, 16,
                           GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
}

bool compatHasIssue( const Json::Value &preflight, const std::string &code )
{
    for ( const auto &issue : preflight["compatibility"]["issues"] )
        if ( issue["code"].asString() == code )
            return true;
    return false;
}

} // namespace

TEST_CASE( "EN-05-F04: hillshadeMultidirectional answers nodata for a valid "
           "centre without gradient evidence on either axis",
           "[c2_w3][terrain]" )
{
    // 3x3 DEM: the centre is a legal elevation, all eight neighbours carry a
    // finite sentinel nodata. Every azimuth lacks E/W or N/S gradient
    // evidence — the per-pixel validity gate (#2094 / EN-05-F04) must keep
    // the centre out of the /8 accumulation instead of surfacing a huge
    // "valid" shade built from sentinel fragments.
    constexpr float sentinel = -99999.9f;
    std::vector<float> dem( 9, sentinel );
    dem[4] = 100.0f;
    std::vector<float> out( 9, 0.0f );

    REQUIRE( TerrainAnalysis::hillshadeMultidirectional(
      dem.data(), out.data(), 3, 3, TerrainAnalysis::Grid{ 1.0f, 1.0f }, sentinel, 45.0f ) );
    CHECK( out[4] == sentinel );
}

TEST_CASE( "EN-05-F05: a deep-nested sidecar fails the reader typed instead "
           "of escaping the jsoncpp stackLimit exception",
           "[c2_w3][feature_cube]" )
{
    // #2759 bounded parse: the reader's parseBounded catches the parser's
    // depth-limit exception and reports a typed failure — the operator seam
    // can then synthesize the plain contract instead of dying mid-run with
    // an unclassified error.
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const std::array<double, 6> gt = { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 };
    const QString raster = tmp.path() + "/cube.tif";
    writeRasterGrid( raster, gt, true );

    QString deep = "[";
    for ( int i = 0; i < 300; ++i )
        deep += QLatin1Char( '[' );
    deep += "1";
    for ( int i = 0; i < 300; ++i )
        deep += QLatin1Char( ']' );

    const QString sidecar = raster + QStringLiteral( ".features.json" );
    QFile file( sidecar );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    REQUIRE( file.write( deep.toUtf8() ) == deep.toUtf8().size() );
    file.close();

    FeatureCubeContract contract;
    QString error;
    bool threw = false;
    bool ok = false;
    try
    {
        ok = readFeatureCubeMetadata( raster, &contract, &error );
    }
    catch ( const std::exception & )
    {
        threw = true;
    }
    CHECK_FALSE( threw );
    CHECK_FALSE( ok );
    CHECK( error.contains( QStringLiteral( "invalid" ) ) );
}

TEST_CASE( "EN-05-F06: the feature-cube sidecar writer is the atomic "
           "stage-and-commit primitive (source contract)",
           "[c2_w3][feature_cube]" )
{
    // The sidecar gates raster-contract usability, so an interrupted
    // overwrite must keep the OLD sidecar. Windows truncation behavior is
    // not drivable here; the pin is the source contract (QSaveFile +
    // cancelWriting on short write), tagged with both list IDs that name it.
    const QString path = QString( CMAKE_SOURCE_DIR )
                         + QStringLiteral( "/src/processing/features/feature_cube.cpp" );
    QFile file( path );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const QString text = QString::fromUtf8( file.readAll() );
    CHECK( text.contains( QStringLiteral( "X-EN-04-F19" ) ) );
    CHECK( text.contains( QStringLiteral( "QSaveFile f( sidecarPath )" ) ) );
    CHECK( text.contains( QStringLiteral( "f.cancelWriting()" ) ) );
}

TEST_CASE( "EN-05-F07: catalog export publishes through the UTF-8-clean "
           "atomic writer (source contract)",
           "[c2_w3][algorithm_meta_store]" )
{
    // The Windows ACP decoding defect is only drivable on Windows; the pin
    // is the source contract: exportCatalog writes targets through
    // atomic_fs::writeFileAtomic, whose staging/commit paths decode target
    // paths with portable::pathFromUtf8 (UTF-8 bytes, never ACP).
    const QString storePath = QString( CMAKE_SOURCE_DIR )
                              + QStringLiteral( "/src/processing/framework/algorithm_meta_store.cpp" );
    QFile store( storePath );
    REQUIRE( store.open( QIODevice::ReadOnly ) );
    const QString storeText = QString::fromUtf8( store.readAll() );
    CHECK( storeText.contains( QStringLiteral( "atomic_fs::writeFileAtomic" ) ) );

    const QString atomicPath = QString( CMAKE_SOURCE_DIR )
                               + QStringLiteral( "/src/geospatial/util/atomic_fs.cpp" );
    QFile atomicFile( atomicPath );
    REQUIRE( atomicFile.open( QIODevice::ReadOnly ) );
    const QString atomicText = QString::fromUtf8( atomicFile.readAll() );
    CHECK( atomicText.contains( QStringLiteral( "sicnu::portable::pathFromUtf8( targetPath )" ) ) );
}

TEST_CASE( "X-EN-05-F01: a record from a worker abandoned by shutdown is "
           "delivered to a LATER listener, never into the shut-down TaskCenter",
           "[c2_w3][task_center][lifecycle]" )
{
    // Static storage for argc/argv: QCoreApplication keeps POINTERS (#1356).
    static int argc = 1;
    static char arg0[] = "test_c2_w3";
    static char *argv[] = { arg0, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( argc, argv );

    auto &engine = sicnu::jobs::JobEngine::instance();
    auto &center = sicnu::TaskCenter::instance();
    // Bounded shutdown join (#1767): the stuck worker is abandoned quickly.
    engine.setShutdownJoinTimeoutMs( 300 );

    std::atomic<bool> releaseGate{ false };
    engine.registerExecutor(
      "test:w3_stuck_executor",
      [ &releaseGate ]( const sicnu::jobs::JobRequest &, sicnu::operators::RSOperatorContext & ) {
          while ( !releaseGate.load( std::memory_order_acquire ) )
              std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
          Json::Value result( Json::objectValue );
          result["status"] = "ok";
          return result;
      } );

    sicnu::jobs::JobRequest request;
    request.algorithmId = "test:w3_stuck_executor";
    request.source = "task_panel";
    const long taskId = center.submitJob( request );
    REQUIRE( taskId > 0 );

    // Wait until the executor is actually RUNNING — otherwise shutdown would
    // cancel a queued job and there would be no abandoned worker at all.
    bool sawRunning = false;
    for ( int i = 0; i < 400 && !sawRunning; ++i )
    {
        sawRunning = center.getTaskInfo( taskId ).status == sicnu::TaskStatus::Running;
        if ( !sawRunning )
            std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    REQUIRE( sawRunning );

    // Shutdown abandons the still-parked worker (bounded join) and — the fix
    // — withdraws the center's listener from the engine slot.
    center.shutdown();

    // The slot must now be claimable by an unrelated listener: install a
    // TEST listener, then release the abandoned executor.
    std::atomic<int> lateRecords{ 0 };
    engine.setListener(
      [ &lateRecords ]( const sicnu::jobs::JobRecord & ) { lateRecords.fetch_add( 1 ); } );
    releaseGate.store( true, std::memory_order_release );

    bool delivered = false;
    for ( int i = 0; i < 2000 && !delivered; ++i )
    {
        delivered = lateRecords.load( std::memory_order_acquire ) > 0;
        if ( !delivered )
            std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
    }
    CHECK( delivered );   // pre-fix: the dead center's listener consumed the record
    engine.setListener( {} );   // leave a clean slot behind
}
