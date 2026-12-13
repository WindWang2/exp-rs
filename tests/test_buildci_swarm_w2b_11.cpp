/***************************************************************************
  tests/test_buildci_swarm_w2b_11.cpp — Cluster W2b-11 regression cases.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "GEOS fallback searches the reported link directories", "[buildci][w2b_11][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/FindGEOS.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  CHECK( text.contains( QStringLiteral( "PATHS ${GEOS_LINK_DIRECTORIES} ${GEOS_LINK_DIRECTORIES}/lib" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "${GEOS_LIB_DIRECTORIES}" ) ) );
}

TEST_CASE( "GEOS imported target is idempotent across repeated find_package calls", "[buildci][w2b_11][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/FindGEOS.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  CHECK( text.contains( QStringLiteral( "IF (NOT TARGET GEOS::geos_c)" ) ) );
}
