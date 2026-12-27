// tests/test_agent_swarm_w4_13.cpp
//
// Regression corpus for code-review cluster W4-13 (module: agent).
// One TEST_CASE per fixed finding where a deterministic unit seam exists.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent_loop/fake_seams.h"
#include "agent/tool_catalog/agent_tool_catalog.h"
#include "agent/tool_catalog/surface_registry.h"
#include "agent/tool_catalog/workspace_containment.h"
#include "agent/tools/agent_session_adapter.h"
#include "agent_loop/decision_record.h"
#include "agent_loop/scientific_agent_session.h"
#include "agent_loop/session_journal.h"
#include "agent_ops/autonomy_ops_gate.h"
#include "agent_ops/diagnostic_bridge.h"
#include "agent_ops/repair_approval.h"
#include "agent_ops/secret_redactor.h"
#include "agentbench/evaluator.h"
#include "agentbench/report.h"
#include "agentbench/trace.h"
#include "agent/autonomy/autonomy_capability.h"

#include <QFile>
#include <QTemporaryDir>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include <string>
#include <utility>
#include <vector>

namespace
{

sicnu::agent::tool_catalog::AgentTool makeCatalogTool( const std::string &name )
{
  sicnu::agent::tool_catalog::AgentTool tool;
  tool.name = name;
  tool.displayName = name;
  tool.category = sicnu::agent::tool_catalog::ToolCategory::Custom;
  tool.description = "W4-13 test tool";
  return tool;
}

} // namespace

TEST_CASE( "tool catalog export: malformed input schemas degrade per tool [F-S-agent-tool-catalog-01-04]",
           "[agent][swarm_w4_13][tool_catalog]" )
{
  using sicnu::agent::tool_catalog::AgentTool;
  using sicnu::agent::tool_catalog::AgentToolCatalog;

  AgentTool valid = makeCatalogTool( "custom:w4_valid" );
  valid.inputSchema["type"] = "object";
  valid.inputSchema["properties"] = Json::Value( Json::objectValue );

  AgentTool malformed = makeCatalogTool( "custom:w4_bad_schema" );
  malformed.inputSchema = Json::Value( Json::arrayValue );
  malformed.inputSchema.append( "not-an-object" );

  const std::vector<AgentTool> tools{ valid, malformed };
  const auto &catalog = AgentToolCatalog::instance();

  // Red: the first malformed registration threw out of both export loops, so
  // these calls never produced the valid tool either.
  const Json::Value openAi = catalog.exportOpenAiToolDefinitions( tools );
  REQUIRE( openAi.isArray() );
  REQUIRE( openAi.size() == 2 );
  CHECK( openAi[0]["function"]["parameters"].isMember( "properties" ) );
  CHECK( openAi[1]["function"]["parameters"]["type"].asString() == "object" );
  CHECK( openAi[1]["function"]["parameters"].isMember( "schemaError" ) );

  const Json::Value mcp = catalog.exportMcpTools( tools );
  REQUIRE( mcp.isArray() );
  REQUIRE( mcp.size() == 2 );
  CHECK( mcp[0]["schema"].isMember( "properties" ) );
  CHECK( mcp[1]["schema"]["type"].asString() == "object" );
  CHECK( mcp[1]["schema"].isMember( "schemaError" ) );
}

TEST_CASE( "surface registry: read-only editing facts are inside the MCP allow policy [F-S-agent-tool-catalog-01-03]",
           "[agent][swarm_w4_13][surface_registry]" )
{
  // Red: SpatialToolProvider listed editing:state, but the allow-prefix table
  // omitted editing:, so this policy check hid it from tools/list and dispatch.
  CHECK( sicnu::agent::tool_catalog::surfaceIdAllowed( QStringLiteral( "editing:state" ) ) );
  CHECK( sicnu::agent::tool_catalog::surfaceAllowedPrefixes().contains( QStringLiteral( "editing:" ) ) );
}

#ifndef _WIN32
TEST_CASE( "workspace containment: FIFO artifacts are rejected without blocking open [F-S-agent-tool-catalog-01-02]",
           "[agent][swarm_w4_13][workspace_containment]" )
{
#ifdef Q_OS_UNIX
  QTemporaryDir workspace;
  REQUIRE( workspace.isValid() );
  const QString fifoPath = workspace.filePath( QStringLiteral( "artifact.fifo" ) );
  REQUIRE( ::mkfifo( QFile::encodeName( fifoPath ).constData(), 0600 ) == 0 );

  QFile file;
  QString detail;
  // Red: QFile::open(ReadOnly) blocked on the writerless FIFO before fstat()
  // could classify it, so the case timed out instead of reaching these checks.
  CHECK_FALSE( sicnu::agent::tool_catalog::containment::openFileWithinWorkspace(
    file, fifoPath, workspace.path(), &detail ) );
  CHECK( detail.contains( QStringLiteral( "not a regular file" ) ) );
#endif
}
#endif // !_WIN32 — X-TE-01-F09: the case no longer registers (and passes
// vacuously) on Windows; FIFO open semantics are Unix-specific and the
// Windows lane simply does not carry this case.


TEST_CASE( "harness preflight: identity failure checks stay a string array [F-S-agent-tools-01-03]",
           "[agent][swarm_w4_13][agent_session_adapter]" )
{
  QTemporaryDir workspace;
  REQUIRE( workspace.isValid() );
  const std::string missing = workspace.filePath( QStringLiteral( "missing.tif" ) ).toStdString();

  sicnu::agent_loop::PlanDraft plan;
  plan.valid = true;
  plan.bindings = Json::Value( Json::objectValue );
  Json::Value input( Json::objectValue );
  input["name"] = "input";
  input["ref"] = missing;
  plan.bindings["inputs"].append( input );
  plan.bindings["pins"]["datasets"]["input"]["path"] = missing;

  sicnu::agent::HarnessPreflight preflight;
  const sicnu::agent_loop::PreflightReport report =
    preflight.check( plan, sicnu::agent_loop::DataStateSnapshot() );

  // Red: checks was assigned the structured HarnessError.details object
  // ({path: ...}), so isArray() was false and the session later called
  // asString() on object values.
  REQUIRE( report.verdict == "blocked" );
  REQUIRE( report.checks.isArray() );
  REQUIRE_FALSE( report.checks.empty() );
  for ( const Json::Value &check : report.checks )
    CHECK( check.isString() );
  REQUIRE( report.checks[0].isString() );
  CHECK( report.checks[0].asString().find( "DATASET_NOT_FOUND" ) != std::string::npos );
}

TEST_CASE( "decision record: empty selected object remains journal-compatible [F-S-agent-loop-01-04]",
           "[agent][swarm_w4_13][decision_record]" )
{
  Json::Value doc( Json::objectValue );
  doc["schema_version"] = "1.0";
  doc["decision_id"] = "decision-1";
  doc["session_id"] = "session-1";
  doc["stage"] = "preflight";
  doc["recorded_at"] = Json::Int64( 1 );
  doc["inputs"] = Json::Value( Json::objectValue );
  doc["selected"]["action"] = "refuse";
  doc["reason"] = "test decision";
  doc["alternatives"] = Json::Value( Json::arrayValue );
  doc["evidence"] = Json::Value( Json::arrayValue );

  std::string error;
  REQUIRE( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() );

  // Contract decision: legacy empty selected objects remain parseable for
  // journal backward compatibility, while missing or non-object selected
  // stays fail-closed. The resume reconciler owns the ambiguity when such a
  // legacy execute record also carries inputs.run_id (covered in
  // test_agent_ops_core.cpp).
  doc["selected"] = Json::Value( Json::objectValue );
  CHECK( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() );
  doc["selected"] = Json::Value( 42 );
  error.clear();
  CHECK_FALSE( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() );
  CHECK( error.find( "selected" ) != std::string::npos );
  doc.removeMember( "selected" );
  error.clear();
  CHECK_FALSE( sicnu::agent_loop::DecisionRecord::fromJson( doc, &error ).has_value() );
  CHECK( error.find( "selected" ) != std::string::npos );
}

TEST_CASE( "agent session: blocked preflight serializes structured checks as evidence [F-S-agent-loop-01-02]",
           "[agent][swarm_w4_13][scientific_agent_session]" )
{
  using namespace sicnu::agent_loop;

  RepairProposal proposal;
  proposal.ruleId = "align_to_reference";
  proposal.riskClass = "shape_preserving";
  proposal.operatorId = "gdal:reproject";
  FakeScenario scenario;
  scenario.preflight = { { "blocked", { proposal } } };
  FakeSeams seams( scenario );
  ScientificAgentSession::Dependencies deps{
    &seams.dataProvider(), &seams.planner(), &seams.preflight(),
    &seams.executor(), &seams.verifier(), &seams.diagnoser()
  };
  ScientificAgentSession session( SessionPolicy::defaults(), deps, {}, "sess-w4-13-blocked" );

  SessionRunRequest request;
  request.goal = "compute NDVI for the scene";
  request.intent = "ndvi";
  // Red: the blocked branch called asString() on FakePreflight's object-valued
  // check and Json::LogicError escaped run() before the typed refusal.
  const SessionResult result = session.run( request );

  REQUIRE_FALSE( result.ok );
  REQUIRE( result.terminalState == terminal_states::kRefused );
  REQUIRE( result.stopReason == stop_reasons::kPreflightBlocked );
  bool foundStructuredEvidence = false;
  for ( const DecisionRecord &decision : result.summary.decisions )
    for ( const DecisionEvidence &item : decision.evidence )
      if ( item.ref.find( "align_to_reference" ) != std::string::npos )
        foundStructuredEvidence = true;
  CHECK( foundStructuredEvidence );
}

TEST_CASE( "session journal: load uses strict JSON parsing [F-S-agent-loop-01-03]",
           "[agent][swarm_w4_13][session_journal]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const std::vector<std::pair<std::string, std::string>> hostileDocuments{
    { "dupkeys", "{\"schema_version\":\"1.0\",\"schema_version\":\"1.0\",\"session_id\":\"dupkeys\",\"next_seq\":1,\"entries\":[]}" },
    { "comments", "{\"schema_version\":\"1.0\",// hostile comment\n\"session_id\":\"comments\",\"next_seq\":1,\"entries\":[]}" },
    { "extra", "{\"schema_version\":\"1.0\",\"session_id\":\"extra\",\"next_seq\":1,\"entries\":[]} trailing" }
  };

  for ( const auto &[sessionId, body] : hostileDocuments )
  {
    const QString path = dir.filePath( QString::fromStdString( sessionId + ".json" ) );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    REQUIRE( file.write( body.data(), static_cast<qint64>( body.size() ) ) == static_cast<qint64>( body.size() ) );
    file.close();

    std::string error;
    // Red: jsoncpp defaults accepted duplicate keys and comments, and without
    // failIfExtra trailing bytes after a complete document were ignored.
    CHECK_FALSE( sicnu::agent_loop::SessionJournal::load( dir.path().toStdString(), sessionId, &error ).has_value() );
    CHECK( error.find( "corrupt document" ) != std::string::npos );
  }
}

TEST_CASE( "ops autonomy gate: unknown mutate kinds fail closed [F-S-agent-ops-01-02]",
           "[agent][swarm_w4_13][autonomy_ops_gate]" )
{
  using sicnu::agent::autonomy::assistance_capabilities::kAutonomousExecution;
  using sicnu::agent::autonomy::assistance_capabilities::kReadOnlyQuery;

  // Red: the fallthrough returned read-only, so an unrecognized mutating verb
  // was easier to authorize than every known mutating verb.
  CHECK( sicnu::agent_ops::capabilityForMutate( "future_destructive_verb" ) == kAutonomousExecution );
  CHECK( sicnu::agent_ops::capabilityForMutate( "" ) == kAutonomousExecution );
  CHECK( sicnu::agent_ops::capabilityForMutate( "execute" ) == kAutonomousExecution );
  CHECK( kReadOnlyQuery != kAutonomousExecution );
}

TEST_CASE( "diagnostic bridge: runtime failure outranks indeterminate verifier [F-S-agent-ops-01-03]",
           "[agent][swarm_w4_13][diagnostic_bridge]" )
{
  sicnu::agent_loop::ExecutionOutcome runtime;
  runtime.finished = true;
  runtime.succeeded = false;
  runtime.state = "failed";
  runtime.errorCode = "TIMEOUT";

  sicnu::agent_ops::DiagnosticInputs inputs;
  inputs.runtime = runtime;
  inputs.indeterminateVerifier = true;

  const auto diagnostic = sicnu::agent_ops::DiagnosticBridge().diagnose( inputs );
  REQUIRE( diagnostic.has_value() );
  // Red: the unguarded indeterminate branch overwrote TIMEOUT with
  // VERIFIER_INDETERMINATE and the non-retryable ask advisory.
  CHECK( diagnostic->rootCauseCode == "TIMEOUT" );
  CHECK( diagnostic->retryable );
  CHECK( diagnostic->advisoryNext == sicnu::agent_ops::recovery_action::kRetry );
}

TEST_CASE( "repair approval: MAC covers the full SHA-256 output [F-S-agent-ops-02-02]",
           "[agent][swarm_w4_13][repair_approval]" )
{
  const std::string secret( 64, 'a' );
  Json::Value token = sicnu::agent_ops::mintRepairApprovalToken(
    "findings-1", 7, 1000, 1000, secret );
  REQUIRE( token.isObject() );
  // Red: approvalMac resized the hex MAC to 16 chars (64 bits), so this
  // full-length assertion failed before any tamper case ran.
  REQUIRE( token["digest"].asString().size() == 64 );
  CHECK( std::string( sicnu::agent_ops::verifyRepairApprovalToken(
           token, "findings-1", 7, 1500, secret ) ) == sicnu::agent_ops::approval_check::kOk );

  std::string tamperedDigest = token["digest"].asString();
  tamperedDigest[20] = tamperedDigest[20] == '0' ? '1' : '0';
  token["digest"] = tamperedDigest;
  CHECK( std::string( sicnu::agent_ops::verifyRepairApprovalToken(
           token, "findings-1", 7, 1500, secret ) ) == sicnu::agent_ops::approval_check::kTampered );
}

TEST_CASE( "secret redactor: broader credential keys without hiding token metrics [F-S-agent-ops-02-03]",
           "[agent][swarm_w4_13][secret_redactor]" )
{
  using sicnu::agent_ops::isSecretKey;

  // Red: pwd/passphrase/cookie/set-cookie/signature were not secret keys,
  // while max_tokens and token_count matched the unconstrained token needle.
  for ( const char *key : { "pwd", "passphrase", "cookie", "set-cookie", "signature", "accessToken" } )
    CHECK( isSecretKey( key ) );
  for ( const char *key : { "max_tokens", "token_count", "prompt_tokens", "total_tokens" } )
    CHECK_FALSE( isSecretKey( key ) );

  Json::Value doc( Json::objectValue );
  doc["region"] = "asia-pacific imagery archive";
  doc["aws"] = "ASIA1234567890ABCDEF";
  const Json::Value redacted = sicnu::agent_ops::redactAndBound( doc, 4096 );
  CHECK( redacted["region"].asString() == "asia-pacific imagery archive" );
  CHECK( redacted["aws"].asString() == "[REDACTED]" );
}

TEST_CASE( "agentbench evaluator: explicit null required evidence is undelivered [F-S-agentbench-01-03]",
           "[agent][swarm_w4_13][agentbench_evaluator]" )
{
  using namespace sicnu::agentbench;

  AgentCase benchCase;
  benchCase.caseId = "case-w4-13";
  benchCase.allowedTools.push_back( "tool" );
  EvidenceExpectation expectation;
  expectation.id = "evidence-1";
  expectation.requiredFields.push_back( "quality" );
  benchCase.evidence.push_back( expectation );

  AgentTrace trace;
  trace.traceId = "trace-w4-13";
  trace.caseId = benchCase.caseId;
  TraceEvidence delivered;
  delivered.id = expectation.id;
  delivered.fields["quality"] = Json::nullValue;
  trace.evidence.push_back( delivered );

  const CaseEvaluation evaluation = evaluateCase( benchCase, trace );
  const MetricResult *verifier = evaluation.metric( "verifier_pass_rate" );
  REQUIRE( verifier != nullptr );
  // Red: resolveDottedPath returned a non-null pointer to Json null, so the
  // missing required content counted as delivered and this value was 1.0.
  CHECK( verifier->value.asDouble() == 0.0 );
}

TEST_CASE( "agentbench evaluator: duplicate successful calls still count once each [F-S-agentbench-01-06]",
           "[agent][swarm_w4_13][agentbench_evaluator]" )
{
  using namespace sicnu::agentbench;

  AgentCase benchCase;
  benchCase.caseId = "case-w4-13-waste";
  benchCase.allowedTools.push_back( "tool" );
  AgentTrace trace;
  trace.traceId = "trace-w4-13-waste";
  trace.caseId = benchCase.caseId;
  for ( int i = 0; i < 3; ++i )
  {
    TraceStep step;
    step.index = i;
    step.tool = "tool";
    step.input["path"] = "input.tif";
    step.success = true;
    trace.steps.push_back( step );
  }

  const CaseEvaluation evaluation = evaluateCase( benchCase, trace );
  const MetricResult *waste = evaluation.metric( "unnecessary_transformations" );
  REQUIRE( waste != nullptr );
  // Semantic oracle for the linear hash-set implementation: the first call is
  // necessary; the second and third repeats are the two wasted calls.
  CHECK( waste->value.asDouble() == 2.0 );
}

TEST_CASE( "agentbench report: baseName cannot traverse outside outputDir [F-S-agentbench-01-05]",
           "[agent][swarm_w4_13][agentbench_report]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const sicnu::agentbench::CaseEvaluation evaluation;

  const sicnu::agentbench::ReportResult valid = sicnu::agentbench::writeReport(
    evaluation, dir.path().toStdString(), "report" );
  REQUIRE_FALSE( static_cast<bool>( valid.error ) );

  for ( const std::string &baseName : { std::string( "../escape" ), std::string( "nested/report" ), std::string( "/absolute" ) } )
  {
    const sicnu::agentbench::ReportResult result = sicnu::agentbench::writeReport(
      evaluation, dir.path().toStdString(), baseName );
    // Red: directory / (baseName + suffix) accepted these path fragments and
    // opened report files outside the caller-selected flat output directory.
    CHECK( static_cast<bool>( result.error ) );
    CHECK( result.error.code == sicnu::agentbench::error_codes::kReportWriteFailed );
    CHECK( result.jsonPath.empty() );
    CHECK( result.markdownPath.empty() );
  }
}

TEST_CASE( "agentbench trace: filesystem root contains absolute paths [F-S-agentbench-01-04]",
           "[agent][swarm_w4_13][agentbench_trace]" )
{
  // Red: normalizedRoot=="/" reached the generic boundary test, which looked
  // for a second slash at index 1 and rejected every absolute descendant.
  CHECK( sicnu::agentbench::pathInsideRoot( "/tmp/scene.tif", "/" ) );
  CHECK( sicnu::agentbench::pathInsideRoot( "/", "/" ) );
  CHECK_FALSE( sicnu::agentbench::pathInsideRoot( "relative/scene.tif", "/" ) );
}
