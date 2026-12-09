/***************************************************************************
  tests/test_buildci_swarm_w6b_41.cpp — Cluster W6b-41 regression case.

  merge-base...branch reports an independent same-path addition as `A` even
  when trunk already carries that path.  Unmerged-asset evidence must verify
  absence at the trunk tip before classifying the file as unmerged.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "stale branch unmerged files are absent at the trunk tip [F-O-scripts-02-11]",
           "[buildci][w6b_41][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/stale_branches.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def _path_exists_at_ref(repo: Path, ref: str, path: str) -> bool:" ) ) );
  CHECK( script.contains( QStringLiteral( "[\"cat-file\", \"-e\", f\"{ref}:{path}\"]" ) ) );
  CHECK( script.contains( QStringLiteral( "candidates = [ln.split(\"\\t\", 1)[1]" ) ) );
  CHECK( script.contains( QStringLiteral( "if not _path_exists_at_ref(repo, trunk, path)" ) ) );
  CHECK( script.contains( QStringLiteral( "diffs the merge-base against the branch" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "return [ln.split(\"\\t\", 1)[1] for ln in proc.stdout.splitlines()" ) ) );
}
