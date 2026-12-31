/***************************************************************************
  geospatial/stac/publish/stac_item_writer.cpp — see the header contract.
 ***************************************************************************/

#include "geospatial/stac/publish/stac_item_writer.h"

#include "platform/jsonio.h"
#include "geospatial/cog/cog_validator.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/stac/stac_mapper.h"
#include "platform/digest.h"
#include "platform/portable.h"

#include <algorithm>
#include <mutex>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace sicnu::geo
{

namespace
{

std::mutex &archiveVerifierMutex()
{
    static std::mutex m;
    return m;
}

ArchiveColdCopyVerifier &archiveVerifierSlot()
{
    static ArchiveColdCopyVerifier fn;
    return fn;
}

std::string sha256HexFileLocal( const fs::path &path )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return {};
    sicnu::digest::Sha256 hasher;
    char buf[65536];
    while ( in )
    {
        in.read( buf, sizeof( buf ) );
        const std::streamsize got = in.gcount();
        if ( got > 0 )
            hasher.update( buf, static_cast<std::size_t>( got ) );
    }
    return hasher.finalizeHex();
}

/// Milliseconds since epoch → RFC 3339 / ISO-8601 UTC ("YYYY-MM-DDTHH:MM:SSZ").
/// Civil-from-days (Howard Hinnant's algorithm) — the writer is Qt-free.
std::string iso8601FromEpochMs( long long epochMs )
{
    if ( epochMs <= 0 )
        return {};
    const long long secs = epochMs / 1000;
    const long long days = secs >= 0 ? secs / 86400 : ( secs - 86399 ) / 86400;
    const long long rem = secs - days * 86400;
    static_assert( sizeof( long long ) >= 8, "epoch math needs 64-bit" );
    const long long z = days + 719468;
    const long long era = ( z >= 0 ? z : z - 146096 ) / 146097;
    const long long doe = z - era * 146097;
    const long long yoe = ( doe - doe / 1460 + doe / 36524 - doe / 146096 ) / 365;
    const long long y = yoe + era * 400;
    const long long doy = doe - ( 365 * yoe + yoe / 4 - yoe / 100 );
    const long long mp = ( 5 * doy + 2 ) / 153;
    const long long d = doy - ( 153 * mp + 2 ) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    const long long year = y + ( m <= 2 ? 1 : 0 );
    std::ostringstream out;
    out << std::setfill( '0' ) << std::setw( 4 ) << year << "-" << std::setw( 2 ) << m << "-"
        << std::setw( 2 ) << d << "T" << std::setw( 2 ) << ( rem / 3600 ) << ":" << std::setw( 2 )
        << ( ( rem % 3600 ) / 60 ) << ":" << std::setw( 2 ) << ( rem % 60 ) << "Z";
    return out.str();
}

/// Publish-side file-name sanitizer: everything outside [A-Za-z0-9._-]
/// collapses to '_', and any '..' run collapses to '_' — the sanitizer
/// output can never traverse or even LOOK like a traversal in a generated
/// href (defense in depth: there are no separators left, but consumers
/// and reviewers grep for '..').
std::string sanitizedFileName( std::string name )
{
    for ( char &c : name )
    {
        const bool safe = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
                          ( c >= '0' && c <= '9' ) || c == '.' || c == '_' || c == '-';
        if ( !safe )
            c = '_';
    }
    size_t dots = std::string::npos;
    while ( ( dots = name.find( ".." ) ) != std::string::npos )
        name.replace( dots, 2, "_" );
    if ( name.empty() )
        name = "asset";
    return name;
}

} // namespace

std::optional<Json::Value> parseStacPublishManifest( const std::string &jsonText )
{
    Json::Value root;
    if ( !sicnu::jsonio::parseBounded( jsonText, root, nullptr, 128, 8 * 1024 * 1024 ) ||
         !root.isObject() )
        return std::nullopt;
    if ( !root["schema"].isString() || root["schema"].asString() != kStacPublishSchema )
        return std::nullopt;
    return root;
}

StacPublishResult publishRunAsStac( const std::vector<StacPublishAsset> &assets,
                                    const std::string &destDir,
                                    const StacPublishOptions &options )
{
    StacPublishResult result;

    // Budget first (metadata-only — nothing exists yet).
    if ( assets.size() > static_cast<size_t>( kMaxStacPublishItems ) )
    {
        result.errorCode = "budget";
        result.error = "publish of " + std::to_string( assets.size() ) + " assets exceeds the "
                       + std::to_string( kMaxStacPublishItems ) + "-item ceiling";
        return result;
    }
    if ( destDir.empty() )
    {
        result.errorCode = "destination";
        result.error = "destination directory is empty";
        return result;
    }
    const fs::path dest = portable::pathFromUtf8( destDir );
    if ( fs::exists( fs::symlink_status( dest ) ) )
    {
        result.errorCode = "destination";
        result.error = "destination already exists: " + destDir;
        return result;
    }
    const fs::path parent = dest.parent_path();
    if ( parent.empty() || !fs::is_directory( parent ) )
    {
        result.errorCode = "destination";
        result.error = "destination parent is not a directory: " + portable::pathToUtf8( parent );
        return result;
    }

    const fs::path staging = parent /
        ( "." + portable::pathToUtf8( dest.filename() ) + ".stac-publish-" +
          std::to_string( options.generatedAtMs ) );
    std::error_code ec;
    fs::create_directory( staging, ec );
    if ( ec )
    {
        result.errorCode = "io";
        result.error = "cannot create staging directory " + portable::pathToUtf8( staging ) + ": " +
                       ec.message();
        return result;
    }
    fs::create_directory( staging / "items", ec );
    fs::create_directory( staging / "assets", ec );

    const std::string executionId = assets.empty() ? std::string() : assets.front().executionId;
    const std::string catalogId = sanitizedFileName( executionId.empty() ? "catalog" : executionId );

    Json::Value catalog( Json::objectValue );
    catalog["id"] = catalogId;
    catalog["type"] = "Catalog";
    catalog["stac_version"] = "1.0.0";
    catalog["description"] = "exp-rs generated outputs of execution " + executionId;
    Json::Value links( Json::arrayValue );

    std::set<std::string> usedNames;

    for ( const StacPublishAsset &asset : assets )
    {
        StacPublishEntry entry;
        entry.assetId = asset.assetId;

        // v1 scope: raster assets only (DECISIONS D-3-3) — everything else
        // is skipped with a typed reason, the publish continues.
        if ( asset.kind != "raster" )
        {
            entry.status = "skipped";
            entry.reason = "not a raster asset (v1 publishes rasters only)";
            result.entries.push_back( entry );
            continue;
        }

        // WP A contract mirrored from export: a record resolved through the
        // archive overlay points into the ledger's cold dir — serve it only
        // when the cold batch manifest still proves the bytes (size +
        // sha256). "skipped" (not silent) — the publish never ships
        // unverified bytes, but the run continues.
        if ( asset.fromArchive && options.archiveLedger )
        {
            ArchiveColdCopyVerifier verifier;
            {
                std::lock_guard<std::mutex> lock( archiveVerifierMutex() );
                verifier = archiveVerifierSlot();
            }
            std::string verifyErr;
            if ( !verifier )
            {
                entry.status = "skipped";
                entry.reason = "archived source verification unavailable (no verifier registered)";
                result.entries.push_back( entry );
                continue;
            }
            if ( !verifier( *options.archiveLedger, asset.executionId, asset.assetId, verifyErr ) )
            {
                entry.status = "skipped";
                entry.reason = verifyErr.empty()
                    ? "archived source failed verification"
                    : verifyErr;
                result.entries.push_back( entry );
                continue;
            }
        }

        // Metadata in one read-only open; unreadable sources are typed
        // skips, never silent omissions.
        sicnu::geo::RasterMetadata metadata;
        try
        {
            metadata = sicnu::geo::RasterReader::open( portable::pathFromUtf8( asset.path ) ).metadata();
        }
        catch ( const std::exception &e )
        {
            entry.status = "skipped";
            entry.reason = std::string( "unreadable source: " ) + e.what();
            result.entries.push_back( entry );
            continue;
        }

        // A footprint must be stated honestly: without a CRS an extent
        // would be written verbatim as WGS84 degrees (garbage lon/lat, the
        // exact failure the #2162 policy forbids), and without a
        // geotransform there is no bbox at all (STAC would need an explicit
        // null). Both are typed skips — the publish never invents
        // geography (GOAL phase-4 autonomy default 2 discipline).
        if ( !metadata.crs.valid )
        {
            entry.status = "skipped";
            entry.reason = "source has no CRS — its footprint cannot be stated in WGS84";
            result.entries.push_back( entry );
            continue;
        }
        if ( !metadata.hasExtent )
        {
            entry.status = "skipped";
            entry.reason = "source has no geotransform — no usable footprint";
            result.entries.push_back( entry );
            continue;
        }

        // STAC mandates datetime: metadata acquisition time first, the
        // run's completion time as the disclosed fallback, neither → skip.
        std::string datetimeSource = "metadata";
        if ( metadata.acquisitionTime.empty() )
        {
            const std::string fallback = iso8601FromEpochMs( asset.completedAtMs );
            if ( fallback.empty() )
            {
                entry.status = "skipped";
                entry.reason = "no datetime available (metadata carries none, run has no completion time)";
                result.entries.push_back( entry );
                continue;
            }
            metadata.acquisitionTime = fallback;
            datetimeSource = "completedAt";
        }

        // Deliverable names are reserved BEFORE any copy: the asset file
        // name and the Item document name both draw from the same
        // sanitized-name space, so a collision skips typed instead of one
        // Item silently overwriting another.
        std::string fileName = sanitizedFileName(
            asset.displayName.empty()
                ? portable::pathToUtf8( portable::pathFromUtf8( asset.path ).filename() )
                : asset.displayName );
        if ( !usedNames.insert( fileName ).second )
        {
            // Name taken: retry ONCE with the assetId prefix (mirrors
            // exportFileNameFor's disambiguation), then skip typed.
            fileName = sanitizedFileName( asset.assetId + "-" + fileName );
            if ( !usedNames.insert( fileName ).second )
            {
                entry.status = "skipped";
                entry.reason = "asset file name collision";
                result.entries.push_back( entry );
                continue;
            }
        }
        const std::string itemFileName = sanitizedFileName( asset.assetId ) + ".json";
        if ( !usedNames.insert( itemFileName ).second )
        {
            entry.status = "skipped";
            entry.reason = "item document name collision";
            result.entries.push_back( entry );
            continue;
        }

        const fs::path assetTarget = staging / "assets" / portable::pathFromUtf8( fileName );
        fs::copy_file( portable::pathFromUtf8( asset.path ), assetTarget,
                       fs::copy_options::overwrite_existing, ec );
        if ( ec )
        {
            usedNames.erase( fileName );
            usedNames.erase( itemFileName );
            entry.status = "skipped";
            entry.reason = "asset copy failed: " + ec.message();
            result.entries.push_back( entry );
            continue;
        }

        // Item via the EXISTING mapper (bbox/geometry from the geotransform,
        // datetime/properties from canonical metadata). The mapper throws
        // typed on structural problems. The asset href resolves RELATIVE TO
        // THE ITEM DOCUMENT (items/<id>.json), so it must climb one level:
        // ../assets/<file> — "./assets/…" would point at items/assets/.
        // A failure here (and at the item write below) must not leave an
        // unreferenced asset file behind in the published tree.
        Json::Value item;
        try
        {
            item = canonicalToStacItem( metadata, "../assets/" + fileName, asset.assetId );
        }
        catch ( const std::exception &e )
        {
            std::error_code ignored;
            fs::remove( assetTarget, ignored );
            usedNames.erase( fileName );
            usedNames.erase( itemFileName );
            entry.status = "skipped";
            entry.reason = std::string( "item build failed: " ) + e.what();
            result.entries.push_back( entry );
            continue;
        }

        // COG verdict rides the Item's data asset property ("sicnu:cog").
        const sicnu::geo::CogValidationReport report =
            sicnu::geo::validateCog( portable::pathToUtf8( assetTarget ) );
        Json::Value &dataAsset = item["assets"]["data"];
        if ( !dataAsset.isObject() )
        {
            // First asset object (the mapper names it "data"; fall back to
            // the first member when the shape differs).
            if ( item["assets"].isObject() && !item["assets"].empty() )
            {
                dataAsset = *item["assets"].begin();
                dataAsset["sicnu:cog"] = report.toJson();
            }
        }
        else
        {
            dataAsset["sicnu:cog"] = report.toJson();
        }

        // STAC requires the links member on every Item — inject the static
        // catalog relations the mapper cannot know (parent/root climb one
        // level out of items/; self names this document). BEFORE the write:
        // the document on disk must carry them.
        Json::Value itemLinks( Json::arrayValue );
        Json::Value parentLink( Json::objectValue );
        parentLink["rel"] = "parent";
        parentLink["href"] = "../catalog.json";
        itemLinks.append( parentLink );
        Json::Value rootLink( Json::objectValue );
        rootLink["rel"] = "root";
        rootLink["href"] = "../catalog.json";
        itemLinks.append( rootLink );
        Json::Value selfLink( Json::objectValue );
        selfLink["rel"] = "self";
        selfLink["href"] = itemFileName;
        itemLinks.append( selfLink );
        item["links"] = itemLinks;

        std::ofstream itemOut( staging / "items" / portable::pathFromUtf8( itemFileName ),
                               std::ios::binary | std::ios::trunc );
        if ( !itemOut )
        {
            std::error_code ignored;
            fs::remove( assetTarget, ignored );
            usedNames.erase( fileName );
            usedNames.erase( itemFileName );
            entry.status = "skipped";
            entry.reason = "cannot write the item document";
            result.entries.push_back( entry );
            continue;
        }
        itemOut << Json::writeString( Json::StreamWriterBuilder(), item );
        itemOut.flush();
        if ( !itemOut )
        {
            std::error_code ignored;
            fs::remove( assetTarget, ignored );
            usedNames.erase( fileName );
            usedNames.erase( itemFileName );
            entry.status = "skipped";
            entry.reason = "item document write failed";
            result.entries.push_back( entry );
            continue;
        }

        entry.status = "published";
        entry.itemId = asset.assetId;
        entry.itemHref = "items/" + itemFileName;
        entry.assetHref = "assets/" + fileName;
        entry.sha256 = sha256HexFileLocal( assetTarget );
        // EN-19-F01: an unreadable staged asset must not publish with an
        // empty digest — the manifest would silently lose its integrity
        // evidence while the publish still reports success. Skip the entry
        // (and clean the staged tree) the same way a failed item write does.
        if ( entry.sha256.empty() )
        {
            std::error_code ignored;
            fs::remove( assetTarget, ignored );
            usedNames.erase( fileName );
            usedNames.erase( itemFileName );
            entry.status = "skipped";
            entry.reason = "cannot hash the staged asset";
            result.entries.push_back( entry );
            continue;
        }
        entry.datetimeSource = datetimeSource;
        entry.cogValidated = report.isCog;
        result.published++;
        result.totalBytes += static_cast<long long>( fs::file_size( assetTarget, ec ) );

        Json::Value link( Json::objectValue );
        link["rel"] = "item";
        link["href"] = "./" + entry.itemHref;
        links.append( link );
        result.entries.push_back( entry );
    }

    if ( result.published == 0 )
    {
        // Nothing publishable: clean the staging tree, report typed.
        fs::remove_all( staging, ec );
        result.errorCode = "io";
        result.error = "no publishable raster assets in the selection";
        return result;
    }

    // Catalog links (root/self first, then one per item).
    Json::Value self( Json::objectValue );
    self["rel"] = "self";
    self["href"] = "./catalog.json";
    links.append( self );
    Json::Value root( Json::objectValue );
    root["rel"] = "root";
    root["href"] = "./catalog.json";
    links.append( root );
    catalog["links"] = links;
    {
        std::ofstream catalogOut( staging / "catalog.json", std::ios::binary | std::ios::trunc );
        if ( !catalogOut )
        {
            fs::remove_all( staging, ec );
            result.errorCode = "io";
            result.error = "cannot write catalog.json";
            return result;
        }
        catalogOut << Json::writeString( Json::StreamWriterBuilder(), catalog );
        catalogOut.flush();
        if ( !catalogOut )
        {
            fs::remove_all( staging, ec );
            result.errorCode = "io";
            result.error = "catalog.json write failed";
            return result;
        }
    }
    result.catalogHref = "catalog.json";

    // Atomic publish: one rename, or everything is cleaned up.
    fs::rename( staging, dest, ec );
    if ( ec )
    {
        std::error_code existsEc;
        if ( fs::exists( dest, existsEc ) )
        {
            fs::remove_all( staging, ec );
            result.errorCode = "destination";
            result.error = "destination appeared concurrently: " + destDir;
            return result;
        }
        ec.clear();
        fs::rename( staging, dest, ec );
        if ( ec )
        {
            fs::remove_all( staging, ec );
            result.errorCode = "io";
            result.error = "publish rename failed: " + ec.message();
            return result;
        }
    }

    // Publish manifest (sicnu.stac-publish/1) written INSIDE the published
    // dir? No — beside it (the dir is the deliverable itself; the manifest
    // records the publish without living inside the catalog).
    Json::Value manifest( Json::objectValue );
    manifest["schema"] = kStacPublishSchema;
    manifest["destination"] = destDir;
    manifest["generatedAtMs"] = static_cast<Json::Int64>( options.generatedAtMs );
    manifest["catalog"] = result.catalogHref;
    Json::Value itemEntries( Json::arrayValue );
    for ( const StacPublishEntry &entry : result.entries )
    {
        Json::Value row( Json::objectValue );
        row["assetId"] = entry.assetId;
        row["status"] = entry.status;
        if ( !entry.reason.empty() )
            row["reason"] = entry.reason;
        if ( entry.status == "published" )
        {
            row["itemId"] = entry.itemId;
            row["item"] = entry.itemHref;
            row["asset"] = entry.assetHref;
            row["sha256"] = entry.sha256;
            row["datetimeSource"] = entry.datetimeSource;
            row["cogValidated"] = entry.cogValidated;
        }
        itemEntries.append( row );
    }
    manifest["items"] = itemEntries;
    Json::Value summary( Json::objectValue );
    summary["total"] = static_cast<Json::Int>( result.entries.size() );
    summary["published"] = result.published;
    summary["skipped"] = static_cast<Json::Int>( result.entries.size() - result.published );
    summary["bytes"] = static_cast<Json::Int64>( result.totalBytes );
    manifest["summary"] = summary;
    const std::string manifestText = Json::writeString( Json::StreamWriterBuilder(), manifest );
    const std::string manifestAbs = destDir + ".stac-publish.json";
    {
        std::ofstream out( portable::pathFromUtf8( manifestAbs ), std::ios::binary | std::ios::trunc );
        if ( !out || !( out << manifestText ).flush() )
        {
            result.ok = true; // the catalog itself is published and intact
            result.error = "publish manifest could not be written: " + manifestAbs;
            return result;
        }
    }
    result.manifestPath = manifestAbs;
    result.ok = true;
    return result;
}

void registerStacArchiveColdCopyVerifier( ArchiveColdCopyVerifier verifier )
{
    std::lock_guard<std::mutex> lock( archiveVerifierMutex() );
    archiveVerifierSlot() = std::move( verifier );
}

} // namespace sicnu::geo
