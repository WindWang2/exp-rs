// test_app_swarm_w1_08.cpp — cluster W1-08 regression cases (issue #2164 /
// #1934, module app).
//
//   F-S-app-05-01  QgisApp::deleteSelected is ONE undoable "Delete features"
//                  step (the attribute table's delete/cut used to call
//                  deleteFeatures() bare: per-feature undo commands, no
//                  rollback bracket, failures silent).
//   F-S-app-08-01  QgsMergeAttributesDialog maps merge-table COLUMNS back to
//                  FIELD indexes: with an Immutable field skipped, statistics
//                  used to read the next attribute (and past the last column).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "qgis_app_facade.h"
#include "qgsmergeattributesdialog.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QTableWidget>
#include <QVariantMap>

#include <qgsapplication.h>
#include <qgseditorwidgetsetup.h>
#include <qgsfeature.h>
#include <qgsfeatureiterator.h>
#include <qgsgeometry.h>
#include <qgsproject.h>
#include <qgsvectorlayer.h>

#include <memory>

namespace
{

QgsApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "app-swarm-w1-08" ) );

  static int argc = 1;
  static char arg0[] = "test_app_swarm_w1_08";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

QgsVectorLayer *makeLayer( const QString &uri, const QString &name )
{
  return new QgsVectorLayer( uri, name, QStringLiteral( "memory" ) );
}

void addPoints( QgsVectorLayer *layer, int count )
{
  REQUIRE( layer->startEditing() );
  for ( int i = 0; i < count; ++i )
  {
    QgsFeature f( layer->fields() );
    f.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( i, i ) ) );
    for ( int fieldIdx = 0; fieldIdx < layer->fields().count(); ++fieldIdx )
      f.setAttribute( fieldIdx, i );
    REQUIRE( layer->addFeature( f ) );
  }
  REQUIRE( layer->commitChanges() );
}

} // namespace

TEST_CASE( "QgisApp: deleteSelected batches the deletion into one undo step [F-S-app-05-01]",
           "[app][swarm_w1_08][delete]" )
{
  ensureApp();

  std::unique_ptr<QgsVectorLayer> layer(
    makeLayer( QStringLiteral( "Point?crs=EPSG:4326&field=id:integer" ),
               QStringLiteral( "deleteSelected" ) ) );
  REQUIRE( layer->isValid() );
  addPoints( layer.get(), 2 );
  REQUIRE( layer->startEditing() );

  QgsFeatureIds ids;
  QgsFeatureIterator it = layer->getFeatures();
  QgsFeature f;
  while ( it.nextFeature( f ) )
    ids.insert( f.id() );
  REQUIRE( ids.size() == 2 );
  layer->selectByIds( ids );

  const int undoBefore = layer->undoStack()->count();
  QgisApp::instance()->deleteSelected( layer.get() );

  // The whole batch is one macro command: without the fix deleteFeatures()
  // pushed one undo command per feature (delta 2) and one undo restored one.
  CHECK( layer->undoStack()->count() == undoBefore + 1 );
  CHECK( layer->featureCount() == 0 );

  layer->undoStack()->undo();
  CHECK( layer->featureCount() == 2 );

  layer->rollBack();
}

TEST_CASE( "QgsMergeAttributesDialog: statistic uses the field index, not the shifted table column [F-S-app-08-01]",
           "[app][swarm_w1_08][merge]" )
{
  ensureApp();

  std::unique_ptr<QgsVectorLayer> layer(
    makeLayer( QStringLiteral( "Point?crs=EPSG:4326&field=imm:integer&field=a:integer&field=b:integer" ),
               QStringLiteral( "mergeStatistic" ) ) );
  REQUIRE( layer->isValid() );

  // An Immutable field gets NO table column (createTableWidgetContents
  // skips it), so from the first non-immutable field on, field index 1 is
  // table column 0.
  const int immIdx = layer->fields().indexOf( QStringLiteral( "imm" ) );
  REQUIRE( immIdx == 0 );
  layer->setEditorWidgetSetup(
    immIdx, QgsEditorWidgetSetup( QStringLiteral( "Immutable" ), QVariantMap() ) );

  REQUIRE( layer->startEditing() );
  const int aValues[] = { 10, 20, 30 };
  const int bValues[] = { 100, 200, 300 };
  for ( int i = 0; i < 3; ++i )
  {
    QgsFeature f( layer->fields() );
    f.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( i, i ) ) );
    f.setAttribute( QStringLiteral( "imm" ), 0 );
    f.setAttribute( QStringLiteral( "a" ), aValues[i] );
    f.setAttribute( QStringLiteral( "b" ), bValues[i] );
    REQUIRE( layer->addFeature( f ) );
  }
  REQUIRE( layer->commitChanges() );

  QgsFeatureList features;
  QgsFeatureIterator it = layer->getFeatures();
  QgsFeature f;
  while ( it.nextFeature( f ) )
    features << f;
  REQUIRE( features.size() == 3 );

  QgsMergeAttributesDialog dialog( features, layer.get(), nullptr );
  auto *table = dialog.findChild<QTableWidget *>();
  REQUIRE( table );
  REQUIRE( table->columnCount() == 2 );

  // Column 0 is field "a". Mean(10,20,30) = 20. The buggy path passed the
  // field index (1) as the column, read "b" and returned 200.
  auto *comboA = qobject_cast<QComboBox *>( table->cellWidget( 0, 0 ) );
  REQUIRE( comboA );
  const int meanIndexA = comboA->findData( static_cast<int>( Qgis::Statistic::Mean ) );
  REQUIRE( meanIndexA >= 0 );
  comboA->setCurrentIndex( meanIndexA );
  QTableWidgetItem *mergedA = table->item( features.size() + 1, 0 );
  REQUIRE( mergedA );
  CHECK( mergedA->data( Qt::UserRole ).toDouble() == Catch::Approx( 20.0 ) );

  // Column 1 is the LAST field ("b"): the buggy path indexed row/column 2,
  // which does not exist. Mean(100,200,300) = 200.
  auto *comboB = qobject_cast<QComboBox *>( table->cellWidget( 0, 1 ) );
  REQUIRE( comboB );
  const int meanIndexB = comboB->findData( static_cast<int>( Qgis::Statistic::Mean ) );
  REQUIRE( meanIndexB >= 0 );
  comboB->setCurrentIndex( meanIndexB );
  QTableWidgetItem *mergedB = table->item( features.size() + 1, 1 );
  REQUIRE( mergedB );
  CHECK( mergedB->data( Qt::UserRole ).toDouble() == Catch::Approx( 200.0 ) );
}
