// tests/test_core_swarm_w5_13.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-13.  The
// cluster repairs vendored QGIS symbology edge cases whose red state is
// directly visible as a missing guard, ownership violation, stale cache
// update, integer-width mistake, or malformed SQL construction.  These
// needles pin the repaired contracts without requiring a GUI session,
// database fixture, or renderer paint device.

#include <catch2/catch_test_macros.hpp>

#include "qgscategorizedsymbolrenderer.h"
#include "qgssymbollayerutils.h"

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

TEST_CASE( "categorized renderer guards singleton ramps and null symbols [R1-core-P3-548][R1-core-P3-549]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgscategorizedsymbolrenderer.cpp" ) );
  requireContains( source, QStringLiteral( "const double num = std::max( static_cast< double >( mCategories.count() - 1 ), 1.0 );" ) );
  requireContains( source, QStringLiteral( "mSymbol ? mSymbol->dump() : QString()" ) );
  requireContains( source, QStringLiteral( "if ( cat.symbol() )" ) );
  requireNotContains( source, QStringLiteral( "double num = mCategories.count() - 1;" ) );
}

TEST_CASE( "behavioral null category dump and alpha decoding edge cases [R1-core-P3-549][R1-core-P3-588]", "[core][w5_13][symbology]" )
{
  const QgsRendererCategory defaultCategory;
  CHECK( defaultCategory.dump().endsWith( '\n' ) );

  CHECK( QgsSymbolLayerUtils::decodeSldAlpha( QStringLiteral( "not-a-number" ) ) == 255 );
  CHECK( QgsSymbolLayerUtils::decodeSldAlpha( QStringLiteral( "2" ) ) == 255 );
  CHECK( QgsSymbolLayerUtils::decodeSldAlpha( QStringLiteral( "-1" ) ) == 0 );
  CHECK( QgsSymbolLayerUtils::decodeSldAlpha( QStringLiteral( "0.5" ) ) == 127 );
}

TEST_CASE( "cpt city core model does not manipulate application cursor state [R1-core-P3-552]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgscptcityarchive.cpp" ) );
  requireNotContains( source, QStringLiteral( "QApplication::setOverrideCursor" ) );
  requireNotContains( source, QStringLiteral( "QApplication::restoreOverrideCursor" ) );
  requireNotContains( source, QStringLiteral( "#include <QApplication>" ) );
}

TEST_CASE( "ellipse clone and embedded symbol loading avoid copy and ownership defects [R1-core-P3-550][R1-core-P3-551]", "[core][w5_13][symbology]" )
{
  const QString ellipse = readRepoText( QStringLiteral( "src/core/symbology/qgsellipsesymbollayer.cpp" ) );
  requireContains( ellipse, QStringLiteral( "m->setStrokeStyle( mStrokeStyle );\n  m->setOffset( mOffset );\n  m->setPenJoinStyle( mPenJoinStyle );" ) );

  const QString embedded = readRepoText( QStringLiteral( "src/core/symbology/qgsembeddedsymbolrenderer.cpp" ) );
  requireContains( embedded, QStringLiteral( "if ( !symbolMap.contains( u\"0\"_s ) )" ) );
  CHECK( embedded.count( QStringLiteral( "QgsSymbolLayerUtils::clearSymbolMap( symbolMap );" ) ) == 2 );
}

TEST_CASE( "fill symbol layers use correct buffers holes areas and private infinity [R1-core-P3-553][R1-core-P3-554][R1-core-P3-558]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgsfillsymbollayer.cpp" ) );
  requireContains( source, QStringLiteral( "constexpr double QGS_SHAPEBURST_INF = 1E20;" ) );
  requireContains( source, QStringLiteral( "std::ceil( outputPixelBleed / height )" ) );
  requireContains( source, QStringLiteral( "double maxArea = 0;" ) );
  requireContains( source, QStringLiteral( "for ( const QPolygonF &ring : part.rings )" ) );
  requireContains( source, QStringLiteral( "poly->addInteriorRing( interiorRing.release() );" ) );
  requireContains( source, QStringLiteral( "maxAreaPartIdx < 0 || area > maxArea" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/symbology/qgsfillsymbollayer.h" ) );
  requireNotContains( header, QStringLiteral( "#define INF" ) );
}

TEST_CASE( "geometry generator consumes rejected sub symbols [R1-core-P3-560]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgsgeometrygeneratorsymbollayer.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !symbol )\n    return false;" ) );
  requireContains( source, QStringLiteral( "default:\n      delete symbol;\n      return false;" ) );
}

TEST_CASE( "graduated renderer honors final class position and marker types [R1-core-P3-555][R1-core-P3-561]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgsgraduatedsymbolrenderer.cpp" ) );
  CHECK( source.count( QStringLiteral( "rangeIndex == mRanges.count() - 1" ) ) == 2 );
  requireContains( source, QStringLiteral( "dynamic_cast<const QgsMarkerSymbol *>( range.symbol() )" ) );
  requireContains( source, QStringLiteral( "if ( !symbol )\n        return baseLegendSymbolItems();" ) );
}

TEST_CASE( "heatmap and interpolated line math avoid integer overflow NaN directions and dead branches [R1-core-P3-556][R1-core-P3-557][R1-core-P3-562]", "[core][w5_13][symbology]" )
{
  const QString heatmap = readRepoText( QStringLiteral( "src/core/symbology/qgsheatmaprenderer.cpp" ) );
  requireContains( heatmap, QStringLiteral( "static_cast< qint64 >( context.painter()->device()->width() ) * context.painter()->device()->height()" ) );
  requireContains( heatmap, QStringLiteral( "static_cast< qint64 >( mRenderQuality ) * mRenderQuality" ) );

  const QString interpolated = readRepoText( QStringLiteral( "src/core/symbology/qgsinterpolatedlinerenderer.cpp" ) );
  requireContains( interpolated, QStringLiteral( "if ( length <= 0.0 || !std::isfinite( length ) )" ) );
  requireContains( interpolated, QStringLiteral( "if ( !std::isnan( width1 ) || !std::isnan( width2 ) )" ) );
}

TEST_CASE( "line symbols correct documentation pen target closure detection and raster guards [R1-core-P3-559][R1-core-P3-564][R1-core-P3-565][R1-core-P3-566]", "[core][w5_13][symbology]" )
{
  const QString header = readRepoText( QStringLiteral( "src/core/symbology/qgslinesymbol.h" ) );
  requireContains( header, QStringLiteral( "all line symbol layers in the symbol." ) );
  requireNotContains( header, QStringLiteral( "all marker symbol layers in the symbol." ) );

  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgslinesymbollayer.cpp" ) );
  requireContains( source, QStringLiteral( "scaledVector << context.renderContext().convertToPainterUnits( v, mCustomDashPatternUnit, mCustomDashPatternMapUnitScale ) / dashWidthDiv;\n    }\n    pen.setDashPattern( scaledVector );" ) );
  requireContains( source, QStringLiteral( "inputPoints.at( 0 ).x(), inputPoints.constLast().x()" ) );
  requireContains( source, QStringLiteral( "if ( sourceImage.isNull() || sourceImage.width() <= 0 || sourceImage.height() <= 0 )" ) );
  CHECK( source.count( QStringLiteral( "originalSize.height() > 0 ? static_cast< double >( originalSize.width() ) / originalSize.height() : 1.0" ) ) == 2 );
}

TEST_CASE( "svg marker and point renderers guard colors symbols indices and ring arithmetic [R1-core-P3-563][R1-core-P3-567][R1-core-P3-568][R1-core-P3-572]", "[core][w5_13][symbology]" )
{
  const QString marker = readRepoText( QStringLiteral( "src/core/symbology/qgsmarkersymbollayer.cpp" ) );
  requireContains( marker, QStringLiteral( "strokeColor = mDataDefinedProperties.valueAsColor( QgsSymbolLayer::Property::StrokeColor" ) );
  requireNotContains( marker, QStringLiteral( "fillColor = mDataDefinedProperties.valueAsColor( QgsSymbolLayer::Property::StrokeColor" ) );

  const QString cluster = readRepoText( QStringLiteral( "src/core/symbology/qgspointclusterrenderer.cpp" ) );
  requireContains( cluster, QStringLiteral( "if ( group.size() > 1 && mClusterSymbol )" ) );

  const QString displacement = readRepoText( QStringLiteral( "src/core/symbology/qgspointdisplacementrenderer.cpp" ) );
  requireContains( displacement, QStringLiteral( "std::isfinite( symbolDiagonal )" ) );
  requireContains( displacement, QStringLiteral( "if ( pointsFittingCurrentRing < pointsRemaining )" ) );

  const QString distance = readRepoText( QStringLiteral( "src/core/symbology/qgspointdistancerenderer.cpp" ) );
  requireContains( distance, QStringLiteral( "delete mSpatialIndex;\n  mSpatialIndex = new QgsSpatialIndex;" ) );
}

TEST_CASE( "renderer definitions are synchronized and rule conversion is null safe [R1-core-P3-570][R1-core-P3-571][R1-core-P3-573][R1-core-P3-575]", "[core][w5_13][symbology]" )
{
  const QString renderer = readRepoText( QStringLiteral( "src/core/symbology/qgsrenderer.cpp" ) );
  requireContains( renderer, QStringLiteral( "static QMutex mutex;" ) );
  requireContains( renderer, QStringLiteral( "const QMutexLocker locker( &mutex );" ) );

  const QString rules = readRepoText( QStringLiteral( "src/core/symbology/qgsrulebasedrenderer.cpp" ) );
  requireContains( rules, QStringLiteral( "int maximumScale, int minimumScale" ) );
  requireContains( rules, QStringLiteral( "mMaximumScale( maximumScale )" ) );
  requireContains( rules, QStringLiteral( "cat.symbol() ? cat.symbol()->clone() : nullptr" ) );
  requireContains( rules, QStringLiteral( "rng.symbol() ? rng.symbol()->clone() : nullptr" ) );
  requireContains( rules, QStringLiteral( "if ( !embeddedRenderer )\n      return nullptr;" ) );
  requireContains( rules, QStringLiteral( "defaultSymbol ? defaultSymbol->clone() : nullptr" ) );
}

TEST_CASE( "selective masks and single symbols preserve validity through null edges [R1-core-P3-569][R1-core-P3-574]", "[core][w5_13][symbology]" )
{
  const QString selective = readRepoText( QStringLiteral( "src/core/symbology/qgsselectivemaskingsourceset.cpp" ) );
  requireContains( selective, QStringLiteral( "mSources.append( source );\n  mIsValid = true;" ) );

  const QString single = readRepoText( QStringLiteral( "src/core/symbology/qgssinglesymbolrenderer.cpp" ) );
  requireContains( single, QStringLiteral( "mSymbol ? mSymbol->clone() : nullptr" ) );
  requireContains( single, QStringLiteral( "mDataDefinedSizeLegend && mSymbol && mSymbol->type()" ) );
}

TEST_CASE( "style database mutations validate entities write first and preserve ownership [R1-core-P3-577][R1-core-P3-578][R1-core-P3-579][R1-core-P3-580][R1-core-P3-581][R1-core-P3-582][R1-core-P3-583]", "[core][w5_13][symbology]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/symbology/qgsstyle.cpp" ) );

  requireContains( source, QStringLiteral( "if ( !rename( SymbolEntity, symbolid, newName ) )\n    return false;\n\n  QgsSymbol *symbol = mSymbols.take( oldName );" ) );
  requireContains( source, QStringLiteral( "if ( !rename( ColorrampEntity, rampid, newName ) )\n    return false;\n\n  QgsColorRamp *ramp = mColorRamps.take( oldName );" ) );
  requireContains( source, QStringLiteral( "if ( !rename( TextFormatEntity, textFormatid, newName ) )\n    return false;\n\n  QgsTextFormat format = mTextFormats.take( oldName );" ) );
  requireContains( source, QStringLiteral( "if ( !rename( LabelSettingsEntity, labelSettingsid, newName ) )\n    return false;\n\n  QgsPalLayerSettings settings = mLabelSettings.take( oldName );" ) );
  requireContains( source, QStringLiteral( "if ( !rename( LegendPatchShapeEntity, shapeid, newName ) )" ) );
  requireContains( source, QStringLiteral( "if ( !rename( Symbol3DEntity, symbolid, newName ) )" ) );

  requireContains( source, QStringLiteral( "if ( nErr != SQLITE_OK || sqlite3_step( statement.get() ) != SQLITE_DONE )\n    return 0;" ) );
  requireContains( source, QStringLiteral( "const QgsAbstract3DSymbol *symbol = static_cast< const QgsStyleSymbol3DEntity * >( entity )->symbol();\n      if ( !symbol )\n        return false;" ) );

  requireContains( source, QStringLiteral( "if ( !mSymbols.contains( name ) )\n        return false;" ) );
  requireContains( source, QStringLiteral( "const int id = entityId( type, name );" ) );
  requireContains( source, QStringLiteral( "if ( !remove( type, id ) )\n    return false;" ) );
  requireContains( source, QStringLiteral( "std::unique_ptr< QgsSymbol > symbol( mSymbols.take( name ) );" ) );

  requireContains( source, QStringLiteral( "if ( name.isEmpty() )\n  {\n    delete symbol;\n    return false;\n  }" ) );
  requireContains( source, QStringLiteral( "if ( addSymbol( name, symbol.release() ) && mCurrentDB )" ) );

  requireContains( source, QStringLiteral( "QString escapeSqlLikePattern( const QString &pattern )" ) );
  CHECK( source.count( QStringLiteral( "ESCAPE '!'" ) ) == 2 );
  requireContains( source, QStringLiteral( "if ( !tagids.isEmpty() )" ) );
  requireContains( source, QStringLiteral( "if ( !symbolids.isEmpty() )" ) );

  requireContains( source, QStringLiteral( "const bool databaseCreated = sDefaultStyle->createDatabase( sStyleFilename );\n      if ( databaseCreated && QFile::exists( QgsApplication::defaultStylePath() ) )" ) );
}

TEST_CASE( "svg cache sizes documentation dxf export and symbol layer parsing are hardened [R1-core-P3-584][R1-core-P3-586][R1-core-P3-587][R1-core-P3-588][R1-core-P3-589][R1-core-P3-590]", "[core][w5_13][symbology]" )
{
  const QString svgCache = readRepoText( QStringLiteral( "src/core/symbology/qgssvgcache.cpp" ) );
  requireContains( svgCache, QStringLiteral( "constexpr qint64 maximumSize = std::numeric_limits< int >::max();" ) );
  requireContains( svgCache, QStringLiteral( "if ( width > maximumSize / 32 / height )" ) );
  requireContains( svgCache, QStringLiteral( "std::isfinite( estimatedImageBytes )" ) );

  const QString symbolHeader = readRepoText( QStringLiteral( "src/core/symbology/qgssymbol.h" ) );
  requireContains( symbolHeader, QStringLiteral( "\\since QGIS 3.20" ) );
  requireNotContains( symbolHeader, QStringLiteral( "3.320" ) );

  const QString symbolLayer = readRepoText( QStringLiteral( "src/core/symbology/qgssymbollayer.cpp" ) );
  requireNotContains( symbolLayer, QStringLiteral( "Q_UNUSED( context )\n  return width() * QgsDxfExport::mapUnitScaleFactor" ) );

  const QString utils = readRepoText( QStringLiteral( "src/core/symbology/qgssymbollayerutils.cpp" ) );
  requireContains( utils, QStringLiteral( "if ( !ok || alpha > 1 )\n    alpha = 1;" ) );
  requireContains( utils, QStringLiteral( "return static_cast< int >( alpha * 255 );" ) );
  requireContains( utils, QStringLiteral( "if ( !it.key().startsWith( '@' ) )" ) );
  requireContains( utils, QStringLiteral( "createSymbolLayer( u\"SimpleMarker\"_s, map ) )\n        layers.append( layer.release() );" ) );
  requireContains( utils, QStringLiteral( "createSymbolLayer( u\"SvgMarker\"_s, map ) )\n          layers.append( layer.release() );" ) );
  requireContains( utils, QStringLiteral( "createSymbolLayer( u\"FontMarker\"_s, map ) )\n          layers.append( layer.release() );" ) );
}
