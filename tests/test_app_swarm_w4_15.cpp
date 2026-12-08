// test_app_swarm_w4_15.cpp — cluster W4-15 regression cases (module app).
#include <catch2/catch_test_macros.hpp>

#include "active_view_host.h"
#include "app_paths.h"
#include "log_panel.h"
#include "plugin_shell_ui.h"
#include "qgsfixattributedialog.h"

#include "app/display/qgis_display_manager.h"
#include "data/data_manager.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QMenu>
#include <QPointer>
#include <QTextEdit>

#include <qgsapplication.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgslayertree.h>
#include <qgslayertreemodel.h>
#include <qgslayertreeview.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayerstore.h>
#include <qgsproject.h>
#include <qgsrectangle.h>
#include <qgsvectorlayer.h>

#include <memory>

namespace
{

QgsApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "app-swarm-w4-15" ) );
  static int argc = 1;
  static char arg0[] = "test_app_swarm_w4_15";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

QgsVectorLayer *makePointLayer( const QString &name )
{
  auto *layer = new QgsVectorLayer( QStringLiteral( "Point?crs=EPSG:4326&field=id:integer" ),
                                    name, QStringLiteral( "memory" ) );
  QgsFeature f( layer->fields() );
  f.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 10.0, 20.0 ) ) );
  f.setAttribute( 0, 1 );
  layer->dataProvider()->addFeature( f );
  layer->updateExtents();
  return layer;
}

} // namespace

TEST_CASE( "AppPaths: executable bin directories resolve to their install prefix [F-S-app-01-04]",
           "[app][swarm_w4_15][paths]" )
{
  const QString prefix = QDir::cleanPath( QStringLiteral( "/tmp/sicnu-prefix" ) );
  CHECK( AppPaths::prefixPathForApplicationDir( prefix + QStringLiteral( "/bin" ) ) == prefix );
  CHECK( AppPaths::prefixPathForApplicationDir( prefix ) == prefix );
}

TEST_CASE( "LogPanel: message tags are HTML escaped [F-S-app-01-03]",
           "[app][swarm_w4_15][log]" )
{
  ensureApp();
  LogPanel panel;
  panel.show();
  panel.logMessage( QStringLiteral( "plain message" ),
                    QStringLiteral( "<b>injected</b>" ),
                    Qgis::MessageLevel::Info );
  QCoreApplication::processEvents();
  auto *text = panel.findChild<QTextEdit *>();
  REQUIRE( text != nullptr );
  CHECK( text->toHtml().contains( QStringLiteral( "&lt;b&gt;injected&lt;/b&gt;" ) ) );
  CHECK( !text->toHtml().contains( QStringLiteral( "<b>injected</b>:" ) ) );
}

TEST_CASE( "plugin shell ui: repeated action attachments retain every batch for release [R1-app-P3-63]",
           "[app][swarm_w4_15][plugin-ui]" )
{
  ensureApp();
  QMenu menu;
  ExprsPluginShellUi shell( nullptr, &menu );
  QPointer<QAction> first = new QAction( QStringLiteral( "first" ) );
  QPointer<QAction> second = new QAction( QStringLiteral( "second" ) );

  shell.attachMenuActions( QStringLiteral( "plugin" ), { first } );
  shell.attachMenuActions( QStringLiteral( "plugin" ), { second } );
  CHECK( shell.menuActionsFor( QStringLiteral( "plugin" ) ).size() == 2 );

  shell.releaseUi( QStringLiteral( "plugin" ) );
  QCoreApplication::processEvents();
  CHECK( first.isNull() );
  CHECK( second.isNull() );
}

TEST_CASE( "fix attribute dialog: empty feature input closes without dereferencing end [R1-app-P3-70]",
           "[app][swarm_w4_15][fix-attributes]" )
{
  ensureApp();
  std::unique_ptr<QgsVectorLayer> layer( makePointLayer( QStringLiteral( "fix-dialog-layer" ) ) );
  QgsFeatureList features;
  QgsFixAttributeDialog dialog( layer.get(), features );
  QCoreApplication::processEvents();
  CHECK( dialog.result() == QgsFixAttributeDialog::PasteValid );
}

TEST_CASE( "ActiveViewHost: layer zoom commands target the active canvas [F-S-app-01-02]",
           "[app][swarm_w4_15][active-view]" )
{
  ensureApp();

  QgsMapCanvas canvasA;
  QgsMapCanvas canvasB;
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
  canvasA.setExtent( QgsRectangle( 0.0, 0.0, 1.0, 1.0 ) );
  canvasB.setExtent( QgsRectangle( 0.0, 0.0, 1.0, 1.0 ) );

  sicnu::data::DataManager dataManager;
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

  ActiveViewHost host( &canvasA, &viewA, nullptr, &dataManager, &displayManager,
                       createdA.value(), nullptr );
  REQUIRE( host.setActiveViewId( createdB.value() ) );
  std::unique_ptr<QgsVectorLayer> layer( makePointLayer( QStringLiteral( "zoom-target" ) ) );

  const QgsRectangle beforeA = canvasA.extent();
  const QgsRectangle beforeB = canvasB.extent();
  host.zoomToLayer( layer.get() );

  CHECK( canvasB.extent() != beforeB );
  CHECK( canvasA.extent() == beforeA );
}
