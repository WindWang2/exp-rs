// tests/test_core_swarm_w5_14.cpp
//
// Source-contract regression coverage for issue-sweep cluster W5-14.  The
// cluster repairs vendored QGIS text rendering, tiled-scene, validity-check,
// and vector-layer edge cases.  The red state is directly visible as a missing
// guard, race window, ownership violation, dead code path, integer-width
// mistake, or malformed control-flow construction, so these needles pin the
// repaired contracts without requiring a GUI session, provider database,
// network access, or renderer paint device.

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

TEST_CASE( "font manager table downloads and task feedback are synchronized [R1-core-P3-594][R1-core-P3-595][R1-core-P3-596][R1-core-P3-597][R1-core-P3-598][R1-core-P3-599]", "[core][w5_14][textrenderer]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/textrenderer/qgsfontmanager.cpp" ) );
  CHECK( source.count( QStringLiteral( "u\"Fira Sans Extra Condensed\"_s" ) ) == 1 );
  requireContains( source, QStringLiteral( "const auto pendingIt = mPendingFontDownloads.constFind( family );" ) );
  requireContains( source, QStringLiteral( "QgsReadWriteLocker locker( mReplacementLock, QgsReadWriteLocker::Write );" ) );
  requireContains( source, QStringLiteral( "static const std::vector< QgsFontDownloadDetails > sGoogleFonts" ) );
  requireContains( source, QStringLiteral( "if ( tempFile.write( data ) != data.size() )" ) );
  requireContains( source, QStringLiteral( "if ( !QFile::remove( path ) && QFile::exists( path ) )" ) );
  requireNotContains( source, QStringLiteral( "const thread_local std::vector< QgsFontDownloadDetails > sGoogleFonts" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/textrenderer/qgsfontmanager.h" ) );
  requireContains( header, QStringLiteral( "#include <QMutex>" ) );
  requireContains( header, QStringLiteral( "QMutex mFeedbackMutex;" ) );
}

TEST_CASE( "text format inheritance colors fonts and setters use repaired state [R1-core-P3-600][R1-core-P3-601][R1-core-P3-602][R1-core-P3-603][R1-core-P3-604][R1-core-P3-605][R1-core-P3-608][R1-core-P3-609][R1-core-P3-610]", "[core][w5_14][textrenderer]" )
{
  const QString background = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextbackgroundsettings.cpp" ) );
  requireContains( background, QStringLiteral( "setFillColor( QgsTextRendererUtils::readColor" ) );
  requireContains( background, QStringLiteral( "setStrokeColor( QgsTextRendererUtils::readColor" ) );

  const QString block = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextblockformat.cpp" ) );
  requireContains( block, QStringLiteral( "if ( !mHasHorizontalAlignSet && other.hasHorizontalAlignmentSet() )" ) );

  const QString buffer = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextbuffersettings.cpp" ) );
  requireContains( buffer, QStringLiteral( "textBufferElem.hasAttribute( u\"bufferDraw\"_s )" ) );

  const QString character = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextcharacterformat.cpp" ) );
  requireContains( character, QStringLiteral( "if ( !mHasVerticalAlignSet && other.hasVerticalAlignmentSet() )" ) );
  requireContains( character, QStringLiteral( "if ( font.pixelSize() > 0 )" ) );
  requireContains( character, QStringLiteral( "font.setPointSizeF( font.pointSizeF() * mFontPercentageSize );" ) );

  const QString document = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextdocument.cpp" ) );
  requireNotContains( document, QStringLiteral( "splitFragment.setCharacterFormat( newFormat );\n                }\n                splitFragment.setCharacterFormat( newFormat );" ) );

  const QString format = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextformat.cpp" ) );
  requireContains( format, QStringLiteral( "d->forcedBold = forced;" ) );
  requireContains( format, QStringLiteral( "d->forcedItalic = forced;" ) );
  requireNotContains( format, QStringLiteral( "QFont f = toQFont();" ) );

  const QString maskHeader = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextmasksettings.h" ) );
  requireContains( maskHeader, QStringLiteral( "Sets whether the mask is enabled." ) );
}

TEST_CASE( "text layout rendering avoids dead overrides null symbols and negative metrics [R1-core-P3-606][R1-core-P3-607][R1-core-P3-611][R1-core-P3-612][R1-core-P3-613][R1-core-P3-614]", "[core][w5_14][textrenderer]" )
{
  const QString metrics = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextdocumentmetrics.cpp" ) );
  requireContains( metrics, QStringLiteral( "std::isfinite( documentMetrics.tabStopDistancePainterUnits ) && documentMetrics.tabStopDistancePainterUnits > 0" ) );
  requireNotContains( metrics, QStringLiteral( "double verticalAdjustmentForBlockMargins = 0;" ) );

  const QString renderer = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextrenderer.cpp" ) );
  requireNotContains( renderer, QStringLiteral( "referenceScaleOverride.reset();\n\n      // now render the actual text" ) );
  requireContains( renderer, QStringLiteral( "background.fillSymbol() ? background.fillSymbol()->clone() : nullptr" ) );
  requireContains( renderer, QStringLiteral( "line.isEmpty() ? 0 : fragmentMetrics.ascent()" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/textrenderer/qgstextrenderer.h" ) );
  requireNotContains( header, QStringLiteral( "static void drawText( QgsRenderContext &context, const Component &component, const QgsTextFormat &format );" ) );
}

TEST_CASE( "tiled scene decoding caches and renderer primitives avoid ownership and validity defects [R1-core-P3-615][R1-core-P3-616][R1-core-P3-617][R1-core-P3-618][R1-core-P3-619][R1-core-P3-620][R1-core-P3-623]", "[core][w5_14][tiledscene]" )
{
  const QString gltf = readRepoText( QStringLiteral( "src/core/tiledscene/qgsgltfutils.cpp" ) );
  requireContains( gltf, QStringLiteral( "QImage::Format_ARGB32 ).copy()" ) );
  requireNotContains( gltf, QStringLiteral( "dumpDracoModelInfo" ) );

  const QString index = readRepoText( QStringLiteral( "src/core/tiledscene/qgstiledsceneindex.cpp" ) );
  requireContains( index, QStringLiteral( "if ( res.isEmpty() )\n    return res;" ) );

  const QString layer = readRepoText( QStringLiteral( "src/core/tiledscene/qgstiledscenelayer.cpp" ) );
  requireNotContains( layer, QStringLiteral( "test_tiled_scene_provider" ) );

  const QString cesiumHeader = readRepoText( QStringLiteral( "src/core/tiledscene/qgscesiumtilesdataprovider.h" ) );
  requireNotContains( cesiumHeader, QStringLiteral( "class QgsAbstractTiledSceneBoundingVolume;" ) );

  const QString renderer = readRepoText( QStringLiteral( "src/core/tiledscene/qgstiledscenelayerrenderer.cpp" ) );
  requireContains( renderer, QStringLiteral( "texturePointX.size() == x.size() && texturePointY.size() == x.size()" ) );
  requireContains( renderer, QStringLiteral( "if ( needsTextures && data.textureId.first >= 0 )" ) );

  const QString rendererHeader = readRepoText( QStringLiteral( "src/core/tiledscene/qgstiledscenelayerrenderer.h" ) );
  requireContains( rendererHeader, QStringLiteral( "float textureCoords[6] { 0, 0, 0, 0, 0, 0 };" ) );

  const QString registry = readRepoText( QStringLiteral( "src/core/tiledscene/qgstiledscenerendererregistry.cpp" ) );
  requireContains( registry, QStringLiteral( "delete metadata;" ) );
}

TEST_CASE( "validity progress and vector layer source helpers handle failure and sizing safely [R1-core-P3-624][R1-core-P3-625][R1-core-P3-626][R1-core-P3-627][R1-core-P3-628][R1-core-P3-629][R1-core-P3-634]", "[core][w5_14][vector]" )
{
  const QString validity = readRepoText( QStringLiteral( "src/core/validity/qgsvaliditycheckregistry.cpp" ) );
  requireContains( validity, QStringLiteral( "if ( !check->prepareCheck( context, feedback ) )\n    {\n      i++;" ) );

  const QString layer = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayer.cpp" ) );
  requireContains( layer, QStringLiteral( "R\"lit(\"[^\"]+\"\\.\"([^\"]+)\"( \\([^)]+\\))?)lit\"" ) );
  requireContains( layer, QStringLiteral( "const int attributeCount = fa.count() < ca.count() ? fa.count() : ca.count();" ) );
  requireContains( layer, QStringLiteral( "localPath( mEditFormConfig.initFilePath() )" ) );
  requireContains( layer, QStringLiteral( "if ( QgsVectorLayerEditPassthrough *editPassthrough = qobject_cast<QgsVectorLayerEditPassthrough *>( mEditBuffer ) )" ) );
  requireContains( layer, QStringLiteral( "i < relatedStylesCount && i < ids.count() && i < names.count()" ) );

  const QString cache = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayercache.cpp" ) );
  requireContains( cache, QStringLiteral( "cacheSizeForFeatureCount" ) );
  requireContains( cache, QStringLiteral( "std::numeric_limits< int >::max()" ) );
}

TEST_CASE( "edit buffers joins and geometry splitting preserve metadata and iterator validity [R1-core-P3-630][R1-core-P3-631][R1-core-P3-632]", "[core][w5_14][vector]" )
{
  const QString editBuffer = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayereditbuffer.cpp" ) );
  requireContains( editBuffer, QStringLiteral( "Qgis::FieldOrigin::Edit, addedFieldOriginIndex" ) );
  requireContains( editBuffer, QStringLiteral( "oldFields.fieldOrigin( i ), oldFields.fieldOriginIndex( i )" ) );

  const QString editUtils = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayereditutils.cpp" ) );
  requireContains( editUtils, QStringLiteral( "largestNewFeature != newGeometries.end()" ) );

  const QString joinBuffer = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerjoinbuffer.cpp" ) );
  requireContains( joinBuffer, QStringLiteral( "mVectorJoins.removeAt( i );\n        --i;" ) );
}

TEST_CASE( "vector rendering temporal state undo and profiling use explicit guards [R1-core-P3-636][R1-core-P3-637][R1-core-P3-638][R1-core-P3-639][R1-core-P3-640][R1-core-P3-644]", "[core][w5_14][vector]" )
{
  const QString renderer = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerrenderer.cpp" ) );
  requireContains( renderer, QStringLiteral( "if ( selectionProperties )" ) );
  requireContains( renderer, QStringLiteral( "if ( QgsSymbol *selectionSymbol = selectionProperties->selectionSymbol() )" ) );
  requireNotContains( renderer, QStringLiteral( "qDebug( \"rendering stop!\" );" ) );

  const QString profile = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerprofilegenerator.cpp" ) );
  requireContains( profile, QStringLiteral( "if ( interpolatedPoint )\n          processIntersectionPoint" ) );

  const QString temporal = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayertemporalproperties.cpp" ) );
  requireContains( temporal, QStringLiteral( "if ( !vectorLayer )" ) );

  const QString undoHeader = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerundocommand.h" ) );
  requireNotContains( undoHeader, QStringLiteral( "mOldEditorWidgetConfig" ) );

  const QString undoPassthrough = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerundopassthroughcommand.cpp" ) );
  requireContains( undoPassthrough, QStringLiteral( "emit mBuffer->attributeValueChanged( mFid, it.key(), it.value() );\n    }\n  }\n  else\n  {\n    setError();" ) );
}

TEST_CASE( "vector utility feature duplication and binary arrays avoid null and aliasing failures [R1-core-P3-641][R1-core-P3-642]", "[core][w5_14][vector]" )
{
  const QString utils = readRepoText( QStringLiteral( "src/core/vector/qgsvectorlayerutils.cpp" ) );
  requireContains( utils, QStringLiteral( "if ( !project || !layer->addFeature( newFeature ) )" ) );
  requireContains( utils, QStringLiteral( "#include <cstring>" ) );
  requireContains( utils, QStringLiteral( "std::memcpy( data, &convertedValue, sizeof( T ) );" ) );
  requireNotContains( utils, QStringLiteral( "T *data = reinterpret_cast<T *>( res.data() );" ) );
}
