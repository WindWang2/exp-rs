/***************************************************************************
  tests/test_buildci_swarm_w6b_45.cpp — Cluster W6b-45 regression case.

  MCP tool execution failures are carried in result objects with isError:true,
  not in JSON-RPC error responses.  The lab map exporter must promote those
  tool failures to a non-zero script failure and must reap or kill the MCP
  child process during cleanup.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "lab map MCP client honors tool isError and reaps the server [F-O-scripts-03-10]",
           "[buildci][w6b_45][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/export_lab_map_mcp.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def tool_content_text(result):" ) ) );
  CHECK( script.contains( QStringLiteral( "def raise_for_tool_error(method, params, result):" ) ) );
  CHECK( script.contains( QStringLiteral( "if method != \"tools/call\" or not isinstance(result, dict) or not result.get(\"isError\"):" ) ) );
  CHECK( script.contains( QStringLiteral( "tool_name = (params or {}).get(\"name\", \"<unknown tool>\")" ) ) );
  CHECK( script.contains( QStringLiteral( "detail = tool_content_text(result) or json.dumps(result, ensure_ascii=False)" ) ) );
  CHECK( script.contains( QStringLiteral( "raise RuntimeError(f\"{tool_name} failed: {detail}\")" ) ) );

  const int resultPos = script.indexOf( QStringLiteral( "result = msg.get(\"result\")" ) );
  const int toolCheckPos = script.indexOf( QStringLiteral( "raise_for_tool_error(method, params, result)" ), resultPos );
  const int returnPos = script.indexOf( QStringLiteral( "return result" ), toolCheckPos );
  REQUIRE( resultPos >= 0 );
  CHECK( toolCheckPos > resultPos );
  CHECK( returnPos > toolCheckPos );

  CHECK( script.contains( QStringLiteral( "except RuntimeError as exc:" ) ) );
  CHECK( script.contains( QStringLiteral( "sys.exit(f\"export failed: {exc}\")" ) ) );

  const int terminatePos = script.indexOf( QStringLiteral( "proc.terminate()" ) );
  const int waitPos = script.indexOf( QStringLiteral( "wait(timeout=5)" ), terminatePos );
  const int timeoutPos = script.indexOf( QStringLiteral( "except subprocess.TimeoutExpired:" ), waitPos );
  const int killPos = script.indexOf( QStringLiteral( "proc.kill()" ), timeoutPos );
  REQUIRE( terminatePos >= 0 );
  CHECK( waitPos > terminatePos );
  CHECK( timeoutPos > waitPos );
  CHECK( killPos > timeoutPos );
}
