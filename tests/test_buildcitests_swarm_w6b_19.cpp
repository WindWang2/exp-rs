/***************************************************************************
  tests/test_buildcitests_swarm_w6b_19.cpp — Cluster W6b-19 regression case.

  A skipped feature probe must overwrite any stale cached compile result so
  the cache, report and generated header all describe the same zero state.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "skipped feature probes forcibly reset stale cache results [R1-build-ci-tests-P3-15]",
           "[buildci][w6b_19][cmake]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "cmake/SicnuFeatureProbes.cmake" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( text.isEmpty() );

  CHECK( text.contains( QStringLiteral( "set(${macro_name} 0 CACHE INTERNAL \"feature probe skipped: ${description}\" FORCE)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "set(${macro_name} 0 CACHE INTERNAL \"feature probe skipped: ${description}\")" ) ) );
}
