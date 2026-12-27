// test_export_archive.cpp — ExportArchive orchestration (GOAL 04 / WP-B):
// export directory ↔ password-protected vault, with the restored tree
// re-verified against its sicnu.output-manifest/1 chain via output_export's
// verifyExportedTree (public API; output_export itself untouched).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "platform/portable.h"
#include "processing/framework/export_archive.h"
#include "processing/framework/output_crypto.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "support/sicnu_test_portability.h"

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

struct TempTree
{
    fs::path root;

    explicit TempTree( const std::string &tag )
        : root( fs::temp_directory_path() /
                ( "sicnu-archive-test-" + tag + "-" + std::to_string( sicnu_test::pid() ) + "-" +
                  std::to_string( s_seq++ ) ) )
    {
        fs::create_directories( root );
    }
    ~TempTree() { fs::remove_all( root, ec ); }
    TempTree( const TempTree & ) = delete;
    TempTree &operator=( const TempTree & ) = delete;

    static void writeFile( const fs::path &path, const std::string &content )
    {
        fs::create_directories( path.parent_path() );
        std::ofstream out( path, std::ios::binary | std::ios::trunc );
        REQUIRE( static_cast<bool>( out ) );
        out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
        REQUIRE( static_cast<bool>( out ) );
    }

    static std::string readFile( const fs::path &path )
    {
        std::ifstream in( path, std::ios::binary );
        REQUIRE( static_cast<bool>( in ) );
        return std::string( std::istreambuf_iterator<char>( in ), std::istreambuf_iterator<char>() );
    }

private:
    inline static int s_seq = 0;
    std::error_code ec;
};

/// Writes a sicnu.output-manifest/1 manifest whose entries match @p files
/// (bare filenames, honest sha256 digests) — exactly what
/// ExportArchive::unpackDirectory re-verifies via verifyExportedTree.
void writeManifest( const fs::path &dir, const std::vector<std::string> &files )
{
    std::string entries;
    for ( size_t i = 0; i < files.size(); ++i )
    {
        if ( i > 0 )
            entries += ",";
        const fs::path filePath = dir / sicnu::portable::pathFromUtf8( files[i] );
        uint8_t digest[32];
        REQUIRE( sha256FileBytes( sicnu::portable::pathToUtf8( filePath ), digest ) );
        static const char *digits = "0123456789abcdef";
        std::string hex;
        for ( size_t b = 0; b < 32; ++b )
        {
            hex += digits[digest[b] >> 4];
            hex += digits[digest[b] & 0x0F];
        }
        entries += "{\"assetId\":\"asset-" + std::to_string( i ) + "\",";
        entries += "\"executionId\":\"task-1\",";
        entries += "\"file\":\"" + files[i] + "\",";
        entries += "\"sourcePath\":\"/data/" + files[i] + "\",";
        entries += "\"bytes\":" + std::to_string( fs::file_size( filePath ) ) + ",";
        entries += "\"sha256\":\"" + hex + "\",";
        entries += "\"status\":\"ok\"}";
    }
    const std::string json = "{\"schema\":\"sicnu.output-manifest/1\","
                             "\"destination\":\"" + dir.filename().string() + "\","
                             "\"entries\":[" + entries + "]}";
    TempTree::writeFile( dir / "manifest.json", json );
}

} // namespace

TEST_CASE( "pack → unpack reconnects the manifest chain (verdict ok)",
           "[export_archive]" )
{
    TempTree tree( "manifest-ok" );
    const fs::path srcDir = tree.root / "export";
    TempTree::writeFile( srcDir / "manifest.json", "" ); // replaced below with real content
    TempTree::writeFile( srcDir / "result.tif", "fake-tiff-payload" );
    TempTree::writeFile( srcDir / "extra.csv", "a,b\n1,2\n" );
    writeManifest( srcDir, { "result.tif", "extra.csv" } );

    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    const std::string password = "archive-check";

    ExportArchiveResult packed = ExportArchive::packDirectory( srcDir.string(), vaultPath, password );
    REQUIRE( packed.ok );
    REQUIRE( packed.entryCount == 3 );
    REQUIRE( packed.totalBytes > 0 );

    const std::string destDir = ( tree.root / "restored" ).string();
    ExportArchiveResult unpacked = ExportArchive::unpackDirectory( vaultPath, destDir, password );
    INFO( "unpack: " << unpacked.message );
    REQUIRE( unpacked.ok );
    REQUIRE( unpacked.entryCount == 3 );
    REQUIRE( unpacked.manifestChecked );
    REQUIRE( unpacked.manifestVerdict == "ok" );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "result.tif" ) ==
             TempTree::readFile( srcDir / "result.tif" ) );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "extra.csv" ) ==
             TempTree::readFile( srcDir / "extra.csv" ) );
}

TEST_CASE( "unicode file and destination names keep manifest verification intact",
           "[export_archive][unicode]" )
{
    // Hex escapes keep the test independent of the compiler's source/execution
    // charset: the public std::string path contract is UTF-8 bytes.
    const std::string unicodeFile = "r\xC3\xA9sult-\xE6\x96\x87\xE4\xBB\xB6.tif";
    const std::string unicodeDestLeaf = "restored-\xE6\x96\x87\xE4\xBB\xB6";

    TempTree tree( "unicode" );
    const fs::path srcDir = tree.root / "export";
    const fs::path unicodeFilePath = sicnu::portable::pathFromUtf8( unicodeFile );
    TempTree::writeFile( srcDir / unicodeFilePath, "unicode-payload" );
    writeManifest( srcDir, { unicodeFile } );

    const std::string vaultPath = sicnu::portable::pathToUtf8( tree.root / "export.vault" );
    REQUIRE( ExportArchive::packDirectory( sicnu::portable::pathToUtf8( srcDir ), vaultPath, "pw" ).ok );

    // ASCII destination + non-ASCII manifest entry: verification must resolve
    // the entry as UTF-8, not through the Windows ANSI code page.
    const std::string asciiDestDir = sicnu::portable::pathToUtf8( tree.root / "restored" );
    ExportArchiveResult asciiUnpacked = ExportArchive::unpackDirectory( vaultPath, asciiDestDir, "pw" );
    INFO( "ascii unpack verdict: " << asciiUnpacked.manifestVerdict );
    REQUIRE( asciiUnpacked.ok );
    REQUIRE( asciiUnpacked.manifestChecked );
    REQUIRE( asciiUnpacked.manifestVerdict == "ok" );

    // Non-ASCII destination: the manifest probe itself must use the same UTF-8
    // path boundary as unpackVault's destination creation.
    const fs::path unicodeDest =
        tree.root / sicnu::portable::pathFromUtf8( unicodeDestLeaf );
    const std::string unicodeDestDir = sicnu::portable::pathToUtf8( unicodeDest );
    ExportArchiveResult unicodeUnpacked = ExportArchive::unpackDirectory( vaultPath, unicodeDestDir, "pw" );
    INFO( "unicode unpack verdict: " << unicodeUnpacked.manifestVerdict );
    REQUIRE( unicodeUnpacked.ok );
    REQUIRE( unicodeUnpacked.manifestChecked );
    REQUIRE( unicodeUnpacked.manifestVerdict == "ok" );
    REQUIRE( TempTree::readFile( unicodeDest / unicodeFilePath ) == "unicode-payload" );
}

TEST_CASE( "unpack reports a failing manifest chain without failing the vault",
           "[export_archive]" )
{
    TempTree tree( "manifest-bad" );
    const fs::path srcDir = tree.root / "export";
    TempTree::writeFile( srcDir / "result.tif", "payload" );
    writeManifest( srcDir, { "result.tif" } );
    // corrupt the manifest's digest AFTER the manifest was written — the
    // vault honestly stores what was packed; the restored chain must report
    // the inconsistency instead of hiding it.
    {
        std::string manifest = TempTree::readFile( srcDir / "manifest.json" );
        const auto pos = manifest.find( "\"sha256\":\"" );
        REQUIRE( pos != std::string::npos );
        manifest[pos + 10] = manifest[pos + 10] == '0' ? '1' : '0';
        TempTree::writeFile( srcDir / "manifest.json", manifest );
    }

    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    REQUIRE( ExportArchive::packDirectory( srcDir.string(), vaultPath, "pw" ).ok );

    const std::string destDir = ( tree.root / "restored" ).string();
    ExportArchiveResult unpacked = ExportArchive::unpackDirectory( vaultPath, destDir, "pw" );
    REQUIRE( unpacked.ok ); // the vault delivered exactly what it promised
    REQUIRE( unpacked.manifestChecked );
    REQUIRE( unpacked.manifestVerdict != "ok" );
    REQUIRE_THAT( unpacked.manifestVerdict, ContainsSubstring( "result.tif" ) );
}

TEST_CASE( "verify and list pass through typed outcomes and totals",
           "[export_archive]" )
{
    TempTree tree( "verify" );
    const fs::path srcDir = tree.root / "export";
    TempTree::writeFile( srcDir / "a.bin", std::string( 2048, 'z' ) );
    const std::string vaultPath = ( tree.root / "export.vault" ).string();
    const std::string password = "pw";

    ExportArchiveResult packed = ExportArchive::packDirectory( srcDir.string(), vaultPath, password );
    REQUIRE( packed.ok );
    REQUIRE( packed.entryCount == 1 );
    REQUIRE( packed.totalBytes == 2048 );

    ExportArchiveResult verified = ExportArchive::verifyVault( vaultPath, password );
    REQUIRE( verified.ok );
    REQUIRE( verified.entryCount == 1 );
    REQUIRE( verified.totalBytes == 2048 );

    ExportArchiveResult wrong = ExportArchive::verifyVault( vaultPath, "wrong" );
    REQUIRE_FALSE( wrong.ok );
    REQUIRE( wrong.error == VaultError::AuthFailed );

    VaultHeader header;
    VaultResult listed = ExportArchive::listVault( vaultPath, &header );
    REQUIRE( listed.ok );
    REQUIRE( header.files.size() == 1 );
    REQUIRE( header.files.front().name == "a.bin" );
    REQUIRE( header.files.front().size == 2048 );
}

TEST_CASE( "packing a directory without a manifest works (manifestChecked stays false)",
           "[export_archive]" )
{
    TempTree tree( "no-manifest" );
    const fs::path srcDir = tree.root / "plain";
    TempTree::writeFile( srcDir / "loose.txt", "not an export tree" );
    const std::string vaultPath = ( tree.root / "plain.vault" ).string();

    REQUIRE( ExportArchive::packDirectory( srcDir.string(), vaultPath, "pw" ).ok );
    const std::string destDir = ( tree.root / "restored" ).string();
    ExportArchiveResult unpacked = ExportArchive::unpackDirectory( vaultPath, destDir, "pw" );
    REQUIRE( unpacked.ok );
    REQUIRE_FALSE( unpacked.manifestChecked );
    REQUIRE( unpacked.manifestVerdict.empty() );
    REQUIRE( TempTree::readFile( fs::path( destDir ) / "loose.txt" ) == "not an export tree" );
}
