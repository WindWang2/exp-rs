// tests/test_geospatial_probe_ocr_p1_2776.cpp
//
// OCR P1 #2776 — ProbeResult::toJson() must never leak credentials that
// survive in the raw path string: token-only userinfo ("http://TOKEN@host")
// and presigned signature query values ("X-Amz-Signature=…", "sig=…") are
// masked through the single sicnu::url::redact() helper, while local paths
// keep their original spelling. probeResource is strict — a resource it
// cannot open throws — so the remote cases ride a loopback server serving a
// REAL raster behind a credential-bearing URL, and the local case synthesizes
// an openable GeoTIFF. Canary values prove the mask.

#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>

#include <gdal.h>

#include <vector>

#include "geospatial/probe/probe.h"
#include "support/http_range_server.h"

namespace
{

std::vector<unsigned char> makeTinyGeoTiff( const QString &path )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  constexpr int W = 8, H = 8;
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
  GDALSetGeoTransform( ds, gt );
  GDALSetProjection(
    ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
  std::vector<float> line( W, 1.0f );
  for ( int row = 0; row < H; ++row )
    GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
  GDALClose( ds );

  QFile f( path );
  REQUIRE( f.open( QIODevice::ReadOnly ) );
  const QByteArray bytes = f.readAll();
  return std::vector<unsigned char>( bytes.cbegin(), bytes.cend() );
}

} // namespace

TEST_CASE( "ProbeResult::toJson masks token-only userinfo and signed queries (#2776)",
           "[ocr_p1_2776]" )
{
  QTemporaryDir dir;
  const std::vector<unsigned char> payload =
    makeTinyGeoTiff( dir.filePath( QStringLiteral( "scene.tif" ) ) );
  sicnu::geo::testsupport::HttpRangeServer server( payload );

  // The loopback origin doubles as the credential carrier: token-only
  // userinfo plus AWS presign-style and generic signature query values —
  // all pointing at a resource GDAL CAN open, so the probe succeeds and the
  // result reaches toJson().
  const std::string url =
    "http://TOPSECRET-TOKEN@127.0.0.1:" + std::to_string( server.port() ) +
    "/fixture.tif?X-Amz-Algorithm=AWS4-HMAC-SHA256"
    "&X-Amz-Signature=CANARY-SIGNATURE-VALUE&sig=CANARY-SIG";

  const auto result = sicnu::geo::probeResource( url, {} );
  const auto json = result.toJson();
  const std::string serialized = json["path"].asString();
  INFO( "redacted path: " + serialized );
  CHECK( serialized.find( "TOPSECRET-TOKEN" ) == std::string::npos );
  CHECK( serialized.find( "CANARY-SIGNATURE-VALUE" ) == std::string::npos );
  CHECK( serialized.find( "CANARY-SIG" ) == std::string::npos );
  // The URL stays readable: scheme, host and path survive redaction.
  CHECK( serialized.find( "127.0.0.1" ) != std::string::npos );
  CHECK( serialized.find( "/fixture.tif" ) != std::string::npos );

  // display_path carries the same contract.
  const std::string display = json["display_path"].asString();
  CHECK( display.find( "TOPSECRET-TOKEN" ) == std::string::npos );
  CHECK( display.find( "CANARY-SIGNATURE-VALUE" ) == std::string::npos );
}

TEST_CASE( "ProbeResult::toJson keeps local paths verbatim (#2776)",
           "[ocr_p1_2776]" )
{
  QTemporaryDir dir;
  const QString local = dir.filePath( QStringLiteral( "scene.tif" ) );
  ( void )makeTinyGeoTiff( local );

  const auto result = sicnu::geo::probeResource( local.toStdString(), {} );
  const auto json = result.toJson();
  CHECK( json["path"].asString() == local.toStdString() );
}
