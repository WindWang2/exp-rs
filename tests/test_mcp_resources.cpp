// test_mcp_resources.cpp — Outputs management track (GOAL 05 / WP-B):
// exp-rs://outputs URI parsing, resources/list pagination, bounded blob
// reads, large-file manifests and typed out-of-scope/missing refusals.
#include <catch2/catch_test_macros.hpp>

#include "agent/mcp_resources.h"
#include "processing/framework/output_catalog.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <filesystem>
#include <system_error>

#include <sys/stat.h>

namespace
{

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         long long completedAtMs,
                                         const std::string &path = std::string() )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = path;
    record.displayName = assetId;
    record.kind = "raster";
    record.format = "GTiff";
    record.state = sicnu::outputs::OutputState::Committed;
    record.completedAtMs = completedAtMs;
    return record;
}

std::filesystem::path makeTempDir()
{
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto base = std::filesystem::temp_directory_path() /
                      ( "exp-rs-mcp-resources-" + std::to_string( tick ) );
    std::filesystem::remove_all( base );
    std::filesystem::create_directories( base );
    return base;
}

void writeFile( const std::filesystem::path &path, const std::string &content )
{
    QFile::remove( QString::fromStdString( path.string() ) );
    QFile file( QString::fromStdString( path.string() ) );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    REQUIRE( file.write( content.data(), static_cast<qint64>( content.size() ) ) ==
             static_cast<qint64>( content.size() ) );
}

} // namespace

TEST_CASE( "output resource URIs parse strictly", "[agent][mcp_resources]" )
{
    const auto ok = sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/task-1/aaaa" );
    REQUIRE( ok.valid );
    REQUIRE( !ok.recent );
    REQUIRE( ok.executionId == "task-1" );
    REQUIRE( ok.assetId == "aaaa" );

    const auto recent = sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/recent" );
    REQUIRE( recent.valid );
    REQUIRE( recent.recent );

    // Out of scope / malformed → invalid with a reason (MCP -32602 path).
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "file:///etc/passwd" ).valid );
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/onlyone" ).valid );
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/" ).valid );
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/a/b/c" ).valid );
    // The engine jobId form is not an Execution Id.
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/task-1-abcd1234/aaaa" ).valid );
    REQUIRE( !sicnu::agent::parseOutputResourceUri( "exp-rs://outputs/notanexecution/aaaa" ).valid );
}

TEST_CASE( "resources/list pages with stable ordering and a cursor", "[agent][mcp_resources]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    for ( int i = 0; i < 130; ++i )
        records.push_back( makeRecord( "task-1", "asset-" + std::to_string( i ), 1000 + i ) );

    // A limit above the cap clamps to 100; cursor continues.
    const auto page1 = sicnu::agent::listOutputResources( records, 10000, 0 );
    REQUIRE( page1.resources.size() == 100 );
    REQUIRE( page1.nextCursor == 100 );
    REQUIRE( page1.resources.front().uri == "exp-rs://outputs/task-1/asset-129" );
    REQUIRE( page1.resources.front().mimeType == "image/tiff" );

    const auto page2 = sicnu::agent::listOutputResources( records, 100, page1.nextCursor );
    REQUIRE( page2.resources.size() == 30 );
    REQUIRE( page2.nextCursor == 0 );
    REQUIRE( page2.resources.back().uri == "exp-rs://outputs/task-1/asset-0" );

    // Out-of-range cursor yields an empty last page.
    const auto page3 = sicnu::agent::listOutputResources( records, 100, 500 );
    REQUIRE( page3.resources.empty() );
    REQUIRE( page3.nextCursor == 0 );

    // URI templates advertise both forms.
    const auto templates = sicnu::agent::outputResourceTemplates();
    REQUIRE( templates.isArray() );
    REQUIRE( templates.size() == 2 );
    REQUIRE( templates[0]["uriTemplate"].asString() == "exp-rs://outputs/{executionId}/{assetId}" );
    REQUIRE( templates[1]["uriTemplate"].asString() == "exp-rs://outputs/recent" );
}

TEST_CASE( "resources/read returns a base64 blob with sha256 for small files",
           "[agent][mcp_resources]" )
{
    const auto dir = makeTempDir();
    const std::string content = "tile-bytes-0123456789";
    writeFile( dir / "a.tif", content );

    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-1", "aaaa", 1000, ( dir / "a.tif" ).string() ) );

    const auto read =
        sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-1/aaaa" );
    REQUIRE( read.ok );
    REQUIRE( read.blob );
    REQUIRE( !read.asManifest );
    // Digest cross-checked against Qt's independent implementation.
    const QByteArray raw( content.data(), static_cast<qsizetype>( content.size() ) );
    const QString qtSha = QString::fromLatin1(
        QCryptographicHash::hash( raw, QCryptographicHash::Sha256 ).toHex() );
    REQUIRE( read.sha256 == qtSha.toStdString() );
    // Blob decodes back to the exact bytes (base64 round trip on Qt's side).
    const QByteArray decoded = QByteArray::fromBase64(
        QByteArray( QString::fromStdString( read.blobBase64 ).toUtf8() ) );
    REQUIRE( decoded.size() == raw.size() );
    REQUIRE( std::equal( decoded.cbegin(), decoded.cend(), raw.cbegin() ) );

    std::filesystem::remove_all( dir );
}

TEST_CASE( "resources/read answers large files with a manifest and read hint",
           "[agent][mcp_resources]" )
{
    const auto dir = makeTempDir();
    // > 8 MiB file: repeating a 1 KiB block 9,000 times ≈ 9 MiB.
    const std::string block( 1024, 'x' );
    std::string content;
    content.reserve( 1024 * 9000 );
    for ( int i = 0; i < 9000; ++i )
        content += block;
    writeFile( dir / "big.tif", content );

    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-2", "bbbb", 2000, ( dir / "big.tif" ).string() ) );

    const auto read =
        sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-2/bbbb" );
    REQUIRE( read.ok );
    REQUIRE( !read.blob );
    REQUIRE( read.asManifest );
    REQUIRE( read.manifestJson["schema"].asString() == "sicnu.resource-manifest/1" );
    REQUIRE( read.manifestJson["sizeBytes"].asInt64() == static_cast<Json::Int64>( content.size() ) );
    REQUIRE( !read.readHint.empty() );
    // The digest cross-checks against the Qt implementation over the same bytes.
    const QByteArray raw( content.data(), static_cast<qsizetype>( content.size() ) );
    REQUIRE( read.sha256 == QString::fromLatin1(
                                QCryptographicHash::hash( raw, QCryptographicHash::Sha256 ).toHex() )
                                .toStdString() );

    std::filesystem::remove_all( dir );
}

TEST_CASE( "resources/read refuses out-of-scope URIs and missing files with typed codes",
           "[agent][mcp_resources]" )
{
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-1", "aaaa", 1000, "/nonexistent/path.tif" ) );

    const auto malformed = sicnu::agent::readOutputResource( records, "exp-rs://elsewhere/x" );
    REQUIRE( !malformed.ok );
    REQUIRE( malformed.errorCode == -32602 );

    const auto unknownRecord = sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-1/zzzz" );
    REQUIRE( !unknownRecord.ok );
    REQUIRE( unknownRecord.errorCode == -32602 );

    const auto missing = sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-1/aaaa" );
    REQUIRE( !missing.ok );
    REQUIRE( missing.errorCode == -32001 );

    // The virtual recent collection answers -32001 when nothing exists.
    const auto recentEmpty = sicnu::agent::readOutputResource( {}, "exp-rs://outputs/recent" );
    REQUIRE( !recentEmpty.ok );
    REQUIRE( recentEmpty.errorCode == -32001 );
}

#ifndef _WIN32 // mkfifo and the FIFO refusal path are POSIX-only.
TEST_CASE( "resources/read refuses a non-regular file at a governed path",
           "[agent][mcp_resources][fifo]" )
{
    const auto dir = makeTempDir();
    // A FIFO at a governed path (reachable via asset:relink with a
    // workspace-writable path) must answer "missing" — never hang the open
    // or yield a bogus size that turns into a length_error.
    const auto fifo = dir / "pipe.tif";
    REQUIRE( ::mkfifo( fifo.c_str(), 0644 ) == 0 );

    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-3", "cccc", 3000, fifo.string() ) );

    const auto read = sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-3/cccc" );
    REQUIRE( !read.ok );
    REQUIRE( read.errorCode == -32001 );
    REQUIRE( read.errorMessage.find( "not a regular file" ) != std::string::npos );

    std::filesystem::remove_all( dir );
}
#endif // !_WIN32

TEST_CASE( "resources/read does not follow a symlink to a file outside the catalog directory",
           "[agent][mcp_resources][symlink]" )
{
    const auto scratch = makeTempDir();
    const auto catalogDir = scratch / "catalog";
    const auto outsideDir = scratch / "outside";
    std::filesystem::create_directories( catalogDir );
    std::filesystem::create_directories( outsideDir );

    const std::string outsideBytes = "outside-workspace-secret-bytes-do-not-leak";
    const auto outsideFile = outsideDir / "secret.tif";
    writeFile( outsideFile, outsideBytes );

    const auto link = catalogDir / "linked.tif";
    std::error_code linkEc;
    std::filesystem::create_symlink( outsideFile, link, linkEc );
    if ( linkEc || !std::filesystem::is_symlink( link ) )
    {
        std::filesystem::remove_all( scratch );
        SKIP( "symlinks unavailable on this filesystem" );
    }
    // The target is a regular file, so the following status APIs would accept
    // the catalog path. The read must still refuse it and not return the bytes.
    REQUIRE( std::filesystem::is_regular_file( link ) );

    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-4", "dddd", 4000, link.string() ) );

    const auto read = sicnu::agent::readOutputResource( records, "exp-rs://outputs/task-4/dddd" );
    REQUIRE( !read.ok );
    REQUIRE( read.errorCode == -32001 );
    REQUIRE( read.errorMessage.find( "not a regular file" ) != std::string::npos );
    REQUIRE( !read.blob );
    REQUIRE( !read.asManifest );
    REQUIRE( read.blobBase64.find( outsideBytes ) == std::string::npos );
    const QByteArray outsideRaw( outsideBytes.data(), static_cast<qsizetype>( outsideBytes.size() ) );
    const std::string outsideB64 = QString::fromLatin1( outsideRaw.toBase64() ).toStdString();
    REQUIRE( read.blobBase64.find( outsideB64 ) == std::string::npos );
    const std::string outsideSha = QString::fromLatin1(
                                       QCryptographicHash::hash( outsideRaw, QCryptographicHash::Sha256 ).toHex() )
                                       .toStdString();
    REQUIRE( read.sha256 != outsideSha );
    REQUIRE( read.sha256.empty() );

    std::filesystem::remove_all( scratch );
}
