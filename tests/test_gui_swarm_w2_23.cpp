/***************************************************************************
  tests/test_gui_swarm_w2_23.cpp — Cluster W2-23 regression cases.

  Pins the locally observable repair from this cluster:
    * QgsAttributesFormLayoutModel::mimeData() owns the temporary
      QgsAttributeEditorElement tree it serializes instead of leaking it
      per drag (R1-gui-P2-136).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsattributeeditorcontainer.h"
#include "qgsattributeeditorfield.h"
#include "qgsattributesformmodel.h"
#include "qgseditformconfig.h"
#include "qgsproject.h"
#include "qgsvectorlayer.h"

#include <QMimeData>

#include <memory>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_23";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "form layout mime data owns its editor elements", "[gui][w2_23][forms]" )
{
  ensureQgisApplication();
  QgsVectorLayer layer( QStringLiteral( "None" ), QStringLiteral( "layer" ), QStringLiteral( "memory" ) );
  layer.dataProvider()->addAttributes( QList<QgsField>{ QgsField( QStringLiteral( "f" ), QMetaType::QString ) } );
  layer.updateFields();

  QgsEditFormConfig config = layer.editFormConfig();
  QgsAttributeEditorContainer *root = config.invisibleRootContainer();
  auto *tab = new QgsAttributeEditorContainer( QStringLiteral( "Tab" ), nullptr );
  root->addChildElement( tab );
  tab->addChildElement( new QgsAttributeEditorField( QStringLiteral( "f" ), 0, nullptr ) );
  layer.setEditFormConfig( config );

  QgsAttributesFormLayoutModel model( &layer, QgsProject::instance() );
  model.populate();
  REQUIRE( model.rowCount( QModelIndex() ) >= 1 );

  const QModelIndex tabIndex = model.index( 0, 0 );
  REQUIRE( tabIndex.isValid() );

  const std::unique_ptr<QMimeData> data( model.mimeData( QModelIndexList{ tabIndex } ) );
  REQUIRE( data );
  CHECK( data->formats().contains( model.mimeTypes().value( 0 ) ) );
}
