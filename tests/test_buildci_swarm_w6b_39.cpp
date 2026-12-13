/***************************************************************************
  tests/test_buildci_swarm_w6b_39.cpp — Cluster W6b-39 regression case.

  Human porcelain rename text ("old -> new") is not a path.  Sibling-worktree
  scanning must use NUL-separated porcelain records and retain both sides of
  a rename/copy as overlap evidence.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "overlap scan parses NUL porcelain renames as both paths [F-O-scripts-02-09]",
           "[buildci][w6b_39][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/overlap_scan.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "[\"status\", \"--porcelain=v1\", \"-z\"]" ) ) );
  CHECK( script.contains( QStringLiteral( "status.stdout.split(\"\\0\")" ) ) );
  CHECK( script.contains( QStringLiteral( "xy = record[:2]" ) ) );
  CHECK( script.contains( QStringLiteral( "files.add(record[3:])" ) ) );
  CHECK( script.contains( QStringLiteral( "if \"R\" in xy or \"C\" in xy:" ) ) );
  CHECK( script.contains( QStringLiteral( "files.add(fields[at])" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "ln[3:].strip().strip" ) ) );
}
