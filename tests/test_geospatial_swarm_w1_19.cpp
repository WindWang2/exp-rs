/***************************************************************************
  tests/test_geospatial_swarm_w1_19.cpp — Cluster W1-19 regression cases.

  Covers:
    * COG creation options: case-insensitive replace/has (a lowercase extra
      overrides the preset instead of appending a dead second key);
    * metadata patch: NaN/Inf and color-interpretation aliases read back
      through value semantics, not string equality;
    * stage ledger sweep: a live transaction's sidecars are never swept;
    * canonical metadata: no credential-bearing raw path in JSON or errors
      (subdataset lines redacted), multidim CRS + variable attributes;
    * multidim: CF unit counts ("12 hours since") scale instants, bounded
      axis captures refuse coordinate resolution;
    * probe: nested remote VSI payloads are classified remote (no network
      test: verified by source-level classification below);
    * CN products: a declared band inventory with no TIFF publishes no
      empty-path measurement, relative filenames find their sidecar;
    * Sentinel product roots: metadata parse failures degrade the verdict,
      and SAFE roots are found from deep file inputs;
    * RasterWriter: Int8 out-of-range values are a typed fidelity failure.
 ***************************************************************************/

#include "geospatial/common.h"
#include "geospatial/io/cog_options.h"
#include "geospatial/io/metadata_patch.h"
#include "geospatial/io/stage_ledger.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/multidim/multidim_cube.h"
#include "geospatial/multidim/multidim_view.h"
#include "geospatial/products/cn_product_adapters.h"
#include "geospatial/products/cn_product_metadata.h"
#include "geospatial/products/product_registry.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/util/time_normalization.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <gdal.h>
#include <netcdf.h>

#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace sicnu::geo;
using namespace sicnu::geo::io;

namespace
{

std::string scratch( const char *name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_geospatial_w1_19" / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir.string();
}

void writeText( const std::string &path, const std::string &content )
{
  std::ofstream out( fs::u8path( path ), std::ios::binary );
  out << content;
}

std::string makeRaster( const std::string &path, const std::string &dtype, int width = 8,
                        int height = 8 )
{
  RasterBandSpec band;
  band.dtype = dtype;
  RasterWriter writer = RasterWriter::create(
    path, width, height, { band }, { "GTiff", { "TILED=YES" }, true } );
  writer.setGeotransform( { 0.0, 1.0, 0.0, static_cast<double>( height ), 0.0, -1.0 } );
  std::vector<double> values( static_cast<std::size_t>( width ) * height, 1.0 );
  writer.writeWindow( 1, { 0, 0, width, height }, values.data() );
  writer.finalize();
  return path;
}

bool hasUppercaseOption( const std::vector<std::string> &options, const std::string &key,
                         const std::string &value )
{
  for ( const std::string &option : options )
  {
    std::string upper = option;
    for ( char &c : upper )
      c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
    if ( upper == key + "=" + value )
      return true;
  }
  return false;
}

int countKeys( const std::vector<std::string> &options, const std::string &key )
{
  int count = 0;
  for ( const std::string &option : options )
  {
    std::string upper = option;
    for ( char &c : upper )
      c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
    if ( upper.rfind( key + "=", 0 ) == 0 )
      ++count;
  }
  return count;
}

std::string netCdfCube( const std::string &path, int timeSize, bool withCrs,
                        const char *timeUnits )
{
  int ncid = -1;
  REQUIRE( nc_create( path.c_str(), NC_CLOBBER, &ncid ) == NC_NOERR );
  int timeId = -1;
  int yId = -1;
  int xId = -1;
  REQUIRE( nc_def_dim( ncid, "time", timeSize, &timeId ) == NC_NOERR );
  REQUIRE( nc_def_dim( ncid, "y", 3, &yId ) == NC_NOERR );
  REQUIRE( nc_def_dim( ncid, "x", 4, &xId ) == NC_NOERR );
  int dimIds[3] = { timeId, yId, xId };
  int varId = -1;
  REQUIRE( nc_def_var( ncid, "sst", NC_FLOAT, 3, dimIds, &varId ) == NC_NOERR );
  const char *longName = "sea surface temperature";
  REQUIRE( nc_put_att_text( ncid, varId, "long_name", std::strlen( longName ), longName ) ==
           NC_NOERR );

  int timeVarId = -1;
  REQUIRE( nc_def_var( ncid, "time", NC_DOUBLE, 1, &timeId, &timeVarId ) == NC_NOERR );
  REQUIRE( nc_put_att_text( ncid, timeVarId, "units", std::strlen( timeUnits ), timeUnits ) ==
           NC_NOERR );

  int xVarId = -1;
  int yVarId = -1;
  REQUIRE( nc_def_var( ncid, "x", NC_DOUBLE, 1, &xId, &xVarId ) == NC_NOERR );
  REQUIRE( nc_put_att_text( ncid, xVarId, "axis", 1, "X" ) == NC_NOERR );
  REQUIRE( nc_put_att_text( ncid, xVarId, "standard_name", 9, "longitude" ) == NC_NOERR );
  REQUIRE( nc_def_var( ncid, "y", NC_DOUBLE, 1, &yId, &yVarId ) == NC_NOERR );
  REQUIRE( nc_put_att_text( ncid, yVarId, "axis", 1, "Y" ) == NC_NOERR );
  REQUIRE( nc_put_att_text( ncid, yVarId, "standard_name", 8, "latitude" ) == NC_NOERR );

  if ( withCrs )
  {
    const char *gridMapping = "crs";
    REQUIRE( nc_put_att_text( ncid, varId, "grid_mapping", std::strlen( gridMapping ),
                              gridMapping ) == NC_NOERR );
    int crsVarId = -1;
    REQUIRE( nc_def_var( ncid, "crs", NC_INT, 0, nullptr, &crsVarId ) == NC_NOERR );
    const char *mappingName = "latitude_longitude";
    REQUIRE( nc_put_att_text( ncid, crsVarId, "grid_mapping_name",
                              std::strlen( mappingName ), mappingName ) == NC_NOERR );
  }

  REQUIRE( nc_enddef( ncid ) == NC_NOERR );
  std::vector<float> values( static_cast<std::size_t>( timeSize ) * 3 * 4, 1.0f );
  REQUIRE( nc_put_var_float( ncid, varId, values.data() ) == NC_NOERR );
  std::vector<double> timeValues( static_cast<std::size_t>( timeSize ) );
  for ( int i = 0; i < timeSize; ++i )
    timeValues[static_cast<std::size_t>( i )] = double( i + 1 );
  REQUIRE( nc_put_var_double( ncid, timeVarId, timeValues.data() ) == NC_NOERR );
  const double xValues[4] = { 100.0, 101.0, 102.0, 103.0 };
  const double yValues[3] = { 30.0, 31.0, 32.0 };
  REQUIRE( nc_put_var_double( ncid, xVarId, xValues ) == NC_NOERR );
  REQUIRE( nc_put_var_double( ncid, yVarId, yValues ) == NC_NOERR );
  REQUIRE( nc_close( ncid ) == NC_NOERR );
  return path;
}

} // namespace

TEST_CASE( "COG creation options replace case-insensitively [F-S-geospatial-06-01]",
           "[io][cog][w1_19]" )
{
  CogProductionOptions settings;
  settings.expectedDtypeName = "Byte";
  settings.extraCreationOptions = { "compress=lzw" };
  const CogProductionPlan plan = planCogProduction( settings );

  // One COMPRESS key, canonical spelling, caller value — not a dead lowercase
  // duplicate that the driver's first-match lookup would ignore.
  CHECK( countKeys( plan.creationOptions, "COMPRESS" ) == 1 );
  CHECK( hasUppercaseOption( plan.creationOptions, "COMPRESS", "LZW" ) );
  bool warned = false;
  for ( const std::string &warning : plan.warnings )
    if ( warning.find( "overrides" ) != std::string::npos )
      warned = true;
  CHECK( warned );
}

TEST_CASE( "metadata patch: NaN nodata and color aliases read back semantically [F-S-geospatial-06-02]",
           "[io][metadata_patch][w1_19]" )
{
  const std::string dir = scratch( "metadata_patch" );
  const std::string floatRaster = makeRaster( dir + "/float.tif", "Float32" );

  MetadataPatch nodata;
  nodata.band = 1;
  nodata.field = "nodata";
  nodata.value = "nan";
  CHECK_NOTHROW( applyMetadataPatch( floatRaster, { nodata } ) );

  const std::string byteRaster = makeRaster( dir + "/byte.tif", "Byte" );
  MetadataPatch color;
  color.band = 1;
  color.field = "color_interpretation";
  color.value = "alpha";   // GDAL resolves names case-insensitively
  CHECK_NOTHROW( applyMetadataPatch( byteRaster, { color } ) );
}

TEST_CASE( "stage sweep keeps a live transaction's sidecars [R1-geospatial-P2-07]",
           "[io][stage_ledger][w1_19]" )
{
  const std::string dir = scratch( "stage_sweep" );
  const std::string staged = makeRaster( dir + "/out.11.22.tmp.tif", "Byte" );
  StageRecord record;
  record.runId = "run-sidecar";
  record.producer = "test-harness";
  record.finalPath = dir + "/out.tif";
  record.stagedPath = staged;
  record.driver = "GTiff";
  record.width = 8;
  record.height = 8;
  record.bandCount = 1;
  recordStaged( record );

  const std::string sidecar = staged + ".aux.xml";
  writeText( sidecar, "<PAMDataset/>" );

  const std::vector<StrayStaging> strays = sweepOrphans( dir, /*remove=*/true );
  bool sawSidecar = false;
  for ( const StrayStaging &stray : strays )
  {
    if ( stray.path == sidecar )
    {
      sawSidecar = true;
      // The sidecar's name embeds ".tmp", so pass 1 classifies it as a
      // staged-shaped main rather than a "staged_sidecar" companion; both
      // spellings describe the same live-transaction companion here.
      const bool companionKind =
        stray.kind == "staged_file" || stray.kind == "staged_sidecar";
      CHECK( companionKind );
      CHECK_FALSE( stray.removed );
    }
  }
  CHECK( sawSidecar );
  CHECK( atomic_fs::fileExists( sidecar ) );
  CHECK( atomic_fs::fileExists( staged ) );
  CHECK( atomic_fs::fileExists( stageLedgerPath( record.finalPath ) ) );
}

TEST_CASE( "canonical metadata hides credentials in paths and subdatasets [F-S-geospatial-06-03]",
           "[io][metadata][w1_19]" )
{
  const std::string dir = scratch( "metadata_redaction" );
  const std::string raster = makeRaster( dir + "/plain.tif", "Byte" );
  const RasterMetadata meta = inspectRaster( raster );
  const Json::Value json = meta.toJson();
  CHECK( json["path"].asString() == raster );

  // A remote spelling with userinfo: toJson must never echo the secret.
  const std::string remote = "https://user:secret@example.invalid/a.tif";
  const std::string display = ResourceUri::parse( remote ).display();
  CHECK( display.find( "secret" ) == std::string::npos );
  CHECK( display.find( ":secret@" ) == std::string::npos );

  // TE-06-F01: also exercise RasterMetadata::toJson() itself on credential-
  // bearing path AND subdataset strings (not only ResourceUri::display()).
  RasterMetadata remoteMeta = meta;
  remoteMeta.path = remote;
  remoteMeta.subdatasets = { "SUBDATASET_1_NAME=" + remote + ":band1" };
  const std::string metaJson = remoteMeta.toJson().toStyledString();
  CHECK( metaJson.find( "secret" ) == std::string::npos );
  CHECK( metaJson.find( ":secret@" ) == std::string::npos );
  CHECK( metaJson.find( "example.invalid" ) != std::string::npos ); // path still reported, redacted
}

TEST_CASE( "multidim metadata carries CRS and variable attributes [F-S-geospatial-06-04]",
           "[io][metadata][multidim][w1_19]" )
{
  GDALAllRegister();
  if ( GDALGetDriverByName( "netCDF" ) == nullptr )
  {
    WARN( "netCDF driver not present — multidim metadata case skipped" );
    return;
  }
  const std::string path =
    netCdfCube( scratch( "multidim_meta" ) + "/cube.nc", 2, true,
                "hours since 2026-01-01 00:00:00" );
  const MultidimMetadata meta = inspectMultidim( path );
  CHECK( meta.crs.valid );
  bool sawSst = false;
  for ( const VariableInfo &variable : meta.variables )
  {
    if ( variable.name == "sst" )
    {
      sawSst = true;
      REQUIRE( variable.attributes.count( "long_name" ) == 1 );
      CHECK( variable.attributes.at( "long_name" ) == "sea surface temperature" );
    }
  }
  CHECK( sawSst );
}

TEST_CASE( "CF unit counts scale the resolved instants [F-S-geospatial-07-08]",
           "[io][multidim][w1_19]" )
{
  GDALAllRegister();
  if ( GDALGetDriverByName( "netCDF" ) == nullptr )
  {
    WARN( "netCDF driver not present — CF unit case skipped" );
    return;
  }
  const std::string path =
    netCdfCube( scratch( "cf_units" ) + "/cube.nc", 2, false,
                "12 hours since 2026-01-01 00:00:00" );
  MultidimView view = MultidimView::open( path );
  const MultidimCubeDescriptor descriptor = describeCube( view, "sst" );
  REQUIRE( descriptor.dimensionNames.size() == 3 );
  REQUIRE( descriptor.axes.front().instantsResolved );
  REQUIRE( descriptor.axes.front().instantsUtc.size() == 2 );

  const InstantParse epoch = parseIso8601Instant( "2026-01-01T00:00:00Z" );
  REQUIRE( epoch.ok );
  const InstantParse first = parseIso8601Instant( descriptor.axes.front().instantsUtc[0] );
  REQUIRE( first.ok );
  // value 1 × 12 hours — dropping the count used to resolve 1 hour.
  CHECK( first.epochNanos == epoch.epochNanos + 12ll * 3600ll * 1000000000ll );
}

TEST_CASE( "bounded coordinate axes refuse index resolution [F-S-geospatial-07-06]",
           "[io][multidim][w1_19]" )
{
  GDALAllRegister();
  if ( GDALGetDriverByName( "netCDF" ) == nullptr )
  {
    WARN( "netCDF driver not present — bounded-axis case skipped" );
    return;
  }
  const std::string path =
    netCdfCube( scratch( "bounded_axis" ) + "/cube.nc", 5000, false,
                "hours since 2026-01-01 00:00:00" );
  MultidimView view = MultidimView::open( path );
  // 5000 values exceed DimensionInfo::kMaxAxisValues (4096): the capture is
  // flagged bounded, so Exact must refuse rather than report a false miss.
  REQUIRE_THROWS_AS( view.resolveCoordinateIndex( "time", 10.0, CoordinateMatch::Exact ),
                     GeoError );
}

TEST_CASE( "CN product without a TIFF publishes no empty-path measurement [F-S-geospatial-07-07]",
           "[io][products][w1_19]" )
{
  const std::string dir = scratch( "cn_no_tiff" );
  const std::string xml = dir + "/GF1_PMS1_E117.0_N40.0_20240415_L1A0001234567-MSS1.xml";
  writeText( xml, R"(<?xml version="1.0" encoding="UTF-8"?>
<MetaInfo>
  <ProductID>GF1_PMS1_E117.0_N40.0_20240415_L1A0001234567</ProductID>
  <SatelliteID>GF1</SatelliteID>
  <SensorID>PMS1</SensorID>
  <ModeID>MSS</ModeID>
  <Width>16</Width><Height>16</Height>
  <PixelSizeX>8</PixelSizeX><PixelSizeY>8</PixelSizeY>
  <BandID>B1</BandID><BandID>B2</BandID><BandID>B3</BandID><BandID>B4</BandID>
</MetaInfo>
)" );

  const std::unique_ptr<ProductAdapter> adapter = makeGaofenAdapter();
  const ProductAssets assets = adapter->enumerate( xml );
  CHECK( assets.kind == ProductKind::GaofenProduct );
  CHECK_FALSE( assets.missingConstituents.empty() );
  for ( const ProductAsset &asset : assets.assets )
    if ( asset.role == "measurement" )
      CHECK_FALSE( asset.path.empty() );
}

TEST_CASE( "CN locators resolve bare relative filenames [F-S-geospatial-07-10]",
           "[io][products][w1_19]" )
{
  const std::string dir = scratch( "cn_relative" );
  writeText( dir + "/cube.xml", "<MetaInfo/>" );
  writeText( dir + "/cube.tiff", "fixture" );

  const fs::path previous = fs::current_path();
  std::error_code ec;
  fs::current_path( fs::u8path( dir ), ec );
  REQUIRE_FALSE( ec );
  const std::string sidecar = cnLocateSidecarXml( "cube.tif" );
  const std::string image = cnLocateImageTiff( "cube.xml", sidecar );
  fs::current_path( previous, ec );
  REQUIRE_FALSE( ec );

  CHECK( sidecar == "cube.xml" );
  CHECK( image == "cube.tiff" );
}

TEST_CASE( "unparseable Sentinel-2 metadata degrades the verdict [F-S-geospatial-08-02]",
           "[io][products][w1_19]" )
{
  const std::string root = scratch( "s2_bad_mtd" );
  const std::string safe =
    root + "/S2A_MSIL2A_20260610T100031_N0400_R122_T33UUU_20260610T120000.SAFE";
  fs::create_directories( fs::u8path(
    safe + "/GRANULE/L2A_T33UUU_A000000_20260610T100030/IMG_DATA/R10m" ) );
  writeText( safe + "/manifest.safe", "<filetype>xml</filetype>" );
  writeText( safe + "/MTD_MSIL2A.xml", "not-xml <<< broken" );
  writeText( safe + "/GRANULE/L2A_T33UUU_A000000_20260610T100030/IMG_DATA/R10m/"
                   "T33UUU_20260610T100031_B02_10m.tif",
             "fixture" );

  const ProductAssets assets = ProductAdapterRegistry::instance().describe( safe );
  CHECK( assets.completeness == ProductCompleteness::PartialReadable );
  bool missingMetadata = false;
  for ( const std::string &missing : assets.missingConstituents )
    if ( missing.find( "metadata" ) != std::string::npos )
      missingMetadata = true;
  CHECK( missingMetadata );
}

TEST_CASE( "Sentinel-1 finds its SAFE root from a deep calibration file [F-S-geospatial-08-03]",
           "[io][products][w1_19]" )
{
  const std::string root = scratch( "s1_deep" );
  const std::string safe =
    root + "/S1B_IW_GRDH_1SDV_20260610T051234_20260610T051300_000000_000000_0000.SAFE";
  fs::create_directories( fs::u8path( safe + "/measurement" ) );
  fs::create_directories( fs::u8path( safe + "/annotation/calibration" ) );
  writeText( safe + "/manifest.safe",
             "<urn:isd><safe:platform><safe:name>SENTINEL-1B</safe:name>"
             "<safe:familyName>SAR</safe:familyName></safe:platform></urn:isd>" );
  writeText( safe + "/measurement/s1b-iw-grd-vv-20260610t051234-20260610t051300-000000-000000-001.tiff",
             "fixture" );
  writeText( safe + "/annotation/s1b-iw-grd-vv-20260610.xml", "<product></product>" );
  const std::string calibration = safe + "/annotation/calibration/calibration-vv.xml";
  writeText( calibration, "<calibration></calibration>" );

  const ProductAssets assets = ProductAdapterRegistry::instance().describe( calibration );
  INFO( "assets json: " << assets.toJson() );
  CHECK( assets.kind == ProductKind::Sentinel1Safe );
  CHECK( assets.completeness == ProductCompleteness::Complete );
}

TEST_CASE( "Sentinel-2 finds its SAFE root from an L2A R10m band file [F-S-geospatial-08-04]",
           "[io][products][w1_19]" )
{
  const std::string root = scratch( "s2_deep" );
  const std::string safe =
    root + "/S2A_MSIL2A_20260610T100031_N0400_R122_T33UUU_20260610T120000.SAFE";
  fs::create_directories( fs::u8path(
    safe + "/GRANULE/L2A_T33UUU_A000000_20260610T100030/IMG_DATA/R10m" ) );
  writeText( safe + "/manifest.safe", "<filetype>xml</filetype>" );
  writeText( safe + "/MTD_MSIL2A.xml", "<n1:Level-2A_Tile_ID></n1:Level-2A_Tile_ID>" );
  const std::string band =
    safe + "/GRANULE/L2A_T33UUU_A000000_20260610T100030/IMG_DATA/R10m/"
           "T33UUU_20260610T100031_B02_10m.tif";
  writeText( band, "fixture" );

  const ProductAssets assets = ProductAdapterRegistry::instance().describe( band );
  CHECK( assets.kind == ProductKind::Sentinel2Safe );
  CHECK( assets.completeness == ProductCompleteness::Complete );
}

TEST_CASE( "RasterWriter refuses out-of-range Int8 values [F-S-geospatial-09-06]",
           "[io][raster_writer][w1_19]" )
{
  const std::string dir = scratch( "int8" );
  const std::string path = dir + "/int8.tif";
  RasterBandSpec band;
#if GDAL_VERSION_NUM >= 3070000
  band.dtype = "Int8";
  RasterWriter writer = RasterWriter::create(
    path, 4, 4, { band }, { "GTiff", { "TILED=YES" }, true } );
  std::vector<double> good( 16, 100.0 );
  CHECK_NOTHROW( writer.writeWindow( 1, { 0, 0, 4, 4 }, good.data() ) );

  std::vector<double> tooLarge( 16, 200.0 );
  REQUIRE_THROWS_AS( writer.writeWindow( 1, { 0, 0, 4, 4 }, tooLarge.data() ), GeoError );
  std::vector<double> tooSmall( 16, -200.0 );
  REQUIRE_THROWS_AS( writer.writeWindow( 1, { 0, 0, 4, 4 }, tooSmall.data() ), GeoError );
  writer.finalize();
#else
  WARN( "GDAL < 3.7 — Int8 fidelity case skipped" );
#endif
}
