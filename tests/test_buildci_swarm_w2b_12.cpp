/***************************************************************************
  tests/test_buildci_swarm_w2b_12.cpp — Cluster W2b-12 regression case.

  SICNU_VENDOR_GDAL=ON is an explicit vendored-build contract. Missing or
  incomplete optional source trees must be a configure-time refusal, not a
  late ExternalProject failure after cache variables have been forced.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "vendored dependency configure refuses missing source trees", "[buildci][w2b_12][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/vendor_deps.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  for ( const QString &dep : { QStringLiteral( "geos" ), QStringLiteral( "proj" ), QStringLiteral( "gdal" ) } )
  {
    INFO( dep.toStdString() );
    CHECK( text.contains( QStringLiteral( "vendor/${_sicnu_vendor_dep}_ref" ) ) );
  }
  CHECK( text.contains( QStringLiteral( "foreach(_sicnu_vendor_dep IN ITEMS geos proj gdal)" ) ) );
  CHECK( text.contains( QStringLiteral( "message(FATAL_ERROR" ) ) );
  CHECK( text.contains( QStringLiteral( "SICNU_VENDOR_GDAL=ON requires vendored dependency sources" ) ) );
}
