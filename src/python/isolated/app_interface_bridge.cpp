// src/python/isolated/app_interface_bridge.cpp
#include "app_interface_bridge.h"
#include "active_view_host.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "python_ipc_server.h"
#include "shared_memory_segment.h"
#include "processing/framework/python_algorithm_adapter.h"
#include "processing/framework/python_processing_provider_adapter.h"
#include "processing/framework/algorithm_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/json_params_converter.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <gdal.h>

#include <qgsmaplayer.h>

#include <QJsonArray>
#include <QHash>
#include <QMutex>
#include <QPointer>
#include <QSet>

#include <cstring>
#include <optional>
#include <variant>
#include <vector>

namespace sicnu::python::isolated
{
namespace {

/// Per-segment height cap (ADR 0064 tile-by-tile delivery). A raster taller
/// than this splits into row-chunk tiles — one shared-memory segment per tile —
/// so a single giant segment never exceeds practical /dev/shm object sizes and
/// the worker still sees the whole raster zero-copy (one array per tile).
constexpr int kSegmentHeightCap = 1024;

/// Process-wide ownership of Python-registered algorithm ids. A worker could
/// otherwise overwrite a builtin (rs:/gdal:...) or another plugin's adapter
/// and unload then delete the shared registration.
QMutex &pythonAlgorithmMutex()
{
    static QMutex mutex;
    return mutex;
}

QSet<QString> &pythonAlgorithmIds()
{
    static QSet<QString> ids;
    return ids;
}

bool claimPythonAlgorithmId( const QString &id )
{
    QMutexLocker locker( &pythonAlgorithmMutex() );
    if ( pythonAlgorithmIds().contains( id ) )
        return false;
    pythonAlgorithmIds().insert( id );
    return true;
}

void releasePythonAlgorithmId( const QString &id )
{
    QMutexLocker locker( &pythonAlgorithmMutex() );
    pythonAlgorithmIds().remove( id );
}

/// Failure-path cleanup for the ADR 0064 opt-in flag. Every early return of
/// migrateRasterInputToShm() past the opt-in check must drop `__shm_key__`
/// from \a params: the leftover boolean `true` survives
/// json_params_converter untouched, and the worker daemon's truthy check then
/// tries to mount a shared-memory segment literally named `True` — a
/// TypeError the daemon does not catch, so the promised fallback to GDAL
/// never happened (#1556). Same cleanup the success paths apply below.
void dropShmOptInFlag( QVariantMap &params )
{
  params.remove( QStringLiteral( "__shm_key__" ) );
}

/// ADR 0064 opt-in zero-copy delivery. When a caller sets
/// `__shm_key__: true` on the request (the opt-in flag) alongside a raster
/// file-path input, migrate that raster into shared-memory segment(s) so the
/// Python worker receives it as zero-copy numpy arrays instead of opening the
/// file itself. Returns the segments (kept alive for the duration of the RPC)
/// or an empty vector if migration did not apply / failed (on failure the path
/// is left untouched and the opt-in flag dropped so the plugin falls back to
/// GDAL).
///
/// Rasters not taller than kSegmentHeightCap migrate as ONE segment, delivered
/// as `__shm_array__` (key + __shm_width__/__shm_height__/__shm_bands__/__shm_dtype__
/// in \a params). Taller
/// rasters split into ceil(height / kSegmentHeightCap) row-chunk tiles, each a
/// segment of its own; \a params then carries a `__shm_tiles__` array (one
/// entry per tile: key + tile width/height/bands/dtype + the tile's first row
/// in the source raster) and the daemon mounts each tile as an array.
///
/// The raster's NATIVE dtype is preserved for the common integer and float
/// types (Byte->UInt8, UInt16->UInt16, Int32->Int32, Float32->Float32); any
/// other type (Float64, Int16, ...) falls back to the float32 conversion
/// path.
std::vector<std::unique_ptr<SharedMemorySegment>> migrateRasterInputToShm(
  const Json::Value &execParams, QVariantMap &params )
{
  // Opt-in flag must be explicitly true.
  if ( !execParams.isMember( "__shm_key__" ) || !execParams["__shm_key__"].isBool()
       || !execParams["__shm_key__"].asBool() )
    return {};

  // The conventional raster input key is "input" (see operators/framework/rs_schema.h
  // makeRasterParam("input", ...)). Only migrate when it is present and looks like a path.
  if ( !execParams.isMember( "input" ) || !execParams["input"].isString() )
  {
    dropShmOptInFlag( params );
    return {};
  }
  const QString path = QString::fromStdString( execParams["input"].asString() );
  if ( path.isEmpty() )
  {
    dropShmOptInFlag( params );
    return {};
  }

  GdalDatasetWrapper ds;
  if ( !ds.open( path ) || !ds.isValid() )
  {
    dropShmOptInFlag( params ); // let the plugin surface the GDAL error itself
    return {};
  }

  const int width = ds.width();
  const int height = ds.height();
  const int bands = ds.bandCount();
  if ( width <= 0 || height <= 0 || bands <= 0 )
  {
    dropShmOptInFlag( params );
    return {};
  }

  // Map the band's native GDAL type to a segment dtype. Byte/UInt16/Int32/
  // Float32/Float64 map 1:1 (preserving the source dtype, byte-exact); any
  // remaining type keeps the float32 conversion path (readBandData below).
  bool useNative = true;
  SharedMemorySegment::DType segDtype = SharedMemorySegment::DType::Float32;
  const int firstBandType = ds.bandDataType( 1 );
  switch ( firstBandType )
  {
    case GDT_Byte:
      segDtype = SharedMemorySegment::DType::UInt8;
      break;
    case GDT_UInt16:
      segDtype = SharedMemorySegment::DType::UInt16;
      break;
    case GDT_Int32:
      segDtype = SharedMemorySegment::DType::Int32;
      break;
    case GDT_Float32:
      segDtype = SharedMemorySegment::DType::Float32;
      break;
    case GDT_Float64:
      segDtype = SharedMemorySegment::DType::Float64;
      break;
    default:
      useNative = false; // Int16/etc. -> float32 conversion
      break;
  }

  // Verify all bands share the same native dtype; mixed-dtype datasets must
  // fall back to Float32 conversion so every band matches segDtype/elemSize.
  if ( useNative )
  {
    for ( int b = 2; b <= bands; ++b )
    {
      if ( ds.bandDataType( b ) != firstBandType )
      {
        useNative = false;
        segDtype = SharedMemorySegment::DType::Float32;
        break;
      }
    }
  }

  const size_t elemSize = SharedMemorySegment::dtypeSize( segDtype );

  // DATAPY-10: windowed tiled reads straight into payload to avoid full-plane
  // materialization (previously ~2x scene in host RAM + /dev/shm).
  std::vector<std::unique_ptr<SharedMemorySegment>> segments;
  std::vector<QVariantMap> tileManifest;
  const int tileHeight = height <= kSegmentHeightCap ? height : kSegmentHeightCap;
  // Reusable per-band tile window buffer (avoids per-tile allocation churn)
  std::vector<unsigned char> nativeTileBuf;
  std::vector<float> floatTileBuf;
  for ( int rowStart = 0; rowStart < height; rowStart += tileHeight )
  {
    const int tileRows = std::min( tileHeight, height - rowStart );
    auto seg = std::make_unique<SharedMemorySegment>();
    if ( !seg->create( width, tileRows, bands, segDtype ) )
    {
      dropShmOptInFlag( params );
      return {};
    }

    char *payload = static_cast<char *>( seg->payload() );
    // Pre-read each band's window for this tile, then interleave per row.
    for ( int b = 0; b < bands; ++b )
    {
      if ( useNative )
      {
        // #1917: each band is read in its own GDAL dtype, which may exceed elemSize.
        const size_t bandElem = static_cast<size_t>( GDALGetDataTypeSizeBytes(
          static_cast<GDALDataType>( ds.bandDataType( b + 1 ) ) ) );
        const size_t bufElem = bandElem > elemSize ? bandElem : elemSize;
        nativeTileBuf.resize( static_cast<size_t>( width ) * tileRows * bufElem );
        if ( !ds.readBandWindowNative( b + 1, 0, rowStart, width, tileRows, nativeTileBuf.data() ) )
        {
          dropShmOptInFlag( params );
          return {};
        }
        for ( int y = 0; y < tileRows; ++y )
        {
          const unsigned char *srcRow = nativeTileBuf.data() + static_cast<size_t>( y ) * width * elemSize;
          for ( int x = 0; x < width; ++x )
          {
            std::memcpy( payload + ( ( static_cast<size_t>( y ) * width + x ) * bands + b ) * elemSize,
                         srcRow + static_cast<size_t>( x ) * elemSize, elemSize );
          }
        }
      }
      else
      {
        floatTileBuf.resize( static_cast<size_t>( width ) * tileRows );
        if ( !ds.readBandWindow( b + 1, 0, rowStart, width, tileRows, floatTileBuf.data() ) )
        {
          dropShmOptInFlag( params );
          return {};
        }
        float *floatPayload = reinterpret_cast<float *>( payload );
        for ( int y = 0; y < tileRows; ++y )
        {
          const float *srcRow = floatTileBuf.data() + static_cast<size_t>( y ) * width;
          for ( int x = 0; x < width; ++x )
            floatPayload[( static_cast<size_t>( y ) * width + x ) * bands + b] = srcRow[x];
        }
      }
    }

    if ( height > kSegmentHeightCap )
    {
      // Tile path: manifest entry per segment so the daemon can mount each tile.
      QVariantMap tile;
      tile.insert( QStringLiteral( "key" ), seg->nativeKey() );
      tile.insert( QStringLiteral( "width" ), width );
      tile.insert( QStringLiteral( "height" ), tileRows );
      tile.insert( QStringLiteral( "bands" ), bands );
      tile.insert( QStringLiteral( "dtype" ), static_cast<int>( segDtype ) );
      tile.insert( QStringLiteral( "row" ), rowStart );
      tileManifest.push_back( tile );
    }

    segments.push_back( std::move( seg ) );
  }

  // Replace the opt-in flag with the real keys + metadata the daemon expects.
  if ( height > kSegmentHeightCap )
  {
    // Tile path: send the __shm_tiles__ manifest and DROP the __shm_key__ opt-in
    // flag (still boolean true in params) — the daemon checks __shm_key__ BEFORE
    // __shm_tiles__, so a leftover bool would be mounted as a bogus segment key.
    QVariantList manifest;
    for ( const QVariantMap &tile : tileManifest )
      manifest.append( tile );
    params.insert( QStringLiteral( "__shm_tiles__" ), manifest );
    dropShmOptInFlag( params );
  }
  else
  {
    params.insert( QStringLiteral( "__shm_key__" ), segments.front()->nativeKey() );
    // Namespaced delivery keys — do not clobber plugin algorithm params
    // that legitimately use width/height/bands/dtype (#1095b).
    params.insert( QStringLiteral( "__shm_width__" ), width );
    params.insert( QStringLiteral( "__shm_height__" ), height );
    params.insert( QStringLiteral( "__shm_bands__" ), bands );
    params.insert( QStringLiteral( "__shm_dtype__" ), static_cast<int>( segDtype ) );
  }
  return segments;
}

} // namespace


QJsonObject ActiveLayerSummary::toJsonObject() const
{
  QJsonObject res;
  if ( isValid )
  {
    res[QStringLiteral( "name" )] = name;
    res[QStringLiteral( "source" )] = source;
    res[QStringLiteral( "type" )] = type;
    res[QStringLiteral( "crs" )] = crs;
    res[QStringLiteral( "status" )] = QStringLiteral( "ok" );
  }
  else
  {
    res[QStringLiteral( "status" )] = QStringLiteral( "no_active_layer" );
  }
  return res;
}

QJsonObject CanvasViewportSummary::toJsonObject() const
{
  QJsonObject res;
  if ( isValid )
  {
    QJsonArray extentArr;
    extentArr.append( xMin );
    extentArr.append( yMin );
    extentArr.append( xMax );
    extentArr.append( yMax );

    res[QStringLiteral( "extent" )] = extentArr;
    res[QStringLiteral( "scale" )] = scale;
    res[QStringLiteral( "status" )] = QStringLiteral( "ok" );
  }
  else
  {
    res[QStringLiteral( "status" )] = QStringLiteral( "no_canvas" );
  }
  return res;
}

AppInterfaceBridge::AppInterfaceBridge( sicnu::data::DataManager *dataManager, ActiveViewHost *activeViewHost, QMenu *parentMenu, QObject *parent )
  : QObject( parent )
  , m_dataManager( dataManager )
  , m_activeViewHost( activeViewHost )
  , m_parentMenu( parentMenu )
{
}

AppInterfaceBridge::~AppInterfaceBridge()
{
  // #1691: last-resort net — unload() and the adapter's load-failure path
  // revoke explicitly; anything that discards a bound bridge without going
  // through them must not leave ghost py: entries behind. Idempotent (empty
  // list is a no-op) and IPC-free, so it is safe at destruction time; a
  // throwing registry is swallowed — destruction must not propagate.
  try
  {
    unregisterRegisteredAlgorithms();
  }
  catch ( ... )
  {
  }
}

void AppInterfaceBridge::setDataManager( sicnu::data::DataManager *dataManager )
{
  m_dataManager = dataManager;
}

sicnu::data::DataManager *AppInterfaceBridge::dataManager() const
{
  return m_dataManager;
}

void AppInterfaceBridge::setActiveViewHost( ActiveViewHost *host )
{
  m_activeViewHost = host;
}

ActiveViewHost *AppInterfaceBridge::activeViewHost() const
{
  return m_activeViewHost;
}

void AppInterfaceBridge::setParentMenu( QMenu *parentMenu )
{
  m_parentMenu = parentMenu;
}

QMenu *AppInterfaceBridge::parentMenu() const
{
  return m_parentMenu;
}

void AppInterfaceBridge::bindIpcServer( PythonIpcServer *ipcServer )
{
  if ( m_ipcServer )
    disconnect( m_ipcServer, &PythonIpcServer::messageReceived, this, &AppInterfaceBridge::handleIpcMessage );
  m_ipcServer = ipcServer;
  if ( m_ipcServer )
  {
    connect( m_ipcServer, &PythonIpcServer::messageReceived, this, &AppInterfaceBridge::handleIpcMessage );
    setupDefaultAlgorithmHandler();
  }
}

PythonIpcServer *AppInterfaceBridge::ipcServer() const
{
  return m_ipcServer;
}

int AppInterfaceBridge::registeredActionCount() const
{
  return m_registeredActions.size();
}

QStringList AppInterfaceBridge::registeredAlgorithmIds() const
{
  return m_registeredAlgorithmIds;
}

void AppInterfaceBridge::unregisterRegisteredAlgorithms()
{
  if ( m_registeredAlgorithmIds.isEmpty() )
    return;
  auto providers = sicnu::AlgorithmEngine::instance().registeredProviders();
  std::shared_ptr<sicnu::PythonProcessingProviderAdapter> pythonProvider;
  for ( const auto &provider : providers )
  {
    if ( provider && provider->providerId() == QStringLiteral( "python_plugins" ) )
    {
      pythonProvider = std::dynamic_pointer_cast<sicnu::PythonProcessingProviderAdapter>( provider );
      break;
    }
  }
  for ( const QString &algoId : m_registeredAlgorithmIds )
  {
    // Drop the process-wide ownership BEFORE the registry entry so another
    // plugin may claim the id once this one is gone; only ids this bridge
    // owns are in the list (builtin/shared ids were refused at registration).
    releasePythonAlgorithmId( algoId );
    if ( pythonProvider )
      pythonProvider->removeAlgorithm( algoId );
    else
      sicnu::processing::AtomicAlgorithmRegistry::instance().unregisterAdapter(
        algoId.toStdString() );
  }
  m_registeredAlgorithmIds.clear();
}

void AppInterfaceBridge::setupDefaultAlgorithmHandler()
{
  setAlgorithmRegisterHandler( [this]( const QString &algoId, const QString &name, const QString &group, const QString &desc ) -> bool {
    sicnu::processing::AlgorithmDescriptor algoDesc;
    algoDesc.id = algoId.toStdString();
    algoDesc.displayName = name.isEmpty() ? algoId.toStdString() : name.toStdString();
    algoDesc.group = group.isEmpty() ? "Python Plugins" : group.toStdString();
    algoDesc.description = desc.toStdString();

    QPointer<AppInterfaceBridge> weakBridge( this );
    auto adapter = std::make_shared<sicnu::processing::PythonAlgorithmAdapter>(
      algoDesc,
      [weakBridge, algoId]( const Json::Value &execParams, sicnu::processing::ProgressCallback progress,
                            std::function<bool()> isCancelled ) -> Json::Value {
        if ( isCancelled && isCancelled() )
        {
          throw std::runtime_error( "Python algorithm cancelled before execution" );
        }
        if ( !weakBridge || !weakBridge->ipcServer() )
        {
          throw std::runtime_error( "IPC Server not available" );
        }
        auto *ipc = weakBridge->ipcServer();
        QJsonObject req;
        req[QStringLiteral( "id" )] = algoId;
        QVariantMap params = sicnu::processing::jsonParamsToVariantMap( execParams );

        // ADR 0064 opt-in: if the caller asked for zero-copy delivery
        // (__shm_key__: true) and supplied a raster "input" path, migrate the
        // raster into a shared-memory segment now. The segment is held alive
        // for the duration of the RPC below; RAII reclaims them (detach+unlink)
        // on return or exception, so the /dev/shm backing objects never leak.
        // One segment for a short raster, one per row-chunk tile for a tall one
        // (ADR 0064 tile-by-tile delivery).
        std::vector<std::unique_ptr<SharedMemorySegment>> shmSegs =
          migrateRasterInputToShm( execParams, params );

        req[QStringLiteral( "params" )] = QJsonObject::fromVariantMap( params );

        QJsonObject execResult;
        bool execIsError = false;
        const AwaitStatus awaitStatus = ipc->sendRequestSync(
          QStringLiteral( "processing.execute_algorithm" ), req, execResult, execIsError, 300000,
          isCancelled );
        // Drop the mapping before returning; the daemon has already
        // close()+unlink()ed on its side too (best-effort, idempotent).
        shmSegs.clear();
        switch ( awaitStatus )
        {
          // Failure messages carry the shared isolation diagnostic codes
          // (exprs/plugin_diagnostics.h E6xxx) so both worker transports
          // surface one failure taxonomy (isolation runtime 5.0 alignment).
          case AwaitStatus::NoClient:
            throw std::runtime_error(
              "E6006: IPC client not connected (Python worker unavailable)" );
          case AwaitStatus::Disconnected:
            throw std::runtime_error(
              "E6005: Python worker disconnected during algorithm execution" );
          case AwaitStatus::Timeout:
            throw std::runtime_error( "E6004: Python algorithm execution timed out" );
          case AwaitStatus::Cancelled:
            throw std::runtime_error( "E6009: Python algorithm execution cancelled" );
          case AwaitStatus::Ok:
            break;
        }
        if ( execIsError )
        {
          std::string errMsg = execResult[QStringLiteral( "message" )].toString( QStringLiteral( "Python algorithm execution failed" ) ).toStdString();
          throw std::runtime_error( errMsg );
        }
        if ( execResult[QStringLiteral( "status" )].toString() != QStringLiteral( "ok" ) )
        {
          throw std::runtime_error( "Python algorithm execution failed" );
        }
        if ( progress ) progress( 100, "Completed" );
        return sicnu::processing::jsonValueFromQJson( execResult );
      }
    );

    auto providers = sicnu::AlgorithmEngine::instance().registeredProviders();
    std::shared_ptr<sicnu::PythonProcessingProviderAdapter> pythonProvider;
    for ( const auto &provider : providers )
    {
      if ( provider && provider->providerId() == QStringLiteral( "python_plugins" ) )
      {
        pythonProvider = std::dynamic_pointer_cast<sicnu::PythonProcessingProviderAdapter>( provider );
        break;
      }
    }

    if ( pythonProvider )
    {
      pythonProvider->addAlgorithm( adapter );
    }
    else
    {
      sicnu::processing::AtomicAlgorithmRegistry::instance().registerAdapter( adapter );
    }
    return true;
  } );
}

void AppInterfaceBridge::handleIpcMessage( const QJsonObject &message )
{
  if ( !message.contains( QStringLiteral( "method" ) ) )
    return;

  QString method = message[QStringLiteral( "method" )].toString();
  const QJsonValue idValue = message.value( QStringLiteral( "id" ) );
  if ( !idValue.isUndefined() && !idValue.isNull()
       && ( !idValue.isDouble() || idValue.toDouble() != static_cast<double>( idValue.toInt() ) ) )
  {
    qWarning() << "AppInterfaceBridge: dropping IPC method with non-integer id" << method;
    return;
  }
  int msgId = idValue.toInt( 0 );
  QJsonObject params = message[QStringLiteral( "params" )].toObject();

  if ( method == QStringLiteral( "ui.add_plugin_menu" ) )
  {
    QString menuTitle = params[QStringLiteral( "menu_title" )].toString();
    QString actionTitle = params[QStringLiteral( "action_title" )].toString();
    QString callbackId = params[QStringLiteral( "callback_id" )].toString();

    if ( !m_parentMenu )
    {
      // Headless mode: no menu host — report ui_unavailable instead of
      // registering a dead QAction.
      if ( m_ipcServer && msgId > 0 )
      {
        QJsonObject res;
        res[QStringLiteral( "status" )] = QStringLiteral( "ui_unavailable" );
        res[QStringLiteral( "callback_id" )] = callbackId;
        m_ipcServer->sendResponse( msgId, res );
      }
      return;
    }

    if ( QAction *existing = m_registeredActions.value( callbackId, nullptr ) )
    {
      m_parentMenu->removeAction( existing );
      existing->deleteLater();
      m_registeredActions.remove( callbackId );
    }
    auto *action = new QAction( actionTitle, this );
    m_registeredActions[callbackId] = action;
    m_parentMenu->addAction( action );

    connect( action, &QAction::triggered, this, [this, callbackId]() {
      emit actionTriggered( callbackId );
      if ( m_ipcServer )
      {
        QJsonObject triggerParams;
        triggerParams[QStringLiteral( "callback_id" )] = callbackId;
        m_ipcServer->sendRequest( QStringLiteral( "ui.on_action_triggered" ), triggerParams );
      }
    } );

    if ( m_ipcServer && msgId > 0 )
    {
      QJsonObject res;
      res[QStringLiteral( "status" )] = QStringLiteral( "registered" );
      res[QStringLiteral( "callback_id" )] = callbackId;
      m_ipcServer->sendResponse( msgId, res );
    }
    return;
  }

  QJsonObject response;
  if ( dispatchIpcMessage( message, response ) )
  {
    if ( m_ipcServer && msgId > 0 )
    {
      m_ipcServer->sendResponse( msgId, response );
    }
    return;
  }

  // Unknown method: the request still gets a TYPED answer. Silence here
  // left the worker's proxy waiting on a response that never came — one
  // version-skewed call wedged the daemon until the host's whole-request
  // timeout (#1462).
  if ( m_ipcServer && msgId > 0 )
  {
    m_ipcServer->sendError( msgId, QStringLiteral( "unknown method: " ) + method );
  }
}

ActiveLayerSummary AppInterfaceBridge::getActiveLayerSummary() const
{
  ActiveLayerSummary summary;
  if ( !m_dataManager || m_activeAssetId.isNull() )
  {
    return summary;
  }

  const std::optional<sicnu::data::AssetSnapshot> asset = m_dataManager->asset( m_activeAssetId );
  if ( !asset )
  {
    return summary;
  }

  summary.isValid = true;
  summary.name = asset->displayName();
  summary.source = asset->source().canonicalSource;
  const bool isRaster = asset->kind() == sicnu::data::AssetKind::Raster ||
                        asset->kind() == sicnu::data::AssetKind::VirtualRaster;
  summary.type = isRaster ? QStringLiteral( "raster" ) : QStringLiteral( "vector" );

  // CRS is reported as WKT from the probed structure (previously authid from
  // the QgsMapLayer); the Python side treats it as an opaque string.
  if ( const auto *raster = std::get_if<sicnu::data::RasterStructure>( &asset->structure() ) )
  {
    summary.crs = raster->crsWkt;
  }
  else if ( const auto *vector = std::get_if<sicnu::data::VectorStructure>( &asset->structure() ) )
  {
    if ( !vector->layers.isEmpty() )
    {
      summary.crs = vector->layers.first().crsWkt;
    }
  }
  return summary;
}

QgsMapLayer *AppInterfaceBridge::activeLayer() const
{
  return m_activeViewHost ? m_activeViewHost->activeLayer() : nullptr;
}

bool AppInterfaceBridge::openPath( const QString &path )
{
  if ( path.isEmpty() )
  {
    return false;
  }

  // Asset authority (headless-safe): register through the Data Manager and
  // auto-set the freshly added asset as the plugin-visible active one.
  if ( m_dataManager )
  {
    sicnu::data::SourceDescriptor source;
    source.canonicalSource = path;
    const sicnu::data::RegisterResult registered =
      m_dataManager->registerSource( sicnu::data::RegisterRequest{ std::move( source ) } );
    if ( registered.assetId.isNull() )
    {
      return false;
    }
    m_activeAssetId = registered.assetId;
  }
  else if ( !m_activeViewHost )
  {
    return false;
  }

  // Optional display enhancement: route through the view host when bound.
  // Registration via the view host dedups against the same SourceKey.
  if ( m_activeViewHost )
  {
    const auto displayed = m_activeViewHost->openPath( path );
    if ( !m_dataManager )
    {
      return static_cast<bool>( displayed );
    }
  }
  return true;
}

bool AppInterfaceBridge::setActiveAsset( const sicnu::data::AssetId &assetId )
{
  if ( !m_dataManager || assetId.isNull() || !m_dataManager->asset( assetId ) )
  {
    return false;
  }
  m_activeAssetId = assetId;
  return true;
}

sicnu::data::AssetId AppInterfaceBridge::activeAssetId() const
{
  return m_activeAssetId;
}

CanvasViewportSummary AppInterfaceBridge::getCanvasViewportSummary() const
{
  CanvasViewportSummary summary;
  if ( !m_activeViewHost || !m_activeViewHost->mapCanvas() )
  {
    return summary;
  }

  QgsRectangle extent = m_activeViewHost->mapCanvasExtent();
  summary.isValid = true;
  summary.xMin = extent.xMinimum();
  summary.yMin = extent.yMinimum();
  summary.xMax = extent.xMaximum();
  summary.yMax = extent.yMaximum();
  summary.scale = m_activeViewHost->mapCanvasScale();
  return summary;
}

bool AppInterfaceBridge::pushMessageBarAlert( const QString &title, const QString &text, int level )
{
  if ( !m_activeViewHost )
  {
    return false;
  }
  // Map integer levels onto Qgis::MessageLevel (Info/Warning/Critical/Success/…).
  Qgis::MessageLevel qLevel = Qgis::MessageLevel::Info;
  switch ( level )
  {
    case static_cast<int>( Qgis::MessageLevel::Warning ):
      qLevel = Qgis::MessageLevel::Warning;
      break;
    case static_cast<int>( Qgis::MessageLevel::Critical ):
      qLevel = Qgis::MessageLevel::Critical;
      break;
    case static_cast<int>( Qgis::MessageLevel::Success ):
      qLevel = Qgis::MessageLevel::Success;
      break;
    default:
      qLevel = Qgis::MessageLevel::Info;
      break;
  }
  m_activeViewHost->pushMessageBarAlert( title, text, qLevel );
  return true;
}

bool AppInterfaceBridge::dispatchIpcMessage( const QJsonObject &message, QJsonObject &response )
{
  if ( !message.contains( QStringLiteral( "method" ) ) )
    return false;

  const QString method = message[QStringLiteral( "method" )].toString();
  const QJsonObject params = message[QStringLiteral( "params" )].toObject();

  // The dispatch table is a compile-time-constant set of six capture-free
  // handlers that take the bridge as their first argument: build it ONCE
  // (thread-safe static initialization) instead of reconstructing the QHash,
  // its keys and six std::function objects on every IPC message (#1647).
  // One shared table serves every bridge instance; handlers stay pure
  // functions of (bridge, params).
  using HandlerFn = std::function<void( AppInterfaceBridge *, const QJsonObject &, QJsonObject & )>;
  static const QHash<QString, HandlerFn> handlers = {
    { QStringLiteral( "catalog.get_active_layer" ), []( AppInterfaceBridge *self, const QJsonObject &, QJsonObject &r ) {
        r = self->getActiveLayerSummary().toJsonObject();
      } },
    { QStringLiteral( "catalog.set_active_layer" ), []( AppInterfaceBridge *self, const QJsonObject &p, QJsonObject &r ) {
        const QString assetIdText = p[QStringLiteral( "asset_id" )].toString();
        const std::optional<sicnu::data::AssetId> assetId = sicnu::data::AssetId::fromString( assetIdText );
        const bool ok = assetId.has_value() && self->setActiveAsset( *assetId );
        r[QStringLiteral( "status" )] = ok ? QStringLiteral( "ok" ) : QStringLiteral( "unknown_asset" );
        r[QStringLiteral( "asset_id" )] = assetIdText;
      } },
    { QStringLiteral( "data.add_layer" ), []( AppInterfaceBridge *self, const QJsonObject &p, QJsonObject &r ) {
        const QString path = p[QStringLiteral( "path" )].toString();
        const bool ok = self->openPath( path );
        r[QStringLiteral( "status" )] = ok ? QStringLiteral( "added" ) : QStringLiteral( "failed" );
        r[QStringLiteral( "path" )] = path;
      } },
    { QStringLiteral( "canvas.get_state" ), []( AppInterfaceBridge *self, const QJsonObject &, QJsonObject &r ) {
        r = self->getCanvasViewportSummary().toJsonObject();
      } },
    { QStringLiteral( "ui.push_message_bar" ), []( AppInterfaceBridge *self, const QJsonObject &p, QJsonObject &r ) {
        const QString title = p[QStringLiteral( "title" )].toString();
        const QString text = p[QStringLiteral( "text" )].toString();
        int level = 0;
        const QJsonValue levelVal = p.value( QStringLiteral( "level" ) );
        if ( levelVal.isString() )
        {
          const QString levelStr = levelVal.toString().toLower();
          if ( levelStr == QStringLiteral( "warning" ) || levelStr == QStringLiteral( "warn" ) )
            level = static_cast<int>( Qgis::MessageLevel::Warning );
          else if ( levelStr == QStringLiteral( "critical" ) || levelStr == QStringLiteral( "error" ) )
            level = static_cast<int>( Qgis::MessageLevel::Critical );
          else if ( levelStr == QStringLiteral( "success" ) )
            level = static_cast<int>( Qgis::MessageLevel::Success );
          else
            level = static_cast<int>( Qgis::MessageLevel::Info );
        }
        else if ( levelVal.isDouble() )
        {
          level = levelVal.toInt();
        }
        const bool ok = self->pushMessageBarAlert( title, text, level );
        r[QStringLiteral( "status" )] = ok ? QStringLiteral( "pushed" ) : QStringLiteral( "failed" );
      } },
    { QStringLiteral( "processing.register_algorithm" ), []( AppInterfaceBridge *self, const QJsonObject &p, QJsonObject &r ) {
        const QString algoId = p[QStringLiteral( "id" )].toString();
        const QString name = p[QStringLiteral( "name" )].toString();
        const QString group = p[QStringLiteral( "group" )].toString();
        const QString desc = p[QStringLiteral( "description" )].toString();

        // Ownership gate: builtin adapters (rs:/gdal:/opencv:...) and other
        // plugins' ids are first-registration-wins. Without it a worker could
        // overwrite a shared registration and unload would delete it.
        if ( algoId.trimmed().isEmpty() )
        {
          r[QStringLiteral( "status" )] = QStringLiteral( "failed" );
          r[QStringLiteral( "error" )] = QStringLiteral( "id_required" );
          r[QStringLiteral( "id" )] = algoId;
          return;
        }
        if ( self->m_registeredAlgorithmIds.contains( algoId ) )
        {
          // Idempotent re-registration by the same bridge.
          r[QStringLiteral( "status" )] = QStringLiteral( "registered" );
          r[QStringLiteral( "id" )] = algoId;
          return;
        }
        const bool claimed = claimPythonAlgorithmId( algoId );
        if ( !claimed
             || sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
                  algoId.toStdString() ) )
        {
          if ( claimed )
            releasePythonAlgorithmId( algoId );
          r[QStringLiteral( "status" )] = QStringLiteral( "failed" );
          r[QStringLiteral( "error" )] = QStringLiteral( "id_taken" );
          r[QStringLiteral( "id" )] = algoId;
          return;
        }
        bool registered = false;
        if ( self->m_algoRegisterHandler )
        {
          registered = self->m_algoRegisterHandler( algoId, name, group, desc );
        }
        if ( registered )
          self->m_registeredAlgorithmIds.append( algoId );
        else
          releasePythonAlgorithmId( algoId );
        r[QStringLiteral( "status" )] = registered ? QStringLiteral( "registered" ) : QStringLiteral( "failed" );
        r[QStringLiteral( "id" )] = algoId;
      } }
  };

  const auto it = handlers.constFind( method );
  if ( it != handlers.constEnd() )
  {
    it.value()( this, params, response );
    return true;
  }

  return false;
}

} // namespace sicnu::python::isolated
