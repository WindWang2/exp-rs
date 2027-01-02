// test_autosave_background.cpp — GOAL 03 (autosave-background-write-202701,
// ADR 0226): the autosave must not occupy the UI thread. Gates, all driving
// the REAL QgisDesktopWindow offscreen with an isolated QSettings root (same
// fixture discipline as test_session_window_wiring):
//
//   measurement — trigger-to-return medians, few/many layers (A/B harness:
//                 the same case produced the pre-change sync baseline and
//                 produces the post-change staging numbers, BASELINE §4);
//   responsive  — a 2 s background-write delay keeps the GUI thread free
//                 (≥ 20 zero-ms timer fires) and does not inflate the
//                 trigger-to-return time by more than 50 ms;
//   equivalence — staged bytes force Absolute + the published copy repairs
//                 the entry; recovery reads of the sync-baseline file and
//                 the background file agree on layers and key properties;
//   merge       — two save moments during one in-flight publish → exactly
//                 two publishes, final file = last modification;
//   failure     — a refused publish keeps the previous autosave + marker,
//                 reports the typed error and stretches the backoff;
//   flush       — an in-flight write within the 5 s bound is flushed before
//                 the clear; a stuck one falls back to the synchronous
//                 write and leaves a VALID sidecar when the clear fails.
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "support/qt_lifecycle.h"
#include "support/qsettings_redirect.h"

#include "main_window.h"
#include "session/autosave_store.h"
#include "session/autosave_writer.h"
#include "workbench/inspector_host.h"
#include "notification_store.h"

#include <exprs/plugin_registry.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <qgsproject.h>
#include <qgsvectorlayer.h>

#include <algorithm>
#include <chrono>
#include <vector>

// Static-init bootstrap: one QgsApplication + an isolated QSettings root, so
// preference writes in these cases never touch the real profile.
namespace
{

int fake_argc = 1;
char fake_argv_0[] = "test_autosave_background";
char *fake_argv[] = { fake_argv_0, nullptr };

QApplication *ensureApp()
{
  static exprs_test::QSettingsUserRootRedirect settingsRoot;
  if ( !QCoreApplication::instance() )
  {
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "autosave-background" ) );
    return sicnu::test::qtlifecycle::heapQgsApplication( fake_argc, fake_argv,
                                                        /*guiEnabled=*/true );
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}

// A mid-test REQUIRE failure must not leak a nonzero delay hook into the
// next case (review R2-P3-9): this restores the production default when the
// case scope ends. Declare it before setting a nonzero delay; on a green run
// it is a no-op (every case already resets to 0 itself).
struct AutosaveDelayReset
{
  ~AutosaveDelayReset() { sicnu::app::session::AutosaveWriter::setWriteDelayForTesting( 0 ); }
};

bool writeValidProject( const QString &path )
{
  QgsProject probe;
  return probe.write( path );
}

struct WindowFixture
{
  QgisDesktopWindow window;
  WindowFixture()
  {
    window.show();
    QTest::qWaitForWindowExposed( &window );
  }

  ~WindowFixture()
  {
    // InspectorHost's implicit destructor lets QWidget delete section
    // children after its QList member is gone; the destroyed callbacks then
    // mutate a dead QList (pre-existing, outside this track). Delete sections
    // explicitly while the host is alive so its callbacks stay valid.
    for ( sicnu::app::InspectorHost *host : window.findChildren<sicnu::app::InspectorHost *>() )
    {
      for ( sicnu::app::InspectorSection *section : host->sections() )
        delete section;
    }
  }
};

QgsVectorLayer *makeMemoryLayer( const QString &name )
{
  auto *layer = new QgsVectorLayer(
    QStringLiteral( "Point?crs=EPSG:4326&field=id:integer" ), name, QStringLiteral( "memory" ) );
  return layer;
}

void addMemoryLayers( int count )
{
  for ( int i = 0; i < count; ++i )
    QgsProject::instance()->addMapLayer(
      makeMemoryLayer( QStringLiteral( "layer-%1" ).arg( i ) ), true, false );
}

long long medianOf( std::vector<long long> samples )
{
  std::sort( samples.begin(), samples.end() );
  return samples.empty() ? -1 : samples[samples.size() / 2];
}

/// Drains queued completions until the background publish count reaches
/// @p targetCount and the writer is idle (bounded; the test fails via the
/// returned flag rather than hanging).
bool awaitPublishes( QgisDesktopWindow &window, long long targetCount, int timeoutMs )
{
  const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
  while ( QDateTime::currentMSecsSinceEpoch() < deadline )
  {
    QTest::qWait( 20 );
    if ( !window.autosaveWriteBusy()
         && sicnu::app::session::AutosaveWriter::publishCountForTesting() >= targetCount )
      return true;
  }
  return !window.autosaveWriteBusy()
         && sicnu::app::session::AutosaveWriter::publishCountForTesting() >= targetCount;
}

QString stagingFileFor( qint64 pid )
{
  const QString stagingDir = QStandardPaths::writableLocation( QStandardPaths::TempLocation );
  const QString prefix = QStringLiteral( "sicnu-autosave-%1-" ).arg( pid );
  const QFileInfoList entries =
    QDir( stagingDir ).entryInfoList( { prefix + QStringLiteral( "*.qgs" ) }, QDir::Files,
                                      QDir::Time );
  return entries.isEmpty() ? QString() : entries.first().absoluteFilePath();
}

} // namespace

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

using namespace sicnu::app::session;

// ── WP-A measurement harness (A/B against the pre-change sync path) ────────

// The measurement numbers are DATA, not pass/fail assertions: the harness
// prints trigger-to-return medians for the A/B comparison in BASELINE.md §4.
TEST_CASE( "measurement: autosave trigger-to-return medians (few / many layers)",
           "[autosave_background][measurement]" )
{
  ensureApp();
  AutosaveWriter::setWriteDelayForTesting( 0 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "measure.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );

  for ( const int layerCount : { 3, 40 } )
  {
    addMemoryLayers( layerCount );

    std::vector<long long> samples;
    for ( int run = 0; run < 5; ++run )
    {
      // A post-change run must not sample a busy-merge return: drain the
      // previous publish first (a no-op on the synchronous pre-change path).
      REQUIRE( awaitPublishes( fx.window,
                               AutosaveWriter::publishCountForTesting(), 15000 ) );
      QgsProject::instance()->setDirty( true );
      QElapsedTimer timer;
      timer.start();
      const bool accepted = fx.window.writeAutosaveSidecar();
      const long long elapsedMs = timer.elapsed();
      REQUIRE( accepted );
      samples.push_back( elapsedMs );
      QTest::qWait( 10 );
    }
    REQUIRE( awaitPublishes( fx.window,
                             AutosaveWriter::publishCountForTesting(), 15000 ) );

    UNSCOPED_INFO( "MEASUREMENT layers=" << layerCount
                                         << " medianTriggerToReturnMs=" << medianOf( samples ) );
    // …and the write must actually have produced a sidecar.
    CHECK( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
  }
}

// ── Gate 1: the UI thread never waits for the disk ─────────────────────────

TEST_CASE( "responsive: a 2 s background delay keeps the GUI thread free",
           "[autosave_background][responsive]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;
  AutosaveWriter::setWriteDelayForTesting( 2000 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "responsive.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 12 );
  QgsProject::instance()->setDirty( true );

  const long long before = AutosaveWriter::publishCountForTesting();

  int zeroMsFires = 0;
  QTimer zeroMs;
  zeroMs.setInterval( 0 );
  QObject::connect( &zeroMs, &QTimer::timeout, [&zeroMsFires] { ++zeroMsFires; } );
  zeroMs.start();

  QElapsedTimer trigger;
  trigger.start();
  REQUIRE( fx.window.writeAutosaveSidecar() );
  const long long triggerToReturnMs = trigger.elapsed();

  const bool landed = awaitPublishes( fx.window, before + 1, 12000 );
  zeroMs.stop();
  AutosaveWriter::setWriteDelayForTesting( 0 );

  REQUIRE( landed );
  // The 2 s background delay must not appear in the UI thread's trigger-to-
  // return time (GOAL gate 1: serialize + ≤ 50 ms), and the zero-ms event-
  // loop timer must have kept firing throughout one autosave (≥ 20 fires).
  INFO( "triggerToReturnMs=" << triggerToReturnMs << " zeroMsFires=" << zeroMsFires );
  CHECK( triggerToReturnMs < 2000 );
  CHECK( zeroMsFires >= 20 );
}

TEST_CASE( "responsive: background delay does not inflate trigger-to-return",
           "[autosave_background][responsive]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "responsive-delta.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 12 );

  auto timedWrite = [&fx]() {
    // Drain any previous publish first (await its CURRENT count — waiting
    // for a not-yet-triggered publish would time out).
    const long long current = sicnu::app::session::AutosaveWriter::publishCountForTesting();
    REQUIRE( awaitPublishes( fx.window, current, 15000 ) );
    QgsProject::instance()->setDirty( true );
    QElapsedTimer timer;
    timer.start();
    REQUIRE( fx.window.writeAutosaveSidecar() );
    const long long elapsedMs = timer.elapsed();
    return elapsedMs;
  };

  AutosaveWriter::setWriteDelayForTesting( 0 );
  const long long undelayedMs = timedWrite();

  AutosaveWriter::setWriteDelayForTesting( 2000 );
  const long long delayedMs = timedWrite();
  AutosaveWriter::setWriteDelayForTesting( 0 );

  INFO( "undelayedMs=" << undelayedMs << " delayedMs=" << delayedMs );
  // The ONLY difference between the two runs is the injected background
  // delay; the UI-thread cost must not grow with it (GOAL gate 1: ≤ 50 ms).
  CHECK( delayedMs - undelayedMs <= 50 );
}

// ── Gate 2: the published file equals the staged intent + recovers ────────

TEST_CASE( "equivalence: staged bytes force Absolute, publish repairs the "
           "entry, and recovery reads agree with the sync baseline",
           "[autosave_background][equivalence]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;
  AutosaveWriter::setWriteDelayForTesting( 0 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "equivalence.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 5 );

  // Legacy-shape baseline: the pre-change SYNCHRONOUS write (relative
  // sources resolved against the sidecar dir, no staging) — the bytes the
  // background write must recover identically.
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecarSync() );
  const std::string copyPath =
    AutosaveStore::sidecarProjectPathFor( projectPath.toStdString() );
  QFile legacyFile( QString::fromStdString( copyPath ) );
  REQUIRE( legacyFile.open( QIODevice::ReadOnly ) );
  const QByteArray legacyBytes = legacyFile.readAll();
  legacyFile.close();
  REQUIRE( !legacyBytes.isEmpty() );
  const QString legacySnapshot = tmp.filePath( QStringLiteral( "legacy-shape.qgs" ) );
  QFile::remove( legacySnapshot );
  { QFile out( legacySnapshot ); REQUIRE( out.open( QIODevice::WriteOnly ) ); out.write( legacyBytes ); }

  // Background write of the SAME state: staged bytes carry the forced
  // Absolute entry; the published copy must have it repaired.
  AutosaveWriter::setWriteDelayForTesting( 800 );
  const long long before = AutosaveWriter::publishCountForTesting();
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  const QString stagedPath = stagingFileFor( QCoreApplication::applicationPid() );
  QFile stagedFile( stagedPath );
  QByteArray stagedBytes;
  REQUIRE( stagedFile.open( QIODevice::ReadOnly ) );
  stagedBytes = stagedFile.readAll();
  stagedFile.close();
  REQUIRE( stagedBytes.contains( "<properties name=\"Absolute\" type=\"bool\">true</properties>" ) );
  REQUIRE( awaitPublishes( fx.window, before + 1, 12000 ) );
  AutosaveWriter::setWriteDelayForTesting( 0 );

  QFile publishedFile( QString::fromStdString( copyPath ) );
  REQUIRE( publishedFile.open( QIODevice::ReadOnly ) );
  const QByteArray publishedBytes = publishedFile.readAll();
  publishedFile.close();
  REQUIRE( !publishedBytes.isEmpty() );
  CHECK( publishedBytes != legacyBytes ); // listed differences (ADR 0226)
  // The worker repaired the Paths/Absolute ENTRY back to the project's
  // original state. Every project carries the entry explicitly as "false"
  // (QgsProject::clear() writes it), so the repaired bytes match the sync
  // write's entry exactly; the staged bytes carried the forced "true".
  CHECK( publishedBytes.contains( "<properties name=\"Absolute\" type=\"bool\">false</properties>" ) );

  // Recovery-path equivalence (GOAL gate 2 fallback): both files are read
  // the way RecoveryDialog reads the sidecar — the layer list and the key
  // per-layer properties must agree.
  QgsProject legacyReader;
  REQUIRE( legacyReader.read( legacySnapshot ) );
  QgsProject backgroundReader;
  REQUIRE( backgroundReader.read( QString::fromStdString( copyPath ) ) );

  const QMap<QString, QgsMapLayer *> legacyLayers = legacyReader.mapLayers();
  const QMap<QString, QgsMapLayer *> backgroundLayers = backgroundReader.mapLayers();
  REQUIRE( legacyLayers.size() == backgroundLayers.size() );

  QMap<QString, QString> legacyByKey;
  for ( QgsMapLayer *layer : legacyLayers )
    legacyByKey.insert( layer->name(),
                        QStringLiteral( "%1|%2|%3" )
                          .arg( layer->crs().authid(),
                                layer->isValid() ? QStringLiteral( "1" )
                                                 : QStringLiteral( "0" ),
                                layer->providerType() ) );
  for ( QgsMapLayer *layer : backgroundLayers )
  {
    const QString key = QStringLiteral( "%1|%2|%3" )
                          .arg( layer->crs().authid(),
                                layer->isValid() ? QStringLiteral( "1" )
                                                 : QStringLiteral( "0" ),
                                layer->providerType() );
    REQUIRE( legacyByKey.contains( layer->name() ) );
    CHECK( legacyByKey.value( layer->name() ) == key );
  }

  // …and the sidecar marker still validates the published copy.
  const AutosaveReadResult sidecar = AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( sidecar.status == AutosaveReadStatus::Ok );
}

// ── Gate 3: in-flight merge — never a queue ───────────────────────────────

TEST_CASE( "merge: two save moments during one publish produce exactly two "
           "writes and the final file reflects the last modification",
           "[autosave_background][merge]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;
  AutosaveWriter::setWriteDelayForTesting( 1500 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "merge.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 4 );

  const long long before = AutosaveWriter::publishCountForTesting();

  // First save moment: serialized state carries title "merge-first".
  QgsProject::instance()->writeEntry( QStringLiteral( "sicnu-autosave-test" ),
                                      QStringLiteral( "/merge" ), QStringLiteral( "merge-first" ) );
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );

  // Second save moment WHILE the first publish is in flight: the call must
  // merge (return accepted immediately, no queue, no second serialization).
  REQUIRE( fx.window.autosaveWriteBusy() );
  QElapsedTimer secondCall;
  secondCall.start();
  QgsProject::instance()->writeEntry( QStringLiteral( "sicnu-autosave-test" ),
                                      QStringLiteral( "/merge" ), QStringLiteral( "merge-second" ) );
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  CHECK( secondCall.elapsed() <= 50 );

  // Exactly two publishes; the final file carries the LAST modification.
  REQUIRE( awaitPublishes( fx.window, before + 2, 15000 ) );
  AutosaveWriter::setWriteDelayForTesting( 0 );
  CHECK( AutosaveWriter::publishCountForTesting() == before + 2 );

  const std::string copyPath =
    AutosaveStore::sidecarProjectPathFor( projectPath.toStdString() );
  QFile published( QString::fromStdString( copyPath ) );
  REQUIRE( published.open( QIODevice::ReadOnly ) );
  const QByteArray bytes = published.readAll();
  CHECK( bytes.contains( "merge-second" ) );
  CHECK( !bytes.contains( "merge-first" ) );
  const AutosaveReadResult sidecar = AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( sidecar.status == AutosaveReadStatus::Ok );
}

// ── Gate 4a: failure keeps the previous autosave, reports, stretches ──────

TEST_CASE( "failure: a refused background publish keeps the previous autosave "
           "and stretches the backoff",
           "[autosave_background][failure]" )
{
  ensureApp();
  AutosaveWriter::setWriteDelayForTesting( 0 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "failure.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 3 );

  // A good autosave first: marker t1 + copy C1.
  const long long before = AutosaveWriter::publishCountForTesting();
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  REQUIRE( awaitPublishes( fx.window, before + 1, 12000 ) );
  const AutosaveReadResult previous = AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( previous.status == AutosaveReadStatus::Ok );
  const long long previousSavedAtMs = previous.summary.savedAtMs;

  // Make the publish stage fail at the marker-invalidate step (unwritable
  // sidecar directory) and fire another save moment.
  const QString sidecarDir = QString::fromStdString(
    AutosaveStore::sidecarDirFor( projectPath.toStdString() ) );
  REQUIRE( QFile( sidecarDir ).setPermissions(
    QFileDevice::ReadOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther
    | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther ) );

  sicnu::app::NotificationFilter autosaveFilter;
  autosaveFilter.sources = { "autosave" };
  const qint64 notificationsBefore =
    sicnu::app::NotificationStore::instance().list( autosaveFilter ).size();
  QgsProject::instance()->setDirty( true );
  const bool accepted = fx.window.writeAutosaveSidecar();
  REQUIRE( accepted );
  // The failure surfaces through the queued completion, not the publish
  // counter (a refused publish never counts).
  REQUIRE( fx.window.waitForAutosaveWriteMs( 12000 ) );
  QTest::qWait( 300 ); // deliver the queued completion (notifications)

  // The typed failure landed in the channel. (The same-invocation backoff
  // notification merges onto this row — the store collapses same-source
  // writes within 250 ms — so the stretch is asserted after a SECOND
  // failing round below, outside the merge window.)
  const std::vector<sicnu::app::NotificationRecord> round1 =
    sicnu::app::NotificationStore::instance().list( autosaveFilter );
  REQUIRE( round1.size() >= notificationsBefore + 1 );
  bool sawTypedError = false;
  for ( const sicnu::app::NotificationRecord &record : round1 )
  {
    if ( record.detail.find( "cannot invalidate the autosave marker" ) != std::string::npos )
      sawTypedError = true;
  }
  CHECK( sawTypedError );

  // A second failing attempt, OUTSIDE the 250 ms merge window: the stretch
  // notification (factor 2 → 4) lands as its own row.
  const qint64 afterRound1 = sicnu::app::NotificationStore::instance().list( autosaveFilter ).size();
  QTest::qWait( 300 );
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  REQUIRE( fx.window.waitForAutosaveWriteMs( 12000 ) );
  QTest::qWait( 300 );

  // Restore permissions so cleanup and later cases work.
  QFile( sidecarDir ).setPermissions(
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
    | QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup
    | QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther );

  // The previous autosave is intact: marker validates the untouched copy.
  const AutosaveReadResult after = AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( after.status == AutosaveReadStatus::Ok );
  CHECK( after.summary.savedAtMs == previousSavedAtMs );

  const std::vector<sicnu::app::NotificationRecord> round2 =
    sicnu::app::NotificationStore::instance().list( autosaveFilter );
  bool sawStretch = false;
  for ( const sicnu::app::NotificationRecord &record : round2 )
  {
    if ( record.detail.find( "the interval is stretched" ) != std::string::npos )
      sawStretch = true;
  }
  CHECK( round2.size() >= afterRound1 + 1 );
  CHECK( sawStretch );
}

// ── Gate 4b: close flush — bounded wait, then the synchronous fallback ────

TEST_CASE( "flush: an in-flight write within the bound is flushed before the clear",
           "[autosave_background][flush]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;
  AutosaveWriter::setWriteDelayForTesting( 1200 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "flush.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 3 );

  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  REQUIRE( fx.window.autosaveWriteBusy() );

  QElapsedTimer flushTimer;
  flushTimer.start();
  fx.window.clearAutosaveSidecar( projectPath );
  const long long flushMs = flushTimer.elapsed();
  AutosaveWriter::setWriteDelayForTesting( 0 );

  // The publish landed (flushed), then the clear removed the sidecar.
  CHECK( flushMs < 4500 ); // well under the 5 s bound
  CHECK_FALSE( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
  REQUIRE( fx.window.waitForAutosaveWriteMs( 12000 ) );
}

TEST_CASE( "flush: a stuck write past the bound falls back to the synchronous "
           "write, which produces a valid sidecar",
           "[autosave_background][flush]" )
{
  ensureApp();
  AutosaveDelayReset delayReset;
  AutosaveWriter::setWriteDelayForTesting( 9000 );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "flush-timeout.qgs" ) );

  WindowFixture fx;
  REQUIRE( writeValidProject( projectPath ) );
  REQUIRE( fx.window.openProjectFrom( projectPath ) );
  addMemoryLayers( 3 );

  const long long before = AutosaveWriter::publishCountForTesting();
  QgsProject::instance()->setDirty( true );
  REQUIRE( fx.window.writeAutosaveSidecar() );
  REQUIRE( fx.window.autosaveWriteBusy() );

  // The flush wait respects the 5 s bound and abandons the stuck job.
  QElapsedTimer waitTimer;
  waitTimer.start();
  CHECK_FALSE( fx.window.waitForAutosaveWriteMs( 5000 ) );
  const long long waitMs = waitTimer.elapsed();
  CHECK( waitMs >= 4500 );  // the bound was actually waited
  CHECK( waitMs < 6000 );   // …and not overshot

  // GOAL default 2 (close-flush timeout fallback): the pre-change
  // SYNCHRONOUS write. It runs on the calling thread, produces exactly the
  // recovery bytes of the pre-background implementation, and the abandoned
  // worker (publish mutex shared) can never interleave with it.
  QElapsedTimer syncTimer;
  syncTimer.start();
  REQUIRE( fx.window.writeAutosaveSidecarSync() );
  const AutosaveReadResult sidecar = AutosaveStore::readSidecar( projectPath.toStdString() );
  REQUIRE( sidecar.status == AutosaveReadStatus::Ok );
  QFile published( QString::fromStdString(
    AutosaveStore::sidecarProjectPathFor( projectPath.toStdString() ) ) );
  REQUIRE( published.open( QIODevice::ReadOnly ) );
  const QByteArray bytes = published.readAll();
  // QDomDocument::save writes the DOCTYPE prolog, not an XML declaration.
  CHECK( bytes.startsWith( "<!DOCTYPE qgis" ) );

  // The fallback is NOT a background publish (its validity is proven above);
  // the abandoned worker never published after it.
  CHECK( AutosaveWriter::publishCountForTesting() == before );
  INFO( "syncFallbackMs=" << syncTimer.elapsed() << " flushWaitMs=" << waitMs );

  // The clear still runs under the publish lock: no publish-after-clear,
  // and the abandoned job's stage discards when it eventually wakes.
  AutosaveWriter::setWriteDelayForTesting( 0 );
  fx.window.clearAutosaveSidecar( projectPath );
  CHECK_FALSE( AutosaveStore::sidecarExists( projectPath.toStdString() ) );
  REQUIRE( fx.window.waitForAutosaveWriteMs( 15000 ) );
  CHECK( AutosaveWriter::publishCountForTesting() == before );
}
