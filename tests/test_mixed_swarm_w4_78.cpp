// tests/test_mixed_swarm_w4_78.cpp
//
// Regression cases for issue-sweep cluster W4-78: async cursor-probe
// lifetime, secondary-view teardown order, shared MLP softmax behavior, and
// mesh/processing parameter boundary contracts.

#include <catch2/catch_test_macros.hpp>

#include <qgsprocessingcontext.h>
#include <qgsprocessingparametermeshdataset.h>
#include <qgsproperty.h>
#include <qgsprocessingparameters.h>
#include <qgsvectorlayer.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QVariant>

#include <limits>
#include <memory>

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

} // namespace

TEST_CASE( "W4-78 mesh dataset parameters clone and validate honestly", "[processing][w4-78]" )
{
  QSet<int> supportedTypes;
  supportedTypes.insert( QgsMeshDatasetGroupMetadata::DataOnVertices );
  QgsProcessingParameterMeshDatasetGroups groups(
    QStringLiteral( "groups" ), QStringLiteral( "Dataset groups" ), QStringLiteral( "mesh" ), supportedTypes, true );
  QVariantList groupDefault;
  groupDefault << 1 << 2;
  groups.setDefaultValue( groupDefault );

  const std::unique_ptr<QgsProcessingParameterDefinition> groupsClone( groups.clone() );
  REQUIRE( groupsClone != nullptr );
  CHECK( groupsClone->flags() == groups.flags() );
  CHECK( groupsClone->defaultValue() == groupDefault );
  const auto *typedGroupsClone = dynamic_cast<const QgsProcessingParameterMeshDatasetGroups *>( groupsClone.get() );
  REQUIRE( typedGroupsClone != nullptr );
  CHECK( typedGroupsClone->isDataTypeSupported( QgsMeshDatasetGroupMetadata::DataOnVertices ) );

  QgsProcessingParameterMeshDatasetTime timeParameter(
    QStringLiteral( "time" ), QStringLiteral( "Dataset time" ), QStringLiteral( "mesh" ), QStringLiteral( "groups" ) );
  timeParameter.setFlags( Qgis::ProcessingParameterFlag::Optional );
  QVariantMap timeDefault;
  timeDefault.insert( QStringLiteral( "type" ), QStringLiteral( "static" ) );
  timeParameter.setDefaultValue( timeDefault );

  const std::unique_ptr<QgsProcessingParameterDefinition> timeClone( timeParameter.clone() );
  REQUIRE( timeClone != nullptr );
  CHECK( timeClone->flags() == timeParameter.flags() );
  CHECK( timeClone->defaultValue() == timeDefault );

  const QStringList expectedDependencies = QStringList() << QStringLiteral( "mesh" ) << QStringLiteral( "groups" );
  CHECK( timeParameter.dependsOnOtherParameters() == expectedDependencies );

  QgsProcessingParameterMeshDatasetTime quotedDescription(
    QStringLiteral( "time" ), QStringLiteral( "don't stop" ), QStringLiteral( "mesh" ), QStringLiteral( "groups" ) );
  const QString pythonCode = quotedDescription.asPythonString();
  CHECK( pythonCode.contains( QStringLiteral( "\"don't stop\"" ) ) );
  CHECK_FALSE( pythonCode.contains( QStringLiteral( "'don't stop'" ) ) );

  const QDateTime defined( QDate( 2024, 1, 2 ), QTime( 3, 4, 5 ), Qt::UTC );
  QVariantMap wrongType;
  wrongType.insert( QStringLiteral( "type" ), QStringLiteral( "static" ) );
  wrongType.insert( QStringLiteral( "value" ), defined );
  CHECK_FALSE( QgsProcessingParameterMeshDatasetTime::timeValueAsDefinedDateTime( wrongType ).isValid() );

  QVariantMap definedType;
  definedType.insert( QStringLiteral( "type" ), QStringLiteral( "defined-date-time" ) );
  definedType.insert( QStringLiteral( "value" ), defined );
  CHECK( QgsProcessingParameterMeshDatasetTime::timeValueAsDefinedDateTime( definedType ).isValid() );

  QVariantList datasetIndex;
  datasetIndex << 1 << 2;
  QVariantMap stepType;
  stepType.insert( QStringLiteral( "type" ), QStringLiteral( "dataset-time-step" ) );
  stepType.insert( QStringLiteral( "value" ), datasetIndex );
  CHECK( QgsProcessingParameterMeshDatasetTime::timeValueAsDatasetIndex( stepType ) == QgsMeshDatasetIndex( 1, 2 ) );

  QgsProcessingContext context;
  CHECK( timeParameter.valueAsPythonString( stepType, context ).contains( QStringLiteral( "'value': [1,2]" ) ) );

  QVariantList malformedIndex;
  malformedIndex << 1;
  QVariantMap malformedStep;
  malformedStep.insert( QStringLiteral( "type" ), QStringLiteral( "dataset-time-step" ) );
  malformedStep.insert( QStringLiteral( "value" ), malformedIndex );
  CHECK_FALSE( timeParameter.checkValueIsAcceptable( malformedStep ) );
  CHECK( timeParameter.valueAsPythonString( malformedStep, context ) == QStringLiteral( "{'type': ''}" ) );
}

TEST_CASE( "W4-78 multilayer minimum input guard uses the requested value", "[processing][w4-78]" )
{
  QgsProcessingParameterMultipleLayers optionalLayers(
    QStringLiteral( "optional" ), QStringLiteral( "Optional layers" ),
    Qgis::ProcessingSourceType::VectorAnyGeometry, QVariant(), true );
  optionalLayers.setMinimumNumberInputs( 2 );
  CHECK( optionalLayers.minimumNumberInputs() == 2 );
  optionalLayers.setMinimumNumberInputs( 0 );
  CHECK( optionalLayers.minimumNumberInputs() == 0 );

  QgsProcessingParameterMultipleLayers requiredLayers(
    QStringLiteral( "required" ), QStringLiteral( "Required layers" ),
    Qgis::ProcessingSourceType::VectorAnyGeometry, QVariant(), false );
  requiredLayers.setMinimumNumberInputs( 2 );
  CHECK( requiredLayers.minimumNumberInputs() == 2 );
  requiredLayers.setMinimumNumberInputs( 0 );
  CHECK( requiredLayers.minimumNumberInputs() == 2 );
}

TEST_CASE( "W4-78 feature source accepts a wrapped vector layer", "[processing][w4-78]" )
{
  QgsVectorLayer layer( QString(), QStringLiteral( "scratch" ), QString() );
  const QVariant layerVariant = QVariant::fromValue( &layer );
  QgsProcessingParameterFeatureSource parameter( QStringLiteral( "input" ) );

  CHECK( parameter.checkValueIsAcceptable( layerVariant ) );

  const QgsProcessingFeatureSourceDefinition wrapped( QgsProperty::fromValue( layerVariant ) );
  CHECK( parameter.checkValueIsAcceptable( QVariant::fromValue( wrapped ) ) );
}

TEST_CASE( "W4-78 enum and integer coercion reject out-of-range inputs", "[processing][w4-78]" )
{
  QgsProcessingParameterEnum enumParameter(
    QStringLiteral( "mode" ), QStringLiteral( "Mode" ),
    QStringList() << QStringLiteral( "first" ) << QStringLiteral( "second" ),
    false, 1 );
  QgsProcessingContext context;

  CHECK( QgsProcessingParameters::parameterAsEnum( &enumParameter, -1, context ) == 1 );
  CHECK( QgsProcessingParameters::parameterAsEnum( &enumParameter, 2, context ) == 1 );
  CHECK( QgsProcessingParameters::parameterAsEnum( &enumParameter, 0, context ) == 0 );

  QVariantList indexes;
  indexes << -1 << 0 << 2;
  const QList<int> expectedIndexes = QList<int>() << 0;
  CHECK( QgsProcessingParameters::parameterAsEnums( &enumParameter, indexes, context ) == expectedIndexes );

  const int intMin = std::numeric_limits<int>::min();
  CHECK( QgsProcessingParameters::parameterAsInt(
           &enumParameter, QString::number( intMin ), context ) == intMin );

  const QString parametersSource = readRepoText( QStringLiteral( "src/core/processing/qgsprocessingparameters.cpp" ) );
  REQUIRE_FALSE( parametersSource.isEmpty() );
  CHECK( parametersSource.contains( QStringLiteral( "return static_cast< int >( round );" ) ) );
  CHECK_FALSE( parametersSource.contains( QStringLiteral( "round < -std::numeric_limits<int>::max()" ) ) );
}

TEST_CASE( "W4-78 lifetime and deduplication source contracts", "[app][analysis][processing][w4-78]" )
{
  const QString cursorProbe = readRepoText( QStringLiteral( "src/app/visualanalytics/va_cursor_probe.cpp" ) );
  REQUIRE_FALSE( cursorProbe.isEmpty() );
  CHECK( cursorProbe.contains( QStringLiteral( "completionState->alive = false" ) ) );
  CHECK( cursorProbe.contains( QStringLiteral( "completionLock( completionState->mutex )" ) ) );
  CHECK_FALSE( cursorProbe.contains( QStringLiteral( "self.data(), [self, generation" ) ) );

  const QString secondaryView = readRepoText( QStringLiteral( "src/app/shell/secondary_map_view_widget.cpp" ) );
  REQUIRE_FALSE( secondaryView.isEmpty() );
  const qsizetype deleteViewPos = secondaryView.indexOf( QStringLiteral( "delete m_layerTreeView;" ) );
  const qsizetype deleteModelPos = secondaryView.indexOf( QStringLiteral( "delete m_layerTreeModel;" ) );
  REQUIRE( deleteViewPos >= 0 );
  REQUIRE( deleteModelPos >= 0 );
  CHECK( deleteViewPos < deleteModelPos );

  const QString mlp = readRepoText( QStringLiteral( "src/analysis/classification/rs_classifier_mlp.cpp" ) );
  REQUIRE_FALSE( mlp.isEmpty() );
  CHECK( mlp.contains( QStringLiteral( "void writeSoftmaxRow" ) ) );
  CHECK( mlp.contains( QStringLiteral( "writeSoftmaxRow( rawOutput, i, probs );" ) ) );
  CHECK( mlp.contains( QStringLiteral( "writeSoftmaxRow( raw, i, outProbs );" ) ) );

  const QString parametersSource = readRepoText( QStringLiteral( "src/core/processing/qgsprocessingparameters.cpp" ) );
  REQUIRE_FALSE( parametersSource.isEmpty() );
  CHECK( parametersSource.contains( QStringLiteral( "// QgsProcessingParameterLayoutItem" ) ) );
  CHECK_FALSE( parametersSource.contains( QStringLiteral( "// QString mParentLayerParameterName;" ) ) );
}

TEST_CASE( "W4-78 raster clip algorithms reject degenerate pixel sizes", "[processing][w4-78]" )
{
  // R1-processing-P3-118: rasterUnitsPerPixelX/Y() collapse to 0 on a
  // degenerate (empty-extent) layer; dividing by them yields inf/NaN and
  // std::lround of a non-finite double is undefined behavior.
  const QString nativeClip = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/native/native_clip_raster.h" ) );
  REQUIRE_FALSE( nativeClip.isEmpty() );
  CHECK( nativeClip.contains( QStringLiteral( "degenerate pixel size" ) ) );
  CHECK( nativeClip.contains( QStringLiteral( "nColsDouble > std::numeric_limits<int>::max()" ) ) );
  CHECK_FALSE( nativeClip.contains( QStringLiteral( "std::lround( extent.width() / layer->rasterUnitsPerPixelX() )" ) ) );

  const QString rasterClip = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_clip.cpp" ) );
  REQUIRE_FALSE( rasterClip.isEmpty() );
  CHECK( rasterClip.contains( QStringLiteral( "degenerate pixel size" ) ) );
  CHECK( rasterClip.contains( QStringLiteral( "nColsDouble = extent.width() / pixelX" ) ) );
  CHECK( rasterClip.contains( QStringLiteral( "!std::isfinite( nColsDouble )" ) ) );
  CHECK_FALSE( rasterClip.contains( QStringLiteral( "std::lround( extent.width() / pixelX )" ) ) );

  // R1-processing-P3-119 (already guarded before this sweep): keep the
  // pre-cast range validation pinned so it cannot silently regress.
  const QString resample = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp" ) );
  REQUIRE_FALSE( resample.isEmpty() );
  CHECK( resample.contains( QStringLiteral( "newColsDouble > std::numeric_limits<int>::max()" ) ) );
  CHECK( resample.contains( QStringLiteral( "kMaxOutputPixels" ) ) );
  const qsizetype guardPos = resample.indexOf( QStringLiteral( "Resample dimensions are too large" ) );
  const qsizetype castPos = resample.indexOf( QStringLiteral( "static_cast<int>( newColsDouble )" ) );
  REQUIRE( guardPos >= 0 );
  REQUIRE( castPos >= 0 );
  CHECK( guardPos < castPos );
}

TEST_CASE( "W4-78 hillshade honors declared nodata provenance", "[processing][w4-78]" )
{
  // R1-processing-P3-117: sourceNoDataValue() returns a default-constructed
  // 0.0 for providers that never fill mSrcNoDataValue (only the GDAL provider
  // does), so honest sea-level pixels were masked as NoData.
  const QString hillshade = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h" ) );
  REQUIRE_FALSE( hillshade.isEmpty() );
  CHECK( hillshade.contains( QStringLiteral( "dp->sourceHasNoDataValue( 1 )" ) ) );
  CHECK( hillshade.contains( QStringLiteral( "std::numeric_limits<float>::quiet_NaN()" ) ) );
  CHECK_FALSE( hillshade.contains( QStringLiteral( "const float nodata = static_cast<float>( dp->sourceNoDataValue( 1 ) );" ) ) );
}

TEST_CASE( "W4-78 otb discovery excludes the handcrafted application names", "[processing][w4-78]" )
{
  // R1-processing-P3-120: the skip list keys are the otbcli_* application
  // names. "LSMS"/"PixelInfo" matched no executable, so otbcli_LSMSSegmentation
  // and otbcli_PixelValue were auto-discovered next to the handcrafted wrappers.
  const QString discovery = readRepoText( QStringLiteral( "src/processing/tools/cli_tool_discovery.cpp" ) );
  REQUIRE_FALSE( discovery.isEmpty() );
  CHECK( discovery.contains( QStringLiteral( "QStringLiteral( \"LSMSSegmentation\" )," ) ) );
  CHECK( discovery.contains( QStringLiteral( "QStringLiteral( \"PixelValue\" )," ) ) );
  CHECK_FALSE( discovery.contains( QStringLiteral( "QStringLiteral( \"LSMS\" )," ) ) );
  CHECK_FALSE( discovery.contains( QStringLiteral( "QStringLiteral( \"PixelInfo\" )," ) ) );

  // The handcrafted wrappers must keep wrapping exactly those applications,
  // otherwise the exclusion becomes stale again.
  const QString pixelInfo = readRepoText( QStringLiteral( "src/processing/providers/otb_tools/algorithms/otb_pixel_info.h" ) );
  REQUIRE_FALSE( pixelInfo.isEmpty() );
  CHECK( pixelInfo.contains( QStringLiteral( "applicationName() const override { return \"PixelValue\"; }" ) ) );
  const QString lsms = readRepoText( QStringLiteral( "src/processing/providers/otb_tools/algorithms/otb_lsms.h" ) );
  REQUIRE_FALSE( lsms.isEmpty() );
  CHECK( lsms.contains( QStringLiteral( "applicationName() const override { return \"LSMSSegmentation\"; }" ) ) );
}

TEST_CASE( "W4-78 otb segmentation keeps output modes mutually exclusive", "[processing][w4-78]" )
{
  // R1-processing-P3-121: -mode is an OTB choice group; raster-branch
  // parameters are only valid with -mode raster. The mutual-exclusion throw
  // already blocked the combination; the unreachable vector-mode
  // -mode.raster.out append is now gone, so the flag appears exactly once.
  const QString segmentation = readRepoText(
    QStringLiteral( "src/processing/providers/otb_tools/algorithms/otb_segmentation.cpp" ) );
  REQUIRE_FALSE( segmentation.isEmpty() );
  CHECK( segmentation.contains( QStringLiteral( "cannot produce vector AND raster outputs" ) ) );
  int rasterOutOccurrences = 0;
  qsizetype pos = 0;
  while ( ( pos = segmentation.indexOf( QStringLiteral( "\"-mode.raster.out\"" ), pos ) ) >= 0 )
  {
    ++rasterOutOccurrences;
    pos += 1;
  }
  CHECK( rasterOutOccurrences == 1 );
  const qsizetype vectorPos = segmentation.indexOf( QStringLiteral( "\"-mode\" << \"vector\"" ) );
  const qsizetype rasterPos = segmentation.indexOf( QStringLiteral( "\"-mode\" << \"raster\"" ) );
  REQUIRE( vectorPos >= 0 );
  REQUIRE( rasterPos >= 0 );
  CHECK( segmentation.indexOf( QStringLiteral( "\"-mode.raster.out\"" ) ) > rasterPos );
}

TEST_CASE( "W4-78 gdal grid validates its extent instead of dropping it", "[processing][w4-78]" )
{
  // R1-processing-P3-122: a malformed EXTENT used to fail the bare
  // parts.size()==4 check and be silently ignored, gridding the whole dataset
  // as if no extent was given; numeric segments were never validated either.
  const QString grid = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp" ) );
  REQUIRE_FALSE( grid.isEmpty() );
  CHECK( grid.contains( QStringLiteral( "QgsProcessingParameters::parameterAsExtent" ) ) );
  CHECK( grid.contains( QStringLiteral( "bool numeric = parts.size() == 4;" ) ) );
  CHECK( grid.contains( QStringLiteral( "part.trimmed().toDouble(&ok)" ) ) );
  CHECK( grid.contains( QStringLiteral( "EXTENT must be four numbers" ) ) );

  // The other three cited parsers already validated numerics before this
  // sweep; pin their guards so the family cannot regress independently.
  const QString xyz = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal2xyz.cpp" ) );
  REQUIRE_FALSE( xyz.isEmpty() );
  CHECK( xyz.contains( QStringLiteral( "SRCWIN must be four integers" ) ) );
  const QString rasterize = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_rasterize.cpp" ) );
  REQUIRE_FALSE( rasterize.isEmpty() );
  CHECK( rasterize.contains( QStringLiteral( "part.trimmed().toDouble(&ok)" ) ) );
  const QString ogr = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/ogr2ogr.cpp" ) );
  REQUIRE_FALSE( ogr.isEmpty() );
  CHECK( ogr.contains( QStringLiteral( "SPAT must be 'xmin,ymin,xmax,ymax'" ) ) );
}

TEST_CASE( "W4-78 gdal extra arguments precede positional inputs", "[processing][w4-78]" )
{
  // R1-processing-P3-123: options appended after the positional
  // srcfile/dstfile are treated as extra positional arguments by parsers that
  // stop option scanning at the first positional.
  const auto checkExtraPrecedesInputs = []( const QString &source ) {
    const qsizetype extraPos = source.indexOf( QStringLiteral( "QProcess::splitCommand(parameters.value(\"EXTRA\")" ) );
    const qsizetype inputPos = source.indexOf( QStringLiteral( "args << rasterLayerSource(parameters.value(\"INPUT\"))" ) );
    CHECK( extraPos >= 0 );
    CHECK( inputPos >= 0 );
    if ( extraPos >= 0 && inputPos >= 0 )
      CHECK( extraPos < inputPos );
    const qsizetype outputPos = source.indexOf( QStringLiteral( "args << parameters.value(\"OUTPUT\").toString()" ) );
    CHECK( outputPos >= 0 );
    if ( extraPos >= 0 && outputPos >= 0 )
      CHECK( extraPos < outputPos );
  };

  const QString fillnodata = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_fillnodata.cpp" ) );
  REQUIRE_FALSE( fillnodata.isEmpty() );
  checkExtraPrecedesInputs( fillnodata );

  const QString sieve = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp" ) );
  REQUIRE_FALSE( sieve.isEmpty() );
  checkExtraPrecedesInputs( sieve );

  const QString proximity = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_proximity.cpp" ) );
  REQUIRE_FALSE( proximity.isEmpty() );
  checkExtraPrecedesInputs( proximity );
  // gdal_proximity additionally emitted -maxdist/-values behind the
  // positionals; those must precede them as well.
  const qsizetype maxdistPos = proximity.indexOf( QStringLiteral( "\"-maxdist\"" ) );
  const qsizetype proxInputPos = proximity.indexOf( QStringLiteral( "args << rasterLayerSource(parameters.value(\"INPUT\"))" ) );
  REQUIRE( maxdistPos >= 0 );
  REQUIRE( proxInputPos >= 0 );
  CHECK( maxdistPos < proxInputPos );

  // gdal_translate/gdal_warp/ogr2ogr already placed EXTRA before the
  // positionals; pin that ordering.
  const QString translate = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_translate.cpp" ) );
  REQUIRE_FALSE( translate.isEmpty() );
  checkExtraPrecedesInputs( translate );
  const QString warp = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_warp.cpp" ) );
  REQUIRE_FALSE( warp.isEmpty() );
  checkExtraPrecedesInputs( warp );
}

TEST_CASE( "W4-78 gdal rasterize initializes gdal before the template probe", "[processing][w4-78]" )
{
  // R1-processing-P3-124: the direct GDAL C API template probe needs
  // registered drivers; every other GDAL entry point in the repository calls
  // ensureGdalInit() first.
  const QString rasterize = readRepoText( QStringLiteral( "src/processing/providers/gdal_tools/algorithms/gdal_rasterize.cpp" ) );
  REQUIRE_FALSE( rasterize.isEmpty() );
  const qsizetype initPos = rasterize.indexOf( QStringLiteral( "ensureGdalInit();" ) );
  const qsizetype openPos = rasterize.indexOf( QStringLiteral( "GDALOpen(" ) );
  REQUIRE( initPos >= 0 );
  REQUIRE( openPos >= 0 );
  CHECK( initPos < openPos );
}

TEST_CASE( "W4-78 processing header hygiene contracts", "[processing][w4-78]" )
{
  // R1-processing-P3-126: the empty if block in gdalSafeOpen was a copy-paste
  // remnant that read CPLGetLastErrorMsg() and discarded it.
  const QString safeCall = readRepoText( QStringLiteral( "src/processing/gdal/gdal_safe_call.h" ) );
  REQUIRE_FALSE( safeCall.isEmpty() );
  CHECK_FALSE( safeCall.contains( QStringLiteral( "Error already logged by GDAL" ) ) );
  CHECK( safeCall.contains( QStringLiteral( "return GDALOpenEx(path, nOpenFlags, nullptr, nullptr, nullptr);" ) ) );

  // R1-processing-P3-127: includes cluster at the top of the header instead
  // of appearing in the middle of the declarations.
  const QString datasetWrapper = readRepoText( QStringLiteral( "src/processing/gdal/gdal_dataset_wrapper.h" ) );
  REQUIRE_FALSE( datasetWrapper.isEmpty() );
  const qsizetype optionalInclude = datasetWrapper.indexOf( QStringLiteral( "#include <optional>" ) );
  REQUIRE( optionalInclude >= 0 );
  const qsizetype firstDeclaration = datasetWrapper.indexOf( QStringLiteral( "GDALDatasetH createOutputTiff" ) );
  REQUIRE( firstDeclaration >= 0 );
  CHECK( optionalInclude < firstDeclaration );
  CHECK_FALSE( datasetWrapper.mid( firstDeclaration ).contains( QStringLiteral( "#include" ) ) );

  // R1-processing-P3-128: the multi-band tile() accessor carries the same
  // bounds assert as the single-band stream.
  const QString multiband = readRepoText( QStringLiteral( "src/processing/gdal/gdal_multiband_block_stream.h" ) );
  REQUIRE_FALSE( multiband.isEmpty() );
  CHECK( multiband.contains( QStringLiteral( "assert( i >= 0 && i < static_cast<int>( m_tiles.size() ) );" ) ) );
}

TEST_CASE( "W4-78 block stream caps the materialized tile list", "[processing][w4-78]" )
{
  // R1-processing-P3-129: the INT_MAX ceiling still allowed ~2.1e9 tiles
  // (~92 GB of metadata) for a 1-px tile over a huge raster; the ceiling is
  // now memory-proportional.
  const QString blockStream = readRepoText( QStringLiteral( "src/processing/gdal/gdal_block_stream.cpp" ) );
  REQUIRE_FALSE( blockStream.isEmpty() );
  CHECK( blockStream.contains( QStringLiteral( "kMaxStreamTiles" ) ) );
  CHECK( blockStream.contains( QStringLiteral( "total64 > kMaxStreamTiles" ) ) );
  CHECK_FALSE( blockStream.contains( QStringLiteral( "total64 > static_cast<std::int64_t>( std::numeric_limits<int>::max() )" ) ) );
}

TEST_CASE( "W4-78 extract by attribute compares numbers exactly", "[processing][w4-78]" )
{
  // R1-processing-P3-130: an absolute 1e-9 tolerance is magnitude-blind —
  // extracting 0.0 also matched 1e-12 noise and distinct identifiers closer
  // than 1e-9 collapsed into one selection. Upstream expression semantics use
  // qgsDoubleNear at its default 4*DBL_EPSILON (compareOp<double>).
  const QString extract = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/native/native_extract_by_attribute.h" ) );
  REQUIRE_FALSE( extract.isEmpty() );
  CHECK( extract.contains( QStringLiteral( "case 0: return qgsDoubleNear( attrNum, targetNum );" ) ) );
  CHECK( extract.contains( QStringLiteral( "case 1: return !qgsDoubleNear( attrNum, targetNum );" ) ) );
  CHECK_FALSE( extract.contains( QStringLiteral( "std::abs( attrNum - targetNum )" ) ) );
  CHECK_FALSE( extract.contains( QStringLiteral( "1e-9;" ) ) );
}

TEST_CASE( "W4-78 otb wrappers keep numeric precision and configurable ram", "[processing][w4-78]" )
{
  // R1-processing-P3-132: 2-decimal formatting flattened any quantization
  // range finer than 0.005 (0.001 reached the tool as "0.00").
  const QString glcm = readRepoText(
    QStringLiteral( "src/processing/providers/otb_tools/algorithms/otb_gray_level_cooccurrence_matrix.cpp" ) );
  REQUIRE_FALSE( glcm.isEmpty() );
  CHECK( glcm.contains( QStringLiteral( "\"-parameters.min\" << QString::number(parameters.value(\"MIN\").toDouble(), 'g', 15)" ) ) );
  CHECK( glcm.contains( QStringLiteral( "\"-parameters.max\" << QString::number(parameters.value(\"MAX\").toDouble(), 'g', 15)" ) ) );
  CHECK_FALSE( glcm.contains( QStringLiteral( "toDouble(), 'f', 2)" ) ) );

  // R1-processing-P3-131 (already fixed before this sweep): the RAM option
  // is a user-configurable integer parameter, not a boolean hiding a
  // hardcoded 256.
  const QString statistics = readRepoText(
    QStringLiteral( "src/processing/providers/otb_tools/algorithms/otb_compute_images_statistics.cpp" ) );
  REQUIRE_FALSE( statistics.isEmpty() );
  CHECK( statistics.contains( QStringLiteral( "\"RAM\", \"Available RAM in MB\"" ) ) );
  CHECK( statistics.contains( QStringLiteral( "Qgis::ProcessingNumberParameterType::Integer" ) ) );
  CHECK( statistics.contains( QStringLiteral( "QString::number(parameters.value(\"RAM\").toInt())" ) ) );
}

TEST_CASE( "W4-78 projected scene latitude uses a deterministic axis order", "[processing][w4-78]" )
{
  // R1-processing-P3-133: relying on the GDAL-default axis mapping meant the
  // output order silently followed process-global configuration; the
  // transformation now pins traditional GIS order on both references and
  // reads the latitude from the second output ordinate.
  const QString cellGeometry = readRepoText( QStringLiteral( "src/processing/gdal/gdal_cell_geometry.cpp" ) );
  REQUIRE_FALSE( cellGeometry.isEmpty() );
  int strategyOccurrences = 0;
  qsizetype pos = 0;
  while ( ( pos = cellGeometry.indexOf( QStringLiteral( "SetAxisMappingStrategy( OAMS_TRADITIONAL_GIS_ORDER )" ), pos ) ) >= 0 )
  {
    ++strategyOccurrences;
    pos += 1;
  }
  CHECK( strategyOccurrences >= 2 );
  CHECK( cellGeometry.contains( QStringLiteral( "latitude = y;" ) ) );
  CHECK_FALSE( cellGeometry.contains( QStringLiteral( "latitude = x;" ) ) );
}

TEST_CASE( "W4-78 centroids and convex hull keep geometry-less features", "[processing][w4-78]" )
{
  // R1-processing-P3-134: upstream emits geometry-less features unchanged;
  // dropping them loses the attribute rows and desynchronizes the output
  // count from the input layer.
  const QString centroids = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/native/native_centroids.h" ) );
  REQUIRE_FALSE( centroids.isEmpty() );
  CHECK( centroids.contains( QStringLiteral( "feat.hasGeometry() && !feat.geometry().isEmpty()" ) ) );
  CHECK( centroids.contains( QStringLiteral( "if (!sink->addFeature( feat, QgsFeatureSink::FastInsert ))" ) ) );

  const QString convexHull = readRepoText(
    QStringLiteral( "src/processing/providers/qgis_algorithms/algorithms/native/native_convex_hull.h" ) );
  REQUIRE_FALSE( convexHull.isEmpty() );
  CHECK( convexHull.contains( QStringLiteral( "feat.hasGeometry() && !feat.geometry().isEmpty()" ) ) );
  CHECK( convexHull.contains( QStringLiteral( "if (!sink->addFeature( feat, QgsFeatureSink::FastInsert ))" ) ) );
}

TEST_CASE( "W4-78 collection identity is parsed exactly once", "[processing][w4-78]" )
{
  // R1-processing-P3-90: CollectionId::fromString IS the QUuid parse; the
  // raw-QUuid probe parsed the text twice and made the malformed-id guard
  // unreachable.
  const QString workspace = readRepoText( QStringLiteral( "src/processing/algorithms/temporal/temporal_workspace.cpp" ) );
  REQUIRE_FALSE( workspace.isEmpty() );
  CHECK_FALSE( workspace.contains( QStringLiteral( "const QUuid maybeId(" ) ) );
  CHECK( workspace.contains( QStringLiteral( "const auto id = sicnu::data::CollectionId::fromString( collectionParam.trimmed() )" ) ) );
  CHECK( workspace.contains( QStringLiteral( "if ( id )" ) ) );
  CHECK_FALSE( workspace.contains( QStringLiteral( "return fail( QStringLiteral( \"malformed collection id\" ) )" ) ) );
}
