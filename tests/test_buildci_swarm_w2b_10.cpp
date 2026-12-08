/***************************************************************************
  tests/test_buildci_swarm_w2b_10.cpp — Cluster W2b-10 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "MSVC GDAL fallback preserves the discovered library path", "[buildci][w2b_10][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/FindGDAL.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  CHECK( text.contains( QStringLiteral( "SET(GDAL_LIBRARY \"${GDAL_LIBRARY};odbc32;odbccp32\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "GDAL_LIBRARY;odbc32;odbccp32 \n           CACHE" ) ) );
}
