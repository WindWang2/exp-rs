/***************************************************************************
  tests/test_gui_swarm_w2_20.cpp — Cluster W2-20 regression cases.

  Pins the locally observable repairs from this cluster:
    * matrix cells are created with the string "0", not the character '0'
      resolved to QStandardItem(int rows, int columns) (R1-gui-P2-49);
    * setValue() with no headers clears the model instead of dividing by
      zero columns (R1-gui-P2-48).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsprocessingmatrixmodelerwidget.h"

#include <QAbstractItemModel>
#include <QTableView>
#include <QToolButton>
#include <QVariantList>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_20";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "matrix widget seeds cells with a literal zero", "[gui][w2_20][matrix]" )
{
  ensureQgisApplication();
  QgsProcessingMatrixModelerWidget widget;
  auto *view = widget.findChild<QTableView *>();
  REQUIRE( view );
  QAbstractItemModel *model = view->model();
  REQUIRE( model );

  REQUIRE( model->rowCount() == 1 );
  REQUIRE( model->columnCount() == 1 );
  // '0' selected QStandardItem(int rows, int columns), i.e. an empty item.
  CHECK( model->index( 0, 0 ).data().toString() == QStringLiteral( "0" ) );

  auto *addRow = widget.findChild<QToolButton *>( QStringLiteral( "mButtonAddRow" ) );
  auto *addColumn = widget.findChild<QToolButton *>( QStringLiteral( "mButtonAddColumn" ) );
  REQUIRE( addRow );
  REQUIRE( addColumn );

  addRow->click();
  REQUIRE( model->rowCount() == 2 );
  CHECK( model->index( 1, 0 ).data().toString() == QStringLiteral( "0" ) );

  addColumn->click();
  REQUIRE( model->columnCount() == 2 );
  CHECK( model->index( 0, 1 ).data().toString() == QStringLiteral( "0" ) );
  CHECK( model->index( 1, 1 ).data().toString() == QStringLiteral( "0" ) );
}

TEST_CASE( "matrix setValue tolerates an empty header list", "[gui][w2_20][matrix]" )
{
  ensureQgisApplication();
  QgsProcessingMatrixModelerWidget widget;
  auto *view = widget.findChild<QTableView *>();
  REQUIRE( view );
  QAbstractItemModel *model = view->model();
  REQUIRE( model );

  // Pre-fix cols == 0 passed straight into an integer division by zero.
  widget.setValue( QStringList(), QVariantList{ 1, 2, 3, 4 } );
  CHECK( model->columnCount() == 0 );
  CHECK( model->rowCount() == 0 );
}
