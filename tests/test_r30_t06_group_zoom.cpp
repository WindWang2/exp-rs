// test_r30_t06_group_zoom.cpp — R30-T06 / F1 (WP02)
//
// The layer-tree "Zoom to Group" action must be bound to the LIVE active
// canvas and be honestly unavailable when the group cannot be zoomed to.
// Baseline defect: src/app/layer_tree_menu.cpp:95 called
//   defActions->actionZoomToGroup( nullptr )
// and QGIS stores that raw canvas pointer in QAction::data. Triggering it on
// any group with a spatial layer dereferences canvas->mapSettings()
// (qgslayertreeviewdefaultactions.cpp:435/445) — a real null dereference;
// an empty / non-spatial group silently does nothing, and a canvas deleted
// while the menu was open leaves a dangling void* (use-after-free).
//
// RED stage: state assertions only (enabled / tooltip / statusTip). They fail
// on the baseline WITHOUT crashing the test process (triggering the stock
// action would SIGSEGV). After the production fix a behaviour assertion on
// the resulting canvas extent is added, so the test verifies a real outcome
// rather than a source string.
#include <catch2/catch_test_macros.hpp>
#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

#include <QAbstractProxyModel>
#include <QAction>
#include <QMenu>
#include <QString>

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgslayertreemodel.h>
#include <qgslayertreeview.h>
#include <qgsmapcanvas.h>
#include <qgspointxy.h>
#include <qgsproject.h>
#include <qgsrectangle.h>
#include <qgsvectorlayer.h>

#include <qgsmaplayerstore.h>

#include "app/active_view_host.h"
#include "app/layer_tree_menu.h"
#include "app/display/qgis_display_manager.h"
#include "data/data_manager.h"

#include <cmath>
#include <memory>

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  qputenv( "QT_QPA_PLATFORM", QByteArrayLiteral( "offscreen" ) );
  static int argc = 1;
  static char applicationName[] = "test_r30_t06_group_zoom";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

struct Fixture
{
  QgsMapCanvas canvas;
  QgsLayerTree tree;
  QgsLayerTreeModel model;
  QgsLayerTreeView view;
  ActiveViewHost *host = nullptr;
  std::unique_ptr<QMenu> menu;

  Fixture()
    : model( &tree )
  {
    canvas.resize( 800, 600 );
    canvas.setDestinationCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
    view.setModel( &model );
    host = new ActiveViewHost( &canvas, &view, nullptr, nullptr, nullptr,
                               sicnu::display::DisplayViewId(), nullptr );
  }

  ~Fixture()
  {
    menu.reset();
    delete host;
    QgsProject::instance()->clear();
  }
};

QAction *zoomActionFor( QgsLayerTreeView &view, QgsLayerTreeModel &model,
                        ActiveViewHost *host, QgsLayerTreeGroup *group,
                        std::unique_ptr<QMenu> &menuStore )
{
  const QModelIndex source = model.node2index( group );
  REQUIRE( source.isValid() );
  // QgsLayerTreeView::setModel wraps the tree model in a proxy; the current
  // index lives in proxy coordinates (same rule as test_r22_workbench_view_tree).
  auto *proxy = qobject_cast<QAbstractProxyModel *>( view.model() );
  REQUIRE( proxy != nullptr );
  const QModelIndex index = proxy->mapFromSource( source );
  REQUIRE( index.isValid() );
  view.setCurrentIndex( index );
  REQUIRE( view.index2node( view.currentIndex() ) == group );

  LayerTreeMenuProvider provider( &view, host, nullptr );
  menuStore.reset( provider.createContextMenu() );
  REQUIRE( menuStore != nullptr );
  for ( QAction *action : menuStore->actions() )
  {
    QString text = action->text();
    text.remove( QLatin1Char( '&' ) );
    if ( text.contains( QStringLiteral( "Zoom to Group" ), Qt::CaseInsensitive ) )
      return action;
  }
  return nullptr;
}

QAction *zoomActionFor( Fixture &fixture, QgsLayerTreeGroup *group )
{
  return zoomActionFor( fixture.view, fixture.model, fixture.host, group, fixture.menu );
}

} // namespace

TEST_CASE( "R30-T06 F1: an empty group is not zoomable and explains why",
           "[r30_t06][group_zoom][f1]" )
{
  ensureQgisApplication();
  Fixture fixture;
  QgsLayerTreeGroup *group = fixture.tree.addGroup( QStringLiteral( "Empty group" ) );
  REQUIRE( group != nullptr );
  REQUIRE( group->findLayers().isEmpty() );

  QAction *zoom = zoomActionFor( fixture, group );
  REQUIRE( zoom != nullptr );
  // Baseline: the stock QGIS action is enabled with no explanation at all.
  CHECK_FALSE( zoom->isEnabled() );
  CHECK_FALSE( zoom->toolTip().isEmpty() );
  CHECK_FALSE( zoom->statusTip().isEmpty() );
}

TEST_CASE( "R30-T06 F1: a non-spatial attribute-table group is not zoomable",
           "[r30_t06][group_zoom][f1]" )
{
  ensureQgisApplication();
  Fixture fixture;
  auto *table = new QgsVectorLayer( QStringLiteral( "None?crs=EPSG:4326" ),
                                    QStringLiteral( "table" ), QStringLiteral( "memory" ) );
  REQUIRE( table->isValid() );
  REQUIRE( table->geometryType() == Qgis::GeometryType::Null );
  QgsProject::instance()->addMapLayer( table, false );
  QgsLayerTreeGroup *group = fixture.tree.addGroup( QStringLiteral( "Tables" ) );
  group->addLayer( table );
  REQUIRE( group->findLayers().size() == 1 );

  QAction *zoom = zoomActionFor( fixture, group );
  REQUIRE( zoom != nullptr );
  CHECK_FALSE( zoom->isEnabled() );
  CHECK_FALSE( zoom->toolTip().isEmpty() );
}

TEST_CASE( "R30-T06 F1: a spatial group targets and names the active canvas",
           "[r30_t06][group_zoom][f1]" )
{
  ensureQgisApplication();
  Fixture fixture;
  auto *points = new QgsVectorLayer( QStringLiteral( "Point?crs=EPSG:4326" ),
                                     QStringLiteral( "points" ), QStringLiteral( "memory" ) );
  REQUIRE( points->isValid() );
  QgsFeature first( points->fields() );
  first.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 10.0, 20.0 ) ) );
  QgsFeature second( points->fields() );
  second.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 30.0, 40.0 ) ) );
  QgsFeatureList features{ first, second }; // addFeatures takes a non-const lvalue ref
  REQUIRE( points->dataProvider()->addFeatures( features ) );
  points->updateExtents();
  QgsProject::instance()->addMapLayer( points, false );
  QgsLayerTreeGroup *group = fixture.tree.addGroup( QStringLiteral( "Spatial" ) );
  group->addLayer( points );
  REQUIRE( group->findLayers().size() == 1 );
  REQUIRE_FALSE( points->extent().isNull() );

  QAction *zoom = zoomActionFor( fixture, group );
  REQUIRE( zoom != nullptr );
  CHECK( zoom->isEnabled() );
  // Baseline: no tooltip / statusTip at all — the user cannot tell which
  // canvas the action will touch, nor that a null canvas was wired.
  CHECK_FALSE( zoom->toolTip().isEmpty() );
  CHECK( zoom->toolTip().contains( QStringLiteral( "active map canvas" ), Qt::CaseInsensitive ) );

  // GREEN behaviour: actually TRIGGER the action and verify the ACTIVE
  // canvas was fitted to the group's real extent. On the baseline this would
  // dereference a null canvas (qgslayertreeviewdefaultactions.cpp:435), so
  // this assertion is only safe with the production fix in place.
  const QgsRectangle before = fixture.canvas.extent();
  zoom->trigger();
  const QgsRectangle after = fixture.canvas.extent();
  const QgsPointXY center = after.center();
  CHECK( std::abs( center.x() - 20.0 ) < 0.5 ); // midpoint of (10,30)
  CHECK( std::abs( center.y() - 30.0 ) < 0.5 ); // midpoint of (20,40)
  CHECK( after.width() >= 20.0 );               // 5% margin, then aspect-rebuffer
  CHECK( after.height() >= 20.0 );
  CHECK( after.width() > before.width() );
}

TEST_CASE( "R30-T06 F1: the pure group extent projection refuses unusable inputs",
           "[r30_t06][group_zoom][f1][projection]" )
{
  ensureQgisApplication();
  Fixture fixture;
  QgsLayerTreeGroup *group = fixture.tree.addGroup( QStringLiteral( "Empty" ) );
  QString reason;

  // Null canvas / null group are honest refusals, never dereferences.
  CHECK( LayerTreeMenuProvider::groupZoomExtent( nullptr, group, &reason ).isNull() );
  CHECK_FALSE( reason.isEmpty() );
  reason.clear();
  CHECK( LayerTreeMenuProvider::groupZoomExtent( &fixture.canvas, nullptr, &reason ).isNull() );
  CHECK_FALSE( reason.isEmpty() );
  reason.clear();
  CHECK( LayerTreeMenuProvider::groupZoomExtent( &fixture.canvas, group, &reason ).isNull() );
  CHECK( reason.contains( QStringLiteral( "empty" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "R30-T06 F1: the active canvas follows the active Display View",
           "[r30_t06][group_zoom][f1][multiview]" )
{
  ensureQgisApplication();
  // R1 / P1-3: mapCanvas() is the fixed main canvas, but setExtent() and the
  // host's other view operations resolve the LIVE active view. Group zoom
  // must use that same resolution or a secondary view silently zooms the
  // wrong canvas.
  sicnu::data::DataManager dataManager;
  QgsMapCanvas canvasA;
  QgsMapCanvas canvasB;
  // Stores are declared before the trees so every tree node pointing at an
  // owned layer is destroyed before the store deletes that layer.
  QgsMapLayerStore storeA;
  QgsMapLayerStore storeB;
  QgsLayerTree treeA;
  QgsLayerTree treeB;
  QgsLayerTreeModel modelA( &treeA );
  QgsLayerTreeModel modelB( &treeB );
  QgsLayerTreeView viewA;
  QgsLayerTreeView viewB;
  viewA.setModel( &modelA );
  viewB.setModel( &modelB );
  canvasA.resize( 800, 600 );
  canvasB.resize( 800, 600 );
  canvasA.setDestinationCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  canvasB.setDestinationCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  canvasA.setExtent( QgsRectangle( 0.0, 0.0, 1.0, 1.0 ) );
  canvasB.setExtent( QgsRectangle( 0.0, 0.0, 1.0, 1.0 ) );
  QgsLayerTreeGroup *groupA = treeA.addGroup( QStringLiteral( "View A" ) );
  REQUIRE( groupA != nullptr );
  sicnu::display::QgisDisplayManager displayManager( &dataManager );

  sicnu::display::DisplayViewSpec specA;
  specA.canvas = &canvasA;
  specA.layerTree = &treeA;
  specA.layerStore = &storeA;
  const auto createdA = displayManager.createView( specA );
  REQUIRE( createdA );
  sicnu::display::DisplayViewSpec specB;
  specB.canvas = &canvasB;
  specB.layerTree = &treeB;
  specB.layerStore = &storeB;
  const auto createdB = displayManager.createView( specB );
  REQUIRE( createdB );

  const sicnu::display::DisplayViewId viewAId = createdA.value();
  const sicnu::display::DisplayViewId viewBId = createdB.value();
  ActiveViewHost host( &canvasA, &viewA, nullptr, &dataManager, &displayManager,
                       viewAId, nullptr );
  REQUIRE( host.setActiveViewId( viewAId ) );
  CHECK( host.activeMapCanvas() == &canvasA );
  CHECK( host.mapCanvas() == &canvasA ); // legacy accessor stays stable

  auto *points = new QgsVectorLayer( QStringLiteral( "Point?crs=EPSG:4326" ),
                                     QStringLiteral( "points-b" ), QStringLiteral( "memory" ) );
  REQUIRE( points->isValid() );
  QgsFeature first( points->fields() );
  first.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 10.0, 20.0 ) ) );
  QgsFeature second( points->fields() );
  second.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 30.0, 40.0 ) ) );
  QgsFeatureList features{ first, second };
  REQUIRE( points->dataProvider()->addFeatures( features ) );
  points->updateExtents();
  storeB.addMapLayer( points );
  QgsLayerTreeGroup *groupB = treeB.addGroup( QStringLiteral( "View B spatial" ) );
  REQUIRE( groupB != nullptr );
  groupB->addLayer( points );

  REQUIRE( host.setActiveViewId( viewBId ) );
  CHECK( host.activeMapCanvas() == &canvasB );
  CHECK( host.mapCanvas() == &canvasA ); // unchanged: why the fix is needed

  // Drive the REAL menu action through view B's tree. If the provider uses
  // the host's fixed main canvas instead of activeMapCanvas(), canvas A moves
  // here and this regression is invisible to the accessor assertions above.
  std::unique_ptr<QMenu> menu;
  QAction *zoom = zoomActionFor( viewB, modelB, &host, groupB, menu );
  REQUIRE( zoom != nullptr );
  REQUIRE( zoom->isEnabled() );
  const QgsRectangle originalA = canvasA.extent();
  const QgsRectangle originalB = canvasB.extent();
  zoom->trigger();
  const QgsRectangle zoomedB = canvasB.extent();
  CHECK( zoomedB != originalB );
  CHECK( canvasA.extent() == originalA );
  CHECK( std::abs( zoomedB.center().x() - 20.0 ) < 0.5 );
  CHECK( std::abs( zoomedB.center().y() - 30.0 ) < 0.5 );
}
