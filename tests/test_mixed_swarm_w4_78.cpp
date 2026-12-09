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
    return {};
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
