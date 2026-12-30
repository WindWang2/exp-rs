// test_app_wave5_review2739_pins.cpp — wave-5 source-contract pins for the
// #2739 fixes that shipped without any regression test (subagent #1 audit:
// #2723, #2724, #2725 ×2 dialogs, #2732). Source-contract lane: reads
// production text, links no production library (mirrors the
// test_r22_workbench_ui_contract.cpp pattern — readSource + REQUIRE).
//
// Pins are written so they FAIL on the pre-#2739 shapes:
//  - #2723: the cancel branch must report counts, not success;
//  - #2724: STAC batch callbacks must marshal to qApp (queued), never run
//    the QPointer dereference on the kernel worker thread;
//  - #2725: export handlers must check the writer result and warn on
//    failure, and write via QFile (QString path, UTF-16-safe on Windows);
//  - #2732: the OBIA range-radius tip must say "spectral distance", never
//    the old "metres" claim.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

namespace
{

QString readSource( const QString &relativePath )
{
  // CMAKE_SOURCE_DIR is the compile-time authority; do not guess sibling
  // build-tree layouts (which made the oracle depend on where it was run).
  QFile f( QStringLiteral( "%1/%2" ).arg( QStringLiteral( CMAKE_SOURCE_DIR ), relativePath ) );
  if ( f.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return QString::fromUtf8( f.readAll() );
  return {};
}

} // namespace

TEST_CASE( "wave5 #2723: batch cancel reports counts instead of success",
           "[app][wave5][contract]" )
{
  const QString text = readSource( QStringLiteral( "src/app/dialogs/batch_processing_dialog.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // The counted cancel message is surfaced twice (#2739): the status label
  // during the run and the QMessageBox on the `} else if (m_canceled)`
  // completion branch — the branch that replaced the old unconditional
  // success report.
  const QString message = QStringLiteral( "Batch processing cancelled: %1 succeeded, %2 failed" );
  REQUIRE( text.contains( message ) );

  const QString branchHead = QStringLiteral( "} else if (m_canceled) {" );
  REQUIRE( text.contains( branchHead ) );
  const int branch = text.indexOf( branchHead );
  const QString tail = text.mid( branch, 700 );
  CHECK( tail.contains( QStringLiteral( "QMessageBox::warning" ) ) );
  CHECK( tail.contains( message ) );

  // X-TE-01-F02: the message literals alone are mutation-blind — swapping
  // the cancel branch's format args (wrong counts) or making the dispatch
  // above unreachable keeps every literal intact. Pin both surfaces to the
  // real counters and pin the dispatch that keeps the cancel branch
  // reachable (it only runs while m_batchFail == 0).
  const QString countedArgs = QStringLiteral( ".arg(m_batchSuccess).arg(m_batchFail)" );
  CHECK( tail.contains( countedArgs ) );
  CHECK( text.contains( QStringLiteral( "if (m_batchFail > 0) {" ) ) );

  // The status-label surface carries the same counted message.
  const int label = text.indexOf( message );
  REQUIRE( label >= 0 );
  const QString labelTail = text.mid( text.lastIndexOf( QStringLiteral( "if (m_canceled)" ), label ), 300 );
  CHECK( labelTail.contains( message ) );
  CHECK( labelTail.contains( countedArgs ) );
}

TEST_CASE( "wave5 #2724: STAC batch progress callbacks marshal to qApp",
           "[app][wave5][contract]" )
{
  const QString text = readSource( QStringLiteral( "src/app/dialogs/stac_browser_dialog.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // R2-02 fix (#2739): every COG batch callback receiver is qApp (queued
  // connection onto the GUI thread) — never self.data(), which dereferences
  // the QPointer on the kernel worker thread.
  CHECK( text.contains( QStringLiteral( "qApp, [self, generation, done, total]" ) ) );
  CHECK( text.contains( QStringLiteral( "qApp, [self, generation, json]" ) ) );
  CHECK( text.contains( QStringLiteral( "qApp, [self, generation]" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "self.data(), [self, generation" ) ) );
}

TEST_CASE( "wave5 #2725: data doctor export warns on failure and writes via QSaveFile",
           "[app][wave5][contract]" )
{
  const QString text = readSource( QStringLiteral( "src/app/dialogs/data_doctor_dialog.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // Export handlers check the writer result and warn; the writer is a
  // QSaveFile carrying the QString path (ofstream(toStdString()) drops
  // non-ASCII paths through the narrow ANSI code page) staged atomically:
  // bytes land via a write/flush that is cancelWriting() on failure and
  // commit() (a rename) on success, so a torn report can never replace a
  // complete previous one (X-EN-04 idiom; 13300e82aa / PR #3011 moved the
  // writer off plain QFile).
  CHECK( text.contains( QStringLiteral( "Failed to write the report." ) ) );
  CHECK( text.contains( QStringLiteral( "!exportReport( file, QStringLiteral( \"json\" ) )" ) ) );
  CHECK( text.contains( QStringLiteral( "!exportReport( file, QStringLiteral( \"html\" ) )" ) ) );
  CHECK( text.contains( QStringLiteral( "QSaveFile out( filePath );" ) ) );
  CHECK( text.contains( QStringLiteral( "out.cancelWriting();" ) ) );
  CHECK( text.contains( QStringLiteral( "return out.commit();" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "std::ofstream out( filePath.toStdString()" ) ) );
}

TEST_CASE( "wave5 #2725: observability metrics export warns on failure",
           "[app][wave5][contract]" )
{
  const QString text =
    readSource( QStringLiteral( "src/app/dialogs/runtime_observability_dialog.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // Both export formats check the writer result, warn, and only persist the
  // last-export directory on success.
  CHECK( text.contains( QStringLiteral( "Failed to write the metrics file." ) ) );
  CHECK( text.contains( QStringLiteral( "!exportMetrics( file, QStringLiteral( \"csv\" ), metricsExportLimit() )" ) ) );
  CHECK( text.contains( QStringLiteral( "!exportMetrics( file, QStringLiteral( \"json\" ), metricsExportLimit() )" ) ) );
}

TEST_CASE( "wave5 #2732: OBIA range-radius tip no longer claims metres",
           "[app][wave5][contract]" )
{
  const QString text = readSource( QStringLiteral( "src/app/obia/rs_obia_main_window.cpp" ) );
  REQUIRE_FALSE( text.isEmpty() );

  // The radius is a spectral distance, not a metre measure (#2732).
  CHECK( text.contains( QStringLiteral( "MeanShift range radius (rs:obia_segment.rangeRadius, spectral distance)." ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "metres" ) ) );
}
