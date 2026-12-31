#include <catch2/catch_test_macros.hpp>
#include <QScopeGuard>

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "vector_test_fixtures.h"
#include <QMap>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>

#include <vector>

#include <cpl_conv.h>
#include <gdal.h>
#include <ogr_api.h>

#include "data/asset_types.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/source_descriptor.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/output_committer_task_center.h"
#include "processing/framework/task_center.h"
#include "platform/portable.h"
#include "runtime/observability/fault_registry.h"

using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::AssetQuery;
using sicnu::data::AssetRevision;
using sicnu::data::DataManager;
using sicnu::data::DerivationInput;
using sicnu::data::DerivationRecord;
using sicnu::data::PersistencePolicy;
using sicnu::data::SourceDescriptor;
using sicnu::OutputCommitter;
using sicnu::AlgorithmOutputRequest;
using sicnu::CommitResult;

namespace
{

// Synthesise a small GeoTIFF per distinct `relative` path and cache them (plus
// the holding temp dir) for the process lifetime, so tests do not depend on a
// committed sample raster under data/samples/. Distinct relative paths yield
// distinct files so the Data Manager does not dedup them by SourceKey.
QString syntheticSample( const QString &relative )
{
  static QTemporaryDir dir;
  static QMap<QString, QString> cache;
  auto it = cache.constFind( relative );
  if ( it != cache.constEnd() )
    return it.value();

  GDALAllRegister();
  const QString path = dir.path() + QLatin1Char( '/' ) +
                       QString::number( cache.size() ) + QStringLiteral( ".tif" );
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  constexpr int W = 16, H = 16;
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
  GDALSetGeoTransform( ds, gt );
  GDALSetProjection(
    ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
  GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
  std::vector<float> line( W, 1.0f );
  for ( int row = 0; row < H; ++row )
    GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
  GDALClose( ds );
  cache.insert( relative, path );
  return path;
}

/// Resolve a fixture path. Sample rasters under data/samples/ are no longer
/// committed; raster paths are redirected to a synthesised GeoTIFF (one per
/// distinct path). Non-raster samples (e.g. samples/test.shp) fall through to
/// the real data tree so the OGR provider sees a genuine missing source.
QString fixturePath( const QString &relative )
{
  if ( ( relative.startsWith( QLatin1String( "samples/" ) ) &&
         ( relative.endsWith( QLatin1String( ".tif" ) ) ||
           relative.endsWith( QLatin1String( ".tiff" ) ) ) ) ||
       relative == QLatin1String( "phr_xs.tif" ) )
  {
    return syntheticSample( relative );
  }
  const QString here = qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" );
  return QFileInfo( here + QStringLiteral( "/../data/" ) + relative ).absoluteFilePath();
}

/// Copies a fixture into the temporary directory so the committer can move it
/// without disturbing shared fixture files. Returns the absolute temp path.
QString stageFixture( QTemporaryDir &dir, const QString &fixture, const QString &tempName )
{
  const QString tempPath = dir.filePath( tempName );
  REQUIRE( QFile::copy( fixturePath( fixture ), tempPath ) );
  return tempPath;
}

AlgorithmOutputRequest rasterRequest( QTemporaryDir &dir,
                                      const QString &tempFixture,
                                      const QString &stableName,
                                      bool autoLoad = true,
                                      PersistencePolicy policy =
                                        PersistencePolicy::SessionTemporary )
{
  AlgorithmOutputRequest request;
  request.kind = AssetKind::Raster;
  request.tempPath = stageFixture( dir, tempFixture, QStringLiteral( "scratch.tif" ) );
  request.stablePath = dir.filePath( stableName );
  request.persistence = policy;
  // autoLoad is opt-in (defaults to false on the type); tests request display
  // explicitly where they assert the signal fires.
  request.autoLoad = autoLoad;

  DerivationRecord derivation;
  derivation.algorithmId = QStringLiteral( "sicnu:ndvi" );
  derivation.algorithmVersion = QStringLiteral( "1.0.0" );
  DerivationInput inputAsset;
  inputAsset.assetId = AssetId::generate();
  inputAsset.revision = AssetRevision::initial();
  derivation.inputs = { inputAsset };
  derivation.outputAssetId = AssetId();
  derivation.taskReference = QStringLiteral( "task-1" );
  request.derivation = derivation;
  return request;
}

} // namespace

TEST_CASE( "A committed successful output publishes and registers a Data Asset",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );
  QSignalSpy displaySpy( &committer, &OutputCommitter::displayRequested );

  const AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ) );
  const QString tempPath = request.tempPath;

  const CommitResult result = committer.commit( request );

  REQUIRE( result );
  CHECK( result.value().isNull() == false );

  // The temporary scratch file has been consumed by the atomic publish.
  CHECK_FALSE( QFile::exists( tempPath ) );

  // The stable output exists and is the same file the algorithm wrote.
  CHECK( QFile::exists( dir.filePath( QStringLiteral( "ndvi_stable.tif" ) ) ) );

  // The stable output is registered as a Data Asset of the right kind.
  const auto snapshot = manager.asset( result.value() );
  REQUIRE( snapshot.has_value() );
  CHECK( snapshot->kind() == AssetKind::Raster );
  CHECK( snapshot->persistence() == PersistencePolicy::SessionTemporary );

  // Display was requested exactly once (autoLoad defaulted on).
  REQUIRE( displaySpy.count() == 1 );
  const AssetId displayed = displaySpy.takeFirst().at( 0 ).value<AssetId>();
  CHECK( displayed == result.value() );

  // The Derivation Record is attached to the asset.
  const auto provenance = manager.provenance( result.value() );
  REQUIRE( provenance.has_value() );
  CHECK( provenance->algorithmId == QStringLiteral( "sicnu:ndvi" ) );
  CHECK( provenance->outputAssetId == result.value() );
}

TEST_CASE( "Display of a committed output is opt-in", "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );
  QSignalSpy displaySpy( &committer, &OutputCommitter::displayRequested );

  const AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ), /*autoLoad=*/false );

  const CommitResult result = committer.commit( request );

  REQUIRE( result );
  CHECK( manager.asset( result.value() ).has_value() );
  CHECK( displaySpy.count() == 0 );
}

TEST_CASE( "A failed task discards its temporary output and registers nothing",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );
  QSignalSpy displaySpy( &committer, &OutputCommitter::displayRequested );

  const QString tempPath = stageFixture(
    dir, QStringLiteral( "samples/dem_sample.tif" ), QStringLiteral( "scratch.tif" ) );
  const QString stablePath = dir.filePath( QStringLiteral( "ndvi_stable.tif" ) );

  committer.discardTemporary( tempPath );

  CHECK_FALSE( QFile::exists( tempPath ) );
  CHECK_FALSE( QFile::exists( stablePath ) );
  CHECK( manager.assets().isEmpty() );
  CHECK( displaySpy.count() == 0 );
}

TEST_CASE( "Commit refuses an output that cannot be structurally opened",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  // A scratch file that exists but is not a valid GeoTIFF.
  AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ) );
  {
    QFile scratch( request.tempPath );
    REQUIRE( scratch.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    scratch.write( "definitely not a geotiff" );
  }

  const CommitResult result = committer.commit( request );

  REQUIRE_FALSE( result );
  REQUIRE_FALSE( result.diagnostics().isEmpty() );

  // Nothing was published and nothing was registered.
  CHECK_FALSE( QFile::exists( dir.filePath( QStringLiteral( "ndvi_stable.tif" ) ) ) );
  CHECK( manager.assets().isEmpty() );
}

TEST_CASE( "Commit refuses a missing temporary output", "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ) );
  QFile::remove( request.tempPath );
  CHECK_FALSE( QFile::exists( request.tempPath ) );

  const CommitResult result = committer.commit( request );

  REQUIRE_FALSE( result );
  CHECK( manager.assets().isEmpty() );
  CHECK_FALSE( QFile::exists( request.stablePath ) );
}

TEST_CASE( "A committed vector output registers with the vector provider",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  // Stage the shapefile components a vector source needs; the fixture is
  // generated at runtime (the VCS sample was removed, see #460).
  const QString generatedShp = vector_test_fixtures::syntheticShapefilePath();
  REQUIRE_FALSE( generatedShp.isEmpty() );
  const QString generatedBase = QFileInfo( generatedShp ).absolutePath() +
                                QStringLiteral( "/test" );
  for ( const QString &suffix : { QStringLiteral( ".shp" ), QStringLiteral( ".shx" ),
                                  QStringLiteral( ".dbf" ), QStringLiteral( ".prj" ) } )
  {
    const QString fixture = generatedBase + suffix;
    if ( QFile::exists( fixture ) )
      REQUIRE( QFile::copy( fixture,
                            dir.filePath( QStringLiteral( "scratch" ) + suffix ) ) );
  }

  AlgorithmOutputRequest request;
  request.kind = AssetKind::Vector;
  request.tempPath = dir.filePath( QStringLiteral( "scratch.shp" ) );
  request.stablePath = dir.filePath( QStringLiteral( "stable.shp" ) );
  request.persistence = PersistencePolicy::SessionTemporary;
  request.autoLoad = true;
  request.derivation.algorithmId = QStringLiteral( "sicnu:contour" );

  const CommitResult result = committer.commit( request );

  REQUIRE( result );
  const auto snapshot = manager.asset( result.value() );
  REQUIRE( snapshot.has_value() );
  CHECK( snapshot->kind() == AssetKind::Vector );
  CHECK( request.derivation.algorithmId ==
         manager.provenance( result.value() )->algorithmId );

  // #462: the sidecars must publish with the primary — the stable dataset
  // keeps its attributes and CRS, and the feature count survives.
  for ( const QString &suffix : { QStringLiteral( ".shp" ), QStringLiteral( ".shx" ),
                                  QStringLiteral( ".dbf" ), QStringLiteral( ".prj" ) } )
  {
    CHECK( QFile::exists( dir.filePath( QStringLiteral( "stable" ) + suffix ) ) );
  }
  GDALDatasetH stable = GDALOpenEx(
      dir.filePath( QStringLiteral( "stable.shp" ) ).toUtf8().constData(),
      GDAL_OF_VECTOR, nullptr, nullptr, nullptr );
  REQUIRE( stable != nullptr );
  // X-EN-01-F05: close rides scope exit — a failing REQUIRE below must not
  // leak the handle.
  const auto stableGuard = qScopeGuard( [&] { GDALClose( stable ); } );
  OGRLayerH stableLayer = GDALDatasetGetLayer( stable, 0 );
  REQUIRE( stableLayer != nullptr );
  CHECK( OGR_L_GetFeatureCount( stableLayer, TRUE ) == 2 );
  CHECK( OGR_L_GetLayerDefn( stableLayer ) != nullptr );
  OGRFeatureH feature = OGR_L_GetNextFeature( stableLayer );
  REQUIRE( feature != nullptr );
  CHECK( OGR_F_GetFieldIndex( feature, "class" ) >= 0 );
  OGR_F_Destroy( feature );
}

TEST_CASE( "A committed output defaults to opt-in display (no signal unless asked)",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );
  QSignalSpy displaySpy( &committer, &OutputCommitter::displayRequested );

  // Build a request but do NOT set autoLoad — display must stay off by default.
  AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ), /*autoLoad=*/false );
  // Copy the field from a fresh instance so this case asserts the type's
  // default rather than a local true/false literal.
  const AlgorithmOutputRequest typeDefaults;
  request.autoLoad = typeDefaults.autoLoad;

  const CommitResult result = committer.commit( request );

  REQUIRE( result );
  CHECK( displaySpy.count() == 0 );
}

TEST_CASE( "commitTaskOutput commits a completed Task Center task via the seam",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  // The task's OUTPUT-keyed parameter map carries the temporary output path —
  // mirroring the existing task-center tests.
  const QString tempPath = dir.filePath( QStringLiteral( "task_output.tif" ) );
  REQUIRE( QFile::copy( fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
                        tempPath ) );

  auto &center = sicnu::TaskCenter::instance();
  QVariantMap params;
  params.insert( QStringLiteral( "OUTPUT" ), tempPath );
  const long taskId = center.enqueueTask( QStringLiteral( "ndvi_algo" ), params, false );
  REQUIRE( taskId > 0 );
  center.markTaskCompleted( taskId );

  const QString stablePath = dir.filePath( QStringLiteral( "committed.tif" ) );
  DerivationRecord derivation;
  derivation.algorithmId = QStringLiteral( "sicnu:ndvi" );

  const CommitResult result =
    sicnu::commitTaskOutput( committer, &center, taskId, AssetKind::Raster, stablePath,
                             PersistencePolicy::SessionTemporary, /*autoLoad=*/false,
                             derivation );

  REQUIRE( result );
  CHECK( manager.asset( result.value() ).has_value() );
  // The temp output was consumed by the atomic publish.
  CHECK_FALSE( QFile::exists( tempPath ) );
  CHECK( QFile::exists( stablePath ) );
  // The committer stamped the task reference onto the derivation record.
  CHECK( manager.provenance( result.value() )->taskReference == QString::number( taskId ) );

  center.clearCompletedTasks();
}

TEST_CASE( "commitTaskOutput refuses an incomplete task and registers nothing",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  const QString tempPath = dir.filePath( QStringLiteral( "task_output.tif" ) );
  REQUIRE( QFile::copy( fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
                        tempPath ) );

  auto &center = sicnu::TaskCenter::instance();
  QVariantMap params;
  params.insert( QStringLiteral( "OUTPUT" ), tempPath );
  const long taskId = center.enqueueTask( QStringLiteral( "failing_algo" ), params, false );
  // Leave the task failed — no output may be registered.
  center.markTaskFailed( taskId, QStringLiteral( "simulated failure" ) );

  const CommitResult result =
    sicnu::commitTaskOutput( committer, &center, taskId, AssetKind::Raster,
                             dir.filePath( QStringLiteral( "committed.tif" ) ),
                             PersistencePolicy::SessionTemporary, false,
                             DerivationRecord{} );

  REQUIRE_FALSE( result );
  CHECK( manager.assets().isEmpty() );
  // The temp output is untouched — the caller discards it via discardTemporary.
  CHECK( QFile::exists( tempPath ) );

  center.clearCompletedTasks();
}

TEST_CASE( "A registration failure after publish rolls back the stable output",
           "[output_committer]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  // A previous good output stands at the stable path; its bytes must
  // survive a registration failure that happens AFTER the atomic publish.
  const QString stablePath = dir.filePath( QStringLiteral( "ndvi_stable.tif" ) );
  {
    QFile previous( stablePath );
    REQUIRE( previous.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    previous.write( "previous good output" );
  }

  AlgorithmOutputRequest request =
    rasterRequest( dir, QStringLiteral( "samples/dem_sample.tif" ),
                   QStringLiteral( "ndvi_stable.tif" ) );

  // Inject the registration failure through the production fault seam: the
  // publish really happens, then registration is skipped and the real
  // register-failed rollback runs (issue #2208).
  sicnu::runtime::observability::fault::ArmedFault fault(
    { "output_committer.register", sicnu::runtime::observability::fault::Mode::NextN, 1,
      "" } );

  const CommitResult result = committer.commit( request );

  REQUIRE_FALSE( result );
  REQUIRE_FALSE( result.diagnostics().isEmpty() );
  CHECK( result.diagnostics().front().code == QStringLiteral( "output.register_failed" ) );
  // Nothing was registered.
  CHECK( manager.assets().isEmpty() );
  // The previous good output is restored byte-identically.
  {
    QFile restored( stablePath );
    REQUIRE( restored.open( QIODevice::ReadOnly ) );
    CHECK( restored.readAll() == QByteArray( "previous good output" ) );
  }
  // No staging leftovers of the rolled-back publish.
  CHECK_FALSE( QFile::exists( stablePath + QStringLiteral( ".new" ) ) );
  CHECK_FALSE( QFile::exists( stablePath + QStringLiteral( ".old" ) ) );
  // The temp output stays in place for diagnosis (header contract).
  CHECK( QFile::exists( request.tempPath ) );
}

TEST_CASE( "OutputCommitter publishes across different directory trees safely (#466)",
           "[output_committer][466]" )
{
  QTemporaryDir tempDir;
  QTemporaryDir stableDir;
  REQUIRE( tempDir.isValid() );
  REQUIRE( stableDir.isValid() );

  DataManager manager;
  OutputCommitter committer( &manager );

  const QString tempPath = tempDir.filePath( QStringLiteral( "cross_scratch.tif" ) );
  REQUIRE( QFile::copy( fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ), tempPath ) );

  AlgorithmOutputRequest request;
  request.kind = AssetKind::Raster;
  request.tempPath = tempPath;
  request.stablePath = stableDir.filePath( QStringLiteral( "cross_stable.tif" ) );
  request.persistence = PersistencePolicy::SessionTemporary;

  const CommitResult result = committer.commit( request );
  REQUIRE( result );
  CHECK( QFile::exists( request.stablePath ) );
  CHECK_FALSE( QFile::exists( tempPath ) );
}

TEST_CASE( "OutputCommitter::discardTemporary Removes All Sidecars", "[processing][committer][sidecars]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  const QString shpPath = dir.filePath( QStringLiteral( "temp_vector.shp" ) );
  const QString shxPath = dir.filePath( QStringLiteral( "temp_vector.shx" ) );
  const QString dbfPath = dir.filePath( QStringLiteral( "temp_vector.dbf" ) );
  const QString prjPath = dir.filePath( QStringLiteral( "temp_vector.prj" ) );

  {
    QFile f1( shpPath ); REQUIRE( f1.open( QIODevice::WriteOnly ) ); f1.write( "shp" );
    QFile f2( shxPath ); REQUIRE( f2.open( QIODevice::WriteOnly ) ); f2.write( "shx" );
    QFile f3( dbfPath ); REQUIRE( f3.open( QIODevice::WriteOnly ) ); f3.write( "dbf" );
    QFile f4( prjPath ); REQUIRE( f4.open( QIODevice::WriteOnly ) ); f4.write( "prj" );
  }

  REQUIRE( QFile::exists( shpPath ) );
  REQUIRE( QFile::exists( shxPath ) );
  REQUIRE( QFile::exists( dbfPath ) );
  REQUIRE( QFile::exists( prjPath ) );

  committer.discardTemporary( shpPath );

  CHECK_FALSE( QFile::exists( shpPath ) );
  CHECK_FALSE( QFile::exists( shxPath ) );
  CHECK_FALSE( QFile::exists( dbfPath ) );
  CHECK_FALSE( QFile::exists( prjPath ) );
}



TEST_CASE("Failed re-commit preserves the previous stable output (#617)", "[output_committer][rollback]")
{
    // Self-contained driver registration: running this case alone (ctest -R)
    // skips the earlier cases whose fixtures registered GDAL drivers.
    GDALAllRegister();

    // Multi-pair publish that fails on the SECOND file. The original test
    // assumed /tmp is a different filesystem than the build dir (rename fails
    // -> copy fallback) plus an unreadable temp sidecar (copy fails). On CI
    // runners /tmp and the workspace share one filesystem, so rename succeeds
    // regardless of file permissions and the commit wrongly succeeds. Make the
    // failure deterministic: block a stable sidecar's backup rename on Windows,
    // or make the stable directory unwritable on POSIX. Preserve the originals.
    QTemporaryDir tempDir; // tmpfs
    REQUIRE(tempDir.isValid());

    // Stable dir on the build filesystem (different device than /tmp).
    const QString stableDir = QDir::current().filePath("committer_rollback_test");
    QDir().mkpath(stableDir);
    struct DirCleaner
    {
        QString path;
        ~DirCleaner()
        {
            QFile::setPermissions( path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                             | QFileDevice::ExeOwner );
            QDir( path ).removeRecursively();
        }
    } cleaner{stableDir};

    const QString stable = stableDir + "/stable.tif";
    const QString stableSidecar = stableDir + "/stable.tfw";
    {
        // A real (openable) old primary so the pre-state is a valid output.
        GDALDriverH drv = GDALGetDriverByName("GTiff");
        REQUIRE(drv != nullptr);
        GDALDatasetH ds = GDALCreate(drv, stable.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr);
        REQUIRE(ds != nullptr);
        GDALClose(ds);
        QFile f2(stableSidecar);
        REQUIRE(f2.open(QIODevice::WriteOnly));
        f2.write("OLD-SIDECAR");
    }

    const QString tempPrimary = tempDir.path() + "/scratch.tif";
    const QString tempSidecar = tempDir.path() + "/scratch.tfw";
    {
        GDALDriverH drv = GDALGetDriverByName("GTiff");
        REQUIRE(drv != nullptr);
        GDALDatasetH ds = GDALCreate(drv, tempPrimary.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr);
        REQUIRE(ds != nullptr);
        GDALClose(ds);
        QFile f2(tempSidecar);
        REQUIRE(f2.open(QIODevice::WriteOnly));
        f2.write("NEW-SIDECAR");
    }
    DataManager manager;
    OutputCommitter committer(&manager);
    AlgorithmOutputRequest request;
    request.tempPath = tempPrimary;
    request.stablePath = stable;

    const CommitResult result = [&]() {
#ifdef _WIN32
        // A directory's DOS READONLY attribute does not deny writes. Holding
        // the sidecar without FILE_SHARE_DELETE really prevents its rename.
        struct SidecarLock
        {
            HANDLE handle = INVALID_HANDLE_VALUE;
            ~SidecarLock()
            {
                if ( handle != INVALID_HANDLE_VALUE )
                    ::CloseHandle( handle );
            }
        } locked{ ::CreateFileW( reinterpret_cast<LPCWSTR>( stableSidecar.utf16() ),
                                 GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr ) };
        REQUIRE( locked.handle != INVALID_HANDLE_VALUE );
        return committer.commit( request );
#else
        // Keep the permission-based POSIX refusal for both copy and rename.
        QFile::setPermissions( tempSidecar, QFileDevice::Permissions() );
        QFile::setPermissions( stableDir, QFileDevice::ReadOwner | QFileDevice::ExeOwner );
        const CommitResult committed = committer.commit( request );
        QFile::setPermissions( stableDir, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                           | QFileDevice::ExeOwner );
        return committed;
#endif
    }(); // release the Windows lock before checking the surviving files
    REQUIRE_FALSE(result);
    REQUIRE_FALSE( result.diagnostics().isEmpty() );
    REQUIRE( result.diagnostics().front().code == QStringLiteral( "output.publish_failed" ) );

    // The previous good output must survive: still openable, sidecar intact.
    GDALDatasetH check = GDALOpenEx(stable.toUtf8().constData(), GDAL_OF_RASTER,
                                    nullptr, nullptr, nullptr);
    REQUIRE(check != nullptr);
    GDALClose(check);
    QFile out2(stableSidecar);
    REQUIRE(out2.open(QIODevice::ReadOnly));
    REQUIRE(out2.readAll() == QByteArray("OLD-SIDECAR"));
    // No staging leftovers.
    REQUIRE_FALSE(QFile::exists(stable + ".new"));
    REQUIRE_FALSE(QFile::exists(stable + ".old"));
    REQUIRE_FALSE(QFile::exists(stableSidecar + ".new"));
    REQUIRE_FALSE(QFile::exists(stableSidecar + ".old"));
}

TEST_CASE( "Commit publishes the GDAL PAM .aux.xml sidecar with the dataset",
           "[output_committer][sidecars]" )
{
  // Regression oracle: the publish sidecar vocabulary covered .tfw/.aux but
  // NOT .aux.xml (GDAL PAM: statistics, masks, metadata). A committed raster
  // lost its PAM file (left behind in the temp directory, violating the
  // "temps are consumed by a full publish" contract) while .tfw/.aux rode
  // along — three sidecar vocabularies (publish / discardTemporary /
  // ArtifactGC) drifting apart.
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  // Build the temp dataset + a PAM sidecar the way GDAL does beside a raster.
  const QString tempPath = stageFixture( dir, QStringLiteral( "samples/dem_sample.tif" ),
                                         QStringLiteral( "scratch.tif" ) );
  const QString tempPam = tempPath + QStringLiteral( ".aux.xml" );
  {
    QFile pam( tempPam );
    REQUIRE( pam.open( QIODevice::WriteOnly ) );
    pam.write( "<PAMDataset><Metadata><MDI key=\"test\">pam</MDI></Metadata></PAMDataset>" );
  }

  AlgorithmOutputRequest request;
  request.kind = AssetKind::Raster;
  request.tempPath = tempPath;
  request.stablePath = dir.filePath( QStringLiteral( "pam_stable.tif" ) );
  request.persistence = PersistencePolicy::SessionTemporary;

  const CommitResult result = committer.commit( request );
  REQUIRE( result );

  // The PAM sidecar published beside the primary and the temp copy is gone.
  CHECK( QFile::exists( request.stablePath + QStringLiteral( ".aux.xml" ) ) );
  CHECK_FALSE( QFile::exists( tempPam ) );
  CHECK_FALSE( QFile::exists( tempPath ) );
}

// EN-06-F08: re-publishing to the same stable path must REMOVE sidecars the
// PREVIOUS output had but the new output does not — a stale .aux.xml (GDAL
// PAM) or .prj otherwise survives the swap and pollutes the new dataset with
// the old CRS/statistics while the run reports success.
TEST_CASE( "Re-commit to the same stable path drops stale sidecars",
           "[output_committer][w2-r11]" )
{
  QTemporaryDir dir;
  DataManager manager;
  OutputCommitter committer( &manager );

  const auto makeRequest = [&]( const QString &tempName, const QString &stableName ) {
    AlgorithmOutputRequest request;
    request.kind = AssetKind::Raster;
    request.tempPath = stageFixture( dir, QStringLiteral( "samples/dem_sample.tif" ), tempName );
    request.stablePath = dir.filePath( stableName );
    request.persistence = PersistencePolicy::SessionTemporary;
    return request;
  };

  // First commit publishes the raster PLUS a PAM sidecar riding the full name.
  AlgorithmOutputRequest first =
    makeRequest( QStringLiteral( "out_a.tif" ), QStringLiteral( "out.tif" ) );
  {
    QFile pam( first.tempPath + QStringLiteral( ".aux.xml" ) );
    REQUIRE( pam.open( QIODevice::WriteOnly | QIODevice::Text ) );
    pam.write( "<PAMDataset><Metadata><MDI key=\"stats\">OLD</MDI></Metadata></PAMDataset>" );
  }
  const CommitResult firstResult = committer.commit( first );
  REQUIRE( firstResult );
  const QString stablePam = first.stablePath + QStringLiteral( ".aux.xml" );
  REQUIRE( QFile::exists( stablePam ) );

  // Second commit: a NEW output at the SAME stable path WITHOUT a PAM — the
  // stale sidecar must not survive the swap (and must leave no backup).
  const AlgorithmOutputRequest second =
    makeRequest( QStringLiteral( "out_b.tif" ), QStringLiteral( "out.tif" ) );
  REQUIRE( QFile::exists( second.tempPath ) );
  REQUIRE_FALSE( QFile::exists( second.tempPath + QStringLiteral( ".aux.xml" ) ) );
  const CommitResult secondResult = committer.commit( second );
  REQUIRE( secondResult );
  REQUIRE( QFile::exists( second.stablePath ) );
  REQUIRE_FALSE( QFile::exists( stablePam ) );
  REQUIRE_FALSE( QFile::exists( stablePam + QStringLiteral( ".old" ) ) );
}
