// test_output_export_convert.cpp — Outputs management phase 4 (WP B):
// export-as-convert. Three delivery formats ride the existing kernels
// (raster_convert: COG via the sanctioned preset path, PNG + hand-written
// world file, KMZ via the raster KMLSUPEROVERLAY driver); the manifest
// records derivedFrom (source assetId) + format; a failing conversion is
// a typed per-entry failure (run continues, ends PARTIAL); sources
// without CRS keep the convertible formats and refuse KMZ/world file
// (GOAL phase-4 autonomy default 2).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "gdal.h"

#include "platform/jsonio.h"
#include "geospatial/cog/cog_validator.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

#include <QFile>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

/// One minimal but REAL GeoTIFF (16x16 Float32, optional georeference).
std::string makeGtiff( const std::string &path, bool georeferenced )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.c_str(), 16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    if ( georeferenced )
    {
        double gt[6] = { 30.0, 1.0, 0.0, 60.0, 0.0, -1.0 };
        GDALSetGeoTransform( ds, gt );
        GDALSetProjection(
            ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
                "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    }
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( 16, 1.0f );
    for ( int row = 0; row < 16; ++row )
        GDALRasterIO( band, GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

/// Same minimal GeoTIFF but GDT_Byte (KMZ's native dtype).
std::string makeByteGtiff( const std::string &path, bool georeferenced )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.c_str(), 16, 16, 1, GDT_Byte, nullptr );
    REQUIRE( ds != nullptr );
    if ( georeferenced )
    {
        double gt[6] = { 30.0, 1.0, 0.0, 60.0, 0.0, -1.0 };
        GDALSetGeoTransform( ds, gt );
        GDALSetProjection(
            ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
                "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    }
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<unsigned char> line( 16, 7 );
    for ( int row = 0; row < 16; ++row )
        GDALRasterIO( band, GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Byte, 0, 0 );
    GDALClose( ds );
    return path;
}

struct Fixture
{
    QTemporaryDir dir;
    std::string liveDir;

    Fixture()
        : liveDir( ( dir.filePath( "live" ) ).toStdString() )
    {
        fs::create_directories( fs::path( liveDir ) );
    }

    OutputRecord georeferencedRaster( const std::string &assetId )
    {
        return recordFrom( makeGtiff( ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string(), true ),
                           assetId );
    }

    /// A .tif with garbage bytes — copies fine, conversion MUST fail.
    OutputRecord garbageRaster( const std::string &assetId )
    {
        const std::string path = ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string();
        QFile file( QString::fromStdString( path ) );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        REQUIRE( file.write( "this is not a tiff at all", 25 ) == 25 );
        return recordFrom( path, assetId );
    }

    OutputRecord flatRaster( const std::string &assetId )
    {
        return recordFrom( makeGtiff( ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string(), false ),
                           assetId );
    }

    /// Byte pixels (KMZ's deliverable dtype) with full georeference.
    OutputRecord georeferencedByteRaster( const std::string &assetId )
    {
        return recordFrom( makeByteGtiff( ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string(), true ),
                           assetId );
    }

  private:
    OutputRecord recordFrom( const std::string &path, const std::string &assetId )
    {
        OutputRecord record;
        record.executionId = "task-7";
        record.assetId = assetId;
        record.path = path;
        record.displayName = assetId + ".tif";
        record.kind = "raster";
        record.format = "GTiff";
        record.state = OutputState::Committed;
        record.sizeBytes = static_cast<long long>( fs::file_size( fs::path( path ) ) );
        record.completedAtMs = 1700000000000LL;
        return record;
    }
};

Json::Value manifestOf( const ExportResult &result )
{
    QFile file( QString::fromStdString( result.manifestPath ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    const std::string text = file.readAll().toStdString();
    Json::Value parsed;
    REQUIRE( sicnu::jsonio::parseBounded( text, parsed, nullptr, 128, 8 * 1024 * 1024 ) );
    return parsed;
}

const Json::Value &entryOf( const Json::Value &root, const std::string &assetId )
{
    for ( const Json::Value &entry : root["entries"] )
        if ( entry["assetId"].asString() == assetId )
            return entry;
    FAIL( "no manifest entry for " << assetId );
    static const Json::Value missing;
    return missing;
}

} // namespace

TEST_CASE( "gdal driver availability probe gates the delivery formats",
           "[outputs][export_convert]" )
{
    // The probe follows the LINKED GDAL, not the host CLI build.
    CHECK( gdalDriverAvailable( "GTiff" ) );
    CHECK( gdalDriverAvailable( "COG" ) );
    CHECK( gdalDriverAvailable( "PNG" ) );
    CHECK( gdalDriverAvailable( "KMLSUPEROVERLAY" ) );
    CHECK_FALSE( gdalDriverAvailable( "NoSuchDriver" ) );
}

TEST_CASE( "export --format cog produces a validated COG with provenance fields",
           "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord record = fx.georeferencedRaster( "ndvi" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-cog" ).string();

    ExportOptions options;
    options.format = ExportFormat::Cog;
    const ExportResult result = exportOutputsToDirectory( { record }, dest, options );
    REQUIRE( result.status == ExportStatus::Success );
    REQUIRE( result.entries.size() == 1 );
    CHECK( result.entries[0].ok );
    CHECK( result.entries[0].status == "ok" );

    // The manifest proves the derivation: format + derivedFrom (source assetId).
    const Json::Value root = manifestOf( result );
    const Json::Value &entry = entryOf( root, "ndvi" );
    CHECK( entry["format"].asString() == "cog" );
    CHECK( entry["derivedFrom"].asString() == "ndvi" );

    // The delivered file is a REAL Cloud Optimized GeoTIFF.
    const std::string delivered = ( fs::path( dest ) / result.entries[0].fileName ).string();
    const sicnu::geo::CogValidationReport report = sicnu::geo::validateCog( delivered );
    INFO( "cog checks: " << Json::writeString( Json::StreamWriterBuilder(), report.checks ) );
    CHECK( report.isCog );
    // Digest matches the delivered bytes.
    CHECK( result.entries[0].sha256 == sha256HexFile( delivered ) );
}

TEST_CASE( "export --format pngw delivers PNG + world file from the geotransform",
           "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord record = fx.georeferencedRaster( "ndvi" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-pngw" ).string();

    ExportOptions options;
    options.format = ExportFormat::Pngw;
    const ExportResult result = exportOutputsToDirectory( { record }, dest, options );
    REQUIRE( result.status == ExportStatus::Success );
    REQUIRE( result.entries.size() == 1 );
    CHECK( result.entries[0].ok );

    const Json::Value root = manifestOf( result );
    const Json::Value &entry = entryOf( root, "ndvi" );
    CHECK( entry["format"].asString() == "pngw" );
    CHECK( entry["derivedFrom"].asString() == "ndvi" );

    const std::string png = ( fs::path( dest ) / result.entries[0].fileName ).string();
    CHECK( QFile::exists( QString::fromStdString( png ) ) );
    // World file sits beside the PNG with the .pgw extension and carries the
    // geotransform line-by-line (pixel size + top-left origin).
    const std::string base = fs::path( png ).replace_extension().string();
    const std::string pgw = base + ".pgw";
    REQUIRE( QFile::exists( QString::fromStdString( pgw ) ) );
    std::ifstream in( pgw );
    std::string line;
    std::vector<std::string> lines;
    while ( std::getline( in, line ) )
        lines.push_back( line );
    REQUIRE( lines.size() == 6 );
    // World-file order: A (pixel size x), D, B (rotation = 0), E (pixel
    // size y, negative), then the CENTER of the top-left pixel (C, F) —
    // derived here from the fixture geotransform {30, 1, 0, 60, 0, -1}.
    // Parsed numerically (the writer's formatting is its own business).
    REQUIRE_FALSE( lines[0].empty() );
    REQUIRE_FALSE( lines[3].empty() );
    REQUIRE_FALSE( lines[4].empty() );
    REQUIRE_FALSE( lines[5].empty() );
    CHECK( std::stod( lines[0] ) == Catch::Approx( 1.0 ) );   // A
    CHECK( std::stod( lines[1] ) == Catch::Approx( 0.0 ) );   // D
    CHECK( std::stod( lines[2] ) == Catch::Approx( 0.0 ) );   // B
    CHECK( std::stod( lines[3] ) == Catch::Approx( -1.0 ) );  // E
    CHECK( std::stod( lines[4] ) == Catch::Approx( 30.5 ) );  // C = 30 + 1/2
    CHECK( std::stod( lines[5] ) == Catch::Approx( 59.5 ) );  // F = 60 - 1/2
}

TEST_CASE( "export --format kmz delivers a raster KMZ overlay", "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord record = fx.georeferencedByteRaster( "ndvi" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-kmz" ).string();

    ExportOptions options;
    options.format = ExportFormat::Kmz;
    const ExportResult result = exportOutputsToDirectory( { record }, dest, options );
    REQUIRE( result.status == ExportStatus::Success );
    REQUIRE( result.entries.size() == 1 );
    CHECK( result.entries[0].ok );

    const Json::Value root = manifestOf( result );
    const Json::Value &entry = entryOf( root, "ndvi" );
    CHECK( entry["format"].asString() == "kmz" );
    CHECK( entry["derivedFrom"].asString() == "ndvi" );

    // A KMZ is a ZIP container (PK magic) that GDAL's KMLSUPEROVERLAY
    // driver can open as a raster dataset.
    const std::string kmz = ( fs::path( dest ) / result.entries[0].fileName ).string();
    std::ifstream in( kmz, std::ios::binary );
    char magic[2] = { 0, 0 };
    in.read( magic, 2 );
    CHECK( magic[0] == 'P' );
    CHECK( magic[1] == 'K' );
    GDALAllRegister();
    GDALDatasetH ds = GDALOpen( kmz.c_str(), GA_ReadOnly );
    REQUIRE( ds != nullptr );
    GDALClose( ds );
}

TEST_CASE( "kmz refuses non-Byte sources typed (quantization disclosure)",
           "[outputs][export_convert]" )
{
    // KMLSUPEROVERLAY quantizes wider dtypes to Byte — the typed precheck
    // refuses instead of delivering a silently rescaled overlay (GOAL
    // autonomy default 2). COG conversion of the same source stays fine.
    Fixture fx;
    OutputRecord record = fx.georeferencedRaster( "floats" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-kmz-float" ).string();

    ExportOptions options;
    options.format = ExportFormat::Kmz;
    const ExportResult result = exportOutputsToDirectory( { record }, dest, options );
    REQUIRE( result.status == ExportStatus::Partial );
    REQUIRE( result.entries.size() == 1 );
    CHECK_FALSE( result.entries[0].ok );
    CHECK( result.entries[0].status == "failed" );
    CHECK_THAT( result.entries[0].error, ContainsSubstring( "Byte" ) );
    CHECK_THAT( result.entries[0].error, ContainsSubstring( "quantize" ) );
}

TEST_CASE( "a failing conversion is a typed entry failure and the run continues",
           "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord good = fx.georeferencedRaster( "good" );
    OutputRecord garbage = fx.garbageRaster( "garbage" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-partial" ).string();

    ExportOptions options;
    options.format = ExportFormat::Cog;
    const ExportResult result = exportOutputsToDirectory( { good, garbage }, dest, options );
    CHECK( result.status == ExportStatus::Partial );
    REQUIRE( result.entries.size() == 2 );
    CHECK( result.copied == 1 );
    REQUIRE( result.failed == 1 );
    for ( const ExportEntry &entry : result.entries )
    {
        if ( entry.assetId == "garbage" )
        {
            CHECK_FALSE( entry.ok );
            CHECK( entry.status == "failed" );
            CHECK_THAT( entry.error, ContainsSubstring( "conversion" ) );
        }
        else
        {
            CHECK( entry.ok );
            CHECK( entry.status == "ok" );
        }
    }
}

TEST_CASE( "sources without CRS keep the convertible formats and refuse KMZ and world file",
           "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord flat = fx.flatRaster( "flat" );

    SECTION( "kmz refuses typed" )
    {
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-nocrs-kmz" ).string();
        ExportOptions options;
        options.format = ExportFormat::Kmz;
        const ExportResult result = exportOutputsToDirectory( { flat }, dest, options );
        CHECK( result.status == ExportStatus::Partial );
        REQUIRE( result.entries.size() == 1 );
        CHECK_FALSE( result.entries[0].ok );
        CHECK( result.entries[0].status == "failed" );
        CHECK_THAT( result.entries[0].error, ContainsSubstring( "CRS" ) );
    }
    SECTION( "pngw refuses the world file side (typed)" )
    {
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-nocrs-pngw" ).string();
        ExportOptions options;
        options.format = ExportFormat::Pngw;
        const ExportResult result = exportOutputsToDirectory( { flat }, dest, options );
        CHECK( result.status == ExportStatus::Partial );
        REQUIRE( result.entries.size() == 1 );
        CHECK_FALSE( result.entries[0].ok );
        CHECK( result.entries[0].status == "failed" );
        CHECK_THAT( result.entries[0].error, ContainsSubstring( "CRS" ) );
    }
    SECTION( "cog still converts (no CRS required)" )
    {
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-nocrs-cog" ).string();
        ExportOptions options;
        options.format = ExportFormat::Cog;
        const ExportResult result = exportOutputsToDirectory( { flat }, dest, options );
        CHECK( result.status == ExportStatus::Success );
        REQUIRE( result.entries.size() == 1 );
        CHECK( result.entries[0].ok );
    }
}

TEST_CASE( "native export stays byte-for-byte compatible (no provenance fields)",
           "[outputs][export_convert]" )
{
    Fixture fx;
    OutputRecord record = fx.georeferencedRaster( "ndvi" );
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "out-native" ).string();

    ExportOptions options;
    const ExportResult result = exportOutputsToDirectory( { record }, dest, options );
    REQUIRE( result.status == ExportStatus::Success );
    const Json::Value root = manifestOf( result );
    const Json::Value &entry = entryOf( root, "ndvi" );
    CHECK( entry["format"].isNull() );
    CHECK( entry["derivedFrom"].isNull() );
    CHECK( result.failed == 0 );
}

TEST_CASE( "export format wire names round-trip", "[outputs][export_convert]" )
{
    CHECK( exportFormatToString( ExportFormat::Native ) == "native" );
    CHECK( exportFormatToString( ExportFormat::Cog ) == "cog" );
    CHECK( exportFormatToString( ExportFormat::Pngw ) == "pngw" );
    CHECK( exportFormatToString( ExportFormat::Kmz ) == "kmz" );
    CHECK( exportFormatFromString( "cog" ) == ExportFormat::Cog );
    CHECK( exportFormatFromString( "KMZ" ) == ExportFormat::Kmz );
    CHECK_FALSE( exportFormatFromString( "exe" ).has_value() );
}

// ── Outputs phase-5 (GOAL 05 五期 / WP-B — adjudicated add-on, the track's
// DECISIONS D-8): the restore-point hook fires at the three time points for
// the three endings. Qt-free so the gate-3 family stays runnable without the
// GUI targets (the kind-mapping into the Download Center store is covered by
// test_download_center_restore).

TEST_CASE( "restore-point hook fires started + completed/failed/cancelled endings",
           "[outputs][export_convert][restore_hook]" )
{
    QTemporaryDir src;
    REQUIRE( src.isValid() );
    const std::string payloadPath = ( fs::path( src.path().toStdString() ) / "a.bin" ).generic_string();
    {
        std::ofstream out( payloadPath, std::ios::binary | std::ios::trunc );
        REQUIRE( static_cast<bool>( out ) );
        out << std::string( 120, 'A' );
    }
    std::vector<OutputRecord> records;
    OutputRecord record;
    record.executionId = "task-1";
    record.assetId = "asset-a";
    record.path = payloadPath;
    record.displayName = "a.bin";
    record.state = OutputState::Committed;
    record.sizeBytes = 120;
    records.push_back( record );

    SECTION( "completed export: running then ok with the published manifest" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const std::string dest = ( fs::path( destRoot.path().toStdString() ) / "delivered" ).generic_string();
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result = exportOutputsToDirectory( records, dest, options );
        REQUIRE( result.status == ExportStatus::Success );
        REQUIRE( events.size() == 2 );
        CHECK( events[0].phase == RestorePointEvent::Phase::Started );
        CHECK( events[0].status == "running" );
        CHECK( events[1].phase == RestorePointEvent::Phase::Completed );
        CHECK( events[1].status == "ok" );
        CHECK( events[1].manifestPath == result.manifestPath );
        CHECK( events[1].fileCount == 1 );
    }

    SECTION( "failed export (destination exists): running then failed, nothing published" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const std::string dest = ( fs::path( destRoot.path().toStdString() ) / "taken" ).generic_string();
        REQUIRE( fs::create_directory( fs::path( dest ) ) );
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result = exportOutputsToDirectory( records, dest, options );
        REQUIRE( result.status == ExportStatus::InvalidDestination );
        REQUIRE( events.size() == 2 );
        CHECK( events[1].phase == RestorePointEvent::Phase::Interrupted );
        CHECK( events[1].status == "failed" );
        CHECK( events[1].manifestPath.empty() );
    }

    SECTION( "cancelled split export: running then cancelled, staging retained" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const std::string dest = ( fs::path( destRoot.path().toStdString() ) / "split" ).generic_string();
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.splitSizeBytes = 32;
        int stopCalls = 0;
        options.shouldStop = [&stopCalls]() { return ++stopCalls > 1; };
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result = exportOutputsToDirectory( records, dest, options );
        REQUIRE( result.status == ExportStatus::Partial );
        REQUIRE( result.error == "cancelled" );
        REQUIRE( events.size() == 2 );
        CHECK( events[1].phase == RestorePointEvent::Phase::Interrupted );
        CHECK( events[1].status == "cancelled" );
        CHECK( events[1].manifestPath.find( ".exp-rs-export-" ) != std::string::npos );
        CHECK( fs::exists( fs::path( events[1].manifestPath ) ) );
        CHECK_FALSE( fs::exists( fs::path( dest ) ) );
    }
}
