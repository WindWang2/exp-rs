/***************************************************************************
  tests/test_buildci_swarm_w2b_31.cpp — Cluster W2b-31 regression cases.

  build.cmd is the Windows CI contract; these static assertions pin the batch
  parsing/state-reset behavior that cannot be exercised on the Linux lane.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString buildCmdText()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/windows/build.cmd" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  QString text = QString::fromUtf8( file.readAll() );
  text.replace( QStringLiteral( "\r\n" ), QStringLiteral( "\n" ) );
  return text;
}
} // namespace

TEST_CASE( "build.cmd: build targets are accumulated after option parsing [F-O-scripts-05-01]",
           "[buildci][w2b_31][scripts]" )
{
  const QString script = buildCmdText();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "set \"TARGETS=\"" ) ) );
  CHECK( script.contains( QStringLiteral( ":build_targets" ) ) );
  CHECK( script.contains( QStringLiteral( "set \"TARGETS=%TARGETS% \"%~1\"\"" ) ) );
  CHECK( script.contains( QStringLiteral( "if not \"%TARGETS%\"==\"\" set \"BUILDCMD=%BUILDCMD% --%TARGETS%\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "set \"BUILDCMD=%BUILDCMD% -- %*\"" ) ) );
}

TEST_CASE( "build.cmd: doctor cache lookups reset and report missing values [F-O-scripts-05-02]",
           "[buildci][w2b_31][scripts]" )
{
  const QString script = buildCmdText();
  REQUIRE_FALSE( script.isEmpty() );

  const int cachePos = script.indexOf( QStringLiteral( ":cache_line" ) );
  REQUIRE( cachePos >= 0 );
  const int resetPos = script.indexOf( QStringLiteral( "set \"CV=\"" ), cachePos );
  const int forPos = script.indexOf( QStringLiteral( "for /f \"usebackq delims=\"" ), cachePos );
  const int emptyPos = script.indexOf( QStringLiteral( "if \"%CV%\"==\"\"" ), cachePos );
  CHECK( resetPos > cachePos );
  CHECK( forPos > resetPos );
  CHECK( emptyPos > forPos );
  CHECK( script.contains( QStringLiteral( "echo   [missing] %~1\n" ) ) );
  const int emptyMissingPos = script.indexOf( QStringLiteral( "set \"MISSING=1\"" ), emptyPos );
  CHECK( emptyMissingPos > emptyPos );
}
