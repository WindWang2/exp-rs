/***************************************************************************
  tests/test_core_swarm_w5_01.cpp — Cluster W5-01 regression cases.

  Pins the observable repairs from the vendored-QGIS core P3 sweep:
    * qgsDoubleToString negative precision no longer casts out-of-range
      doubles to long long (R1-core-P3-353);
    * QgsLimitedRandomColorRamp::value is finite for a single-color ramp
      (R1-core-P3-376);
    * QgsConditionalStyle::matches tolerates a scopeless expression context
      (R1-core-P3-373);
    * QgsEventTracing::stopTracing reports success and the tracing flag is
      atomic (R1-core-P3-386/387);
    * default-constructed QgsFeatureIterator accessors are null-safe
      (R1-core-P3-390);
    * name-based QgsFeature attribute writes validate the attribute store
      size (R1-core-P3-388);
    * QgsArchive copies duplicate in-directory files (R1-core-P3-363);
    * QgsBookmarkManager group rename bookkeeping, xml restore scoping and
      move failure atomicity (R1-core-P3-366/367/368);
    * QgsDiagramSettings::writeXml tolerates a null axis symbol
      (R1-core-P3-383);
    * QgsCredentials::instance returns a stable fallback (R1-core-P3-370);
    * planar antimeridian interpolation guards a zero-width longitude window
      (R1-core-P3-395).

  Everything else is pinned as a source contract over the production files.
 ***************************************************************************/

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgis.h"
#include "qgsapplication.h"
#include "qgsarchive.h"
#include "qgsbookmarkmanager.h"
#include "qgscolorrampimpl.h"
#include "qgsconditionalstyle.h"
#include "qgscredentials.h"
#include "qgsdiagramrenderer.h"
#include "qgsdistancearea.h"
#include "qgseventtracing.h"
#include "qgsexpressioncontext.h"
#include "qgsfeature.h"
#include "qgsfeatureiterator.h"
#include "qgsfeedback.h"
#include "qgsfield.h"
#include "qgsfields.h"
#include "qgsreadwritecontext.h"

#include <QDomDocument>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include <cmath>
#include <initializer_list>
#include <limits>

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' )
              + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
  {
    CAPTURE( path, needle );
    CHECK( text.contains( QString::fromLatin1( needle ) ) );
  }
}

void rejectSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
  {
    CAPTURE( path, needle );
    CHECK_FALSE( text.contains( QString::fromLatin1( needle ) ) );
  }
}

QgsBookmark makeBookmark( const QString &id, const QString &name, const QString &group )
{
  QgsBookmark bookmark;
  bookmark.setId( id );
  bookmark.setName( name );
  bookmark.setGroup( group );
  bookmark.setExtent( QgsReferencedRectangle( QgsRectangle( 0.0, 0.0, 1.0, 1.0 ), QgsCoordinateReferenceSystem() ) );
  return bookmark;
}

} // namespace

// ---------------------------------------------------------------------------
// Runtime cases
// ---------------------------------------------------------------------------

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_core_swarm_w5_01";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  ( void )application;
}
} // namespace

TEST_CASE( "qgsDoubleToString negative precision survives huge and non-finite inputs [R1-core-P3-353]",
           "[core][w5-01]" )
{
  // ordinary negative precision rounding still works
  CHECK( qgsDoubleToString( 12345.6, -2 ) == QStringLiteral( "12300" ) );
  CHECK( qgsDoubleToString( 12345.6, 2 ) == QStringLiteral( "12345.6" ) );

  // these used to cast an out-of-range (or non-finite) double to long long,
  // which is undefined behavior
  const QString huge = qgsDoubleToString( 1e19, -3 );
  CHECK_FALSE( huge.isEmpty() );
  CHECK( huge == QStringLiteral( "10000000000000000000" ) );
  const QString inf = qgsDoubleToString( std::numeric_limits<double>::infinity(), -3 );
  CHECK_FALSE( inf.isEmpty() );
}

TEST_CASE( "single-color random ramp value is finite [R1-core-P3-376]",
           "[core][w5-01]" )
{
  QgsLimitedRandomColorRamp oneColor( 1 );
  const double v0 = oneColor.value( 0 );
  CHECK( std::isfinite( v0 ) );
  CHECK( v0 == 0.0 );

  QgsLimitedRandomColorRamp fiveColors( 5 );
  CHECK( fiveColors.value( 2 ) == Catch::Approx( 0.5 ) );
  CHECK( fiveColors.value( 4 ) == Catch::Approx( 1.0 ) );
}

TEST_CASE( "conditional style matches with a scopeless expression context [R1-core-P3-373]",
           "[core][w5-01]" )
{
  ensureQgisApplication();
  QgsConditionalStyle style;
  style.setRule( QStringLiteral( "@value = 5" ) );

  QgsExpressionContext context;
  // a default-constructed context carries no scope; matches() must append one
  // instead of dereferencing a null lastScope()
  CHECK( style.matches( 5, context ) );
  CHECK_FALSE( style.matches( 4, context ) );
}

TEST_CASE( "stopTracing reports success [R1-core-P3-386]",
           "[core][w5-01]" )
{
  // a stop without a start is a failure
  if ( QgsEventTracing::isTracingEnabled() )
    QgsEventTracing::stopTracing();
  CHECK_FALSE( QgsEventTracing::stopTracing() );

  CHECK( QgsEventTracing::startTracing() );
  CHECK( QgsEventTracing::isTracingEnabled() );
  // the success path used to fall through to `return false`
  CHECK( QgsEventTracing::stopTracing() );
  CHECK_FALSE( QgsEventTracing::isTracingEnabled() );
  CHECK_FALSE( QgsEventTracing::stopTracing() );
}

TEST_CASE( "a default feature iterator reports no compilation [R1-core-P3-390]",
           "[core][w5-01]" )
{
  QgsFeatureIterator iterator;
  CHECK_FALSE( iterator.isValid() );
  CHECK( iterator.compileStatus() == QgsAbstractFeatureIterator::CompileStatus::NoCompilation );
  CHECK_FALSE( iterator.compileFailed() );
}

TEST_CASE( "name-based attribute writes validate the attribute store size [R1-core-P3-388]",
           "[core][w5-01]" )
{
  QgsFields fields;
  fields.append( QgsField( QStringLiteral( "a" ), QVariant::Int ) );
  fields.append( QgsField( QStringLiteral( "b" ), QVariant::Int ) );

  QgsFeature feature( fields );
  // shrink the attribute store below the fields definition width
  feature.initAttributes( 1 );

  // index 1 exists in the fields but not in the attribute store; both
  // name-based writes used to write out of bounds here
  CHECK_FALSE( feature.setAttribute( QStringLiteral( "b" ), 5 ) );
  CHECK_FALSE( feature.deleteAttribute( QStringLiteral( "b" ) ) );

  // in-range writes still work
  CHECK( feature.setAttribute( QStringLiteral( "a" ), 3 ) );
  CHECK( feature.attribute( 0 ) == 3 );

  // unknown names are still refused
  CHECK_FALSE( feature.setAttribute( QStringLiteral( "missing" ), 3 ) );
}

TEST_CASE( "feedback processed count is atomic like the progress members [R1-core-P3-402]",
           "[core][w5-01]" )
{
  QgsFeedback feedback;
  CHECK( feedback.processedCount() == 0 );
  feedback.setProcessedCount( 42 );
  CHECK( feedback.processedCount() == 42 );

  // the member must be atomic like mProgress/mCanceled
  requireSourceContract( "src/core/qgsfeedback.h",
    { "std::atomic<unsigned long long> mProcessedCount{0}" } );
}

TEST_CASE( "archive copies duplicate in-directory files [R1-core-P3-363]",
           "[core][w5-01]" )
{
  // the copy must outlive the source, so it is declared outside the scope
  // that owns the source archive
  QgsArchive copy;
  QString copiedFile;
  {
    QgsArchive source;
    const QString subDirPath = source.dir() + QStringLiteral( "/sub" );
    REQUIRE( QDir().mkpath( subDirPath ) );
    const QString filePath = subDirPath + QStringLiteral( "/data.txt" );
    {
      QFile file( filePath );
      REQUIRE( file.open( QIODevice::WriteOnly ) );
      file.write( "archive-payload" );
    }
    source.addFile( filePath );

    copy = source;
    REQUIRE( copy.files().size() == 1 );
    copiedFile = copy.files().at( 0 );

    // the copy must live inside the copy's own temporary directory, not the
    // source's — the source's tree is deleted with it
    CHECK( copiedFile != filePath );
    CHECK( copiedFile.startsWith( copy.dir() ) );
    CHECK( copiedFile.endsWith( QStringLiteral( "sub/data.txt" ) ) );

    // the copy constructor shares the same duplication logic
    QgsArchive copyConstructed( source );
    REQUIRE( copyConstructed.files().size() == 1 );
    CHECK( copyConstructed.files().at( 0 ).startsWith( copyConstructed.dir() ) );
    CHECK( copyConstructed.files().at( 0 ) != filePath );
  }

  // the source (and its temporary directory) are gone; the copy's file remains
  REQUIRE( QFile::exists( copiedFile ) );
  QFile file( copiedFile );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  CHECK( file.readAll() == "archive-payload" );
}

TEST_CASE( "renaming a bookmark group keeps the group list in sync [R1-core-P3-366]",
           "[core][w5-01]" )
{
  QgsBookmarkManager manager;
  bool added = false;
  manager.addBookmark( makeBookmark( QStringLiteral( "id1" ), QStringLiteral( "one" ), QStringLiteral( "old" ) ), &added );
  REQUIRE( added );
  manager.addBookmark( makeBookmark( QStringLiteral( "id2" ), QStringLiteral( "two" ), QStringLiteral( "old" ) ), &added );
  manager.addBookmark( makeBookmark( QStringLiteral( "id3" ), QStringLiteral( "three" ), QStringLiteral( "untouched" ) ), &added );

  REQUIRE( manager.groups().contains( QStringLiteral( "old" ) ) );
  manager.renameGroup( QStringLiteral( "old" ), QStringLiteral( "new" ) );

  // before the fix the group list kept the stale name forever and never
  // listed the new one
  CHECK_FALSE( manager.groups().contains( QStringLiteral( "old" ) ) );
  CHECK( manager.groups().contains( QStringLiteral( "new" ) ) );
  CHECK( manager.groups().contains( QStringLiteral( "untouched" ) ) );
  CHECK( manager.bookmarkById( QStringLiteral( "id1" ) ).group() == QStringLiteral( "new" ) );
}

TEST_CASE( "a failed bookmark move keeps the source bookmark [R1-core-P3-368]",
           "[core][w5-01]" )
{
  QgsBookmarkManager source;
  QgsBookmarkManager destination;
  bool added = false;
  source.addBookmark( makeBookmark( QStringLiteral( "same" ), QStringLiteral( "original" ), QString() ), &added );
  REQUIRE( added );
  // a duplicate id in the destination makes the insertion fail
  destination.addBookmark( makeBookmark( QStringLiteral( "same" ), QStringLiteral( "conflicting" ), QString() ), &added );
  REQUIRE( added );

  CHECK_FALSE( source.moveBookmark( QStringLiteral( "same" ), &destination ) );
  // the bookmark must survive in the source — the old order removed it first
  // and lost it from both managers
  CHECK( source.bookmarkById( QStringLiteral( "same" ) ).name() == QStringLiteral( "original" ) );
  CHECK( destination.bookmarkById( QStringLiteral( "same" ) ).name() == QStringLiteral( "conflicting" ) );

  // a move to a free destination still succeeds end to end
  QgsBookmarkManager freeDestination;
  CHECK( source.moveBookmark( QStringLiteral( "same" ), &freeDestination ) );
  CHECK( source.bookmarkById( QStringLiteral( "same" ) ).id().isEmpty() );
  CHECK( freeDestination.bookmarkById( QStringLiteral( "same" ) ).name() == QStringLiteral( "original" ) );
}

TEST_CASE( "bookmark xml restore searches the bookmarks element [R1-core-P3-367]",
           "[core][w5-01]" )
{
  QgsBookmarkManager writer;
  bool added = false;
  writer.addBookmark( makeBookmark( QStringLiteral( "rt" ), QStringLiteral( "round-trip" ), QStringLiteral( "g" ) ), &added );
  REQUIRE( added );

  QDomDocument doc;
  QDomElement bookmarksElem = writer.writeXml( doc );
  doc.appendChild( bookmarksElem );

  QgsBookmarkManager reader;
  REQUIRE( reader.readXml( bookmarksElem, doc ) );
  CHECK( reader.bookmarkById( QStringLiteral( "rt" ) ).name() == QStringLiteral( "round-trip" ) );

  // through a parent element the bookmarks element must still be found and
  // scoped to — the restore must not scan unrelated stray tags
  QDomDocument parentDoc;
  QDomElement root = parentDoc.createElement( QStringLiteral( "root" ) );
  parentDoc.appendChild( root );
  QgsBookmarkManager writer2;
  writer2.addBookmark( makeBookmark( QStringLiteral( "n1" ), QStringLiteral( "nested" ), QString() ), &added );
  root.appendChild( writer2.writeXml( parentDoc ) );

  QgsBookmarkManager parentReader;
  REQUIRE( parentReader.readXml( root, parentDoc ) );
  CHECK( parentReader.bookmarkById( QStringLiteral( "n1" ) ).name() == QStringLiteral( "nested" ) );
}

TEST_CASE( "diagram settings writeXml tolerates a null axis symbol [R1-core-P3-383]",
           "[core][w5-01]" )
{
  QDomDocument doc;
  QgsReadWriteContext context;

  // default settings have an axis symbol and write one out
  QgsDiagramSettings defaultSettings;
  QDomElement defaultElem = doc.createElement( QStringLiteral( "renderer" ) );
  defaultSettings.writeXml( defaultElem, doc, context );
  CHECK( defaultElem.elementsByTagName( QStringLiteral( "axisSymbol" ) ).count() == 1 );

  // a null axis symbol (legal through setAxisLineSymbol(nullptr), or a corrupt
  // axisSymbol element at read time) must not reach saveSymbol()
  QgsDiagramSettings nullSettings;
  nullSettings.setAxisLineSymbol( nullptr );
  QDomElement nullElem = doc.createElement( QStringLiteral( "renderer" ) );
  nullSettings.writeXml( nullElem, doc, context );
  CHECK( nullElem.elementsByTagName( QStringLiteral( "axisSymbol" ) ).count() == 0 );
}

TEST_CASE( "credentials fallback instance is stable across calls [R1-core-P3-370]",
           "[core][w5-01]" )
{
  // with no registered instance the fallback used to be a fresh leaked object
  // on every call — same requirement, different pointer each time
  QgsCredentials *first = QgsCredentials::instance();
  QgsCredentials *second = QgsCredentials::instance();
  REQUIRE( first != nullptr );
  CHECK( first == second );
}

TEST_CASE( "antimeridian latitude copes with a zero-width longitude window [R1-core-P3-395]",
           "[core][w5-01]" )
{
  QgsDistanceArea distanceArea;
  REQUIRE( distanceArea.setEllipsoid( Qgis::geoNone() ) );

  double fraction = -1.0;
  // a vertical segment has no longitude width; the interpolation used to
  // divide by zero and return inf/NaN
  const double latitude = distanceArea.latitudeGeodesicCrossesAntimeridian(
    QgsPointXY( 180.0, 10.0 ), QgsPointXY( 180.0, 20.0 ), fraction );
  CHECK( std::isfinite( latitude ) );
  CHECK( std::isfinite( fraction ) );
  CHECK( latitude >= Catch::Approx( 10.0 ) );
  CHECK( latitude <= Catch::Approx( 20.0 ) );

  // the ordinary crossing interpolation is unchanged: halfway in longitude
  // is halfway in latitude for the planar case
  const double normal = distanceArea.latitudeGeodesicCrossesAntimeridian(
    QgsPointXY( 170.0, 10.0 ), QgsPointXY( 190.0, 20.0 ), fraction );
  CHECK( normal == Catch::Approx( 15.0 ) );
}

// ---------------------------------------------------------------------------
// Source-contract cases
// ---------------------------------------------------------------------------

TEST_CASE( "plugin unload signals are emitted after the table iteration completes [R1-core-P3-260]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/plugin_host.cpp",
    { "QStringList unloadedNames;", "unloadedNames.append(name);",
      "m_plugins.clear();\n    for (const QString &name : unloadedNames)" } );
  // no emission inside the iteration anymore
  const QString text = repoSource( "src/core/plugin_host.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  const int loopStart = text.indexOf( QStringLiteral( "for (auto it = m_plugins.begin();" ) );
  const int loopEnd = text.indexOf( QStringLiteral( "unloadedNames.append(name);" ), loopStart );
  REQUIRE( loopStart >= 0 );
  REQUIRE( loopEnd > loopStart );
  CHECK_FALSE( text.mid( loopStart, loopEnd - loopStart ).contains( QStringLiteral( "emit pluginUnloaded" ) ) );
}

TEST_CASE( "qgsVariantCompare list comparison uses qsizetype indices [R1-core-P3-346]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgis.cpp",
    { "qsizetype i = 0;\n        const qsizetype n = std::min( lhsl.size(), rhsl.size() );" } );
  rejectSourceContract( "src/core/qgis.cpp",
    { "int i, n = std::min( lhsl.size(), rhsl.size() );" } );
}

TEST_CASE( "qgis.h documents delete not deleet [R1-core-P3-349]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgis.h", { "deleet" } );
  requireSourceContract( "src/core/qgis.h",
    { "DeleteConfiguration = 1 << 3, //!< Can delete an authentication configuration" } );
}

TEST_CASE( "qgis.h PolyhedralSurfaceZM comment matches its enumerator [R1-core-P3-350]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgis.h",
    { "PolyhedralSurfaceZM = 3015,  //!< PolyhedralSurfaceZM" } );
  rejectSourceContract( "src/core/qgis.h",
    { "PolyhedralSurfaceZM = 3015,  //!< PolyhedralSurfaceM\n" } );
}

TEST_CASE( "qgis.h UseLowerZoomLevelTile comment has no stray token [R1-core-P3-351]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgis.h", { "instead182" } );
}

TEST_CASE( "qgis.h signal blocker annotations carry a single SIP_SKIP [R1-core-P3-352]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgis.h", { "SIP_SKIP SIP_SKIP" } );
  requireSourceContract( "src/core/qgis.h",
    { "class QgsSignalBlocker SIP_SKIP // clazy:exclude=rule-of-three",
      "whileBlocking( Object *object ) SIP_SKIP" } );
}

TEST_CASE( "content cache network failure completes the pending remote fetch [R1-core-P3-354]",
           "[core][w5-01][source-contract]" )
{
  const QString text = repoSource( "src/core/qgsabstractcontentcache_p.h" );
  REQUIRE_FALSE( text.isEmpty() );
  // the network-error branch must invoke onRemoteContentFetched like the
  // canceled branch does, otherwise the path never leaves mPendingRemoteUrls
  const int errorBranch = text.indexOf( QStringLiteral( "reply->error() != QNetworkReply::NoError" ) );
  REQUIRE( errorBranch >= 0 );
  const int branchEnd = text.indexOf( QStringLiteral( "bool ok = true;" ), errorBranch );
  REQUIRE( branchEnd > errorBranch );
  CHECK( text.mid( errorBranch, branchEnd - errorBranch ).contains( QStringLiteral( "onRemoteContentFetched" ) ) );
}

TEST_CASE( "geopdf exporter carries no dead layerTreeGroupOrder erase [R1-core-P3-355]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgsabstractgeopdfexporter.cpp",
    { "layerTreeGroupOrder.erase(" } );
}

TEST_CASE( "aggregate error strings use consecutive placeholders [R1-core-P3-356]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgsaggregatecalculator.cpp",
    { "Cannot calculate %1 on %3 values", "Cannot calculate %1 on %3 fields" } );
  requireSourceContract( "src/core/qgsaggregatecalculator.cpp",
    { "Cannot calculate %1 on %2 values", "Cannot calculate %1 on %2 fields" } );
}

TEST_CASE( "exitQgis clears the auth manager pointers it deletes [R1-core-P3-357]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsapplication.cpp",
    { "lInstance->mAuthManager = nullptr;", "sAuthManager = nullptr;" } );
}

TEST_CASE( "nullRepresentation tolerates absent application members [R1-core-P3-358]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsapplication.cpp",
    { "if ( !appMembers )\n    return settingsNullRepresentation->value();" } );
}

TEST_CASE( "QgsRectangle is registered as a metatype exactly once [R1-core-P3-359]",
           "[core][w5-01][source-contract]" )
{
  const QString text = repoSource( "src/core/qgsapplication.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK( text.count( QStringLiteral( "qRegisterMetaType<QgsRectangle>" ) ) == 1 );
}

TEST_CASE( "init appends the settings svg path without duplicating it [R1-core-P3-360]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsapplication.cpp",
    { "if ( !sDefaultSvgPaths()->contains( settingsSvgPath ) )" } );
  rejectSourceContract( "src/core/qgsapplication.cpp",
    { "*sDefaultSvgPaths() << qgisSettingsDirPath() + u\"svg/\"_s;" } );
}

TEST_CASE( "setLocale guards a missing application instance [R1-core-P3-361]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsapplication.cpp",
    { "if ( auto *lInstance = instance() )\n    emit lInstance->localeChanged();" } );
  rejectSourceContract( "src/core/qgsapplication.cpp",
    { "emit instance() -> localeChanged();" } );
}

TEST_CASE( "theme registry uses static accessors and a matching include guard [R1-core-P3-362]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsapplicationthemeregistry.cpp",
    { "QgsApplication::userThemesFolder()", "QgsApplication::defaultThemesFolder()" } );
  rejectSourceContract( "src/core/qgsapplicationthemeregistry.cpp",
    { "instance()->userThemesFolder()" } );
  requireSourceContract( "src/core/qgsapplicationthemeregistry.h",
    { "#ifndef QGSAPPLICATIONTHEMEREGISTRY_H" } );
  rejectSourceContract( "src/core/qgsapplicationthemeregistry.h",
    { "QGSUSERINTERFACETHEMEREGISTRY_H" } );
}

TEST_CASE( "arrow array move constructor has no dead release check [R1-core-P3-364]",
           "[core][w5-01][source-contract]" )
{
  const QString text = repoSource( "src/core/qgsarrowiterator.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  const int ctor = text.indexOf( QStringLiteral( "QgsArrowArray::QgsArrowArray( QgsArrowArray &&other )" ) );
  REQUIRE( ctor >= 0 );
  const int ctorEnd = text.indexOf( QStringLiteral( "ArrowArrayMove( other.array(), &mArray );" ), ctor );
  REQUIRE( ctorEnd > ctor );
  CHECK_FALSE( text.mid( ctor, ctorEnd - ctor ).contains( QStringLiteral( "ArrowArrayRelease" ) ) );
  // the move assignment must keep its release — that one is live
  CHECK( text.contains( QStringLiteral( "overwrites the destination struct" ) ) );
}

TEST_CASE( "auxiliary layer clone fails closed on table duplication failure [R1-core-P3-365]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsauxiliarystorage.cpp",
    { "if ( !QgsAuxiliaryStorage::duplicateTable( source(), target->id() ) )", "return nullptr;" } );
}

TEST_CASE( "gpl scheme name is parsed when the name line ends the file [R1-core-P3-378]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgscolorscheme.cpp",
    { "if ( line.startsWith( \"Name:\"_L1 ) )" } );
}

TEST_CASE( "random style color scheme mutation shares the fetch lock [R1-core-P3-371]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgscolorschemeregistry.cpp",
    { "QMutex sRandomStyleColorMutex;", "const QMutexLocker locker( &sRandomStyleColorMutex );" } );
  const QString text = repoSource( "src/core/qgscolorschemeregistry.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  // the write side must take the lock before touching the color list
  const int setter = text.indexOf( QStringLiteral( "void QgsColorSchemeRegistry::setRandomStyleColorScheme" ) );
  REQUIRE( setter >= 0 );
  const int setterBody = text.indexOf( QStringLiteral( "mRandomStyleColorScheme = scheme;" ), setter );
  REQUIRE( setterBody > setter );
  CHECK( text.mid( setter, setterBody - setter ).contains( QStringLiteral( "QMutexLocker" ) ) );
}

TEST_CASE( "a failed copy removes the partial destination file [R1-core-P3-377]",
           "[core][w5-01][source-contract]" )
{
  const QString text = repoSource( "src/core/qgscopyfiletask.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  const int readFail = text.indexOf( QStringLiteral( "Fail reading from" ) );
  REQUIRE( readFail >= 0 );
  CHECK( text.mid( readFail, 300 ).contains( QStringLiteral( "fileDestination.remove();" ) ) );
  const int writeFail = text.indexOf( QStringLiteral( "Fail writing to" ) );
  REQUIRE( writeFail >= 0 );
  CHECK( text.mid( writeFail, 300 ).contains( QStringLiteral( "fileDestination.remove();" ) ) );
}

TEST_CASE( "schema model with an invalid provider degrades to empty [R1-core-P3-374]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsdatabaseschemamodel.cpp",
    { "if ( !metadata )", "if ( !mConnection )\n    return;" } );
}

TEST_CASE( "data source uri header declares no undefined constructor [R1-core-P3-375]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgsdatasourceuri.h",
    { "QgsDataSourceUri( const QByteArray &uri ) SIP_SKIP;" } );
}

TEST_CASE( "filter proxy comment matches the parent-validity logic [R1-core-P3-379]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsdbfilterproxymodel.cpp",
    { "//if parent is invalid, we have a toplevel item that should be always shown" } );
}

TEST_CASE( "diagram legend items tolerate mismatched color and label lists [R1-core-P3-381]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsdiagramrenderer.cpp",
    { "pix.fill( categoryColors.value( i ) );" } );
  rejectSourceContract( "src/core/qgsdiagramrenderer.cpp",
    { "pix.fill( categoryColors[i] );" } );
}

TEST_CASE( "diagram line placement flags document the serialized bit gap [R1-core-P3-394]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsdiagramrenderer.h",
    { "bit 3 (1 << 3) is intentionally unused" } );
}

TEST_CASE( "elevation slope computation is safe on one-pixel-wide images [R1-core-P3-389]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgselevationmap.cpp",
    { "const int col1 = std::min( 1, imgWidth - 1 );", "colRowToIndex( col1, rowU )" } );
  rejectSourceContract( "src/core/qgselevationmap.cpp",
    { "colRowToIndex( 1, rowU )" } );
}

TEST_CASE( "event tracing state flag is atomic [R1-core-P3-387]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgseventtracing.cpp",
    { "static std::atomic<bool> sIsTracing = false;" } );
}

TEST_CASE( "a canceled picker gatherer still pairs the update signals [R1-core-P3-384]",
           "[core][w5-01][source-contract]" )
{
  const QString text = repoSource( "src/core/qgsfeaturepickermodelbase.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  const int cancelBranch = text.indexOf( QStringLiteral( "gatherer->wasCanceled()" ) );
  REQUIRE( cancelBranch >= 0 );
  const int branchEnd = text.indexOf( QStringLiteral( "delete gatherer;" ), cancelBranch );
  REQUIRE( branchEnd > cancelBranch );
  CHECK( text.mid( cancelBranch, branchEnd - cancelBranch ).contains( QStringLiteral( "emit endUpdate();" ) ) );
}

TEST_CASE( "current-feature reload validates the replacement index [R1-core-P3-385]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsfeaturepickermodelbase.cpp",
    { "if ( mExtraValueIndex >= 0 && mExtraValueIndex < mEntries.count() )" } );
}

TEST_CASE( "feature style computation carries no write-only cache [R1-core-P3-392]",
           "[core][w5-01][source-contract]" )
{
  rejectSourceContract( "src/core/qgsfeaturepickermodelbase.cpp",
    { "mEntryStylesMap" } );
  rejectSourceContract( "src/core/qgsfeaturepickermodelbase.h",
    { "mEntryStylesMap" } );
}

TEST_CASE( "picker insert notification spans exactly the appended rows [R1-core-P3-393]",
           "[core][w5-01][source-contract]" )
{
  requireSourceContract( "src/core/qgsfeaturepickermodelbase.cpp",
    { "beginInsertRows( QModelIndex(), firstRow, firstRow + entries.size() - 1 );" } );
  rejectSourceContract( "src/core/qgsfeaturepickermodelbase.cpp",
    { "beginInsertRows( QModelIndex(), firstRow, entries.size() + 1 );" } );
}

// VD-04-F02: extreme negative precision — negating INT_MIN overflowed
// (signed-overflow UB) and pow(10, huge) returned an inf factor that
// formatted finite inputs as "nan".
TEST_CASE( "qgsDoubleToString extreme negative precision stays sane [VD-04-F02]",
           "[core][w5-01]" )
{
  const QString extreme = qgsDoubleToString( 42.0, std::numeric_limits<int>::min() );
  REQUIRE_FALSE( extreme.contains( QStringLiteral( "nan" ) ) );
  REQUIRE_FALSE( extreme.isEmpty() );

  const QString tiny = qgsDoubleToString( 0.0, -2147483647 );
  REQUIRE_FALSE( tiny.contains( QStringLiteral( "nan" ) ) );
  REQUIRE( tiny == QStringLiteral( "0" ) );
}
