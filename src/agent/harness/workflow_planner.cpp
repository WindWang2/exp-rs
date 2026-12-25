// src/agent/harness/workflow_planner.cpp
#include "workflow_planner.h"

#include "capability_graph.h"
#include "capability_knowledge.h"
#include "context_ledger.h"
#include "entity_resolver.h"
#include "provenance_projection.h"
#include "recipe_catalog.h"
#include "workflow_facts.h"
#include "platform/jsonio.h"
#include "../spatial_tools/spatial_tool.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace sicnu::agent::harness {

using namespace sicnu::agent::spatial_tools;

namespace {

Json::Value objectSchema( Json::Value properties, Json::Value required )
{
  Json::Value schema( Json::objectValue );
  schema["type"] = "object";
  schema["properties"] = std::move( properties );
  if ( required.isArray() && !required.empty() )
    schema["required"] = std::move( required );
  return schema;
}

SpatialToolPtr findTool( const std::string &name )
{
  return SpatialToolRegistry::instance().find( name ).value_or( nullptr );
}

/// Compiler & grounding 11.0: grounds a temporal collection descriptor (the
/// JSON sidecar temporal:create_collection writes) into a collection
/// understanding — the descriptors are documents, not GDAL datasets, so
/// spatial:understand cannot answer them. Anti-hallucination holds: the ref
/// must resolve through the ONE resolver and the file must parse as a
/// bounded descriptor; anything else is no synthesis (false).
bool collectionUnderstandingForRef( const std::string &ref, Json::Value &understanding )
{
  HarnessError resolveError;
  const std::optional<ResolvedDataset> resolved =
    resolveDatasetRef( QString::fromStdString( ref ), &resolveError );
  if ( !resolved )
    return false;
  const QFileInfo info( resolved->path );
  if ( !info.exists() || info.suffix().compare( QLatin1String( "json" ),
                                                Qt::CaseInsensitive ) != 0 )
    return false;
  QFile file( resolved->path );
  if ( !file.open( QIODevice::ReadOnly ) )
    return false;
  const QByteArray bytes = file.read( 256 * 1024 );
  file.close();
  Json::Value doc;
  // #2270: legacy jsoncpp reader recurses without a depth bound. A 256 KiB
  // file of only '[' stack-overflows the process.
  const char *data = bytes.constData();
  const std::string_view view( data ? data : "", data ? static_cast<size_t>( bytes.size() ) : 0 );
  if ( !sicnu::jsonio::parseBounded( view, doc, nullptr ) )
    return false;
  const Json::Value dates = wfacts::temporalDatesFromCollectionDescriptor( doc );
  if ( dates.isNull() )
    return false;
  understanding = Json::Value( Json::objectValue );
  understanding["source_kind"] = "collection";
  understanding["path"] = resolved->path.toStdString();
  understanding["dates"] = dates;
  if ( doc.isMember( "name" ) && doc["name"].isString() )
    understanding["display_name"] = doc["name"];
  Json::Value status( Json::objectValue );
  status["source_kind"] = "observed";
  status["path"] = "observed";
  status["dates"] = "observed";
  understanding["fact_status"] = status;
  return true;
}

} // namespace

Json::Value PlannerStageReport::toJson() const
{
  Json::Value doc( Json::objectValue );
  doc["stage"] = stage;
  doc["status"] = status;
  if ( !summary.empty() )
    doc["summary"] = summary;
  if ( details.isObject() && !details.empty() )
    doc["details"] = details;
  return doc;
}

Json::Value CompiledWorkflow::stagesJson() const
{
  Json::Value list( Json::arrayValue );
  for ( const PlannerStageReport &stage : stages )
    list.append( stage.toJson() );
  return list;
}

namespace {

PlannerStageReport stageReport( const std::string &stage, const std::string &status,
                                const std::string &summary, Json::Value details = Json::Value() )
{
  PlannerStageReport report;
  report.stage = stage;
  report.status = status;
  report.summary = summary;
  report.details = details.isObject() ? details : Json::Value( Json::objectValue );
  return report;
}

/// The understanding document's concrete path (grounding output).
std::string pathOfFacts( const Json::Value &facts )
{
  if ( !facts.isObject() )
    return {};
  return sicnu::jsonio::stringOr( facts, "path" );
}

// asInt64() throws when a numeric value does not fit in int64.
// isInt64() is the only safe guard. An in-range fraction is not isInt64();
// it truncates toward zero. INT64_MAX is not exactly representable as a
// double (it rounds to 2^63), so the upper bound is exclusive.
bool fitsTruncatedInt64( const Json::Value &value, long long &out )
{
  if ( value.isInt64() )
  {
    out = value.asInt64();
    return true;
  }
  if ( !value.isNumeric() )
    return false;
  const double number = value.asDouble();
  if ( !std::isfinite( number )
       || number < static_cast<double>( std::numeric_limits<long long>::min() )
       || number >= static_cast<double>( std::numeric_limits<long long>::max() ) )
    return false;
  out = static_cast<long long>( number );
  return true;
}

/// Converts plan step wiring into IR node edges. Plan edges:
/// [{step, port, to_port}].
bool planStepToIrNode( const Json::Value &step, IrNode &node, HarnessError &error )
{
  // #2315: plan documents are caller-influenced — wrong-typed fields
  // degrade to empty and fail typed below instead of throwing LogicError.
  node.id = sicnu::jsonio::stringOr( step, "id" );
  node.operatorId = sicnu::jsonio::stringOr( step, "operator_id" );
  if ( node.operatorId.empty() )
    node.operatorId = sicnu::jsonio::stringOr( step, "operatorId" );
  if ( node.id.empty() || node.operatorId.empty() )
  {
    error = HarnessError::make( error_codes::kInvalidPlan,
                                "Plan step is missing id or operator_id" );
    return false;
  }
  node.params = step.isMember( "params" ) && step["params"].isObject()
                  ? step["params"]
                  : Json::Value( Json::objectValue );
  if ( step.isMember( "inputs" ) && step["inputs"].isArray() )
  {
    for ( const Json::Value &edge : step["inputs"] )
    {
      IrNodeInput parsed;
      parsed.node = sicnu::jsonio::stringOr( edge, "step" );
      parsed.output = sicnu::jsonio::stringOr( edge, "port", "output" );
      parsed.as = sicnu::jsonio::stringOr( edge, "to_port", "input" );
      if ( parsed.node.empty() )
      {
        error = HarnessError::make( error_codes::kInvalidPlan,
                                    "Plan step wiring is missing the upstream step id" );
        return false;
      }
      node.inputs.push_back( parsed );
    }
  }
  node.verification = sicnu::jsonio::stringOr( step, "verification" );
  if ( step.isMember( "resource_estimate_mb" ) && step["resource_estimate_mb"].isNumeric() )
    fitsTruncatedInt64( step["resource_estimate_mb"], node.resourceEstimateMb );
  node.semanticOutput = sicnu::jsonio::stringOr( step, "role" ); // plan roles project to semantics
  node.source = "agent";
  return true;
}

} // namespace

bool planToWorkflowIr( const Json::Value &planDoc, WorkflowIr &ir, HarnessError &error )
{
  AgentPlan plan;
  if ( !readAgentPlan( planDoc, plan, error ) )
    return false;

  ir = WorkflowIr{};
  ir.raw = planDoc;
  ir.goal = plan.goal;
  ir.intent = plan.intent;
  ir.irId = sicnu::jsonio::stringOr( planDoc, "plan_id" );

  for ( const Json::Value &input : plan.inputs )
  {
    if ( !input.isObject() )
      continue;
    IrInputSlot slot;
    slot.name = sicnu::jsonio::stringOr( input, "name" );
    slot.reference = sicnu::jsonio::stringOr( input, "ref" );
    if ( slot.name.empty() || slot.reference.empty() )
    {
      error = HarnessError::make( error_codes::kInvalidPlan,
                                  "Plan inputs need name and ref to compile to an IR" );
      return false;
    }
    ir.inputs.push_back( std::move( slot ) );
  }

  for ( const Json::Value &step : plan.steps )
  {
    IrNode node;
    if ( !planStepToIrNode( step, node, error ) )
      return false;
    ir.nodes.push_back( std::move( node ) );
  }

  for ( const Json::Value &output : plan.outputs )
  {
    if ( !output.isObject() )
      continue;
    IrOutputDecl decl;
    decl.name = sicnu::jsonio::stringOr( output, "name" );
    decl.node = sicnu::jsonio::stringOr( output, "from_step" );
    decl.port = sicnu::jsonio::stringOr( output, "port", "output" );
    decl.kind = sicnu::jsonio::stringOr( output, "kind" );
    if ( decl.name.empty() || decl.node.empty() )
      continue;
    ir.outputs.push_back( std::move( decl ) );
  }

  normalizeWorkflowIr( ir );
  if ( ir.irId.empty() )
    ir.irId = deriveIrId( ir );
  return true;
}

Json::Value agentPlanToDocument( const AgentPlan &plan )
{
  Json::Value doc( Json::objectValue );
  doc["kind"] = "execution_plan";
  doc["schema_version"] = kAgentPlanSchemaVersion;
  doc["plan_id"] = plan.planId.empty() ? "plan-agent" : plan.planId;
  doc["goal"] = plan.goal;
  doc["intent"] = plan.intent;
  doc["inputs"] = plan.inputs;
  doc["steps"] = plan.steps;
  doc["outputs"] = plan.outputs;
  doc["verification"] = plan.verification;
  if ( plan.mapOutput.isObject() || plan.mapOutput.isNull() )
    doc["map_output"] = plan.mapOutput;
  if ( plan.pins.isObject() && !plan.pins.empty() )
    doc["pins"] = plan.pins;
  if ( !plan.cleanup.empty() )
    doc["cleanup"] = plan.cleanup;
  // Compiler provenance survives round-trips: execute_plan reads it from the
  // raw document to bind it into the run context.
  if ( plan.raw.isObject() && plan.raw.isMember( "workflow_ir" ) )
    doc["workflow_ir"] = plan.raw["workflow_ir"];
  if ( plan.raw.isObject() && plan.raw.isMember( "compiler" ) )
    doc["compiler"] = plan.raw["compiler"];
  return doc;
}

bool lowerIrToAgentPlan( const WorkflowIr &ir, const Json::Value &resolvedSlotPaths,
                         AgentPlan &plan, HarnessError &error )
{
  const std::vector<AgentPlanIssue> structural = validateIrStructure( ir );
  if ( !structural.empty() )
  {
    Json::Value details( Json::objectValue );
    Json::Value codes( Json::arrayValue );
    for ( const AgentPlanIssue &issue : structural )
      codes.append( issue.error.code );
    details["issues"] = codes;
    error = HarnessError::make( error_codes::kInvalidPlan,
                                "IR failed structural validation before lowering", details );
    return false;
  }

  // R4 residual (#1395, agent-harness-r4 review #17): lowering emits exactly
  // one plan step per IR node and the resulting plan is handed straight to
  // compilePlanToWorkflowJson — it is never re-read through readAgentPlan, so
  // the plan step bound that guards every wire document (kMaxPlanSteps) never
  // applied here. Enforce it on this path too: a runaway IR cannot lower into
  // an unbounded plan on any route (the IR document reader has its own
  // kMaxNodes bound; a recipe plan arrives through readAgentPlan's 4096-step
  // bound, so this changes nothing that was legal before).
  if ( static_cast<int>( ir.nodes.size() ) > kMaxPlanSteps )
  {
    Json::Value details( Json::objectValue );
    details["nodes"] = static_cast<Json::Int>( ir.nodes.size() );
    details["bound"] = kMaxPlanSteps;
    error = HarnessError::make( error_codes::kInvalidPlan,
                                "Plan exceeds the step bound", details );
    return false;
  }

  const std::string outputDir = sicnu::jsonio::stringOr( ir.expectations, "output_dir" );

  plan = AgentPlan{};
  plan.planId = ir.irId;
  plan.goal = ir.goal;
  plan.intent = ir.intent;

  for ( const IrInputSlot &slot : ir.inputs )
  {
    Json::Value entry( Json::objectValue );
    entry["name"] = slot.name;
    entry["ref"] = slot.reference;
    plan.inputs.append( entry );
  }

  bool anyVerification = false;
  for ( const IrNode &node : ir.nodes )
  {
    Json::Value step( Json::objectValue );
    step["id"] = node.id;
    step["operator_id"] = node.operatorId;
    step["params"] = node.params;
    if ( node.params.isObject() && !node.params.isMember( "output" ) && !outputDir.empty() )
      step["params"]["output"] = derivedOutputPath( ir, node, outputDir );
    Json::Value edges( Json::arrayValue );
    for ( const IrNodeInput &edge : node.inputs )
    {
      Json::Value wire( Json::objectValue );
      if ( !edge.node.empty() )
      {
        wire["step"] = edge.node;
        wire["port"] = edge.output;
        wire["to_port"] = edge.as;
        edges.append( wire );
      }
      else
      {
        // Slot wiring needs the grounded path — that is the execution-time
        // binding; an ungrounded slot cannot be lowered.
        Json::Value resolved;
        if ( resolvedSlotPaths.isObject() && resolvedSlotPaths.isMember( edge.input ) )
          resolved = resolvedSlotPaths[edge.input];
        if ( !resolved.isString() || resolved.asString().empty() )
        {
          Json::Value details( Json::objectValue );
          details["slot"] = edge.input;
          details["node"] = node.id;
          error = HarnessError::make(
            error_codes::kInvalidPlan,
            "Cannot lower: input slot '" + edge.input + "' has no grounded path", details );
          return false;
        }
        step["params"][ edge.as ] = resolved.asString();
      }
    }
    if ( !edges.empty() )
      step["inputs"] = edges;
    if ( !node.verification.empty() )
    {
      step["verification"] = node.verification;
      anyVerification = anyVerification || node.verification != "skip";
    }
    plan.steps.append( step );
  }

  for ( const IrOutputDecl &output : ir.outputs )
  {
    Json::Value entry( Json::objectValue );
    entry["name"] = output.name;
    entry["from_step"] = output.node;
    entry["port"] = output.port;
    if ( !output.kind.empty() )
      entry["kind"] = output.kind;
    plan.outputs.append( entry );
  }

  Json::Value verification( Json::objectValue );
  verification["enabled"] = anyVerification;
  plan.verification = verification;

  return true;
}

CompiledWorkflow compileWorkflow( const CompileWorkflowRequest &request, HarnessError &error )
{
  CompiledWorkflow result;
  if ( !request.irDoc.isObject() && request.recipeId.empty() )
  {
    error = HarnessError::makeWithAction(
      error_codes::kInvalidParameter,
      "compileWorkflow needs an 'ir' document or a 'recipe_id'",
      "harness:compile_workflow", Json::Value() );
    return result;
  }

  // Stage: parse (IR document or recipe instantiation -> IR).
  WorkflowIr ir;
  if ( request.irDoc.isObject() )
  {
    if ( !readWorkflowIr( request.irDoc, ir, error ) )
      return result;
    result.stages.push_back( stageReport( "parse", "ok", "Read agent-authored WorkflowIR",
                                          workflowIrToJson( ir ) ) );
  }
  else
  {
    HarnessError recipeError;
    const Json::Value planDoc =
      RecipeCatalog::instance().instantiateRecipe( request.recipeId, request.recipeBindings,
                                                   recipeError );
    if ( planDoc.isNull() )
    {
      result.stages.push_back(
        stageReport( "parse", "fail", recipeError.summary, recipeError.details ) );
      error = recipeError;
      return result;
    }
    if ( !planToWorkflowIr( planDoc, ir, recipeError ) )
    {
      result.stages.push_back(
        stageReport( "parse", "fail", recipeError.summary, recipeError.details ) );
      error = recipeError;
      return result;
    }
    Json::Value details( Json::objectValue );
    details["recipe_id"] = request.recipeId;
    result.stages.push_back( stageReport( "parse", "ok",
                                          "Instantiated recipe and converted its plan to IR",
                                          details ) );
  }
  if ( !request.goal.empty() )
    ir.goal = request.goal;
  if ( !request.intent.empty() )
    ir.intent = request.intent;
  // A derived ir_id is content-addressed: exactly "wir-" + 32 lowercase hex
  // chars (sha25616). The bare prefix check used to silently re-derive an
  // EXPLICIT ir_id that merely started with "wir-" — an identity loss. Only
  // re-derive when the id has the derived shape (an explicit id is an
  // identity and stays).
  const auto hasDerivedShape = []( const std::string &id ) {
    if ( id.size() != 4 + 32 || id.rfind( "wir-", 0 ) != 0 )
      return false;
    for ( size_t i = 4; i < id.size(); ++i )
    {
      const char c = id[i];
      if ( !( c >= '0' && c <= '9' ) && !( c >= 'a' && c <= 'f' ) )
        return false;
    }
    return true;
  };
  if ( hasDerivedShape( ir.irId ) )
    ir.irId = deriveIrId( ir );
  if ( ir.irId.empty() )
    ir.irId = deriveIrId( ir );

  // Stage: ground (slot facts from the deterministic seam).
  IrAnalysisInput analysisInput;
  Json::Value resolvedSlotPaths( Json::objectValue );
  Json::Value missingSlots( Json::arrayValue );
  for ( const IrInputSlot &slot : ir.inputs )
  {
    const Json::Value facts =
      request.inputFacts.isObject() && request.inputFacts.isMember( slot.name )
        ? request.inputFacts[ slot.name ]
        : Json::Value();
    if ( facts.isObject() && !facts.empty() )
    {
      analysisInput.inputFacts[ slot.name ] = facts;
      const std::string path = pathOfFacts( facts );
      if ( !path.empty() )
        resolvedSlotPaths[ slot.name ] = path;
    }
    else
    {
      missingSlots.append( slot.name );
    }
  }
  analysisInput.modelContracts = request.modelContracts;
  if ( missingSlots.empty() )
  {
    result.stages.push_back( stageReport( "ground", "ok", "All input slots have facts" ) );
  }
  else
  {
    Json::Value details( Json::objectValue );
    details["missing_slots"] = missingSlots;
    result.stages.push_back( stageReport(
      "ground", "skipped", "Unresolved slots — checks degrade to warnings", details ) );
  }

  // Stage: candidates (deterministic alternative ranking).
  {
    Json::Value primaryFacts = Json::Value();
    if ( !ir.inputs.empty() )
    {
      const auto facts = analysisInput.inputFacts.find( ir.inputs.front().name );
      if ( facts != analysisInput.inputFacts.end() )
        primaryFacts = facts->second;
    }
    Json::Value alternatives( Json::arrayValue );
    if ( !ir.intent.empty() )
    {
      const Json::Value candidates = capabilityCandidates( ir.intent, primaryFacts );
      const int cap = 5;
      int index = 0;
      for ( const Json::Value &candidate : candidates.get( "candidates", Json::Value() ) )
      {
        if ( index++ >= cap )
          break;
        alternatives.append( candidate );
      }
    }
    result.alternatives = alternatives;
    if ( !ir.intent.empty() )
      result.missingFacts = missingFactsForIntent( ir.intent, primaryFacts );
    Json::Value details( Json::objectValue );
    details["alternatives"] = static_cast<Json::Int>( alternatives.size() );
    result.stages.push_back( stageReport( "candidates", "ok",
                                          "Deterministic candidate methods ranked", details ) );
  }

  // Stage: analysis (of the un-repaired IR — the honest first verdict).
  {
    const IrAnalysis first = analyzeWorkflowIr( ir, analysisInput );
    Json::Value details( Json::objectValue );
    details["verdict"] = first.verdict;
    details["errors"] = static_cast<Json::Int>( first.errors().size() );
    details["warnings"] = static_cast<Json::Int>( first.warnings().size() );
    result.stages.push_back( stageReport( "analysis", "ok", "Static analysis over typed facts",
                                          details ) );
  }

  // Stage: repair.
  if ( request.applyRepairs )
  {
    const IrCompileFixResult fixed = analyzeRepairAnalyze( ir, analysisInput );
    result.ir = fixed.ir;
    result.analysis = fixed.analysis;
    result.repairs = fixed.repairs;
    result.refusals = fixed.refusals;
    Json::Value details( Json::objectValue );
    details["inserted"] = static_cast<Json::Int>( fixed.repairs.size() );
    details["decisions"] = static_cast<Json::Int>( fixed.refusals.size() );
    details["reanalyzed_verdict"] = fixed.analysis.verdict;
    result.stages.push_back( stageReport( "repair", "ok",
                                          "Rule-table repairs applied; science-changing rules "
                                          "became decisions",
                                          details ) );
  }
  else
  {
    result.ir = ir;
    result.analysis = analyzeWorkflowIr( result.ir, analysisInput );
    result.stages.push_back( stageReport( "repair", "skipped", "apply_repairs=false" ) );
  }

  // Limitations: union of serving capability entries, bounded, deduped.
  {
    Json::Value limitations( Json::arrayValue );
    std::set<std::string> seen;
    for ( const IrNode &node : result.ir.nodes )
    {
      const Json::Value entry =
        CapabilityKnowledge::instance().entryForOperator( node.operatorId, node.params );
      if ( !entry.isMember( "limitations" ) || !entry["limitations"].isArray() )
        continue;
      for ( const Json::Value &limitation : entry["limitations"] )
      {
        if ( !limitation.isString() )
          continue;
        if ( limitation.isString() && seen.insert( limitation.asString() ).second &&
             limitations.size() < 8 )
          limitations.append( limitation.asString() );
      }
    }
    result.limitations = limitations;
  }

  // Execution gate: a compile whose authoritative verdict is not ok hands
  // over NO executable engine JSON — the plan document remains for audit
  // (review A-6).
  result.executionBlocked = result.analysis.verdict != "ok";

  // Stage: lower (IR -> AgentPlan v2 -> engine JSON).
  {
    AgentPlan plan;
    HarnessError lowerError;
    if ( lowerIrToAgentPlan( result.ir, resolvedSlotPaths, plan, lowerError ) )
    {
      HarnessError compileError;
      const std::string workflowJson = compilePlanToWorkflowJson( plan, compileError );
      if ( workflowJson.empty() )
      {
        result.planError = compileError;
        result.stages.push_back(
          stageReport( "lower", "fail", compileError.summary, compileError.details ) );
      }
      else
      {
        // Compiler provenance rides in the plan's raw document; execute_plan
        // binds it into the run context (ContextLedger) verbatim.
        Json::Value provenance( Json::objectValue );
        provenance["ir_id"] = result.ir.irId;
        provenance["ir_fingerprint"] = workflowIrFingerprint( result.ir );
        provenance["schema_version"] = result.ir.schemaVersion;
        Json::Value repairList( Json::arrayValue );
        for ( const IrRepairRecord &record : result.repairs )
          repairList.append( record.toJson() );
        provenance["repairs"] = repairList;
        Json::Value refusalList( Json::arrayValue );
        for ( const IrRefusal &refusal : result.refusals )
          refusalList.append( refusal.toJson() );
        provenance["refusals"] = refusalList;
        Json::Value raw( Json::objectValue );
        raw["workflow_ir"] = provenance;
        // Compiler & grounding 11.0: the projection must survive document
        // round-trips (agentPlanToDocument re-emits it and
        // compilePlanToWorkflowJson re-attaches it to the engine JSON),
        // otherwise a plan re-compiled from its wire document loses
        // metadata.compiler and the two engine JSONs diverge. The block is
        // stored AFTER the attach below so it carries the stable digest the
        // engine JSON carries — raw and wire stay byte-identical.
        plan.raw = raw;

        // Compiler & grounding 11.0: the canonical compiler projection
        // rides the engine JSON's metadata (engine parsers ignore unknown
        // root keys) — facts, checks, repairs and refusals in one auditable
        // block with a stable digest.
        Json::Value workflowDoc;
        // Compiler output is larger than a collection descriptor, still untrusted
        // once it has been round-tripped through a document (#2270).
        if ( sicnu::jsonio::parseBounded( workflowJson, workflowDoc, nullptr, 128, 8 * 1024 * 1024 ) )
        {
          Json::Value block = projection::compilerProjection(
            result.ir, result.analysis, result.repairs, result.refusals );
          // Bind the projection to the exact lowered plan content (#1359):
          // a later re-compile of a mutated document detects the mismatch by
          // fingerprint comparison instead of trusting the carried block.
          // Stamped before the attach so the digest covers the binding.
          block["plan_fingerprint"] = planFingerprint( plan );
          Json::StreamWriterBuilder compact;
          compact["indentation"] = "";
          result.workflowJson =
            Json::writeString( compact, projection::attachToWorkflowJson( workflowDoc, block ) );
          // Re-parse the attached engine JSON so plan.raw["compiler"] is the
          // digest-stamped block the wire actually carries.
          Json::Value attached;
          if ( sicnu::jsonio::parseBounded( result.workflowJson, attached, nullptr, 128, 8 * 1024 * 1024 ) &&
               attached["metadata"].isObject() &&
               attached["metadata"].isMember( projection::kCompilerMetadataKey ) )
            plan.raw[projection::kCompilerMetadataKey] =
              attached["metadata"][projection::kCompilerMetadataKey];
        }
        else
          result.workflowJson = workflowJson;

        result.plan = plan;
        result.stages.push_back(
          stageReport( "lower", "ok", "IR lowered to AgentPlan v2 and engine JSON" ) );
      }
    }
    else
    {
      result.planError = lowerError;
      result.stages.push_back(
        stageReport( "lower", "fail", lowerError.summary, lowerError.details ) );
    }
  }

  return result;
}

namespace {

/// Converts the ledger's bounded model-contract list into the {id: contract}
/// map the analysis consumes.
Json::Value ledgerModelContracts()
{
  Json::Value map( Json::objectValue );
  for ( const Json::Value &entry : ContextLedger::instance().modelContracts() )
  {
    if ( !entry.isObject() || !entry.isMember( "model_id" ) )
      continue;
    if ( entry["model_id"].isString() )
      map[ entry["model_id"].asString() ] = entry.get( "contract", Json::Value() );
  }
  return map;
}

class CompileWorkflowTool final : public SpatialTool
{
  public:
    std::string name() const override { return "harness:compile_workflow"; }
    std::string displayName() const override { return "Workflow Compiler"; }
    std::string description() const override
    {
      return "Scientific workflow compiler: validates a typed WorkflowIR "
             "(or instantiates a recipe into one) through grounding, static "
             "analysis, deterministic repair and lowering — BEFORE anything "
             "executes. Returns the compiled engine JSON, typed issues, "
             "auto-inserted repairs with evidence, science-changing decisions, "
             "candidate alternatives with why/why-not, missing facts and "
             "limitations. Read-only: it never executes the workflow.";
    }
    std::vector<std::string> tags() const override
    {
      return { "harness", "compiler", "workflow", "static-analysis", "repair" };
    }

    Json::Value inputSchema() const override
    {
      Json::Value props( Json::objectValue );
      Json::Value ir( Json::objectValue );
      ir["type"] = "object";
      ir["description"] = "Typed WorkflowIR document {kind: workflow_ir, "
                          "schema_version: 1.0, nodes: [...]}. Mutually "
                          "exclusive with recipe_id.";
      props["ir"] = ir;
      Json::Value recipeId( Json::objectValue );
      recipeId["type"] = "string";
      recipeId["description"] = "Instantiate this recipe into an IR before "
                                "compiling (e.g. harness.optical_ndvi).";
      props["recipe_id"] = recipeId;
      Json::Value bindings( Json::objectValue );
      bindings["type"] = "object";
      bindings["description"] = "Recipe bindings: {slots, params, output_dir, "
                                "outputs, preset}.";
      props["recipe_bindings"] = bindings;
      Json::Value facts( Json::objectValue );
      facts["type"] = "object";
      facts["description"] = "Optional precomputed facts: {slot: "
                             "dataset_understanding}. Slots without facts are "
                             "grounded live via spatial:understand.";
      props["input_facts"] = facts;
      Json::Value apply( Json::objectValue );
      apply["type"] = "boolean";
      apply["description"] = "Apply shape-preserving repairs (default true); "
                             "science-changing repairs always become decisions.";
      props["apply_repairs"] = apply;
      Json::Value required( Json::arrayValue );
      return objectSchema( std::move( props ), std::move( required ) );
    }

    Json::Value outputSchema() const override
    {
      Json::Value props( Json::objectValue );
      props["verdict"] = Json::Value( Json::stringValue );
      props["ir"] = Json::Value( Json::objectValue );
      props["analysis"] = Json::Value( Json::objectValue );
      props["plan"] = Json::Value( Json::objectValue );
      props["workflow_json"] = Json::Value( Json::stringValue );
      props["stages"] = Json::Value( Json::arrayValue );
      return objectSchema( std::move( props ), Json::Value() );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
      if ( !input.isObject() )
        return SpatialToolResult::failure( "missing input object",
                                           error_codes::kInvalidParameter, "validation" );
      CompileWorkflowRequest request;
      request.irDoc = input.get( "ir", Json::Value() );
      // #2315: wrong-typed scalars degrade to absent -> typed refusal below.
      request.recipeId = sicnu::jsonio::stringOr( input, "recipe_id" );
      request.recipeBindings = input.get( "recipe_bindings", Json::Value( Json::objectValue ) );
      request.inputFacts = input.get( "input_facts", Json::Value( Json::objectValue ) );
      request.applyRepairs = sicnu::jsonio::boolOr( input, "apply_repairs", true );

      // Fail fast when the caller provided neither IR nor recipe.
      if ( !request.irDoc.isObject() && request.recipeId.empty() )
        return SpatialToolResult::failure(
          "Provide an 'ir' WorkflowIR document or a 'recipe_id'",
          error_codes::kInvalidParameter, "validation" );

      // Live grounding for slots the caller did not precompute: read the IR
      // (or the recipe's plan) first to learn the slot list.
      Json::Value slotsDoc( Json::arrayValue );
      if ( request.irDoc.isObject() )
      {
        WorkflowIr parsed;
        HarnessError parseError;
        if ( readWorkflowIr( request.irDoc, parsed, parseError ) )
        {
          for ( const IrInputSlot &slot : parsed.inputs )
          {
            Json::Value entry( Json::objectValue );
            entry["name"] = slot.name;
            entry["ref"] = slot.reference;
            slotsDoc.append( entry );
          }
        }
      }
      else
      {
        // F-S-agent-harness-08-01: the recipe branch used to copy only slot
        // names, so the grounding loop below skipped every entry (no "ref")
        // and recipe compiles never saw live facts. Pair each declared slot
        // with its caller binding from recipe_bindings.slots.
        const Json::Value slotBindings =
          request.recipeBindings.get( "slots", Json::Value( Json::objectValue ) );
        const Json::Value recipes = RecipeCatalog::instance().listRecipes();
        for ( const Json::Value &recipe : recipes )
        {
          if ( recipe.isObject() && sicnu::jsonio::stringOr( recipe, "recipe_id" ) == request.recipeId &&
               recipe.isMember( "slots" ) && recipe["slots"].isArray() )
          {
            for ( const Json::Value &slot : recipe["slots"] )
            {
              const std::string name = slot.isString()
                                           ? slot.asString()
                                           : sicnu::jsonio::stringOr( slot, "name" );
              if ( name.empty() )
                continue;
              Json::Value entry( Json::objectValue );
              entry["name"] = name;
              if ( slotBindings.isMember( name ) && slotBindings[ name ].isString()
                   && !slotBindings[ name ].asString().empty() )
                entry["ref"] = slotBindings[ name ];
              slotsDoc.append( entry );
            }
            break;
          }
        }
      }
      if ( request.irDoc.isObject() || !slotsDoc.empty() )
      {
        for ( const Json::Value &slot : slotsDoc )
        {
          if ( !slot.isObject() || !slot.isMember( "name" ) || !slot.isMember( "ref" ) )
            continue;
          const std::string name = slot["name"].asString();
          if ( request.inputFacts.isMember( name ) )
            continue;
          SpatialToolPtr understand = findTool( "spatial:understand" );
          if ( !understand )
            continue;
          Json::Value understandInput( Json::objectValue );
          understandInput["asset"] = slot["ref"];
          const SpatialToolResult result = understand->execute( understandInput );
          if ( result.success && result.output.isMember( "dataset_understanding" ) )
            request.inputFacts[ name ] = result.output["dataset_understanding"];
          else
          {
            // Compiler & grounding 11.0: a temporal collection descriptor is
            // a JSON document, not a GDAL dataset — ground its dates as
            // collection facts instead of failing the slot.
            Json::Value collectionFacts;
            if ( collectionUnderstandingForRef( slot["ref"].asString(), collectionFacts ) )
              request.inputFacts[ name ] = collectionFacts;
          }
        }
      }

      request.modelContracts = ledgerModelContracts();

      HarnessError error;
      const CompiledWorkflow compiled = compileWorkflow( request, error );
      if ( !error.code.empty() )
        return SpatialToolResult::failure( error.summary, error.code, "validation" );

      Json::Value out( Json::objectValue );
      out["verdict"] = compiled.verdict();
      out["stages"] = compiled.stagesJson();
      out["ir"] = workflowIrToJson( compiled.ir );
      out["analysis"] = compiled.analysis.toJson();
      Json::Value repairList( Json::arrayValue );
      for ( const IrRepairRecord &record : compiled.repairs )
        repairList.append( record.toJson() );
      out["repairs"] = repairList;
      Json::Value refusalList( Json::arrayValue );
      for ( const IrRefusal &refusal : compiled.refusals )
        refusalList.append( refusal.toJson() );
      out["decisions"] = refusalList;
      out["alternatives"] = compiled.alternatives;
      out["missing_facts"] = compiled.missingFacts;
      out["limitations"] = compiled.limitations;
      if ( compiled.executionBlocked )
      {
        // Blocked/fixable-with-errors science: the engine JSON is withheld —
        // the plan document stays for audit only.
        out["workflow_json"] = "";
        out["execution_blocked"] = true;
        out["plan_document"] = compiled.workflowJson.empty()
                                 ? Json::Value()
                                 : agentPlanToDocument( compiled.plan );
      }
      else if ( compiled.workflowJson.empty() )
      {
        out["plan"] = Json::Value();
        out["workflow_json"] = "";
        out["lower_error"] = compiled.planError.toJson();
      }
      else
      {
        out["plan"] = planSummary( compiled.plan );
        out["plan_document"] = agentPlanToDocument( compiled.plan );
        out["workflow_json"] = compiled.workflowJson;
      }
      out["next"] =
        compiled.executionBlocked
          ? "resolve the analysis issues (repairs/decisions below), then re-compile"
          : ( compiled.workflowJson.empty()
                ? "resolve the lower error, then re-compile"
                : "harness:execute_plan {plan} — the lowered AgentPlan v2" );
      return SpatialToolResult::ok( std::move( out ) );
    }
};

} // namespace

void registerWorkflowPlannerTools()
{
  SpatialToolRegistry::instance().registerTool( std::make_shared<CompileWorkflowTool>() );
}

} // namespace sicnu::agent::harness
