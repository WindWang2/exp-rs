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

TEST_CASE( "X-EN-04-F19 + EN-05-F06: the feature-cube sidecar write is the "
           "atomic stage-and-commit primitive (source contract)",
           "[c1_w3][feature_cube]" )
{
    // The sidecar gates raster-contract usability, so an interrupted
    // overwrite must keep the OLD sidecar (both list items name this site;
    // Windows truncation is not drivable on this host — the pin is the
    // source contract: QSaveFile stage + cancelWriting on short write).
    const std::string text = sourceOf( "src/processing/features/feature_cube.cpp" );
    CHECK_THAT( text, ContainsSubstring( "Atomic write (X-EN-04-F19)" ) );
    CHECK_THAT( text, ContainsSubstring( "QSaveFile f( sidecarPath )" ) );
    CHECK_THAT( text, ContainsSubstring( "f.cancelWriting()" ) );
    CHECK_THAT( text, ContainsSubstring( "return f.commit()" ) );
}

TEST_CASE( "X-EN-04-F21: the MNF transform artifact write is atomic and keeps "
           "the previous artifact on failure (source contract)",
           "[c1_w3][rs_mnf]" )
{
    const std::string text = sourceOf( "src/operators/rs/rs_mnf_operator.cpp" );
    CHECK_THAT( text, ContainsSubstring( "Atomic artifact write (X-EN-04-F21)" ) );
    CHECK_THAT( text, ContainsSubstring( "QSaveFile artifactFile" ) );
    CHECK_THAT( text, ContainsSubstring( "artifactFile.cancelWriting()" ) );
    CHECK_THAT( text, ContainsSubstring( "artifactFile.commit()" ) );
}

TEST_CASE( "X-EN-04-F25: retention rollback restores the manifest through the "
           "atomic path and tracks its own failures (source contract)",
           "[c1_w3][output_retention]" )
{
    const std::string text = sourceOf( "src/processing/framework/output_retention.cpp" );
    CHECK_THAT( text, ContainsSubstring( "Atomic restore (X-EN-04-F25)" ) );
    CHECK_THAT( text, ContainsSubstring( "bool rollbackFailed = false" ) );
    CHECK_THAT( text, ContainsSubstring( "manifest rollback rewrite failed" ) );
    CHECK_THAT( text, ContainsSubstring( "crash recovery could not move " ) );
}

TEST_CASE( "X-IO-01-F07: a malformed cli-tool manifest is surfaced as a "
           "warning naming the file, never silently skipped (source contract)",
           "[c1_w3][cli_tool_discovery]" )
{
    const std::string text = sourceOf( "src/processing/tools/cli_tool_discovery.cpp" );
    CHECK_THAT( text, ContainsSubstring( "X-IO-01-F07" ) );
    CHECK_THAT( text, ContainsSubstring( "kMaxManifestBytes" ) );
    CHECK_THAT( text, ContainsSubstring( "cli tool manifest is not valid JSON, skipped" ) );
    CHECK_THAT( text, ContainsSubstring( "cli tool manifest exceeds the 256 KiB bound, skipped" ) );
}

TEST_CASE( "X-EN-02-F01: the SAR complex tile stream computes its ceil grid in "
           "64-bit and refuses an int-overflowing tile count (source contract)",
           "[c1_w3][sar_complex]" )
{
    // Extreme VRT dimensions are not allocatable in a test; the pin is the
    // source contract: the grid arithmetic is int64 and a total above INT_MAX
    // is a typed refusal, never a wrapped empty stream.
    const std::string text = sourceOf( "src/processing/algorithms/sar/sar_complex.cpp" );
    CHECK_THAT( text, ContainsSubstring( "64-bit grid arithmetic (X-EN-02-F01)" ) );
    CHECK_THAT( text, ContainsSubstring( "const std::int64_t cols =" ) );
    CHECK_THAT( text, ContainsSubstring( "static_cast<std::int64_t>( std::numeric_limits<int>::max() )" ) );
    const std::string phaseFilter =
        sourceOf( "src/operators/rs/rs_sar_phase_filter_operator.cpp" );
    // The phase filter consumes the SAME shared stream class (the fixed
    // 64-bit grid lives in ComplexBandTileStream) — no private int grid.
    CHECK_THAT( phaseFilter, ContainsSubstring( "ComplexBandTileStream stream(" ) );
}

TEST_CASE( "X-EN-05-F02 + X-UI-07-F04: conformance unloads drain the "
           "detached probe-runner gate before touching the plugin DSO "
           "(source contract)",
           "[c1_w3][cli_commands]" )
{
    // The plugin-test conformance flow needs a real plugin kit (cancel /
    // crash targets) to drive behaviorally; the pin is the source contract:
    // runBounded's runner registers itself for its WHOLE lifetime (the
    // budget loop may detach it) and every unload site waits for the gate.
    const std::string text = sourceOf( "src/cli/cli_commands.cpp" );
    CHECK_THAT( text, ContainsSubstring(
        "ScopedBoundedProbe probeInFlight;" ) );
    // Both conformance unload sites go through the drain, never straight to
    // registry.unload:
    CHECK_THAT( text, ContainsSubstring(
        "if ( waitForBoundedProbesDrained( 30000 ) )\n"
        "                {\n"
        "                    registry.unload( pluginId );" ) );
    CHECK_THAT( text, ContainsSubstring(
        "const bool unloadOk = probesDrainedForRevoke && registry.unload( pluginId );" ) );
    // A skipped restore fails the PT_RESTART check honestly.
    CHECK_THAT( text, ContainsSubstring(
        "restored.find( \"SKIPPED\" ) == std::string::npos" ) );
    // Inline Review #2 (P1): executeBounded's adapter runner (PT_TIMEOUT /
    // PT_CANCEL / PT_CONCURRENCY / PT_CRASH) ALSO detaches on timeout and runs
    // plugin adapter code — it must carry the gate counter too.
    int probeCounterDecls = 0;
    for ( std::size_t pos = 0;
          ( pos = text.find( "ScopedBoundedProbe probeInFlight;", pos ) )
              != std::string::npos;
          pos += 1 )
        ++probeCounterDecls;
    CHECK( probeCounterDecls == 2 );
    // A runner still wedged after the 30 s drain can outlive main(): the gate
    // must never be destroyed out from under its ScopedBoundedProbe dtor.
    CHECK_THAT( text, ContainsSubstring(
        "static BoundedProbeGate *gate = new BoundedProbeGate();" ) );
}

TEST_CASE( "X-EN-05-F10: the batch-grading worker pool survives thread "
           "construction failure with joined workers and typed rows "
           "(source contract)",
           "[c1_w3][batch_assessment]" )
{
    // A partial std::thread-start failure under resource pressure is not
    // deterministically drivable; the pin is the source contract: the pool
    // construction is guarded, falls back to serial, and every claim is
    // completed or typed-cancelled — never std::terminate.
    const std::string text = sourceOf( "src/teaching_admin/batch_assessment.cpp" );
    CHECK_THAT( text, ContainsSubstring( "X-EN-05-F10: thread construction failure under resource pressure" ) );
    CHECK_THAT( text, ContainsSubstring( "catch ( const std::exception & )" ) );
    CHECK_THAT( text, ContainsSubstring( "worker(); // no thread could be created at all — complete serially here" ) );
    CHECK_THAT( text, ContainsSubstring( "for ( auto &t : pool )" ) );
}

TEST_CASE( "X-EN-05-F12: run-record hooks copy the sink under the lock and "
           "invoke outside it (source contract)",
           "[c1_w3][run_record_store]" )
{
    const std::string text = sourceOf( "src/processing/framework/run_record_store.cpp" );
    CHECK_THAT( text, ContainsSubstring(
        "X-EN-05-F12: copy the sink under the lock, invoke outside it" ) );
    // The scoped-copy idiom is in place (sink copied under hookMutex, then
    // invoked without it).
    CHECK_THAT( text, ContainsSubstring( "std::function<void( const std::string & )> sink;" ) );
}

TEST_CASE( "X-EN-05-F14: canonical JSON's classic locale pin retries on "
           "failure instead of caching null forever (source contract)",
           "[c1_w3][canonical_json]" )
{
    const std::string text = sourceOf( "src/faultlab/util/canonical_json.cpp" );
    CHECK_THAT( text, ContainsSubstring(
        "X-EN-05-F14: a first-call failure must not be cached forever" ) );
    CHECK_THAT( text, ContainsSubstring( "static std::atomic<locale_t> classic" ) );
    CHECK_THAT( text, ContainsSubstring( "compare_exchange_strong" ) );
}

TEST_CASE( "X-EN-05-F15: MatchIndex::match accumulates stats locally and "
           "publishes through an out-param (source contract)",
           "[c1_w3][spectral_library_scale]" )
{
    const std::string text = sourceOf( "src/processing/algorithms/spectral_library_scale.cpp" );
    CHECK_THAT( text, ContainsSubstring( "Stats stats;" ) );
    CHECK_THAT( text, ContainsSubstring( "Copy-out on every return path" ) );
    CHECK_THAT( text, ContainsSubstring( "struct StatsCopyOut" ) );
    // The const method takes the stats destination as an out-param — no
    // shared mutable member behind a const read path.
    CHECK_THAT( text, ContainsSubstring( "Stats *outStats ) const" ) );
}

TEST_CASE( "X-IO-02-F08: native clip refuses a broken overlay feature "
           "instead of publishing a partial clip (source contract)",
           "[c1_w3][native_clip]" )
{
    // Driving the reprojection failure needs a full QgsProcessingContext
    // fixture on a vendored-modified algorithm; the pin is the source
    // contract (transform failure → typed algorithm exception, never a
    // skipped feature with a returned output).
    const std::string text = sourceOf(
        "src/processing/providers/qgis_algorithms/algorithms/native/native_clip.h" );
    CHECK_THAT( text, ContainsSubstring( "X-IO-02-F08" ) );
    CHECK_THAT( text, ContainsSubstring( "refusing to publish a partial clip" ) );
}

TEST_CASE( "X-BUILD-01-F02: the test-harness env guard fails closed below "
           "CMake 3.22 at both entry points (source contract)",
           "[c1_w3][cmake]" )
{
    // The ENVIRONMENT_MODIFICATION property needs CMake 3.22; the project
    // floor stays 3.20, so both harness entry points must refuse at
    // configure time instead of letting an older CTest silently drop the
    // environment injection. (The guard itself is pinned behaviorally by
    // test_buildci_swarm_w6b_21's textual checks; this numbered pin keeps
    // the item on the ledger.)
    const std::string guard = sourceOf( "cmake/SicnuTestEnv.cmake" );
    CHECK( guard.find( "if(CMAKE_VERSION VERSION_LESS 3.22)" ) != std::string::npos );
    CHECK( guard.find( "SicnuTestEnv requires CMake 3.22 or newer" ) != std::string::npos );
    CHECK( guard.find( "_sicnu_require_test_env_cmake_version()" ) != std::string::npos );

    const std::string root = sourceOf( "CMakeLists.txt" );
    CHECK( root.find( "cmake_minimum_required(VERSION 3.20)" ) != std::string::npos );
}

TEST_CASE( "X-EN-04-F02: preflight probes decode every input path as UTF-8 "
           "(source contract)",
           "[c1_w3][algorithm_preflight]" )
{
    // Windows ACP decoding is not drivable on this host; the pin is the
    // source contract: both probe branches (raster and vector) check
    // existence through portable::pathFromUtf8, never a narrow exists() on
    // the raw bytes.
    const std::string text = sourceOf( "src/processing/framework/algorithm_preflight.cpp" );
    CHECK( text.find(
      "std::filesystem::exists( sicnu::portable::pathFromUtf8( qlocalPath.toStdString() )" )
      != std::string::npos );
    CHECK( text.find(
      "std::filesystem::exists( sicnu::portable::pathFromUtf8( localPath.toStdString() )" )
      != std::string::npos );
}

TEST_CASE( "X-EN-04-F03: data-doctor report --out decodes the path as UTF-8 "
           "(source contract)",
           "[c1_w3][data_doctor]" )
{
    const std::string text = sourceOf( "src/cli/data_doctor_commands.cpp" );
    CHECK( text.find( "X-EN-04-F03" ) != std::string::npos );
    CHECK( text.find(
      "std::ofstream out( sicnu::portable::pathFromUtf8( outPath.toStdString() )" )
      != std::string::npos );
}

TEST_CASE( "X-EN-04-F10: output retention decodes cold-dir paths as UTF-8 "
           "(source contract)",
           "[c1_w3][output_retention]" )
{
    const std::string text = sourceOf( "src/processing/framework/output_retention.cpp" );
    CHECK( text.find(
      "portable::pathFromUtf8( portable::absolutePathUtf8( request.coldDir ) )" )
      != std::string::npos );
    CHECK( text.find( "const std::string coldRoot = portable::absolutePathUtf8( request.coldDir );" )
      != std::string::npos );
    // And the moves ride the same decoding.
    CHECK( text.find( "fs::rename( portable::pathFromUtf8( from ), portable::pathFromUtf8( to ), moveEc )" )
      != std::string::npos );
}

TEST_CASE( "X-EN-04-F12: the reconcile healer restores the parked .old bytes "
           "and consumes the sibling exactly once (source contract)",
           "[c1_w3][output_committer]" )
{
    // The behavioral heal case lives in test_c1_w3; this numbered pin holds
    // the source contract independently: the heal fires only when the stable
    // path is absent AND the sibling exists, consumes the sibling on success,
    // and keeps the typed refusal when the rename itself fails.
    const std::string text = sourceOf( "src/processing/framework/output_committer.cpp" );
    CHECK( text.find( "const QString stableBackup = request.stablePath + QStringLiteral( \".old\" );" )
           != std::string::npos );
    CHECK( text.find( "!QFile::exists( request.stablePath ) && QFile::exists( stableBackup )" )
           != std::string::npos );
    // The refusal message is split across string literals in the source.
    CHECK( text.find( "and its .old backup " ) != std::string::npos );
    CHECK( text.find( "could not be restored: %1" ) != std::string::npos );
}

TEST_CASE( "X-UI-07-F04: the revoked unload reports the probe-runner gate "
           "honestly instead of dlclose-ing under live code (source contract)",
           "[c1_w3][cli_commands]" )
{
    // The plugin-test conformance cannot be driven end-to-end without a real
    // plugin kit; this numbered pin holds the exact skip reason surfaced when
    // the drain times out.
    const std::string text = sourceOf( "src/cli/cli_commands.cpp" );
    CHECK( text.find( "unload skipped: probe runners still execute plugin code " )
           != std::string::npos );
    CHECK( text.find( "probesDrainedForRevoke" ) != std::string::npos );
    CHECK( text.find( "revocation unverified" ) != std::string::npos );
    // Inline Review #2 (P1): the post-round-trip cleanup unload used to run
    // UNGUARDED — bypassing the skipped unload at PT_REVOKE and dlclose-ing
    // under the very probes that kept it alive. Both the round-trip and the
    // final unload must sit inside the probesDrainedForRevoke gate.
    CHECK( text.find( "if ( probesDrainedForRevoke )\n" ) != std::string::npos );
    CHECK( text.find( "round-trip not run" ) != std::string::npos );
}
