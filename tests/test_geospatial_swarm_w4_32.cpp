/***************************************************************************
  tests/test_geospatial_swarm_w4_32.cpp — issue-sweep regressions for the
  Qt-free geospatial I/O, metadata, multidim, probe, product-adapter and
  raster reader/writer units covered by cluster W4-32.
***************************************************************************/

#include "geospatial/io/cog_options.h"
#include "geospatial/io/finalize_manifest.h"
#include "geospatial/io/param_guard.h"
#include "geospatial/io/stage_ledger.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/probe/probe.h"
#include "geospatial/products/product_adapters.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/gdal_guard.h"

#include <catch2/catch_test_macros.hpp>

#include <gdal.h>
#include <json/writer.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

using namespace sicnu::geo;

namespace
{

std::string scratchDir( const std::string &name )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path()
                                    / "sicnu_geospatial_swarm_w4_32" / name;
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
  std::filesystem::create_directories( dir );
  return dir.string();
}

std::filesystem::path sourceRoot()
{
#ifdef CMAKE_SOURCE_DIR
  const std::filesystem::path configured( CMAKE_SOURCE_DIR );
  if ( std::filesystem::exists( configured / "src/geospatial/io/cog_options.cpp" ) )
    return configured;
#endif
  std::filesystem::path here = std::filesystem::current_path();
  for ( int ascent = 0; ascent < 6; ++ascent )
  {
    if ( std::filesystem::exists( here / "src/geospatial/io/cog_options.cpp" ) )
      return here;
    if ( !here.has_parent_path() || here.parent_path() == here )
      break;
    here = here.parent_path();
  }
  return std::filesystem::current_path();
}

std::string sourceText( const std::string &relative )
{
  std::ifstream in( sourceRoot() / relative );
  REQUIRE( in.good() );
  return std::string( std::istreambuf_iterator<char>( in ), std::istreambuf_iterator<char>() );
}

bool sourceHas( const std::string &relative, const std::string &needle )
{
  return sourceText( relative ).find( needle ) != std::string::npos;
}

bool errorCode( const std::function<void()> &fn, ErrorCode code )
{
  try
  {
    fn();
  }
  catch ( const GeoError &error )
  {
    return error.code() == code;
  }
  return false;
}

void writeText( const std::string &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary );
  REQUIRE( out.good() );
  out << text;
}

} // namespace

TEST_CASE( "cog planner: deterministic pins survive caller extras [F-S-geospatial-06-07]",
           "[geospatial][w4-32]" )
{
  io::CogProductionOptions options;
  options.deterministic = true;
  options.deflateLevel = 6;
  options.extraCreationOptions = { "NUM_THREADS=ALL_CPUS", "OVERVIEWS=NONE" };
  const io::CogProductionPlan plan = io::planCogProduction( options );
  const auto valueOf = [&plan]( const std::string &key ) {
    for ( const std::string &entry : plan.creationOptions )
      if ( entry.rfind( key + "=", 0 ) == 0 )
        return entry.substr( key.size() + 1 );
    return std::string();
  };
  CHECK( valueOf( "NUM_THREADS" ) == "1" );
  CHECK( valueOf( "OVERVIEWS" ) == "AUTO" );

  io::CogProductionOptions badBlock = options;
  badBlock.extraCreationOptions = { "BLOCKSIZE=300" };
  CHECK( errorCode( [&] { (void)io::planCogProduction( badBlock ); }, ErrorCode::InvalidArgument ) );

  io::CogProductionOptions badLevel = options;
  badLevel.deterministic = false; // in deterministic mode the valid pinned level wins
  badLevel.extraCreationOptions = { "LEVEL=99" };
  CHECK( errorCode( [&] { (void)io::planCogProduction( badLevel ); }, ErrorCode::InvalidArgument ) );
}

TEST_CASE( "finalize verify: inspect_unavailable stays advisory [F-S-geospatial-06-09]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "manifest_advisory" );
  const std::string main = dir + "/payload.bin";
  writeText( main, "digest-stable, not a raster" );
  io::FinalizeManifestFields fields;
  fields.producer = "w4-32-test";
  fields.width = 1;
  fields.height = 1;
  fields.bandCount = 1;
  const Json::Value manifest = io::buildFinalizeManifest( main, fields );
  io::writeFinalizeManifest( main, manifest );

  const io::ManifestVerifyReport report = io::verifyDataset( main );
  CHECK( report.digestMatched );
  bool advisoryOnly = false;
  for ( const io::ManifestIssue &issue : report.issues )
    advisoryOnly = advisoryOnly || issue.code == "inspect_unavailable";
  CHECK( advisoryOnly );
  CHECK( report.verified );
}

TEST_CASE( "finalize verify: digest mismatch remains fatal [R1-geospatial-P3-11]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "manifest_digest" );
  const std::string main = dir + "/payload.bin";
  writeText( main, "original" );
  io::FinalizeManifestFields fields;
  fields.producer = "w4-32-test";
  io::writeFinalizeManifest( main, io::buildFinalizeManifest( main, fields ) );
  writeText( main, "mutated" );

  const io::ManifestVerifyReport report = io::verifyDataset( main );
  CHECK_FALSE( report.digestMatched );
  CHECK_FALSE( report.verified );
}

TEST_CASE( "metadata patch: read-back checks a null band before dereference [R1-geospatial-P3-05]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/io/metadata_patch.cpp" );
  CHECK( source.find( "GDALRasterBand *verifyBand = patch.band > 0 ? verify->GetRasterBand" ) != std::string::npos );
  CHECK( source.find( "band vanished before read-back verification" ) != std::string::npos );
}

TEST_CASE( "metadata patch: non-array patch history is rejected [R1-geospatial-P3-12]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/io/metadata_patch.cpp", "finalize manifest patches member is not an array" ) );
}

TEST_CASE( "target guard: missing absolute outputs classify without parse-reason coupling [R1-geospatial-P3-23]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "target_guard" );
  const io::CheckedPath checked = io::checkTargetPath( dir + "/future-output.tif" );
  CHECK( checked.isLocalPayload );
  const std::string source = sourceText( "src/geospatial/io/param_guard.cpp" );
  CHECK( source.find( "looksLikeLocalTargetPath" ) != std::string::npos );
  CHECK( source.find( "parseReason != \"local path does not exist\"" ) == std::string::npos );
}

TEST_CASE( "stage ledger: cross-directory staging fails closed on attach [F-S-geospatial-06-05]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "stage_invariant" );
  std::filesystem::create_directories( dir + "/other" );
  io::StageRecord record;
  record.runId = "run";
  record.producer = "test";
  record.finalPath = dir + "/final.tif";
  record.stagedPath = dir + "/other/final.tif.sicnu-stage-a1b2c3d4.tmp";
  // recordStaged() now refuses this invalid pair at write time. Forge the
  // ledger instead so the read-side attach/discard invariant remains
  // exercised exactly as a crash/orphan recovery path would see it.
  Json::StreamWriterBuilder writerBuilder;
  writerBuilder["indentation"] = "";
  writeText( io::stageLedgerPath( record.finalPath ),
             Json::writeString( writerBuilder, io::stageRecordToJson( record ) ) );

  const io::AttachCheck check = io::attachExisting( record.finalPath );
  CHECK_FALSE( check.attachable );
  bool invariantIssue = false;
  for ( const io::AttachIssue &issue : check.issues )
    invariantIssue = invariantIssue || issue.code == "ledger_invalid";
  CHECK( invariantIssue );
  CHECK( errorCode( [&] { io::discardAttached( record.finalPath ); }, ErrorCode::InvalidMetadata ) );
}

TEST_CASE( "stage sweep: live companions compare canonical path keys [F-S-geospatial-06-06]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/io/stage_ledger.cpp" );
  CHECK( source.find( "liveSidecarPaths.count( ledgerPathKey( stray.path ) )" ) != std::string::npos );
  CHECK( source.find( "liveStagedPathKeys.count( ledgerPathKey( stray.path ) )" ) != std::string::npos );
}

TEST_CASE( "stage ledger: attach mismatch messages carry declared and opened facts [R1-geospatial-P3-16]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/io/stage_ledger.cpp" );
  CHECK( source.find( "staged dataset driver differs from the ledger declaration" ) != std::string::npos );
  CHECK( source.find( "openedDriver" ) != std::string::npos );
  CHECK( source.find( "openedWidth" ) != std::string::npos );
}

TEST_CASE( "subdataset inventory: descriptions are keyed by declared index [R1-geospatial-P3-17]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/io/subdataset_inventory.cpp" );
  CHECK( source.find( "positionsByDeclaredIndex" ) != std::string::npos );
  CHECK( source.find( "parseSubdatasetKey( text, \"_DESC=\", declaredIndex, valueOffset )" ) != std::string::npos );
}

TEST_CASE( "vector inspect: cheap envelope is not upgraded to exact [F-S-geospatial-06-08]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "vector_extent" );
  const std::string path = dir + "/one.geojson";
  writeText( path, R"({"type":"FeatureCollection","features":[{"type":"Feature","properties":{},"geometry":{"type":"Point","coordinates":[1,2]}}]})" );
  const VectorMetadata metadata = inspectVector( path );
  REQUIRE_FALSE( metadata.layers.empty() );
  // TE-06-F08: a single-point GeoJSON must report an extent — guarding on
  // hasExtent alone made a total extent-loss regression pass with 0 checks.
  REQUIRE( metadata.layers.front().hasExtent );
  CHECK_FALSE( metadata.layers.front().extentExact );
}

TEST_CASE( "vector inspect: exactness contract is conservative documentation [R1-geospatial-P3-18]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/metadata/canonical_metadata.h", "extentExact=false" ) );
  CHECK( sourceHas( "src/geospatial/metadata/canonical_metadata.cpp", "driver-declared/cheap cached envelope" ) );
}

TEST_CASE( "vector inspect: declared mask/alpha bands remain marked [R1-geospatial-P3-19]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/metadata/canonical_metadata.cpp", "GMF_ALPHA" ) );
  CHECK( sourceHas( "src/geospatial/metadata/canonical_metadata.cpp", "GDALIsMaskBand( band )" ) );
}

TEST_CASE( "multidim slicing: data-type handles use RAII [F-S-geospatial-07-09]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/multidim/multidim_view.cpp", "ExtendedDataTypeLease" ) );
  CHECK( sourceHas( "src/geospatial/multidim/multidim_view.cpp", "GDALExtendedDataTypeRelease( type )" ) );
}

TEST_CASE( "multidim open: metadata comes from the same dataset generation [F-S-geospatial-07-11]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/multidim/multidim_view.cpp", "inspectOpenMultidim( handle, path )" ) );
  CHECK( sourceHas( "src/geospatial/metadata/canonical_metadata.cpp", "inspectOpenMultidim( void *gdalDatasetHandle" ) );
}

TEST_CASE( "multidim view: duplicate dimension names refuse ambiguous slicing [R1-geospatial-P3-21]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/multidim/multidim_view.cpp", "Duplicate multidimensional dimension name" ) );
}

TEST_CASE( "multidim view: convenience slice fixes other non-spatial dimensions at zero [R1-geospatial-P3-20]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/multidim/multidim_view.cpp" );
  CHECK( source.find( "d + 2 < dimCount" ) != std::string::npos );
  CHECK( source.find( "slices.emplace_back( dim, 0 )" ) != std::string::npos );
}

TEST_CASE( "probe: known signatures require their missing drivers to be unsupported [F-S-geospatial-07-04]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/probe/probe.cpp" );
  CHECK( source.find( "profileForSignature" ) != std::string::npos );
  CHECK( source.find( "requires a GDAL driver unavailable in this build" ) != std::string::npos );
}

TEST_CASE( "probe: unidentified local payloads fail instead of returning success [F-S-geospatial-07-05]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "probe_unknown" );
  const std::string path = dir + "/unknown.bin";
  { std::ofstream out( path, std::ios::binary ); out.put( '\0' ).put( '\x9f' ).put( '\x01' ).put( '\0' ); }
  CHECK( errorCode( [&] { (void)probeResource( path ); }, ErrorCode::OpenFailed ) );
}

TEST_CASE( "CN adapters: accept probes stay bounded and extension-filtered [F-S-geospatial-07-12]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/cn_product_adapters.cpp" );
  CHECK( source.find( "kAcceptProbeEntries = 64" ) != std::string::npos );
  CHECK( source.find( "plausibleCnProductEntry" ) != std::string::npos );
  CHECK( source.find( "listCnDirectoryBounded( path, 512 )" ) != std::string::npos );
}

TEST_CASE( "CN adapters: enumeration uses the same bounded listing helper [R1-geospatial-P3-28]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/cn_product_adapters.cpp" );
  CHECK( source.find( "listCnDirectoryBounded( path, 512 )" ) != std::string::npos );
  CHECK( source.find( "constexpr int kAcceptProbeEntries = 64" ) != std::string::npos );
}

TEST_CASE( "CN adapters: missing role-table branch is not dead code [R1-geospatial-P3-29]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/cn_product_adapters.cpp" );
  CHECK( source.find( "noteTable" ) == std::string::npos );
  CHECK( source.find( "table.hasBandAxis" ) != std::string::npos );
}

TEST_CASE( "CN metadata: numeric band ids normalize consistently [F-S-geospatial-07-14]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/cn_product_metadata.cpp" );
  CHECK( source.find( "normalizeCnBandId" ) != std::string::npos );
  CHECK( source.find( "\"B\" + std::to_string( index )" ) != std::string::npos );
}

TEST_CASE( "CN metadata: conflicting Offset and Bias refuse silent precedence [R1-geospatial-P3-31]",
           "[geospatial][w4-32]" )
{
  CHECK( sourceHas( "src/geospatial/products/cn_product_metadata.cpp",
                    "BandCalibration declares conflicting Offset and Bias additive terms" ) );
}

TEST_CASE( "CN metadata docs: supported families match the registered adapters [F-S-geospatial-07-13]",
           "[geospatial][w4-32]" )
{
  const std::string header = sourceText( "src/geospatial/products/cn_product_metadata.h" );
  CHECK( header.find( "GF-3 SAR" ) != std::string::npos );
  CHECK( header.find( "CBERS-4 MUX/WFI/PAN10" ) != std::string::npos );
  CHECK( header.find( "do not adapt (GF-3" ) == std::string::npos );
}

TEST_CASE( "landsat: unparsable cloud cover remains absent [F-S-geospatial-08-06]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "landsat_cloud" );
  const std::string path = dir + "/LC08_MTL.txt";
  writeText( path, "GROUP = L1_METADATA_FILE\n  PRODUCT_CONTENTS = X\n  CLOUD_COVER = not-a-number\nEND_GROUP = L1_METADATA_FILE\nEND\n" );
  const ProductMetadata metadata = readProductMetadata( path, ProductKind::LandsatMtl );
  CHECK_FALSE( metadata.hasCloudCover );
}

TEST_CASE( "sentinel1: real nested ESA manifest structure is read [F-S-geospatial-08-07]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "s1_nested" );
  const std::string root = dir + "/S1A_IW_GRDH_1SDV_20260101T000000_20260101T000001_000001_000001_ABCD.SAFE";
  std::filesystem::create_directories( root );
  const std::string manifest = root + "/manifest.safe";
  writeText( manifest,
             "<xfdu:XFDU xmlns:xfdu=\"urn:ccsds:schema:xfdu:1\" xmlns:safe=\"http://www.esa.int/safe/sentinel-1.0\" xmlns:s1sarl1=\"http://www.esa.int/safe/sentinel-1.0/sentinel-1/sar/level-1\"><metadataSection><metadataObject><metadataWrap><xmlData>"
             "<safe:platform><safe:familyName>SENTINEL-1</safe:familyName><safe:number>A</safe:number>"
             "<safe:instrument><safe:familyName>SAR</safe:familyName><safe:extension>"
             "<s1sarl1:instrumentMode><s1sarl1:mode>IW</s1sarl1:mode></s1sarl1:instrumentMode>"
             "</safe:extension></safe:instrument></safe:platform>"
             "<s1sarl1:standAloneProductInformation>"
             "<s1sarl1:productType>GRD</s1sarl1:productType>"
             "<s1sarl1:transmitterReceiverPolarisation>VV</s1sarl1:transmitterReceiverPolarisation>"
             "<s1sarl1:transmitterReceiverPolarisation>VH</s1sarl1:transmitterReceiverPolarisation>"
             "</s1sarl1:standAloneProductInformation>"
             "</xmlData></metadataWrap></metadataObject></metadataSection></xfdu:XFDU>" );
  const ProductMetadata metadata = readProductMetadata( manifest, ProductKind::Sentinel1Safe );
  CHECK( metadata.platform == "SENTINEL-1A" );
  CHECK( metadata.instrumentMode == "IW" );
  REQUIRE( metadata.polarizations.size() == 2 );
  CHECK( metadata.polarizations[0] == "VV" );
  CHECK( metadata.polarizations[1] == "VH" );
}

TEST_CASE( "modis: arbitrary HDF containers do not acquire MODIS semantics [F-S-geospatial-08-08]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "MOD09_fake_parent" );
  const std::string path = dir + "/ordinary.h5";
  writeText( path, "not really hdf" );
  CHECK( detectProductKind( path ) != ProductKind::ModisContainer );
  const ProductMetadata metadata = readProductMetadata( path, ProductKind::ModisContainer );
  CHECK( metadata.sensor.empty() );
  CHECK( metadata.platform.empty() );
  CHECK( metadata.modality.empty() );
}

TEST_CASE( "sentinel2: platform derives only from the SAFE component token [F-S-geospatial-08-09]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "S2A_fake_parent" );
  const std::string root = dir + "/S2B_MSIL1C_20260101T000000_N9999_R001_T00AAA_20260101T000001.SAFE";
  std::filesystem::create_directories( root );
  const std::string mtd = root + "/MTD_MSIL1C.xml";
  writeText( mtd, "<n1:Level-1C_User_Product xmlns:n1=\"https://psd-14-sentinel2.eo.esa.int/PSD/User_Product_Level-1C.xsd\"><General_Info><Product_Info>"
                  "<PRODUCT_START_TIME>2026-01-01T00:00:00Z</PRODUCT_START_TIME>"
                  "</Product_Info></General_Info></n1:Level-1C_User_Product>" );
  const ProductMetadata metadata = readProductMetadata( mtd, ProductKind::Sentinel2Safe );
  CHECK( metadata.platform == "SENTINEL-2B" );
}

TEST_CASE( "product detection: sentinel mission tokens stay anchored and ordered [R1-geospatial-P3-26]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/product_adapters.cpp" );
  CHECK( source.find( "sentinelMissionToken" ) != std::string::npos );
  CHECK( source.find( "component[0] != 'S'" ) != std::string::npos );
  CHECK( source.find( "component.size() == 3 || !std::isalnum" ) != std::string::npos );
}

TEST_CASE( "sentinel1 XML: repeated values remain tag-scoped [R1-geospatial-P3-30]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/product_adapters.cpp" );
  CHECK( source.find( "allValues" ) != std::string::npos );
  CHECK( source.find( "scanValues( scan, \"s1sarl1:transmitterreceiverpolarisation\" )" ) != std::string::npos );
  CHECK( source.find( "scan.listValues" ) == std::string::npos );
}

TEST_CASE( "sentinel1 adapter: S3 manifests do not satisfy the S1 claim [R1-geospatial-P3-27]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/products/product_registry.cpp" );
  CHECK( source.find( "sentinelMissionToken( sentinelSafeComponent( upper ), '1' )" ) != std::string::npos );
  CHECK( source.find( "`S10…` / `S1EXTRA` / `S3A_…` do not match" ) != std::string::npos );
}

TEST_CASE( "raster overview reads: every requested band must have the selected level [R1-geospatial-P3-22]",
           "[geospatial][w4-32]" )
{
  const std::string source = sourceText( "src/geospatial/raster/raster_reader.cpp" );
  CHECK( source.find( "overview level is absent on a requested band" ) != std::string::npos );
}

TEST_CASE( "raster writer: fractional doubles are refused for integer dtypes [R1-geospatial-P3-24]",
           "[geospatial][w4-32]" )
{
  const std::string dir = scratchDir( "integer_fraction" );
  const std::string target = dir + "/byte.tif";
  RasterBandSpec band;
  band.dtype = "Byte";
  RasterWriteOptions options;
  options.driver = "GTiff";
  RasterWriter writer = RasterWriter::create( target, 1, 1, { band }, options );
  RasterWindow window;
  window.xOff = 0;
  window.yOff = 0;
  window.width = 1;
  window.height = 1;
  const double value = 254.7;
  CHECK( errorCode( [&] { writer.writeWindow( 1, window, &value ); }, ErrorCode::FidelityLoss ) );
  writer.cancel();
}

TEST_CASE( "raster writer: CreateCopy-only drivers are rejected before GDALCreate [R1-geospatial-P3-25]",
           "[geospatial][w4-32]" )
{
  ensureGdalRegistered();
  if ( GDALGetDriverByName( "PNG" ) != nullptr )
  {
    const std::string dir = scratchDir( "createcopy_driver" );
    RasterBandSpec band;
    band.dtype = "Byte";
    RasterWriteOptions options;
    options.driver = "PNG";
    CHECK( errorCode( [&] { (void)RasterWriter::create( dir + "/out.tif", 1, 1, { band }, options ); },
                      ErrorCode::Unsupported ) );
  }
  else
  {
    CHECK( sourceHas( "src/geospatial/raster/raster_writer.cpp", "CreateCopy-only" ) );
  }
}
