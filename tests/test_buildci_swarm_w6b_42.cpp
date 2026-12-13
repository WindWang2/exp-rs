/***************************************************************************
  tests/test_buildci_swarm_w6b_42.cpp — Cluster W6b-42 regression case.

  Test fixtures create disposable repositories.  Repository-selecting git
  variables inherited from a hook or wrapper must never redirect fixture
  commits or tool subprocesses at the caller's real checkout.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "dev fixtures strip inherited repository-selecting git environment [F-O-scripts-04-05]",
           "[buildci][w6b_42][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/dev/tests/_fixtures.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "_INHERITED_GIT_REPO_ENV_KEYS = (" ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_DIR\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_WORK_TREE\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_INDEX_FILE\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_OBJECT_DIRECTORY\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_ALTERNATE_OBJECT_DIRECTORIES\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_COMMON_DIR\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"GIT_NAMESPACE\"," ) ) );
  CHECK( script.contains( QStringLiteral( "_strip_inherited_git_repo_env(full_env)" ) ) );
  CHECK( script.contains( QStringLiteral( "_strip_inherited_git_repo_env(env)" ) ) );
  CHECK( script.contains( QStringLiteral( "git(cwd, \"rev-parse\", \"--show-toplevel\", env=env)" ) ) );
  CHECK( script.contains( QStringLiteral( "Path(top.stdout.strip()).resolve() == cwd.resolve()" ) ) );
}
