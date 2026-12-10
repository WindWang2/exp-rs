/***************************************************************************
  tests/test_core_swarm_w5_07.cpp — Cluster W5-07 regression cases.

  Pins locally observable repairs from the layer-tree/layout/locator/map-renderer
  sweep cluster. Cases are intentionally small and deterministic; each name ends
  with the finding id it covers.
***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "layertree/qgslayertreecustomnode.h"
#include "layertree/qgslayertreegroup.h"
#include "layout/qgslayout.h"
#include "layout/qgslayoutitemlabel.h"
#include "layout/qgslayoutitemmarker.h"
#include "layout/qgslayoutitempicture.h"
#include "layout/qgslayoutitempolygon.h"
#include "layout/qgslayoutitempolyline.h"
#include "layout/qgslayoutitemmanualtable.h"
#include "layout/qgslayoutmodel.h"
#include "layout/qgslayouttable.h"
#include "locator/qgslocatorfilter.h"
#include "locator/qgslocatormodel.h"
#include "maprenderer/qgsmaprendererjob.h"
#include "qgsapplication.h"
#include "qgsproject.h"
#include "qgsreadwritecontext.h"

#include <QByteArray>
#include <QDomDocument>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QPointF>
#include <QPolygonF>
#include <QTemporaryDir>

#include <cmath>
#include <memory>

namespace
{
void ensureQgisApplication()
{
  static QgsApplication *application = [] {
    static int argc = 1;
    static char arg0[] = "test_core_swarm_w5_07";
    static char *argv[] = { arg0, nullptr };
    auto *app = new QgsApplication( argc, argv, false );
    QgsApplication::initQgis();
    return app;
  }();
  ( void ) application;
}

QDomElement layoutItemElement( QDomDocument &doc, const QString &extraAttribute, const QString &value )
{
  QDomElement element = doc.createElement( QStringLiteral( "LayoutItem" ) );
  element.setAttribute( QStringLiteral( "position" ), QStringLiteral( "0,0,mm" ) );
  element.setAttribute( QStringLiteral( "size" ), QStringLiteral( "10,10,mm" ) );
  element.setAttribute( extraAttribute, value );
  doc.appendChild( element );
  return element;
}
}

TEST_CASE( "layer tree custom-node null inputs are rejected safely [R1-core-P3-127]",
           "[core][w5_07][layertree]" )
{
  QgsLayerTreeGroup group( QStringLiteral( "root" ) );

  CHECK( group.insertCustomNode( 0, static_cast<QgsLayerTreeCustomNode *>( nullptr ) ) == nullptr );
  group.removeCustomNode( nullptr );
  CHECK( group.children().isEmpty() );
}

TEST_CASE( "marker XML rotation of zero resets a previous rotation [R1-core-P3-157]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QgsProject project;
  QgsLayout layout( &project );
  QgsLayoutItemMarker marker( &layout );
  QgsReadWriteContext context;

  QDomDocument first;
  REQUIRE( marker.readXml( layoutItemElement( first, QStringLiteral( "arrowRotation" ), QStringLiteral( "25" ) ), first, context ) );
  REQUIRE( marker.northArrowRotation() == 25.0 );

  QDomDocument second;
  REQUIRE( marker.readXml( layoutItemElement( second, QStringLiteral( "arrowRotation" ), QStringLiteral( "0" ) ), second, context ) );
  CHECK( marker.northArrowRotation() == 0.0 );
}

TEST_CASE( "picture XML rotation of zero resets a previous rotation [R1-core-P3-158]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QgsProject project;
  QgsLayout layout( &project );
  QgsLayoutItemPicture picture( &layout );
  QgsReadWriteContext context;

  QDomDocument first;
  REQUIRE( picture.readXml( layoutItemElement( first, QStringLiteral( "pictureRotation" ), QStringLiteral( "25" ) ), first, context ) );
  REQUIRE( picture.pictureRotation() == 25.0 );

  QDomDocument second;
  REQUIRE( picture.readXml( layoutItemElement( second, QStringLiteral( "pictureRotation" ), QStringLiteral( "0" ) ), second, context ) );
  CHECK( picture.pictureRotation() == 0.0 );
}

TEST_CASE( "an empty layout polygon has an empty clip path [R1-core-P3-162]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QgsProject project;
  QgsLayout layout( &project );
  QgsLayoutItemPolygon polygon( &layout );

  CHECK( polygon.clipPath().isNull() );
}

TEST_CASE( "an SVG marker without a viewBox keeps finite bounds [R1-core-P3-163]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "noviewbox.svg" ) );
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  file.write( QByteArrayLiteral( "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"10\" height=\"10\"><path d=\"M0 0L10 10\"/></svg>" ) );
  file.close();

  QgsProject project;
  QgsLayout layout( &project );
  QgsLayoutItemPolyline line( QPolygonF{ QPointF( 0, 0 ), QPointF( 10, 10 ) }, &layout );
  line.setStartSvgMarkerPath( path );

  CHECK( std::isfinite( line.boundingRect().width() ) );
  CHECK( std::isfinite( line.boundingRect().height() ) );
}

TEST_CASE( "layout item reordering tolerates an empty scene list [R1-core-P3-161]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QgsProject project;
  QgsLayout layout( &project );
  QgsLayoutModel model( &layout );
  QgsLayoutItemLabel item( &layout );

  CHECK_FALSE( model.reorderItemUp( &item ) );
  CHECK_FALSE( model.reorderItemDown( &item ) );
}

TEST_CASE( "multiframe removal rejects negative frame indices [R1-core-P3-167]",
           "[core][w5_07][layout]" )
{
  ensureQgisApplication();
  QgsProject project;
  QgsLayout layout( &project );
  auto table = std::make_unique<QgsLayoutItemManualTable>( &layout );

  table->removeFrame( -1 );
  CHECK( table->frameCount() == 0 );
  layout.removeMultiFrame( table.get() );
}

TEST_CASE( "locator model ignores results without an originating filter [R1-core-P3-174]",
           "[core][w5_07][locator]" )
{
  QgsLocatorModel model;
  QgsLocatorResult result;
  result.displayString = QStringLiteral( "orphan" );

  model.addResult( result );
  CHECK( model.rowCount() == 0 );
}

TEST_CASE( "layer render job move construction transfers the mask painter [R1-core-P3-169]",
           "[core][w5_07][maprenderer]" )
{
  QImage image( 4, 4, QImage::Format_ARGB32 );
  LayerRenderJob source;
  source.maskPainter = std::make_unique<QPainter>( &image );

  LayerRenderJob moved( std::move( source ) );
  CHECK( moved.maskPainter != nullptr );
  CHECK( source.maskPainter == nullptr );
}
