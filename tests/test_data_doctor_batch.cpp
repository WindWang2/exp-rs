/***************************************************************************
  tests/test_data_doctor_batch.cpp — Qt-free batch diagnosis seam (track 02 WP A).

  Seams under test (public surface only):
  * sicnu::geo::runBatch — ordered, sequential, read-only batch diagnosis with
    per-file budget and whole-batch cancellation
  * sicnu::geo::batchReportToJson — aggregate wire document
 ***************************************************************************/

#include "geospatial/doctor/data_doctor.h"
#include "geospatial/doctor/data_doctor_batch.h"
#include "geospatial/raster/raster_writer.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_test_data_doctor" / name;
  std::error_code ec;
  fs::remove_all( dir, ec ); // idempotent suites: start from a clean scratch
  fs::create_directories( dir );
  return dir.string();
}

std::string makeGoodTif( const std::string &dir )
{
  const std::string path = ( fs::path( dir ) / "good.tif" ).string();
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
  const std::string path = ( fs::path( dir ) / "garbage.tif" ).string();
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
  const std::string missing = ( fs::path( dir ) / "absent.tif" ).string();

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
  const std::string missing = ( fs::path( dir ) / "absent.tif" ).string();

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
  const std::string missing = ( fs::path( dir ) / "absent.tif" ).string();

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
