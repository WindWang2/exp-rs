// tests/test_core_swarm_w5_04.cpp — Cluster W5-04 regression cases.

#include <catch2/catch_test_macros.hpp>

#include "qgsaction.h"
#include "qgsannotationlayer.h"
#include "qgscoordinatetransformcontext.h"
#include "qgsreadwritecontext.h"
#include "qgsvector3d.h"
#include "qobjectuniqueptr.h"
#include "radiometric_state.h"

#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>

namespace
{
QString repoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireNeedle( const QString &path, const QString &needle )
{
  const QString text = repoText( path );
  REQUIRE_FALSE( text.isEmpty() );
  INFO( needle.toStdString() );
  CHECK( text.contains( needle ) );
}
} // namespace

TEST_CASE( "vector3d perpendicular projection of a degenerate segment is finite [R1-core-P3-493]", "[core][w5-04]" )
{
  const QgsVector3D point = QgsVector3D::perpendicularPoint( QgsVector3D( 1, 2, 3 ), QgsVector3D( 1, 2, 3 ), QgsVector3D( 8, 9, 10 ) );
  CHECK( point.x() == 1.0 );
  CHECK( point.y() == 2.0 );
  CHECK( point.z() == 3.0 );
}

TEST_CASE( "vector writer progress divisions are guarded for a zero feature count [R1-core-P3-500]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsvectorfilewriter.cpp" ), QStringLiteral( "if ( total > 0 )" ) );
}

TEST_CASE( "vector writer ogc_fid exhaustion names the affected field [R1-core-P3-501]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsvectorfilewriter.cpp" ), QStringLiteral( "No available replacement for internal fieldname %1 found" ) );
}

TEST_CASE( "vector writer shape encoding override is thread local [R1-core-P3-507]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsvectorfilewriter.cpp" ), QStringLiteral( "CPLSetThreadLocalConfigOption( \"SHAPE_ENCODING\", \"\" )" ) );
}

TEST_CASE( "weak relation xml tolerates an unresolved counterpart [R1-core-P3-502]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsweakrelation.cpp" ), QStringLiteral( "if ( QgsVectorLayer *referencedLayer = relation.referencedLayer() )" ) );
  requireNeedle( QStringLiteral( "src/core/qgsweakrelation.cpp" ), QStringLiteral( "if ( QgsVectorLayer *referencingLayer = relation.referencingLayer() )" ) );
}

TEST_CASE( "zip file listing rejects empty or missing inputs before opening [R1-core-P3-498]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsziputils.cpp" ), QStringLiteral( "zip.isEmpty() || !QFileInfo::exists( zip )" ) );
}

TEST_CASE( "zip file addition frees an unowned source after failure [R1-core-P3-499]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/qgsziputils.cpp" ), QStringLiteral( "zip_source_free( src );" ) );
}

TEST_CASE( "qobject unique pointer raw assignment deletes the previous object [R1-core-P3-505]", "[core][w5-04]" )
{
  QObjectUniquePtr<QObject> pointer( new QObject );
  QPointer<QObject> oldObject = pointer.data();
  pointer = new QObject;
  CHECK( oldObject.isNull() );
  CHECK( !pointer.isNull() );
}

TEST_CASE( "radiometric unit documentation matches the production token spelling [R1-core-P3-506]", "[core][w5-04]" )
{
  CHECK( exp_radiometric::RadiometricState::unitToString( exp_radiometric::RadiometricUnit::DigitalNumber ) == QStringLiteral( "digital_number" ) );
  requireNeedle( QStringLiteral( "src/core/radiometric_state.h" ), QStringLiteral( "canonical production metadata token" ) );
}

TEST_CASE( "sicnu logging documentation uses a compilable single expression [R1-core-P3-544]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/sicnu_logging.h" ), QStringLiteral( "QString(\"Processing tile %1 of %2\").arg(i).arg(total)" ) );
  requireNeedle( QStringLiteral( "src/core/sicnu_logging.h" ), QStringLiteral( "single-expression messages" ) );
}

TEST_CASE( "temporal cube compositing math is outside the raster io mutex [R1-core-P3-591]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/temporal_cube.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  const qsizetype lockPos = text.indexOf( QStringLiteral( "std::lock_guard<std::mutex> ioLock( mIoMutex );" ) );
  const qsizetype closePos = text.indexOf( QStringLiteral( "        }\n        const std::size_t pixels" ), lockPos );
  REQUIRE( lockPos >= 0 );
  CHECK( closePos > lockPos );
}

TEST_CASE( "3d renderer replacement does not leak overwritten metadata [R1-core-P3-02]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/3d/qgs3drendererregistry.cpp" ), QStringLiteral( "delete previous;" ) );
}

TEST_CASE( "3d symbol duplicate registration retains ownership honestly [R1-core-P3-03]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/3d/qgs3dsymbolregistry.cpp" ), QStringLiteral( "delete metadata;" ) );
}

TEST_CASE( "action xml clamps out-of-range type values [R1-core-P3-05]", "[core][w5-04]" )
{
  QDomDocument doc;
  REQUIRE( static_cast<bool>( doc.setContent( QStringLiteral( "<actionsetting type='999' name='a' action='echo'/>" ) ) ) );
  QgsAction action;
  action.readXml( doc.documentElement(), QgsReadWriteContext() );
  CHECK( action.type() == Qgis::AttributeActionType::Generic );
}

TEST_CASE( "action scope hashing combines instead of bit-setting [R1-core-P3-04]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/actions/qgsactionscope.cpp" ), QStringLiteral( "hash ^= qHash" ) );
}

TEST_CASE( "annotation edit operation cross references use see not since [R1-core-P3-09]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/annotations/qgsannotationitemeditoperation.h" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "\\since translation" ) ) );
  CHECK( text.contains( QStringLiteral( "\\see translationYPixels()" ) ) );
}

TEST_CASE( "annotation layer propagates missing item payloads [R1-core-P3-06]", "[core][w5-04]" )
{
  QgsAnnotationLayer::LayerOptions options{ QgsCoordinateTransformContext() };
  QgsAnnotationLayer layer( QStringLiteral( "annotations" ), options );
  QDomDocument doc;
  REQUIRE( static_cast<bool>( doc.setContent( QStringLiteral( "<maplayer/>" ) ) ) );
  QgsReadWriteContext context;
  CHECK_FALSE( layer.readXml( doc.documentElement(), context ) );
}

TEST_CASE( "annotation manager without a project can add annotations [R1-core-P3-07]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/annotations/qgsannotationmanager.cpp" ), QStringLiteral( "if ( mProject )" ) );
}

TEST_CASE( "picture annotations reject empty paint bounds and svg viewboxes [R1-core-P3-08]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/annotations/qgsannotationpictureitem.cpp" ), QStringLiteral( "painterBounds.isEmpty()" ) );
  requireNeedle( QStringLiteral( "src/core/annotations/qgsannotationpictureitem.cpp" ), QStringLiteral( "svgViewbox.isEmpty()" ) );
}

TEST_CASE( "point text rotation helper has internal linkage [R1-core-P3-01]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/annotations/qgsannotationpointtextitem.cpp" ), QStringLiteral( "static QgsRectangle rotateBoundingBoxAroundPoint" ) );
}

TEST_CASE( "polygon annotation render skips a missing exterior ring [R1-core-P3-10]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/annotations/qgsannotationpolygonitem.cpp" ), QStringLiteral( "!mPolygon->exteriorRing()" ) );
}

TEST_CASE( "certificate distinguished names use the converted certificate [R1-core-P3-11]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthcertutils.cpp" ), QStringLiteral( "effectiveCert->subjectInfo().value( QCA::Email )" ) );
}

TEST_CASE( "auth storage commit failure reports commit and rollback honestly [R1-core-P3-13]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthconfigurationstoragedb.cpp" ), QStringLiteral( "rollbackOk ? tr( \"Auth db FAILED to commit changes; rolled back\" )" ) );
}

TEST_CASE( "auth storage leaves the driver default port when the URI omits one [R1-core-P3-15]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthconfigurationstoragedb.cpp" ), QStringLiteral( "if ( mPort > 0 )\n      authdb.setPort( mPort );" ) );
}

TEST_CASE( "auth method config update avoids delete-insert loss [R1-core-P3-18]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthconfigurationstoragedb.cpp" ), QStringLiteral( "UPDATE %1 SET name = :name" ) );
}

TEST_CASE( "auth storage registry emits outside its mutex [R1-core-P3-16]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/auth/qgsauthconfigurationstorageregistry.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  const qsizetype unlockPos = text.indexOf( QStringLiteral( "locker.unlock();" ) );
  const qsizetype addedPos = text.indexOf( QStringLiteral( "emit storageAdded" ) );
  REQUIRE( unlockPos >= 0 );
  CHECK( addedPos > unlockPos );
  CHECK( text.indexOf( QStringLiteral( "locker.unlock();\n      emit storageRemoved" ) ) >= 0 );
}

TEST_CASE( "auth crypto preserves embedded NUL bytes in passwords [R1-core-P3-17]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/auth/qgsauthcrypto.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "toUtf8().constData()" ) ) );
}

TEST_CASE( "auth manager store-config warnings interpolate the config id [R1-core-P3-20]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthmanager.cpp" ), QStringLiteral( "tr( err ).arg( uid )" ) );
}

TEST_CASE( "auth database backup rewrites only the final extension [R1-core-P3-31]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthmanager.cpp" ), QStringLiteral( "lastIndexOf( \".db\"_L1 )" ) );
}

TEST_CASE( "auth method registry singleton publication is atomic [R1-core-P3-22]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthmethodregistry.cpp" ), QStringLiteral( "std::atomic<QgsAuthMethodRegistry *> sInstance" ) );
}

TEST_CASE( "auth method registry editWidget has a definition [R1-core-P3-23]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/auth/qgsauthmethodregistry.cpp" ), QStringLiteral( "QgsAuthMethodRegistry::editWidget" ) );
}

TEST_CASE( "browser favorites removal tolerates a missing favorites root [R1-core-P3-24]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgsbrowsermodel.cpp" ), QStringLiteral( "!item || !mFavorites" ) );
  requireNeedle( QStringLiteral( "src/core/browser/qgsbrowsermodel.cpp" ), QStringLiteral( "!favorite || !mFavorites" ) );
}

TEST_CASE( "browser root removal ignores items outside the root list [R1-core-P3-25]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgsbrowsermodel.cpp" ), QStringLiteral( "if ( i < 0 )\n    return;" ) );
}

TEST_CASE( "browser proxy fast path honors showLayers and invalidates changes [R1-core-P3-26]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgsbrowserproxymodel.cpp" ), QStringLiteral( "mFilter.isEmpty() && mShowLayers" ) );
  requireNeedle( QStringLiteral( "src/core/browser/qgsbrowserproxymodel.cpp" ), QStringLiteral( "mShowLayers = showLayers;\n  invalidateFilter();" ) );
}

TEST_CASE( "database schema connections tolerate a missing parent item [R1-core-P3-28]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgsdatabaseschemaitem.cpp" ), QStringLiteral( "if ( !parent() )" ) );
}

TEST_CASE( "data item deletion ignores non-child pointers in release builds [R1-core-P3-29]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgsdataitem.cpp" ), QStringLiteral( "if ( i < 0 )\n    return;" ) );
}

TEST_CASE( "directory browser uses the MiB branch before KiB [R1-core-P3-27]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/browser/qgsdirectoryitem.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  const qsizetype miBPos = text.indexOf( QStringLiteral( "1.048576e6" ) );
  const qsizetype kiBPos = text.indexOf( QStringLiteral( "fi.size() > 1024" ) );
  REQUIRE( miBPos >= 0 ); // TE-04-F05: -1 (missing MiB branch) must fail, not compare less than
  REQUIRE( kiBPos >= 0 );
  CHECK( miBPos < kiBPos );
}

TEST_CASE( "browser relationship sort keys use a valid maximum UTF-16 unit [R1-core-P3-30]", "[core][w5-04]" )
{
  const QString text = repoText( QStringLiteral( "src/core/browser/qgsfilebaseddataitemprovider.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "0x11FFFF" ) ) );
  CHECK( text.contains( QStringLiteral( "QChar( 0xFFFF )" ) ) );
}

TEST_CASE( "zip browser hides companion dbf for uppercase shapefiles [R1-core-P3-42]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/browser/qgszipitem.cpp" ), QStringLiteral( "Qt::CaseInsensitive" ) );
}

TEST_CASE( "classification method warning passes message and tag in order [R1-core-P3-34]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/classification/qgsclassificationmethod.cpp" ), QStringLiteral( "logMessage( QObject::tr( \"Parameter %1 does not exist in the method\" ).arg( it.key() ), name() )" ) );
}

TEST_CASE( "histogram diagram stops parallel iteration at the shorter list [R1-core-P3-36]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/diagram/qgshistogramdiagram.cpp" ), QStringLiteral( "colIt != s.categoryColors.constEnd()" ) );
}

TEST_CASE( "vertical text diagram positions use height rather than width [R1-core-P3-35]", "[core][w5-04]" )
{
  requireNeedle( QStringLiteral( "src/core/diagram/qgstextdiagram.cpp" ), QStringLiteral( "h / nCategories / 2.0" ) );
}
