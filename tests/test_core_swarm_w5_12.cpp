// tests/test_core_swarm_w5_12.cpp — regression anchors for the W5-12 core
// raster/scalebar/sensor/settings/STAC issue sweep. This file is intentionally
// not registered in tests/CMakeLists.txt by the sweep worker; integration is
// owned by the coordinating lane.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

#include <initializer_list>

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE( text.contains( QString::fromLatin1( needle ) ) );
}

void requireSourceAbsent( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE_FALSE( text.contains( QString::fromLatin1( needle ) ) );
}

void requireOccurrences( const char *path, const char *needle, int expected )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  REQUIRE( text.count( QString::fromLatin1( needle ) ) == expected );
}

} // namespace

TEST_CASE( "W5-12 raster XML and numeric inputs are clamped and validated", "[core][w5-12][raster][source-contract]" )
{
  requireSourceContract( "src/core/raster/qgsbrightnesscontrastfilter.cpp",
    { "setBrightness( filterElem.attribute", "setContrast( filterElem.attribute", "setGamma( filterElem.attribute" } );
  requireSourceContract( "src/core/raster/qgscolorrampshader.cpp",
    { "double precisionEstimate = 6.0", "std::isfinite( range )", "static_cast<int>( std::round( precisionEstimate ) )" } );
  requireSourceContract( "src/core/raster/qgsexiftools.cpp",
    { "if ( denominator == 0 )", "return 0;" } );
  requireSourceAbsent( "src/core/raster/qgsexiftools.cpp",
    { "key == \"Exif.Image.DateTime\"_L1 || key == \"Exif.Image.DateTime\"_L1", "tag == \"Exif.Image.DateTime\"_L1 || tag == \"Exif.Image.DateTime\"_L1" } );

  requireSourceContract( "src/core/raster/qgsrastercontourrenderer.cpp",
    { "std::isfinite( mDownscale )", "std::clamp( static_cast<double>( width ) / downscale", "std::round( inputHeightEstimate )" } );
  requireSourceContract( "src/core/raster/qgsrastercontourrenderer.h",
    { "mDownscale = scale > 0 ? scale : 1.0" } );
  requireSourceContract( "src/core/raster/qgsrasteriterator.cpp",
    { "std::max( 1, rdp->stepWidth() - 2 * mTileOverlapPixels )", "std::max( 1, rdp->stepHeight() - 2 * mTileOverlapPixels )" } );
  requireSourceContract( "src/core/raster/qgsrasteriterator.h",
    { "mMaximumTileWidth = std::max( 1, w )", "mMaximumTileHeight = std::max( 1, h )" } );

  requireOccurrences( "src/core/raster/qgsrasterlabeling.cpp", "mResampleOver = std::max( 1, pixels );", 2 );
  requireSourceContract( "src/core/raster/qgsrasterlabeling.cpp",
    { "if ( mNumericFormat )" } );
  requireOccurrences( "src/core/raster/qgsrasternuller.cpp", "if ( bandNo <= 0 )", 2 );
  requireSourceContract( "src/core/raster/qgsrasterrendererregistry.cpp",
    { "redBand <= 0 || redBand > provider->bandCount()", "greenBand <= 0 || greenBand > provider->bandCount()", "blueBand <= 0 || blueBand > provider->bandCount()" } );
  requireSourceContract( "src/core/raster/qgsrasterlayertemporalproperties.cpp",
    { "if ( auto *provider = rasterLayer->dataProvider() )", "const int modeValue", "const int intervalMethodValue", "Qgis::RasterTemporalMode::FixedTemporalRange", "Qgis::TemporalIntervalMatchMethod::MatchUsingWholeRange" } );
  requireSourceContract( "src/core/raster/qgsrasterviewport.h",
    { "qgssize mWidth = 0", "qgssize mHeight = 0" } );
  requireSourceContract( "src/core/raster/qgssinglebandgrayrenderer.cpp",
    { "input && grayBand > 0 ? input->dataType( grayBand ) : Qgis::DataType::UnknownDataType" } );
}

TEST_CASE( "W5-12 raster ownership nullability and cache contracts", "[core][w5-12][raster][source-contract]" )
{
  requireSourceContract( "src/core/raster/qgsmultibandcolorrenderer.cpp",
    { "const auto dataTypeForBand = [input]( int band )", "input && band > 0 ? input->dataType( band ) : Qgis::DataType::UnknownDataType" } );
  requireSourceAbsent( "src/core/raster/qgsmultibandcolorrenderer.cpp",
    { "delete bandBlocks.value( i )" } );

  requireSourceContract( "src/core/raster/qgsrasterchecker.cpp",
    { "std::unique_ptr< QgsRasterDataProvider > verifiedProvider", "std::unique_ptr< QgsRasterDataProvider > expectedProvider" } );
  requireSourceAbsent( "src/core/raster/qgsrasterchecker.cpp",
    { "delete verifiedProvider;", "delete expectedProvider;" } );

  requireSourceContract( "src/core/raster/qgsrasterinterface.h",
    { "mutable QMutex mStatisticsMutex" } );
  requireSourceContract( "src/core/raster/qgsrasterinterface.cpp",
    { "if ( myRasterBandStats.elementCount > 0 )", "if ( myRasterBandStats.elementCount > 1 )", "mStatistics.append( myRasterBandStats )" } );
  requireSourceContract( "src/core/raster/qgsrasterdataprovider.cpp",
    { "const QMutexLocker locker( &mStatisticsMutex )" } );

  requireSourceContract( "src/core/raster/qgsrasterlayer.cpp",
    { "if ( QgsRasterRenderer *rasterRenderer = renderer() )", "rasterRenderer->refresh( extent(), minValues, maxValues, true )" } );
  requireSourceContract( "src/core/raster/qgsrasterlayerprofilegenerator.cpp",
    { "if ( QgsRasterDataProvider *provider = layer->dataProvider() )", "!mProfileCurve || !mRasterProvider || mFeedback->isCanceled()" } );
  requireOccurrences( "src/core/raster/qgsrasterlayerrenderer.cpp", "ct.setBallparkTransformsAreAppropriate( true );", 1 );
  requireOccurrences( "src/core/raster/qgssinglebandpseudocolorrenderer.cpp", "bool refreshed = false;", 1 );
  requireSourceAbsent( "src/core/raster/qgsrasterfilewriter.h",
    { "mOutputCRS" } );
}

TEST_CASE( "W5-12 raster iteration rendering and persistence contracts", "[core][w5-12][raster][source-contract]" )
{
  requireSourceContract( "src/core/raster/qgspalettedrasterrenderer.cpp",
    { "bool maximumClassesExceeded = false", "while ( !maximumClassesExceeded && iter.readNextRasterPart", "maximumClassesExceeded = true", "!std::isfinite( binCount ) || binCount < 1 || binCount > std::numeric_limits<int>::max()" } );

  requireSourceContract( "src/core/raster/qgsrasterattributetable.cpp",
    { "Red Color Maximum Value (0-255)", "Green Color Maximum Value (0-255)", "Blue Color Maximum Value (0-255)", "Alpha Color Maximum Value (0-255)", "colors are different and the offsets are less than 1e-6 apart" } );
  requireOccurrences( "src/core/raster/qgsrasterblock.h", "const qgssize row = index / mWidth;", 3 );
  requireSourceContract( "src/core/raster/qgsrasterdataprovider.cpp",
    { "QgsRectangle tmpExtent = extent().intersect( boundingBox )" } );

  requireSourceContract( "src/core/raster/qgsrasterfilewriter.cpp",
    { "pyramidFile.exists() && !pyramidFile.remove()", "if ( !writeVRT( vrtFilePath ) )", "return Qgis::RasterFileWriterResult::CreateDatasourceError", "return Qgis::RasterFileWriterResult::WriteError" } );
  requireOccurrences( "src/core/raster/qgsrasterfilewriter.cpp", "if ( !writeVRT( vrtFilePath ) )", 2 );
  requireSourceAbsent( "src/core/raster/qgsrasterfilewriter.cpp",
    { "Q_UNUSED( destHasNoDataValueList )" } );

  requireSourceContract( "src/core/raster/qgsrasterrenderer.cpp",
    { "if ( count == max_count )", "++count;" } );
  requireOccurrences( "src/core/raster/qgsrasterrendererutils.cpp", "lineCounter++;", 1 );
  requireSourceContract( "src/core/raster/qgsrastertransparency.cpp",
    { "setAttribute( u\"includeMinimum\"_s", "setAttribute( u\"includeMaximum\"_s", "attribute( u\"includeMinimum\"_s, u\"1\"_s )", "attribute( u\"includeMaximum\"_s, u\"1\"_s )" } );
}

TEST_CASE( "W5-12 scalebar sensor and settings contracts", "[core][w5-12][source-contract]" )
{
  requireSourceAbsent( "src/core/scalebar/qgsdoubleboxscalebarrenderer.cpp",
    { "painter->drawRect( segmentRectTop )", "fillSymbol1.get();\n      ;" } );
  requireSourceContract( "src/core/scalebar/qgsscalebarrenderer.h",
    { "FlagUsesLabelVerticalPlacement = 1 << 8", "FlagUsesLabelHorizontalPlacement = 1 << 14" } );
  requireSourceContract( "src/core/sensor/qgssensormanager.cpp",
    { "sensorsElem.elementsByTagName( u\"Sensor\"_s )" } );
  requireSourceContract( "src/core/settings/qgssettingsentryimpl.cpp",
    { "longer than maximum length '%2'", ".arg( mMaxLength )" } );
}

TEST_CASE( "W5-12 STAC HTML logging and null-controller contracts", "[core][w5-12][stac][source-contract]" )
{
  requireSourceContract( "src/core/stac/qgsstacasset.cpp",
    { "assetId.toHtmlEscaped()", "title().toHtmlEscaped()", "description().toHtmlEscaped()", "href().toHtmlEscaped()", "mediaType().toHtmlEscaped()", "roles().join( ',' ).toHtmlEscaped()" } );
  requireOccurrences( "src/core/stac/qgsstaccontroller.cpp", "Could not open file: %1", 3 );

  requireSourceContract( "src/core/stac/qgsstacdataitems.cpp",
    { "if ( !controller )", "controller ? controller->authCfg() : QString()", "if ( !c )", "connect( controller, &QgsStacController::finishedStacObjectRequest" } );
  requireSourceAbsent( "src/core/stac/qgsstacdataitems.cpp",
    { "stacController()->authCfg()", "connect( stacController()", "stacController()->fetchStacObjectAsync" } );
  requireSourceContract( "src/core/stac/qgsstacparser.cpp",
    { "Error parsing Collections", "Error parsing Collections: %1" } );
}
