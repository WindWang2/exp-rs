// tests/test_agent_ocr_p1_mcp_persist.cpp — regression for the ADR 0213
// follow-up carried by GOAL 05 WP C: an MCP-server process must persist its
// run records across sessions. The mechanism under test is the one the
// McpServer::start wiring installs: the process-wide store-path provider,
// which makes recordTerminalRun writes land in the workspace governance DB
// instead of the memory-only fallback. The persistence contract is proven
// at the store level (terminal write → close → reopen read-only →
// readable), and a source contract pins the wiring point itself.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/run_record_store.h"

#include <QFile>
#include <QTemporaryDir>

#include <string>

TEST_CASE( "MCP-process run records persist across sessions via the store-path provider",
           "[run_history][ocr_p1_mcp_persist]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const std::string dbPath = dir.filePath( "mcp.governance.db" ).toStdString();

  // Install the provider exactly the way the McpServer::start wiring does:
  // resolve the workspace governance DB path; an empty string keeps the
  // store memory-only. Here the "workspace" is the temporary DB file.
  sicnu::run_history::setRunRecordStorePathProvider(
    [&dbPath]() -> std::string { return dbPath; } );

  // The terminal write path used inside the MCP process (TaskCenter's
  // terminal hook → recordTerminalRun) lazily opens through the provider.
  const std::string executionId = "task-424242";
  {
    auto &store = sicnu::run_history::RunRecordStore::instance();
    store.close(); // start from a known closed state
    sicnu::run_history::TerminalRun probe;
    probe.taskId = 424242;
    probe.algorithmId = "rs:spectral_index";
    probe.sourceTag = "mcp";
    probe.statusName = "completed";
    probe.startedAtMs = 1700000000000LL;
    probe.finishedAtMs = 1700000001000LL;
    sicnu::run_history::recordTerminalRun( probe );
    // The write went to the governance DB, not the memory fallback.
    REQUIRE_FALSE( store.memoryOnly() );
    const auto written = store.find( executionId );
    REQUIRE( written.has_value() );
    REQUIRE( runSurfaceName( written->surface ) == "mcp" );
  }

  // Session boundary: drop every handle and reopen from disk the way the
  // next MCP process (or the CLI `history` reader) does.
  sicnu::run_history::RunRecordStore::instance().close();
  {
    sicnu::run_history::RunRecordStore fresh;
    std::string error;
    REQUIRE( fresh.openReadOnly( dbPath, &error ) );
    const auto record = fresh.find( executionId );
    REQUIRE( record.has_value() );
    REQUIRE( record->algorithmId == "rs:spectral_index" );
    REQUIRE( runSurfaceName( record->surface ) == "mcp" );
    REQUIRE( record->status == "completed" );
  }

  // Uninstall the provider so later cases in this binary stay memory-only.
  sicnu::run_history::setRunRecordStorePathProvider(
    []() -> std::string { return {}; } );
  sicnu::run_history::RunRecordStore::instance().close();
}

TEST_CASE( "McpServer::start installs the store-path provider (wiring contract)",
           "[run_history][ocr_p1_mcp_persist][wiring]" )
{
  // The wiring is one seam call inside McpServer::start; the unit suite
  // cannot run a real stdio MCP server, so the contract is pinned at source
  // level (same discipline as the RunHistoryDock registration check).
  QFile source( QString( CMAKE_SOURCE_DIR ) + "/src/agent/mcp_server.cpp" );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( source.readAll() );
  REQUIRE( text.contains( "setRunRecordStorePathProvider" ) );
  REQUIRE( text.contains( "workspaceService" ) );
}
