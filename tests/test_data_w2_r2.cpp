// tests/test_data_w2_r2.cpp — OCR deep-audit P2/P3 wave-2, R2 shard (src/data).
// One regression case per checklist id; the id is in the case name.
#include <catch2/catch_test_macros.hpp>

#include <sqlite3.h>

#include <gdal.h>
#include <gdal_priv.h>

#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTimer>

#include <QApplication>

#include <qgsapplication.h>

#include "data/artifact_object_pool.h"
#include "data/data_manager.h"
#include "data/data_result.h"
#include "data/execution_fingerprint.h"
#include "data/governance/governance_store.h"
#include "data/governance/import_center.h"
#include "data/governance/metadata_pipeline.h"
#include "data/governance/repro_bundle.h"
#include "data/governance/retention_records.h"
#include "data/governance/workspace_service.h"
#include "data/governance/workspace_validator.h"
#include "data/import_session.h"
#include "data/source_descriptor.h"
#include "data/virtual_raster_recipe.h"

namespace
{

void ensureGdalInit()
{
  static const bool inited = [] {
    if ( !QApplication::instance() )
    {
      static int argc = 1;
      static char name[] = "test_data_w2_r2";
      static char *argv[] = { name, nullptr };
      static auto *app = new QgsApplication( argc, argv, true );
      ( void )app;
    }
    QgsApplication::initQgis();
    return true;
  }();
  Q_UNUSED( inited );
}

void writeTinyTif( const QString &path )
{
  ensureGdalInit();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH dataset = GDALCreate( driver, path.toUtf8().constData(), 4, 4, 1,
                                     GDT_Float32, nullptr );
  REQUIRE( dataset != nullptr );
  double transform[6] = { 500000.0, 10.0, 0.0, 4500000.0, 0.0, -10.0 };
  REQUIRE( GDALSetGeoTransform( dataset, transform ) == CE_None );
  REQUIRE( GDALSetProjection( dataset, "EPSG:32648" ) == CE_None );
  std::vector<float> pixels( 16, 100.0f );
  REQUIRE( GDALRasterIO( GDALGetRasterBand( dataset, 1 ), GF_Write, 0, 0, 4, 4,
                         pixels.data(), 4, 4, GDT_Float32, 0, 0 ) == CE_None );
  GDALClose( dataset );
}

qint64 fileMsecs( const QString &path )
{
  return QFileInfo( path ).lastModified().toMSecsSinceEpoch();
}

} // namespace

// ---------------------------------------------------------------------------
// EN-29-F05 — RetentionRecord::fromJson strict numeric fields
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F05: retention record rejects non-numeric and out-of-range fields",
           "[data][w2][EN-29-F05]" )
{
  sicnu::workspace::RetentionRecord valid;
  valid.evaluatedAtMs = 1700000000000;
  valid.totalBytes = 512;
  QJsonObject json = valid.toJson();
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ).has_value() );

  // A string count must not silently read as 0.
  json["evaluatedAt"] = QStringLiteral( "1700000000000" );
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ) == std::nullopt );
  json["evaluatedAt"] = 1.7e300; // int64 cast is UB territory
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ) == std::nullopt );
  json["evaluatedAt"] = -1.0;
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ) == std::nullopt );
  json = valid.toJson();
  json["totalBytes"] = QStringLiteral( "512" );
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ) == std::nullopt );
  json["totalBytes"] = 1e300;
  REQUIRE( sicnu::workspace::RetentionRecord::fromJson( json ) == std::nullopt );
  // Absent totalBytes stays legal (legacy rows); absent evaluatedAt never was.
  json = valid.toJson();
  json.remove( QStringLiteral( "totalBytes" ) );
  const auto legacy = sicnu::workspace::RetentionRecord::fromJson( json );
  REQUIRE( legacy.has_value() );
  REQUIRE( legacy->totalBytes == 0 );
}

// ---------------------------------------------------------------------------
// EN-29-F10 — VirtualRasterRecipe noDataFillValue must be a JSON number
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F10: recipe rejects a non-numeric noDataFillValue instead of filling 0",
           "[data][w2][EN-29-F10]" )
{
  sicnu::data::VirtualRasterRecipe base;
  QJsonObject json = base.toJson();
  // fromJson requires at least one input band — give the baseline one.
  QJsonArray inputs;
  QJsonObject input;
  input["assetId"] = QJsonValue(); // explicit null = no registered asset
  input["bandNumber"] = 1;
  inputs.append( input );
  json["inputs"] = inputs;
  REQUIRE( sicnu::data::VirtualRasterRecipe::fromJson( json ) ); // absent key keeps default

  json["noDataFillValue"] = 7.5;
  const auto numeric = sicnu::data::VirtualRasterRecipe::fromJson( json );
  REQUIRE( numeric );
  REQUIRE( numeric->noDataFillValue == 7.5 );

  json["noDataFillValue"] = QStringLiteral( "7.5" );
  REQUIRE_FALSE( sicnu::data::VirtualRasterRecipe::fromJson( json ) );
  json["noDataFillValue"] = true;
  REQUIRE_FALSE( sicnu::data::VirtualRasterRecipe::fromJson( json ) );
  json["noDataFillValue"] = QJsonValue(); // null
  REQUIRE_FALSE( sicnu::data::VirtualRasterRecipe::fromJson( json ) );
}

// ---------------------------------------------------------------------------
// EN-28-F04 — storeExecution releases the evicted execution's full claim set
// ---------------------------------------------------------------------------

TEST_CASE( "EN-28-F04: a colliding claim cannot later evict a re-stored execution",
           "[data][w2][EN-28-F04]" )
{
  QTemporaryDir dir;
  const QStringList paths = { "a1.bin", "a2.bin", "a3.bin", "b1.bin", "b2.bin" };
  for ( const QString &p : paths )
  {
    QFile f( dir.filePath( p ) );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    f.write( p.toUtf8() );
  }
  const QString A1 = dir.filePath( "a1.bin" ), A2 = dir.filePath( "a2.bin" ),
                A3 = dir.filePath( "a3.bin" ), B1 = dir.filePath( "b1.bin" ),
                B2 = dir.filePath( "b2.bin" );

  auto makeExec = []( const QString &declared, const QStringList &produced ) {
    sicnu::data::ExecutionResultCache::CachedExecution e;
    e.declaredOutputPath = declared;
    e.producedArtifacts = produced;
    for ( const QString &p : produced )
    {
      e.artifactSizes.insert( p, QFileInfo( p ).size() );
      e.artifactMsecs.insert( p, fileMsecs( p ) );
    }
    e.resultPayload = QJsonDocument( QJsonObject{ { QLatin1String( "ok" ), true } } );
    return e;
  };

  sicnu::data::ExecutionFingerprint fp1, fp2, fp3;
  fp1.digest = QByteArray( 32, char( 0x11 ) );
  fp2.digest = QByteArray( 32, char( 0x22 ) );
  fp3.digest = QByteArray( 32, char( 0x33 ) );

  auto &cache = sicnu::data::ExecutionResultCache::instance();
  cache.setEnabled( true );
  cache.setMaxEntries( 64 );

  // E1 owns A1+A2; E2 claims A3+A1 — E1 is evicted for the A1 collision.
  cache.storeExecution( fp1, makeExec( A1, { A1, A2 } ) );
  cache.storeExecution( fp2, makeExec( A3, { A3, A1 } ) );
  // E1 re-runs and re-stores under the SAME fingerprint with different paths.
  cache.storeExecution( fp1, makeExec( B1, { B1, B2 } ) );
  // E3 now claims A2 — E1's stale claim on A2 (pre-fix) evicts the LIVE E1.
  cache.storeExecution( fp3, makeExec( A2, { A2 } ) );

  const auto hit = cache.lookupExecution( fp1 );
  REQUIRE( hit.has_value() );
  REQUIRE( hit->declaredOutputPath == B1 );

  cache.invalidate( fp1 );
  cache.invalidate( fp2 );
  cache.invalidate( fp3 );
  cache.setEnabled( false );
}

// ---------------------------------------------------------------------------
// EN-27-F14 — forgetExecution propagates store errors
// ---------------------------------------------------------------------------

TEST_CASE( "EN-27-F14: forgetExecution reports failure when the store scan or trash fails",
           "[data][w2][EN-27-F14]" )
{
  QTemporaryDir root;
  sicnu::data::ArtifactObjectPool pool;
  REQUIRE( pool.enable( root.path() ) );

  QTemporaryDir srcDir;
  const QString src = srcDir.filePath( "object.bin" );
  {
    QFile f( src );
    REQUIRE( f.open( QIODevice::WriteOnly ) );
    f.write( QByteArray( 64, 'x' ) );
  }
  const auto object = pool.put( src, true );
  REQUIRE( object.has_value() );
  sicnu::data::PoolExecution exec;
  exec.declaredOriginal = src;
  exec.objects.append( *object );
  exec.payloadJson = QJsonDocument( QJsonObject{ { QLatin1String( "k" ), 1 } } ).toJson();
  REQUIRE( pool.recordExecution( "cafe1", exec ) );
  REQUIRE( pool.lookupExecution( "cafe1" ).has_value() );

  // Break the record store underneath the live pool: the scan fails, so the
  // forget must report failure instead of a silent true.
  sqlite3 *raw = nullptr;
  const QString dbPath = root.filePath( "store.sqlite3" );
  REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw,
                            SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
  char *err = nullptr;
  REQUIRE( sqlite3_exec( raw, "DROP TABLE artifacts", nullptr, nullptr, &err ) == SQLITE_OK );
  if ( err )
    sqlite3_free( err );
  sqlite3_close( raw );

  REQUIRE_FALSE( pool.forgetExecution( "cafe1" ) );
}

// ---------------------------------------------------------------------------
// EN-28-F02 — a read failure during fingerprint recompute must not stamp fresh
// ---------------------------------------------------------------------------

TEST_CASE( "EN-28-F02: unreadable file counts as failed, not verified",
           "[data][w2][EN-28-F02]" )
{
  QTemporaryDir dir;
  const QString tif = dir.filePath( "scene.tif" );
  writeTinyTif( tif );

  sicnu::data::DataManager manager;
  sicnu::workspace::WorkspaceService service;
  REQUIRE( service.openStore( dir.filePath( "gov.db" ) ) );
  service.bindDataManager( &manager );

  sicnu::data::RegisterRequest request;
  sicnu::data::SourceDescriptor source;
  source.providerKey = QStringLiteral( "gdal" );
  source.canonicalSource = tif;
  request.source = source;
  const sicnu::data::RegisterResult registered = manager.registerSource( request );
  REQUIRE( !registered.assetId.isNull() );

  // stat still works; reads fail (non-root cannot open a 000 file).
  REQUIRE( QFile::setPermissions( tif, QFile::Permissions{} ) );

  sicnu::workspace::MetadataPipeline pipeline( service );
  pipeline.bindDataManager( &manager );
  sicnu::workspace::MetadataPipeline::Config config;
  config.incremental = false;
  config.recomputeFingerprints = true;

  sicnu::workspace::MetadataPipeline::Summary summary;
  QEventLoop loop;
  QObject::connect( &pipeline, &sicnu::workspace::MetadataPipeline::finished,
                    [&] ( const sicnu::workspace::MetadataPipeline::Summary &s ) {
                      summary = s;
                      loop.quit();
                    } );
  REQUIRE( pipeline.start( config ) );
  QTimer::singleShot( 20000, &loop, &QEventLoop::quit );
  loop.exec();
  QFile::setPermissions( tif, QFileDevice::ReadOwner | QFileDevice::WriteOwner );

  REQUIRE( summary.failed >= 1 );
  REQUIRE( summary.verified == 0 );
}

// ---------------------------------------------------------------------------
// EN-29-F06 — portable export must not trust a stale destination blob
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F06: portable export refuses an occupied output directory",
           "[data][w2][EN-29-F06]" )
{
  // The gist's digest-collision scenario ("stale blob at data/<digest> is
  // trusted") is NOT reachable through exportBundle: a non-empty output
  // directory is refused wholesale before any copy runs (outputs
  // transactions, repro_bundle.cpp). This pins that guard; the
  // destination-trust hardening in the copy loop stays as defense in depth.
  QTemporaryDir dir;
  const QString tif = dir.filePath( "scene.tif" );
  writeTinyTif( tif );

  sicnu::data::DataManager manager;
  sicnu::workspace::WorkspaceService service;
  REQUIRE( service.openStore( dir.filePath( "gov.db" ) ) );
  service.bindDataManager( &manager );
  sicnu::data::RegisterRequest request;
  sicnu::data::SourceDescriptor source;
  source.providerKey = QStringLiteral( "gdal" );
  source.canonicalSource = tif;
  request.source = source;
  const sicnu::data::RegisterResult registered = manager.registerSource( request );
  REQUIRE( !registered.assetId.isNull() );

  QTemporaryDir out;
  QFile::remove( out.filePath( "leftover" ) );
  {
    QFile leftover( out.filePath( "leftover" ) );
    REQUIRE( leftover.open( QIODevice::WriteOnly ) );
    leftover.write( "x", 1 );
  }
  sicnu::workspace::ReproBundleOptions options;
  options.mode = sicnu::workspace::ReproBundleOptions::Mode::Portable;
  options.outputDir = out.path();
  const sicnu::workspace::ReproBundleReport report =
    sicnu::workspace::ReproBundleExporter( manager, service ).exportBundle( options );
  bool refused = false;
  for ( const QString &w : report.warnings )
    refused = refused || w.contains( QStringLiteral( "not empty" ) );
  REQUIRE( refused );
  REQUIRE( !QFile::exists( out.filePath( "inputs.json" ) ) );
}

// ---------------------------------------------------------------------------
// EN-29-F08 — the validator scans every dataset, not the first page
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F08: a missing dataset member beyond the first page is reported",
           "[data][w2][EN-29-F08]" )
{
  QTemporaryDir dir;
  sicnu::data::DataManager manager;
  sicnu::workspace::WorkspaceService service;
  REQUIRE( service.openStore( dir.filePath( "gov.db" ) ) );
  service.bindDataManager( &manager );

  const auto offendingId = sicnu::workspace::DatasetId::generate();
  for ( int i = 0; i < 502; ++i )
  {
    sicnu::workspace::DatasetRecord record;
    record.id = ( i == 501 ) ? offendingId : sicnu::workspace::DatasetId::generate();
    record.header.name = QStringLiteral( "dataset %1" ).arg( i );
    if ( i == 501 )
      record.memberAssetIds = { QStringLiteral( "ghost-asset" ) };
    REQUIRE( service.store().upsertDataset( record ) );
  }

  sicnu::workspace::WorkspaceValidator validator( manager, service );
  sicnu::workspace::ValidationOptions options;
  const sicnu::workspace::ValidationReport report = validator.validateProject( options );
  bool reported = false;
  for ( const auto &diag : report.diagnostics )
    reported = reported
               || ( diag.code == QLatin1String( "dataset.member_missing" )
                    && diag.entityId == offendingId.toString() );
  REQUIRE( reported );
}

// ---------------------------------------------------------------------------
// EN-29-F03 — importRemote registers cloud spellings the provider can open
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F03: s3:// and gs:// register under their GDAL handles",
           "[data][w2][EN-29-F03]" )
{
  QTemporaryDir dir;
  sicnu::data::DataManager manager;
  sicnu::workspace::WorkspaceService service;
  REQUIRE( service.openStore( dir.filePath( "gov.db" ) ) );
  service.bindDataManager( &manager );

  sicnu::workspace::ImportCenter importer( service );
  importer.bindDataManager( &manager );

  const auto report =
    importer.importRemote( { QStringLiteral( "s3://bucket/scene.tif" ) } );
  REQUIRE( report.registered == 1 );
  REQUIRE( service.store().assetByPath( QStringLiteral( "/vsis3/bucket/scene.tif" ) ).has_value() );
  REQUIRE_FALSE( service.store().assetByPath( QStringLiteral( "s3://bucket/scene.tif" ) ).has_value() );

  const auto report2 =
    importer.importRemote( { QStringLiteral( "gs://bucket/scene.tif" ) } );
  REQUIRE( report2.registered == 1 );
  REQUIRE( service.store().assetByPath( QStringLiteral( "/vsigs/bucket/scene.tif" ) ).has_value() );
}

// ---------------------------------------------------------------------------
// EN-29-F11 — admitPendingItems keeps its refuse/Pending contract (pin for the
// dead-variable removal)
// ---------------------------------------------------------------------------

TEST_CASE( "EN-29-F11: an inadmissible-only session refuses every item",
           "[data][w2][EN-29-F11]" )
{
  // admitPendingItems() is the private refuse gate behind check(); the
  // public observable is the summary: a missing file is refused, never
  // registered, and the session completes without pending leftovers.
  sicnu::data::DataManager manager;
  sicnu::data::ImportSession session( &manager,
                                      { QStringLiteral( "/definitely/missing/scene.tif" ) } );
  session.check();
  const sicnu::data::ImportSessionSummary summary = session.summary();
  CHECK( summary.state == sicnu::data::ImportSessionState::Completed );
  REQUIRE( summary.items.size() == 1 );
  REQUIRE( summary.items[0].state == sicnu::data::ImportSessionItemState::Refused );
  REQUIRE_FALSE( summary.items[0].verdict.isEmpty() );
  CHECK( summary.refusedCount() == 1 );
}
