// test_app_wave5_export_behavior.cpp — wave-5 behavioral regression for the
// #2725 export-failure fix (offscreen dialog lane, mirrors
// test_data_doctor_dialog.cpp: QgsApplication + initQgis, examination-driven
// m_items so the writer path is actually reached): exportReport writes via
// QFile (QString path) and propagates the failure instead of swallowing it.
#include <catch2/catch_test_macros.hpp>

#include "app/dialogs/data_doctor_dialog.h"
#include "qgsapplication.h"

#include <QFile>
#include <QObject>
#include <QTemporaryDir>
#include <QTest>

#include "geospatial/raster/raster_writer.h"

namespace
{

void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_app_wave5_export_behavior";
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

TEST_CASE( "wave5 #2725: export to an unwritable path reports failure (wave5)",
           "[data_doctor][dialog][export][wave5]" )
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
                    [&finished]( int, int, int ) { finished = true; } );
  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );

  // m_items is populated, so the refusal now comes from the writer itself:
  // a directory path can never be opened WriteOnly (POSIX EISDIR). The
  // pre-#2725 caller ignored this result silently — the dialog-side contract
  // (checked result + caller warning) is pinned by the source-contract file.
  CHECK_FALSE( dialog.exportReport( dir.path(), QStringLiteral( "json" ) ) );
}

TEST_CASE( "wave5 #2725: export to a real path succeeds and writes content (wave5)",
           "[data_doctor][dialog][export][wave5]" )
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
                    [&finished]( int, int, int ) { finished = true; } );
  dialog.startExamination();
  REQUIRE( QTest::qWaitFor( [&finished]() { return finished; }, 30000 ) );

  const QString target = dir.filePath( QStringLiteral( "report.json" ) );
  CHECK( dialog.exportReport( target, QStringLiteral( "json" ) ) );
  QFile written( target );
  REQUIRE( written.open( QIODevice::ReadOnly ) );
  const QByteArray bytes = written.readAll();
  CHECK( bytes.size() > 0 );
}
