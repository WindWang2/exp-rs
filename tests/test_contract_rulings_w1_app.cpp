// tests/test_contract_rulings_w1_app.cpp — ADR 0224 behavior contracts for
// the app-layer rulings:
//   UI3-02-F06   clipboard paste: untransformable features are SKIPPED and
//                reported, never pasted as untransformed geometry
//   UI3-02-F13   autosave adaptive backoff (bounded growth, capped, returns
//                after two in-budget writes)
//
// Each TEST_CASE pins ONE reading of the ledger entry; an implementation
// switched to the OTHER reading fails the case (mutation check recorded in
// .planning/product-contract-rulings-202612/EVIDENCE.md).
#include <catch2/catch_test_macros.hpp>

#include "qgsclipboard.h"
#include "main_window.h"

#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgsmessagelog.h>
#include <qgsvectorlayer.h>

#include <QFile>
#include <QStringList>

#include <memory>

using sicnu::app::session::AutosaveBackoff;

namespace
{

void ensureQgisApplication()
{
  if ( QCoreApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_contract_rulings_w1_app";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void )application;
  QgsApplication::initQgis();
}

QgsFeature pointFeature( double x, double y, int id )
{
  QgsFeature feature( 1 );
  feature.setId( id );
  feature.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( x, y ) ) );
  return feature;
}

} // namespace

TEST_CASE( "UI3-02-F06: an untransformable feature is skipped and reported, "
           "the rest pastes",
           "[contract_rulings][UI3-02-F06]" )
{
  // Reading (b) / ADR 0224: the #2316 "degrade to untransformed geometry and
  // continue" idiom is superseded. Reading (a) pastes the untransformable
  // feature WITH its source-CRS geometry (silent spatial misplacement) and
  // fails the size and coordinates assertions below.
  ensureQgisApplication();

  auto layer = std::make_unique<QgsVectorLayer>(
    QStringLiteral( "Point?crs=EPSG:4326" ), QStringLiteral( "src" ),
    QStringLiteral( "memory" ) );
  REQUIRE( layer->isValid() );
  QgsFeature valid = pointFeature( 120.0, 30.0, 1 );
  QgsFeature unprojectable = pointFeature( 120.0, 95.0, 2 ); // lat > 90: 4326→3857 throws
  QgsFeature valid2 = pointFeature( 121.0, 31.0, 3 );
  QgsFeatureList features { valid, unprojectable, valid2 };
  layer->dataProvider()->addFeatures( features );
  layer->updateExtents();
  layer->selectAll();

  QgsClipboard clipboard;
  clipboard.replaceWithCopyOf( layer.get() );
  REQUIRE( clipboard.crs().authid() == QStringLiteral( "EPSG:4326" ) );
  REQUIRE( clipboard.copyOf().size() == 3 );

  QStringList logMessages;
  // Context-guarded (review F7): the connection dies with the app instance
  // instead of writing through a dangling reference after the case returns.
  // logMessage() emits messageReceivedWithFormat (messageReceived(QString,
  // QString, MessageLevel) is the deprecated signal the emit path no longer
  // fires), so the capture listens on the emitted signal.
  QObject::connect( QgsApplication::messageLog(),
                    &QgsMessageLog::messageReceivedWithFormat,
                    qApp, [&logMessages]( const QString & message, const QString &, Qgis::MessageLevel, Qgis::StringFormat ) {
                      logMessages.append( message );
                    } );

  const QgsFeatureList pasted = clipboard.transformedCopyOf(
    QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:3857" ) ), layer->fields() );

  // The unprojectable feature is NOT pasted — no silent coordinate misuse.
  REQUIRE( pasted.size() == 2 );
  for ( const QgsFeature &feature : pasted )
  {
    const QgsPointXY point = feature.geometry().asPoint();
    // Web-mercator latitudes never reach the unprojectable input's misplace.
    CHECK( point.y() < 6200000.0 );
    CHECK( point.y() > 3000000.0 );
  }

  // The skip count is reported — never silent.
  bool skipReported = false;
  for ( const QString &message : logMessages )
  {
    if ( message.contains( QStringLiteral( "1 feature(s) could not be projected" ) ) )
      skipReported = true;
  }
  CHECK( skipReported );

  // The clipboard itself keeps the full source (later pastes into a
  // different destination CRS still see every copied feature).
  CHECK( clipboard.copyOf().size() == 3 );
}

TEST_CASE( "UI3-02-F13: the autosave backoff grows with over-budget writes, "
           "caps at 8x, and returns after two in-budget writes",
           "[contract_rulings][UI3-02-F13]" )
{
  // Reading (b) / ADR 0224. Reading (a) (post-hoc notification only, interval
  // never changes) fails the growth assertions; an UNCAPPED backoff fails
  // the cap assertion; an instant return fails the two-writes rule.
  AutosaveBackoff backoff;
  const qint64 budget = 2000;

  // The effective interval starts AT the configured value.
  CHECK( backoff.effectiveIntervalSec( 120 ) == 120 );
  CHECK( backoff.effectiveIntervalSec( 0 ) == 0 ); // 0 = off stays off

  // Over-budget writes stretch the interval (doubling per over-budget
  // write); every stretch reports changed=true.
  CHECK( backoff.onWriteCompleted( 3000, budget ) );  // 1 → 2
  CHECK( backoff.effectiveIntervalSec( 120 ) == 240 );
  CHECK( backoff.onWriteCompleted( 2500, budget ) );  // 2 → 4
  CHECK( backoff.effectiveIntervalSec( 120 ) == 480 );
  CHECK( backoff.onWriteCompleted( 5000, budget ) );  // 4 → 8
  CHECK( backoff.effectiveIntervalSec( 120 ) == 960 );

  // Hard cap: effective interval never exceeds 8 × configured (8 → 8 reports
  // no change).
  CHECK_FALSE( backoff.onWriteCompleted( 9000, budget ) );  // stays 8
  CHECK_FALSE( backoff.onWriteCompleted( 12000, budget ) ); // stays 8
  CHECK_FALSE( backoff.onWriteCompleted( 30000, budget ) ); // stays 8
  CHECK( backoff.effectiveIntervalSec( 120 ) == 960 );
  CHECK( backoff.effectiveIntervalSec( 30 ) == 240 );  // floor cap × configured

  // One in-budget write is not enough to return (avoids flapping).
  CHECK_FALSE( backoff.onWriteCompleted( 100, budget ) );
  CHECK( backoff.effectiveIntervalSec( 120 ) == 960 );

  // Two consecutive in-budget writes return to the configured value.
  CHECK( backoff.onWriteCompleted( 150, budget ) );
  CHECK( backoff.effectiveIntervalSec( 120 ) == 120 );

  // And the cycle can repeat.
  CHECK( backoff.onWriteCompleted( 4000, budget ) );
  CHECK( backoff.effectiveIntervalSec( 120 ) == 240 );
}

TEST_CASE( "UI3-02-F13: the autosave tick and the sidecar write are wired "
           "to the backoff",
           "[contract_rulings][UI3-02-F13]" )
{
  // The machine above pins the backoff POLICY; this pin makes sure the shell
  // actually consults it — a correct policy the tick ignores (interval stays
  // at the configured value) IS reading (a), the post-hoc-notification-only
  // behavior. Source-level like the vendored-chain pins before it: the
  // shell's timer path has no offscreen harness.
  QFile source( QStringLiteral( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/app/main_window.cpp" ) );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( source.readAll() );

  const int tickStart = text.indexOf( QStringLiteral( "void QgisDesktopWindow::autosaveTick()" ) );
  REQUIRE( tickStart > 0 );
  const int writeStart = text.indexOf( QStringLiteral( "bool QgisDesktopWindow::writeAutosaveSidecar()" ) );
  REQUIRE( writeStart > tickStart );
  const int writeEnd = text.indexOf( QStringLiteral( "\n}\n" ), writeStart );
  REQUIRE( writeEnd > writeStart );
  const QString tickBlock = text.mid( tickStart, writeStart - tickStart );
  const QString writeBlock = text.mid( writeStart, writeEnd - writeStart );

  // The tick schedules on the EFFECTIVE interval, not the configured one.
  CHECK( tickBlock.contains( QStringLiteral( "m_autosaveBackoff.effectiveIntervalSec( intervalSec )" ) ) );
  CHECK( !tickBlock.contains( QStringLiteral( "intervalSec ) * 1000" ) ) );

  // Every completed write feeds the backoff its elapsed time against the
  // budget, and a changed effective interval is reported.
  CHECK( writeBlock.contains( QStringLiteral( "m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs )" ) ) );
  CHECK( writeBlock.contains( QStringLiteral( "m_autosaveBackoff.effectiveIntervalSec( configuredSec )" ) ) );
  CHECK( writeBlock.contains( QStringLiteral( "notifyAutosaveIssue" ) ) );
}
