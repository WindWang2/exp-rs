// tests/test_core_swarm_w5_08.cpp — regression anchors for the W5-08 core
// mesh/metadata/network issue sweep. This file is intentionally not registered
// in tests/CMakeLists.txt by the sweep worker; integration is owned by the
// coordinating lane.
#include <catch2/catch_test_macros.hpp>

#include "mesh/qgsmeshdataprovider.h"
#include "mesh/qgsmeshdataset.h"
#include "mesh/qgsmeshlayertemporalproperties.h"
#include "mesh/qgsmeshspatialindex.h"
#include "mesh/qgsmeshutils.h"
#include "qgsreadwritecontext.h"

#include <QDomDocument>
#include <QFile>
#include <QString>

#include <initializer_list>
#include <memory>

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

} // namespace

TEST_CASE( "W5-08 mesh dataset value and tree bounds are enforced", "[core][w5-08][mesh]" )
{
  QgsMeshDatasetGroupTreeItem root;
  root.appendChild( new QgsMeshDatasetGroupTreeItem( QStringLiteral( "child" ), QStringLiteral( "child" ), false, 7 ) );

  std::unique_ptr<QgsMeshDatasetGroupTreeItem> clone( root.child( 0 )->clone() );
  CHECK( clone->parentItem() == nullptr );
  CHECK( root.child( -1 ) == nullptr );

  QVector<QgsMeshFace> triangles;
  triangles.append( QgsMeshFace{ 2, 3, 4 } );
  const QSet<int> triangleVertices = QgsMeshUtils::nativeVerticesFromTriangles( QList<int> { -1, 0, 1 }, triangles );
  CHECK( triangleVertices.size() == 3 );
  CHECK( triangleVertices.contains( 2 ) );

  QVector<QgsMeshEdge> edges;
  edges.append( QgsMeshEdge( 5, 6 ) );
  const QSet<int> edgeVertices = QgsMeshUtils::nativeVerticesFromEdges( QList<int> { -1, 0, 1 }, edges );
  CHECK( edgeVertices.size() == 2 );
  CHECK( edgeVertices.contains( 5 ) );

  requireSourceContract( "src/core/mesh/qgsmeshdataset.cpp",
    { "count > mMesh->vertexCount() - valueIndex", "values[i] = mMesh->vertex( valueIndex + i ).z()", "other->mParent = nullptr", "row >= 0 && row < mChildren.count()" } );
}

TEST_CASE( "W5-08 spatial index modifications detach shared data", "[core][w5-08][mesh][spatial-index]" )
{
  QgsMesh mesh;
  mesh.vertices.append( QgsMeshVertex( 0, 0, 0 ) );
  mesh.vertices.append( QgsMeshVertex( 1, 0, 0 ) );
  mesh.vertices.append( QgsMeshVertex( 0, 1, 0 ) );
  mesh.faces.append( QgsMeshFace{ 0, 1, 2 } );

  QgsMeshSpatialIndex changed;
  const QgsMeshSpatialIndex unchanged( changed );
  changed.addFace( 0, mesh );

  const QgsRectangle faceExtent( 0, 0, 1, 1 );
  CHECK( changed.intersects( faceExtent ).contains( 0 ) );
  CHECK_FALSE( unchanged.intersects( faceExtent ).contains( 0 ) );

  requireSourceContract( "src/core/mesh/qgsmeshspatialindex.cpp",
    { "const QMutexLocker locker( &d->mMutex )", "Tools::Exception caught: %1", "std::exception caught: %1" } );
}

TEST_CASE( "W5-08 mesh temporal XML rejects unknown matching methods", "[core][w5-08][mesh][temporal]" )
{
  QDomDocument doc;
  QDomElement root = doc.createElement( QStringLiteral( "layer" ) );
  QDomElement temporal = doc.createElement( QStringLiteral( "temporal" ) );
  temporal.setAttribute( QStringLiteral( "matching-method" ), QStringLiteral( "99" ) );
  root.appendChild( temporal );

  QgsMeshLayerTemporalProperties properties;
  CHECK( properties.readXml( root, QgsReadWriteContext() ) );
  CHECK( properties.matchingMethod() == QgsMeshDataProviderTemporalCapabilities::FindClosestDatasetBeforeStartRangeTime );
}

TEST_CASE( "W5-08 mesh calculator and refinement contracts", "[core][w5-08][mesh][source-contract]" )
{
  requireSourceContract( "src/core/mesh/qgsmeshadvancedediting.cpp",
    { "fi >= mesh.faceCount()", "faceIndex >= mesh.faceCount()", "and look for vertexToFace" } );
  requireSourceContract( "src/core/mesh/qgsmeshcalcnode.cpp",
    { "!mCondition || !mCondition->calculate", "mCondition && mCondition->isNonTemporal" } );
  requireSourceContract( "src/core/mesh/qgsmeshcalcutils.cpp",
    { "ds->active.fill( 1 )", "candidateDataset" } );
  requireSourceContract( "src/core/mesh/qgsmeshcalcutils.h",
    { "candidateDataset" } );
  requireSourceContract( "src/core/mesh/qgsmeshdatasetgroupstore.cpp",
    { "mDatasetGroupTreeRootItem ? mDatasetGroupTreeRootItem->enabledDatasetGroupIndexes() : QList<int>()", "if ( mPersistentProvider )", "group.second >= 0 && mPersistentProvider" } );
}

TEST_CASE( "W5-08 mesh layer renderer and topology maintenance contracts", "[core][w5-08][mesh][source-contract]" )
{
  requireSourceContract( "src/core/mesh/qgsmeshlayer.cpp",
    { "utcTime = utcTime.toUTC()", "return dataset1dValue( index, point, searchRadius )" } );
  requireSourceContract( "src/core/mesh/qgsmeshlayer.h",
    { "Returns the position of the projected point on the closest edge", "Returns the exact position in map coordinates of the closest vertex" } );
  requireSourceContract( "src/core/mesh/qgsmeshlayerinterpolator.cpp",
    { "return outputBlock.release();\n  }\n\n  QList<int> spatialIndexTriangles" } );
  requireSourceContract( "src/core/mesh/qgsmeshlayerrenderer.cpp",
    { "cache->mVectorDatasetGroupMagMinimum", "cache->mVectorDatasetGroupMagMaximum" } );
  requireSourceContract( "src/core/mesh/qgstopologicalmesh.cpp",
    { "pos2InFaceSide2 + secondFaceSide2.size() - 1" } );

  const QString forceHeader = repoSource( "src/core/mesh/qgsmeshforcebypolylines.h" );
  REQUIRE_FALSE( forceHeader.isEmpty() );
  CHECK_FALSE( forceHeader.contains( QStringLiteral( "insertNewVertex" ) ) );
  CHECK_FALSE( forceHeader.contains( QStringLiteral( "interpolateZValueOnMesh( int faceIndex" ) ) );

  const QString forceSource = repoSource( "src/core/mesh/qgsmeshforcebypolylines.cpp" );
  REQUIRE_FALSE( forceSource.isEmpty() );
  CHECK_FALSE( forceSource.contains( QStringLiteral( "leftFace = intersectionFaceIndex" ) ) );

  const QString labelHeader = repoSource( "src/core/mesh/qgsmeshlayerlabelprovider.h" );
  REQUIRE_FALSE( labelHeader.isEmpty() );
  CHECK_FALSE( labelHeader.contains( QStringLiteral( "drawLabelPrivate" ) ) );

  const QString rendererHeader = repoSource( "src/core/mesh/qgsmeshlayerrenderer.h" );
  REQUIRE_FALSE( rendererHeader.isEmpty() );
  CHECK_FALSE( rendererHeader.contains( QStringLiteral( "fractionPoint" ) ) );
  CHECK_FALSE( rendererHeader.contains( QStringLiteral( "colorAt" ) ) );
}

TEST_CASE( "W5-08 trace vector and export safety contracts", "[core][w5-08][mesh][source-contract]" )
{
  requireSourceContract( "src/core/mesh/qgsmeshtracerenderer.cpp",
    { "mFieldSize.width() <= 0 || mFieldSize.height() <= 0", "std::rand() % mFieldSize.width()", "std::next( ip2 )", "cache->mVectorActiveFaceFlagValues", "mScalarActiveFaceFlagValues( scalarActiveFaceFlagValues )" } );
  requireSourceContract( "src/core/mesh/qgsmeshutils.cpp",
    { "mapUnitsPerPixel <= 0", "width > std::numeric_limits<int>::max()", "triangleIndex < 0 || triangleIndex >= triangles.size()", "edgeIndex < 0 || edgeIndex >= edges.size()" } );
  requireSourceContract( "src/core/mesh/qgsmeshvectorrenderer.cpp",
    { "cellx <= 0 || celly <= 0", "meshVectorMagnitudeFiltered" } );
}

TEST_CASE( "W5-08 metadata parsing and registry contracts", "[core][w5-08][metadata][source-contract]" )
{
  requireSourceContract( "src/core/metadata/qgsabstractmetadatabase.cpp",
    { "typeValue >= 0", "static_cast< Qgis::MetadataDateType >( typeValue )" } );
  requireSourceContract( "src/core/metadata/qgslayermetadataproviderregistry.cpp",
    { "it.value() == metadataProvider", "geographicExtent, feedback" } );
  requireSourceContract( "src/core/metadata/qgsmetadatautils.cpp",
    { "firstChildElement( u\"southBL\"_s )", "firstChildElement( u\"northBL\"_s )" } );

  const QString metadataUtils = repoSource( "src/core/metadata/qgsmetadatautils.cpp" );
  REQUIRE_FALSE( metadataUtils.isEmpty() );
  CHECK( metadataUtils.count( QStringLiteral( "const QDomElement rpCntInfo = mdContact.firstChildElement" ) ) == 1 );
}

TEST_CASE( "W5-08 network robustness contracts", "[core][w5-08][network][source-contract]" )
{
  requireSourceContract( "src/core/network/qgsnetworkaccessmanager.cpp",
    { "for ( QNetworkProxyFactory *f : constProxyFactories )", "QList<QNetworkProxy> proxies = f->queryProxy( query )" } );
  requireSourceContract( "src/core/network/qgsnetworkcontentfetcherregistry.cpp",
    { "mError = QNetworkReply::NoError", "mErrorString.clear()" } );
  requireSourceContract( "src/core/network/qgsnetworkreplyparser.cpp",
    { "firstBoundary < 0", "Cannot find boundary in multipart body" } );
  requireSourceContract( "src/core/network/qgsrangerequestcache.cpp",
    { "!filesList.isEmpty()", "qHash( request.rawHeader( \"Range\" ) )" } );

  const QString blocking = repoSource( "src/core/network/qgsblockingnetworkrequest.cpp" );
  REQUIRE_FALSE( blocking.isEmpty() );
  CHECK_FALSE( blocking.contains( QStringLiteral( "mReply->request();" ) ) );

  const QString taskHeader = repoSource( "src/core/network/qgsnetworkcontentfetchertask.h" );
  REQUIRE_FALSE( taskHeader.isEmpty() );
  CHECK_FALSE( taskHeader.contains( QStringLiteral( "mMode" ) ) );
}
