// test_data_swarm_w4_26.cpp — regression coverage for the W4-26 data-plane
// issue-sweep cluster. Each case pins the contract named by one finding id.
#include <catch2/catch_test_macros.hpp>

#include "data/artifact_object_pool.h"
#include "data/artifact_store.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/execution_fingerprint.h"
#include "data/import_preflight.h"
#include "data/raster_grid_compat.h"
#include "data/virtual_raster_recipe.h"
#include "data/workspace_catalog.h"
#include "data/internal/source_provider.h"
#include "data/internal/source_provider_registry.h"

#include <QFile>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <sqlite3.h>

#include <memory>

using namespace sicnu::data;

namespace
{
ArtifactRegistration makeRegistration( const QString &key, const QString &payloadPath )
{
    ArtifactRegistration reg;
    reg.logicalKey = key;
    reg.storagePath = payloadPath;
    reg.kind = QStringLiteral( "raster" );
    return reg;
}

void writePayload( const QString &path, const QByteArray &bytes )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( bytes );
}

class MemoryFileProvider final : public internal::SourceProvider
{
  public:
    bool supports( const SourceDescriptor &source ) const override
    {
        return source.providerKey == QStringLiteral( "memory-file" )
               || source.providerKey == QStringLiteral( "vrt" );
    }

    sicnu::data::Result<internal::ResolvedSource> resolve( const SourceDescriptor &source ) const override
    {
        RasterStructure structure;
        structure.driverName = QStringLiteral( "GTiff" );
        structure.width = 2;
        structure.height = 2;
        structure.bandCount = 1;
        structure.crsWkt = QStringLiteral( "EPSG:4326" );
        structure.hasGeoTransform = true;
        structure.geoTransform[0] = 0.0;
        structure.geoTransform[1] = 1.0;
        structure.geoTransform[3] = 2.0;
        structure.geoTransform[5] = -1.0;
        structure.extent.minimumX = 0.0;
        structure.extent.minimumY = 0.0;
        structure.extent.maximumX = 2.0;
        structure.extent.maximumY = 2.0;
        structure.extent.valid = true;
        return sicnu::data::Result<internal::ResolvedSource>::success(
            internal::ResolvedSource{ source.providerKey == QStringLiteral( "vrt" )
                                        ? AssetKind::VirtualRaster
                                        : AssetKind::Raster,
                                      AssetState::Ready,
                                      AssetCapability::Renderable,
                                      StorageKind::File,
                                      QStringLiteral( "Memory file raster" ),
                                      source.canonicalSource,
                                      source.providerKey,
                                      structure } );
    }
};
} // namespace

TEST_CASE( "artifact store: attachRef refuses unknown artifact ids [F-S-data-01-02]" )
{
    QTemporaryDir dir;
    ArtifactStore store;
    QString err;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "artifacts.sqlite" ) ), &err ) );

    const auto orphan = store.attachRef( QStringLiteral( "missing-artifact" ),
                                         QStringLiteral( "data_asset" ),
                                         QStringLiteral( "asset-1" ) );
    CHECK_FALSE( orphan );
    REQUIRE_FALSE( orphan.diagnostics().isEmpty() );
    CHECK( orphan.diagnostics().first().code == QStringLiteral( "artifact.unknown" ) );
    CHECK( store.refCount( QStringLiteral( "missing-artifact" ) ) == 0 );

    const QString payload = dir.filePath( QStringLiteral( "payload.bin" ) );
    writePayload( payload, "payload" );
    const auto rec = store.registerArtifact( makeRegistration( QStringLiteral( "live" ), payload ) );
    REQUIRE( rec );
    CHECK( store.attachRef( rec->artifactId, QStringLiteral( "data_asset" ),
                            QStringLiteral( "asset-1" ) ) );
}

TEST_CASE( "artifact store: non-integer schema stamps fail closed [F-S-data-01-03]" )
{
    QTemporaryDir dir;
    const QString db = dir.filePath( QStringLiteral( "artifacts.sqlite" ) );
    {
        ArtifactStore store;
        REQUIRE( store.open( db ) );
    }

    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open_v2( db.toUtf8().constData(), &raw,
                              SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
    char *sqlError = nullptr;
    const int rc = sqlite3_exec( raw,
                                 "UPDATE store_meta SET value='not-a-number' WHERE key='schema_version'",
                                 nullptr, nullptr, &sqlError );
    sqlite3_free( sqlError );
    sqlite3_close( raw );
    REQUIRE( rc == SQLITE_OK );

    ArtifactStore reopened;
    QString err;
    CHECK_FALSE( reopened.open( db, &err ) );
    CHECK( err.contains( QStringLiteral( "schema version unreadable" ) ) );
}

TEST_CASE( "artifact store: artifactById returns the latest version [F-S-data-01-04]" )
{
    QTemporaryDir dir;
    const QString firstPath = dir.filePath( QStringLiteral( "first.bin" ) );
    const QString secondPath = dir.filePath( QStringLiteral( "second.bin" ) );
    writePayload( firstPath, "first" );
    writePayload( secondPath, "second" );

    ArtifactStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "artifacts.sqlite" ) ) ) );
    const auto first = store.registerArtifact( makeRegistration( QStringLiteral( "ndvi" ), firstPath ) );
    REQUIRE( first );
    const auto second = store.registerArtifact( makeRegistration( QStringLiteral( "ndvi" ), secondPath ) );
    REQUIRE( second );
    REQUIRE( second->artifactId == first->artifactId );

    const auto current = store.artifactById( first->artifactId );
    REQUIRE( current );
    CHECK( current->version == 2 );
    CHECK( current->storagePath == secondPath );
}

TEST_CASE( "asset relocation: compatibility includes raster semantics not vector row counts [F-S-data-01-05]" )
{
    RasterBandStructure band;
    band.number = 1;
    band.dataType = QStringLiteral( "Byte" );
    band.role = BandRole::Red;
    RasterStructure base;
    base.driverName = QStringLiteral( "GTiff" );
    base.width = 10;
    base.height = 10;
    base.bandCount = 1;
    base.crsWkt = QStringLiteral( "EPSG:4326" );
    base.bands.append( band );

    RasterStructure differentCrs = base;
    differentCrs.crsWkt = QStringLiteral( "EPSG:3857" );
    RasterStructure differentType = base;
    differentType.bands.first().dataType = QStringLiteral( "Float32" );
    RasterStructure differentRole = base;
    differentRole.bands.first().role = BandRole::NIR;
    CHECK( structuresCompatible( base, base ) );
    CHECK_FALSE( structuresCompatible( base, differentCrs ) );
    CHECK_FALSE( structuresCompatible( base, differentType ) );
    CHECK_FALSE( structuresCompatible( base, differentRole ) );

    VectorLayerStructure layer;
    layer.name = QStringLiteral( "roads" );
    layer.geometryType = QStringLiteral( "LineString" );
    layer.crsWkt = QStringLiteral( "EPSG:4326" );
    VectorStructure currentVector;
    currentVector.driverName = QStringLiteral( "GPKG" );
    currentVector.layerCount = 1;
    layer.featureCount = 10;
    currentVector.layers.append( layer );
    VectorStructure replacementVector = currentVector;
    replacementVector.layers.first().featureCount = 11;
    CHECK( structuresCompatible( currentVector, replacementVector ) );
}

TEST_CASE( "data manager: cascading collection unload releases child source watches [F-S-data-02-02]" )
{
    QTemporaryDir dir;
    const QString path = dir.filePath( QStringLiteral( "child.bin" ) );
    writePayload( path, "payload" );

    internal::SourceProviderRegistry registry;
    registry.add( std::make_unique<MemoryFileProvider>() );
    const std::unique_ptr<DataManager> manager = registry.createDataManager();

    SourceDescriptor source;
    source.providerKey = QStringLiteral( "memory-file" );
    source.canonicalSource = path;
    RegisterRequest request;
    request.source = source;
    const AssetId child = manager->registerSource( request ).assetId;
    REQUIRE_FALSE( child.isNull() );

    QFileSystemWatcher *watcher = manager->findChild<QFileSystemWatcher *>();
    REQUIRE( watcher != nullptr );
    REQUIRE( watcher->files().contains( path ) );

    const CollectionId collectionId =
        manager->createCollection( { QStringLiteral( "scene" ), ProductMetadata() } ).collectionId;
    REQUIRE( manager->addChildToCollection( collectionId, child ) );
    REQUIRE( manager->unloadCollection( collectionId, true ) );
    CHECK_FALSE( watcher->files().contains( path ) );
}

TEST_CASE( "data manager: reap revalidates persistence after unload notification [F-S-data-02-04]" )
{
    QTemporaryDir dir;
    const QString path = dir.filePath( QStringLiteral( "temporary.bin" ) );
    writePayload( path, "payload" );

    internal::SourceProviderRegistry registry;
    registry.add( std::make_unique<MemoryFileProvider>() );
    const std::unique_ptr<DataManager> manager = registry.createDataManager();

    SourceDescriptor source;
    source.providerKey = QStringLiteral( "memory-file" );
    source.canonicalSource = path;
    RegisterRequest request;
    request.source = source;
    request.persistence = PersistencePolicy::SessionTemporary;
    request.additionalCapabilities = AssetCapability::DeletableSource;
    const AssetId asset = manager->registerSource( request ).assetId;
    REQUIRE_FALSE( asset.isNull() );

    bool promoted = false;
    QObject::connect( manager.get(), &DataManager::assetAboutToUnload, manager.get(),
                      [&]( AssetId id ) {
                          if ( id == asset )
                              promoted = static_cast<bool>( manager->promote( id ) );
                      } );
    const ReapResult result = manager->reap( { asset } );
    CHECK( promoted );
    CHECK_FALSE( result.unloaded );
    CHECK( manager->asset( asset ).has_value() );
    CHECK( QFile::exists( path ) );
    REQUIRE_FALSE( result.diagnostics.isEmpty() );
    CHECK( result.diagnostics.first().code == QStringLiteral( "reap.persistent" ) );
}

TEST_CASE( "data manager: virtual raster recipe is visible in assetAdded [R1-data-P3-11]" )
{
    QTemporaryDir dir;
    const QString path = dir.filePath( QStringLiteral( "input.bin" ) );
    writePayload( path, "payload" );

    internal::SourceProviderRegistry registry;
    registry.add( std::make_unique<MemoryFileProvider>() );
    const std::unique_ptr<DataManager> manager = registry.createDataManager();

    SourceDescriptor source;
    source.providerKey = QStringLiteral( "memory-file" );
    source.canonicalSource = path;
    RegisterRequest request;
    request.source = source;
    const AssetId input = manager->registerSource( request ).assetId;
    REQUIRE_FALSE( input.isNull() );

    bool recipeVisible = false;
    QObject::connect( manager.get(), &DataManager::assetAdded, manager.get(),
                      [&]( AssetId id ) {
                          recipeVisible = recipeVisible || manager->virtualRasterRecipe( id ).has_value();
                      } );
    VirtualRasterRecipe recipe;
    recipe.inputs.append( BandRef{ input, 1 } );
    const auto created = manager->createVirtualRaster( recipe, PersistencePolicy::SessionTemporary );
    REQUIRE( created );
    CHECK( recipeVisible );
}

TEST_CASE( "derivation record: malformed JSON container and asset id types are rejected [F-S-data-02-05]" )
{
    QJsonObject base;
    base.insert( QStringLiteral( "parameters" ), QJsonObject{} );
    base.insert( QStringLiteral( "inputs" ), QJsonArray{} );
    base.insert( QStringLiteral( "outputAssetId" ), AssetId::generate().toString() );
    REQUIRE( DerivationRecord::fromJson( base ) );

    QJsonObject badParameters = base;
    badParameters.insert( QStringLiteral( "parameters" ), 1 );
    CHECK_FALSE( DerivationRecord::fromJson( badParameters ) );

    QJsonObject badInputs = base;
    badInputs.insert( QStringLiteral( "inputs" ), QJsonObject{} );
    CHECK_FALSE( DerivationRecord::fromJson( badInputs ) );

    QJsonObject badInputEntry = base;
    badInputEntry.insert( QStringLiteral( "inputs" ), QJsonArray{ 2 } );
    CHECK_FALSE( DerivationRecord::fromJson( badInputEntry ) );

    QJsonObject input;
    input.insert( QStringLiteral( "assetId" ), 3 );
    QJsonObject badInputAsset = base;
    badInputAsset.insert( QStringLiteral( "inputs" ), QJsonArray{ input } );
    CHECK_FALSE( DerivationRecord::fromJson( badInputAsset ) );

    QJsonObject badOutputAsset = base;
    badOutputAsset.insert( QStringLiteral( "outputAssetId" ), 4 );
    CHECK_FALSE( DerivationRecord::fromJson( badOutputAsset ) );
}

TEST_CASE( "derivation record: input revision must be present and numeric [R1-data-P3-10]" )
{
    QJsonObject input;
    input.insert( QStringLiteral( "assetId" ), AssetId::generate().toString() );
    input.insert( QStringLiteral( "revision" ), 1 );
    QJsonObject json;
    json.insert( QStringLiteral( "inputs" ), QJsonArray{ input } );
    REQUIRE( DerivationRecord::fromJson( json ) );

    input.remove( QStringLiteral( "revision" ) );
    json.insert( QStringLiteral( "inputs" ), QJsonArray{ input } );
    const auto missing = DerivationRecord::fromJson( json );
    CHECK_FALSE( missing );
    REQUIRE_FALSE( missing.diagnostics().isEmpty() );
    CHECK( missing.diagnostics().first().code == QStringLiteral( "derivation.invalid" ) );
}

TEST_CASE( "derivation record: workflow provenance stamps platform versions [F-S-data-02-03]" )
{
    const DerivationRecord record = makeWorkflowDerivation(
        QStringLiteral( "rs:ndvi" ), QJsonObject{}, QStringLiteral( "workflow" ),
        QStringLiteral( "run" ), QStringLiteral( "step" ) );
    CHECK( record.algorithmVersion == QStringLiteral( "1.0" ) );
    CHECK( record.softwareVersion == QStringLiteral( "SICNU GEO RS 1.0" ) );
}

TEST_CASE( "artifact object pool: failed executions can drop unrecorded objects [F-S-data-03-02]" )
{
    QTemporaryDir dir;
    const QString source = dir.filePath( QStringLiteral( "source.bin" ) );
    writePayload( source, "payload" );
    ArtifactObjectPool pool;
    REQUIRE( pool.enable( dir.filePath( QStringLiteral( "pool" ) ) ) );
    const auto object = pool.put( source, true );
    REQUIRE( object );
    REQUIRE( QFile::exists( object->poolPath ) );

    pool.removeUnrecordedObjects( QVector<PoolObject>{ *object } );
    CHECK_FALSE( QFile::exists( object->poolPath ) );
}

TEST_CASE( "execution cache: storeOutputPath ignores missing files [F-S-data-03-03]" )
{
    ExecutionResultCache &cache = ExecutionResultCache::instance();
    cache.clear();
    cache.setEnabled( true );
    QTemporaryDir dir;
    const QString missing = dir.filePath( QStringLiteral( "missing.tif" ) );
    const ExecutionFingerprint fp{ QByteArray( 32, '\x37' ) };
    cache.storeOutputPath( fp, missing );
    CHECK_FALSE( cache.lookupOutputPath( fp ).has_value() );
    cache.clear();
}

TEST_CASE( "import preflight: unopened directory products skip raster-quality warnings [F-S-data-03-05]" )
{
    QTemporaryDir dir;
    const QString safe = dir.filePath( QStringLiteral( "S2A_MSIL1C_20260901T000000_N0509.SAFE" ) );
    QDir().mkdir( safe );
    QDir().mkpath( safe + "/GRANULE/L1C_T31TCJ/IMG_DATA" );
    for ( const QString &core :
          { safe + "/manifest.safe", safe + "/MTD_MSIL1C.xml",
            safe + "/GRANULE/L1C_T31TCJ/MTD_TL.xml",
            safe + "/GRANULE/L1C_T31TCJ/IMG_DATA/T31TCJ_20260901T103021_B04.jp2" } )
    {
        writePayload( core, "\x00\x00\x00\x0cjP  \r\n\x87\n" );
    }

    const ImportPreflightReport report = ImportPreflight::inspect( safe );
    REQUIRE( report.resourceKind == ImportPreflightResourceKind::Product );
    CHECK( report.finding( QStringLiteral( "import.directory_product_root" ) ) != nullptr );
    CHECK( report.finding( QStringLiteral( "import.crs_missing" ) ) == nullptr );
    CHECK( report.finding( QStringLiteral( "import.geotransform_missing" ) ) == nullptr );
}

TEST_CASE( "raster grid: rotated extents use every affine corner [R1-data-P3-35]" )
{
    RasterGrid grid;
    grid.hasGeoTransform = true;
    grid.width = 10;
    grid.height = 20;
    grid.geoTransform = { 0.0, 1.0, 1.0, 0.0, -1.0, 1.0 };
    const auto extent = grid.extent();
    REQUIRE( extent );
    CHECK( extent->minimumX == 0.0 );
    CHECK( extent->maximumX == 30.0 );
    CHECK( extent->minimumY == -10.0 );
    CHECK( extent->maximumY == 20.0 );
}

TEST_CASE( "virtual raster recipe: scalar JSON fields are type checked [F-S-data-08-02]" )
{
    QJsonObject input;
    input.insert( QStringLiteral( "assetId" ), AssetId::generate().toString() );
    input.insert( QStringLiteral( "bandNumber" ), 1 );
    QJsonObject base;
    base.insert( QStringLiteral( "inputs" ), QJsonArray{ input } );
    base.insert( QStringLiteral( "targetCrs" ), QStringLiteral( "EPSG:4326" ) );
    base.insert( QStringLiteral( "targetResolutionX" ), 10.0 );
    base.insert( QStringLiteral( "targetResolutionY" ), 10.0 );
    REQUIRE( VirtualRasterRecipe::fromJson( base ) );

    QJsonObject bad = base;
    bad.insert( QStringLiteral( "targetCrs" ), 7 );
    CHECK_FALSE( VirtualRasterRecipe::fromJson( bad ) );
    bad = base;
    bad.insert( QStringLiteral( "targetResolutionX" ), QStringLiteral( "10" ) );
    CHECK_FALSE( VirtualRasterRecipe::fromJson( bad ) );
    input.insert( QStringLiteral( "bandNumber" ), QStringLiteral( "1" ) );
    bad = base;
    bad.insert( QStringLiteral( "inputs" ), QJsonArray{ input } );
    CHECK_FALSE( VirtualRasterRecipe::fromJson( bad ) );
}

TEST_CASE( "workspace catalog: nonnumeric schema stamps fail closed [F-S-data-08-03]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "catalog.sqlite" ) );
    {
        WorkspaceCatalog catalog;
        REQUIRE( catalog.open( dbPath ) );
    }
    sqlite3 *db = nullptr;
    REQUIRE( sqlite3_open( dbPath.toUtf8().constData(), &db ) == SQLITE_OK );
    sqlite3_exec( db, "UPDATE catalog_meta SET value='abc' WHERE key='schema_version'",
                  nullptr, nullptr, nullptr );
    sqlite3_close( db );

    WorkspaceCatalog catalog;
    QString error;
    CHECK_FALSE( catalog.open( dbPath, &error ) );
    CHECK( error.contains( QStringLiteral( "schema version unreadable" ) ) );
}
