#include <catch2/catch_test_macros.hpp>
#include "support/bounded_wait.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtTest>

#include "vector_test_fixtures.h"
#include <QMap>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <cpl_conv.h>
#include <gdal.h>

#include <vector>

#include <atomic>
#include <chrono>
#include <semaphore>

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgslayertree.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayer.h>
#include <qgsmaplayerstore.h>
#include <qgsrasterlayer.h>
#include <qgsrasterrenderer.h>
#include <qgsvectorlayer.h>

#include "app/display/qgis_display_manager.h"

#include <cmath>
#include "app/map_tools/swipe_map_tool.h"
#include "data/data_asset.h"
#include "data/data_manager.h"

using sicnu::data::AssetLease;
using sicnu::data::AssetRef;
using sicnu::data::AssetState;
using sicnu::data::AssetUse;
using sicnu::data::DataManager;
using sicnu::data::LeaseKind;
using sicnu::data::RegisterRequest;
using sicnu::data::RelocateRequest;
using sicnu::data::SourceDescriptor;
using sicnu::display::DisplayLayerId;
using sicnu::display::DisplayViewId;
using sicnu::display::DisplayViewSpec;
using sicnu::display::QgisDisplayManager;

namespace {

void ensureQgisApplication() {
  if (QCoreApplication::instance())
    return;

  static int argc = 1;
  static char applicationName[] = "test_qgis_display_manager";
  static char *argv[] = {applicationName, nullptr};
  static auto *application = new QgsApplication(argc, argv, true);
  (void)application;
  QgsApplication::initQgis();
}

// Synthesise a small GeoTIFF per distinct `relative` path and cache them (plus
// the holding temp dir) for the process lifetime, so tests do not depend on a
// committed sample raster under data/samples/. Distinct relative paths yield
// distinct files so the Data Manager does not dedup them by SourceKey.
QString syntheticSample(const QString &relative) {
  static QTemporaryDir dir;
  static QMap<QString, QString> cache;
  auto it = cache.constFind(relative);
  if (it != cache.constEnd())
    return it.value();

  GDALAllRegister();
  const QString path = dir.path() + QLatin1Char('/') +
                       QString::number(cache.size()) + QStringLiteral(".tif");
  GDALDriverH driver = GDALGetDriverByName("GTiff");
  REQUIRE(driver != nullptr);
  constexpr int W = 16, H = 16;
  GDALDatasetH ds =
      GDALCreate(driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr);
  REQUIRE(ds != nullptr);
  double gt[6] = {0.0, 1.0, 0.0, static_cast<double>(H), 0.0, -1.0};
  GDALSetGeoTransform(ds, gt);
  GDALSetProjection(
    ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]");
  GDALRasterBandH band = GDALGetRasterBand(ds, 1);
  std::vector<float> line(W, 1.0f);
  for (int row = 0; row < H; ++row)
    GDALRasterIO(band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0);
  GDALClose(ds);
  cache.insert(relative, path);
  return path;
}

// Resolve a fixture path relative to this source file (tests/ -> ../data).
// Sample rasters under data/samples/ (and the legacy phr_xs.tif) are no longer
// committed; redirect those to a synthesised sample (one per distinct path).
// Other paths (e.g. does-not-exist.tif) resolve to the real data tree so they
// stay missing.
QString fixturePath(const QString &relative) {
  if (relative.startsWith(QLatin1String("samples/")) ||
      relative == QLatin1String("phr_xs.tif")) {
    return syntheticSample(relative);
  }
  if (relative == QLatin1String("test_vectors.geojson")) {
    return vector_test_fixtures::syntheticGeoJsonPath();
  }
  const QString here = QFileInfo(__FILE__).absolutePath();
  return QFileInfo(here + QStringLiteral("/../data/") + relative)
      .absoluteFilePath();
}

sicnu::data::AssetId registerRasterAt(DataManager &manager,
                                       const QString &relative) {
  SourceDescriptor source;
  source.providerKey = QStringLiteral("gdal");
  source.canonicalSource = fixturePath(relative);
  const auto registered = manager.registerSource(RegisterRequest{source});
  REQUIRE_FALSE(registered.assetId.isNull());
  return registered.assetId;
}

sicnu::data::AssetId registerRaster(DataManager &manager) {
  return registerRasterAt(manager, QStringLiteral("samples/dem_sample.tif"));
}

sicnu::data::AssetId registerVector(DataManager &manager) {
  SourceDescriptor source;
  source.providerKey = QStringLiteral("ogr");
  source.canonicalSource = fixturePath(QStringLiteral("test_vectors.geojson"));
  const auto registered = manager.registerSource(RegisterRequest{source});
  REQUIRE_FALSE(registered.assetId.isNull());
  return registered.assetId;
}

DisplayViewId createView(QgisDisplayManager &manager, QgsMapCanvas &canvas,
                         QgsLayerTree &tree, QgsMapLayerStore &store) {
  DisplayViewSpec spec;
  spec.canvas = &canvas;
  spec.layerTree = &tree;
  spec.layerStore = &store;
  const auto created = manager.createView(spec);
  REQUIRE(created);
  return created.value();
}

} // namespace

TEST_CASE("A QGIS display view registers its canvas tree and layer store",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);

  DisplayViewSpec spec;
  spec.canvas = &canvas;
  spec.layerTree = &layerTree;
  spec.layerStore = &layerStore;
  const auto created = displayManager.createView(spec);

  REQUIRE(created);
  CHECK_FALSE(created.value().isNull());
  const auto snapshot = displayManager.view(created.value());
  REQUIRE(snapshot.has_value());
  CHECK(snapshot->id() == created.value());
  CHECK(snapshot->layerIds().isEmpty());
}

TEST_CASE("Adding the same Data Asset to a view deduplicates; allowDuplicate opts in (#674)",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);

  // #674: three auto-load paths (TaskCenter signal, dialog accept, job
  // panel, assetAdded auto-display) can all fire for one result. The default
  // is one layer per asset per view: the second add returns the SAME layer.
  const auto firstAdded = displayManager.addLayer(viewId, assetId);
  const auto secondAdded = displayManager.addLayer(viewId, assetId);
  REQUIRE(firstAdded);
  REQUIRE(secondAdded);
  CHECK(firstAdded.value() == secondAdded.value());
  CHECK(layerStore.count() == 1);
  CHECK(layerTree.findLayers().size() == 1);
  CHECK(canvas.layers().size() == 1);
  CHECK(dataManager.leaseCount(assetId) == 1);

  // Explicit opt-in preserves the legacy multi-layer capability.
  sicnu::display::AddLayerOptions dupOptions;
  dupOptions.allowDuplicate = true;
  const auto thirdAdded = displayManager.addLayer(viewId, assetId, dupOptions);
  REQUIRE(thirdAdded);
  CHECK_FALSE(thirdAdded.value() == firstAdded.value());
  CHECK(layerStore.count() == 2);
  CHECK(dataManager.leaseCount(assetId) == 2);

  QgsMapLayer *first = displayManager.mapLayer(firstAdded.value());
  QgsMapLayer *second = displayManager.mapLayer(thirdAdded.value());
  REQUIRE(first != nullptr);
  REQUIRE(second != nullptr);
  CHECK(first != second);
  CHECK(first->id() != second->id());

  CHECK(first->customProperty(QStringLiteral("sicnu/assetId")).toString() ==
        assetId.toString());
  CHECK(first->customProperty(QStringLiteral("sicnu/displayLayerId"))
            .toString() == firstAdded.value().toString());
  CHECK(
      first->customProperty(QStringLiteral("sicnu/displayViewId")).toString() ==
      viewId.toString());

  const auto firstSnapshot = displayManager.layer(firstAdded.value());
  const auto secondSnapshot = displayManager.layer(thirdAdded.value());
  REQUIRE(firstSnapshot);
  REQUIRE(secondSnapshot);
  CHECK(firstSnapshot->viewId() == viewId);
  CHECK(secondSnapshot->viewId() == viewId);
  CHECK(firstSnapshot->assetId() == assetId);
  CHECK(secondSnapshot->assetId() == assetId);

  auto *firstRaster = qobject_cast<QgsRasterLayer *>(first);
  auto *secondRaster = qobject_cast<QgsRasterLayer *>(second);
  REQUIRE(firstRaster != nullptr);
  REQUIRE(secondRaster != nullptr);
  REQUIRE(firstRaster->renderer() != nullptr);
  REQUIRE(secondRaster->renderer() != nullptr);
  firstRaster->renderer()->setOpacity(0.25);
  CHECK(firstRaster->renderer()->opacity() == 0.25);
  CHECK(secondRaster->renderer()->opacity() == 1.0);

  const auto viewSnapshot = displayManager.view(viewId);
  REQUIRE(viewSnapshot);
  REQUIRE(viewSnapshot->layerIds().size() == 2);
  CHECK(viewSnapshot->layerIds().at(0) == thirdAdded.value());
  CHECK(viewSnapshot->layerIds().at(1) == firstAdded.value());
}

TEST_CASE("Removing a Display Layer releases only its view lease",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);
  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  REQUIRE(dataManager.leaseCount(assetId) == 1);

  const auto removed = displayManager.removeLayer(added.value());
  REQUIRE(removed);
  CHECK(dataManager.leaseCount(assetId) == 0);
  CHECK(dataManager.asset(assetId).has_value());
  CHECK(layerStore.count() == 0);
  CHECK(layerTree.findLayers().isEmpty());
  CHECK(canvas.layers().isEmpty());
  CHECK_FALSE(displayManager.layer(added.value()).has_value());

  const auto viewSnapshot = displayManager.view(viewId);
  REQUIRE(viewSnapshot);
  CHECK(viewSnapshot->layerIds().isEmpty());
}

TEST_CASE("Vector Data Assets materialize through the QGIS OGR adapter",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerVector(dataManager);

  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  auto *vectorLayer =
      qobject_cast<QgsVectorLayer *>(displayManager.mapLayer(added.value()));
  REQUIRE(vectorLayer != nullptr);
  CHECK(vectorLayer->isValid());
  CHECK(vectorLayer->featureCount() == 3);
  CHECK(dataManager.leaseCount(assetId) == 1);
}

TEST_CASE(
    "Cloning preserves presentation while keeping runtime state independent",
    "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas firstCanvas;
  QgsLayerTree firstTree;
  QgsMapLayerStore firstStore;
  QgsMapCanvas secondCanvas;
  QgsLayerTree secondTree;
  QgsMapLayerStore secondStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId firstView =
      createView(displayManager, firstCanvas, firstTree, firstStore);
  const DisplayViewId secondView =
      createView(displayManager, secondCanvas, secondTree, secondStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);
  const auto added = displayManager.addLayer(firstView, assetId);
  REQUIRE(added);

  auto *source =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(added.value()));
  REQUIRE(source != nullptr);
  REQUIRE(source->renderer() != nullptr);
  source->renderer()->setOpacity(0.4);

  const auto cloned = displayManager.cloneLayer(added.value(), secondView);
  REQUIRE(cloned);
  auto *copy =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(cloned.value()));
  REQUIRE(copy != nullptr);
  REQUIRE(copy->renderer() != nullptr);
  CHECK(copy != source);
  CHECK(copy->renderer() != source->renderer());
  CHECK(copy->renderer()->opacity() == 0.4);
  CHECK(dataManager.leaseCount(assetId) == 2);

  source->renderer()->setOpacity(0.7);
  CHECK(copy->renderer()->opacity() == 0.4);
  const auto clonedSnapshot = displayManager.layer(cloned.value());
  REQUIRE(clonedSnapshot);
  CHECK(clonedSnapshot->viewId() == secondView);
  CHECK(firstStore.count() == 1);
  CHECK(secondStore.count() == 1);
}

TEST_CASE("Invalid and Missing assets return structured display diagnostics",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);

  const auto unknown = displayManager.addLayer(viewId, sicnu::data::AssetId{});
  REQUIRE_FALSE(unknown);
  REQUIRE_FALSE(unknown.diagnostics().isEmpty());
  CHECK(unknown.diagnostics().first().code ==
        QStringLiteral("display.asset_not_found"));

  SourceDescriptor missingSource;
  missingSource.providerKey = QStringLiteral("gdal");
  missingSource.canonicalSource =
      fixturePath(QStringLiteral("does-not-exist.tif"));
  const auto registered =
      dataManager.registerSource(RegisterRequest{missingSource});
  REQUIRE_FALSE(registered.assetId.isNull());
  const auto missingAsset = dataManager.asset(registered.assetId);
  REQUIRE(missingAsset);
  REQUIRE(missingAsset->state() == AssetState::Missing);

  const auto missing = displayManager.addLayer(viewId, registered.assetId);
  REQUIRE_FALSE(missing);
  REQUIRE_FALSE(missing.diagnostics().isEmpty());
  CHECK(missing.diagnostics().first().code ==
        QStringLiteral("display.asset_not_ready"));

  const auto badView =
      displayManager.addLayer(DisplayViewId{}, registered.assetId);
  REQUIRE_FALSE(badView);
  REQUIRE_FALSE(badView.diagnostics().isEmpty());
  CHECK(badView.diagnostics().first().code ==
        QStringLiteral("display.invalid_view"));
}

TEST_CASE(
    "Cascade unload removes affected Display Layers before the Data Asset",
    "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);
  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);

  const auto unloaded =
      dataManager.unload(dataManager.planUnload(assetId).confirmedCascade());
  REQUIRE(unloaded);
  CHECK_FALSE(dataManager.asset(assetId).has_value());
  CHECK_FALSE(displayManager.layer(added.value()).has_value());
  CHECK(layerStore.count() == 0);
}

TEST_CASE(
    "Relocating an asset recreates the QGIS layer but keeps display identity and renderer",
    "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);

  // Copy the raster fixture to a second location with identical structure so the
  // relocation validates as compatible.
  QTemporaryDir tempDir;
  REQUIRE(tempDir.isValid());
  const QString originalPath = fixturePath(QStringLiteral("samples/dem_sample.tif"));
  const QString movedPath = tempDir.filePath(QStringLiteral("dem_sample.tif"));
  REQUIRE(QFile::copy(originalPath, movedPath));

  SourceDescriptor source;
  source.providerKey = QStringLiteral("gdal");
  source.canonicalSource = originalPath;
  const auto registered = dataManager.registerSource(RegisterRequest{source});
  REQUIRE_FALSE(registered.assetId.isNull());
  const sicnu::data::AssetId assetId = registered.assetId;

  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  const DisplayLayerId layerId = added.value();

  QgsMapLayer *beforeLayer = displayManager.mapLayer(layerId);
  REQUIRE(beforeLayer != nullptr);
  auto *beforeRaster = qobject_cast<QgsRasterLayer *>(beforeLayer);
  REQUIRE(beforeRaster != nullptr);

  // Make the presentation state distinctive so we can verify it survives.
  beforeLayer->setOpacity(0.42);

  const QString beforeQgisLayerId = beforeLayer->id();

  // Relocate the asset's source to the moved copy. The Data Manager emits
  // assetChanged, which the Display Manager observes to rebuild the layer.
  RelocateRequest relocate;
  relocate.id = assetId;
  relocate.replacement = SourceDescriptor{QStringLiteral("gdal"), movedPath, {}, {}, {}};
  const auto relocated = dataManager.relocate(relocate);
  REQUIRE(relocated);

  // Display identity is preserved: same DisplayLayerId, still exactly one layer.
  const auto snapshot = displayManager.layer(layerId);
  REQUIRE(snapshot.has_value());
  CHECK(snapshot->assetId() == assetId);
  const auto viewSnapshot = displayManager.view(viewId);
  REQUIRE(viewSnapshot.has_value());
  CHECK(viewSnapshot->layerIds().size() == 1);
  CHECK(viewSnapshot->layerIds().first() == layerId);

  // The QGIS layer was recreated as a distinct instance with a new layer id.
  QgsMapLayer *afterLayer = displayManager.mapLayer(layerId);
  REQUIRE(afterLayer != nullptr);
  CHECK(afterLayer != beforeLayer);
  CHECK(afterLayer->id() != beforeQgisLayerId);
  CHECK(afterLayer->isValid());

  // The renderer/presentation state survived the replacement.
  CHECK(afterLayer->opacity() == 0.42);

  // Only the replacement layer remains in the store.
  CHECK(layerStore.count() == 1);
  CHECK(layerStore.mapLayer(afterLayer->id()) == afterLayer);
}

TEST_CASE("Relocating an asset that stays missing keeps the Display Layer identity",
          "[qgis_display_manager]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);

  // Copy the raster to a temp location, register, display, then delete the file
  // so a later relocation targets a missing source.
  QTemporaryDir tempDir;
  REQUIRE(tempDir.isValid());
  const QString originalPath = fixturePath(QStringLiteral("samples/dem_sample.tif"));
  const QString movedPath = tempDir.filePath(QStringLiteral("dem_sample.tif"));
  REQUIRE(QFile::copy(originalPath, movedPath));

  SourceDescriptor source;
  source.providerKey = QStringLiteral("gdal");
  source.canonicalSource = originalPath;
  const auto registered = dataManager.registerSource(RegisterRequest{source});
  REQUIRE_FALSE(registered.assetId.isNull());
  const sicnu::data::AssetId assetId = registered.assetId;

  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  const DisplayLayerId layerId = added.value();

  // Remove the moved copy so the relocation targets a missing source. The
  // provider cannot resolve a structure for a missing file, so the relocation is
  // rejected as structurally incompatible — the asset and its Display Layer are
  // left untouched.
  REQUIRE(QFile::remove(movedPath));

  RelocateRequest relocate;
  relocate.id = assetId;
  relocate.replacement = SourceDescriptor{QStringLiteral("gdal"), movedPath, {}, {}, {}};
  const auto relocated = dataManager.relocate(relocate);

  // The relocation is rejected; the catalog and the Display Layer are unchanged.
  REQUIRE_FALSE(relocated);
  CHECK(relocated.diagnostics().first().code ==
        QStringLiteral("relocate.structure_mismatch"));
  const auto snapshot = displayManager.layer(layerId);
  REQUIRE(snapshot.has_value());
  CHECK(snapshot->assetId() == assetId);
  CHECK(displayManager.mapLayer(layerId) != nullptr);
}

TEST_CASE("A Display Layer created while the asset is being edited is read-only",
          "[qgis_display_manager][edit_lease]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerVector(dataManager);

  // Before any edit session, a new Display Layer is writable.
  const auto ownerDisplay = displayManager.addLayer(viewId, assetId);
  REQUIRE(ownerDisplay);
  auto *ownerLayer = qobject_cast<QgsVectorLayer *>(
      displayManager.mapLayer(ownerDisplay.value()));
  REQUIRE(ownerLayer != nullptr);
  CHECK_FALSE(ownerLayer->readOnly());

  // The owner begins an edit session (acquires the exclusive Edit Lease).
  AssetLease editLease = dataManager
                             .acquire(AssetRef{assetId},
                                      AssetUse{LeaseKind::Edit,
                                               QStringLiteral("edit session")})
                             .take();
  REQUIRE(editLease.isValid());
  CHECK(dataManager.hasActiveEditLease(assetId));

  // A second Display Layer of the same asset created during the edit session is
  // read-only: only the Edit Lease owner may modify features.
  const auto nonOwnerDisplay = displayManager.addLayer(viewId, assetId);
  REQUIRE(nonOwnerDisplay);
  auto *nonOwnerLayer = qobject_cast<QgsVectorLayer *>(
      displayManager.mapLayer(nonOwnerDisplay.value()));
  REQUIRE(nonOwnerLayer != nullptr);
  CHECK(nonOwnerLayer->readOnly());

  // A second Edit Lease on the same asset is rejected while the owner edits.
  const auto secondEdit = dataManager.acquire(
      AssetRef{assetId}, AssetUse{LeaseKind::Edit, QStringLiteral("other view")});
  REQUIRE_FALSE(secondEdit);
  CHECK(secondEdit.diagnostics().first().code ==
        QStringLiteral("asset.edit_lease_conflict"));

  // After the owner commits, the Edit Lease is released and a new Display Layer
  // is writable again; the commit also advanced the revision.
  REQUIRE(dataManager.commitEdit(assetId));
  CHECK_FALSE(dataManager.hasActiveEditLease(assetId));

  const auto afterCommitDisplay = displayManager.addLayer(viewId, assetId);
  REQUIRE(afterCommitDisplay);
  auto *afterCommitLayer = qobject_cast<QgsVectorLayer *>(
      displayManager.mapLayer(afterCommitDisplay.value()));
  REQUIRE(afterCommitLayer != nullptr);
  CHECK_FALSE(afterCommitLayer->readOnly());
}

TEST_CASE("createView emits viewAdded and listViews reports creation order",
          "[qgis_display_manager][multi_view]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgisDisplayManager displayManager(&dataManager);

  QSignalSpy addedSpy(&displayManager, &QgisDisplayManager::viewAdded);
  QgsMapCanvas canvasA, canvasB;
  QgsLayerTree treeA, treeB;
  QgsMapLayerStore storeA, storeB;
  const DisplayViewId first = createView(displayManager, canvasA, treeA, storeA);
  const DisplayViewId second = createView(displayManager, canvasB, treeB, storeB);

  // viewAdded fired once per create, carrying the new id.
  REQUIRE(addedSpy.count() == 2);
  CHECK(addedSpy.at(0).first().value<DisplayViewId>() == first);
  CHECK(addedSpy.at(1).first().value<DisplayViewId>() == second);

  // listViews reports the live ids in creation order (NOT UUID-string order).
  const QVector<DisplayViewId> live = displayManager.listViews();
  REQUIRE(live.size() == 2);
  CHECK(live.at(0) == first);
  CHECK(live.at(1) == second);
}

TEST_CASE("removeView drops its layers and leases, then the record",
          "[qgis_display_manager][multi_view]") {
  ensureQgisApplication();
  DataManager dataManager;
  // Declare the QGIS view objects before the display manager so the manager is
  // destroyed before them (the manager's destructor touches live canvases).
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsMapLayerStore store;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId view = createView(displayManager, canvas, tree, store);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);
  const auto added = displayManager.addLayer(view, assetId);
  REQUIRE(added);
  REQUIRE(dataManager.leaseCount(assetId) == 1);

  QSignalSpy aboutSpy(&displayManager, &QgisDisplayManager::viewAboutToBeRemoved);
  QSignalSpy removedSpy(&displayManager, &QgisDisplayManager::viewRemoved);
  REQUIRE(displayManager.removeView(view));

  // viewAboutToBeRemoved fires before the record is gone (canvas still valid);
  // viewRemoved fires after. Both carry the id.
  REQUIRE(aboutSpy.count() == 1);
  CHECK(aboutSpy.at(0).first().value<DisplayViewId>() == view);
  REQUIRE(removedSpy.count() == 1);
  CHECK(removedSpy.at(0).first().value<DisplayViewId>() == view);

  // The view's layer (and its lease) was released; the view is gone.
  CHECK_FALSE(displayManager.view(view).has_value());
  CHECK(dataManager.leaseCount(assetId) == 0);
  CHECK(displayManager.listViews().isEmpty());
}

TEST_CASE("removeView refuses an unknown view",
          "[qgis_display_manager][multi_view]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgisDisplayManager displayManager(&dataManager);

  const auto result = displayManager.removeView(DisplayViewId::generate());
  REQUIRE_FALSE(result);
  CHECK(result.diagnostics().first().code ==
        QStringLiteral("display.invalid_view"));
}

TEST_CASE("Removing a view whose asset is also shown in another view keeps the asset loaded",
          "[qgis_display_manager][multi_view]") {
  // The asset has layers in two views (two leases). Removing one view drops its
  // layer+lease but the other view's lease holds, so the asset stays loaded.
  ensureQgisApplication();
  DataManager dataManager;
  // Declare the QGIS view objects before the display manager so the manager
  // is destroyed before them (the manager's destructor touches live canvases).
  QgsMapCanvas canvasA, canvasB;
  QgsLayerTree treeA, treeB;
  QgsMapLayerStore storeA, storeB;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewA = createView(displayManager, canvasA, treeA, storeA);
  const DisplayViewId viewB = createView(displayManager, canvasB, treeB, storeB);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);

  REQUIRE(displayManager.addLayer(viewA, assetId));
  REQUIRE(displayManager.addLayer(viewB, assetId));
  REQUIRE(dataManager.leaseCount(assetId) == 2);

  REQUIRE(displayManager.removeView(viewA));
  // viewA's lease released; viewB's lease still holds.
  CHECK(dataManager.leaseCount(assetId) == 1);
  CHECK(dataManager.asset(assetId).has_value());
  // viewB's layer is unaffected.
  CHECK(displayManager.view(viewB).has_value());
  CHECK(displayManager.view(viewB)->layerIds().size() == 1);
}

TEST_CASE("Adding one asset to two views via two independent addLayer calls "
          "produces independent layers with isolated renderers",
          "[qgis_display_manager][multi_view]") {
  // The core multi-view invariant: the SAME asset shown in two views through
  // two independent addLayer calls yields two distinct QgsMapLayers in two
  // stores, two leases, and per-view renderer isolation — exactly like
  // cloneLayer (the prior-art case at line 226). A regression here would
  // silently break the "same dataset, independent composition/renderer" use
  // case when layers are created via addLayer rather than clone.
  ensureQgisApplication();
  DataManager dataManager;
  // Declare the QGIS view objects before the display manager so the manager
  // is destroyed before them (the manager's destructor touches live canvases).
  QgsMapCanvas canvasA, canvasB;
  QgsLayerTree treeA, treeB;
  QgsMapLayerStore storeA, storeB;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewA = createView(displayManager, canvasA, treeA, storeA);
  const DisplayViewId viewB = createView(displayManager, canvasB, treeB, storeB);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);

  // Two independent addLayer calls (NOT a clone) — each materializes its own
  // QgsMapLayer from the asset.
  const auto addedA = displayManager.addLayer(viewA, assetId);
  const auto addedB = displayManager.addLayer(viewB, assetId);
  REQUIRE(addedA);
  REQUIRE(addedB);

  // Two distinct DisplayLayerIds.
  CHECK(addedA.value() != addedB.value());
  // Each layer belongs to its own view.
  const auto snapA = displayManager.layer(addedA.value());
  const auto snapB = displayManager.layer(addedB.value());
  REQUIRE(snapA);
  REQUIRE(snapB);
  CHECK(snapA->viewId() == viewA);
  CHECK(snapB->viewId() == viewB);
  // Same underlying asset, different presentation instances.
  CHECK(snapA->assetId() == assetId);
  CHECK(snapB->assetId() == assetId);

  // Two distinct QgsMapLayers, in two distinct stores.
  auto *layerA =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(addedA.value()));
  auto *layerB =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(addedB.value()));
  REQUIRE(layerA != nullptr);
  REQUIRE(layerB != nullptr);
  CHECK(layerA != layerB);
  CHECK(storeA.count() == 1);
  CHECK(storeB.count() == 1);
  CHECK(storeA.mapLayer(layerA->id()) == layerA);
  CHECK(storeB.mapLayer(layerB->id()) == layerB);

  // Two leases on the asset (one per presentation instance).
  CHECK(dataManager.leaseCount(assetId) == 2);

  // Per-view renderer isolation: set opacity on A, B is unaffected. This is
  // the "true-color in one view, false-color in another" guarantee (opacity is
  // one axis of renderer state; band-composition independence is the broader
  // invariant but is out of scope for this test — the spec's Testing Decisions
  // bullet pins opacity, matching the prior-art cloneLayer case).
  REQUIRE(layerA->renderer() != nullptr);
  REQUIRE(layerB->renderer() != nullptr);
  CHECK(layerA->renderer() != layerB->renderer());
  // A freshly materialized renderer defaults to opacity 1.0.
  REQUIRE(layerA->renderer()->opacity() == 1.0);
  REQUIRE(layerB->renderer()->opacity() == 1.0);
  layerA->renderer()->setOpacity(0.3);
  // A's edit persists on A; B stays at its prior value (truly "unaffected",
  // not merely "not equal to 0.3").
  CHECK(layerA->renderer()->opacity() == 0.3);
  CHECK(layerB->renderer()->opacity() == 1.0);
  layerB->renderer()->setOpacity(0.8);
  CHECK(layerA->renderer()->opacity() == 0.3);
  CHECK(layerB->renderer()->opacity() == 0.8);
}

TEST_CASE("addLayer-twice and cloneLayer both yield leaseCount 2 and "
          "independent renderers for the same asset",
          "[qgis_display_manager][multi_view]") {
  // Locks that the core multi-view promise holds regardless of how the second
  // presentation was created (independent addLayer vs cloneLayer): both paths
  // land at leaseCount == 2 with independent renderers. If a future change
  // diverged the two paths (e.g. clone started sharing a layer), this test
  // would catch the asymmetry. Two DISTINCT fixture files are registered so the
  // two paths operate on two distinct Data Assets (registerSource dedups by
  // SourceKey, so the same fixture would collapse to one asset).
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvasA, canvasB;
  QgsLayerTree treeA, treeB;
  QgsMapLayerStore storeA, storeB;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewA = createView(displayManager, canvasA, treeA, storeA);
  const DisplayViewId viewB = createView(displayManager, canvasB, treeB, storeB);

  // Path 1: two independent addLayer calls on assetAddTwice.
  const sicnu::data::AssetId assetAddTwice =
      registerRasterAt(dataManager, QStringLiteral("samples/dem_sample.tif"));
  const auto addA = displayManager.addLayer(viewA, assetAddTwice);
  const auto addB = displayManager.addLayer(viewB, assetAddTwice);
  REQUIRE(addA);
  REQUIRE(addB);
  CHECK(dataManager.leaseCount(assetAddTwice) == 2);

  // Path 2: one addLayer + one cloneLayer on a DIFFERENT asset (distinct
  // fixture so it is not deduped into assetAddTwice).
  const sicnu::data::AssetId assetClone =
      registerRasterAt(dataManager, QStringLiteral("samples/landsat_sample.tif"));
  REQUIRE(assetClone != assetAddTwice);
  const auto cloneSource = displayManager.addLayer(viewA, assetClone);
  REQUIRE(cloneSource);
  const auto cloned = displayManager.cloneLayer(cloneSource.value(), viewB);
  REQUIRE(cloned);
  CHECK(dataManager.leaseCount(assetClone) == 2);

  // Both paths land at leaseCount == 2. Renderer isolation holds on each: set
  // opacity on the viewA layer, the viewB layer is unaffected. Uses the exact
  // layer ids captured above (NOT positional .at(0), since viewA now holds both
  // assetAddTwice and assetClone layers).
  auto *rasterAddA =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(addA.value()));
  auto *rasterAddB =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(addB.value()));
  auto *rasterCloneA =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(cloneSource.value()));
  auto *rasterCloneB =
      qobject_cast<QgsRasterLayer *>(displayManager.mapLayer(cloned.value()));
  REQUIRE(rasterAddA != nullptr);
  REQUIRE(rasterAddB != nullptr);
  REQUIRE(rasterCloneA != nullptr);
  REQUIRE(rasterCloneB != nullptr);
  REQUIRE(rasterAddA->renderer() != nullptr);
  REQUIRE(rasterAddB->renderer() != nullptr);
  REQUIRE(rasterCloneA->renderer() != nullptr);
  REQUIRE(rasterCloneB->renderer() != nullptr);

  // addLayer-twice path isolation: distinct renderer objects, A's edit persists
  // on A, B stays at its prior value (symmetric, positive assertions — matching
  // the rigor of the standalone addLayer-twice case above).
  CHECK(rasterAddA->renderer() != rasterAddB->renderer());
  rasterAddA->renderer()->setOpacity(0.5);
  CHECK(rasterAddA->renderer()->opacity() == 0.5);
  CHECK(rasterAddB->renderer()->opacity() == 1.0);
  // cloneLayer path isolation.
  CHECK(rasterCloneA->renderer() != rasterCloneB->renderer());
  rasterCloneA->renderer()->setOpacity(0.6);
  CHECK(rasterCloneA->renderer()->opacity() == 0.6);
  CHECK(rasterCloneB->renderer()->opacity() == 1.0);
}

TEST_CASE( "QgisDisplayManager active view and auto-display tracking", "[display][qgis_display_manager][active_view]" )
{
  ensureQgisApplication();
  QgsProject *project = QgsProject::instance();
  project->clear();

  DataManager dataManager;
  // Declare the QGIS view objects before the display manager so the manager is
  // destroyed before them (the manager's destructor touches live canvases via
  // the layer-tree bridge).
  QgsMapCanvas canvas;
  QgisDisplayManager displayManager( &dataManager );

  CHECK( displayManager.activeViewId().isNull() );
  CHECK_FALSE( displayManager.autoDisplayOnAssetAdded() );

  DisplayViewSpec spec{ &canvas, project->layerTreeRoot(), project->layerStore() };

  const auto viewResult = displayManager.createView( spec );
  REQUIRE( viewResult );
  const DisplayViewId viewId = viewResult.value();

  // First created view automatically becomes active view
  CHECK( displayManager.activeViewId() == viewId );

  displayManager.setAutoDisplayOnAssetAdded( true );
  CHECK( displayManager.autoDisplayOnAssetAdded() );

  // Registering asset automatically adds display layer to active view when autoDisplayOnAssetAdded is true
  const sicnu::data::AssetId assetId = registerRaster( dataManager );
  REQUIRE( !assetId.isNull() );
  QCoreApplication::processEvents();

  const auto snapshot = displayManager.view( viewId );
  REQUIRE( snapshot.has_value() );
  CHECK( snapshot->layerIds().size() == 1 );
}

TEST_CASE( "QgisDisplayManager auto-display emits autoDisplayFailed without an active view", "[display][qgis_display_manager][active_view]" )
{
  ensureQgisApplication();
  QgsProject *project = QgsProject::instance();
  project->clear();

  DataManager dataManager;
  QgisDisplayManager displayManager( &dataManager );

  // No view created: activeViewId stays null.
  REQUIRE( displayManager.activeViewId().isNull() );
  displayManager.setAutoDisplayOnAssetAdded( true );

  QSignalSpy failedSpy( &displayManager, &QgisDisplayManager::autoDisplayFailed );

  const sicnu::data::AssetId assetId = registerRaster( dataManager );
  REQUIRE( !assetId.isNull() );
  QCoreApplication::processEvents();

  // The auto-display policy reports the failure instead of silently no-op'ing.
  REQUIRE( failedSpy.count() == 1 );
  const QList<QVariant> args = failedSpy.takeFirst();
  CHECK( args.at( 0 ).toString() == assetId.toString() );
  CHECK( !args.at( 1 ).toString().isEmpty() );
}

TEST_CASE( "QgisDisplayManager: 9. layer add, remove, reorder, and visibility preserve semantics", "[display][qgis_display_manager][ordering]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsMapLayerStore store;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, tree, store );

  const sicnu::data::AssetId asset1 = registerRaster( dataManager );
  const sicnu::data::AssetId asset2 = registerRaster( dataManager );
  const sicnu::data::AssetId asset3 = registerRaster( dataManager );

  const auto l1 = displayManager.addLayer( viewId, asset1, { QStringLiteral( "L1" ), false } );
  const auto l2 = displayManager.addLayer( viewId, asset2, { QStringLiteral( "L2" ), false } );
  const auto l3 = displayManager.addLayer( viewId, asset3, { QStringLiteral( "L3" ), false } );
  REQUIRE( l1 );
  REQUIRE( l2 );
  REQUIRE( l3 );

  // Order in tree is L1, L2, L3 (from top to bottom)
  REQUIRE( canvas.layers().size() == 3 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l1.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l2.value() ) );
  CHECK( canvas.layers().at( 2 ) == displayManager.mapLayer( l3.value() ) );

  // Move L3 to top -> order is L3, L1, L2
  REQUIRE( displayManager.moveLayerTop( l3.value() ) );
  REQUIRE( canvas.layers().size() == 3 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l3.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l1.value() ) );
  CHECK( canvas.layers().at( 2 ) == displayManager.mapLayer( l2.value() ) );

  // Toggle visibility of L1 off -> canvas layers should only contain L3 and L2
  REQUIRE( displayManager.setLayerVisible( l1.value(), false ) );
  CHECK_FALSE( displayManager.isLayerVisible( l1.value() ) );
  QCoreApplication::processEvents();
  REQUIRE( canvas.layers().size() == 2 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l3.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l2.value() ) );

  // Toggle visibility of L1 back on
  REQUIRE( displayManager.setLayerVisible( l1.value(), true ) );
  CHECK( displayManager.isLayerVisible( l1.value() ) );
  QCoreApplication::processEvents();
  REQUIRE( canvas.layers().size() == 3 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l3.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l1.value() ) );
  CHECK( canvas.layers().at( 2 ) == displayManager.mapLayer( l2.value() ) );

  // Move L3 to bottom -> order is L1, L2, L3
  REQUIRE( displayManager.moveLayerBottom( l3.value() ) );
  REQUIRE( canvas.layers().size() == 3 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l1.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l2.value() ) );
  CHECK( canvas.layers().at( 2 ) == displayManager.mapLayer( l3.value() ) );

  // Remove L2 -> order is L1, L3
  REQUIRE( displayManager.removeLayer( l2.value() ) );
  REQUIRE( canvas.layers().size() == 2 );
  CHECK( canvas.layers().at( 0 ) == displayManager.mapLayer( l1.value() ) );
  CHECK( canvas.layers().at( 1 ) == displayManager.mapLayer( l3.value() ) );
}

TEST_CASE( "QgisDisplayManager: 10. multi-layer batch update coalesces setCanvasLayers", "[display][qgis_display_manager][batch]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsMapLayerStore store;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, tree, store );

  QVector<sicnu::data::AssetId> assetIds;
  for ( int i = 0; i < 10; ++i )
  {
    assetIds.append( registerRaster( dataManager ) );
  }

  // Baseline sync count after view creation
  const quint64 initialSyncCount = displayManager.canvasLayerSyncCount( viewId );

  QVector<DisplayLayerId> addedLayerIds;
  // Execute 10 layer additions inside ScopedBatchUpdate
  {
    auto batch = displayManager.createBatchUpdate( viewId );
    for ( int i = 0; i < 10; ++i )
    {
      const auto res = displayManager.addLayer( viewId, assetIds[i], { QString( "Layer %1" ).arg( i ), false } );
      REQUIRE( res );
      addedLayerIds.append( res.value() );
      // Inside the batch, canvasLayerSyncCount does not increment on every mutation
      CHECK( displayManager.canvasLayerSyncCount( viewId ) == initialSyncCount );
    }
  }
  // When batch exits scope, exactly ONE synchronization was executed
  CHECK( displayManager.canvasLayerSyncCount( viewId ) == initialSyncCount + 1 );
  REQUIRE( canvas.layers().size() == 10 );

  // Now execute 5 layer removals inside ScopedBatchUpdate
  const quint64 syncCountBeforeRemoval = displayManager.canvasLayerSyncCount( viewId );
  {
    auto batch = displayManager.createBatchUpdate( viewId );
    for ( int i = 0; i < 5; ++i )
    {
      REQUIRE( displayManager.removeLayer( addedLayerIds[i] ) );
      CHECK( displayManager.canvasLayerSyncCount( viewId ) == syncCountBeforeRemoval );
    }
  }
  // When removal batch exits, exactly ONE additional synchronization was executed
  CHECK( displayManager.canvasLayerSyncCount( viewId ) == syncCountBeforeRemoval + 1 );
  REQUIRE( canvas.layers().size() == 5 );
}


// ── Workbench 6.0 Milestone A: removal during an active render (#779) ──────
#include <QEventLoop>
#include <QObject>
#include <QTimer>
#include <qgsrectangle.h>
#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

// Track 2 R4 (PR #1335 exit-crash cluster, group 2): ordered teardown via the
// shared listener — drains deferred deletes, runs exitQgis()/invalidateCaches
// while guards are alive, deletes the app before glibc exit().

TEST_CASE("Removing a Display Layer during an active canvas render settles first (#779)",
          "[qgis_display_manager][ux6]") {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);
  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  canvas.setExtent(QgsRectangle(-1, -1, 2, 2));

  bool removedDuringRender = false;
  bool removedOk = false;
  bool settled = false;
  // removeLayer is called from INSIDE renderStarting — the render job is live
  // and its background threads hold the layer pointer. The store removal must
  // wait for the job to wind down before destroying the layer.
  QObject::connect(&canvas, &QgsMapCanvas::renderStarting, &canvas, [&] {
    removedDuringRender = true;
    const auto removed = displayManager.removeLayer(added.value());
    removedOk = static_cast<bool>(removed);
    settled = !canvas.isDrawing();
  });

  canvas.refresh();
  QEventLoop loop;
  QTimer timeout;
  timeout.setSingleShot(true);
  QObject::connect(&canvas, &QgsMapCanvas::mapRefreshCanceled, &loop, &QEventLoop::quit);
  QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
  timeout.start(15000);
  loop.exec();

  REQUIRE(removedDuringRender);
  REQUIRE(removedOk);
  REQUIRE(settled);
  CHECK(layerStore.count() == 0);
  CHECK(layerTree.findLayers().isEmpty());
  CHECK(dataManager.leaseCount(assetId) == 0);
}

// ---------------------------------------------------------------------------
// #1389 R6: the swipe tool's compare render is a canvas-external job whose
// QgsMapSettings hold a RAW layer pointer. DisplayManager::removeLayer must
// settle it (canvas external-job registry) before the store destroys the
// layer. Deterministic via a blocking renderer seam — no sleeps.
// ---------------------------------------------------------------------------

namespace {

/// Control block parking a worker thread inside render() until released or
/// canceled (the deterministic "job holds the layer" point). Held by
/// shared_ptr from BOTH the layer and the renderer: the store's removal
/// destroys the layer, and the willBeDeleted-triggered settle (firing from
/// ~QgsRasterLayer, after the derived class is gone) must still find every
/// structure the parked worker touches; the cancel flag must additionally
/// stay readable after the layer is gone so the test can prove settlement.

struct SwipeRenderGate
{
  std::atomic_bool entered{ false };
  std::atomic_bool canceledDuringRender{ false };
  std::counting_semaphore<> enteredSemaphore{ 0 };
  std::counting_semaphore<> releaseGate{ 0 };

  bool waitEntered( int timeoutMs = 10000 )
  {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds( timeoutMs );
    while ( std::chrono::steady_clock::now() < deadline )
    {
      if ( enteredSemaphore.try_acquire_for( std::chrono::milliseconds( 5 ) ) )
        return true;
    }
    return entered.load();
  }
};
using SharedSwipeRenderGate = std::shared_ptr<SwipeRenderGate>;

class SwipeBlockingRenderer : public QgsMapLayerRenderer
{
  public:
    SwipeBlockingRenderer( const QString &layerId, const SharedSwipeRenderGate &gate )
        : QgsMapLayerRenderer( layerId ), mGate( gate ) {}

    ~SwipeBlockingRenderer() override { mGate->releaseGate.release(); }

    QgsFeedback *feedback() const override { return &mFeedback; }

    bool render() override
    {
      mGate->entered.store( true );
      mGate->enteredSemaphore.release();
      while ( !mGate->releaseGate.try_acquire_for( std::chrono::milliseconds( 5 ) ) )
      {
        if ( mFeedback.isCanceled() )
        {
          mGate->canceledDuringRender.store( true );
          return false;
        }
      }
      return true;
    }

  private:
    SharedSwipeRenderGate mGate;
    mutable QgsFeedback mFeedback;
};

/// Minimal raster layer handing the blocking renderer to the render job;
/// adopted into the display view so removeLayer exercises the real path.
/// The source is a real (tiny) GeoTIFF: the raster prepare pipeline needs an
/// initialized renderer, which an invalid layer never builds.
class SwipeBlockingLayer : public QgsRasterLayer
{
  public:
    SwipeBlockingLayer()
        : QgsRasterLayer( syntheticSample( QStringLiteral( "samples/r6_swipe_blocking.tif" ) ),
                          QStringLiteral( "r6-swipe-compare" ) )
        , mGate( std::make_shared<SwipeRenderGate>() )
    {
      setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
    }

    QgsMapLayerRenderer *createMapRenderer( QgsRenderContext & ) override
    {
      return new SwipeBlockingRenderer( id(), mGate );
    }

    QgsRectangle extent() const override { return QgsRectangle( 0.0, 0.0, 10.0, 10.0 ); }

    SwipeRenderGate *gate() { return mGate.get(); }
    SharedSwipeRenderGate gateShared() { return mGate; }

  private:
    SharedSwipeRenderGate mGate;
};

} // namespace

TEST_CASE( "Removing a Display Layer settles the swipe tool's registered compare job first (#1389)",
           "[qgis_display_manager][r6][settlement]" ) {
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  canvas.resize(320, 240);
  canvas.setDestinationCrs(QgsCoordinateReferenceSystem(QStringLiteral("EPSG:4326")));
  canvas.setExtent(QgsRectangle(-1, -1, 11, 11));
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId =
      createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerRaster(dataManager);

  // A blocking-seam layer becomes the Display Layer: adoptLayer registers it
  // with the manager so removeLayer goes through the production settle path.
  auto *compareLayer = new SwipeBlockingLayer();
  layerStore.addMapLayer(compareLayer);
  const auto adopted = displayManager.adoptLayer(viewId, assetId, compareLayer);
  REQUIRE(adopted);

  SwipeMapTool tool(&canvas);
  tool.setCompareLayer(compareLayer);
  tool.activate(); // single deterministic render trigger

  const SharedSwipeRenderGate gate = compareLayer->gateShared();
  REQUIRE(compareLayer->gate()->waitEntered());
  REQUIRE(tool.hasPendingCompareRender());

  // The store removal inside removeLayer destroys the layer while the swipe
  // worker is parked INSIDE it. The settle (canvas external-job registry)
  // must join that worker first — the removal blocks until cancellation was
  // observed, and only then is the layer destroyed.
  const auto removed = displayManager.removeLayer(adopted.value());
  REQUIRE(removed);

  REQUIRE(gate->canceledDuringRender.load());
  REQUIRE_FALSE(tool.hasPendingCompareRender());
  CHECK(layerStore.count() == 0);
  CHECK(layerTree.findLayers().isEmpty());
  CHECK(dataManager.leaseCount(assetId) == 0);

  // Any late finished/deleteLater callbacks land inside the pumped wait.
  REQUIRE( sicnu_test::waitUntil(
      [ &tool ] { return !tool.hasPendingCompareRender(); }, 2000,
      [] { return "pending compare render cleared after deleteLater callbacks"; },
      [] { QCoreApplication::processEvents( QEventLoop::AllEvents, 10 ); } ) );
  tool.deactivate();
}

// ── R16-D T07: relocation vs edit sessions; typed visibility; piecewise ───

#include "app/display/piecewise_linear_enhancement.h"

#include <QPointer>

TEST_CASE( "Relocation defers while the layer holds an edit session (R16-D T07 WP-1)",
          "[qgis_display_manager][r16d_t07][relocate_editing]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId = createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerVector(dataManager);

  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  const DisplayLayerId layerId = added.value();
  auto *layer = qobject_cast<QgsVectorLayer *>(displayManager.mapLayer(layerId));
  REQUIRE(layer != nullptr);

  // Buffer an edit (no commit): the layer is mid-session.
  layer->startEditing();
  QgsFeature f(layer->fields());
  f.setGeometry(QgsGeometry::fromPointXY(QgsPointXY(1, 1)));
  REQUIRE(layer->addFeature(f));
  REQUIRE(layer->isEditable());
  REQUIRE(layer->isModified());

  QPointer<QgsVectorLayer> watched(layer);
  const QString qgisId = layer->id();

  // The asset changed under the session: the swap must DEFER, not destroy
  // the editing layer (buffered edits survive; the pointer stays valid).
  dataManager.notifyExternalContentChange(assetId);
  CHECK_FALSE(watched.isNull());
  if (!watched.isNull()) {
    CHECK(watched->isEditable());
    CHECK(watched->isModified());
  }

  // Retry while STILL editing keeps deferring (no data-loss window).
  displayManager.retryPendingRelocations(assetId);
  CHECK_FALSE(watched.isNull());

  // Session end (rollback = discard buffer): the shell's lease release calls
  // the same retry API (rollbackEdit emits no assetChanged) — the deferred
  // swap proceeds without a further asset change.
  layer->rollBack();
  displayManager.retryPendingRelocations(assetId);
  CHECK(watched.isNull());
  // The Display Layer identity survives with a fresh QGIS layer.
  QgsMapLayer *replacement = displayManager.mapLayer(layerId);
  REQUIRE(replacement != nullptr);
  CHECK(replacement->id() != qgisId);
}

TEST_CASE( "setLayerVisible fails typed when the tree node is missing (R16-D T07 WP-5)",
          "[qgis_display_manager][r16d_t07][visible]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager(&dataManager);
  const DisplayViewId viewId = createView(displayManager, canvas, layerTree, layerStore);
  const sicnu::data::AssetId assetId = registerVector(dataManager);
  const auto added = displayManager.addLayer(viewId, assetId);
  REQUIRE(added);
  const DisplayLayerId layerId = added.value();
  auto *layer = displayManager.mapLayer(layerId);
  REQUIRE(layer != nullptr);

  // A happy-path toggle still applies and succeeds.
  REQUIRE(displayManager.setLayerVisible(layerId, false));
  CHECK_FALSE(displayManager.isLayerVisible(layerId));
  REQUIRE(displayManager.setLayerVisible(layerId, true));
  CHECK(displayManager.isLayerVisible(layerId));

  // Remove the tree node out-of-band: the request cannot apply, so it must
  // FAIL typed — reporting success would let linked-visibility propagate a
  // state that was never applied.
  if (QgsLayerTreeLayer *node = layerTree.findLayer(layer->id()))
    if (QgsLayerTreeGroup *parent = qobject_cast<QgsLayerTreeGroup *>(node->parent()))
      parent->removeChildNode(node);
  const auto result = displayManager.setLayerVisible(layerId, true);
  REQUIRE_FALSE(result);
  CHECK(result.diagnostics().first().code ==
        QStringLiteral("display.layer_tree_node_missing"));
}

TEST_CASE( "PiecewiseLinearEnhancement bisection matches the linear-scan reference (R16-D T07 WP-7)",
          "[display][r16d_t07][piecewise]" )
{
  using rs::display::PiecewiseLinearEnhancement;
  using rs::display::ControlPoint;

  // 257 monotone points — the shape gamma/equalization curves inject.
  std::vector<ControlPoint> points;
  for (int i = 0; i <= 256; ++i)
    points.push_back(ControlPoint{ i * 8.0, i / 2.0 });

  // Linear-scan reference (the pre-bisection semantics).
  const auto reference = [ & ]( double v ) {
    if (v <= points.front().x)
      return static_cast<int>(std::lround(points.front().y));
    if (v >= points.back().x)
      return static_cast<int>(std::lround(points.back().y));
    for (size_t i = 0; i + 1 < points.size(); ++i) {
      if (v >= points[i].x && v <= points[i + 1].x) {
        const double t = (points[i + 1].x > points[i].x)
                           ? (v - points[i].x) / (points[i + 1].x - points[i].x) : 0.0;
        return static_cast<int>(std::lround(points[i].y + t * (points[i + 1].y - points[i].y)));
      }
    }
    return 0;
  };

  PiecewiseLinearEnhancement enhancement(Qgis::DataType::Float32, 0.0, 2048.0, points);
  for (double v = -10.0; v <= 2060.0; v += 0.37)
  {
    INFO("value " << v);
    CHECK(enhancement.enhance(v) == reference(v));
  }
  // Exact control points and segment midpoints.
  for (int i = 0; i <= 256; ++i) {
    CHECK(enhancement.enhance(i * 8.0) == reference(i * 8.0));
    CHECK(enhancement.enhance(i * 8.0 + 4.0) == reference(i * 8.0 + 4.0));
  }
}

TEST_CASE( "PiecewiseLinearEnhancement fallback remains finite for NaN input range",
          "[display][piecewise][nan]" )
{
  using rs::display::PiecewiseLinearEnhancement;

  const double nan = std::numeric_limits<double>::quiet_NaN();
  PiecewiseLinearEnhancement enhancement( Qgis::DataType::Float32, nan, nan, {} );
  CHECK( enhancement.enhance( 0.0 ) == 0 );
  CHECK( enhancement.enhance( 255.0 ) == 255 );
}
