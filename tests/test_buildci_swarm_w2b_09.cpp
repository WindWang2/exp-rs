/***************************************************************************
  tests/test_buildci_swarm_w2b_09.cpp — Cluster W2b-09 regression cases.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
}

TEST_CASE( "OTB Boost headers are resolved against the runtime ABI", "[buildci][w2b_09][cmake]" )
{
  const QString text = readFile( QStringLiteral( "CMakeLists.txt" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK( text.contains( QStringLiteral( "include(sicnu_boost)" ) ) );
  CHECK( text.contains( QStringLiteral( "sicnu_resolve_boost_for_otb(SICNU_BOOST_INCLUDE_DIR SICNU_BOOST_VERSION)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(SICNU_BOOST_INCLUDE_DIR \"${CMAKE_SOURCE_DIR}/refs/boost\"" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(Boost_VERSION \"1.84.0\"" ) ) );
}

TEST_CASE( "explicit OTB builds fail closed when vendored trees are absent", "[buildci][w2b_09][cmake]" )
{
  const QString text = readFile( QStringLiteral( "CMakeLists.txt" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK( text.contains( QStringLiteral( "SICNU_BUILD_OTB=ON requires the optional vendored ITK tree" ) ) );
  CHECK( text.contains( QStringLiteral( "SICNU_BUILD_OTB=ON requires the optional vendored OTB tree" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "is missing — skipping ITK" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "is missing — skipping OTB" ) ) );
}

TEST_CASE( "OTB GDAL discovery cannot force a NOTFOUND dependency to FOUND", "[buildci][w2b_09][cmake]" )
{
  const QString text = readFile( QStringLiteral( "CMakeLists.txt" ) );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QStringLiteral( "set(GDAL_FOUND TRUE CACHE BOOL \"\" FORCE)" ) ) );
  CHECK( text.contains( QStringLiteral( "refusing to force GDAL_FOUND=TRUE for a NOTFOUND dependency" ) ) );
}

TEST_CASE( "test registration remains inside the CMake 3.20 language floor", "[buildci][w2b_09][cmake]" )
{
  const QString root = readFile( QStringLiteral( "CMakeLists.txt" ) );
  const QString tests = readFile( QStringLiteral( "tests/CMakeLists.txt" ) );
  REQUIRE( root.startsWith( QStringLiteral( "cmake_minimum_required(VERSION 3.20)" ) ) );
  REQUIRE_FALSE( tests.isEmpty() );
  CHECK_FALSE( tests.contains( QStringLiteral( "$CACHE{" ) ) );
}
