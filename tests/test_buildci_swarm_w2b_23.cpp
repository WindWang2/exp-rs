/***************************************************************************
  tests/test_buildci_swarm_w2b_23.cpp — Cluster W2b-23 regression case.

  Pins the reproduce-import smoke contract: malformed CLI invocations must
  return exactly InvalidInput (6), so crash exits such as 134/139 can never
  masquerade as successful validation.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{
QString readText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}
} // namespace

TEST_CASE( "reproduce import smoke: validation refuses crashes as passes [F-O-scripts-02-05]", "[buildci][w2b_23][scripts]" )
{
  const QString script = readText( QStringLiteral( "scripts/dev/r29_t04_reproduce_import_smoke.sh" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "expect_invalid_input()" ) ) );
  CHECK( script.contains( QStringLiteral( "if [ \"$code\" -eq 6 ]; then" ) ) );
  CHECK( script.contains( QStringLiteral( "expect_invalid_input \"[1] missing --bundle\" \"$code\" \"$out\"" ) ) );
  CHECK( script.contains( QStringLiteral( "expect_invalid_input \"[4] unknown subcommand\" \"$code\" \"$out\"" ) ) );
  CHECK( script.contains( QStringLiteral( "tail -n 8" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "[ $code -gt 0 ] && [ $code -ne 126 ] && [ $code -ne 127 ]" ) ) );
}
