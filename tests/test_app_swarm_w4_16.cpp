// test_app_swarm_w4_16.cpp — cluster W4-16 regression cases (module app).
#include <catch2/catch_test_macros.hpp>

#include "app/classification/rs_accuracy_panel.h"
#include "app/classification/rs_classifier_setup_bar.h"
#include "app/classification/rs_jm_matrix_widget.h"
#include "app/classification/rs_post_process_dialog.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryFile>

namespace
{

void ensureQApplication()
{
  if ( QApplication::instance() )
    return;
  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  static int argc = 1;
  static char arg0[] = "test_app_swarm_w4_16";
  static char *argv[] = { arg0, nullptr };
  new QApplication( argc, argv );
}

} // namespace

TEST_CASE( "classifier setup: duplicate band tokens collapse in first-use order [F-S-app-classification-03-03]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  RsClassifierSetupBar bar;
  auto *bands = bar.findChild<QLineEdit *>( QStringLiteral( "rsClassifierBands" ) );
  REQUIRE( bands != nullptr );
  bands->setText( QStringLiteral( "2,1,2,3,1" ) );
  const QVector<int> selected = bar.selectedBands();
  REQUIRE( selected.size() == 3 );
  CHECK( selected[0] == 2 );
  CHECK( selected[1] == 1 );
  CHECK( selected[2] == 3 );
}

TEST_CASE( "accuracy panel: oversized class metadata is rejected before the quadratic table [F-S-app-classification-03-02]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  RsAccuracyPanel panel;
  RsAccuracyAssessment::Result result;
  for ( int i = 1; i <= 257; ++i )
    result.classIds.append( i );
  panel.setResult( result, {} );

  CHECK_FALSE( panel.hasResult() );
  auto *confusion = panel.findChild<QTableWidget *>( QStringLiteral( "rsAccuracyConfusion" ) );
  REQUIRE( confusion != nullptr );
  CHECK( confusion->rowCount() == 0 );
  CHECK( confusion->columnCount() == 0 );
  auto *hint = panel.findChild<QLabel *>( QStringLiteral( "rsAccuracyEmptyHint" ) );
  REQUIRE( hint != nullptr );
  CHECK( hint->text().contains( QStringLiteral( "257" ) ) );
  CHECK( hint->text().contains( QStringLiteral( "256" ) ) );
}

TEST_CASE( "JM matrix: large class systems declare their full scrollable extent [R1-app-P3-15]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  RsJmMatrixWidget matrix;
  QVector<RsJmMatrixWidget::ClassEntry> classes;
  for ( int i = 1; i <= 30; ++i )
    classes.push_back( { i, QStringLiteral( "Class %1" ).arg( i ), QColor() } );
  matrix.setData( classes, {} );

  CHECK( matrix.minimumWidth() >= 60 + 12 * 30 );
  CHECK( matrix.minimumHeight() >= 60 + 12 * 30 );
}

TEST_CASE( "recode dialog: malformed rows reject the whole mapping [F-S-app-classification-03-04]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  QTemporaryFile input( QDir::temp().filePath( QStringLiteral( "w416_recode_XXXXXX.tif" ) ) );
  REQUIRE( input.open() );
  input.close();

  RsPostProcessDialog dialog( RsPostProcessDialog::Algorithm::Recode );
  auto *inputEdit = dialog.findChild<QLineEdit *>( QStringLiteral( "ppInput" ) );
  auto *table = dialog.findChild<QTableWidget *>( QStringLiteral( "ppRecodeTable" ) );
  REQUIRE( inputEdit != nullptr );
  REQUIRE( table != nullptr );
  inputEdit->setText( input.fileName() );
  table->setItem( 0, 0, new QTableWidgetItem( QStringLiteral( "1" ) ) );
  table->setItem( 0, 1, new QTableWidgetItem( QStringLiteral( "2" ) ) );
  table->setItem( 1, 0, new QTableWidgetItem( QStringLiteral( "not-a-class" ) ) );
  table->setItem( 1, 1, new QTableWidgetItem( QStringLiteral( "3" ) ) );

  RsPostProcessConfig cfg;
  QString error;
  CHECK_FALSE( dialog.buildConfig( cfg, &error ) );
  CHECK( error.contains( QStringLiteral( "row 2" ) ) );
}

TEST_CASE( "recode dialog: rows can be added beyond the initial six [R1-app-P3-12]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  RsPostProcessDialog dialog( RsPostProcessDialog::Algorithm::Recode );
  auto *table = dialog.findChild<QTableWidget *>( QStringLiteral( "ppRecodeTable" ) );
  auto *add = dialog.findChild<QPushButton *>( QStringLiteral( "ppRecodeAddRow" ) );
  REQUIRE( table != nullptr );
  REQUIRE( add != nullptr );
  CHECK( table->rowCount() == 6 );
  add->click();
  CHECK( table->rowCount() == 7 );
}

TEST_CASE( "polygonize dialog: label raster is a unique temporary intermediate [R1-app-P3-13]",
           "[app][swarm_w4_16][classification]" )
{
  ensureQApplication();
  QTemporaryFile input( QDir::temp().filePath( QStringLiteral( "w416_poly_XXXXXX.tif" ) ) );
  REQUIRE( input.open() );
  input.close();

  RsPostProcessDialog dialog( RsPostProcessDialog::Algorithm::Polygonize );
  auto *inputEdit = dialog.findChild<QLineEdit *>( QStringLiteral( "ppInput" ) );
  auto *outputEdit = dialog.findChild<QLineEdit *>( QStringLiteral( "ppOutput" ) );
  REQUIRE( inputEdit != nullptr );
  REQUIRE( outputEdit != nullptr );
  inputEdit->setText( input.fileName() );
  outputEdit->setText( QDir::temp().filePath( QStringLiteral( "w416_poly_out.gpkg" ) ) );

  RsPostProcessConfig cfg;
  QString error;
  REQUIRE( dialog.buildConfig( cfg, &error ) );
  CHECK( QFileInfo( cfg.outputRasterPath ).fileName().startsWith( QStringLiteral( "sicnu_polygonize_labels_" ) ) );
  CHECK( QFileInfo( cfg.outputRasterPath ).absolutePath() == QDir::temp().absolutePath() );
  CHECK_FALSE( cfg.outputRasterPath.endsWith( QStringLiteral( "_labels.tif" ) ) );
}
