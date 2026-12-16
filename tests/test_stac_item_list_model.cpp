#include <catch2/catch_test_macros.hpp>

#include "stac/qgsstacitemlistmodel.h"

#include <QModelIndex>

TEST_CASE( "STAC item model rejects negative rows and empty insertions", "[stac][model]" )
{
    QgsStacItemListModel model;

    const QModelIndex negative = model.index( -1, 0 );
    CHECK( negative.row() == -1 );
    CHECK_FALSE( model.data( negative, Qt::DecorationRole ).isValid() );

    model.addItems( {}, QString() );
    CHECK( model.rowCount() == 0 );
}
