// tests/test_core_swarm_w5_11.cpp
//
// Regression coverage for issue-sweep cluster W5-11. Most checks are source
// contracts because the affected providers require live GDAL/OGR services,
// network endpoints, or provider-registry lifecycle fixtures. The SensorThings
// expansion escaping check is executable value-type behavior.

#include <catch2/catch_test_macros.hpp>

#include "providers/sensorthings/qgssensorthingsutils.h"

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

TEST_CASE( "W5-11 arcgis rest queries preserve object ids and base paths [R1-core-P3-306][R1-core-P3-307]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/arcgis/qgsarcgisrestquery.cpp" ) );
  requireContains( source, QStringLiteral( "for ( const quint32 id : objectIds )" ) );
  requireContains( source, QStringLiteral( "QRegularExpression::escape( checkString )" ) );
  requireNotContains( source, QStringLiteral( "checkString.replace( '/'," ) );
}

TEST_CASE( "W5-11 copc and mesh provider cleanup contracts [R1-core-P3-317][R1-core-P3-325]", "[core][w5_11][providers]" )
{
  const QString copc = readRepoText( QStringLiteral( "src/core/providers/copc/qgscopcprovider.h" ) );
  requireNotContains( copc, QStringLiteral( "QgsRectangle mExtent;" ) );
  requireNotContains( copc, QStringLiteral( "QgsCoordinateReferenceSystem mCrs;" ) );

  const QString mesh = readRepoText( QStringLiteral( "src/core/providers/meshmemory/qgsmeshmemorydataprovider.cpp" ) );
  requireContains( mesh, QStringLiteral( "if ( mExtraDatasetUris.contains( datasetGroupMeta.uri() ) )\n      mExtraDatasetUris.removeAll( datasetGroupMeta.uri() );" ) );
}

TEST_CASE( "W5-11 gdal creation validation is bounds-safe [R1-core-P3-315][R1-core-P3-316]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/gdal/qgsgdalprovider.cpp" ) );
  requireContains( source, QStringLiteral( "const int separatorPos = option.indexOf( '=' );" ) );
  requireContains( source, QStringLiteral( "optionsMap[option.left( separatorPos ).toUpper()] = option.mid( separatorPos + 1 );" ) );
  requireContains( source, QStringLiteral( ".arg( nDataType ), 2 );" ) );
  requireNotContains( source, QStringLiteral( ".arg( ( GDALDataType ) mGdalDataType.at( 0 ) ), 2 );" ) );
}

TEST_CASE( "W5-11 geopackage deletion and connection encoding are guarded [R1-core-P3-321][R1-core-P3-324][R1-core-P3-322]", "[core][w5_11][providers]" )
{
  const QString items = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsgeopackagedataitems.cpp" ) );
  requireContains( items, QStringLiteral( "if ( !conn )" ) );

  const QString gpkg = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsgeopackageproviderconnection.cpp" ) );
  requireContains( gpkg, QStringLiteral( "u\"DROP TABLE %1\"_s.arg( QgsSqliteUtils::quotedIdentifier( name ) )" ) );

  const QString connections = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrproviderconnection.cpp" ) );
  requireContains( connections, QStringLiteral( "relationshipName.toUtf8().constData()" ) );
  requireNotContains( connections, QStringLiteral( "relationshipName.toLocal8Bit().constData()" ) );
}

TEST_CASE( "W5-11 ogr feature iteration unregisters query logger [R1-core-P3-327]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrfeatureiterator.cpp" ) );
  requireContains( source, QStringLiteral( "mQueryLoggerInstalled = GDALDatasetSetQueryLoggerFunc(" ) );
  requireContains( source, QStringLiteral( "GDALDatasetSetQueryLoggerFunc( mConn->ds, nullptr, nullptr );" ) );
  requireContains( source, QStringLiteral( "mQueryLoggerInstalled = false;" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrfeatureiterator.h" ) );
  requireContains( header, QStringLiteral( "bool mQueryLoggerInstalled = false;" ) );
}

TEST_CASE( "W5-11 ogr provider field mapping and matching are safe [R1-core-P3-319][R1-core-P3-320][R1-core-P3-323][R1-core-P3-326]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrprovider.cpp" ) );
  requireContains( source, QStringLiteral( "--ogrAttributeId;" ) );
  requireContains( source, QStringLiteral( "OGR_F_UnsetField( feature.get(), ogrAttributeId );" ) );
  requireContains( source, QStringLiteral( "escapedSubstring.replace( '\\'', u\"''\"_s );" ) );
  requireNotContains( source, QStringLiteral( "getGeometryPointer" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrprovider.h" ) );
  requireNotContains( header, QStringLiteral( "getGeometryPointer" ) );
  requireNotContains( header, QStringLiteral( "mFetchRect" ) );
}

TEST_CASE( "W5-11 ogr connections transactions and wrapper comments are corrected [R1-core-P3-333][R1-core-P3-332][R1-core-P3-328]", "[core][w5_11][providers]" )
{
  const QString utils = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrproviderutils.cpp" ) );
  requireContains( utils, QStringLiteral( "if ( !providerMetadata )" ) );
  requireContains( utils, QStringLiteral( "if ( !providerConnection )" ) );

  const QString utilsHeader = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrproviderutils.h" ) );
  requireContains( utilsHeader, QStringLiteral( "//! Wrapper of GDALDatasetGetLayerCount" ) );
  requireContains( utilsHeader, QStringLiteral( "//! Wrapper of OGR_L_GetFIDColumn" ) );
  requireContains( utilsHeader, QStringLiteral( "//! Wrapper of OGR_L_SetSpatialFilter" ) );
  requireNotContains( utilsHeader, QStringLiteral( "//! Wrapper of OGR_L_GetLayerCount\n    QByteArray GetFIDColumn" ) );

  const QString transaction = readRepoText( QStringLiteral( "src/core/providers/ogr/qgsogrtransaction.cpp" ) );
  requireContains( transaction, QStringLiteral( "QString savepoint;" ) );
  requireContains( transaction, QStringLiteral( "rollbackToSavepoint( savepoint, err );" ) );
  requireNotContains( transaction, QStringLiteral( "savePoints().last()" ) );
}

TEST_CASE( "W5-11 sql dictionary and provider registry lifetime are corrected [R1-core-P3-331][R1-core-P3-329][R1-core-P3-330]", "[core][w5_11][providers]" )
{
  const QString dictionary = readRepoText( QStringLiteral( "src/core/providers/qgsabstractdatabaseproviderconnection.cpp" ) );
  requireContains( dictionary, QStringLiteral( "u\"ABORT\"_s" ) );
  requireNotContains( dictionary, QStringLiteral( "u\"ABORT \"_s" ) );

  const QString registry = readRepoText( QStringLiteral( "src/core/providers/qgsproviderregistry.cpp" ) );
  requireContains( registry, QStringLiteral( "static std::atomic<QgsProviderRegistry *> sInstance" ) );
  requireContains( registry, QStringLiteral( "sInstance.load( std::memory_order_acquire )" ) );
  requireContains( registry, QStringLiteral( "sInstance.store( new QgsProviderRegistry( pluginPath ), std::memory_order_release );" ) );
  requireContains( registry, QStringLiteral( "if ( mUnusableUriHandlers.isEmpty() )" ) );
}

TEST_CASE( "W5-11 sublayer model moves reparent children [R1-core-P3-347]", "[core][w5_11][providers]" )
{
  const QString header = readRepoText( QStringLiteral( "src/core/providers/qgsprovidersublayermodel.h" ) );
  requireContains( header, QStringLiteral( "QgsProviderSublayerModelGroup( QgsProviderSublayerModelGroup &&other )" ) );
  requireContains( header, QStringLiteral( "reparentChildren();" ) );
  requireContains( header, QStringLiteral( "child->mParent = this;" ) );
  requireNotContains( header, QStringLiteral( "QgsProviderSublayerModelGroup( QgsProviderSublayerModelGroup &&other ) = default;" ) );
}

TEST_CASE( "W5-11 sublayer task cancellation is constructed up front [R1-core-P3-342][R1-core-P3-348]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/qgsprovidersublayertask.cpp" ) );
  CHECK( source.count( QStringLiteral( "mFeedback( std::make_unique< QgsFeedback >() )" ) ) == 2 );
  requireNotContains( source, QStringLiteral( "mFeedback = std::make_unique< QgsFeedback >();" ) );

  const QString header = readRepoText( QStringLiteral( "src/core/providers/qgsprovidersublayertask.h" ) );
  requireContains( header, QStringLiteral( "#ifndef QGSPROVIDERSUBLAYERTASK_H" ) );
  requireContains( header, QStringLiteral( "#endif // QGSPROVIDERSUBLAYERTASK_H" ) );
  requireNotContains( header, QStringLiteral( "QGSPROVIDERSUBLAYERTASKTASK_H" ) );
}

TEST_CASE( "W5-11 sensorthings iterator pagination rewind and geometry are safe [R1-core-P3-339][R1-core-P3-340][R1-core-P3-341]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/sensorthings/qgssensorthingsfeatureiterator.cpp" ) );
  requireContains( source, QStringLiteral( "const auto loadNextPage = [this]() -> bool {" ) );
  requireNotContains( source, QStringLiteral( "return fetchFeature( f );" ) );
  requireContains( source, QStringLiteral( "mNextPage.clear();" ) );
  requireContains( source, QStringLiteral( "mCurrentPageFeatureIdList.clear();" ) );
  requireContains( source, QStringLiteral( "mDeferredFeaturesInFilterRectCheck = !mFilterRect.isNull();" ) );
  requireContains( source, QStringLiteral( "mGeometryTestFilterRect = mFilterRect;" ) );
  CHECK( source.count( QStringLiteral( "!f.hasGeometry() || mDistanceWithinEngine->distance" ) ) == 2 );
}

TEST_CASE( "W5-11 sensorthings shared data locking and paging are safe [R1-core-P3-334][R1-core-P3-335][R1-core-P3-336][R1-core-P3-338]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/sensorthings/qgssensorthingsshareddata.cpp" ) );
  CHECK( source.count( QStringLiteral( "std::max( static_cast<qsizetype>( 0 ), static_cast<qsizetype>( mFeatureLimit ) - mCachedFeatures.size() )" ) ) == 2 );
  requireContains( source, QStringLiteral( "const qsizetype cachedFeatureCount = mCachedFeatures.size();" ) );
  requireContains( source, QStringLiteral( "const QMutexLocker countLocker( &mFeatureCountMutex );" ) );
  requireContains( source, QStringLiteral( "headers.updateNetworkRequest( request );" ) );
  requireContains( source, QStringLiteral( "networkRequest.setAuthCfg( authcfg );" ) );
  CHECK( source.count( QStringLiteral( "mExpandQueryString = QgsSensorThingsUtils::asQueryString" ) ) == 1 );

  const QString header = readRepoText( QStringLiteral( "src/core/providers/sensorthings/qgssensorthingsshareddata.h" ) );
  requireContains( header, QStringLiteral( "mutable QMutex mFeatureCountMutex;" ) );
}

TEST_CASE( "W5-11 sensorthings expansion filters roundtrip backslashes [R1-core-P3-345]", "[core][w5_11][providers]" )
{
  QgsSensorThingsExpansionDefinition definition( Qgis::SensorThingsEntity::Observation );
  definition.setLimit( -1 );
  definition.setFilter( QStringLiteral( R"(root\colon\path:name and a\b)" ) );

  const QgsSensorThingsExpansionDefinition roundtripped = QgsSensorThingsExpansionDefinition::fromString( definition.toString() );
  REQUIRE( roundtripped.filter() == definition.filter() );

  QgsSensorThingsExpansionDefinition legacyColonOnly( Qgis::SensorThingsEntity::Observation );
  legacyColonOnly.setLimit( -1 );
  legacyColonOnly.setFilter( QStringLiteral( "name:value" ) );
  REQUIRE( QgsSensorThingsExpansionDefinition::fromString( legacyColonOnly.toString() ).filter() == legacyColonOnly.filter() );
}

TEST_CASE( "W5-11 virtual point cloud statistics avoid empty division and narrowing [R1-core-P3-343][R1-core-P3-344]", "[core][w5_11][providers]" )
{
  const QString source = readRepoText( QStringLiteral( "src/core/providers/vpc/qgsvirtualpointcloudprovider.cpp" ) );
  requireContains( source, QStringLiteral( "if ( !mSubLayers.isEmpty() )" ) );
  requireContains( source, QStringLiteral( "const double maxValue = std::max( mBlueMax, std::max( mRedMax, mGreenMax ) );" ) );
  requireNotContains( source, QStringLiteral( "const int maxValue = std::max( mBlueMax" ) );
}
