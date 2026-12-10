/***************************************************************************
  tests/test_buildci_swarm_w6b_04.cpp — Cluster W6b-04 regression cases.

  Source-contract coverage for the Pi product runtime and its JavaScript
  regression harnesses where executing the child runtime is outside this
  sweep's build/test constraints.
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

TEST_CASE( "protocol pending cap matches sequential host execution [F-O-pi-01-02]",
           "[buildci][w6b_04][pi]" )
{
  const QString protocol = readRepoFile( QStringLiteral( "pi/product-runtime/protocol.mjs" ) );
  REQUIRE_FALSE( protocol.isEmpty() );
  const QString controlled = readRepoFile( QStringLiteral( "pi/product-runtime/controlled-session.mjs" ) );
  REQUIRE_FALSE( controlled.isEmpty() );

  CHECK( controlled.contains( QStringLiteral( "executionMode: \"sequential\"" ) ) );
  CHECK( protocol.contains( QStringLiteral( "pending: 1" ) ) );
  CHECK( protocol.contains( QStringLiteral( "if (run.pending.size >= LIMITS.pending) throw new ProtocolError(\"TOOL_CONCURRENCY\");" ) ) );
  CHECK_FALSE( protocol.contains( QStringLiteral( "run.pending.size !== 0" ) ) );
}

TEST_CASE( "bridge timer regression compares request-local handle sets [F-O-pi-02-05]",
           "[buildci][w6b_04][pi]" )
{
  const QString script = readRepoFile( QStringLiteral( "pi/test/mcp_bridge.test.mjs" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "process" ) ) );
  CHECK( script.contains( QStringLiteral( "._getActiveHandles()" ) ) );
  CHECK( script.contains( QStringLiteral( "const baseline = activeTimerHandles();" ) ) );
  CHECK( script.contains( QStringLiteral( "!baseline.has(handle)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "assert.equal(leak.length, 0" ) ) );
}

TEST_CASE( "real host e2e treats stale override as not executed [F-O-pi-02-06]",
           "[buildci][w6b_04][pi]" )
{
  const QString script = readRepoFile( QStringLiteral( "pi/test/r25_c_e2e_real_host.test.mjs" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "const envBin = process.env.EXP_RS_MCP_BIN ?? \"\";" ) ) );
  CHECK( script.contains( QStringLiteral( "existsSync(envBin)" ) ) );
  CHECK( script.contains( QStringLiteral( "EXP_RS_MCP_BIN does not exist:" ) ) );
  CHECK( script.contains( QStringLiteral( "envBinExists ? envBin : \"\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "const bin = process.env.EXP_RS_MCP_BIN ?? \"\";" ) ) );
}

TEST_CASE( "wait validation regression uses a real call log [F-O-pi-02-02]",
           "[buildci][w6b_04][pi]" )
{
  const QString script = readRepoFile( QStringLiteral( "pi/test/r30_t05_wait_semantics.test.mjs" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "const callLog = join(logDir, \"calls.log\");" ) ) );
  CHECK( script.contains( QStringLiteral( "loadShell(pi, { get_execution_status: [] }, callLog)" ) ) );
  CHECK( script.contains( QStringLiteral( "readCallLog(callLog).length, 0" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "readCallLog(join(dir, \"none\"))" ) ) );
}

TEST_CASE( "surface truncation regression compares the exact tail [F-O-pi-02-03]",
           "[buildci][w6b_04][pi]" )
{
  const QString script = readRepoFile( QStringLiteral( "pi/test/surface_snapshot.test.mjs" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "const markerEnd = marked.indexOf(" ) ) );
  CHECK( script.contains( QStringLiteral( "assert.equal(marked.slice(markerEnd), long.slice(long.length - MAX_RESULT_CHARS));" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "long.endsWith(marked.slice" ) ) );
}
