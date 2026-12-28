#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QApplication>
#include <QBrush>
#include <QColor>

#include "qgsgcplistwidget.h"
#include "qgsgcplistmodel.h"
#include "rs_georeferencing_session.h"
#include "qgsgcppoint.h"
#include "qgscoordinatereferencesystem.h"
#include "qgspointxy.h"

#include "support/qt_lifecycle.h"

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{
  int fake_argc = 1;
  char fake_argv0[] = "test";
  char *fake_argv[] = { fake_argv0, nullptr };

  QApplication *ensureApp()
  {
    if ( !QCoreApplication::instance() )
    {
      return sicnu::test::qtlifecycle::heapQApplication( fake_argc, fake_argv );
    }
    return static_cast<QApplication *>( QCoreApplication::instance() );
  }
}

TEST_CASE( "GCP table: shows map + pixel columns for both images", "[georef][table]" )
{
  ensureApp();
  QgsGCPListWidget w;
  RsGeoreferencingSession session;
  w.setGcpsSource( &session );
  REQUIRE( w.model() != nullptr );
  REQUIRE( w.model()->columnCount() == static_cast<int>( QgsGCPListModel::Column::LastColumn ) );
  REQUIRE( w.model()->columnCount() == 14 );
}

TEST_CASE( "GCP table: displays pointType in last type column", "[georef][table]" )
{
  ensureApp();
  QgsGCPListWidget w;
  RsGeoreferencingSession session;
  QgsGcpPoint pair( QgsPointXY( 0, 0 ), QgsPointXY( 0, 0 ),
                    QgsCoordinateReferenceSystem(), true );
  pair.setPointType( QStringLiteral( "river" ) );
  session.addGcp( pair );
  w.setGcpsSource( &session );
  REQUIRE( w.model()->rowCount() == 1 );
  const int typeCol = static_cast<int>( QgsGCPListModel::Column::PointType );
  const QString shown = w.model()->data( w.model()->index( 0, typeCol ), Qt::DisplayRole ).toString();
  REQUIRE( shown == QStringLiteral( "river" ) );
}

TEST_CASE( "GCP table: residual warn foreground on total residual column", "[georef][table]" )
{
  ensureApp();
  QgsGCPListWidget w;
  RsGeoreferencingSession session;
  const QgsGcpPoint pair( QgsPointXY( 1, 2 ), QgsPointXY( 100, 200 ),
                          QgsCoordinateReferenceSystem(), true );
  session.addGcp( pair );
  w.setGcpsSource( &session );

  const int rmsCol = static_cast<int>( QgsGCPListModel::Column::TotalResidual );
  // The user-visible residual column is part of the table contract (the
  // enum order is stable); do not rely on the tautological unsigned/enum
  // nonnegative check this assertion used to perform.
  REQUIRE( rmsCol == 12 );
  // Before a fit exists there is no residual evidence and therefore no warn brush.
  const QVariant noFitForeground = w.model()->data( w.model()->index( 0, rmsCol ), Qt::ForegroundRole );
  REQUIRE_FALSE( noFitForeground.isValid() );

  // Four control points overdetermine the linear transform. The giant fourth
  // destination displacement cannot be represented by the same affine fit, so
  // refit() produces real per-point residuals far above the 2-pixel threshold.
  session.clearGcps();
  session.appendGcps( {
    QgsGcpPoint( QgsPointXY( 0, 0 ), QgsPointXY( 0, 0 ), QgsCoordinateReferenceSystem(), true ),
    QgsGcpPoint( QgsPointXY( 100, 0 ), QgsPointXY( 100, 0 ), QgsCoordinateReferenceSystem(), true ),
    QgsGcpPoint( QgsPointXY( 0, 100 ), QgsPointXY( 0, 100 ), QgsCoordinateReferenceSystem(), true ),
    QgsGcpPoint( QgsPointXY( 100, 100 ), QgsPointXY( 10100, 100 ), QgsCoordinateReferenceSystem(), true )
  } );
  REQUIRE( session.isFitReady() );

  bool sawWarnBrush = false;
  for ( int row = 0; row < w.model()->rowCount(); ++row )
  {
    const QVariant foreground = w.model()->data( w.model()->index( row, rmsCol ), Qt::ForegroundRole );
    if ( foreground.canConvert<QBrush>()
         && foreground.value<QBrush>().color() == QColor( QStringLiteral( "#bf8700" ) ) )
      sawWarnBrush = true;
  }
  REQUIRE( sawWarnBrush );
}

// UI3-01-F13: QString::toDouble() accepts "nan"/"inf"/"-inf" — a coordinate
// edit that parses but is not finite must be refused instead of poisoning
// every residual and the transform fit.
TEST_CASE( "GCP table: refuses non-finite coordinate edits", "[georef][table]" )
{
  ensureApp();
  QgsGCPListWidget w;
  RsGeoreferencingSession session;
  session.addGcp( QgsGcpPoint( QgsPointXY( 10, 20 ), QgsPointXY( 100, 200 ),
                               QgsCoordinateReferenceSystem(), true ) );
  w.setGcpsSource( &session );

  const int srcX = static_cast<int>( QgsGCPListModel::Column::SourceMapX );
  const int srcY = static_cast<int>( QgsGCPListModel::Column::SourceMapY );
  const int dstX = static_cast<int>( QgsGCPListModel::Column::DestMapX );
  const int dstY = static_cast<int>( QgsGCPListModel::Column::DestMapY );

  for ( const int col : { srcX, srcY, dstX, dstY } )
  {
    const QModelIndex idx = w.model()->index( 0, col );
    REQUIRE_FALSE( w.model()->setData( idx, QStringLiteral( "nan" ), Qt::EditRole ) );
    REQUIRE_FALSE( w.model()->setData( idx, QStringLiteral( "inf" ), Qt::EditRole ) );
    REQUIRE_FALSE( w.model()->setData( idx, QStringLiteral( "-inf" ), Qt::EditRole ) );
    REQUIRE_FALSE( w.model()->setData( idx, QStringLiteral( "1e999" ), Qt::EditRole ) );
    // A finite edit still lands.
    REQUIRE( w.model()->setData( idx, QStringLiteral( "42.5" ), Qt::EditRole ) );
  }

  const QgsGcpPoint stored = session.gcps().at( 0 );
  REQUIRE( stored.sourcePoint().x() == 42.5 );
  REQUIRE( stored.sourcePoint().y() == 42.5 );
  REQUIRE( stored.destinationPoint().x() == 42.5 );
  REQUIRE( stored.destinationPoint().y() == 42.5 );
}
