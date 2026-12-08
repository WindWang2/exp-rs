/***************************************************************************
  tests/test_gui_swarm_w2_22.cpp — Cluster W2-22 regression cases.

  Pins the locally observable repairs from this cluster:
    * CharacterWidget keeps at least one column when squeezed below one
      square, so sizeHint cannot divide by zero (R1-gui-P2-114);
    * QgsSvgParametersModel pairs beginInsertRows with endInsertRows
      (R1-gui-P2-119);
    * removing a non-contiguous parameter selection deletes exactly those
      rows (R1-gui-P2-120).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "characterwidget.h"
#include "qgsapplication.h"
#include "qgssvgselectorwidget.h"

#include <QAbstractItemModel>
#include <QModelIndexList>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_22";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "character widget keeps a positive column count", "[gui][w2_22][character]" )
{
  ensureQgisApplication();
  CharacterWidget widget;
  widget.resize( 10, 100 );
  CHECK( widget.columns() >= 1 );
  // Pre-fix 65536 / 0 in sizeHint.
  CHECK( widget.sizeHint().width() > 0 );
}

TEST_CASE( "svg parameter model pairs insert signals", "[gui][w2_22][svg]" )
{
  ensureQgisApplication();
  QgsSvgParametersModel model;
  int inserted = 0;
  int resets = 0;
  QObject::connect( &model, &QAbstractItemModel::rowsInserted, &model, [&inserted] { ++inserted; } );
  QObject::connect( &model, &QAbstractItemModel::modelReset, &model, [&resets] { ++resets; } );

  model.addParameter();
  REQUIRE( model.rowCount( QModelIndex() ) == 1 );
  CHECK( inserted == 1 );
  CHECK( resets == 0 );
}

TEST_CASE( "svg parameter model removes a scattered selection", "[gui][w2_22][svg]" )
{
  ensureQgisApplication();
  QgsSvgParametersModel model;
  for ( int i = 0; i < 4; ++i )
    model.addParameter();
  REQUIRE( model.rowCount( QModelIndex() ) == 4 );

  QModelIndexList indexes;
  indexes << model.index( 0, 0 ) << model.index( 2, 0 );
  model.removeParameters( indexes );

  REQUIRE( model.rowCount( QModelIndex() ) == 2 );
  CHECK( model.index( 0, 0 ).data().toString() == QStringLiteral( "param2" ) );
  CHECK( model.index( 1, 0 ).data().toString() == QStringLiteral( "param4" ) );
}
