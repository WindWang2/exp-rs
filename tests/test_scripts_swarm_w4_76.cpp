/***************************************************************************
  tests/test_scripts_swarm_w4_76.cpp — Cluster W4-76 regression case.

  report_bundle_dependencies.entries is constructed as a list and never
  rebound, so the dependency report must sort it directly instead of carrying
  an impossible non-list fallback branch.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "bundle dependencies: entries are sorted without a dead type branch [R1-scripts-P3-31]",
           "[scripts][w4_76]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
                QStringLiteral( "scripts/report_bundle_dependencies.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  CHECK( text.contains( QStringLiteral( "scanned, shipped_names, entries = [], set(), []" ) ) );
  CHECK( text.contains( QStringLiteral( "\"dependencies\": sorted(" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "if isinstance(entries, list) else entries" ) ) );
}
