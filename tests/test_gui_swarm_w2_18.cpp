/***************************************************************************
  tests/test_gui_swarm_w2_18.cpp — Cluster W2-18 regression cases.

  Pins the locally observable repairs from this cluster:
    * copying a value map selection with nothing selected returns instead
      of indexing selectedIndexes().first() (R1-gui-P2-12);
    * removing several value map rows deletes exactly the selected rows
      regardless of QSet iteration order (R1-gui-P2-17);
    * the range config dialog seeds its minimum double with lowest(), not
      the smallest positive double (R1-gui-P2-19);
    * the external resource config dialog restores and reports
      FileWidgetButton independently from FileWidget (R1-gui-P2-09).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgseditorwidgetregistry.h"
#include "qgsexternalresourceconfigdlg.h"
#include "qgsrangeconfigdlg.h"
#include "qgsvaluemapconfigdlg.h"
#include "qgsvectorlayer.h"

#include <QClipboard>
#include <QDoubleSpinBox>
#include <QGuiApplication>
#include <QTableWidget>
#include <QVariantMap>

#include <limits>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_18";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}

std::unique_ptr<QgsVectorLayer> makeLayer( const QgsField &field )
{
  auto layer = std::make_unique<QgsVectorLayer>( QStringLiteral( "None" ), QStringLiteral( "layer" ), QStringLiteral( "memory" ) );
  layer->dataProvider()->addAttributes( QList<QgsField>{ field } );
  layer->updateFields();
  return layer;
}
} // namespace

TEST_CASE( "value map clipboard copy tolerates an empty selection", "[gui][w2_18][valuemap]" )
{
  ensureQgisApplication();
  const std::unique_ptr<QgsVectorLayer> layer = makeLayer( QgsField( QStringLiteral( "f" ), QMetaType::QString ) );
  REQUIRE( layer->isValid() );

  QgsValueMapConfigDlg dialog( layer.get(), 0, nullptr );
  auto *table = dialog.findChild<QTableWidget *>();
  REQUIRE( table );
  table->clearSelection();

  // Pre-fix indexes.first() on the empty selection list.
  CHECK( QMetaObject::invokeMethod( &dialog, "copySelectionToClipboard", Qt::DirectConnection ) );
}

TEST_CASE( "value map row removal removes exactly the selected rows", "[gui][w2_18][valuemap]" )
{
  ensureQgisApplication();
  const std::unique_ptr<QgsVectorLayer> layer = makeLayer( QgsField( QStringLiteral( "f" ), QMetaType::QString ) );
  REQUIRE( layer->isValid() );

  QgsValueMapConfigDlg dialog( layer.get(), 0, nullptr );
  auto *table = dialog.findChild<QTableWidget *>();
  REQUIRE( table );

  table->blockSignals( true );
  table->setRowCount( 3 );
  const QStringList values{ QStringLiteral( "a" ), QStringLiteral( "b" ), QStringLiteral( "c" ) };
  for ( int row = 0; row < values.size(); ++row )
  {
    table->setItem( row, 0, new QTableWidgetItem( values.at( row ) ) );
    table->setItem( row, 1, new QTableWidgetItem( values.at( row ).toUpper() ) );
  }
  table->blockSignals( false );

  table->setSelectionMode( QAbstractItemView::ExtendedSelection );
  table->item( 0, 0 )->setSelected( true );
  table->item( 2, 0 )->setSelected( true );
  REQUIRE( table->selectedItems().size() == 2 );

  CHECK( QMetaObject::invokeMethod( &dialog, "removeSelectedButtonPushed", Qt::DirectConnection ) );
  REQUIRE( table->rowCount() == 1 );
  CHECK( table->item( 0, 0 )->text() == QStringLiteral( "b" ) );
}

TEST_CASE( "range config minimum seeds the lowest double", "[gui][w2_18][range]" )
{
  ensureQgisApplication();
  const std::unique_ptr<QgsVectorLayer> layer = makeLayer( QgsField( QStringLiteral( "d" ), QMetaType::Double ) );
  REQUIRE( layer->isValid() );

  QgsRangeConfigDlg dialog( layer.get(), 0, nullptr );
  auto *spin = dialog.findChild<QDoubleSpinBox *>( QStringLiteral( "minimumDoubleSpinBox" ) );
  REQUIRE( spin );
  CHECK( spin->value() == std::numeric_limits<double>::lowest() );
}

TEST_CASE( "external resource config keeps FileWidgetButton separate", "[gui][w2_18][external]" )
{
  ensureQgisApplication();
  const std::unique_ptr<QgsVectorLayer> layer = makeLayer( QgsField( QStringLiteral( "f" ), QMetaType::QString ) );
  REQUIRE( layer->isValid() );

  QgsExternalResourceConfigDlg dialog( layer.get(), 0, nullptr );
  QVariantMap config;
  config.insert( QStringLiteral( "FileWidgetButton" ), true );
  dialog.setConfig( config );
  CHECK( dialog.config().value( QStringLiteral( "FileWidgetButton" ) ).toBool() );
}
