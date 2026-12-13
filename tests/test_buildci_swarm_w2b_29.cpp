/***************************************************************************
  tests/test_buildci_swarm_w2b_29.cpp — Cluster W2b-29 regression case.

  The clang-tidy lane script is itself the CI contract: headers must survive
  the compile_commands split and receive synthetic lint commands.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "run_clang_tidy_changed: header-only diffs keep lintable compile commands [F-O-scripts-03-02]",
           "[buildci][w2b_29][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/run_clang_tidy_changed.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int rawPos = script.indexOf( QStringLiteral( "RAW_FILES=\"$(git diff" ) );
  const int headersPos = script.indexOf( QStringLiteral( "CHANGED_HEADERS=\"$(printf '%s\\n' \"${RAW_FILES}\"" ) );
  const int filterPos = script.indexOf( QStringLiteral( "if ! FILES=\"$(printf" ) );
  REQUIRE( rawPos >= 0 );
  REQUIRE( headersPos > rawPos );
  REQUIRE( filterPos > headersPos );
  CHECK( script.contains( QStringLiteral( "compile_commands filter failed; refusing to silently pass" ) ) );
  CHECK( script.contains( QStringLiteral( "could not prepare the clang-tidy compile database" ) ) );

  CHECK( script.contains( QStringLiteral( "clone_for_header" ) ) );
  CHECK( script.contains( QStringLiteral( "direct_include_score(candidate[1], header)" ) ) );
  CHECK( script.contains( QStringLiteral( "tokens[index] = header_path" ) ) );
  CHECK( script.contains( QStringLiteral( "tokens[index:index] = [\"-x\", \"c++\"]" ) ) );
  CHECK( script.contains( QStringLiteral( "clone[\"file\"] = header_path" ) ) );
  CHECK( script.contains( QStringLiteral( "synthetic header compile command" ) ) );
  CHECK( script.contains( QStringLiteral( "echo \"${LINT_FILES}\" | xargs clang-tidy" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "CHANGED_HEADERS=\"$(printf '%s\\n' \"${FILES}\"" ) ) );
}
