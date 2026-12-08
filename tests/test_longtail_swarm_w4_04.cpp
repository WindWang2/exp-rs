/***************************************************************************
  tests/test_longtail_swarm_w4_04.cpp — Cluster W4-04 regression case.

  A pre-aborted MCP request has no server-side rpc id: the bridge must not
  spawn a generation or write notifications/cancelled for it. The behavioral
  oracle lives in pi/test/mcp_bridge.test.mjs (already run by pi_test_suite);
  this case pins the transport and regression contract in the CTest sweep.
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

TEST_CASE( "mcp bridge: pre-aborted requests are never dispatched [R1-_longtail-P3-44]",
           "[longtail][w4_04][pi]" )
{
  const QString bridge = readText( QStringLiteral( "pi/mcp_bridge.ts" ) );
  REQUIRE_FALSE( bridge.isEmpty() );
  const int request = bridge.indexOf( QStringLiteral( "request(method: string, params: any, signal?: AbortSignal)" ) );
  REQUIRE( request >= 0 );
  const int abortGuard = bridge.indexOf( QStringLiteral( "if (signal?.aborted)" ), request );
  const int healthyDispatch = bridge.indexOf( QStringLiteral( "return this.sendRequest" ), request );
  const int startDispatch = bridge.indexOf( QStringLiteral( "return this.start().then" ), request );
  REQUIRE( healthyDispatch > request );
  REQUIRE( startDispatch > request );
  CHECK( abortGuard > request );
  CHECK( abortGuard < healthyDispatch );
  CHECK( abortGuard < startDispatch );

  const int sendRequest = bridge.indexOf( QStringLiteral( "private sendRequest" ), request );
  REQUIRE( sendRequest > request );
  const int defensiveAbort = bridge.indexOf( QStringLiteral( "if (signal.aborted)" ), sendRequest );
  const int addListener = bridge.indexOf( QStringLiteral( "signal.addEventListener" ), defensiveAbort );
  REQUIRE( defensiveAbort > sendRequest );
  REQUIRE( addListener > defensiveAbort );
  const QString preDispatch = bridge.mid( defensiveAbort, addListener - defensiveAbort );
  CHECK( preDispatch.contains( QStringLiteral( "clearTimeout(timer);" ) ) );
  CHECK( preDispatch.contains( QStringLiteral( "BRIDGE_ERRORS.ABORTED" ) ) );
  CHECK_FALSE( preDispatch.contains( QStringLiteral( "notifications/cancelled" ) ) );

  const QString suite = readText( QStringLiteral( "pi/test/mcp_bridge.test.mjs" ) );
  REQUIRE_FALSE( suite.isEmpty() );
  CHECK( suite.contains( QStringLiteral( "assert.equal(spawnCount(counter), 0);" ) ) );
  CHECK( suite.contains( QStringLiteral( "assert.equal(cancellations.length, 0);" ) ) );
}
