#include "qgis_display_manager.h"

#include <map>
#include <set>
#include <utility>

#include <QDebug>
#include <QPointer>
#include <QThread>
#include <QUrl>

#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgslayertreelayer.h>
#include <qgslayertreemapcanvasbridge.h>
#include <qgsmapcanvas.h>
#include <qgsmapoverviewcanvas.h>
#include <qgsmaplayer.h>
#include <qgsmaplayerstore.h>
#include <qgsmaplayerstyle.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include "auth_resolver.h"
#include "data/data_manager.h"
#include "remote_map_uri.h"

namespace sicnu::display {

// Pure, testable RemoteMap -> QGIS provider/URI mapping (declared in
// remote_map_uri.h). No QGIS, no auth — auth is applied by materializeLayer
// after the final provider URI has been built.
QString qgisRemoteMapProviderKey(const QString &serviceKey)
{
  if (serviceKey == QStringLiteral("xyz") ||
      serviceKey == QStringLiteral("tms") ||
      serviceKey == QStringLiteral("wmts"))
    return QStringLiteral("wms");
  return serviceKey;
}

// QgsWmsProvider only treats a URL as WMTS when it already contains a
// SERVICE=WMTS marker or the conventional capabilities path. Normalize bare
// WMTS endpoints before QGIS decides whether to append WMS GetCapabilities.
QString wmtsCapabilitiesUrl(const QString &canonicalSource)
{
  if (canonicalSource.contains(QStringLiteral("SERVICE=WMTS"),
                               Qt::CaseInsensitive) ||
      canonicalSource.contains(QStringLiteral("/WMTSCapabilities.xml"),
                               Qt::CaseInsensitive))
    return canonicalSource;

  const QString request = QStringLiteral("SERVICE=WMTS&REQUEST=GetCapabilities");
  if (!canonicalSource.contains(QChar('?')))
    return canonicalSource + QChar('?') + request;
  if (canonicalSource.endsWith(QChar('?')) || canonicalSource.endsWith(QChar('&')))
    return canonicalSource + request;
  return canonicalSource + QChar('&') + request;
}

QString buildRemoteMapUri( const QString &providerKey,
                           const QString &canonicalSource,
                           const QMap<QString, QString> &dataOptions )
{
  QStringList params;
  const auto addParam = [&params](const QString &key, const QString &value) {
    params << key + QChar('=') + QString::fromLatin1(QUrl::toPercentEncoding(value));
  };

  if (providerKey == QStringLiteral("wms") ||
      providerKey == QStringLiteral("wmts"))
  {
    if (providerKey == QStringLiteral("wmts"))
      addParam(QStringLiteral("type"), QStringLiteral("wmts"));

    // QGIS stores repeated URI keys as separate active layers/styles. A
    // comma-separated value is one layer name, not a list, so emit one key per
    // layer and a matching (default, empty) style when none was specified.
    const QString layers = dataOptions.value(QStringLiteral("layers"));
    const QString layer = dataOptions.value(QStringLiteral("layer"));
    QStringList layerNames = layers.split(QChar(','), Qt::SkipEmptyParts);
    if (layerNames.isEmpty() && !layer.isEmpty())
      layerNames.append(layer);
    for (const QString &layerName : layerNames)
      addParam(QStringLiteral("layers"), layerName);

    const QString styles = dataOptions.value(
      QStringLiteral("styles"), dataOptions.value(QStringLiteral("style")));
    QStringList styleNames = styles.split(QChar(','), Qt::SkipEmptyParts);
    if (styleNames.isEmpty())
      styleNames = QStringList(layerNames.size(), QString());
    for (const QString &styleName : styleNames)
      addParam(QStringLiteral("styles"), styleName);
    if (dataOptions.contains(QStringLiteral("crs")))
      addParam(QStringLiteral("crs"), dataOptions.value(QStringLiteral("crs")));
    if (dataOptions.contains(QStringLiteral("format")))
      addParam(QStringLiteral("format"), dataOptions.value(QStringLiteral("format")));
    if (dataOptions.contains(QStringLiteral("tileMatrixSet")))
      addParam(QStringLiteral("tileMatrixSet"),
               dataOptions.value(QStringLiteral("tileMatrixSet")));
    addParam(QStringLiteral("url"),
             providerKey == QStringLiteral("wmts")
               ? wmtsCapabilitiesUrl(canonicalSource)
               : canonicalSource);
    return params.join(QStringLiteral("&"));
  }

  if (providerKey == QStringLiteral("xyz") ||
      providerKey == QStringLiteral("tms"))
  {
    QString templateUrl = canonicalSource;
    if (providerKey == QStringLiteral("tms"))
      templateUrl.replace(QStringLiteral("{y}"), QStringLiteral("{-y}"));

    addParam(QStringLiteral("type"), QStringLiteral("xyz"));
    addParam(QStringLiteral("url"), templateUrl);
    if (dataOptions.contains(QStringLiteral("zMin")))
      addParam(QStringLiteral("zmin"), dataOptions.value(QStringLiteral("zMin")));
    if (dataOptions.contains(QStringLiteral("zMax")))
      addParam(QStringLiteral("zmax"), dataOptions.value(QStringLiteral("zMax")));
    return params.join(QStringLiteral("&"));
  }

  // Preserve the historical pass-through behavior for an unknown service key.
  QString uri = canonicalSource;
  const QString zMin = dataOptions.value(QStringLiteral("zMin"));
  const QString zMax = dataOptions.value(QStringLiteral("zMax"));
  if (!zMin.isEmpty() || !zMax.isEmpty())
  {
    const QChar separator = uri.contains(QChar('?')) ? QChar('&') : QChar('?');
    QStringList range;
    if (!zMin.isEmpty())
      range << QStringLiteral("zmin=") + zMin;
    if (!zMax.isEmpty())
      range << QStringLiteral("zmax=") + zMax;
    uri += separator + range.join(QStringLiteral("&"));
  }
  return uri;
}

namespace {

using data::Diagnostic;
using data::DiagnosticSeverity;

Diagnostic displayDiagnostic(const QString &code, const QString &message) {
  return Diagnostic{code, message, DiagnosticSeverity::Error};
}

void applyEditLeaseReadOnly(data::DataManager *dataManager,
                            const data::AssetId &assetId,
                            QgsMapLayer *layer) {
  if (!dataManager)
    return;
  if (auto *vectorLayer = qobject_cast<QgsVectorLayer *>(layer);
      vectorLayer && dataManager->hasActiveEditLease(assetId))
    vectorLayer->setReadOnly(true);
}

QString materializationSource(const data::AssetSnapshot &asset) {
  const data::SourceDescriptor &source = asset.source();
  if (source.subdataset.isEmpty())
    return source.canonicalSource;

  if (asset.kind() == data::AssetKind::Raster)
    return source.subdataset;

  return source.canonicalSource + QStringLiteral("|layername=") +
         source.subdataset;
}

std::unique_ptr<QgsMapLayer> materializeLayer(const data::AssetSnapshot &asset,
                                              const AddLayerOptions &options,
                                              const AuthResolver &authResolver,
                                              QVector<Diagnostic> &diagnostics) {
  const QString name =
      options.displayName.isEmpty() ? asset.displayName() : options.displayName;
  const QString source = materializationSource(asset);

  switch (asset.kind()) {
  case data::AssetKind::Raster:
  // A VirtualRaster resolves to a GDAL-readable managed .vrt scratch file, so
  // it materializes through the same raster path as an ordinary file raster.
  case data::AssetKind::VirtualRaster:
    return std::make_unique<QgsRasterLayer>(source, name,
                                            QStringLiteral("gdal"));
  case data::AssetKind::Vector:
    return std::make_unique<QgsVectorLayer>(source, name,
                                            QStringLiteral("ogr"));
  case data::AssetKind::RemoteMap: {
    // QGIS registers WMS/WMTS/XYZ/TMS raster layers through its single "wms"
    // provider. Build the final provider URI first, then apply auth so the
    // authcfg parameter remains a sibling of type/url/zmin/zmax. An auth
    // failure refuses materialization — never fall back to an unauthenticated
    // URI.
    const data::SourceDescriptor &remoteSource = asset.source();
    const QString providerKey = qgisRemoteMapProviderKey(remoteSource.providerKey);
    const QString serviceUri =
      buildRemoteMapUri(remoteSource.providerKey, remoteSource.canonicalSource,
                        remoteSource.dataOptions);
    const data::Result<QString> configured =
      authResolver.applyAuthConfig(remoteSource.authConfigId, providerKey, serviceUri);
    if (!configured)
    {
      diagnostics += configured.diagnostics();
      return nullptr;
    }
    return std::make_unique<QgsRasterLayer>(configured.value(), name, providerKey);
  }
  }
  return {};
}

} // namespace

DisplayViewId::DisplayViewId(QUuid value) : m_value(std::move(value)) {}

DisplayViewId DisplayViewId::generate() {
  return DisplayViewId(QUuid::createUuid());
}

bool DisplayViewId::isNull() const { return m_value.isNull(); }

QString DisplayViewId::toString() const {
  return m_value.toString(QUuid::WithoutBraces);
}

DisplayLayerId::DisplayLayerId(QUuid value) : m_value(std::move(value)) {}

DisplayLayerId DisplayLayerId::generate() {
  return DisplayLayerId(QUuid::createUuid());
}

std::optional<DisplayLayerId> DisplayLayerId::fromString(const QString &text) {
  const QUuid value(text);
  if (value.isNull())
    return std::nullopt;
  return DisplayLayerId(value);
}

std::optional<DisplayLayerId> DisplayLayerId::fromMapLayer(const QgsMapLayer *layer) {
  if (!layer)
    return std::nullopt;
  return fromString(layer->customProperty(QStringLiteral("sicnu/displayLayerId")).toString());
}

bool DisplayLayerId::isNull() const { return m_value.isNull(); }

QString DisplayLayerId::toString() const {
  return m_value.toString(QUuid::WithoutBraces);
}

DisplayViewSnapshot::DisplayViewSnapshot(DisplayViewId id,
                                         QVector<DisplayLayerId> layerIds)
    : m_id(std::move(id)), m_layerIds(std::move(layerIds)) {}

const DisplayViewId &DisplayViewSnapshot::id() const { return m_id; }

const QVector<DisplayLayerId> &DisplayViewSnapshot::layerIds() const {
  return m_layerIds;
}

DisplayLayerSnapshot::DisplayLayerSnapshot(DisplayLayerId id,
                                           DisplayViewId viewId,
                                           data::AssetId assetId,
                                           QString qgisLayerId)
    : m_id(std::move(id)), m_viewId(std::move(viewId)),
      m_assetId(std::move(assetId)), m_qgisLayerId(std::move(qgisLayerId)) {}

const DisplayLayerId &DisplayLayerSnapshot::id() const { return m_id; }

const DisplayViewId &DisplayLayerSnapshot::viewId() const { return m_viewId; }

const data::AssetId &DisplayLayerSnapshot::assetId() const { return m_assetId; }

const QString &DisplayLayerSnapshot::qgisLayerId() const {
  return m_qgisLayerId;
}

struct QgisDisplayManager::Impl {
  struct ViewRecord {
    DisplayViewId id;
    QPointer<QgsMapCanvas> canvas;
    QPointer<QgsLayerTree> layerTree;
    QPointer<QgsMapLayerStore> layerStore;
    QPointer<QgsLayerTreeMapCanvasBridge> bridge;
    QVector<DisplayLayerId> layerIds;
    int batchUpdateDepth = 0;
    bool batchPendingSync = false;
    quint64 canvasLayerSyncCount = 0;

    ~ViewRecord() {
      if (bridge) {
        delete bridge.data();
      }
    }
  };

  static void syncViewCanvasLayers(ViewRecord *viewRecord) {
    if (!viewRecord)
      return;
    if (viewRecord->batchUpdateDepth > 0) {
      viewRecord->batchPendingSync = true;
      return;
    }
    if (viewRecord->bridge && !viewRecord->canvas.isNull()) {
      ++viewRecord->canvasLayerSyncCount;
      viewRecord->bridge->setCanvasLayers();
    }
  }

  /// #779: block until any in-flight canvas render has fully wound down so
  /// the caller can destroy layers without the render threads touching them.
  /// The overview canvas renders the SAME layer instances (main view) and is
  /// settled as well when registered via setOverviewCanvas (review L P1).
  /// No-op when the canvases are idle (or already gone).
  static void settleRendering(ViewRecord *viewRecord) {
    if (viewRecord && viewRecord->canvas)
      viewRecord->canvas->stopRenderingAndSettle();
  }
  static void settleRenderingIncludingOverview(
      ViewRecord *viewRecord, const QPointer<QObject> &overview) {
    settleRendering(viewRecord);
    if (overview)
      qobject_cast<QgsMapOverviewCanvas *>(overview.data())
          ->stopRenderingAndSettle();
  }

  struct LayerRecord {
    DisplayLayerSnapshot snapshot;
    QPointer<QgsMapLayer> mapLayer;
    data::AssetLease lease;
  };

  QPointer<data::DataManager> dataManager;
  /// The auth resolver. Owned (a QgisAuthResolver default) when no resolver is
  /// injected; non-owning when the caller injects one (tests).
  std::unique_ptr<AuthResolver> ownedAuthResolver;
  AuthResolver *authResolver = nullptr;
  std::map<QString, std::unique_ptr<ViewRecord>> views;
  /// Live view ids in creation order (the map is keyed by id string and so
  /// iterates in UUID-string order, not creation order). Pushed on create,
  /// erased on remove.
  QVector<DisplayViewId> viewOrder;
  std::map<QString, std::unique_ptr<LayerRecord>> layers;
  /// Relocations deferred because the layer was mid-edit-session with
  /// buffered edits (R16-D T07 WP-1): retried on the next assetChanged for
  /// the asset, dropped when the layer is removed.
  std::set<QString> pendingRelocations;
  DisplayViewId activeViewId;
  bool autoDisplayOnAssetAdded = false;

  ViewRecord *findView(DisplayViewId id) {
    const auto it = views.find(id.toString());
    return it == views.end() ? nullptr : it->second.get();
  }

  const ViewRecord *findView(DisplayViewId id) const {
    const auto it = views.find(id.toString());
    return it == views.end() ? nullptr : it->second.get();
  }

  LayerRecord *findLayer(DisplayLayerId id) {
    const auto it = layers.find(id.toString());
    return it == layers.end() ? nullptr : it->second.get();
  }

  const LayerRecord *findLayer(DisplayLayerId id) const {
    const auto it = layers.find(id.toString());
    return it == layers.end() ? nullptr : it->second.get();
  }
};

QgisDisplayManager::QgisDisplayManager(data::DataManager *dataManager,
                                       QObject *parent)
    : QgisDisplayManager(dataManager, nullptr, parent) {}

QgisDisplayManager::QgisDisplayManager(data::DataManager *dataManager,
                                       AuthResolver *authResolver,
                                       QObject *parent)
    : QObject(parent), m_impl(std::make_unique<Impl>()) {
  m_impl->dataManager = dataManager;
  // Default to the production QgisAuthManager-backed resolver when none is
  // injected (keeps the existing two-arg constructor backward-compatible).
  if (authResolver != nullptr) {
    m_impl->authResolver = authResolver;
  } else {
    m_impl->ownedAuthResolver = std::make_unique<QgisAuthResolver>();
    m_impl->authResolver = m_impl->ownedAuthResolver.get();
  }
  if (dataManager) {
    connect(dataManager, &data::DataManager::assetAdded, this,
            [this](data::AssetId assetId) {
              if (!m_impl->autoDisplayOnAssetAdded)
                return;
              QMetaObject::invokeMethod(this, [this, assetId]() {
                if (m_impl->activeViewId.isNull()) {
                  qWarning() << "Auto-display skipped: no active display view for asset"
                             << assetId.toString();
                  emit autoDisplayFailed(
                      assetId.toString(),
                      QStringLiteral("No active display view"));
                  return;
                }
                const data::Result<DisplayLayerId> added =
                    addLayer(m_impl->activeViewId, assetId);
                if (!added) {
                  const QString message = added.diagnostics().isEmpty()
                      ? QStringLiteral("addLayer failed without details")
                      : added.diagnostics().first().message;
                  qWarning() << "Auto-display failed for asset"
                             << assetId.toString() << ":" << message;
                  emit autoDisplayFailed(assetId.toString(), message);
                }
              }, Qt::QueuedConnection);
            });
    connect(dataManager, &data::DataManager::assetAboutToUnload, this,
            [this](data::AssetId assetId) {
              QVector<DisplayLayerId> affected;
              for (const auto &[key, record] : m_impl->layers) {
                (void)key;
                if (record->snapshot.assetId() == assetId)
                  affected.append(record->snapshot.id());
              }
              for (const DisplayLayerId layerId : affected)
                (void)removeLayer(layerId);
            });
    connect(dataManager, &data::DataManager::assetChanged, this,
            [this](data::AssetId assetId) {
              // A relocation or reload changed the asset's source. Recreate the
              // QGIS layer for every Display Layer that presents it, keeping each
              // Display Layer's identity and presentation state.
              QVector<DisplayLayerId> affected;
              for (const auto &[key, record] : m_impl->layers) {
                (void)key;
                if (record->snapshot.assetId() == assetId)
                  affected.append(record->snapshot.id());
              }
              for (const DisplayLayerId layerId : affected)
                (void)relocateLayer(layerId);
            });
  }
}

QgisDisplayManager::~QgisDisplayManager() {
  QVector<DisplayLayerId> layerIds;
  layerIds.reserve(static_cast<qsizetype>(m_impl->layers.size()));
  for (const auto &[key, record] : m_impl->layers) {
    (void)key;
    layerIds.append(record->snapshot.id());
  }
  for (const DisplayLayerId layerId : layerIds)
    (void)removeLayer(layerId);
}

void QgisDisplayManager::setActiveViewId(DisplayViewId viewId) {
  if (!(m_impl->activeViewId == viewId)) {
    m_impl->activeViewId = viewId;
    emit activeViewChanged(viewId);
  }
}

DisplayViewId QgisDisplayManager::activeViewId() const {
  return m_impl->activeViewId;
}

void QgisDisplayManager::setAutoDisplayOnAssetAdded(bool enabled) {
  m_impl->autoDisplayOnAssetAdded = enabled;
}

bool QgisDisplayManager::autoDisplayOnAssetAdded() const {
  return m_impl->autoDisplayOnAssetAdded;
}

data::Result<DisplayViewId>
QgisDisplayManager::createView(const DisplayViewSpec &spec) {
  if (QThread::currentThread() != thread()) {
    return data::Result<DisplayViewId>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }
  if (!spec.canvas || !spec.layerTree || !spec.layerStore) {
    return data::Result<DisplayViewId>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral(
            "A display view requires a canvas, layer tree, and layer store")));
  }

  const DisplayViewId id = DisplayViewId::generate();
  auto record = std::make_unique<Impl::ViewRecord>();
  record->id = id;
  record->canvas = spec.canvas;
  record->layerTree = spec.layerTree;
  record->layerStore = spec.layerStore;
  record->bridge =
      new QgsLayerTreeMapCanvasBridge(spec.layerTree, spec.canvas, this);
  record->bridge->setAutoSetupOnFirstLayer(false);
  m_impl->views.emplace(id.toString(), std::move(record));
  m_impl->viewOrder.append(id);

  if (m_impl->activeViewId.isNull()) {
    setActiveViewId(id);
  }

  emit viewAdded(id);
  return data::Result<DisplayViewId>::success(id);
}

data::Result<DisplayLayerId>
QgisDisplayManager::addLayer(DisplayViewId viewId, data::AssetId assetId,
                             const AddLayerOptions &options) {
  if (QThread::currentThread() != thread()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  if (!viewRecord) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral("No registered display view matches the requested id")));
  }
  if (viewRecord->canvas.isNull() || viewRecord->layerTree.isNull() ||
      viewRecord->layerStore.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.view_unavailable"),
        QStringLiteral(
            "The display view's QGIS objects are no longer available")));
  }
  if (m_impl->dataManager.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.data_manager_unavailable"),
        QStringLiteral("The Data Manager is no longer available")));
  }

  const std::optional<data::AssetSnapshot> asset =
      m_impl->dataManager->asset(assetId);
  if (!asset) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_found"),
        QStringLiteral("No registered Data Asset matches the requested id")));
  }

  // #674: three independent auto-load paths (TaskCenter signal, dialog
  // accept, job panel, plus the assetAdded auto-display) could each add the
  // same result — all as unnamed layers. Dedupe at the seam by
  // (view, asset, displayName): unnamed re-adds collapse to the existing
  // layer, while DISTINCT names are deliberate parallel views of one asset
  // (comparison) and an active Edit Lease makes a re-add the read-only
  // shadow layer of the editing session — neither dedupes.
  if (!options.allowDuplicate
      && !m_impl->dataManager->hasActiveEditLease(assetId)) {
    // The layer's effective name is the explicit display name, or the asset's
    // name when the add was unnamed (the auto-load paths never name layers).
    const QString effectiveName = options.displayName.isEmpty()
                                      ? asset->displayName()
                                      : options.displayName;
    for (const auto &[id, record] : m_impl->layers) {
      if (record && record->mapLayer && record->snapshot.viewId() == viewId
          && record->snapshot.assetId() == assetId
          && record->mapLayer->name() == effectiveName) {
        // Never dedupe onto a stale read-only shadow: layers created while an
        // Edit Lease was active stay read-only after the session ends, and a
        // fresh writable add must not inherit that state.
        const auto *asVector = qobject_cast<const QgsVectorLayer *>(
            record->mapLayer.data());
        if (asVector && asVector->readOnly())
          continue;
        return data::Result<DisplayLayerId>::success(record->snapshot.id());
      }
    }
  }
  if (asset->state() != data::AssetState::Ready) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_ready"),
        QStringLiteral("The Data Asset is not ready for display")));
  }
  if (!asset->capabilities().testFlag(data::AssetCapability::Renderable)) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_renderable"),
        QStringLiteral("The Data Asset does not declare display capability")));
  }

  // Materialization (esp. a remote map's auth injection) may surface warnings
  // to fold into the materialization-failure diagnostic.
  QVector<Diagnostic> diagnostics;
  std::unique_ptr<QgsMapLayer> qgisLayer =
      materializeLayer(*asset, options, *m_impl->authResolver, diagnostics);
  if (!qgisLayer || !qgisLayer->isValid()) {
    if ( diagnostics.isEmpty() )
      diagnostics.append( displayDiagnostic(
          QStringLiteral("display.materialization_failed"),
          QStringLiteral("QGIS could not create a valid layer for the Data Asset")) );
    return data::Result<DisplayLayerId>::failure( diagnostics );
  }

  data::Result<data::AssetLease> acquired = m_impl->dataManager->acquire(
      data::AssetRef{asset->id(), asset->revision()},
      data::AssetUse{data::LeaseKind::View,
                     QStringLiteral("QGIS display layer in view %1")
                         .arg(viewId.toString())});
  if (!acquired)
    return data::Result<DisplayLayerId>::failure(acquired.diagnostics());

  const DisplayLayerId layerId = DisplayLayerId::generate();
  qgisLayer->setCustomProperty(QStringLiteral("sicnu/assetId"),
                               assetId.toString());
  qgisLayer->setCustomProperty(QStringLiteral("sicnu/displayLayerId"),
                               layerId.toString());
  qgisLayer->setCustomProperty(QStringLiteral("sicnu/displayViewId"),
                               viewId.toString());

  QgsMapLayer *storedLayer =
      viewRecord->layerStore->addMapLayer(qgisLayer.get());
  if (!storedLayer) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.store_rejected_layer"),
        QStringLiteral(
            "The display view's layer store rejected the QGIS layer")));
  }
  qgisLayer.release();

  // A Vector Asset being edited in another view is read-only here: only the
  // Edit Lease owner may modify features. The owning layer is the one that
  // acquired the Edit Lease; every other Display Layer of the same asset stays
  // read-only until the edit session commits or rolls back.
  if (auto *vectorLayer = qobject_cast<QgsVectorLayer *>(storedLayer)) {
    if (m_impl->dataManager->hasActiveEditLease(assetId))
      vectorLayer->setReadOnly(true);
  }

  if (options.insertOnTop)
    viewRecord->layerTree->insertLayer(0, storedLayer);
  else
    viewRecord->layerTree->addLayer(storedLayer);
  Impl::syncViewCanvasLayers(viewRecord);

  auto layerRecord = std::make_unique<Impl::LayerRecord>(Impl::LayerRecord{
      DisplayLayerSnapshot{layerId, viewId, assetId, storedLayer->id()},
      storedLayer, acquired.take()});
  m_impl->layers.emplace(layerId.toString(), std::move(layerRecord));
  if (options.insertOnTop)
    viewRecord->layerIds.prepend(layerId);
  else
    viewRecord->layerIds.append(layerId);

  return data::Result<DisplayLayerId>::success(layerId);
}

data::Result<DisplayLayerId>
QgisDisplayManager::cloneLayer(DisplayLayerId sourceLayerId,
                               DisplayViewId targetViewId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  const Impl::LayerRecord *sourceRecord = m_impl->findLayer(sourceLayerId);
  if (!sourceRecord || sourceRecord->mapLayer.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.layer_not_found"),
        QStringLiteral("No live Display Layer matches the requested id")));
  }

  Impl::ViewRecord *targetView = m_impl->findView(targetViewId);
  if (!targetView) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral(
            "No registered target Display View matches the requested id")));
  }
  if (targetView->canvas.isNull() || targetView->layerTree.isNull() ||
      targetView->layerStore.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.view_unavailable"),
        QStringLiteral("The target Display View is no longer available")));
  }
  if (m_impl->dataManager.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.data_manager_unavailable"),
        QStringLiteral("The Data Manager is no longer available")));
  }

  const std::optional<data::AssetSnapshot> asset =
      m_impl->dataManager->asset(sourceRecord->snapshot.assetId());
  if (!asset || asset->state() != data::AssetState::Ready) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_ready"),
        QStringLiteral(
            "The source Display Layer's Data Asset is unavailable")));
  }

  std::unique_ptr<QgsMapLayer> clonedLayer(sourceRecord->mapLayer->clone());
  if (!clonedLayer || !clonedLayer->isValid()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.clone_failed"),
        QStringLiteral("QGIS could not clone the source presentation")));
  }

  data::Result<data::AssetLease> acquired = m_impl->dataManager->acquire(
      data::AssetRef{asset->id(), asset->revision()},
      data::AssetUse{data::LeaseKind::View,
                     QStringLiteral("Cloned QGIS display layer in view %1")
                         .arg(targetViewId.toString())});
  if (!acquired)
    return data::Result<DisplayLayerId>::failure(acquired.diagnostics());

  const DisplayLayerId clonedId = DisplayLayerId::generate();
  clonedLayer->setCustomProperty(QStringLiteral("sicnu/assetId"),
                                 asset->id().toString());
  clonedLayer->setCustomProperty(QStringLiteral("sicnu/displayLayerId"),
                                 clonedId.toString());
  clonedLayer->setCustomProperty(QStringLiteral("sicnu/displayViewId"),
                                 targetViewId.toString());

  QgsMapLayer *storedLayer =
      targetView->layerStore->addMapLayer(clonedLayer.get());
  if (!storedLayer) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.store_rejected_layer"),
        QStringLiteral(
            "The target layer store rejected the cloned QGIS layer")));
  }
  clonedLayer.release();
  applyEditLeaseReadOnly(m_impl->dataManager, asset->id(), storedLayer);

  targetView->layerTree->insertLayer(0, storedLayer);
  Impl::syncViewCanvasLayers(targetView);

  auto record = std::make_unique<Impl::LayerRecord>(
      Impl::LayerRecord{DisplayLayerSnapshot{clonedId, targetViewId,
                                             asset->id(), storedLayer->id()},
                        storedLayer, acquired.take()});
  m_impl->layers.emplace(clonedId.toString(), std::move(record));
  targetView->layerIds.prepend(clonedId);
  return data::Result<DisplayLayerId>::success(clonedId);
}

data::Result<DisplayLayerId>
QgisDisplayManager::adoptLayer(DisplayViewId viewId, data::AssetId assetId,
                               QgsMapLayer *mapLayer,
                               const AdoptLayerOptions &options) {
  if (QThread::currentThread() != thread()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  if (!viewRecord || viewRecord->canvas.isNull() ||
      viewRecord->layerTree.isNull() || viewRecord->layerStore.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.view_unavailable"),
        QStringLiteral("The target Display View is unavailable")));
  }
  if (m_impl->dataManager.isNull()) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.data_manager_unavailable"),
        QStringLiteral("The Data Manager is no longer available")));
  }

  const std::optional<data::AssetSnapshot> asset =
      m_impl->dataManager->asset(assetId);
  if (!asset) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_found"),
        QStringLiteral("No registered Data Asset matches the requested id")));
  }

  // A Ready asset requires a live QGIS layer. A Missing asset is still adopted
  // so its Display Layer record survives project load; the layer QGIS produced
  // for the absent source may be invalid, and relocateLayer() rebuilds it once
  // the source is recovered.
  const bool assetAvailable = asset->state() == data::AssetState::Ready &&
      asset->capabilities().testFlag(data::AssetCapability::Renderable);
  const bool layerBelongsToView =
      mapLayer && viewRecord->layerStore->mapLayer(mapLayer->id()) == mapLayer;
  if (assetAvailable && (!mapLayer || !mapLayer->isValid() || !layerBelongsToView)) {
    return data::Result<DisplayLayerId>::failure(
        displayDiagnostic(QStringLiteral("display.layer_not_adoptable"),
                          QStringLiteral("The QGIS layer is invalid or does "
                                         "not belong to the target view")));
  }
  if (!assetAvailable && !layerBelongsToView) {
    return data::Result<DisplayLayerId>::failure(
        displayDiagnostic(QStringLiteral("display.layer_not_adoptable"),
                          QStringLiteral("The QGIS layer does not belong to "
                                         "the target view")));
  }

  for (const auto &[key, record] : m_impl->layers) {
    (void)key;
    if (record->mapLayer == mapLayer)
      return data::Result<DisplayLayerId>::success(record->snapshot.id());
  }

  const DisplayLayerId layerId =
      options.displayLayerId.value_or(DisplayLayerId::generate());
  if (m_impl->findLayer(layerId)) {
    return data::Result<DisplayLayerId>::failure(displayDiagnostic(
        QStringLiteral("display.layer_id_conflict"),
        QStringLiteral("The persisted Display Layer ID is already in use")));
  }

  data::Result<data::AssetLease> acquired = m_impl->dataManager->acquire(
      data::AssetRef{asset->id(), asset->revision()},
      data::AssetUse{data::LeaseKind::View,
                     QStringLiteral("Adopted QGIS display layer in view %1")
                         .arg(viewId.toString())});
  if (!acquired)
    return data::Result<DisplayLayerId>::failure(acquired.diagnostics());

  mapLayer->setCustomProperty(QStringLiteral("sicnu/assetId"),
                              assetId.toString());
  mapLayer->setCustomProperty(QStringLiteral("sicnu/displayLayerId"),
                              layerId.toString());
  mapLayer->setCustomProperty(QStringLiteral("sicnu/displayViewId"),
                              viewId.toString());
  applyEditLeaseReadOnly(m_impl->dataManager, assetId, mapLayer);

  auto record = std::make_unique<Impl::LayerRecord>(Impl::LayerRecord{
      DisplayLayerSnapshot{layerId, viewId, assetId, mapLayer->id()}, mapLayer,
      acquired.take()});
  m_impl->layers.emplace(layerId.toString(), std::move(record));
  viewRecord->layerIds.append(layerId);
  Impl::syncViewCanvasLayers(viewRecord);
  return data::Result<DisplayLayerId>::success(layerId);
}

data::Result<void> QgisDisplayManager::relocateLayer(DisplayLayerId layerId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  const auto layerIt = m_impl->layers.find(layerId.toString());
  if (layerIt == m_impl->layers.end()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.layer_not_found"),
        QStringLiteral("No Display Layer matches the requested id")));
  }

  Impl::LayerRecord *layerRecord = layerIt->second.get();
  Impl::ViewRecord *viewRecord = m_impl->findView(layerRecord->snapshot.viewId());
  if (!viewRecord || viewRecord->layerTree.isNull() ||
      viewRecord->layerStore.isNull()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.view_unavailable"),
        QStringLiteral("The display view's QGIS objects are no longer available")));
  }
  if (m_impl->dataManager.isNull()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.data_manager_unavailable"),
        QStringLiteral("The Data Manager is no longer available")));
  }

  const std::optional<data::AssetSnapshot> asset =
      m_impl->dataManager->asset(layerRecord->snapshot.assetId());
  if (!asset) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.asset_not_found"),
        QStringLiteral("No registered Data Asset matches the layer's asset id")));
  }

  // A still-missing asset keeps its Display Layer identity without materializing
  // a replacement; there is no source to open yet.
  if (asset->state() != data::AssetState::Ready)
    return data::Result<void>::success();

  // A layer mid-edit-session holds buffered (unsaved) edits in its edit
  // buffer: swapping it out would silently destroy them, and any live edit
  // session points at the old pointer (use-after-free once the window holds
  // the Edit Lease). Defer the swap: the next assetChanged for this asset
  // retries, and session end (no longer editable) lets it proceed.
  if (!layerRecord->mapLayer.isNull() && layerRecord->mapLayer->isEditable()) {
    m_impl->pendingRelocations.insert(layerId.toString());
    qWarning() << "display: relocation of layer"
               << layerRecord->snapshot.qgisLayerId()
               << "deferred (edit session active; retried when the session ends)";
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.relocate_deferred_editing"),
        QStringLiteral("Relocation deferred: the layer is in an edit session "
                       "with buffered edits; it will relocate when the "
                       "session ends")));
  }
  // A deferred marker is cleared only at the success return below — a
  // mid-flight failure keeps it so the next assetChanged (or lease release)
  // retries instead of silently dropping the swap (review R16-D R2 P3).

  // Capture the authoritative runtime presentation state before replacing the
  // layer, so the relocated layer keeps its renderer.
  QgsMapLayerStyle presentation;
  if (!layerRecord->mapLayer.isNull())
    presentation.readFromLayer(layerRecord->mapLayer);

  // Remember the tree position so the replacement lands in the same slot.
  const QString oldQgisLayerId = layerRecord->snapshot.qgisLayerId();
  int treeIndex = -1;
  QgsLayerTreeGroup *parentGroup = nullptr;
  if (QgsLayerTreeLayer *oldNode = viewRecord->layerTree->findLayer(oldQgisLayerId)) {
    parentGroup = qobject_cast<QgsLayerTreeGroup *>(oldNode->parent());
    if (parentGroup)
      treeIndex = parentGroup->children().indexOf(oldNode);
  }

  QVector<Diagnostic> diagnostics;
  AddLayerOptions relocationOptions;
  if (!layerRecord->mapLayer.isNull())
    relocationOptions.displayName = layerRecord->mapLayer->name();
  std::unique_ptr<QgsMapLayer> replacementLayer =
      materializeLayer(*asset, relocationOptions, *m_impl->authResolver, diagnostics);
  if (!replacementLayer || !replacementLayer->isValid()) {
    if ( diagnostics.isEmpty() )
      diagnostics.append( displayDiagnostic(
          QStringLiteral("display.materialization_failed"),
          QStringLiteral("QGIS could not create a replacement layer for the "
                         "relocated asset")) );
    return data::Result<void>::failure( diagnostics );
  }

  // Restore the captured presentation state onto the new layer.
  presentation.writeToLayer(replacementLayer.get());

  // Acquire a lease pinned to the asset's new revision.
  data::Result<data::AssetLease> acquired = m_impl->dataManager->acquire(
      data::AssetRef{asset->id(), asset->revision()},
      data::AssetUse{data::LeaseKind::View,
                     QStringLiteral("Relocated QGIS display layer in view %1")
                         .arg(layerRecord->snapshot.viewId().toString())});
  if (!acquired)
    return data::Result<void>::failure(acquired.diagnostics());

  const DisplayLayerId keptId = layerRecord->snapshot.id();
  replacementLayer->setCustomProperty(QStringLiteral("sicnu/assetId"),
                                      asset->id().toString());
  replacementLayer->setCustomProperty(QStringLiteral("sicnu/displayLayerId"),
                                      keptId.toString());
  replacementLayer->setCustomProperty(QStringLiteral("sicnu/displayViewId"),
                                      layerRecord->snapshot.viewId().toString());

  QgsMapLayer *storedLayer =
      viewRecord->layerStore->addMapLayer(replacementLayer.get());
  if (!storedLayer) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.store_rejected_layer"),
        QStringLiteral("The layer store rejected the replacement QGIS layer")));
  }
  replacementLayer.release();
  applyEditLeaseReadOnly(m_impl->dataManager, asset->id(), storedLayer);

  // Replace the tree node in place, preserving the original position.
  if (parentGroup && treeIndex >= 0) {
    parentGroup->insertLayer(treeIndex, storedLayer);
  } else {
    viewRecord->layerTree->addLayer(storedLayer);
  }
  if (QgsLayerTreeLayer *oldNode = viewRecord->layerTree->findLayer(oldQgisLayerId)) {
    if (QgsLayerTreeGroup *parent = qobject_cast<QgsLayerTreeGroup *>(oldNode->parent()))
      parent->removeChildNode(oldNode);
  }

  // Stop background rendering before removing the stale layer
  if (viewRecord->canvas)
    viewRecord->canvas->stopRendering();

  // Remove the stale layer from the store after the replacement is registered.
  // #779: the store removal destroys the old layer — settle an in-flight
  // render first so its threads cannot dereference the doomed layer.
  if (viewRecord->layerStore->mapLayer(oldQgisLayerId)) {
    m_impl->settleRenderingIncludingOverview(viewRecord, m_overviewCanvas);
    viewRecord->layerStore->removeMapLayer(oldQgisLayerId);
  }
  Impl::syncViewCanvasLayers(viewRecord);

  // Update the record: same DisplayLayerId and asset, new QGIS layer and lease.
  // The old lease is released by reassigning the move-only AssetLease.
  layerRecord->snapshot = DisplayLayerSnapshot{
      keptId, layerRecord->snapshot.viewId(), asset->id(), storedLayer->id()};
  layerRecord->mapLayer = storedLayer;
  layerRecord->lease = acquired.take();

  m_impl->pendingRelocations.erase(layerId.toString());
  return data::Result<void>::success();
}

void QgisDisplayManager::retryPendingRelocations(data::AssetId assetId) {
  if (QThread::currentThread() != thread())
    return;
  if (m_impl->pendingRelocations.empty())
    return;
  QVector<DisplayLayerId> pending;
  for (const QString &key : m_impl->pendingRelocations) {
    const auto it = m_impl->layers.find(key);
    if (it == m_impl->layers.end())
      continue;
    if (it->second->snapshot.assetId() == assetId)
      pending.append(it->second->snapshot.id());
  }
  for (const DisplayLayerId layerId : pending)
    (void)relocateLayer(layerId);
}

data::Result<void> QgisDisplayManager::removeLayer(DisplayLayerId layerId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  const auto layerIt = m_impl->layers.find(layerId.toString());
  if (layerIt == m_impl->layers.end()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.layer_not_found"),
        QStringLiteral("No Display Layer matches the requested id")));
  }

  Impl::LayerRecord *layerRecord = layerIt->second.get();
  Impl::ViewRecord *viewRecord =
      m_impl->findView(layerRecord->snapshot.viewId());
  const QString qgisLayerId = layerRecord->snapshot.qgisLayerId();

  if (viewRecord) {
    // #779: removing the layer from the store destroys it. If a canvas render
    // is in flight, its background threads still hold the layer pointer —
    // settle the rendering first or the render thread dereferences freed
    // memory. The overview canvas renders the same instances and is settled
    // too (review L P1).
    m_impl->settleRenderingIncludingOverview(viewRecord, m_overviewCanvas);

    viewRecord->layerIds.removeAll(layerId);
    if (viewRecord->layerTree) {
      if (QgsLayerTreeLayer *node =
              viewRecord->layerTree->findLayer(qgisLayerId)) {
        if (QgsLayerTreeGroup *parent =
                qobject_cast<QgsLayerTreeGroup *>(node->parent())) {
          parent->removeChildNode(node);
        }
      }
    }

    if (viewRecord->canvas)
      viewRecord->canvas->stopRendering();

    if (viewRecord->layerStore &&
        viewRecord->layerStore->mapLayer(qgisLayerId)) {
      viewRecord->layerStore->removeMapLayer(qgisLayerId);
    }
    Impl::syncViewCanvasLayers(viewRecord);
  }

  m_impl->layers.erase(layerIt);
  m_impl->pendingRelocations.erase(layerId.toString());
  return data::Result<void>::success();
}

QVector<DisplayViewId> QgisDisplayManager::listViews() const {
  return m_impl->viewOrder;
}

data::Result<void> QgisDisplayManager::removeView(DisplayViewId viewId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }

  const auto viewIt = m_impl->views.find(viewId.toString());
  if (viewIt == m_impl->views.end()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral("No registered display view matches the requested id")));
  }

  // Announce impending removal while the canvas/tree/store are still valid, so
  // observers can detach widgets.
  emit viewAboutToBeRemoved(viewId);

  // Drop every Display Layer in this view via the established removeLayer path
  // (removes from the view's tree/store; erasing the LayerRecord releases each
  // lease via ~AssetLease). Wrap in ScopedBatchUpdate so we don't trigger N redundant syncs.
  {
    ScopedBatchUpdate batch(this, viewId);
    const QVector<DisplayLayerId> layersInView = viewIt->second->layerIds;
    for (const DisplayLayerId layerId : layersInView)
      (void)removeLayer(layerId);
    // Avoid redundant setCanvasLayers flush immediately before view erasing
    viewIt->second->batchPendingSync = false;
  }

  if (viewIt->second->bridge) {
    delete viewIt->second->bridge.data();
    viewIt->second->bridge = nullptr;
  }

  m_impl->views.erase(viewIt);
  m_impl->viewOrder.removeAll(viewId);
  emit viewRemoved(viewId);
  return data::Result<void>::success();
}

std::optional<DisplayViewSnapshot>
QgisDisplayManager::view(DisplayViewId viewId) const {
  const Impl::ViewRecord *record = m_impl->findView(viewId);
  if (!record)
    return std::nullopt;
  return DisplayViewSnapshot{record->id, record->layerIds};
}

std::optional<DisplayLayerSnapshot>
QgisDisplayManager::layer(DisplayLayerId layerId) const {
  const Impl::LayerRecord *record = m_impl->findLayer(layerId);
  if (!record)
    return std::nullopt;
  return record->snapshot;
}

QgsMapLayer *QgisDisplayManager::mapLayer(DisplayLayerId layerId) const {
  const Impl::LayerRecord *record = m_impl->findLayer(layerId);
  return record ? record->mapLayer.data() : nullptr;
}

void QgisDisplayManager::setOverviewCanvas(QgsMapOverviewCanvas *overview) {
  m_overviewCanvas = overview;
}

QgsLayerTree *QgisDisplayManager::viewLayerTree(DisplayViewId viewId) const {
  const Impl::ViewRecord *record = m_impl->findView(viewId);
  return record ? record->layerTree.data() : nullptr;
}

data::Result<void> QgisDisplayManager::setLayerVisible(DisplayLayerId layerId, bool visible) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }
  const Impl::LayerRecord *layerRecord = m_impl->findLayer(layerId);
  if (!layerRecord) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_layer"),
        QStringLiteral("No registered display layer matches the requested id")));
  }
  const Impl::ViewRecord *viewRecord = m_impl->findView(layerRecord->snapshot.viewId());
  if (!viewRecord || !viewRecord->layerTree || !layerRecord->mapLayer) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral("View or layer tree unavailable")));
  }
  QgsLayerTreeLayer *node = viewRecord->layerTree->findLayer(layerRecord->mapLayer->id());
  if (!node) {
    // R16-D T07 WP-5: a missing tree node means the request was dropped —
    // reporting success would let linked-visibility controllers propagate a
    // state that was never applied.
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.layer_tree_node_missing"),
        QStringLiteral("The layer's tree node is not in the view's layer "
                       "tree; the visibility request was not applied")));
  }
  node->setItemVisibilityChecked(visible);
  return data::Result<void>::success();
}

bool QgisDisplayManager::isLayerVisible(DisplayLayerId layerId) const {
  const Impl::LayerRecord *layerRecord = m_impl->findLayer(layerId);
  if (!layerRecord) return false;
  const Impl::ViewRecord *viewRecord = m_impl->findView(layerRecord->snapshot.viewId());
  if (!viewRecord || !viewRecord->layerTree || !layerRecord->mapLayer) return false;
  QgsLayerTreeLayer *node = viewRecord->layerTree->findLayer(layerRecord->mapLayer->id());
  return node ? node->itemVisibilityChecked() : false;
}

data::Result<void> QgisDisplayManager::moveLayerTop(DisplayLayerId layerId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }
  Impl::LayerRecord *layerRecord = m_impl->findLayer(layerId);
  if (!layerRecord || !layerRecord->mapLayer) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_layer"),
        QStringLiteral("No registered display layer matches the requested id")));
  }
  Impl::ViewRecord *viewRecord = m_impl->findView(layerRecord->snapshot.viewId());
  if (!viewRecord || !viewRecord->layerTree) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral("View or layer tree unavailable")));
  }
  QgsLayerTreeLayer *node = viewRecord->layerTree->findLayer(layerRecord->mapLayer->id());
  if (!node) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.layer_not_found"),
        QStringLiteral("Layer node not found in layer tree")));
  }
  QgsLayerTreeGroup *parentGroup = QgsLayerTree::toGroup(node->parent());
  if (!parentGroup) parentGroup = viewRecord->layerTree.data();
  if (parentGroup) {
    const auto children = parentGroup->children();
    int idx = children.indexOf(node);
    if (idx > 0) {
      QgsLayerTreeNode *cloned = node->clone();
      parentGroup->insertChildNode(0, cloned);
      parentGroup->removeChildren(idx + 1, 1);
    }
  }
  viewRecord->layerIds.removeAll(layerId);
  viewRecord->layerIds.prepend(layerId);
  Impl::syncViewCanvasLayers(viewRecord);
  return data::Result<void>::success();
}

data::Result<void> QgisDisplayManager::moveLayerBottom(DisplayLayerId layerId) {
  if (QThread::currentThread() != thread()) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.wrong_thread"),
        QStringLiteral(
            "Display mutations must run on the manager's owning thread")));
  }
  Impl::LayerRecord *layerRecord = m_impl->findLayer(layerId);
  if (!layerRecord || !layerRecord->mapLayer) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_layer"),
        QStringLiteral("No registered display layer matches the requested id")));
  }
  Impl::ViewRecord *viewRecord = m_impl->findView(layerRecord->snapshot.viewId());
  if (!viewRecord || !viewRecord->layerTree) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.invalid_view"),
        QStringLiteral("View or layer tree unavailable")));
  }
  QgsLayerTreeLayer *node = viewRecord->layerTree->findLayer(layerRecord->mapLayer->id());
  if (!node) {
    return data::Result<void>::failure(displayDiagnostic(
        QStringLiteral("display.layer_not_found"),
        QStringLiteral("Layer node not found in layer tree")));
  }
  QgsLayerTreeGroup *parentGroup = QgsLayerTree::toGroup(node->parent());
  if (!parentGroup) parentGroup = viewRecord->layerTree.data();
  if (parentGroup) {
    const auto children = parentGroup->children();
    int lastIdx = static_cast<int>(children.size()) - 1;
    int idx = children.indexOf(node);
    if (idx >= 0 && idx < lastIdx) {
      QgsLayerTreeNode *cloned = node->clone();
      parentGroup->addChildNode(cloned);
      parentGroup->removeChildren(idx, 1);
    }
  }
  viewRecord->layerIds.removeAll(layerId);
  viewRecord->layerIds.append(layerId);
  Impl::syncViewCanvasLayers(viewRecord);
  return data::Result<void>::success();
}

QgisDisplayManager::ScopedBatchUpdate::ScopedBatchUpdate(QgisDisplayManager *manager, DisplayViewId viewId)
    : m_manager(manager), m_viewId(viewId), m_active(manager != nullptr) {
  if (m_active) {
    m_manager->beginBatchUpdate(m_viewId);
  }
}

QgisDisplayManager::ScopedBatchUpdate::~ScopedBatchUpdate() {
  if (m_active && m_manager) {
    m_manager->endBatchUpdate(m_viewId);
  }
}

QgisDisplayManager::ScopedBatchUpdate::ScopedBatchUpdate(ScopedBatchUpdate &&other) noexcept
    : m_manager(other.m_manager), m_viewId(other.m_viewId), m_active(other.m_active) {
  other.m_active = false;
  other.m_manager = nullptr;
}

QgisDisplayManager::ScopedBatchUpdate &
QgisDisplayManager::ScopedBatchUpdate::operator=(ScopedBatchUpdate &&other) noexcept {
  if (this != &other) {
    if (m_active && m_manager) {
      m_manager->endBatchUpdate(m_viewId);
    }
    m_manager = other.m_manager;
    m_viewId = other.m_viewId;
    m_active = other.m_active;
    other.m_active = false;
    other.m_manager = nullptr;
  }
  return *this;
}

QgisDisplayManager::ScopedBatchUpdate QgisDisplayManager::createBatchUpdate(DisplayViewId viewId) {
  return ScopedBatchUpdate(this, viewId);
}

void QgisDisplayManager::beginBatchUpdate(DisplayViewId viewId) {
  if (QThread::currentThread() != thread()) return;
  Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  if (viewRecord) {
    ++viewRecord->batchUpdateDepth;
  }
}

void QgisDisplayManager::endBatchUpdate(DisplayViewId viewId) {
  if (QThread::currentThread() != thread()) return;
  Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  if (viewRecord && viewRecord->batchUpdateDepth > 0) {
    --viewRecord->batchUpdateDepth;
    if (viewRecord->batchUpdateDepth == 0 && viewRecord->batchPendingSync) {
      viewRecord->batchPendingSync = false;
      Impl::syncViewCanvasLayers(viewRecord);
    }
  }
}

quint64 QgisDisplayManager::canvasLayerSyncCount(DisplayViewId viewId) const {
  const Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  return viewRecord ? viewRecord->canvasLayerSyncCount : 0;
}

QgsMapCanvas *QgisDisplayManager::mapCanvas(DisplayViewId viewId) const {
  const Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  return viewRecord ? viewRecord->canvas.data() : nullptr;
}

QgsLayerTree *QgisDisplayManager::layerTree(DisplayViewId viewId) const {
  const Impl::ViewRecord *viewRecord = m_impl->findView(viewId);
  return viewRecord ? viewRecord->layerTree.data() : nullptr;
}

} // namespace sicnu::display
