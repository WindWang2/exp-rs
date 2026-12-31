// tests/test_preflight.cpp
//
// Algorithm preflight: schema validation + dataset probes + compatibility +
// dynamic resource estimate, without executing the algorithm (PLAN →
// PREFLIGHT → EXECUTE contract).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <json/writer.h>
#include <QTemporaryDir>
#include <array>
#include <cstdint>
#include <vector>

#include <cpl_vsi.h>
#include <gdal_priv.h>
#include <ogr_api.h>
#include <ogr_spatialref.h>

#include "processing/framework/algorithm_preflight.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "operators/rs/rs_atmospheric_correction_operator.h"
#include "operators/rs/rs_change_detection_operator.h"
#include "operators/rs/rs_change_primitives.h"
#include "operators/rs/rs_mosaic_operator.h"

using namespace sicnu::processing;
using namespace sicnu::operators;
using namespace sicnu::operators::rs;

namespace {

/// Stub adapter with a caller-controlled descriptor for preflight contract tests.
class ContractStubAdapter : public AtomicAlgorithmAdapter
{
public:
    explicit ContractStubAdapter( std::string id, AlgorithmDescriptor desc )
      : mId( std::move( id ) )
      , mDesc( std::move( desc ) ) {}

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

void writeRaster( const QString &path, int width, int height, float value )
{
    std::vector<float> band( static_cast<size_t>( width ) * height, value );
    std::array<double, 6> gt = { 500000, 30, 0, 4500000, 0, -30 };
    QString err;
    std::vector<std::vector<float>> bands = { band };
    REQUIRE( writeGdalOutput( path, width, height, bands, gt, "EPSG:32648", &err ) );
}

void setRadiometricState( const QString &path, const char *state )
{
    ensureGdalInit();
    GDALDatasetH ds = GDALOpenEx( path.toUtf8().constData(),
                                  GDAL_OF_RASTER | GDAL_OF_UPDATE, nullptr, nullptr, nullptr );
    REQUIRE( ds != nullptr );
    REQUIRE( GDALSetMetadataItem( ds, "SICNU_RADIOMETRIC_STATE", state, nullptr ) == CE_None );
    GDALClose( ds );
}

bool compatHasIssue( const Json::Value &preflight, const char *code )
{
    const Json::Value &issues = preflight["compatibility"]["issues"];
    for ( const auto &issue : issues )
        if ( issue["code"].asString() == code )
            return true;
    return false;
}

void createVsimemRaster( const char *vsiPath )
{
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, vsiPath, 16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 500000, 30, 0, 4500000, 0, -30 };
    REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
    {
        OGRSpatialReference srs;
        srs.importFromEPSG( 32648 );
        char *wkt = nullptr;
        srs.exportToWkt( &wkt );
        if ( wkt )
        {
            GDALSetProjection( ds, wkt );
            CPLFree( wkt );
        }
    }
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    REQUIRE( band != nullptr );
    std::vector<float> line( 16, 1.0f );
    for ( int row = 0; row < 16; ++row )
        REQUIRE( GDALRasterIO( band, GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
}

} // namespace

TEST_CASE( "preflightAlgorithm validates a real raster pair", "[processing][preflight]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const QString beforePath = tmp.path() + "/before.tif";
    const QString afterPath = tmp.path() + "/after.tif";
    writeRaster( beforePath, 16, 16, 100.0f );
    writeRaster( afterPath, 16, 16, 120.0f );

    Json::Value params( Json::objectValue );
    params["before"] = beforePath.toStdString();
    params["after"] = afterPath.toStdString();
    params["output"] = ( tmp.path() + "/out.tif" ).toStdString();
    params["method"] = "difference";

    const Json::Value preflight = preflightAlgorithm( "rs:change_difference", params );

    Json::StreamWriterBuilder wbPf;
    INFO( "preflight schemaValidation: " << Json::writeString( wbPf, preflight["schemaValidation"] ) );
    INFO( "preflight blockers: " << Json::writeString( wbPf, preflight["blockers"] ) );
    INFO( "preflight compat: " << Json::writeString( wbPf, preflight["compatibility"] ) );
    REQUIRE( preflight["valid"].asBool() == true );
    REQUIRE( preflight["algorithmId"].asString() == "rs:change_difference" );
    REQUIRE( preflight["schemaValidation"]["valid"].asBool() == true );
    REQUIRE( preflight["datasets"]["before"]["exists"].asBool() == true );
    REQUIRE( preflight["datasets"]["before"]["width"].asInt() == 16 );
    REQUIRE( preflight["datasets"]["before"]["bandCount"].asInt() == 1 );
    REQUIRE( preflight["compatibility"]["ok"].asBool() == true );
    // Dynamic estimate from the real band count (tile*bands*4*3).
    REQUIRE( preflight["resources"]["basis"].asString() == "dynamic" );
    REQUIRE( preflight["resources"]["estimatedRamBytes"].asUInt64() > 0 );
    // Streaming single-band primitive is large-raster safe.
    REQUIRE( preflight["metadata"]["largeRasterSafe"].asBool() == true );
}

TEST_CASE( "preflightAlgorithm reports schema and file blockers", "[processing][preflight]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    Json::Value params( Json::objectValue );
    params["after"] = ( tmp.path() + "/after.tif" ).toStdString();
    params["output"] = ( tmp.path() + "/out.tif" ).toStdString();

    const Json::Value preflight = preflightAlgorithm( "rs:change_difference", params );

    REQUIRE( preflight["valid"].asBool() == false );
    REQUIRE_FALSE( preflight["blockers"].empty() );
    REQUIRE( preflight["schemaValidation"]["errors"][0]["code"].asString() == "missing_required" );

    // Nonexistent input file → input_not_found compatibility issue.
    Json::Value withFiles = params;
    withFiles["before"] = ( tmp.path() + "/missing.tif" ).toStdString();
    const Json::Value preflight2 = preflightAlgorithm( "rs:change_difference", withFiles );
    REQUIRE( preflight2["valid"].asBool() == false );
    REQUIRE( preflight2["datasets"]["before"]["exists"].asBool() == false );
    REQUIRE( compatHasIssue( preflight2, "input_not_found" ) );
}

TEST_CASE( "preflightAdapter checks same-grid and radiometric contracts", "[processing][preflight]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const QString rasterA = tmp.path() + "/a.tif";
    const QString rasterB = tmp.path() + "/b.tif";
    const QString rasterC = tmp.path() + "/c.tif";
    writeRaster( rasterA, 16, 16, 1.0f );
    writeRaster( rasterB, 8, 8, 1.0f );   // different grid
    writeRaster( rasterC, 16, 16, 2.0f );

    AlgorithmDescriptor desc;
    desc.id = "stub:samegrid";

    PortDescriptor inA;
    inA.name = "a";
    inA.type = DataType::Raster;
    inA.required = true;
    inA.rsContract["dataKind"] = "raster";
    inA.rsContract["gridRelation"] = "same-grid";
    inA.rsContract["radiometricState"].append( "toa_reflectance" );
    desc.inputs.push_back( inA );

    PortDescriptor inB;
    inB.name = "b";
    inB.type = DataType::Raster;
    inB.required = true;
    inB.rsContract["dataKind"] = "raster";
    inB.rsContract["gridRelation"] = "same-grid";
    desc.inputs.push_back( inB );

    ContractStubAdapter adapter( "stub:samegrid", desc );

    // Same-grid mismatch is reported.
    Json::Value mismatched( Json::objectValue );
    mismatched["a"] = rasterA.toStdString();
    mismatched["b"] = rasterB.toStdString();
    Json::Value preflight = preflightAdapter( adapter, mismatched );
    REQUIRE( preflight["valid"].asBool() == false );
    REQUIRE( preflight["compatibility"]["ok"].asBool() == false );
    REQUIRE( preflight["compatibility"]["issues"][0]["code"].asString() == "grid_mismatch" );

    // Matching grid passes while neither input carries a state declaration.
    Json::Value matched( Json::objectValue );
    matched["a"] = rasterA.toStdString();
    matched["b"] = rasterC.toStdString();
    preflight = preflightAdapter( adapter, matched );
    REQUIRE( preflight["valid"].asBool() == true );

    // Now make the radiometric evidence real. Input a declares a state the
    // port contract rejects, so the typed mismatch branch — not merely the
    // happy-path same-grid comparison — is exercised.
    setRadiometricState( rasterA, "digital_number" );
    setRadiometricState( rasterC, "surface_reflectance" );
    preflight = preflightAdapter( adapter, matched );
    REQUIRE( preflight["valid"].asBool() == false );
    REQUIRE( preflight["compatibility"]["ok"].asBool() == false );
    REQUIRE( compatHasIssue( preflight, "radiometric_state_mismatch" ) );
}

TEST_CASE( "Dynamic estimates reflect actual working sets (QUAC / mosaic)", "[processing][preflight][estimate]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const QString rasterA = tmp.path() + "/a.tif";
    const QString rasterB = tmp.path() + "/b.tif";
    {
        std::vector<float> band( 32 * 32, 100.0f );
        std::array<double, 6> gt = { 500000, 30, 0, 4500000, 0, -30 };
        QString err;
        std::vector<std::vector<float>> bands = { band };
        REQUIRE( writeGdalOutput( rasterA, 32, 32, bands, gt, "EPSG:32648", &err ) );
        REQUIRE( writeGdalOutput( rasterB, 32, 32, bands, gt, "EPSG:32648", &err ) );
    }

    // QUAC streams per band in 256x256 tiles (EN-10-F16, PR #3007, #634):
    // the estimate declares the actual tile working set — two stream tiles
    // plus the streaming-percentile bins — instead of the removed
    // scene-scaled full-raster shape, so the admission gate stops
    // false-rejecting large scenes.
    {
        RsAtmosphericCorrectionOperator op;
        Json::Value params( Json::objectValue );
        params["method"] = "quac";
        params["input"] = rasterA.toStdString();
        const Json::Value est = op.estimateExecution( params );
        REQUIRE( est["tileWidth"].asInt() == 256 );
        REQUIRE( est["tileHeight"].asInt() == 256 );
        REQUIRE( est["estimatedRamBytes"].asUInt64() == 1048576 );

        // The estimator no longer branches on method: DOS reports the same
        // tile-streaming working set (the preflight layer annotates
        // basis="static" when consuming, not the raw estimate).
        Json::Value dosParams( Json::objectValue );
        dosParams["method"] = "dos1";
        dosParams["input"] = rasterA.toStdString();
        const Json::Value dosEst = op.estimateExecution( dosParams );
        REQUIRE( dosEst["tileWidth"].asInt() == 256 );
        REQUIRE( dosEst["tileHeight"].asInt() == 256 );
        REQUIRE( dosEst["estimatedRamBytes"].asUInt64() == 1048576 );
    }

    // Mosaic: streaming tile working set estimate (bounded, O(tile))
    {
        RsMosaicOperator op;
        Json::Value params( Json::objectValue );
        Json::Value inputs( Json::arrayValue );
        inputs.append( rasterA.toStdString() );
        inputs.append( rasterB.toStdString() );
        params["inputs"] = inputs;
        const Json::Value est = op.estimateExecution( params );
        REQUIRE( est["basis"].asString() == "dynamic" );
        REQUIRE( est["tileWidth"].asInt() == 512 );
        REQUIRE( est["tileHeight"].asInt() == 512 );
        REQUIRE( est["estimatedRamBytes"].asUInt64() == 4194304 );
    }
}

// ——— Unified resolver regression tests (GH #560) ———————

TEST_CASE( "preflight does not emit input_not_found for /vsimem raster", "[processing][preflight][vsimem]" )
{
    const char *vsiPath = "/vsimem/preflight_test_raster.tif";
    createVsimemRaster( vsiPath );
    struct Guard { const char *p; ~Guard() { VSIUnlink( p ); } } guard{ vsiPath };

    AlgorithmDescriptor desc;
    desc.id = "stub:vsimem_preflight";
    PortDescriptor port;
    port.name = "input";
    port.type = DataType::Raster;
    port.required = true;
    desc.inputs.push_back( port );
    ContractStubAdapter adapter( "stub:vsimem_preflight", desc );

    Json::Value params( Json::objectValue );
    params["input"] = vsiPath;
    const Json::Value preflight = preflightAdapter( adapter, params );

    // After resolver migration: virtual source is probed via GDALOpenEx, not
    // filesystem existence. Must NOT produce input_not_found.
    const Json::Value issues = preflight["compatibility"]["issues"];
    for ( Json::ArrayIndex i = 0; i < issues.size(); ++i )
        CHECK( issues[i]["code"].asString() != "input_not_found" );

    // Valid raster -> overall preflight is valid (no compatibility blockers).
    // Before migration this would be invalid due to input_not_found; the check
    // documents the intended contract – if the resolver migration is not yet
    // present the assertion will expose the deviation.
    CHECK( preflight["valid"].asBool() == true );
    if ( preflight["datasets"].isMember( "input" ) )
    {
        // Probe should have observed a real raster (width/height present or at
        // least not marked missing). The exact shape is determined by GDAL open.
        const Json::Value dsInfo = preflight["datasets"]["input"];
        // Must not be the "exists=false" filesystem fallback.
        if ( dsInfo.isMember( "exists" ) )
            CHECK( dsInfo["exists"].asBool() == true );
    }
}

TEST_CASE( "preflight reports gdal_open_failed for OGR connection string", "[processing][preflight][resolver]" )
{
    AlgorithmDescriptor desc;
    desc.id = "stub:pg_preflight";
    PortDescriptor port;
    port.name = "input";
    port.type = DataType::Raster;
    port.required = true;
    desc.inputs.push_back( port );
    ContractStubAdapter adapter( "stub:pg_preflight", desc );

    Json::Value params( Json::objectValue );
    params["input"] = "PG:dbname=nonexistent_db_xyz";
    const Json::Value preflight = preflightAdapter( adapter, params );

    const Json::Value issues = preflight["compatibility"]["issues"];
    bool hasGdalOpenFailed = false;
    bool hasInputNotFound = false;
    for ( Json::ArrayIndex i = 0; i < issues.size(); ++i )
    {
        const std::string code = issues[i]["code"].asString();
        if ( code == "gdal_open_failed" ) hasGdalOpenFailed = true;
        if ( code == "input_not_found" ) hasInputNotFound = true;
    }
    // Virtual/connection source that fails to open must surface as
    // gdal_open_failed, not as a plain filesystem missing-file error.
    CHECK( hasGdalOpenFailed );
    CHECK_FALSE( hasInputNotFound );
}

// ——— Extended dataset probe: dtype name / nodata / numeric scale / scale-offset (#6) ———

TEST_CASE( "preflight probe reports dtype, nodata, numericScale, scaleOffset (#6)", "[processing][preflight][probe]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    AlgorithmDescriptor desc;
    desc.id = "stub:probe_preflight";
    PortDescriptor port;
    port.name = "input";
    port.type = DataType::Raster;
    port.required = true;
    desc.inputs.push_back( port );
    ContractStubAdapter adapter( "stub:probe_preflight", desc );

    SECTION( "UInt16 reflectance stack with importer-stamped numeric scale" )
    {
        const QString raster = tmp.path() + "/dn_stack.tif";
        {
            ensureGdalInit();
            GDALDriverH driver = GDALGetDriverByName( "GTiff" );
            REQUIRE( driver != nullptr );
            GDALDatasetH ds = GDALCreate( driver, raster.toUtf8().constData(), 8, 8, 1, GDT_UInt16, nullptr );
            REQUIRE( ds != nullptr );
            double gt[6] = { 500000, 30, 0, 4500000, 0, -30 };
            REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
            GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
            REQUIRE( band != nullptr );
            std::vector<uint16_t> line( 8, 4000 );
            for ( int row = 0; row < 8; ++row )
                REQUIRE( GDALRasterIO( band, GF_Write, 0, row, 8, 1, line.data(), 8, 1,
                                       GDT_UInt16, 0, 0 ) == CE_None );
            REQUIRE( GDALSetRasterNoDataValue( band, 0.0 ) == CE_None );
            GDALSetMetadataItem( ds, "SICNU_RADIOMETRIC_STATE", "surface_reflectance", nullptr );
            GDALSetMetadataItem( ds, "SICNU_NUMERIC_SCALE", "10000", nullptr );
            GDALClose( ds );
        }

        Json::Value params( Json::objectValue );
        params["input"] = raster.toStdString();
        const Json::Value preflight = preflightAdapter( adapter, params );
        REQUIRE( preflight["valid"].asBool() == true );

        const Json::Value &info = preflight["datasets"]["input"];
        // Existing keys stay stable...
        REQUIRE( info["dataType"].asInt() == 16 );
        REQUIRE( info["radiometricState"].asString() == "surface_reflectance" );
        // ...new contract keys are added (report-only).
        CHECK( info["dtype"].asString() == "UInt16" );
        CHECK( info["noDataDeclared"].asBool() == true );
        REQUIRE( info.isMember( "numericScale" ) );
        CHECK( info["numericScale"].asDouble() == Catch::Approx( 10000.0 ) );
        CHECK( info["scaleOffsetApplied"].asBool() == false );
    }

    SECTION( "Float32 raster with GDAL scale/offset reports scaleOffsetApplied" )
    {
        const QString raster = tmp.path() + "/scaled.tif";
        {
            ensureGdalInit();
            GDALDriverH driver = GDALGetDriverByName( "GTiff" );
            REQUIRE( driver != nullptr );
            GDALDatasetH ds = GDALCreate( driver, raster.toUtf8().constData(), 8, 8, 1, GDT_Float32, nullptr );
            REQUIRE( ds != nullptr );
            double gt[6] = { 500000, 30, 0, 4500000, 0, -30 };
            REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
            GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
            REQUIRE( band != nullptr );
            std::vector<float> line( 8, 1.0f );
            for ( int row = 0; row < 8; ++row )
                REQUIRE( GDALRasterIO( band, GF_Write, 0, row, 8, 1, line.data(), 8, 1,
                                       GDT_Float32, 0, 0 ) == CE_None );
            // No declared nodata on this one; identity-free scale/offset.
            REQUIRE( GDALSetRasterScale( band, 0.0001 ) == CE_None );
            REQUIRE( GDALSetRasterOffset( band, -0.1 ) == CE_None );
            GDALClose( ds );
        }

        Json::Value params( Json::objectValue );
        params["input"] = raster.toStdString();
        const Json::Value preflight = preflightAdapter( adapter, params );
        REQUIRE( preflight["valid"].asBool() == true );

        const Json::Value &info = preflight["datasets"]["input"];
        CHECK( info["dtype"].asString() == "Float32" );
        CHECK( info["dataType"].asInt() == 32 );
        CHECK( info["noDataDeclared"].asBool() == false );
        CHECK( info["scaleOffsetApplied"].asBool() == true );
        REQUIRE( info["scaleOffset"]["band"].asInt() == 1 );
        CHECK( info["scaleOffset"]["scale"].asDouble() == Catch::Approx( 0.0001 ) );
        CHECK( info["scaleOffset"]["offset"].asDouble() == Catch::Approx( -0.1 ) );
        CHECK_FALSE( info.isMember( "numericScale" ) );
    }
}


// ---------------------------------------------------------------------------
// LSEE 10.0 (F-B-3): the tile working-set plan (ADR 0148 §3)
// ---------------------------------------------------------------------------

namespace {

/// Streaming-family stub descriptor with a caller-controlled execution block.
AlgorithmDescriptor streamingStubDescriptor( const Json::Value &execution )
{
    AlgorithmDescriptor desc;
    desc.id = "stub:tileplan";
    desc.agentMetadata.memoryPolicy = "streaming";
    desc.agentMetadata.execution = execution;

    PortDescriptor input;
    input.name = "input";
    input.type = DataType::Raster;
    input.required = true;
    input.rsContract["dataKind"] = "raster";
    desc.inputs.push_back( input );
    return desc;
}

} // namespace

TEST_CASE( "preflight attaches a tile working-set plan for streaming operators",
           "[processing][preflight][lsee10]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString raster = tmp.path() + "/big.tif";
    writeRaster( raster, 64, 64, 1.0f ); // 64x64 Float32

    Json::Value execution( Json::objectValue );
    execution["tileWidth"] = 16u;
    execution["tileHeight"] = 16u;
    execution["haloPixels"] = 2u;
    ContractStubAdapter adapter( "stub:tileplan", streamingStubDescriptor( execution ) );

    Json::Value params( Json::objectValue );
    params["input"] = raster.toStdString();
    const Json::Value preflight = preflightAdapter( adapter, params );

    const Json::Value &plan = preflight["resources"]["tilePlan"];
    REQUIRE( plan.isObject() );
    CHECK( plan["action"].asString() == "advisory" );
    // 64/16 = 4 tiles per side → 16 logical tiles.
    CHECK( plan["expectedTileCount"].asUInt64() == 16u );
    CHECK( plan["recommendedQueueCapacity"].asUInt() == 2u );
    // Halo widening is visible in the peak: peak(16px tile, halo 2, 1 band,
    // 4 B) with (stages+1)=1, cap=2: 2*2*(20*20*4) + (20*20*4) bytes —
    // 2 queued tiles x 2 in-hand tiles (producer/stage/consumer hold input
    // AND output transiently, review R2-P1) plus the writer-drain tile
    // (F-A-13). The memory_planner model is the canonical reference.
    const Json::UInt64 perTile = 20ull * 20 * 4;
    CHECK( plan["requestedShapePeakBytes"].asUInt64() == 4ull * perTile + perTile );
}

TEST_CASE( "preflight survives a descriptor with zero tile dimensions (F-A-3)",
           "[processing][preflight][lsee10]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString raster = tmp.path() + "/r.tif";
    writeRaster( raster, 64, 64, 1.0f );

    Json::Value execution( Json::objectValue );
    execution["tileWidth"] = 0u; // hostile/unvalidated descriptor JSON
    execution["tileHeight"] = 0u;
    ContractStubAdapter adapter( "stub:tileplan", streamingStubDescriptor( execution ) );

    Json::Value params( Json::objectValue );
    params["input"] = raster.toStdString();
    // The clamp (>=1) must keep the planner's ceil-div defined; the plan
    // reflects the clamped 1px tile (64x64 = 4096 tiles).
    const Json::Value preflight = preflightAdapter( adapter, params );
    const Json::Value &plan = preflight["resources"]["tilePlan"];
    REQUIRE( plan.isObject() );
    CHECK( plan["expectedTileCount"].asUInt64() == 4096u );
}

// R10-A/PR-4: the same-grid compatibility check compared raw WKT strings
// (dialect differences → false crs_mismatch while the runtime OSRIsSame
// gate accepts them) and only looked at width/height (resolution/origin
// drift invisible to the agent). Preflight must compare CRS semantically
// and surface pixel-size/origin drift with the runtime's tolerance.
namespace {

void writeRasterVariant( const QString &path, int width, int height, float value,
                         const char *projection, const std::array<double, 6> &gt )
{
    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height, 1,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    // Non-const buffer: older GDAL signatures take double*.
    double gtBuf[6] = { gt[0], gt[1], gt[2], gt[3], gt[4], gt[5] };
    REQUIRE( GDALSetGeoTransform( ds, gtBuf ) == CE_None );
    REQUIRE( GDALSetProjection( ds, projection ) == CE_None );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    REQUIRE( band != nullptr );
    std::vector<float> line( width, value );
    for ( int row = 0; row < height; ++row )
        REQUIRE( GDALRasterIO( band, GF_Write, 0, row, width, 1, line.data(), width, 1,
                               GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
}

char *ogcWktForEpsg32648()
{
    OGRSpatialReference srs;
    REQUIRE( srs.importFromEPSG( 32648 ) == OGRERR_NONE );
    char *wkt = nullptr;
    REQUIRE( srs.exportToWkt( &wkt ) == OGRERR_NONE );
    return wkt;
}

} // namespace

TEST_CASE( "preflight same-grid check compares CRS semantically and surfaces grid drift (R10-A/PR-4)",
           "[processing][preflight][r10a]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const std::array<double, 6> gtDefault = { 500000, 30, 0, 4500000, 0, -30 };
    const std::array<double, 6> gtCoarser = { 500000, 60, 0, 4500000, 0, -60 };
    const std::array<double, 6> gtShifted = { 500015, 30, 0, 4500000, 0, -30 }; // half-pixel offset

    char *ogcWkt = ogcWktForEpsg32648();

    AlgorithmDescriptor desc;
    desc.id = "stub:samegrid-r10a";
    for ( const char *portName : { "a", "b" } )
    {
        PortDescriptor port;
        port.name = portName;
        port.type = DataType::Raster;
        port.required = true;
        port.rsContract["dataKind"] = "raster";
        port.rsContract["gridRelation"] = "same-grid";
        desc.inputs.push_back( port );
    }
    ContractStubAdapter adapter( "stub:samegrid-r10a", desc );

    const auto preflightPair = [&adapter]( const QString &pathA, const QString &pathB ) {
        Json::Value params( Json::objectValue );
        params["a"] = pathA.toStdString();
        params["b"] = pathB.toStdString();
        return preflightAdapter( adapter, params );
    };

    // Genuinely different CRS → crs_mismatch MUST still fire (regression
    // guard for switching the compare to semantic OSRIsSame: the fix must
    // relax dialect differences, not real ones). The dialect-encoding
    // variant of this scenario is not realizable through files — this GDAL
    // re-normalizes ESRI WKT to OGC on write/read, so two dialects converge
    // before preflight ever sees them (verified during R10-A GREEN).
    {
        OGRSpatialReference srs;
        REQUIRE( srs.importFromEPSG( 32649 ) == OGRERR_NONE );
        char *wkt32649 = nullptr;
        REQUIRE( srs.exportToWkt( &wkt32649 ) == OGRERR_NONE );
        const QString a = tmp.path() + "/crs_a.tif";
        const QString b = tmp.path() + "/crs_b.tif";
        writeRasterVariant( a, 16, 16, 1.0f, ogcWkt, gtDefault );
        writeRasterVariant( b, 16, 16, 2.0f, wkt32649, gtDefault );
        CPLFree( wkt32649 );
        const Json::Value preflight = preflightPair( a, b );
        INFO( "EPSG:32648 vs EPSG:32649 must stay a crs_mismatch" );
        REQUIRE( preflight["valid"].asBool() == false );
        REQUIRE( compatHasIssue( preflight, "crs_mismatch" ) );
    }

    // Genuinely different pixel sizes → pixel_size_mismatch (RED on master:
    // invisible — only width/height were compared).
    {
        const QString a = tmp.path() + "/res_a.tif";
        const QString b = tmp.path() + "/res_b.tif";
        writeRasterVariant( a, 16, 16, 1.0f, ogcWkt, gtDefault );
        writeRasterVariant( b, 16, 16, 2.0f, ogcWkt, gtCoarser );
        const Json::Value preflight = preflightPair( a, b );
        INFO( "30 m vs 60 m pixels on equal dimensions must be surfaced" );
        REQUIRE( preflight["valid"].asBool() == false );
        REQUIRE( compatHasIssue( preflight, "pixel_size_mismatch" ) );
    }

    // Same pixel size, half-pixel origin offset → origin_misalignment (RED
    // on master: invisible).
    {
        const QString a = tmp.path() + "/org_a.tif";
        const QString b = tmp.path() + "/org_b.tif";
        writeRasterVariant( a, 16, 16, 1.0f, ogcWkt, gtDefault );
        writeRasterVariant( b, 16, 16, 2.0f, ogcWkt, gtShifted );
        const Json::Value preflight = preflightPair( a, b );
        INFO( "sub-pixel origin offset must be surfaced" );
        REQUIRE( preflight["valid"].asBool() == false );
        REQUIRE( compatHasIssue( preflight, "origin_misalignment" ) );
    }

    // Pin: identical grid/CRS (writer defaults) still preflights valid.
    {
        const QString a = tmp.path() + "/same_a.tif";
        const QString b = tmp.path() + "/same_b.tif";
        writeRaster( a, 16, 16, 1.0f );
        writeRaster( b, 16, 16, 2.0f );
        REQUIRE( preflightPair( a, b )["valid"].asBool() == true );
    }

    CPLFree( ogcWkt );
}

TEST_CASE( "preflight fail-closed on missing or NonRadiometricVisual radiometric state",
           "[processing][preflight][radiometric]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const auto stampRadiometricState = []( const QString &path, const char *state ) {
        GDALDatasetH ds = GDALOpenEx( path.toUtf8().constData(),
                                      GDAL_OF_RASTER | GDAL_OF_UPDATE,
                                      nullptr, nullptr, nullptr );
        REQUIRE( ds != nullptr );
        REQUIRE( GDALSetMetadataItem( ds, "SICNU_RADIOMETRIC_STATE", state, nullptr ) == CE_None );
        GDALClose( ds );
    };

    const auto compatHasIssue = []( const Json::Value &preflight, const std::string &code ) {
        const Json::Value &issues = preflight["compatibility"]["issues"];
        if ( !issues.isArray() )
            return false;
        for ( const auto &item : issues )
            if ( item.isObject() && item["code"].asString() == code )
                return true;
        return false;
    };

    const QString unlabeled = tmp.path() + "/unlabeled.tif";
    const QString visualOnly = tmp.path() + "/brovey.tif";
    const QString surfaceRefl = tmp.path() + "/boa.tif";
    writeRaster( unlabeled, 16, 16, 0.25f );
    writeRaster( visualOnly, 16, 16, 0.25f );
    writeRaster( surfaceRefl, 16, 16, 0.25f );
    stampRadiometricState( visualOnly, "non_radiometric_visual" );
    stampRadiometricState( surfaceRefl, "surface_reflectance" );

    // 1. Contracted port requiring boa_reflectance:
    //    - missing metadata -> strong warning (radiometric_state_missing)
    //    - non_radiometric_visual -> fail-closed (radiometric_state_mismatch)
    //    - surface_reflectance -> accepted via vocabulary equivalence
    AlgorithmDescriptor contracted;
    contracted.id = "test:quantitative_boa";
    {
        PortDescriptor inPort;
        inPort.name = "input";
        inPort.type = DataType::Raster;
        inPort.required = true;
        Json::Value rsContract( Json::objectValue );
        Json::Value states( Json::arrayValue );
        states.append( "boa_reflectance" );
        rsContract["radiometricState"] = states;
        inPort.rsContract = rsContract;
        contracted.inputs.push_back( inPort );
    }
    ContractStubAdapter boaAdapter( contracted.id, contracted );

    auto warningHasCode = []( const Json::Value &res, const std::string &code ) {
        for ( const auto &w : res["warnings"] )
            if ( w["code"].asString() == code )
                return true;
        return false;
    };

    {
        Json::Value params( Json::objectValue );
        params["input"] = unlabeled.toStdString();
        const Json::Value res = preflightAdapter( boaAdapter, params );
        REQUIRE( res["valid"].asBool() == true );
        REQUIRE( warningHasCode( res, "radiometric_state_missing" ) );
    }
    {
        Json::Value params( Json::objectValue );
        params["input"] = visualOnly.toStdString();
        const Json::Value res = preflightAdapter( boaAdapter, params );
        REQUIRE( res["valid"].asBool() == false );
        REQUIRE( compatHasIssue( res, "radiometric_state_mismatch" ) );
    }
    {
        Json::Value params( Json::objectValue );
        params["input"] = surfaceRefl.toStdString();
        const Json::Value res = preflightAdapter( boaAdapter, params );
        REQUIRE( res["valid"].asBool() == true );
    }

    // 2. Quantitative operator without explicit radiometricState[] still blocks
    //    NonRadiometricVisual inputs (e.g. Brovey fusion -> rs:spectral_index / rs:ndvi).
    for ( const char *opId : { "rs:spectral_index", "rs:ndvi", "rs:local_rx_anomaly" } )
    {
        AlgorithmDescriptor indicesDesc;
        indicesDesc.id = opId;
        {
            PortDescriptor inPort;
            inPort.name = "input";
            inPort.type = DataType::Raster;
            inPort.required = true;
            indicesDesc.inputs.push_back( inPort );
        }
        ContractStubAdapter indicesAdapter( indicesDesc.id, indicesDesc );
        Json::Value params( Json::objectValue );
        params["input"] = visualOnly.toStdString();
        const Json::Value res = preflightAdapter( indicesAdapter, params );
        REQUIRE( res["valid"].asBool() == false );
        REQUIRE( compatHasIssue( res, "radiometric_state_mismatch" ) );
    }
}
