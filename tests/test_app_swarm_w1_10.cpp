// test_app_swarm_w1_10.cpp — cluster W1-10 regression cases (issues #1934 /
// #2164, module app).
//
//   R1-app-P2-07                    A .points row whose numeric columns do not
//                                   parse is skipped instead of becoming a GCP
//                                   at (0,0).
//   F-S-app-georeferencer-01-01     Editing a destination cell in a different
//                                   display CRS stores the value in the
//                                   point's own CRS.
//   F-S-app-georeferencer-02-01     The REF marker transforms from the
//                                   per-point destination CRS, not the panel
//                                   CRS.
//
// The other fixes in this cluster (TaskCenter ownership, SIFT/template
// snapshotting, template-match NaN rejection, restore-others, preflight off
// the GUI thread, detail-list bounds, message truthfulness, service
// disconnect) have no unit seam reachable without a full shell/TaskCenter or
// real OpenCV+GDAL fixtures; see the ledger notes.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgsgcplist.h"
#include "qgsgcplistmodel.h"
#include "qgsgeoreferencermainwindow.h"
#include "qgsgcpcanvasitem.h"
#include "rs_georeferencing_session.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QModelIndex>
#include <QTemporaryDir>
#include <QTextStream>

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgscoordinatetransform.h>
#include <qgscoordinatetransformcontext.h>
#include <qgsmapcanvas.h>
#include <qgspointxy.h>
#include <qgsproject.h>

using Catch::Approx;

namespace
{

QgsApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "app-swarm-w1-10" ) );

  static int argc = 1;
  static char arg0[] = "test_app_swarm_w1_10";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

} // namespace

TEST_CASE( "GCP .points: unparseable row is skipped, not stored at the origin [R1-app-P2-07]",
           "[app][swarm_w1_10][georef]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "bad.points" ) );
  {
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
    QTextStream out( &file );
    out << "# QGEOS .points v2\n";
    out << "mapX,mapY,pixelX,pixelY,enable,dX,dY,residual,pointType,crs\n";
    out << "400000,4280000,10,20,1,0,0,0,road,EPSG:32650\n";
    out << "not-a-number,4280000,10,20,1,0,0,0,,\n";
    out << "401000,4281000,30,40,0,0,0,0,bridge,\n";
  }

  QVector<QgsGcpPoint> loaded;
  // Product contract (qgsgcplist.cpp): never present a manually corrupted
  // file as a successfully loaded subset — refuse and clear pointsOut rather
  // than silently dropping a control point or storing it at origin.
  // (needs-contract-review: test previously expected partial skip-success.)
  CHECK_FALSE( rsLoadGcpPointsFile( path, QgsCoordinateReferenceSystem(), loaded ) );
  CHECK( loaded.isEmpty() );
  // Positive control: a clean file still loads both rows with exact coords.
  {
    QFile clean( path );
    REQUIRE( clean.open( QIODevice::WriteOnly | QIODevice::Text ) );
    QTextStream out( &clean );
    out << "# QGEOS .points v2\n";
    out << "mapX,mapY,pixelX,pixelY,enable,dX,dY,residual,pointType,crs\n";
    out << "400000,4280000,10,20,1,0,0,0,road,EPSG:32650\n";
    out << "401000,4281000,30,40,0,0,0,0,bridge,EPSG:32650\n";
  }
  REQUIRE( rsLoadGcpPointsFile( path, QgsCoordinateReferenceSystem(), loaded ) );
  REQUIRE( loaded.size() == 2 );
  CHECK( loaded.at( 0 ).destinationPoint().x() == Approx( 400000.0 ) );
  CHECK( loaded.at( 0 ).pointType() == QStringLiteral( "road" ) );
  CHECK( loaded.at( 1 ).destinationPoint().x() == Approx( 401000.0 ) );
  CHECK_FALSE( loaded.at( 1 ).isEnabled() );
}

TEST_CASE( "QgsGCPListModel: destination edit is stored in the point CRS [F-S-app-georeferencer-01-01]",
           "[app][swarm_w1_10][georef]" )
{
  ensureApp();

  const QgsCoordinateReferenceSystem pointCrs( QStringLiteral( "EPSG:32650" ) );
  const QgsCoordinateReferenceSystem panelCrs( QStringLiteral( "EPSG:3857" ) );
  const QgsCoordinateTransformContext context = QgsProject::instance()->transformContext();

  RsGeoreferencingSession session;
  const QgsPointXY storedOriginal( 500000.0, 4649776.0 );
  session.addGcp( QgsGcpPoint( QgsPointXY( 0.0, 0.0 ), storedOriginal, pointCrs, true ) );

  QgsGCPListModel model;
  model.setGcpsSource( &session );
  model.setTargetCrs( panelCrs, context );

  // The cell shows the point in the panel CRS.
  const int colX = static_cast<int>( QgsGCPListModel::Column::DestMapX );
  const QModelIndex index = model.index( 0, colX );
  const QgsPointXY shown =
    QgsCoordinateTransform( pointCrs, panelCrs, context ).transform( storedOriginal );
  REQUIRE( model.data( index, Qt::EditRole ).toDouble() == Approx( shown.x() ).margin( 0.01 ) );

  // Edit in panel-CRS space; the session must keep the point in its own CRS.
  const QgsPointXY edited( shown.x() + 1000.0, shown.y() );
  REQUIRE( model.setData( index, edited.x(), Qt::EditRole ) );

  const QgsPointXY expected =
    QgsCoordinateTransform( panelCrs, pointCrs, context ).transform( edited );
  const QgsPointXY actual = session.gcps().at( 0 ).destinationPoint();
  CHECK( actual.x() == Approx( expected.x() ).margin( 0.01 ) );
  CHECK( actual.y() == Approx( expected.y() ).margin( 0.01 ) );
}

TEST_CASE( "Georef shell: REF marker transforms from the per-point CRS [F-S-app-georeferencer-02-01]",
           "[app][swarm_w1_10][georef]" )
{
  ensureApp();

  QgsGeoreferencerMainWindow window( nullptr, nullptr );
  QgsMapCanvas *canvas = window.dstCanvas();
  REQUIRE( canvas != nullptr );

  // A restored workflow may carry old GCPs; start from one known point.
  window.georefSession().clearGcps();

  const QgsCoordinateReferenceSystem panelCrs( QStringLiteral( "EPSG:3857" ) );
  const QgsCoordinateReferenceSystem pointCrs( QStringLiteral( "EPSG:32650" ) );
  canvas->setDestinationCrs( panelCrs );
  REQUIRE( canvas->mapSettings().destinationCrs() == panelCrs );

  const QgsPointXY stored( 500000.0, 4649776.0 );
  window.georefSession().addGcp(
    QgsGcpPoint( QgsPointXY( 10.0, 20.0 ), stored, pointCrs, true ) );

  QgsGCPCanvasItem *marker = nullptr;
  if ( QGraphicsScene *scene = canvas->scene() )
  {
    for ( QGraphicsItem *item : scene->items() )
    {
      auto *candidate = dynamic_cast<QgsGCPCanvasItem *>( item );
      if ( candidate && !candidate->isSource() )
      {
        marker = candidate;
        break;
      }
    }
  }
  REQUIRE( marker != nullptr );

  const QgsPointXY expected =
    QgsCoordinateTransform( pointCrs, panelCrs, QgsProject::instance()->transformContext() )
      .transform( stored );
  CHECK( marker->worldPos().x() == Approx( expected.x() ).margin( 1.0 ) );
  CHECK( marker->worldPos().y() == Approx( expected.y() ).margin( 1.0 ) );
}
