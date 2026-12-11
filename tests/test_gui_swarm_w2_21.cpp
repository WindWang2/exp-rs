/***************************************************************************
  tests/test_gui_swarm_w2_21.cpp — Cluster W2-21 regression cases.

  Pins the locally observable repair from this cluster:
    * an open-ended STAC temporal filter (only from or only to set) counts
      as enabled instead of requiring both bounds (R1-gui-P2-111).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "qgsapplication.h"
#include "qgsdatetimeedit.h"
#include "qgsstacsearchparametersdialog.h"

#include <QDateTime>
#include <QDateTimeEdit>
#include <QGroupBox>

namespace
{
void ensureQgisApplication()
{
  static int argc = 1;
  static char name[] = "test_gui_swarm_w2_21";
  static char *argv[] = { name, nullptr };
  static auto *application = new QgsApplication( argc, argv, false );
  (void)application;
}
} // namespace

TEST_CASE( "STAC temporal filter accepts an open-ended range", "[gui][w2_21][stac]" )
{
  ensureQgisApplication();
  // The constructor stores the controller but does not dereference it.
  QgsStacSearchParametersDialog dialog( nullptr, nullptr );

  auto *group = dialog.findChild<QGroupBox *>( QStringLiteral( "mTemporalGroupBox" ) );
  auto *from = dialog.findChild<QDateTimeEdit *>( QStringLiteral( "mFromDateTimeEdit" ) );
  auto *to = dialog.findChild<QDateTimeEdit *>( QStringLiteral( "mToDateTimeEdit" ) );
  REQUIRE( group );
  REQUIRE( from );
  REQUIRE( to );

  group->setChecked( true );
  from->setDateTime( QDateTime( QDate( 2024, 1, 1 ), QTime( 0, 0 ) ) );
  to->setDateTime( QDateTime() ); // "not set"

  dialog.accept();
  // Only one bound is set; that is still a valid temporal filter.
  CHECK( dialog.hasTemporalFilter() );
}
