/***************************************************************************
  tests/test_data_doctor_batch.cpp — Qt-free batch diagnosis seam (track 02 WP A).

  Seams under test (public surface only):
  * sicnu::geo::runBatch — ordered, sequential, read-only batch diagnosis with
    per-file budget and whole-batch cancellation
  * sicnu::geo::batchReportToJson — aggregate wire document
  * sicnu::geo::runBatchConcurrent — phase-2 WP A: same per-item semantics,
    bounded concurrency (<= 2 in production), results in input order
  * sicnu::geo::renderDoctorReportJson / renderDoctorReportHtml — the
    sicnu.doctor-report/1 export documents (HTML finding text escaped)
  * sicnu::geo::appendDoctorAuditRecord — JSON-lines repair audit trail
 ***************************************************************************/

#include "platform/portable.h"
#include <random>
#include "geospatial/doctor/data_doctor.h"
#include "geospatial/doctor/data_doctor_audit.h"
#include "geospatial/doctor/data_doctor_batch.h"
#include "geospatial/doctor/data_doctor_report_render.h"
#include "geospatial/raster/raster_writer.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
std::string scratch( const std::string &name )
{
  // TE-05-F04: per-process root so overlapping test processes never share.
  static const fs::path procRoot =
      fs::temp_directory_path() / ( "sicnu_test_data_doctor_" + std::to_string( std::random_device{}() ) );
  const fs::path dir = procRoot / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  struct RootCleaner
  {
    fs::path root;
    ~RootCleaner() { std::error_code ec; fs::remove_all( root, ec ); }
  };
  static RootCleaner cleaner{ procRoot };
  return sicnu::portable::pathToUtf8( dir ); // TE-05-F05: UTF-8 path for project APIs
}

std::string makeGoodTif( const std::string &dir )
{
  const std::string path = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "good.tif" );
  sicnu::geo::RasterWindow full;
  full.width = 32;
  full.height = 32;
  std::vector<double> values( 32ull * 32, 1.0 );
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
    path, 32, 32, { {} }, sicnu::geo::RasterWriteOptions{} );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();
  return path;
}

std::string makeGarbageTif( const std::string &dir )
{
  const std::string path = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "garbage.tif" );
  std::ofstream out( path, std::ios::binary );
  out << "this is not a tiff";
  return path;
}
} // namespace

TEST_CASE( "runBatch returns one completed doctor report per input, in order", "[doctor][batch]" )
{
  const std::string dir = scratch( "ordered" );
  const std::string good = makeGoodTif( dir );
  const std::string garbage = makeGarbageTif( dir );
  const std::string missing = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.tif" );

  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatch( { good, garbage, missing } );

  REQUIRE( items.size() == 3 );
  CHECK( items[0].path == good );
  CHECK( items[1].path == garbage );
  CHECK( items[2].path == missing );

  // Every input yields a usable report — the doctor never fails loudly.
  for ( const sicnu::geo::DoctorBatchItem &item : items )
  {
    CHECK( item.state == "completed" );
    CHECK( item.detail.empty() );
    CHECK( item.report.path == item.path );
    CHECK( item.report.findings.isArray() );
    CHECK( item.report.findings.size() > 0 );
  }

  CHECK( items[0].report.readable );
  CHECK_FALSE( items[1].report.readable );
  CHECK_FALSE( items[2].report.readable );

  bool goodReadabilityOk = false;
  for ( Json::ArrayIndex i = 0; i < items[0].report.findings.size(); ++i )
    if ( items[0].report.findings[i]["check"].asString() == "readability" &&
         items[0].report.findings[i]["severity"].asString() == "ok" )
      goodReadabilityOk = true;
  CHECK( goodReadabilityOk );

  bool missingHasExistence = false;
  for ( Json::ArrayIndex i = 0; i < items[2].report.findings.size(); ++i )
    if ( items[2].report.findings[i]["check"].asString() == "existence" )
      missingHasExistence = true;
  CHECK( missingHasExistence );
}

TEST_CASE( "runBatch reports not-yet-started files as cancelled when the batch is cancelled", "[doctor][batch][cancel]" )
{
  const std::string dir = scratch( "cancel" );
  const std::string good = makeGoodTif( dir );
  const std::string missing = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.tif" );

  // Path-aware predicate: cancel exactly the missing file, leave the good one
  // untouched (its phase-boundary checks see "false" for their own path).
  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatch( { good, missing }, {}, []( const std::string &path ) {
      return path.find( "absent" ) != std::string::npos;
    } );

  REQUIRE( items.size() == 2 );
  CHECK( items[0].state == "completed" );
  CHECK( items[1].state == "cancelled" );
  CHECK_FALSE( items[1].detail.empty() );
  CHECK( items[1].report.path == missing );
  CHECK( items[1].report.findings.size() == 0 ); // never opened
}

TEST_CASE( "runBatch enforces a zero per-file budget at the first phase boundary", "[doctor][batch][timeout]" )
{
  const std::string dir = scratch( "timeout" );
  const std::string good = makeGoodTif( dir );

  sicnu::geo::DoctorBatchOptions options;
  options.perFileTimeoutSeconds = 0; // budget exhausted before the first checkpoint

  const std::vector<sicnu::geo::DoctorBatchItem> items = sicnu::geo::runBatch( { good }, options );

  REQUIRE( items.size() == 1 );
  CHECK( items[0].state == "timeout" );
  CHECK_FALSE( items[0].detail.empty() );
  // The partial report is still a well-formed doctor document.
  CHECK( items[0].report.path == good );
  CHECK( items[0].report.findings.isArray() );
}

TEST_CASE( "batchReportToJson aggregates states, counts and doctor_version", "[doctor][batch][json]" )
{
  const std::string dir = scratch( "json" );
  const std::string good = makeGoodTif( dir );

  const std::string garbage = makeGarbageTif( dir );
  const std::string missing = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.tif" );

  sicnu::geo::DoctorBatchOptions options;
  options.perFileTimeoutSeconds = 0; // zero budget: everything examined times out
  const std::vector<sicnu::geo::DoctorBatchItem> items = sicnu::geo::runBatch(
    { good, garbage, missing }, options, []( const std::string &path ) {
      return path.find( "absent" ) != std::string::npos; // …but this one is skipped
    } );

  const Json::Value json = sicnu::geo::batchReportToJson( items );
  CHECK( json["kind"].asString() == "doctor_batch" );
  CHECK( json["doctor_version"].asInt() == 2 );
  CHECK( json["items"].isArray() );
  CHECK( json["items"].size() == 3 );
  CHECK( json["counts"]["total"].asInt() == 3 );
  CHECK( json["counts"]["timeout"].asInt() == 2 );
  CHECK( json["counts"]["cancelled"].asInt() == 1 );
  CHECK( json["counts"]["completed"].asInt() == 0 );
}

TEST_CASE( "runBatch over an empty list yields an empty aggregate", "[doctor][batch]" )
{
  const std::vector<sicnu::geo::DoctorBatchItem> items = sicnu::geo::runBatch( {} );
  CHECK( items.empty() );
  const Json::Value json = sicnu::geo::batchReportToJson( items );
  CHECK( json["items"].size() == 0 );
  CHECK( json["counts"]["total"].asInt() == 0 );
}

// ── phase-2 WP A: bounded concurrency (GOAL: 并发 ≤ 2) ─────────────────────

TEST_CASE( "runBatchConcurrent completes every input in input order with bounded workers",
           "[doctor][batch][concurrent]" )
{
  const std::string dir = scratch( "concurrent_ordered" );
  const std::string good = makeGoodTif( dir );
  const std::string garbage = makeGarbageTif( dir );
  const std::string missing = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.tif" );

  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatchConcurrent( { good, garbage, missing }, {}, {}, 2 );

  REQUIRE( items.size() == 3 );
  CHECK( items[0].path == good );
  CHECK( items[1].path == garbage );
  CHECK( items[2].path == missing );
  // Per-item semantics identical to the sequential kernel: a bad file is a
  // report, never an error, and one bad input never blocks the others.
  CHECK( items[0].state == "completed" );
  CHECK( items[0].report.readable );
  CHECK( items[1].state == "completed" );
  CHECK_FALSE( items[1].report.readable );
  CHECK( items[2].state == "completed" );
  CHECK_FALSE( items[2].report.readable );
  bool missingHasExistence = false;
  for ( Json::ArrayIndex i = 0; i < items[2].report.findings.size(); ++i )
    if ( items[2].report.findings[i]["check"].asString() == "existence" )
      missingHasExistence = true;
  CHECK( missingHasExistence );
}

TEST_CASE( "runBatchConcurrent matches runBatch item-for-item on shared inputs",
           "[doctor][batch][concurrent]" )
{
  const std::string dir = scratch( "concurrent_parity" );
  const std::string good = makeGoodTif( dir );
  const std::string garbage = makeGarbageTif( dir );

  const std::vector<sicnu::geo::DoctorBatchItem> sequential =
    sicnu::geo::runBatch( { good, garbage } );
  const std::vector<sicnu::geo::DoctorBatchItem> concurrent =
    sicnu::geo::runBatchConcurrent( { good, garbage }, {}, {}, 2 );

  REQUIRE( sequential.size() == concurrent.size() );
  for ( std::size_t i = 0; i < sequential.size(); ++i )
  {
    CHECK( concurrent[i].path == sequential[i].path );
    CHECK( concurrent[i].state == sequential[i].state );
    CHECK( concurrent[i].report.readable == sequential[i].report.readable );
    CHECK( concurrent[i].report.errorCount == sequential[i].report.errorCount );
    CHECK( concurrent[i].report.warningCount == sequential[i].report.warningCount );
    CHECK( concurrent[i].report.findings.size() == sequential[i].report.findings.size() );
  }
}

TEST_CASE( "runBatchConcurrent honours path-aware cancellation for not-yet-started files",
           "[doctor][batch][concurrent][cancel]" )
{
  const std::string dir = scratch( "concurrent_cancel" );
  const std::string good = makeGoodTif( dir );
  const std::string missing = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.tif" );

  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatchConcurrent(
      { good, missing }, {}, []( const std::string &path ) {
        return path.find( "absent" ) != std::string::npos;
      }, 2 );

  REQUIRE( items.size() == 2 );
  CHECK( items[0].state == "completed" );
  CHECK( items[1].state == "cancelled" );
  CHECK_FALSE( items[1].detail.empty() );
  CHECK( items[1].report.findings.size() == 0 ); // never opened
}

TEST_CASE( "runBatchConcurrent keeps the zero-budget timeout state at phase boundaries",
           "[doctor][batch][concurrent][timeout]" )
{
  const std::string dir = scratch( "concurrent_timeout" );
  const std::string good = makeGoodTif( dir );

  sicnu::geo::DoctorBatchOptions options;
  options.perFileTimeoutSeconds = 0;
  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatchConcurrent( { good }, options, {}, 2 );

  REQUIRE( items.size() == 1 );
  CHECK( items[0].state == "timeout" );
  CHECK_FALSE( items[0].detail.empty() );
  CHECK( items[0].report.findings.isArray() );
}

// ── phase-2 WP A: report export (sicnu.doctor-report/1) ────────────────────

TEST_CASE( "renderDoctorReportJson emits the sicnu.doctor-report/1 document",
           "[doctor][report][json]" )
{
  const std::string dir = scratch( "report_json" );
  const std::string good = makeGoodTif( dir );
  const std::string garbage = makeGarbageTif( dir );

  const std::vector<sicnu::geo::DoctorBatchItem> items =
    sicnu::geo::runBatch( { good, garbage } );
  const Json::Value doc = sicnu::geo::renderDoctorReportJson( items );

  CHECK( doc["kind"].asString() == "sicnu.doctor-report" );
  CHECK( doc["schema"].asString() == "sicnu.doctor-report/1" );
  CHECK( doc["generatedAt"].asInt64() > 1700000000000ll ); // epoch milliseconds

  CHECK( doc["inputs"].isArray() );
  REQUIRE( doc["inputs"].size() == 2 );
  CHECK( doc["inputs"][0]["path"].asString() == good );
  CHECK( doc["inputs"][0]["state"].asString() == "completed" );
  CHECK( doc["inputs"][1]["readable"].asBool() == false );

  CHECK( doc["findings"].isArray() );
  CHECK( doc["findings"].size() > 0 );
  // Every flattened finding names its owning input and carries the four-tuple.
  for ( Json::ArrayIndex i = 0; i < doc["findings"].size(); ++i )
  {
    const Json::Value &finding = doc["findings"][i];
    CHECK( finding.isMember( "path" ) );
    CHECK( finding.isMember( "check" ) );
    CHECK( finding.isMember( "severity" ) );
    CHECK( finding.isMember( "message" ) );
  }

  CHECK( doc["summary"]["total"].asInt() == 2 );
  CHECK( doc["summary"]["completed"].asInt() == 2 );
  CHECK( doc["summary"]["cancelled"].asInt() == 0 );
  CHECK( doc["summary"]["timeout"].asInt() == 0 );
  CHECK( doc["summary"]["errors"].asInt() >= 1 ); // garbage + …
  CHECK( doc["summary"]["warnings"].asInt() >= 0 );
}

TEST_CASE( "renderDoctorReportHtml escapes finding text", "[doctor][report][html][security]" )
{
  // The renderer's inputs are plain structs, so the injection sample is
  // crafted directly — the contract under test is "dynamic text never
  // reaches the document unescaped", whatever produced it.
  sicnu::geo::DoctorBatchItem item;
  item.path = "/tmp/<script>evil.tif</script>";
  item.state = "completed";
  item.report.path = item.path;
  item.report.kind = "raster";
  item.report.findings = Json::Value( Json::arrayValue );
  Json::Value injected;
  injected["check"] = "readability</td></tr><tr>";
  injected["severity"] = "error";
  injected["message"] = "<img src=x onerror=alert(1)> broken \"dataset\" & <a href='#'>link</a>";
  item.report.findings.append( injected );

  const std::string html = sicnu::geo::renderDoctorReportHtml( { item } );

  CHECK( html.find( "<!DOCTYPE html>" ) == 0 );
  // Nothing dynamic survives unescaped: the raw markup payloads must not
  // appear anywhere in the document. (Escaped text may legitimately still
  // mention e.g. "onerror" — the property is that it is inert text, so the
  // assertions target the raw element/attribute forms.)
  CHECK( html.find( "<script>evil" ) == std::string::npos );
  CHECK( html.find( "<img" ) == std::string::npos );
  CHECK( html.find( "<a href=" ) == std::string::npos );
  CHECK( html.find( "</td></tr><tr>" ) == std::string::npos ); // check-field injection too
  CHECK( html.find( "&lt;img src=x" ) != std::string::npos );
  CHECK( html.find( "&quot;dataset&quot;" ) != std::string::npos );
  CHECK( html.find( "&amp;" ) != std::string::npos );
  CHECK( html.find( "&lt;script&gt;evil" ) != std::string::npos );
  CHECK( html.find( "onerror=alert(1)&gt;" ) != std::string::npos ); // escaped, inert
}

// ── phase-2 WP A: repair-action audit trail ────────────────────────────────

TEST_CASE( "appendDoctorAuditRecord writes one JSON line per repair action",
           "[doctor][audit]" )
{
  const std::string dir = scratch( "audit" );
  const std::string auditPath = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "doctor-audit.jsonl" );

  sicnu::geo::DoctorAuditRecord first;
  first.operatorId = "io:build_overviews";
  first.path = "/tmp/big.tif";
  first.source = "data_doctor_dialog";
  first.submittedAtEpochMs = 1765267200000ll;
  CHECK( sicnu::geo::appendDoctorAuditRecord( auditPath, first ) );

  sicnu::geo::DoctorAuditRecord second;
  second.operatorId = "io:declare_crs";
  second.path = "/tmp/raw.tif";
  second.source = "data_doctor_dialog";
  CHECK( sicnu::geo::appendDoctorAuditRecord( auditPath, second ) ); // timestamp defaulted

  // EN-16-F20: a remote locator carrying userinfo / a signed query must not
  // persist credential material into the audit trail — it lands redacted.
  sicnu::geo::DoctorAuditRecord signedUrl;
  signedUrl.operatorId = "io:translate";
  signedUrl.path = "https://user:secret@host/data.tif?X-Amz-Signature=abc123";
  signedUrl.source = "data_doctor_dialog";
  CHECK( sicnu::geo::appendDoctorAuditRecord( auditPath, signedUrl ) );

  std::ifstream in( auditPath );
  REQUIRE( in.is_open() );
  std::string line;
  std::vector<Json::Value> records;
  while ( std::getline( in, line ) )
  {
    if ( line.empty() )
      continue;
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream( line );
    REQUIRE( Json::parseFromStream( builder, stream, &parsed, &errors ) );
    records.push_back( parsed );
  }
  REQUIRE( records.size() == 3 );

  CHECK( records[0]["kind"].asString() == "doctor_audit" );
  CHECK( records[0]["schema"].asString() == "sicnu.doctor-audit/1" );
  CHECK( records[0]["operator"].asString() == "io:build_overviews" );
  CHECK( records[0]["path"].asString() == "/tmp/big.tif" );
  CHECK( records[0]["source"].asString() == "data_doctor_dialog" );
  CHECK( records[0]["submittedAt"].asInt64() == 1765267200000ll );
  CHECK( records[1]["operator"].asString() == "io:declare_crs" );
  CHECK( records[1]["submittedAt"].asInt64() > 1700000000000ll ); // defaulted to now
  // Redaction contract: scheme/host/path stay readable, credential-shaped
  // material (password, signature value) is masked.
  CHECK( records[2]["path"].asString().find( "https://user:" ) == 0 );
  CHECK( records[2]["path"].asString().find( "host/data.tif" ) != std::string::npos );
  CHECK( records[2]["path"].asString().find( "secret" ) == std::string::npos );
  CHECK( records[2]["path"].asString().find( "abc123" ) == std::string::npos );
  CHECK( records[2]["path"].asString().find( "X-Amz-Signature=" ) != std::string::npos );
}
