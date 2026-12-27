// test_remote_map_display.cpp - AuthResolver seam + RemoteMap display materialization (#64)
//
// The first end-to-end display of a Remote Map Asset, and the first first-party
// touch of QgsAuthManager. A Ready remote map materializes through QgsRasterLayer
// with the provider key from canonicalProviderKey and a URI built per service;
// the AuthResolver injects the asset's authConfigId as a configured URI at
// materialization time (never credential material). An Offline/
// AuthenticationRequired remote map is refused at the addLayer Ready guard.
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QUrlQuery>

#include <qgsapplication.h>
#include <qgslayertree.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayerstore.h>
#include <qgsproviderregistry.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <qgswmsprovider.h>

#include "app/display/auth_resolver.h"
#include "app/display/qgis_display_manager.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/providers/data_source_probe.h"
#include "data/internal/source_provider_registry.h"
#include "data/providers/tms_source_provider.h"
#include "data/providers/wmts_source_provider.h"
#include "data/providers/xyz_source_provider.h"
#include "data/source_descriptor.h"
#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

using sicnu::data::AssetCapability;
using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::AssetState;
using sicnu::data::DataManager;
using sicnu::data::RemoteMapService;
using sicnu::data::RemoteMapStructure;
using sicnu::data::SourceDescriptor;
using sicnu::data::internal::NetworkProbe;
using sicnu::data::internal::ProbeOutcome;
using sicnu::display::AuthResolver;
using sicnu::display::DisplayViewId;
using sicnu::display::DisplayViewSpec;
using sicnu::display::QgisDisplayManager;
using sicnu::data::providers::XyzSourceProvider;

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_remote_map_display";
  static char *argv[] = { applicationName, nullptr };
  ( void )sicnu::test::qtlifecycle::heapQgsApplication( argc, argv, true );
  QgsApplication::initQgis();
}

/// Stub probe that reports Ready so the asset passes the addLayer Ready guard.
class StubReadyProbe final : public NetworkProbe
{
  public:
    ProbeOutcome probe( RemoteMapService service,
                        const QString &url,
                        const QMap<QString, QString> &options ) const override
    {
      ProbeOutcome outcome;
      outcome.state = AssetState::Ready;
      outcome.structure.service = service;
      outcome.structure.valid = true;
      ( void ) url;
      ( void ) options;
      return outcome;
    }
};

/// A stub AuthResolver that records what it was asked to apply and produces a
/// configured URI string. It NEVER returns credential material — the result is
/// the input URI with an authcfg parameter appended (mirroring the real
/// QgsDataSourceUri::setAuthConfigId path).
class RecordingAuthResolver final : public AuthResolver
{
  public:
    // Mutable: applyAuthConfig is const per the interface contract; the stub
    // records what it was asked to apply.
    mutable QString lastAuthConfigId;
    mutable QString lastProviderKey;
    mutable QString lastUri;
    mutable QString lastConfiguredUri;
    bool acceptConfig = true;

    sicnu::data::Result<QString> applyAuthConfig( const QString &authConfigId,
                                                  const QString &providerKey,
                                                  const QString &uri ) const override
    {
      lastAuthConfigId = authConfigId;
      lastProviderKey = providerKey;
      lastUri = uri;
      lastConfiguredUri.clear();
      if ( !acceptConfig )
      {
        return sicnu::data::Result<QString>::failure(
          sicnu::data::Diagnostic{ QStringLiteral( "auth.config_unavailable" ),
                                   QStringLiteral( "No auth config available for %1" )
                                     .arg( authConfigId ),
                                   sicnu::data::DiagnosticSeverity::Error } );
      }
      if ( authConfigId.isEmpty() )
      {
        lastConfiguredUri = uri;
        return sicnu::data::Result<QString>::success( uri );
      }
      // Produce a configured URI: the auth-cfg id rides as a parameter (never
      // credential material). The test asserts the result carries only the id.
      // Mirror QgisAuthResolver: a key=value provider URI is already
      // parameterized even when it contains no raw '?'.
      const bool alreadyParameterized =
        uri.contains( QChar( '?' ) ) || uri.contains( QChar( '=' ) );
      const QString configured =
        uri + ( alreadyParameterized ? QStringLiteral( "&" )
                                     : QStringLiteral( "?" ) ) +
        QStringLiteral( "authcfg=" ) + authConfigId;
      lastConfiguredUri = configured;
      return sicnu::data::Result<QString>::success( configured );
    }

    bool hasAuthConfig( const QString &authConfigId ) const override
    {
      return authConfigId.isEmpty() || acceptConfig;
    }

    QStringList knownAuthConfigIds() const override
    {
      return {};
    }
};

DisplayViewId createView( QgisDisplayManager &manager, QgsMapCanvas &canvas,
                          QgsLayerTree &tree, QgsMapLayerStore &store )
{
  DisplayViewSpec spec;
  spec.canvas = &canvas;
  spec.layerTree = &tree;
  spec.layerStore = &store;
  const auto created = manager.createView( spec );
  REQUIRE( created );
  return created.value();
}

SourceDescriptor xyzDescriptor( const QString &templateUrl,
                                const QString &authConfigId = QString() )
{
  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "xyz" );
  descriptor.canonicalSource = templateUrl;
  descriptor.dataOptions.insert( QStringLiteral( "zMin" ), QStringLiteral( "0" ) );
  descriptor.dataOptions.insert( QStringLiteral( "zMax" ), QStringLiteral( "12" ) );
  if ( !authConfigId.isEmpty() )
    descriptor.authConfigId = authConfigId;
  return descriptor;
}

/// Builds a DataManager whose registry resolves the selected service to Ready
/// via a stub probe (the default NoNetworkProbe would resolve Offline and fail
/// the addLayer Ready guard).
std::unique_ptr<DataManager> makeManager(const QString &serviceKey = QStringLiteral("xyz"))
{
  sicnu::data::internal::SourceProviderRegistry registry;
  static StubReadyProbe probe;
  if (serviceKey == QStringLiteral("tms"))
    registry.add(std::make_unique<sicnu::data::providers::TmsSourceProvider>(&probe));
  else if (serviceKey == QStringLiteral("wmts"))
    registry.add(std::make_unique<sicnu::data::providers::WmtsSourceProvider>(&probe));
  else
    registry.add(std::make_unique<XyzSourceProvider>(&probe));
  return registry.createDataManager();
}

} // namespace

TEST_CASE( "A Ready XYZ remote map materializes as a valid wms layer",
           "[remote_map][display]" )
{
  // The XYZ service key is not a QGIS raster provider. It must materialize as
  // the wms provider's offline-valid type=xyz mode, not merely reach the auth
  // seam and fail with an unknown provider.
  ensureQgisApplication();
  auto dataManager = makeManager();
  const auto registered =
    dataManager->registerSource( { xyzDescriptor(
      QStringLiteral( "https://tiles.example.com/{z}/{x}/{y}.png" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto added = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE( added );
  CHECK( authResolver.lastProviderKey == QStringLiteral( "wms" ) );
  CHECK( authResolver.lastUri.startsWith( QStringLiteral( "type=xyz&url=" ) ) );

  const auto *rasterLayer = qobject_cast<const QgsRasterLayer *>(
    displayManager.mapLayer( added.value() ) );
  REQUIRE( rasterLayer );
  CHECK( rasterLayer->isValid() );
  REQUIRE( rasterLayer->dataProvider() );
  CHECK( rasterLayer->dataProvider()->name() == QStringLiteral( "wms" ) );
  CHECK( rasterLayer->dataProvider()->dataSourceUri().contains(
           QStringLiteral( "zmin=0" ) ) );
  CHECK( rasterLayer->dataProvider()->dataSourceUri().contains(
           QStringLiteral( "zmax=12" ) ) );
}

TEST_CASE( "An authConfigId is applied at materialization time, not stored as a layer field",
           "[remote_map][display][auth]" )
{
  ensureQgisApplication();
  auto dataManager = makeManager();
  const auto registered = dataManager->registerSource(
    { xyzDescriptor( QStringLiteral( "https://secure.example.com/{z}/{x}/{y}.png" ),
                     QStringLiteral( "cfg-123" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto added = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE( added );

  // The resolver was invoked with the mapped QGIS provider key and final URI.
  CHECK( authResolver.lastAuthConfigId == QStringLiteral( "cfg-123" ) );
  CHECK( authResolver.lastProviderKey == QStringLiteral( "wms" ) );
  CHECK( authResolver.lastUri.startsWith( QStringLiteral( "type=xyz&url=" ) ) );
  CHECK( authResolver.lastConfiguredUri.contains( QStringLiteral( "authcfg=cfg-123" ) ) );

  const auto *rasterLayer = qobject_cast<const QgsRasterLayer *>(
    displayManager.mapLayer( added.value() ) );
  REQUIRE( rasterLayer );
  CHECK( rasterLayer->isValid() );
  REQUIRE( rasterLayer->dataProvider() );
  CHECK( rasterLayer->dataProvider()->name() == QStringLiteral( "wms" ) );
}

TEST_CASE( "The AuthResolver result carries the auth-cfg id, never credential material",
           "[remote_map][display][auth]" )
{
  // Direct test of the resolver contract: the configured URI it produces
  // contains the auth-cfg id reference, NOT a password. (The real
  // QgsAuthManager-backed resolver sets the authcfg parameter; the stub models
  // it.) This is the load-bearing credential-discipline assertion.
  RecordingAuthResolver authResolver;
  const auto configured = authResolver.applyAuthConfig(
    QStringLiteral( "cfg-123" ), QStringLiteral( "wms" ),
    QStringLiteral( "type=xyz&url=https%3A%2F%2Fsecure.example.com%2F%7Bz%7D%2F%7Bx%7D%2F%7By%7D.png" ) );
  REQUIRE( configured );
  CHECK( configured.value().contains( QStringLiteral( "authcfg=cfg-123" ) ) );
  // No password/secret/token string appears in the configured URI.
  CHECK_FALSE( configured.value().contains( QStringLiteral( "password" ),
                                            Qt::CaseInsensitive ) );
}

TEST_CASE( "An empty authConfigId is applied as a no-op when the service is open",
           "[remote_map][display][auth]" )
{
  ensureQgisApplication();
  auto dataManager = makeManager();
  // No authConfigId on the descriptor — an open service.
  const auto registered = dataManager->registerSource(
    { xyzDescriptor( QStringLiteral( "https://open.example.com/{z}/{x}/{y}.png" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto added = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE( added );
  // An empty authConfigId is still passed through to the resolver; the resolver
  // for an open service returns the URI unchanged (no authcfg parameter).
  CHECK( authResolver.lastAuthConfigId.isEmpty() );
  CHECK( authResolver.lastProviderKey == QStringLiteral( "wms" ) );
  CHECK( authResolver.lastUri.startsWith( QStringLiteral( "type=xyz&url=" ) ) );
  CHECK( authResolver.lastConfiguredUri == authResolver.lastUri );
  CHECK_FALSE( authResolver.lastConfiguredUri.contains( QStringLiteral( "authcfg=" ) ) );

  const auto *rasterLayer = qobject_cast<const QgsRasterLayer *>(
    displayManager.mapLayer( added.value() ) );
  REQUIRE( rasterLayer );
  CHECK( rasterLayer->isValid() );
}

TEST_CASE( "An Offline remote map is refused at the addLayer Ready guard",
           "[remote_map][display]" )
{
  ensureQgisApplication();
  // Build a manager whose probe reports Offline.
  sicnu::data::internal::SourceProviderRegistry registry;
  class OfflineProbe final : public NetworkProbe
  {
    ProbeOutcome probe( RemoteMapService service, const QString &,
                        const QMap<QString, QString> & ) const override
    {
      ProbeOutcome outcome;
      outcome.state = AssetState::Offline;
      outcome.structure.service = service;
      return outcome;
    }
  };
  static OfflineProbe probe;
  registry.add( std::make_unique<XyzSourceProvider>( &probe ) );
  auto dataManager = registry.createDataManager();

  const auto registered = dataManager->registerSource(
    { xyzDescriptor( QStringLiteral( "https://down.example.com/{z}/{x}/{y}.png" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );
  REQUIRE( dataManager->asset( registered.assetId )->state() == AssetState::Offline );

  RecordingAuthResolver authResolver;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  // The existing addLayer Ready guard refuses a non-Ready remote map.
  const auto layer = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE_FALSE( layer );
  CHECK( layer.diagnostics().first().code == QStringLiteral( "display.asset_not_ready" ) );
}

TEST_CASE( "An auth-config failure refuses materialization (no unauthenticated layer)",
           "[remote_map][display][auth]" )
{
  // The load-bearing security contract: when the AuthResolver cannot apply the
  // config, addLayer must refuse rather than fall back to an unauthenticated
  // URI. A Ready remote map is built, the resolver rejects the config, and no
  // layer is registered.
  ensureQgisApplication();
  auto dataManager = makeManager();
  const auto registered = dataManager->registerSource(
    { xyzDescriptor( QStringLiteral( "https://secure.example.com/{z}/{x}/{y}.png" ),
                     QStringLiteral( "cfg-bad" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );
  REQUIRE( dataManager->asset( registered.assetId )->state() == AssetState::Ready );

  RecordingAuthResolver authResolver;
  authResolver.acceptConfig = false;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto layer = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE_FALSE( layer );
  CHECK( layer.diagnostics().first().code == QStringLiteral( "auth.config_unavailable" ) );
  // The resolver is invoked with the mapped QGIS provider key regardless of
  // whether the auth config is accepted.
  CHECK( authResolver.lastAuthConfigId == QStringLiteral( "cfg-bad" ) );
  CHECK( authResolver.lastProviderKey == QStringLiteral( "wms" ) );
  CHECK( authResolver.lastUri.startsWith( QStringLiteral( "type=xyz&url=" ) ) );
  const auto snapshot = displayManager.view( viewId );
  REQUIRE( snapshot.has_value() );
  CHECK( snapshot->layerIds().isEmpty() );
}

TEST_CASE( "QgisDisplayManager layer visibility and ordering encapsulation",
           "[display][layer][visibility]" )
{
  ensureQgisApplication();
  auto dataManager = makeManager();
  const auto registered = dataManager->registerSource(
    { xyzDescriptor( QStringLiteral( "https://tile.example.com/{z}/{x}/{y}.png" ) ) } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  QgsMapCanvas canvas;
  canvas.resize( 400, 400 );
  QgsMapLayerStore layerStore;
  QgsLayerTree layerTree;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  auto mapLayer = std::make_unique<QgsVectorLayer>( QStringLiteral( "Point?crs=EPSG:4326" ),
                                                    QStringLiteral( "TestLayer" ),
                                                    QStringLiteral( "memory" ) );
  REQUIRE( mapLayer->isValid() );
  auto *layerPtr = mapLayer.release();
  layerStore.addMapLayer( layerPtr );
  layerTree.addLayer( layerPtr );

  const auto layerResult = displayManager.adoptLayer( viewId, registered.assetId, layerPtr );
  REQUIRE( layerResult );
  const auto layerId = layerResult.value();

  CHECK( displayManager.isLayerVisible( layerId ) );

  REQUIRE( displayManager.setLayerVisible( layerId, false ) );
  CHECK_FALSE( displayManager.isLayerVisible( layerId ) );

  REQUIRE( displayManager.setLayerVisible( layerId, true ) );
  CHECK( displayManager.isLayerVisible( layerId ) );

  REQUIRE( displayManager.moveLayerTop( layerId ) );
  REQUIRE( displayManager.moveLayerBottom( layerId ) );

  QCoreApplication::processEvents();
}

TEST_CASE( "The QGIS provider registry contains the wms provider used by RemoteMap",
           "[remote_map][display]" )
{
  // #2225: this assertion prevents the vendored build from silently omitting
  // the provider again while the URI tests continue to pass in isolation.
  ensureQgisApplication();
  const QStringList providers = QgsProviderRegistry::instance()->providerList();
  CHECK( providers.contains( QStringLiteral( "wms" ) ) );
  CHECK_FALSE( providers.contains( QStringLiteral( "xyz" ) ) );
  CHECK_FALSE( providers.contains( QStringLiteral( "tms" ) ) );
  CHECK_FALSE( providers.contains( QStringLiteral( "wmts" ) ) );
}

TEST_CASE( "A TMS remote map materializes as a valid row-flipped wms layer",
           "[remote_map][display]" )
{
  ensureQgisApplication();
  auto dataManager = makeManager( QStringLiteral( "tms" ) );

  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "tms" );
  descriptor.canonicalSource =
    QStringLiteral( "https://tms.example.com/{z}/{x}/{y}.jpg" );
  descriptor.dataOptions.insert( QStringLiteral( "zMin" ), QStringLiteral( "1" ) );
  descriptor.dataOptions.insert( QStringLiteral( "zMax" ), QStringLiteral( "14" ) );
  const auto registered = dataManager->registerSource( { descriptor } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto added = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE( added );
  const auto *rasterLayer = qobject_cast<const QgsRasterLayer *>(
    displayManager.mapLayer( added.value() ) );
  REQUIRE( rasterLayer );
  CHECK( rasterLayer->isValid() );
  REQUIRE( rasterLayer->dataProvider() );
  CHECK( rasterLayer->dataProvider()->name() == QStringLiteral( "wms" ) );
  const QString layerUri = rasterLayer->dataProvider()->dataSourceUri();
  CHECK( layerUri.startsWith( QStringLiteral( "type=xyz&url=" ) ) );
  CHECK( layerUri.contains( QStringLiteral( "%7B-y%7D" ) ) );
  CHECK_FALSE( layerUri.contains( QStringLiteral( "%7By%7D" ) ) );
  CHECK( layerUri.contains( QStringLiteral( "zmin=1" ) ) );
  CHECK( layerUri.contains( QStringLiteral( "zmax=14" ) ) );
}

TEST_CASE( "A WMTS remote map reaches auth with a recognizable capabilities URL",
           "[remote_map][display]" )
{
  // WMTS layer validity requires live GetCapabilities, so stop at the auth seam
  // and assert the exact provider/URI mapping without making a network request.
  // The decoded url must satisfy QgsWmsProvider::isUrlForWMTS; otherwise QGIS
  // appends WMS GetCapabilities and never parses the WMTS capabilities document.
  ensureQgisApplication();
  auto dataManager = makeManager( QStringLiteral( "wmts" ) );

  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "wmts" );
  descriptor.canonicalSource = QStringLiteral( "https://wmts.example.com" );
  descriptor.authConfigId = QStringLiteral( "cfg-wmts" );
  descriptor.dataOptions.insert( QStringLiteral( "layer" ),
                                 QStringLiteral( "Imagery" ) );
  descriptor.dataOptions.insert( QStringLiteral( "tileMatrixSet" ),
                                 QStringLiteral( "EPSG:3857" ) );
  descriptor.dataOptions.insert( QStringLiteral( "format" ),
                                 QStringLiteral( "image/png" ) );
  const auto registered = dataManager->registerSource( { descriptor } );
  REQUIRE_FALSE( registered.assetId.isNull() );

  RecordingAuthResolver authResolver;
  authResolver.acceptConfig = false;
  QgisDisplayManager displayManager( dataManager.get(), &authResolver );
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const auto layer = displayManager.addLayer( viewId, registered.assetId );
  REQUIRE_FALSE( layer );
  CHECK( layer.diagnostics().first().code ==
         QStringLiteral( "auth.config_unavailable" ) );
  CHECK( authResolver.lastProviderKey == QStringLiteral( "wms" ) );
  CHECK( authResolver.lastUri == QStringLiteral(
           "type=wmts&layers=Imagery&styles=&format=image%2Fpng&tileMatrixSet=EPSG%3A3857&url=https%3A%2F%2Fwmts.example.com%3FSERVICE%3DWMTS%26REQUEST%3DGetCapabilities" ) );
  const QUrlQuery query( authResolver.lastUri );
  const QString capabilitiesUrl =
    query.queryItemValue( QStringLiteral( "url" ), QUrl::FullyDecoded );
  CHECK( QgsWmsProvider::isUrlForWMTS( capabilitiesUrl ) );
  CHECK_FALSE( capabilitiesUrl.contains( QStringLiteral( "SERVICE=WMS" ),
                                         Qt::CaseInsensitive ) );
}
