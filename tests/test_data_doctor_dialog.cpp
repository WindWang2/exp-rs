/***************************************************************************
  tests/test_data_doctor_dialog.cpp — Data Doctor panel offscreen suite (track 02 WP A).

  Seams under test (public surface only):
  * DataDoctorDialog input surface (addPath/paths, duplicate suppression)
  * real async examination through the sanctioned RsScanPool + marshal_ui
  * findings table projection (rows, severity token colors)
  * remediation → repair-operator mapping (registry-backed, advice-only
    findings stay unmapped)
  * cancellation marks the unexamined items honestly
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QFile>
#include <QtTest>
#include <QPointer>
#include <QTemporaryDir>

#include <filesystem>
#include <string>
#include <vector>

#include "app/dialogs/data_doctor_dialog.h"
#include "app/widgets/rs_scan_pool.h"
#include "geospatial/raster/raster_writer.h"

#include <qgsapplication.h>

namespace fs = std::filesystem;

namespace
{
void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_data_doctor_dialog";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

void makeSimpleTif( const QString &path )
{
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
    path.toStdString(), 32, 32, { {} }, sicnu::geo::RasterWriteOptions{} );
  sicnu::geo::RasterWindow full;
  full.width = 32;
  full.height = 32;
  std::vector<double> values( 32ull * 32, 1.0 );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();
}
} // namespace

TEST_CASE( "DataDoctorDialog input surface rejects duplicates and blanks", "[data_doctor][dialog]" )
{
  ensureQgisApplication();
  sicnu::app::DataDoctorDialog dialog;

  CHECK( dialog.findingCount() == 0 );
  CHECK_FALSE( dialog.examinationBusy() );

  dialog.addPath( QStringLiteral( "/tmp/a.tif" ) );
  dialog.addPath( QStringLiteral( "/tmp/a.tif" ) ); // duplicate suppressed
  dialog.addPath( QStringLiteral( "   " ) );        // blank suppressed
  CHECK( dialog.paths().size() == 1 );
}

TEST_CASE( "DataDoctorDialog examines a dataset through the scan pool and projects findings", "[data_doctor][dialog][async]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString good = dir.filePath( QStringLiteral( "good.tif" ) );
  makeSimpleTif( good );

  sicnu::app::DataDoctorDialog dialog;
  dialog.addPath( good );
  bool finished = false;
  int completedCount = -1;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&]( int completed, int cancelled, int timedOut ) {
                      finished = true;
                      completedCount = completed;
                      CHECK( cancelled == 0 );
                      CHECK( timedOut == 0 );
                    } );

  dialog.startExamination();
  CHECK( dialog.examinationBusy() );
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );
  CHECK_FALSE( dialog.examinationBusy() );
  CHECK( completedCount == 1 );
  REQUIRE( dialog.findingCount() > 0 );

  // First row carries the readability finding with token-colored severity.
  const QString firstRow = dialog.findingText( 0 );
  CHECK( firstRow.contains( QStringLiteral( "readability" ) ) );
  CHECK( firstRow.contains( QStringLiteral( "ok" ) ) );
  CHECK_FALSE( dialog.lastSummary().isEmpty() );
}

TEST_CASE( "DataDoctorDialog cancellation marks unexamined items honestly", "[data_doctor][dialog][cancel]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  sicnu::app::DataDoctorDialog dialog;
  // Many slow-ish inputs (each runs a full doctor pass) so the cancel marker
  // lands while items are still unstarted.
  const int kPathCount = 64;
  for ( int i = 0; i < kPathCount; ++i )
    dialog.addPath( dir.filePath( QStringLiteral( "missing_%1.tif" ).arg( i ) ) );

  int cancelledCount = -1;
  int completedCount = -1;
  bool finished = false;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&]( int completed, int cancelled, int ) {
                      finished = true;
                      completedCount = completed;
                      cancelledCount = cancelled;
                    } );

  dialog.startExamination();
  CHECK( dialog.examinationBusy() );
  dialog.cancelExamination(); // cooperative stop at the next phase boundary

  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 60000 ) );
  CHECK_FALSE( dialog.examinationBusy() );
  // Every item lands in exactly one bucket; the cancel marker must reach the
  // batch before all 64 finished (kernel checks it before every file).
  CHECK( completedCount + cancelledCount == kPathCount );
  CHECK( cancelledCount >= kPathCount - 2 );
}

TEST_CASE( "DataDoctorDialog projects unreadable inputs as error findings without a speculative repair", "[data_doctor][dialog][repair]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString missing = dir.filePath( QStringLiteral( "absent.tif" ) );
  sicnu::app::DataDoctorDialog dialog;
  dialog.addPath( missing );
  bool finished = false;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&finished]( int, int, int ) { finished = true; } );

  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );

  REQUIRE( dialog.findingCount() > 0 );
  bool sawError = false;
  for ( int row = 0; row < dialog.findingCount(); ++row )
    if ( dialog.findingText( row ).contains( QStringLiteral( " | error | " ) ) )
      sawError = true;
  CHECK( sawError );

  // The first (readability error) row surfaces remediation advice; that advice
  // names no registered operator, so no speculative repair is offered.
  CHECK_FALSE( dialog.selectedRemediationAdvice().isEmpty() );
  CHECK( dialog.selectedRepairOperator().isEmpty() );
}

// ── phase-2 WP A: report export (sicnu.doctor-report/1) ────────────────────

TEST_CASE( "DataDoctorDialog exports the examination report as JSON and HTML", "[data_doctor][dialog][export]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString good = dir.filePath( QStringLiteral( "good.tif" ) );
  makeSimpleTif( good );

  sicnu::app::DataDoctorDialog dialog;
  // Nothing examined yet: both formats refuse honestly.
  CHECK_FALSE( dialog.exportReport( dir.filePath( QStringLiteral( "premature.json" ) ),
                                    QStringLiteral( "json" ) ) );

  dialog.addPath( good );
  bool finished = false;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&finished]( int, int, int ) { finished = true; } );
  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );

  const QString jsonPath = dir.filePath( QStringLiteral( "report.json" ) );
  const QString htmlPath = dir.filePath( QStringLiteral( "report.html" ) );
  REQUIRE( dialog.exportReport( jsonPath, QStringLiteral( "json" ) ) );
  REQUIRE( dialog.exportReport( htmlPath, QStringLiteral( "html" ) ) );

  QFile jsonFile( jsonPath );
  REQUIRE( jsonFile.open( QIODevice::ReadOnly ) );
  const QByteArray json = jsonFile.readAll();
  QFile htmlFile( htmlPath );
  REQUIRE( htmlFile.open( QIODevice::ReadOnly ) );
  const QByteArray html = htmlFile.readAll();
  CHECK( json.contains( "\"sicnu.doctor-report/1\"" ) );
  CHECK( json.contains( "\"generatedAt\"" ) );
  CHECK( json.contains( "\"findings\"" ) );
  CHECK( json.contains( "\"summary\"" ) );
  CHECK( json.toStdString().find( good.toStdString() ) != std::string::npos );

  CHECK( html.startsWith( "<!DOCTYPE html>" ) );
  CHECK( html.contains( "Data Doctor report" ) );
  // The dataset path round-trips through the same escape (no markup chars in
  // a plain path, so it appears verbatim); the finding text is escaped.
  CHECK( html.toStdString().find( good.toStdString() ) != std::string::npos );

  // Unknown formats and empty paths refuse.
  CHECK_FALSE( dialog.exportReport( dir.filePath( QStringLiteral( "x.md" ) ),
                                    QStringLiteral( "markdown" ) ) );
  CHECK_FALSE( dialog.exportReport( QString(), QStringLiteral( "json" ) ) );
}

// ── phase-2 WP A: repair audit trail ───────────────────────────────────────

TEST_CASE( "DataDoctorDialog audit trail records only real repair submissions", "[data_doctor][dialog][audit]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString missing = dir.filePath( QStringLiteral( "absent.tif" ) );
  sicnu::app::DataDoctorDialog dialog;
  const QString auditFile = dir.filePath( QStringLiteral( "audit.jsonl" ) );
  dialog.setAuditPath( auditFile );
  CHECK( dialog.auditPath() == auditFile );

  dialog.addPath( missing );
  bool finished = false;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&finished]( int, int, int ) { finished = true; } );
  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );

  REQUIRE( dialog.findingCount() > 0 );
  // This finding's advice names no registered operator, so the submit path
  // must refuse BEFORE both the Task Center seam and the audit write.
  CHECK( dialog.selectedRepairOperator().isEmpty() );
  dialog.submitSelectedRepair();
  CHECK_FALSE( QFile( auditFile ).exists() );
}

// ── Outputs phase-5 (GOAL 05 五期 / WP-D, gate 5 — adjudicated add-on, the
// track's DECISIONS D-8): the examination summary carries the
// "可回收的临时产物" hint line — the bounded dry-run retention evaluation
// over the governed outputs (zero with no governed store open; never
// deletes anything).

TEST_CASE( "DataDoctorDialog summary carries the recoverable-temp-products hint",
           "[data_doctor][dialog][async]" )
{
  ensureQgisApplication();
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const QString good = dir.filePath( QStringLiteral( "good.tif" ) );
  makeSimpleTif( good );

  sicnu::app::DataDoctorDialog dialog;
  dialog.addPath( good );
  bool finished = false;
  QObject::connect( &dialog, &sicnu::app::DataDoctorDialog::examinationFinished,
                    [&]( int, int, int ) { finished = true; } );

  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );
  CHECK( dialog.lastSummary().contains( QStringLiteral( "Recoverable temp products" ),
                                        Qt::CaseInsensitive ) );
}
