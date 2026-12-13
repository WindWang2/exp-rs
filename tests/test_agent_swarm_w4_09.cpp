// tests/test_agent_swarm_w4_09.cpp
//
// Regression corpus for code-review cluster W4-09 (module: agent —
// workspace commands + spatial contracts). One TEST_CASE per fixed finding;
// each case fails on the pre-fix code.
//
// Light suite (model test: test_spatial_contracts — Catch2WithMain +
// sicnu_agent + Qt6::Core): the command stack and the contract builders are
// layer-free value logic; no QgsApplication, no network.

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent/commands/workspace_commands.h"
#include "agent/contracts/spatial_contracts.h"
#include "agent/spatial_tools/spatial_tool.h"

#include <QStringList>

#include <cmath>
#include <limits>
#include <string>

using namespace sicnu::agent::commands;
using namespace sicnu::agent::contracts;
using sicnu::agent::spatial_tools::SpatialToolRegistry;
using sicnu::agent::spatial_tools::SpatialToolResult;

namespace {

SpatialToolResult w409CallTool( const std::string &name )
{
  const auto tool = SpatialToolRegistry::instance().find( name );
  if ( !tool )
    return SpatialToolResult::failure( "tool not registered: " + name, "NOT_FOUND", "validation" );
  return ( *tool )->execute( Json::Value( Json::objectValue ) );
}

} // namespace

TEST_CASE( "workspace: undo/redo tell an empty stack apart from a failed replay [F-S-agent-commands-01-01]",
           "[agent][commands][w4-09]" )
{
  auto &stack = WorkspaceCommandStack::instance();
  stack.clear();
  registerWorkspaceCommandTools();

  // Empty stack: benign EMPTY at both levels.
  CHECK( stack.undoDetailed() == WorkspaceReplayResult::Empty );
  const SpatialToolResult emptyUndo = w409CallTool( "workspace:undo" );
  REQUIRE_FALSE( emptyUndo.success );
  CHECK( emptyUndo.errorCode == "EMPTY" );

  // A transaction whose undo callback fails: the replay is a failure, never
  // "nothing to undo" — the partially rolled-back transaction is discarded.
  const auto failingTransaction = [&stack] {
    const QString txn = stack.beginTransaction( QStringLiteral( "fragile" ) );
    const bool added =
      stack.addCommand( txn, WorkspaceCommand{ QStringLiteral( "fragile" ),
                                               [] { return true; },   // redo applies fine
                                               [] { return false; } } ); // undo fails
    return added && stack.commit( txn );
  };

  REQUIRE( failingTransaction() );
  CHECK( stack.undoDetailed() == WorkspaceReplayResult::Failed );
  // The failed transaction is gone — not silently re-queued, not redoable.
  CHECK( stack.undoDetailed() == WorkspaceReplayResult::Empty );
  CHECK( stack.redoDetailed() == WorkspaceReplayResult::Empty );

  REQUIRE( failingTransaction() );
  const SpatialToolResult failedUndo = w409CallTool( "workspace:undo" );
  REQUIRE_FALSE( failedUndo.success );
  CHECK( failedUndo.errorCode == "UNDO_FAILED" );

  // Same distinction on the redo surface: an empty redo stack is EMPTY, a
  // failed re-apply is REDO_FAILED.
  CHECK( stack.redoDetailed() == WorkspaceReplayResult::Empty );
  const SpatialToolResult emptyRedo = w409CallTool( "workspace:redo" );
  REQUIRE_FALSE( emptyRedo.success );
  CHECK( emptyRedo.errorCode == "EMPTY" );

  int attempts = 0;
  const QString txn = stack.beginTransaction( QStringLiteral( "flaky" ) );
  REQUIRE( stack.addCommand( txn, WorkspaceCommand{ QStringLiteral( "flaky" ),
                                                    [ &attempts ] {
                                                      ++attempts;
                                                      return attempts == 1; // commit passes, redo fails
                                                    },
                                                    [] { return true; } } ) );
  REQUIRE( stack.commit( txn ) );
  REQUIRE( stack.undoDetailed() == WorkspaceReplayResult::Applied );
  const SpatialToolResult failedRedo = w409CallTool( "workspace:redo" );
  REQUIRE_FALSE( failedRedo.success );
  CHECK( failedRedo.errorCode == "REDO_FAILED" );
  stack.clear();
}

TEST_CASE( "workspace: open transactions are bounded with FIFO eviction [R1-agent-P3-12]",
           "[agent][commands][w4-09]" )
{
  auto &stack = WorkspaceCommandStack::instance();
  stack.clear();

  // Begin far more transactions than the open cap without committing any:
  // the stalest must be evicted instead of accumulating for the process
  // lifetime. Eviction is observable through commit(): an evicted id fails
  // as unknown, a recent one still commits.
  QStringList ids;
  for ( int i = 0; i < 150; ++i )
    ids << stack.beginTransaction( QStringLiteral( "abandoned-%1" ).arg( i ) );

  QString error;
  CHECK_FALSE( stack.commit( ids.first(), &error ) );
  CHECK( error.contains( QStringLiteral( "unknown transaction" ) ) );
  CHECK( stack.commit( ids.last() ) );
  stack.clear();
}

TEST_CASE( "contracts: NaN compatibility is not a perfect score, paginate cannot overflow [F-S-agent-contracts-01-01]",
           "[agent][contracts][w4-09]" )
{
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();

  // The builder never maps a non-finite input onto a perfect score: NaN fed
  // through the min/max clamp used to come out as exactly 1.0.
  const Json::Value nanCandidate = makeCapabilityCandidate(
    "alg:x", "algorithm", nan, Json::Value( Json::arrayValue ), Json::Value( Json::arrayValue ),
    Json::Value( Json::objectValue ) );
  CHECK( nanCandidate["compatibility"].asDouble() == 0.0 );
  const Json::Value infCandidate = makeCapabilityCandidate(
    "alg:x", "algorithm", inf, Json::Value( Json::arrayValue ), Json::Value( Json::arrayValue ),
    Json::Value( Json::objectValue ) );
  CHECK( infCandidate["compatibility"].asDouble() == 0.0 );

  // Finite clamping is unchanged.
  const Json::Value clamped = makeCapabilityCandidate(
    "alg:x", "algorithm", 1.5, Json::Value( Json::arrayValue ), Json::Value( Json::arrayValue ),
    Json::Value( Json::objectValue ) );
  CHECK( clamped["compatibility"].asDouble() == 1.0 );

  // The validator rejects a non-finite score instead of waving it through
  // (NaN passes both range comparisons, so finiteness needs its own check).
  const auto manualCandidate = []( double compatibility ) {
    Json::Value c( Json::objectValue );
    c["candidate"] = "alg:x";
    c["kind"] = "algorithm";
    c["compatibility"] = compatibility;
    return c;
  };
  CHECK_FALSE( validateCapabilityCandidate( manualCandidate( nan ) ).empty() );
  CHECK( validateCapabilityCandidate( manualCandidate( 0.5 ) ).empty() );

  // offset + limit is caller-controlled arithmetic: limit == INT_MAX must
  // not overflow the int sum — the page beyond the offset is still served.
  Json::Value items( Json::arrayValue );
  for ( int i = 0; i < 3; ++i )
    items.append( i );
  const Json::Value page = paginate( items, 1, std::numeric_limits<int>::max() );
  REQUIRE( page["items"].size() == 2 );
  CHECK( page["items"][0].asInt() == 1 );
  CHECK( page["next_offset"].asInt() == -1 );
}

TEST_CASE( "contracts: a payload cannot overwrite the envelope reserved keys [R1-agent-P3-26]",
           "[agent][contracts][w4-09]" )
{
  Json::Value payload( Json::objectValue );
  payload["kind"] = "execution_plan"; // conflicting member, must be dropped
  payload["schema_version"] = "9.9";
  payload["target"] = "x";
  const Json::Value doc = makeEnvelope( "preflight_result", payload );
  CHECK( doc["kind"].asString() == "preflight_result" );
  CHECK( doc["schema_version"].asString() == std::string( kContractsSchemaVersion ) );
  CHECK( doc["target"].asString() == "x" );
  CHECK( checkEnvelope( doc, "preflight_result" ).empty() );

  // A payload without the reserved keys is unaffected.
  Json::Value clean( Json::objectValue );
  clean["target"] = "y";
  const Json::Value cleanDoc = makeEnvelope( "preflight_result", clean );
  CHECK( cleanDoc["kind"].asString() == "preflight_result" );
  CHECK( cleanDoc["target"].asString() == "y" );
}
