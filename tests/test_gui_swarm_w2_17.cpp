/***************************************************************************
  tests/test_gui_swarm_w2_17.cpp — Cluster W2-17 regression cases.

  Pins the locally observable repairs from this cluster:
    * QgsSlider connects its valueChanged signal once and refuses a zero
      step (R1-gui-P2-96, R1-gui-P2-97);
    * QgsSubstitutionListWidget replaces rows instead of appending after
      stale blank rows (R1-gui-P2-94);
    * the locale-aware numeric delegate falls back for a non-QLineEdit
      editor instead of dereferencing a null cast (R1-gui-P2-80);
    * QgsScaleComboBox::showPopup skips items without a ':' separator
      (R1-gui-P2-95);
    * QgsTabWidget ignores hideTab/showTab for unknown widgets instead of
      indexing mTabs[-1] (R1-gui-P2-99).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgslocaleawarenumericlineeditdelegate.h"
#include "qgsscalecombobox.h"
#include "qgsslider.h"
#include "qgsstringutils.h"
#include "qgssubstitutionlistwidget.h"
#include "qgstabwidget.h"

#include <QStandardItemModel>
#include <QTableWidget>
#include <QVariant>
#include <QWidget>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_17";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "QgsSlider emits one variant change and refuses a zero step", "[gui][w2_17][slider]" )
{
  ensureQgisApplication();
  QgsSlider slider;
  int changes = 0;
  QVariant lastValue;
  QObject::connect( &slider, &QgsSlider::valueChanged, &slider, [&changes, &lastValue]( const QVariant &value ) {
    ++changes;
    lastValue = value;
  } );

  slider.setMinimum( 0.0 );
  slider.setMaximum( 10.0 );
  slider.setSingleStep( 0.5 );
  // Further setters used to add another connection in update() every time.
  slider.setMaximum( 20.0 );
  slider.setSingleStep( 1.0 );

  static_cast<QSlider *>( &slider )->setValue( 4 );
  CHECK( changes == 1 );
  CHECK( lastValue.toDouble() == 4.0 );

  // A zero step cannot be mapped onto a slider position; it must be ignored
  // rather than divided by.
  slider.setSingleStep( 0.0 );
  CHECK( slider.variantValue().toDouble() == 4.0 );
}

TEST_CASE( "substitution list replaces rows on every model reset", "[gui][w2_17][substitution]" )
{
  ensureQgisApplication();
  QgsSubstitutionListWidget widget;

  const QgsStringReplacementCollection first{
    QList<QgsStringReplacement>{ QgsStringReplacement( QStringLiteral( "a" ), QStringLiteral( "1" ) ),
                                  QgsStringReplacement( QStringLiteral( "b" ), QStringLiteral( "2" ) ) }
  };
  widget.setSubstitutions( first );

  const QgsStringReplacementCollection second{
    QList<QgsStringReplacement>{ QgsStringReplacement( QStringLiteral( "c" ), QStringLiteral( "3" ) ) }
  };
  widget.setSubstitutions( second );

  auto *table = widget.findChild<QTableWidget *>();
  REQUIRE( table );
  // clearContents() used to leave the two old rows behind, producing three.
  CHECK( table->rowCount() == 1 );
  CHECK( widget.substitutions().replacements().size() == 1 );
}

TEST_CASE( "numeric delegate hands back a non-line-edit editor", "[gui][w2_17][delegate]" )
{
  ensureQgisApplication();
  QgsLocaleAwareNumericLineEditDelegate delegate( Qgis::DataType::Float64 );
  QStandardItemModel model( 1, 1 );
  const QModelIndex index = model.index( 0, 0 );
  model.setData( index, 5.0 );

  QWidget editor;
  // The cast fails; the delegate must fall back to the base implementation
  // instead of dereferencing the null QLineEdit pointer.
  delegate.setModelData( &editor, &model, index );
  CHECK( model.rowCount() == 1 );
}

TEST_CASE( "scale combo popup skips items without a colon", "[gui][w2_17][scale]" )
{
  ensureQgisApplication();
  QgsScaleComboBox combo;
  combo.addItem( QStringLiteral( "1:1000" ) );
  combo.addItem( QStringLiteral( "bad" ) );
  combo.setCurrentIndex( 0 );

  // Pre-fix the loop indexed parts.at(1) on the malformed entry.
  static_cast<QComboBox *>( &combo )->showPopup();
  static_cast<QComboBox *>( &combo )->hidePopup();
  CHECK( combo.count() >= 2 );
}

TEST_CASE( "tab widget ignores unknown widgets", "[gui][w2_17][tabs]" )
{
  ensureQgisApplication();
  QgsTabWidget tabs;
  tabs.addTab( new QWidget(), QStringLiteral( "known" ) );

  QWidget unknown;
  tabs.hideTab( &unknown );
  tabs.showTab( &unknown );
  CHECK( tabs.count() == 1 );
  CHECK( tabs.tabText( 0 ) == QStringLiteral( "known" ) );
}
