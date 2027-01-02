// tests/test_mixed_swarm_w5_26.cpp
//
// Source-contract regression coverage for residual issue-sweep cluster W5-26.
// These needles pin the exact repaired guards, arithmetic, ownership-ordering
// assumptions, and hygiene cleanups in vendored QGIS core/gui code without
// requiring network services or raster/vector fixtures.

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readRepoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    // X-TE-01-F01: fail closed — an unreadable repo file used to yield an
    // empty string, which passes every negative-assertion pin
    // (REQUIRE(!contains)) and fails every positive one in confusing ways.
    FAIL( "readRepoText cannot open repo file: " + relativePath.toStdString() );
    return {};
  }
  return QString::fromUtf8( file.readAll() );
}

void requireContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( text.contains( needle ) );
}

void requireNotContains( const QString &text, const QString &needle )
{
  INFO( needle.toStdString() );
  REQUIRE( !text.contains( needle ) );
}
} // namespace

TEST_CASE( "legend opacity scaling dpi fallback and progress use rounded floating point math [R1-core-P3-125][R1-core-P3-126][R1-core-P3-130]", "[core][w5_26][legend]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/layertree/qgslayertreemodellegendnode.cpp" ) );
  requireContains( source, QStringLiteral( "opacity = static_cast<int>( std::round( 255 * layer->opacity() ) );" ) );
  requireContains( source, QStringLiteral( "const int imageDotsPerMeterX = image.dotsPerMeterX();" ) );
  requireContains( source, QStringLiteral( "imageDotsPerMeterX > 0 ? 1000. / imageDotsPerMeterX : 25.4 / 96.0" ) );
  requireContains( source, QStringLiteral( "std::round( 100.0 * static_cast< double >( cur ) / static_cast< double >( tot ) )" ) );
  requireNotContains( source, QStringLiteral( "std::round( 100 * cur / tot )" ) );
}

TEST_CASE( "auth and annotation misc cleanup removes shadowing fallout duplicate includes and stray statements [R1-core-P3-19]", "[core][w5_26][auth][annotations]" )
{
  const QString certUtils = readRepoText( QStringLiteral( "src/core/auth/qgsauthcertutils.cpp" ) );
  requireContains( certUtils, QStringLiteral( "const QCA::Certificate *effectiveCert = acert.isNull() ? &convertedCert : &acert;" ) );

  const QString methodRegistry = readRepoText( QStringLiteral( "src/core/auth/qgsauthmethodregistry.cpp" ) );
  CHECK( methodRegistry.count( QStringLiteral( "#include <QString>" ) ) == 1 );

  const QString polygonItem = readRepoText( QStringLiteral( "src/core/annotations/qgsannotationpolygonitem.cpp" ) );
  requireNotContains( polygonItem, QStringLiteral( "item->copyCommonProperties( this );\n  ;\n  return item.release();" ) );

  const QString htmlAnnotation = readRepoText( QStringLiteral( "src/core/annotations/qgshtmlannotation.cpp" ) );
  requireContains( htmlAnnotation, QStringLiteral( "                              qgshtmlannotation.cpp" ) );

  const QString rectItem = readRepoText( QStringLiteral( "src/core/annotations/qgsannotationrectitem.cpp" ) );
  CHECK( rectItem.count( QStringLiteral( "const double xMin = std::min( { topLeft.x(), topRight.x(), bottomLeft.x(), bottomRight.x() } );" ) ) == 2 );
  const QString markerItem = readRepoText( QStringLiteral( "src/core/annotations/qgsannotationmarkeritem.cpp" ) );
  requireContains( markerItem, QStringLiteral( "const QgsRectangle boundsMapUnits = QgsRectangle( xMin, yMin, xMax, yMax );" ) );
}

TEST_CASE( "copc memory and arcgis provider collection guards are explicit [R1-core-P3-318]", "[core][w5_26][providers]" )
{
  const QString copc = readRepoText( QStringLiteral( "src/core/providers/copc/qgscopcprovider.cpp" ) );
  requireContains( copc, QStringLiteral( "if ( !metadata )" ) );
  requireContains( copc, QStringLiteral( "QgsDebugError( u\"COPC provider metadata is not available\"_s );" ) );

  const QString memory = readRepoText( QStringLiteral( "src/core/providers/memory/qgsmemoryfeatureiterator.cpp" ) );
  requireContains( memory, QStringLiteral( "QgsSpatialIndex copy construction shares the implicitly shared implementation; non-const access detaches copy-on-write." ) );
  requireNotContains( memory, QStringLiteral( "// just shallow copy" ) );

  const QString arcgis = readRepoText( QStringLiteral( "src/core/providers/arcgis/qgsarcgisrestutils.cpp" ) );
  requireContains( arcgis, QStringLiteral( "const double scaledBreakpoint = maxValue != minValue ? ( breakpoint - minValue ) / ( maxValue - minValue ) : 0.0;" ) );
}

TEST_CASE( "vector tile feature ids mix complete feature layer and tile identity [R1-core-P3-662]", "[core][w5_26][vectortile]" )
{
  const QString decoder = readRepoText( QStringLiteral( "src/core/vectortile/qgsvectortilemvtdecoder.cpp" ) );
  requireContains( decoder, QStringLiteral( "quint64 mixVectorTileFeatureIdComponent( quint64 value )" ) );
  requireContains( decoder, QStringLiteral( "qint64 vectorTileFeatureId( int featureNum, int layerNum, const QgsTileXYZ &tileID )" ) );
  requireContains( decoder, QStringLiteral( "const QgsFeatureId fid = vectorTileFeatureId( featureNum, layerNum, mTileID );" ) );
  requireNotContains( decoder, QStringLiteral( "fid |= ( layerNum & 0xff ) << 24;" ) );
  requireNotContains( decoder, QStringLiteral( "& 0xff ) << 32" ) );
  requireNotContains( decoder, QStringLiteral( "& 0xff ) << 40" ) );
}

TEST_CASE( "geometry cosmetic contracts use clean statements includes and file comments [R1-core-P3-87]", "[core][w5_26][geometry]" )
{
  const QString collection = readRepoText( QStringLiteral( "src/core/geometry/qgsgeometrycollection.h" ) );
  requireNotContains( collection, QStringLiteral( "return false;;" ) );

  const QString utils = readRepoText( QStringLiteral( "src/core/geometry/qgsgeometryutils.h" ) );
  CHECK( utils.count( QStringLiteral( "#include \"qgsgeometryutils_base.h\"" ) ) == 1 );

  const QString pointCpp = readRepoText( QStringLiteral( "src/core/geometry/qgspoint.cpp" ) );
  requireContains( pointCpp, QStringLiteral( "                         qgspoint.cpp" ) );
  const QString pointHeader = readRepoText( QStringLiteral( "src/core/geometry/qgspoint.h" ) );
  requireContains( pointHeader, QStringLiteral( "                         qgspoint.h" ) );
  const QString surface = readRepoText( QStringLiteral( "src/core/geometry/qgssurface.cpp" ) );
  requireContains( surface, QStringLiteral( "                         qgssurface.cpp" ) );
  const QString sfcgalCpp = readRepoText( QStringLiteral( "src/core/geometry/qgssfcgalgeometry.cpp" ) );
  requireContains( sfcgalCpp, QStringLiteral( "                         qgssfcgalgeometry.cpp" ) );
  const QString sfcgalHeader = readRepoText( QStringLiteral( "src/core/geometry/qgssfcgalgeometry.h" ) );
  requireContains( sfcgalHeader, QStringLiteral( "                         qgssfcgalgeometry.h" ) );

  const QString geos = readRepoText( QStringLiteral( "src/core/geometry/qgsgeos.cpp" ) );
  requireNotContains( geos, QStringLiteral( "GEOSisValid_r( context, testedGeometries[i].get() ); ++i )\n    ;" ) );
}

TEST_CASE( "extent map tool keeps a single effective aspect-ratio calculation [R1-gui-P3-104]", "[gui][w5_26][maptools]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/maptools/qgsmaptoolextent.cpp" ) );
  requireNotContains( source, QStringLiteral( "QgsPointXY p = toMapCoordinates( e->pos() );" ) );
  requireNotContains( source, QStringLiteral( "width * ( mRatio.width() / mRatio.height() )" ) );
  requireContains( source, QStringLiteral( "double height = width * mRatio.height() / mRatio.width();" ) );
}

TEST_CASE( "raster minmax widget honors stored extent and raster file comments match filenames [R1-gui-P3-351]", "[gui][w5_26][raster]" )
{
  const QString minMax = readRepoText( QStringLiteral( "src/gui/raster/qgsrasterminmaxwidget.cpp" ) );
  requireContains( minMax, QStringLiteral( "                         qgsrasterminmaxwidget.cpp" ) );
  requireContains( minMax, QStringLiteral( "  else\n    return mExtent;" ) );

  // VD-07-F03: the Qwt-based header was replaced by the QPainter widget; the
  // pin follows the file that now owns the raster histogram surface.
  const QString histogram = readRepoText( QStringLiteral( "src/gui/raster/rsrasterhistogramwidget.h" ) );
  requireContains( histogram, QStringLiteral( "                         rsrasterhistogramwidget.h" ) );

  const QString singleBandGray = readRepoText( QStringLiteral( "src/gui/raster/qgssinglebandgrayrendererwidget.cpp" ) );
  requireContains( singleBandGray, QStringLiteral( "                         qgssinglebandgrayrendererwidget.cpp" ) );
}

TEST_CASE( "merged feature widget resets the embedded widget before the dead layout detach [R1-gui-P3-367]", "[gui][w5_26][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/gui/symbology/qgsmergedfeaturerendererwidget.cpp" ) );
  const qsizetype resetPos = source.indexOf( QStringLiteral( "mEmbeddedRendererWidget.reset" ) );
  const qsizetype takeAtPos = source.indexOf( QStringLiteral( "layout()->takeAt( 2 )" ) );
  REQUIRE( resetPos != -1 );
  REQUIRE( takeAtPos != -1 );
  REQUIRE( resetPos < takeAtPos );
}
