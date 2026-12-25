/***************************************************************************
  tests/test_core_swarm_w5_03.cpp — Cluster W5-03 regression cases.

  Pins behavioral repairs where practical and exact source contracts for
  vendored-QGIS core code whose defects are destructor/threading, diagnostic,
  or provider-integration dependent.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgspointxy.h"
#include "qgspropertytransformer.h"
#include "qgsstoredexpressionmanager.h"
#include "qgsstringutils.h"
#include "qgstemporalutils.h"
#include "qgsunittypes.h"
#include "qgsvector.h"

#include <QDomDocument>
#include <QDir>
#include <QFile>
#include <QVector>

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

void requireContains( const QString &source, const QString &needle )
{
  INFO( needle.toStdString() );
  CHECK( source.contains( needle ) );
}

} // namespace

TEST_CASE( "W5-03 point and vector edge cases are safe", "[core][w5-03][fid456-457-461-462-494]" )
{
  QgsPointXY minDistPoint;
  const QgsPointXY point( 0.5, 0.0 );
  CHECK( point.sqrDistToSegment( 0.0, 0.0, 0.0, 0.0, minDistPoint ) == Catch::Approx( 0.25 ) );
  CHECK( minDistPoint.x() == Catch::Approx( 0.0 ) );
  CHECK( minDistPoint.y() == Catch::Approx( 0.0 ) );

  // Hashing must preserve fractional coordinates instead of narrowing them
  // through a quint64 conversion.
  CHECK( qHash( QgsPointXY( 1.25, 2.0 ) ) != qHash( QgsPointXY( 1.75, 2.0 ) ) );

  CHECK( QgsVector( 2.0, 3.0 ).crossProduct( QgsVector( 5.0, 7.0 ) ) == Catch::Approx( 2.0 * 7.0 - 3.0 * 5.0 ) );
}

TEST_CASE( "W5-03 curve vector evaluation accepts an empty input vector", "[core][w5-03][fid473]" )
{
  QgsCurveTransform curve( QList<QgsPointXY>() << QgsPointXY( 0.0, 0.0 ) << QgsPointXY( 0.5, 0.5 ) << QgsPointXY( 1.0, 1.0 ) );
  CHECK( curve.y( QVector<double>() ).isEmpty() );
  CHECK( curve.y( QVector<double>() << 0.5 ).size() == 1 );
}

TEST_CASE( "W5-03 whole-word replacements escape regex metacharacters", "[core][w5-03][fid493]" )
{
  const QgsStringReplacement replacement( QStringLiteral( "a.c" ), QStringLiteral( "dot" ), false, true );
  CHECK( replacement.process( QStringLiteral( "axc a.c" ) ) == QStringLiteral( "axc dot" ) );
}

TEST_CASE( "W5-03 temporal week-only durations are non-null and have seconds", "[core][w5-03][fid480-481]" )
{
  QgsTimeDuration duration;
  duration.weeks = 2;
  CHECK_FALSE( duration.isNull() );
  CHECK( duration.toSeconds() == 2 * 7 * 24 * 60 * 60 );
}

TEST_CASE( "W5-03 stored expressions preserve identifiers through XML", "[core][w5-03][fid487]" )
{
  QgsStoredExpressionManager writer;
  const QString id = writer.addStoredExpression( QStringLiteral( "name" ), QStringLiteral( "1 + 1" ) );
  REQUIRE_FALSE( id.isEmpty() );

  QDomDocument document;
  QDomElement root = document.createElement( QStringLiteral( "layer" ) );
  document.appendChild( root );
  QDomNode rootNode( root );
  REQUIRE( writer.writeXml( rootNode ) );

  QgsStoredExpressionManager reader;
  REQUIRE( reader.readXml( rootNode ) );
  CHECK( reader.storedExpression( id ).id == id );
  CHECK( reader.storedExpression( id ).expression == QStringLiteral( "1 + 1" ) );
}

TEST_CASE( "W5-03 fathom unit encoding remains round-trip stable", "[core][w5-03][fid497]" )
{
  bool ok = false;
  const QString encoded = QgsUnitTypes::encodeUnit( Qgis::DistanceUnit::Fathoms );
  CHECK( QgsUnitTypes::decodeDistanceUnit( encoded, &ok ) == Qgis::DistanceUnit::Fathoms );
  CHECK( ok );
}

TEST_CASE( "W5-03 OGR and OpenCL source contracts", "[core][w5-03][fid444-445-453-454-456-458-460]" )
{
  const QString codec = readRepoText( QStringLiteral( "src/core/qgsogrproxytextcodec.cpp" ) );
  requireContains( codec, QStringLiteral( "const int inputLength = length >= 0 ? length : static_cast<int>( qstrlen( chars ) );" ) );
  requireContains( codec, QStringLiteral( "const QByteArray segment( chars + start, end - start );" ) );
  CHECK( codec.count( QStringLiteral( "codecs << u\"CP1251\"_s;" ) ) == 0 );

  const QString ogrUtils = readRepoText( QStringLiteral( "src/core/qgsogrutils.cpp" ) );
  requireContains( ogrUtils, QStringLiteral( "CPLFree( min->String );" ) );
  requireContains( ogrUtils, QStringLiteral( "CPLFree( max->String );" ) );
  requireContains( ogrUtils, QStringLiteral( "const qint64 fid = static_cast<qint64>( OGR_F_GetFID( hFeature.get() ) );" ) );
  requireContains( ogrUtils, QStringLiteral( "OGR_L_SetAttributeFilter( hLayer, nullptr );" ) );

  const QString ows = readRepoText( QStringLiteral( "src/core/qgsowsconnection.cpp" ) );
  requireContains( ows, QStringLiteral( "mUri.setAuthConfigId( authcfg );\n    mConnectionInfo.append( \",authcfg=\" + authcfg );" ) );

  const QString openCl = readRepoText( QStringLiteral( "src/core/qgsopenclutils.cpp" ) );
  requireContains( openCl, QStringLiteral( "activePlatformVersion().toFloat() >= 2.0f" ) );
  const QString openClHeader = readRepoText( QStringLiteral( "src/core/qgsopenclutils.h" ) );
  requireContains( openClHeader, QStringLiteral( "return mMem[0];" ) );
  CHECK_FALSE( openClHeader.contains( QStringLiteral( "return &mMem[0];" ) ) );
}

TEST_CASE( "W5-03 resolver locator and relation source contracts", "[core][w5-03][fid455-459-463-465-466-467-468-470-472]" )
{
  const QString resolver = readRepoText( QStringLiteral( "src/core/qgspathresolver.cpp" ) );
  requireContains( resolver, QStringLiteral( "Q_GLOBAL_STATIC( QMutex, sCustomResolversMutex )" ) );
  requireContains( resolver, QStringLiteral( "const QMutexLocker locker( sCustomResolversMutex() );" ) );
  CHECK_FALSE( resolver.contains( QStringLiteral( "fallback to absoluteFilePath" ) ) );

  const QString locator = readRepoText( QStringLiteral( "src/core/qgspointlocator.cpp" ) );
  requireContains( locator, QStringLiteral( "int pointIndex = 1;" ) );
  requireContains( locator, QStringLiteral( "if ( !curve )\n      continue;" ) );
  const QString locatorHeader = readRepoText( QStringLiteral( "src/core/qgspointlocator.h" ) );
  requireContains( locatorHeader, QStringLiteral( "//! R-tree containing spatial index\n    std::unique_ptr< SpatialIndex::ISpatialIndex > mRTree;" ) );

  const QString point = readRepoText( QStringLiteral( "src/core/qgspointxy.cpp" ) );
  requireContains( point, QStringLiteral( "const double t = denominator == 0.0 ? 0.0 :" ) );
  const QString pointHeader = readRepoText( QStringLiteral( "src/core/qgspointxy.h" ) );
  requireContains( pointHeader, QStringLiteral( "qHash( p.mX )" ) );
  CHECK_FALSE( pointHeader.contains( QStringLiteral( "static_cast< quint64 >( p.mX )" ) ) );

  const QString relation = readRepoText( QStringLiteral( "src/core/qgspolymorphicrelation.cpp" ) );
  requireContains( relation, QStringLiteral( "trimmed().isEmpty()" ) );
  requireContains( relation, QStringLiteral( "if ( !d->mFieldPairs.isEmpty() )" ) );
  requireContains( relation, QStringLiteral( "qobject_cast<QgsVectorLayer *>" ) );
}

TEST_CASE( "W5-03 model cache sqlite snapping and profiler source contracts", "[core][w5-03][fid474-475-477-478-483-486]" )
{
  const QString transformer = readRepoText( QStringLiteral( "src/core/qgspropertytransformer.cpp" ) );
  requireContains( transformer, QStringLiteral( "if ( x.isEmpty() )\n    return result;" ) );
  requireContains( transformer, QStringLiteral( "if ( xIndex == x.count() )\n      return result;" ) );

  const QString providerModel = readRepoText( QStringLiteral( "src/core/qgsproviderconnectionmodel.cpp" ) );
  requireContains( providerModel, QStringLiteral( "if ( mMetadata )" ) );

  const QString renderContext = readRepoText( QStringLiteral( "src/core/qgsrendercontext.cpp" ) );
  requireContains( renderContext, QStringLiteral( "const double mup = mapToPixel().mapUnitsPerPixel();\n        if ( mup > 0 )" ) );

  const QString profiler = readRepoText( QStringLiteral( "src/core/qgsruntimeprofiler.cpp" ) );
  requireContains( profiler, QStringLiteral( "index.column() >= columnCount( index.parent() )" ) );

  const QString snappingConfig = readRepoText( QStringLiteral( "src/core/qgssnappingconfig.h" ) );
  requireContains( snappingConfig, QStringLiteral( "PyExc_RuntimeError" ) );
  requireContains( snappingConfig, QStringLiteral( "return nullptr;" ) );
  const QString snappingUtils = readRepoText( QStringLiteral( "src/core/qgssnappingutils.h" ) );
  CHECK_FALSE( snappingUtils.contains( QStringLiteral( "mHybridNonindexableLayers" ) ) );

  const QString sourceCache = readRepoText( QStringLiteral( "src/core/qgssourcecache.cpp" ) );
  requireContains( sourceCache, QStringLiteral( "isBroken = false;" ) );

  const QString stringStats = readRepoText( QStringLiteral( "src/core/qgsstringstatisticalsummary.h" ) );
  requireContains( stringStats, QStringLiteral( "qint64 mSumLengths;" ) );

  const QString sqlite = readRepoText( QStringLiteral( "src/core/qgssqliteutils.cpp" ) );
  requireContains( sqlite, QStringLiteral( "QString &errorMessage" ) );
  requireContains( sqlite, QStringLiteral( "if ( stepResult == SQLITE_ROW )" ) );
  requireContains( sqlite, QStringLiteral( "else if ( stepResult == SQLITE_DONE )" ) );
}

TEST_CASE( "W5-03 temporal tracer tracked translation and diagnostics source contracts", "[core][w5-03][fid479-482-484-485-488-489-490-491-492-495-496]" )
{
  const QString navigation = readRepoText( QStringLiteral( "src/core/qgstemporalnavigationobject.cpp" ) );
  CHECK_FALSE( navigation.contains( QStringLiteral( "currentFrameNumber == mCurrentFrameNumber" ) ) );

  const QString temporal = readRepoText( QStringLiteral( "src/core/qgstemporalutils.cpp" ) );
  requireContains( temporal, QStringLiteral( "if ( weeks )\n    secs += weeks * 7" ) );
  const QString temporalHeader = readRepoText( QStringLiteral( "src/core/qgstemporalutils.h" ) );
  requireContains( temporalHeader, QStringLiteral( "!weeks && !days" ) );

  const QString tessellator = readRepoText( QStringLiteral( "src/core/qgstessellator.cpp" ) );
  requireContains( tessellator, QStringLiteral( "// consider y and z as the texture coordinates" ) );
  CHECK_FALSE( tessellator.contains( QStringLiteral( "coowallsTextureRotationrdinates" ) ) );

  const QString tracer = readRepoText( QStringLiteral( "src/core/qgstracer.cpp" ) );
  requireContains( tracer, QStringLiteral( "if ( line.isEmpty() )\n      continue;" ) );
  requireContains( tracer, QStringLiteral( "renderer->stopRender( *ctx.get() );" ) );

  const QString tracked = readRepoText( QStringLiteral( "src/core/qgstrackedvectorlayertools.cpp" ) );
  requireContains( tracked, QStringLiteral( "if ( !mBackend )\n    return false;" ) );
  requireContains( tracked, QStringLiteral( "mAddedFeatures[layer->id()].insert" ) );
  requireContains( tracked, QStringLiteral( "mAddedFeatures.remove( layer->id() );" ) );

  const QString translation = readRepoText( QStringLiteral( "src/core/qgstranslationcontext.cpp" ) );
  requireContains( translation, QStringLiteral( "mTranslatableObjectKeys.contains( key )" ) );

  const QString unitsHeader = readRepoText( QStringLiteral( "src/core/qgsunittypes.h" ) );
  requireContains( unitsHeader, QStringLiteral( "\\param string string representing a temporal unit" ) );

  const QString profile = readRepoText( QStringLiteral( "src/core/qgsuserprofilemanager.cpp" ) );
  requireContains( profile, QStringLiteral( "Q_ASSERT( false && \"Starting the user profile is not supported on the platform\" );" ) );
  requireContains( profile, QStringLiteral( "if ( !QProcess::startDetached" ) );

  const QString variantUtils = readRepoText( QStringLiteral( "src/core/qgsvariantutils.cpp" ) );
  requireContains( variantUtils, QStringLiteral( "NULL QDate was stored" ) );
  requireContains( variantUtils, QStringLiteral( "variant.toDateTime().isNull()" ) );

  const QString vectorHeader = readRepoText( QStringLiteral( "src/core/qgsvector.h" ) );
  requireContains( vectorHeader, QStringLiteral( "x1 * y2 - y1 * x2" ) );
}

TEST_CASE( "W5-03 task manager does not resurrect removed task entries", "[core][w5-03][fid479]" )
{
  const QString taskManager = readRepoText( QStringLiteral( "src/core/qgstaskmanager.cpp" ) );
  const QString needle = QStringLiteral( "delete runnable;\n      mTasks[id].runnable = nullptr;" );
  CHECK_FALSE( taskManager.contains( needle ) );
}
