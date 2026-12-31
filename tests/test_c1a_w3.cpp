// test_c1a_w3.cpp — OCR deep-audit wave 3, C1a output-framework pins (light lane).
//
// Behavioral pins for the write-atomicity items earlier batches fixed without
// ledgering (X-DATA-01-F11, X-EN-04-F15) and source-contract pins where the
// defect class is only drivable cross-process (X-DATA-01-F12) or on Windows
// (X-EN-04-F14). Each TEST_CASE carries its list-item ID.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "gdal.h"

#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"

#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

/// One minimal but REAL GeoTIFF (16x16 Float32, georeferenced).
std::string makeGtiff( const std::string &path )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.c_str(), 16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 30.0, 1.0, 0.0, 60.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( 16, 1.0f );
    for ( int row = 0; row < 16; ++row )
        GDALRasterIO( band, GF_Write, 0, row, 16, 1, line.data(), 16, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

OutputRecord committedRaster( const std::string &path, const std::string &assetId )
{
    OutputRecord record;
    record.executionId = "task-w3";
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

/// Source text of a tracked file (source-contract pins). The light lane does
/// not link the pinned TUs, so the contract is pinned on the bytes themselves.
std::string sourceOf( const std::string &relative )
{
    const std::string path = std::string( CMAKE_SOURCE_DIR ) + "/" + relative;
    std::ifstream in( path, std::ios::binary );
    REQUIRE( in.is_open() );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
}

} // namespace

TEST_CASE( "X-DATA-01-F11: verifyExportedTree refuses a pngw export whose world "
           "file companion is missing",
           "[c1_w3][output_export]" )
{
    QTemporaryDir dir;
    // The export refuses a destination nested inside (or containing) a
    // source's directory — mirror the delivery-fixture layout: sources under
    // live/, destination a sibling of live/.
    const std::string liveDir =
        ( fs::path( dir.path().toStdString() ) / "live" ).string();
    fs::create_directories( liveDir );
    const std::string source =
        makeGtiff( ( fs::path( liveDir ) / "src.tif" ).string() );
    const std::string dest =
        ( fs::path( dir.path().toStdString() ) / "out-pngw" ).string();

    ExportOptions options;
    options.format = ExportFormat::Pngw;
    const ExportResult result =
        exportOutputsToDirectory( { committedRaster( source, "ndvi" ) }, dest, options );
    INFO( "export error: " << result.error );
    REQUIRE( result.status == ExportStatus::Success );
    REQUIRE( result.entries.size() == 1 );
    CHECK( result.entries[ 0 ].ok );

    // Positive control: the delivered tree with its .pgw verifies clean.
    CHECK( verifyExportedTree( result.manifestPath ).empty() );

    // The tamper the item names: the .pgw companion is deleted after a
    // successful export — verification must stop reporting an empty error.
    const fs::path png = fs::path( dest ) / result.entries[ 0 ].fileName;
    fs::path pgw = png;
    pgw.replace_extension( ".pgw" );
    REQUIRE( fs::is_regular_file( pgw ) );
    fs::remove( pgw );
    const std::string problem = verifyExportedTree( result.manifestPath );
    REQUIRE_FALSE( problem.empty() );
    CHECK_THAT( problem, ContainsSubstring( "world file" ) );
}

TEST_CASE( "X-EN-04-F15: a second OutputCatalog saveIndex replaces the previous "
           "index (no fixed-.tmp collision, replace succeeds)",
           "[c1_w3][output_catalog]" )
{
    QTemporaryDir dir;
    const std::string indexPath =
        ( fs::path( dir.path().toStdString() ) / "catalog.index.json" ).string();

    // Index records are catalog bookkeeping (paths, sizes) — the atomic-save
    // contract under test does not touch the files, so the records point at
    // paths that need not exist and carry a declared size only.
    OutputRecord first;
    first.executionId = "task-w3";
    first.assetId = "asset-a";
    first.path = ( fs::path( dir.path().toStdString() ) / "a.tif" ).string();
    first.displayName = "a.tif";
    first.kind = "raster";
    first.format = "GTiff";
    first.state = OutputState::Committed;
    first.sizeBytes = 1024;
    first.completedAtMs = 1700000000000LL;
    OutputRecord second = first;
    second.assetId = "asset-b";

    OutputCatalog catalog;
    catalog.replaceRecords( { first } );
    REQUIRE( catalog.saveIndex( indexPath ) );

    // The same index saved AGAIN by the same instance (and, below, by a
    // second instance): the staged path is unique per save and the commit
    // rename replaces the previous index on both platforms.
    catalog.addRecords( { second } );
    REQUIRE( catalog.saveIndex( indexPath ) );

    OutputCatalog reader;
    reader.replaceRecords( catalog.records() );
    REQUIRE( reader.loadIndex( indexPath ) );
    REQUIRE( reader.find( "task-w3", "asset-b" ).has_value() );
}

TEST_CASE( "X-DATA-01-F12: non-resume split export staging is uniquely named per "
           "attempt (source contract)",
           "[c1_w3][output_export]" )
{
    // Cross-process staging clobbering cannot be driven deterministically
    // inside one process, so the pin is the source contract: the non-resume
    // split staging directory is created under a per-attempt unique suffix
    // (never a deterministic shared name a concurrent exporter could delete).
    const std::string text =
        sourceOf( "src/processing/framework/output_export.cpp" );
    REQUIRE_THAT( text, ContainsSubstring( "\".exp-rs-export-\" + uniqueSuffix()" ) );
    // The resume reuse path must keep its fail-closed symlink guard.
    REQUIRE_THAT( text, ContainsSubstring( "symlink_status( staging, statEc )" ) );
}

TEST_CASE( "X-EN-04-F14: cached-hit delivery replaces the destination with one "
           "atomic renameReplaceQuiet (source contract)",
           "[c1_w3][task_center]" )
{
    // The Windows remove-then-rename fallback (old target deleted, second
    // rename failing) is only drivable on Windows; the pin is the source
    // contract: TaskCenter's cached-hit delivery publishes each staged
    // transfer through the atomic replace primitive, never remove+rename.
    const std::string text =
        sourceOf( "src/processing/framework/task_center.cpp" );
    REQUIRE_THAT( text, ContainsSubstring( "atomic_fs::renameReplaceQuiet( transfer.tmp" ) );
    REQUIRE_THAT( text, ContainsSubstring( "(X-EN-04-F14)" ) );
}
