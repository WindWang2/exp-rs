/***************************************************************************
  tests/test_stac_cog_batch.cpp — phase-2 WP D: batch COG validation seam.

  Seams under test (public surface only):
  * sicnu::geo::validateCogBatch — whole-item / whole-page batches over the
    LOCAL loopback HTTP fixture (never any external origin): input-order
    results, per-asset budget → "unreachable" without blocking others,
    batch-level cancel, progress callbacks
  * sicnu::geo::cogBatchReportToJson — kind + honest counters
  * StacBrowserDialog batch actions — validatePageCogs / validateItemCogs /
    exportCogBatchReport with the badge state machine intact
 ***************************************************************************/

#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMetaObject>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QtTest>

#include <json/json.h>

#include <cstdlib>

#include "support/sicnu_test_portability.h"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/dialogs/stac_browser_dialog.h"
#include "geospatial/cog/cog_batch.h"
#include "geospatial/cog/cog_presets.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/convert/raster_convert.h"
#include "support/http_range_server.h"

#include <qgsapplication.h>
#include <qgsmapcanvas.h>

namespace fs = std::filesystem;

namespace
{
void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_stac_cog_batch";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_test_stac_cog_batch" / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir.string();
}

std::vector<unsigned char> readFileBytes( const std::string &path )
{
  std::ifstream in( path, std::ios::binary );
  return std::vector<unsigned char>( ( std::istreambuf_iterator<char>( in ) ),
                                     std::istreambuf_iterator<char>() );
}

std::string makeCogFile( const std::string &dir )
{
  const std::string plain = ( fs::path( dir ) / "plain.tif" ).string();
  {
    sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
      plain, 64, 64, { {} }, sicnu::geo::RasterWriteOptions{} );
    sicnu::geo::RasterWindow full;
    full.width = 64;
    full.height = 64;
    std::vector<double> values( 64ull * 64, 1.0 );
    writer.writeWindow( 1, full, values.data() );
    writer.finalize();
  }
  const std::string cog = ( fs::path( dir ) / "cog.tif" ).string();
  sicnu::geo::makeCog( plain, cog, sicnu::geo::CogPreset::LosslessScientific );
  return cog;
}

std::string makePlainTif( const std::string &dir )
{
  const std::string plain = ( fs::path( dir ) / "plain_source.tif" ).string();
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
    plain, 64, 64, { {} }, sicnu::geo::RasterWriteOptions{} );
  sicnu::geo::RasterWindow full;
  full.width = 64;
  full.height = 64;
  std::vector<double> values( 64ull * 64, 1.0 );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();
  return plain;
}

/// STAC item feature with ONE COG-like asset pointing at @p href; extra
/// assets are added by the multi-asset helper below (whole-item batches).
QVariantMap featureWithCogAssets( const QString &itemId, const QStringList &hrefs )
{
  QVariantMap assets;
  for ( int i = 0; i < hrefs.size(); ++i )
  {
    QVariantMap asset;
    asset.insert( QStringLiteral( "href" ), hrefs[i] );
    asset.insert( QStringLiteral( "type" ), QStringLiteral( "image/tiff; application=geotiff" ) );
    assets.insert( QStringLiteral( "image%1" ).arg( i ), asset );
  }
  QVariantMap feature;
  feature.insert( QStringLiteral( "id" ), itemId );
  feature.insert( QStringLiteral( "properties" ), QVariantMap{} );
  feature.insert( QStringLiteral( "assets" ), assets );
  return feature;
}

/// RAII env override (loopback fixture opt-ins, same discipline as the
/// phase-1 STAC suites).
class ScopedEnvFlag
{
  public:
    ScopedEnvFlag( const char *name, const char *value )
      : mName( name ), mHadValue( std::getenv( name ) != nullptr )
    {
      if ( mHadValue )
        mOldValue = std::getenv( name );
      sicnu_test::setEnv( name, value );
    }
    ~ScopedEnvFlag()
    {
      if ( mHadValue )
        sicnu_test::setEnv( mName, mOldValue );
      else
        sicnu_test::unsetEnv( mName );
    }
    ScopedEnvFlag( const ScopedEnvFlag & ) = delete;
    ScopedEnvFlag &operator=( const ScopedEnvFlag & ) = delete;

  private:
    std::string mName;
    bool mHadValue;
    std::string mOldValue;
};

} // namespace

TEST_CASE( "validateCogBatch validates every served asset in input order",
           "[stac_cog_batch][kernel]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "ordered" );
  const std::string cog = makeCogFile( dir );
  const std::string plain = makePlainTif( dir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );
  sicnu::geo::testsupport::HttpRangeServer plainServer( readFileBytes( plain ) );
  sicnu::geo::testsupport::HttpRangeServer errorServer(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::ServerError );

  const std::vector<sicnu::geo::CogBatchItem> items = sicnu::geo::validateCogBatch(
    { cogServer.url(), plainServer.url(), errorServer.url() } );

  REQUIRE( items.size() == 3 );
  // One bad origin never blocks the others; every asset reports a badge-state
  // verdict, never a thrown failure.
  CHECK( items[0].state == "pass" );
  CHECK( items[0].report.acceptsRanges );
  CHECK( items[1].state == "fail" );
  CHECK_FALSE( items[1].reason.empty() );
  CHECK( items[2].state == "unreachable" );
  CHECK_FALSE( items[2].reason.empty() );
}

TEST_CASE( "validateCogBatch honours the batch-level cancel for unstarted assets",
           "[stac_cog_batch][kernel][cancel]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "cancel" );
  const std::string cog = makeCogFile( dir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );
  sicnu::geo::testsupport::HttpRangeServer errorServer(
    readFileBytes( cog ), sicnu::geo::testsupport::ServerBehavior::ServerError );

  // Cancel everything before it starts: every asset reports "cancelled"
  // with its reason and none is ever opened (empty reports).
  const std::vector<sicnu::geo::CogBatchItem> items = sicnu::geo::validateCogBatch(
    { cogServer.url(), errorServer.url() }, {}, []( const std::string & ) { return true; } );

  REQUIRE( items.size() == 2 );
  for ( const sicnu::geo::CogBatchItem &item : items )
  {
    CHECK( item.state == "cancelled" );
    CHECK_FALSE( item.reason.empty() );
  }
}

TEST_CASE( "an exhausted per-asset budget reports unreachable without blocking others",
           "[stac_cog_batch][kernel][timeout]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "budget" );
  const std::string cog = makeCogFile( dir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );

  // GOAL budget boundary: a zero per-asset budget exhausts before the first
  // phase boundary, so every asset surfaces "unreachable" + a timeout reason
  // — the batch itself still completes honestly.
  sicnu::geo::CogBatchOptions options;
  options.perAssetBudgetSeconds = 0;
  const std::vector<sicnu::geo::CogBatchItem> items =
    sicnu::geo::validateCogBatch( { cogServer.url(), cogServer.url() }, options );

  REQUIRE( items.size() == 2 );
  for ( const sicnu::geo::CogBatchItem &item : items )
  {
    CHECK( item.state == "unreachable" );
    CHECK( item.reason.find( "budget" ) != std::string::npos );
  }
}

TEST_CASE( "validateCogBatch reports progress once per finished asset",
           "[stac_cog_batch][kernel][progress]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratch( "progress" );
  const std::string plain = makePlainTif( dir );
  sicnu::geo::testsupport::HttpRangeServer plainServer( readFileBytes( plain ) );

  // The callbacks fire from the kernel's worker threads — recorded through
  // atomics, never an unsynchronized container.
  std::atomic<int> lastDone{ -1 };
  std::atomic<int> lastTotal{ -1 };
  std::atomic<int> callCount{ 0 };
  const std::vector<sicnu::geo::CogBatchItem> items = sicnu::geo::validateCogBatch(
    { plainServer.url(), plainServer.url(), plainServer.url() }, {}, {},
    [ &lastDone, &lastTotal, &callCount ]( int done, int total ) {
      lastDone.store( done );
      lastTotal.store( total );
      callCount.fetch_add( 1 );
    } );

  REQUIRE( items.size() == 3 );
  CHECK( callCount.load() == 3 );   // exactly one callback per finished asset
  CHECK( lastDone.load() == 3 );    // the final callback reports completion
  CHECK( lastTotal.load() == 3 );
}

TEST_CASE( "cogBatchReportToJson aggregates the honest counters", "[stac_cog_batch][json]" )
{
  const std::vector<sicnu::geo::CogBatchItem> items( 2 );
  const Json::Value doc = sicnu::geo::cogBatchReportToJson( items );
  CHECK( doc["kind"].asString() == "cog_batch" );
  CHECK( doc["counts"]["total"].asInt() == 2 );
  CHECK( doc["items"].isArray() );
}

TEST_CASE( "StacBrowserDialog batch validates the whole page and exports JSON",
           "[stac_cog_batch][dialog][page]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  QTemporaryDir outDir;
  REQUIRE( outDir.isValid() );
  const std::string fileDir = scratch( "dialog_page" );
  const std::string cog = makeCogFile( fileDir );
  const std::string plain = makePlainTif( fileDir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );
  sicnu::geo::testsupport::HttpRangeServer plainServer( readFileBytes( plain ) );

  QgsMapCanvas canvas;
  StacBrowserDialog dialog( &canvas );

  QVariantList features;
  features.append( featureWithCogAssets( QStringLiteral( "cog-item" ),
                                         { QString::fromStdString( cogServer.url() ) } ) );
  features.append( featureWithCogAssets( QStringLiteral( "plain-item" ),
                                         { QString::fromStdString( plainServer.url() ) } ) );
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted", Q_ARG( QVariantList, features ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  // The per-row phase-1 schedule drains first, then the explicit batch runs.
  REQUIRE( QTest::qWaitFor( [&dialog] { return dialog.cogValidationsInFlight() == 0; }, 60000 ) );

  int finishedTotal = -1;
  int finishedPass = -1;
  QObject::connect( &dialog, &StacBrowserDialog::cogBatchFinished,
                    [ &finishedTotal, &finishedPass ]( int total, int pass, int, int, int, int ) {
                      finishedTotal = total;
                      finishedPass = pass;
                    } );

  REQUIRE( dialog.collectPageCogUrls().size() == 2 );
  dialog.validatePageCogs();
  CHECK( dialog.cogBatchRunning() );
  REQUIRE( QTest::qWaitFor( [&dialog] { return !dialog.cogBatchRunning(); }, 60000 ) );
  REQUIRE( finishedTotal == 2 );
  REQUIRE( finishedPass == 1 );
  // The batch landing feeds the badge column with the same verdicts.
  CHECK( dialog.cogBadgeForRow( 0 ) == dialog.tr( "pass" ) );
  CHECK( dialog.cogBadgeForRow( 1 ).startsWith( dialog.tr( "fail: " ) ) );

  const QString exportPath = outDir.filePath( QStringLiteral( "cog-batch-report.json" ) );
  REQUIRE( dialog.exportCogBatchReport( exportPath ) );
  QFile exported( exportPath );
  REQUIRE( exported.open( QIODevice::ReadOnly ) );
  const QJsonDocument document = QJsonDocument::fromJson( exported.readAll() );
  CHECK( document.object().value( QStringLiteral( "kind" ) ).toString()
         == QStringLiteral( "cog_batch" ) );
  CHECK( document.object().value( QStringLiteral( "counts" ) ).toObject()
             .value( QStringLiteral( "pass" ) )
             .toInt() == 1 );
  // Nothing landed yet / empty path: honest refusals.
  CHECK_FALSE( dialog.exportCogBatchReport( QString() ) );
}

TEST_CASE( "StacBrowserDialog item batch validates EVERY asset of one item",
           "[stac_cog_batch][dialog][item]" )
{
  ensureQgisApplication();
  ScopedEnvFlag stacPrivate( "SICNU_STAC_ALLOW_PRIVATE", "1" );
  ScopedEnvFlag cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  QTemporaryDir outDir;
  REQUIRE( outDir.isValid() );
  const std::string fileDir = scratch( "dialog_item" );
  const std::string cog = makeCogFile( fileDir );
  const std::string plain = makePlainTif( fileDir );
  sicnu::geo::testsupport::HttpRangeServer cogServer( readFileBytes( cog ) );
  sicnu::geo::testsupport::HttpRangeServer plainServer( readFileBytes( plain ) );

  QgsMapCanvas canvas;
  StacBrowserDialog dialog( &canvas );

  // One item declaring TWO COG-like assets (pass + fail) and one non-tiff
  // asset that must stay out of the batch.
  QVariantList features;
  QVariantMap jsonAsset;
  jsonAsset.insert( QStringLiteral( "href" ), QStringLiteral( "http://127.0.0.1:1/x.json" ) );
  jsonAsset.insert( QStringLiteral( "type" ), QStringLiteral( "application/json" ) );
  QVariantMap item = featureWithCogAssets(
    QStringLiteral( "multi-asset-item" ),
    { QString::fromStdString( cogServer.url() ), QString::fromStdString( plainServer.url() ) } );
  QVariantMap assets = item.value( QStringLiteral( "assets" ) ).toMap();
  assets.insert( QStringLiteral( "metadata" ), jsonAsset );
  item.insert( QStringLiteral( "assets" ), assets );
  features.append( item );
  QMetaObject::invokeMethod( &dialog, "onSearchCompleted", Q_ARG( QVariantList, features ),
                             Q_ARG( QString, QString() ), Q_ARG( QUrl, QUrl() ) );
  REQUIRE( QTest::qWaitFor( [&dialog] { return dialog.cogValidationsInFlight() == 0; }, 60000 ) );

  // Whole-item collection takes BOTH tiff assets, skips the JSON one.
  const QStringList itemUrls = dialog.collectItemCogUrls( 0 );
  REQUIRE( itemUrls.size() == 2 );

  // Select the item row through the table child (the member is private;
  // the dialog owns exactly one QTableWidget).
  QTableWidget *results = dialog.findChild<QTableWidget *>();
  REQUIRE( results != nullptr );
  results->setCurrentCell( 0, 0 );
  int finishedTotal = -1;
  int finishedFail = -1;
  QObject::connect( &dialog, &StacBrowserDialog::cogBatchFinished,
                    [ &finishedTotal, &finishedFail ]( int total, int, int fail, int, int, int ) {
                      finishedTotal = total;
                      finishedFail = fail;
                    } );
  dialog.validateSelectedItemCogs();
  REQUIRE( QTest::qWaitFor( [&dialog] { return !dialog.cogBatchRunning(); }, 60000 ) );
  CHECK( finishedTotal == 2 );
  CHECK( finishedFail == 1 );
  // The item's badge reflects its FIRST asset's verdict (pass), consistent
  // with the badge column's single-verdict contract.
  CHECK( dialog.cogBadgeForRow( 0 ) == dialog.tr( "pass" ) );
}

TEST_CASE( "exported batch report redacts presigned credentials from urls (#2850)",
           "[stac_cog_batch][json][p1-2850]" )
{
  sicnu::geo::CogBatchItem item;
  item.url = "https://acct.blob.core.windows.net/ct.tif?sv=2021-08-06&sig=SECRETKEY%2Fabc&se=2030";
  item.state = "ready";
  const Json::Value doc = sicnu::geo::cogBatchReportToJson( { item } );
  const std::string exported = doc["items"][0]["url"].asString();
  CHECK( exported.find( "SECRETKEY" ) == std::string::npos );
  CHECK( exported.find( "sig=***" ) != std::string::npos );
  // The in-memory item keeps the raw locator for the fetch path.
  CHECK( item.url.find( "SECRETKEY" ) != std::string::npos );
}

TEST_CASE( "CogRemoteReport::toJson redacts userinfo and tokens (#2850)",
           "[stac_cog_batch][json][p1-2850]" )
{
  sicnu::geo::CogRemoteReport report;
  report.url = "https://user:pass@example.com/cog.tif?token=abc123secret";
  report.state = "ready";
  const Json::Value json = report.toJson();
  const std::string exported = json["url"].asString();
  CHECK( exported.find( "pass" ) == std::string::npos );
  CHECK( exported.find( "abc123secret" ) == std::string::npos );
  CHECK( report.url.find( "abc123secret" ) != std::string::npos );
}
