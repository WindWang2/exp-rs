/***************************************************************************
  tests/test_buildci_swarm_w6b_07.cpp — Cluster W6b-07 regression cases.

  ci.yml honesty contracts: the LONG_RUN comment must describe the on-demand
  reality instead of pointing at documentation that does not exist, and the
  Windows disk-cleanup steps must not echo "keep" for paths they delete.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readRepoFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
} // namespace

TEST_CASE( "ci LONG_RUN note states the on-demand reality without a dangling doc pointer [F-O-ci-workflows-01-03]",
           "[buildci][w6b_07][ci]" )
{
  const QString ci = readRepoFile( QStringLiteral( ".github/workflows/ci.yml" ) );
  REQUIRE_FALSE( ci.isEmpty() );

  // The pre-fix comment claimed LONG_RUN was "the dedicated session
  // documented in TEST_INFRA.md"; that document contains no LONG_RUN
  // procedure at all, and no lane ever selects the label.
  CHECK_FALSE( ci.contains( QStringLiteral( "the dedicated session documented in TEST_INFRA.md" ) ) );
  CHECK( ci.contains( QStringLiteral( "LONG_RUN suites run only on demand" ) ) );
  CHECK( ci.contains( QStringLiteral( "no CI lane selects them" ) ) );
  // Both halves of the manual contract: the registrations are enumerated and
  // the on-demand invocation is spelled out.
  CHECK( ci.contains( QStringLiteral( "test_python_agent_gui_delivery" ) ) );
  CHECK( ci.contains( QStringLiteral( "test_mlops9_scale[longrun]" ) ) );
  CHECK( ci.contains( QStringLiteral( "ctest --test-dir build -L LONG_RUN -j1" ) ) );
}

TEST_CASE( "ci Windows cleanup never echoes keep for paths it deletes [F-O-ci-workflows-01-05]",
           "[buildci][w6b_07][ci]" )
{
  const QString ci = readRepoFile( QStringLiteral( ".github/workflows/ci.yml" ) );
  REQUIRE_FALSE( ci.isEmpty() );

  // Pre-fix both Windows jobs echoed `keep <path>` for directories the very
  // next lines Remove-Item unconditionally — a self-contradictory CI log.
  CHECK_FALSE( ci.contains( QStringLiteral( "echo \"keep $p\"" ) ) );
  CHECK_FALSE( ci.contains( QStringLiteral( "foreach ($p in @(\"C:\\Android\"" ) ) );
  // The cleanup itself is intentional and stays.
  CHECK( ci.contains( QStringLiteral( "Remove-Item -Recurse -Force \"C:\\Android\"" ) ) );
}
