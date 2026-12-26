// test_stac_publish.cpp — Outputs management phase 4 (WP C): run → STAC
// Item publish. Static catalog (catalog.json + items/ + assets/), RELATIVE
// hrefs only (no traversal, no absolute paths), datetime from metadata
// with the disclosed completedAt fallback, COG verdict as an asset
// property, typed skips (no datetime / non-raster / unreadable), the
// 500-item ceiling and the atomic destination contract.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "gdal.h"

#include "platform/jsonio.h"
#include "geospatial/cog/cog_validator.h"
#include "geospatial/convert/raster_convert.h"
#include "geospatial/stac/publish/stac_item_writer.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using namespace sicnu::geo;
using Catch::Matchers::ContainsSubstring;

namespace
{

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

struct Fixture
{
    QTemporaryDir dir;
    std::string liveDir;

    Fixture()
        : liveDir( ( dir.filePath( "live" ) ).toStdString() )
    {
        fs::create_directories( fs::path( liveDir ) );
    }

    StacPublishAsset rasterAsset( const std::string &assetId, long long completedAtMs = 1700000000000LL )
    {
        StacPublishAsset asset;
        asset.assetId = assetId;
        asset.executionId = "task-42";
        asset.path = makeGtiff( ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string() );
        asset.displayName = assetId + ".tif";
        asset.kind = "raster";
        asset.completedAtMs = completedAtMs;
        return asset;
    }

    Json::Value readJson( const std::string &path ) const
    {
        QFile file( QString::fromStdString( path ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        Json::Value parsed;
        REQUIRE( sicnu::jsonio::parseBounded( file.readAll().toStdString(), parsed, nullptr, 128,
                                              8 * 1024 * 1024 ) );
        return parsed;
    }
};

bool pathInsideDir( const fs::path &candidate, const fs::path &root )
{
    // TE-17-F15: compare path components so "/root/foo2/x" is not treated as
    // inside "/root/foo" (string rfind prefix matched sibling directories).
    const fs::path c = candidate.lexically_normal();
    const fs::path r = root.lexically_normal();
    auto rit = r.begin();
    for ( auto it = c.begin(); it != c.end() && rit != r.end(); ++it, ++rit )
        if ( *it != *rit )
            return false;
    return rit == r.end();
}

} // namespace

TEST_CASE( "publishRunAsStac builds a static catalog with relative hrefs",
           "[stac][publish]" )
{
    Fixture fx;
    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "publish" ).string();

    StacPublishOptions options;
    options.generatedAtMs = 1700000500000LL;
    const StacPublishResult result =
        publishRunAsStac( { fx.rasterAsset( "ndvi_out" ) }, dest, options );
    INFO( result.errorCode << ": " << result.error );
    for ( const StacPublishEntry &e : result.entries )
        INFO( e.assetId << " -> " << e.status << " " << e.reason );
    REQUIRE( result.ok );
    REQUIRE( result.published == 1 );
    REQUIRE( result.entries.size() == 1 );
    CHECK( result.entries[0].status == "published" );
    CHECK( result.entries[0].datetimeSource == "completedAt" ); // fixture carries no acquisition time
    CHECK_FALSE( result.entries[0].sha256.empty() );

    // Self-contained layout on disk.
    REQUIRE( fs::is_directory( fs::path( dest ) ) );
    const std::string itemPath = dest + "/" + result.entries[0].itemHref;
    const std::string assetPath = dest + "/" + result.entries[0].assetHref;
    REQUIRE( fs::is_regular_file( fs::path( itemPath ) ) );
    REQUIRE( fs::is_regular_file( fs::path( assetPath ) ) );

    // Asset bytes: sha256 recorded in the manifest matches the copy.
    CHECK( result.entries[0].sha256 == sicnu::outputs::sha256HexFile( assetPath ) );

    // Item required fields (STAC 1.0.0).
    const Json::Value item = fx.readJson( itemPath );
    CHECK( item["type"].asString() == "Feature" );
    CHECK( item["stac_version"].asString() == "1.0.0" );
    CHECK( item["id"].asString() == "ndvi_out" );
    CHECK( item["properties"]["datetime"].asString() == "2023-11-14T22:13:20Z" );
    REQUIRE( item["bbox"].isArray() );
    REQUIRE( item["bbox"].size() == 4 );
    CHECK( item["bbox"][0].asDouble() == Catch::Approx( 30.0 ) ); // WGS84 passthrough (4326 fixture)
    CHECK( item["bbox"][3].asDouble() == Catch::Approx( 60.0 ) );
    CHECK( item["geometry"]["type"].asString() == "Polygon" );

    // The asset href resolves relative to the ITEM DOCUMENT (items/<id>):
    // it must climb one level to reach assets/.
    REQUIRE( item["assets"]["data"].isObject() );
    const std::string href = item["assets"]["data"]["href"].asString();
    CHECK( href == "../assets/" + result.entries[0].assetHref.substr( 7 ) );
    CHECK( href.find( "../.." ) == std::string::npos );
    CHECK( href.rfind( "/", 0 ) == std::string::npos ); // no absolute path

    // STAC requires the links member; the writer injects the static-catalog
    // relations.
    REQUIRE( item["links"].isArray() );
    CHECK( item["links"].size() == 3 );
    CHECK( item["links"][0]["rel"].asString() == "parent" );
    CHECK( item["links"][0]["href"].asString() == "../catalog.json" );
    // COG verdict rides the asset property (fixture GTiff is not a COG —
    // the verdict is honest, not fabricated).
    REQUIRE( item["assets"]["data"]["sicnu:cog"].isObject() );
    CHECK( item["assets"]["data"]["sicnu:cog"]["is_cog"].asBool() == false );

    // Static catalog links every item.
    const Json::Value catalog = fx.readJson( dest + "/catalog.json" );
    CHECK( catalog["type"].asString() == "Catalog" );
    CHECK( catalog["stac_version"].asString() == "1.0.0" );
    int itemLinks = 0;
    for ( const Json::Value &link : catalog["links"] )
        if ( link["rel"].asString() == "item" )
        {
            itemLinks++;
            const std::string linkHref = link["href"].asString();
            CHECK( linkHref.rfind( "./", 0 ) == 0 ); // relative
        }
    CHECK( itemLinks == 1 );

    // Publish manifest.
    const std::string manifestAbs = dest + ".stac-publish.json";
    REQUIRE( fs::is_regular_file( fs::path( manifestAbs ) ) );
    const std::optional<Json::Value> manifest =
        parseStacPublishManifest( fx.readJson( manifestAbs ).toStyledString() );
    REQUIRE( manifest.has_value() );
    CHECK( ( *manifest )["items"][0]["status"].asString() == "published" );
    CHECK( ( *manifest )["summary"]["published"].asInt() == 1 );
}

TEST_CASE( "publishRunAsStac validates COG assets into the item properties",
           "[stac][publish]" )
{
    Fixture fx;
    // A real COG through the sanctioned kernel.
    const std::string cogPath = ( fs::path( fx.liveDir ) / "real_cog.tif" ).string();
    makeGtiff( cogPath );
    const sicnu::geo::TranslateResult cog =
        sicnu::geo::makeCog( cogPath, cogPath + ".cog", sicnu::geo::CogPreset::LosslessScientific );
    REQUIRE( !cog.output.empty() );

    StacPublishAsset asset;
    asset.assetId = "cog_asset";
    asset.executionId = "task-42";
    asset.path = cog.output;
    asset.displayName = "real_cog.tif";
    asset.kind = "raster";
    asset.completedAtMs = 1700000000000LL;

    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "cog-publish" ).string();
    const StacPublishResult result = publishRunAsStac( { asset }, dest, StacPublishOptions{} );
    REQUIRE( result.ok );
    REQUIRE( result.published == 1 );
    CHECK( result.entries[0].cogValidated );

    const Json::Value item = fx.readJson( dest + "/" + result.entries[0].itemHref );
    CHECK( item["assets"]["data"]["sicnu:cog"]["is_cog"].asBool() == true );
}

TEST_CASE( "publishRunAsStac sanitizes crafted names — hrefs can never traverse",
           "[stac][publish][adversarial]" )
{
    Fixture fx;
    StacPublishAsset evil = fx.rasterAsset( "evil" );
    evil.displayName = "../../escaped_name.tif"; // traversal attempt via display name

    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "evil-publish" ).string();
    const StacPublishResult result = publishRunAsStac( { evil }, dest, StacPublishOptions{} );
    REQUIRE( result.ok );
    REQUIRE( result.published == 1 );

    const std::string assetHref = result.entries[0].assetHref;
    CHECK( assetHref.find( ".." ) == std::string::npos );
    const Json::Value item = fx.readJson( dest + "/" + result.entries[0].itemHref );
    // The item-relative asset href may climb exactly one level; it must resolve
    // INSIDE the publish dir and never escape it.
    const std::string itemHref = item["assets"]["data"]["href"].asString();
    CHECK( itemHref.rfind( "../assets/", 0 ) == 0 );
    CHECK( itemHref.find( "../.." ) == std::string::npos );
    // Item links: self stays inside the publish dir; parent/root climb one
    // level to the catalog by STAC design (relative resolution).
    bool haveSelf = false;
    for ( const Json::Value &link : item["links"] )
    {
        const std::string rel = link["rel"].asString();
        const fs::path resolved = fs::weakly_canonical(
            fs::path( dest ) / fs::path( result.entries[0].itemHref ).parent_path()
            / link["href"].asString() );
        if ( rel == "self" )
        {
            haveSelf = true;
            CHECK( pathInsideDir( resolved, fs::path( dest ) ) );
        }
        else if ( rel == "parent" || rel == "root" )
            CHECK( pathInsideDir( resolved, fs::path( fx.dir.path().toStdString() ) ) );
    }
    CHECK( haveSelf );
    // Nothing escaped the publish dir.
    REQUIRE_FALSE( fs::exists( fs::path( fx.dir.path().toStdString() ) / "escaped_name.tif" ) );
}

TEST_CASE( "publishRunAsStac skips typed and keeps publishing the rest",
           "[stac][publish]" )
{
    Fixture fx;
    StacPublishAsset vectorAsset;
    vectorAsset.assetId = "vector_thing";
    vectorAsset.executionId = "task-42";
    vectorAsset.path = ( fs::path( fx.liveDir ) / "v.geojson" ).string();
    { QFile f( QString::fromStdString( vectorAsset.path ) ); REQUIRE( f.open( QIODevice::WriteOnly ) ); }
    vectorAsset.kind = "vector";
    vectorAsset.completedAtMs = 1700000000000LL;

    StacPublishAsset timelessAsset = fx.rasterAsset( "timeless", /*completedAtMs=*/0 );

    StacPublishAsset garbage = fx.rasterAsset( "garbage" );
    {
        QFile f( QString::fromStdString( garbage.path ) );
        REQUIRE( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        REQUIRE( f.write( "not a tiff", 10 ) == 10 );
    }

    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "mixed-publish" ).string();
    const StacPublishResult result =
        publishRunAsStac( { vectorAsset, timelessAsset, garbage, fx.rasterAsset( "good" ) },
                          dest, StacPublishOptions{} );
    REQUIRE( result.ok );
    CHECK( result.published == 1 );
    REQUIRE( result.entries.size() == 4 );
    for ( const StacPublishEntry &entry : result.entries )
    {
        if ( entry.assetId == "vector_thing" )
            CHECK_THAT( entry.reason, ContainsSubstring( "not a raster" ) );
        else if ( entry.assetId == "timeless" )
            CHECK_THAT( entry.reason, ContainsSubstring( "no datetime" ) );
        else if ( entry.assetId == "garbage" )
            CHECK_THAT( entry.reason, ContainsSubstring( "unreadable" ) );
        else
            CHECK( entry.status == "published" );
    }
}

TEST_CASE( "publishRunAsStac enforces the 500-item ceiling and the destination contract",
           "[stac][publish]" )
{
    SECTION( "budget refusal upfront" )
    {
        std::vector<StacPublishAsset> tooMany;
        for ( int i = 0; i <= kMaxStacPublishItems; ++i )
        {
            StacPublishAsset asset;
            asset.assetId = "a" + std::to_string( i );
            asset.executionId = "task-42";
            asset.kind = "raster";
            tooMany.push_back( asset );
        }
        const StacPublishResult result = publishRunAsStac( tooMany, "/tmp/never-created-x", {} );
        CHECK_FALSE( result.ok );
        CHECK( result.errorCode == "budget" );
    }
    SECTION( "existing destination refuses" )
    {
        Fixture fx;
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "exists" ).string();
        fs::create_directories( fs::path( dest ) );
        const StacPublishResult result = publishRunAsStac( { fx.rasterAsset( "ndvi" ) }, dest, {} );
        CHECK_FALSE( result.ok );
        CHECK( result.errorCode == "destination" );
    }
    SECTION( "empty selection refuses typed" )
    {
        Fixture fx;
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "empty" ).string();
        const StacPublishResult result = publishRunAsStac( {}, dest, {} );
        CHECK_FALSE( result.ok );
        CHECK( result.errorCode == "io" );
        CHECK_FALSE( fs::exists( fs::path( dest ) ) ); // nothing left behind
    }
}

TEST_CASE( "sources without a usable footprint are skipped typed", "[stac][publish]" )
{
    Fixture fx;
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );

    // CRS-less but georeferenced: a footprint in raw units cannot be
    // written as WGS84 degrees — typed skip, not verbatim garbage.
    StacPublishAsset noCrs = fx.rasterAsset( "nocrs" );
    {
        GDALDatasetH ds = GDALCreate( driver, noCrs.path.c_str(), 16, 16, 1, GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        double gt[6] = { 500000.0, 1.0, 0.0, 5000000.0, 0.0, -1.0 }; // UTM-looking metres
        GDALSetGeoTransform( ds, gt );
        GDALClose( ds );
    }
    // Georeferenced CRS but no geotransform: no footprint at all.
    StacPublishAsset noGt = fx.rasterAsset( "nogt" );
    {
        GDALDatasetH ds = GDALCreate( driver, noGt.path.c_str(), 16, 16, 1, GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        GDALSetProjection(
            ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
                "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
        GDALClose( ds );
    }
    StacPublishAsset good = fx.rasterAsset( "good" );

    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "footprint-publish" ).string();
    const StacPublishResult result =
        publishRunAsStac( { noCrs, noGt, good }, dest, StacPublishOptions{} );
    REQUIRE( result.ok );
    CHECK( result.published == 1 );
    REQUIRE( result.entries.size() == 3 );
    for ( const StacPublishEntry &entry : result.entries )
    {
        if ( entry.assetId == "nocrs" )
            CHECK_THAT( entry.reason, ContainsSubstring( "no CRS" ) );
        else if ( entry.assetId == "nogt" )
            CHECK_THAT( entry.reason, ContainsSubstring( "no geotransform" ) );
    }
    // The published item must carry a real bbox (the good asset only —
    // the skipped entries carry no href, so target the published one).
    const auto published = std::find_if( result.entries.cbegin(), result.entries.cend(),
                                         []( const StacPublishEntry &e )
                                         { return e.status == "published"; } );
    REQUIRE( published != result.entries.cend() );
    const Json::Value item = fx.readJson( dest + "/" + published->itemHref );
    CHECK( item["bbox"].size() == 4 );
}

TEST_CASE( "stac publish manifest parser refuses foreign schemas", "[stac][publish]" )
{
    CHECK_FALSE( parseStacPublishManifest( "{}" ).has_value() );
    CHECK_FALSE( parseStacPublishManifest( "not json" ).has_value() );
    const Json::Value doc = [] {
        Json::Value d;
        d["schema"] = "sicnu.stac-publish/1";
        return d;
    }();
    CHECK( parseStacPublishManifest( Json::writeString( Json::StreamWriterBuilder(), doc ) )
               .has_value() );
}

TEST_CASE( "publishRunAsStac verifies archived cold copies before serving them",
           "[stac][publish][archived]" )
{
    // WP A contract mirrored from export: a record resolved through the
    // archive overlay is published from the cold dir ONLY when the cold
    // batch manifest still proves the bytes — otherwise the entry skips
    // typed and the publish continues.
    Fixture fx;
    const std::string coldDir = ( fs::path( fx.dir.path().toStdString() ) / "cold" ).string();
    fs::create_directories( fs::path( coldDir ) );

    const std::string coldRelative = "task-42/ndvi.tif";
    StacPublishAsset verified = fx.rasterAsset( "ndvi" );
    const fs::path coldCopy = fs::path( coldDir ) / coldRelative;
    fs::create_directories( coldCopy.parent_path() );
    fs::copy_file( fs::path( verified.path ), coldCopy, fs::copy_options::overwrite_existing );
    verified.path = coldCopy.string();
    verified.fromArchive = true;

    sicnu::outputs::ArchiveLedger ledger;
    ledger.coldDir = coldDir;
    sicnu::outputs::ArchiveLedgerEntry ledgerEntry;
    ledgerEntry.assetId = verified.assetId;
    ledgerEntry.executionId = verified.executionId;
    ledgerEntry.originalPath = "/live/ndvi.tif";
    ledgerEntry.coldRelativePath = coldRelative;
    ledgerEntry.sizeBytes = static_cast<long long>( fs::file_size( coldCopy ) );
    ledger.entries.push_back( ledgerEntry );

    // The cold batch manifest (export-manifest shape) declaring the copy.
    Json::Value manifestDoc( Json::objectValue );
    manifestDoc["schema"] = "sicnu.output-manifest/1";
    manifestDoc["destination"] = coldDir;
    Json::Value manifestEntries( Json::arrayValue );
    Json::Value row( Json::objectValue );
    row["assetId"] = verified.assetId;
    row["executionId"] = verified.executionId;
    row["file"] = coldRelative;
    row["sourcePath"] = "/live/ndvi.tif";
    row["bytes"] = Json::Int64( ledgerEntry.sizeBytes );
    row["sha256"] = sicnu::outputs::sha256HexFile( coldCopy );
    row["status"] = "ok";
    manifestEntries.append( row );
    manifestDoc["entries"] = manifestEntries;
    {
        std::ofstream out( coldDir + "/manifest.json", std::ios::binary | std::ios::trunc );
        REQUIRE( static_cast<bool>( out ) );
        out << Json::writeString( Json::StreamWriterBuilder(), manifestDoc );
    }

    SECTION( "a verified cold copy publishes normally" )
    {
        StacPublishOptions options;
        options.archiveLedger = &ledger;
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "pub-ok" ).string();
        const StacPublishResult result = publishRunAsStac( { verified }, dest, options );
        INFO( result.errorCode << ": " << result.error );
        for ( const StacPublishEntry &e : result.entries )
            INFO( e.assetId << " -> " << e.status << " " << e.reason );
        REQUIRE( result.ok );
        CHECK( result.published == 1 );
        CHECK( result.entries[0].status == "published" );
    }
    SECTION( "tampered cold bytes skip typed" )
    {
        { QFile f( QString::fromStdString( coldCopy.string() ) );
          REQUIRE( f.open( QIODevice::Append ) ); REQUIRE( f.write( "x", 1 ) == 1 ); }
        StacPublishOptions options;
        options.archiveLedger = &ledger;
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "pub-tamper" ).string();
        const StacPublishResult result = publishRunAsStac( { verified }, dest, options );
        // The run continues, but a selection with NOTHING publishable
        // refuses typed instead of writing an empty catalog (established
        // contract); the per-entry reason still rides result.entries.
        CHECK_FALSE( result.ok );
        CHECK( result.errorCode == "io" );
        REQUIRE( result.entries.size() == 1 );
        CHECK( result.entries[0].status == "skipped" );
        CHECK_THAT( result.entries[0].reason, ContainsSubstring( "failed verification" ) );
    }
    SECTION( "an archived record without a ledger entry skips typed" )
    {
        ledger.entries.clear();
        StacPublishOptions options;
        options.archiveLedger = &ledger;
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "pub-noledger" ).string();
        const StacPublishResult result = publishRunAsStac( { verified }, dest, options );
        CHECK_FALSE( result.ok ); // all-skipped selection refuses typed
        CHECK( result.errorCode == "io" );
        REQUIRE( result.entries.size() == 1 );
        CHECK_THAT( result.entries[0].reason, ContainsSubstring( "no ledger entry" ) );
    }
    SECTION( "fromArchive without a ledger option degrades to a plain read" )
    {
        const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "pub-noopt" ).string();
        const StacPublishResult result = publishRunAsStac( { verified }, dest, {} );
        INFO( result.errorCode << ": " << result.error );
        REQUIRE( result.ok );
        CHECK( result.published == 1 ); // the cold copy itself was intact
    }
}
