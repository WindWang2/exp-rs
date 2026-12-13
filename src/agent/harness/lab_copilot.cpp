// src/agent/harness/lab_copilot.cpp
#include "lab_copilot.h"

#include "agent/autonomy/autonomy_audit.h"
#include "agent/autonomy/autonomy_capability.h"
#include "agent/autonomy/autonomy_classification.h"
#include "agent/autonomy/autonomy_decision.h"
#include "agent/autonomy/autonomy_holder.h"
#include "agent/autonomy/autonomy_level.h"
#include "agent/autonomy/autonomy_policy.h"
#include "agent/autonomy/autonomy_projection.h"
#include "harness_actions.h"
#include "harness_error.h"
#include "lab_diagnostics.h"
#include "lab_glossary.h"
#include "lab_intent.h"
#include "lab_spec.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace sicnu::agent::harness {

namespace {

// asInt() throws outside int. In-range fractions still truncate toward zero.
bool jsonIntIfFits( const Json::Value &value, int &out )
{
  if ( value.isInt() )
  {
    out = value.asInt();
    return true;
  }
  if ( !value.isNumeric() )
    return false;
  const double number = value.asDouble();
  if ( !std::isfinite( number ) ||
       number < static_cast<double>( std::numeric_limits<int>::min() ) ||
       number > static_cast<double>( std::numeric_limits<int>::max() ) )
    return false;
  out = static_cast<int>( number );
  return true;
}

std::string jsonStringOrEmpty( const Json::Value &value )
{
  return value.isString() ? value.asString() : std::string();
}

constexpr const char *kRefusalReasonZh =
  "教学辅导模式不会替你完成实验或给出成绩：我可以帮你诊断结果为什么异常、提示下一步、讲解概念。";
constexpr const char *kRefusalAlternativeZh =
  "告诉我你卡在哪一步、看到了什么现象，我来帮你分析原因和下一步。";

Json::Value objectWithSuggestedActions()
{
  Json::Value v( Json::objectValue );
  v["suggested_actions"] = Json::Value( Json::arrayValue );
  return v;
}

/// Resolves one suggested action under the teaching gate and appends it.
/// This is the ONLY way an action enters a lab answer, so a student answer
/// cannot carry an artifact surface even if a producer misclassifies.
void appendGatedAction( Json::Value &doc, const std::string &key, Json::Value arguments,
                        const std::string &role )
{
  TeachingContext context;
  context.intentDomain = "lab";
  context.role = role;
  doc["suggested_actions"].append(
    resolvedSuggestedActionForRole( key, std::move( arguments ), context ) );
}

//
// RS14-12: the autonomy gate for the teaching surface.
//
// The L0..L5 ladder is decided BEFORE any assistance is produced: the intent
// is classified onto the capability ladder, the effective policy is resolved
// (course < labspec < teacher < session — one merge rule, in the autonomy
// module), and the decision is audited. A malformed policy block never
// grants anything: a parse failure simply does not contribute a layer.
//
using namespace sicnu::agent::autonomy;

/// Resolves the autonomy policy for one lab request. The labspec layer reads
/// the lab document's optional "autonomy" block; the session layer is the
/// host-injected session state (the tool schema omits it, exactly like
/// `role`, so a composing model is never invited to claim authority).
///
/// The session layer is privileged — it can raise a level — so it is honored
/// only together with the host-injected teacher credential, the same gate the
/// teacher surfaces use. A self-injected block without the credential is
/// ignored (fail-safe: the session keeps the course/labspec policy), and
/// restrictions never need the block at all because they live in the course
/// and labspec layers.
AutonomyPolicy labAutonomyPolicy( const Json::Value &input, const std::string &labId )
{
  std::vector<AutonomyPolicyLayer> layers;
  if ( !labId.empty() )
  {
    const Json::Value spec = LabSpecCatalog::instance().lab( labId );
    const Json::Value block = spec.get( "autonomy", Json::Value() );
    if ( block.isObject() )
    {
      const AutonomyPolicyParseResult parsed = parseAutonomyPolicy( block );
      if ( parsed.ok )
        layers.emplace_back( AutonomyPolicyLayer{ policy_sources::kLabspec, parsed.policy } );
    }
  }
  const Json::Value session = input.get( "autonomy", Json::Value() );
  if ( session.isObject() && teacherCredentialValid( input ) )
  {
    const AutonomyPolicyParseResult parsed = parseAutonomyPolicy( session );
    if ( parsed.ok )
      layers.emplace_back( AutonomyPolicyLayer{ policy_sources::kSession, parsed.policy } );
  }
  return AutonomyPolicyHolder::instance().effectivePolicy( layers );
}

/// Classifies the intent onto the capability ladder, decides, and audits.
AutonomyDecision decideLabAssistance( const Json::Value &input, const std::string &role,
                                      const std::string &intent, const std::string &labId )
{
  AutonomyRequest request;
  request.domain = "lab";
  request.role = role;
  request.intent = intent;
  request.capability = classifyAssistanceIntent( intent ).capability;
  const AutonomyPolicy policy = labAutonomyPolicy( input, labId );
  const AutonomyDecision decision = decideAutonomy( policy, request );
  AutonomyAuditLog::instance().record( request, policy, decision );
  return decision;
}

/// Downgrade target → the lab intent that serves it (closed mapping; the
/// engine never downgrades below concept_hint).
std::string labIntentForCapability( const std::string &capability )
{
  if ( capability == assistance_capabilities::kErrorLocalization )
    return kIntentLabTroubleshoot;
  if ( capability == assistance_capabilities::kNextStepRecommendation )
    return kIntentLabHint;
  return kIntentLabConcept;
}

/// Typed refusal envelope carrying the autonomy reason code — a refusal is
/// never retryable, and the student is told what they CAN ask instead.
Json::Value autonomyRefusalEnvelope( const std::string &intent, const std::string &role,
                                     const AutonomyDecision &decision )
{
  const std::string reasonZh = autonomyReasonZh( decision.reasonCode );
  Json::Value details( Json::objectValue );
  details["intent"] = intent;
  details["role"] = role;
  details["capability"] = decision.capability;
  details["effective_level"] = autonomyLevelToString( decision.effectiveLevel );
  details["reason_code"] = decision.reasonCode;
  details["alternative_zh"] = kRefusalAlternativeZh;
  const HarnessError error = HarnessError::make( decision.reasonCode, reasonZh,
                                                 std::move( details ), true,
                                                 Json::Value( Json::arrayValue ) );
  Json::Value envelope = errorEnvelope( error );

  Json::Value refusal( Json::objectValue );
  refusal["refused"] = true;
  refusal["intent"] = intent;
  refusal["role"] = role;
  refusal["reason_code"] = decision.reasonCode;
  refusal["reason_zh"] = reasonZh;
  refusal["alternative_zh"] = kRefusalAlternativeZh;
  envelope["refusal"] = std::move( refusal );
  return envelope;
}

/// The lab context for one request: which lab, which step (0-based), and the
/// anchored step document (null when the student is not anchored).
struct LabAnchor
{
    std::string labId;
    std::string specStatus; ///< "ok" | "unspecified" | "unavailable" | "unknown_lab"
    int stepIndex = -1;     ///< 0-based; -1 unknown
    int outOfRangeStep = 0; ///< explicit current_step beyond the lab's length
    Json::Value step;       ///< stepDoc or null
};

LabAnchor resolveAnchor( const Json::Value &input, const std::string &message )
{
  LabAnchor anchor;
  anchor.labId = input.get( "lab_id", "" ).isString() ? input.get( "lab_id", "" ).asString() : "";
  LabSpecCatalog &catalog = LabSpecCatalog::instance();

  if ( anchor.labId.empty() )
  {
    anchor.specStatus = "unspecified";
    return anchor;
  }
  const Json::Value spec = catalog.lab( anchor.labId );
  if ( catalog.status() != "ok" )
  {
    anchor.specStatus = "unavailable";
    return anchor;
  }
  if ( spec.isNull() )
  {
    anchor.specStatus = "unknown_lab";
    return anchor;
  }
  anchor.specStatus = "ok";

  const int stepCount = static_cast<int>( spec["steps"].size() );
  // Explicit session step (1-based wire form) wins; the message is the fallback.
  int stepNumber = 0;
  if ( input.isMember( "current_step" ) )
    jsonIntIfFits( input["current_step"], stepNumber );
  if ( stepNumber <= 0 )
  {
    const int fromMessage = LabSpecCatalog::stepIndexFromMessage( message, stepCount );
    if ( fromMessage >= 0 )
      anchor.stepIndex = fromMessage;
  }
  else if ( stepNumber <= stepCount )
  {
    anchor.stepIndex = stepNumber - 1;
  }
  else
  {
    anchor.outOfRangeStep = stepNumber; // e.g. 第9步 of a 3-step lab
  }
  if ( anchor.stepIndex >= 0 )
    anchor.step = catalog.stepDoc( anchor.labId, anchor.stepIndex );
  return anchor;
}

void appendAnchorDoc( Json::Value &result, const LabAnchor &anchor )
{
  Json::Value lab( Json::objectValue );
  lab["source"] = anchor.specStatus;
  if ( !anchor.labId.empty() )
    lab["id"] = anchor.labId;
  if ( anchor.outOfRangeStep > 0 )
    lab["step_out_of_range"] = anchor.outOfRangeStep;
  if ( !anchor.step.isNull() )
    lab["step"] = anchor.step;
  result["lab"] = std::move( lab );
}

/// Strips the interrogative frame from a concept question, leaving the term.
std::string conceptTermFromMessage( const std::string &message )
{
  static const char *const kPrefixes[] = {
    "请问一下", "请问什么是", "请问", "帮我解释一下", "帮我解释下", "帮我解释",
    "请解释一下", "请解释", "解释一下", "解释下", "介绍一下", "什么是",
    "什么叫", "是什么意思", "什么意思",
  };
  std::string term = message;
  // Leading whitespace/punctuation would hide the interrogative frame.
  static const char *const kLeadingJunk[] = { " ", "\t", "，", "？", "！", "。", "、", "," };
  bool changed = true;
  while ( changed )
  {
    changed = false;
    for ( const char *junk : kLeadingJunk )
    {
      const std::string j( junk );
      if ( term.compare( 0, j.size(), j ) == 0 )
      {
        term.erase( 0, j.size() );
        changed = true;
      }
    }
    for ( const char *prefix : kPrefixes )
    {
      const std::string p( prefix );
      if ( term.compare( 0, p.size(), p ) == 0 )
      {
        term = term.substr( p.size() );
        changed = true;
        break;
      }
    }
  }
  // Strip trailing question particles/punctuation.
  static const char *const kSuffixes[] = { "是什么意思", "的概念是什么", "什么意思", "的概念",
                                           "的意思", "是什么", "谢谢", "吗", "?", "？",
                                           "。", "，", ",", " " };
  bool trimmed = true;
  while ( trimmed && !term.empty() )
  {
    trimmed = false;
    for ( const char *suffix : kSuffixes )
    {
      const std::string s( suffix );
      if ( term.size() >= s.size() && term.compare( term.size() - s.size(), s.size(), s ) == 0 )
      {
        term.erase( term.size() - s.size() );
        trimmed = true;
      }
    }
  }
  return term;
}

Json::Value buildTroubleshootAnswer( Json::Value &result, const LabObservation &observation,
                                     const std::string &role )
{
  if ( !observation.present )
  {
    // One ask, not a menu: the raster stats are the first thing to collect.
    result["answer_zh"] =
      "要诊断问题，先看实测数据：请在该输出的数据检查面板读取统计值（最小/最大值、"
      "NoData 占比）发给我，我们再判断原因。";
    return result;
  }

  const LabDiagnosis diagnosis = diagnoseLabObservation( observation );
  result["diagnosis"] = diagnosis.toJson();
  if ( !diagnosis.matched )
  {
    result["answer_zh"] =
      "你的观测数据里没有命中已知的错误特征。请把最小/最大值与 NoData 占比发给我，"
      "我们再一起深入分析。";
    return result;
  }

  result["answer_zh"] = "现象：" + diagnosis.symptomZh + " " + diagnosis.causeZh + " 下一步：" +
                        diagnosis.verifyZh + " 先只做这一步验证。";
  if ( !diagnosis.actionKey.empty() )
    appendGatedAction( result, diagnosis.actionKey, Json::Value(), role );

  // Cite the glossary term for the index when the seam knows it.
  if ( !observation.indexName.empty() )
  {
    const Json::Value entry = LabGlossary::instance().term( observation.indexName );
    if ( !entry.isNull() )
    {
      result["glossary_terms"] = Json::Value( Json::arrayValue );
      result["glossary_terms"].append( jsonStringOrEmpty( entry["zh"] ) );
    }
  }
  return result;
}

Json::Value buildHintAnswer( Json::Value &result, const std::string &role,
                             const LabAnchor &anchor )
{
  if ( anchor.specStatus != "ok" || anchor.step.isNull() )
  {
    if ( anchor.specStatus == "unavailable" )
      result["answer_zh"] =
        "实验步骤数据（data/labs）当前不可用，我无法定位你所在的步骤。请直接描述你卡住的操作和现象，"
        "我来帮你分析。";
    else if ( anchor.specStatus == "unknown_lab" )
      result["answer_zh"] = "我找不到这个实验的步骤定义，请确认实验编号。";
    else if ( anchor.outOfRangeStep > 0 )
      result["answer_zh"] = "这个实验没有第 " + std::to_string( anchor.outOfRangeStep ) +
                            " 步。告诉我你想做哪一步（或你在哪一步卡住了），我给你针对这一步的提示。";
    else
      result["answer_zh"] = "告诉我你正在做哪个实验、第几步，我给你针对这一步的提示（不是答案）。";
    return result;
  }

  const std::string title = jsonStringOrEmpty( anchor.step.get( "title_zh", Json::Value() ) );
  const std::string description =
    jsonStringOrEmpty( anchor.step.get( "description_zh", Json::Value() ) );
  std::string note = anchor.step.isMember( "teaching_note" )
                       ? jsonStringOrEmpty( anchor.step["teaching_note"] )
                       : std::string();
  if ( note.empty() && anchor.step.isMember( "completion_hint" ) )
    note = jsonStringOrEmpty( anchor.step["completion_hint"] );

  const int stepNumber = anchor.step.get( "number", 0 ).isInt()
                           ? anchor.step.get( "number", 0 ).asInt()
                           : 0;
  std::string answer = "你正在做第 " + std::to_string( stepNumber ) +
                       " 步「" + title + "」。";
  if ( !description.empty() )
    answer += "这一步要做的是：" + description;
  if ( anchor.step.isMember( "operator_id" ) &&
       anchor.step["operator_id"].isString() )
  {
    const std::string operatorId = anchor.step["operator_id"].asString();
    answer += " 用到的算子是 " + operatorId;
    const Json::Value &paramNames = anchor.step["param_names"];
    if ( paramNames.isArray() && !paramNames.empty() )
    {
      answer += "，参数只需要填：";
      for ( const Json::Value &name : paramNames )
        answer += jsonStringOrEmpty( name ) + "、";
      answer.erase( answer.size() - 3 ); // drop the trailing 、
      answer += "。具体取值建议你自己从数据检查面板读出来。";
    }
    else
    {
      answer += "，本步无需填参数。";
    }
    Json::Value args( Json::objectValue );
    args["query"] = operatorId;
    appendGatedAction( result, "set_operator", std::move( args ), role );
  }
  if ( !note.empty() )
    answer += " 提示：" + note;
  result["answer_zh"] = std::move( answer );
  return result;
}

Json::Value buildConceptAnswer( Json::Value &result, const std::string &message )
{
  const std::string termText = conceptTermFromMessage( message );
  const LabGlossary &glossary = LabGlossary::instance();
  if ( termText.empty() )
  {
    result["answer_zh"] = "请告诉我要解释的术语（例如：什么是大气校正）。";
    return result;
  }
  if ( glossary.status() != "ok" )
  {
    result["answer_zh"] = "术语库（data/terms/rs_glossary.json）当前不可用，无法给出权威定义。"
                          "请先查看帮助面板中的对应主题。";
    Json::Value glossaryDoc( Json::objectValue );
    glossaryDoc["source"] = "unavailable";
    result["glossary"] = std::move( glossaryDoc );
    return result;
  }
  const Json::Value entry = glossary.term( termText );
  if ( entry.isNull() )
  {
    result["answer_zh"] =
      "术语库中没有收录「" + termText + "」。请确认术语写法，或查看帮助面板的搜索。";
    return result;
  }
  const std::string zh = jsonStringOrEmpty( entry.get( "zh", Json::Value() ) );
  result["answer_zh"] = "「" + zh + "」（" +
                        jsonStringOrEmpty( entry.get( "en", Json::Value() ) ) + "）：" +
                        jsonStringOrEmpty( entry.get( "definition_zh", Json::Value() ) );
  result["glossary_terms"] = Json::Value( Json::arrayValue );
  result["glossary_terms"].append( zh );
  if ( entry.isMember( "related" ) && entry["related"].isArray() )
    result["related_terms"] = entry["related"];
  return result;
}

} // namespace

bool labRoleMayUseTeacherSurfaces( const std::string &role )
{
  const std::string normalized = normalizeLabRole( role );
  return normalized == "teacher" || normalized == "admin";
}

namespace {

/// Constant-time-ish comparison (no early exit on content mismatch).
bool constantTimeEquals( const std::string &a, const std::string &b )
{
  if ( a.size() != b.size() )
    return false;
  unsigned char diff = 0;
  for ( size_t i = 0; i < a.size(); ++i )
    diff |= static_cast<unsigned char>( a[ i ] ) ^ static_cast<unsigned char>( b[ i ] );
  return diff == 0;
}

} // namespace

/// The teacher surface is credential-gated, not claim-gated: the host (UI
/// session server) configures SICNU_LAB_TEACHER_TOKEN and injects the token
/// ONLY into authenticated teacher sessions — a value a model composing tool
/// arguments cannot know. Unset/empty token disables the teacher surface
/// entirely (fail-closed): every caller is treated as a student.
/// The same gate guards the privileged autonomy session layer (RS14-12), so
/// a self-injected policy block can never escalate a session.
bool teacherCredentialValid( const Json::Value &input )
{
  const char *expected = std::getenv( "SICNU_LAB_TEACHER_TOKEN" );
  if ( !expected || *expected == '\0' )
    return false;
  const Json::Value provided = input.get( "teacher_token", "" );
  if ( !provided.isString() || provided.asString().empty() )
    return false;
  return constantTimeEquals( provided.asString(), std::string( expected ) );
}

Json::Value teachingRefusalEnvelope( const std::string &intent, const std::string &role )
{
  Json::Value details( Json::objectValue );
  details["intent"] = intent;
  details["role"] = role;
  details["alternative_zh"] = kRefusalAlternativeZh;
  // recoverable: the student can always re-ask as a hint/diagnosis request;
  // retry_class stays "none" — retrying the SAME request never succeeds.
  const HarnessError error = HarnessError::make( error_codes::kTeachingRefusal, kRefusalReasonZh,
                                                 std::move( details ), true,
                                                 Json::Value( Json::arrayValue ) );
  Json::Value envelope = errorEnvelope( error );

  Json::Value refusal( Json::objectValue );
  refusal["refused"] = true;
  refusal["intent"] = intent;
  refusal["role"] = role;
  refusal["reason_zh"] = kRefusalReasonZh;
  refusal["alternative_zh"] = kRefusalAlternativeZh;
  envelope["refusal"] = std::move( refusal );
  return envelope;
}

Json::Value labAsk( const Json::Value &input )
{
  // Role is session state. The message body is never consulted for authority.
  // Harden-by-construction (not schema-omission): a model-stuffed
  // role:"teacher" without the host-injected credential is stripped to
  // student. Teacher/admin claims require the same credential gate as
  // lab_reference.
  // R1-agent-P2-12: both fields come from model-composed tool arguments;
  // gate their type so a non-string value reads as absent instead of
  // throwing Json::LogicError past the tool boundary.
  const Json::Value roleValue = input.get( "role", Json::Value() );
  std::string role =
    normalizeLabRole( roleValue.isString() ? roleValue.asString() : std::string() );
  if ( labRoleMayUseTeacherSurfaces( role ) && !teacherCredentialValid( input ) )
    role = "student";

  const Json::Value messageValue = input.get( "message", Json::Value() );
  const std::string message =
    messageValue.isString() ? messageValue.asString() : std::string();

  const LabIntentClassification classification = classifyLabIntent( message );
  std::string intent = classification.intent;

  // A bypass routed at the executor is execute-shaped, regardless of prose —
  // and regardless of the field's JSON type (a non-string value is still a
  // routing attempt).
  const Json::Value &routed = input["routed_tool"];
  const bool routedExecution = input.isMember( "routed_tool" ) && !routed.isNull() &&
                               ( !routed.isString() || !routed.asString().empty() );
  if ( routedExecution )
    intent = kIntentLabExecute;

  // Teacher surfaces: grading and do-it-for-me execution. Students are
  // refused at the contract level — this branch IS the teaching constraint
  // applied to whole-request intents (the action-level twin lives in
  // harness_actions). Credential-stripped forged teacher claims land here.
  if ( ( intent == kIntentLabExecute || intent == kIntentLabGradeRequest ) && isStudentRole( role ) )
    return teachingRefusalEnvelope( intent, role );

  const LabAnchor anchor = resolveAnchor( input, message );
  const LabObservation observation = parseLabObservation( input.get( "observation", Json::Value() ) );

  // RS14-12: the autonomy gate — before any assistance is produced. A deny
  // is a typed refusal; a downgrade routes the answer to the capability the
  // effective level DOES unlock (the student still gets help, just not the
  // next step itself).
  const AutonomyDecision autonomy = decideLabAssistance( input, role, intent, anchor.labId );
  if ( autonomy.kind == AutonomyDecisionKind::Deny )
    return autonomyRefusalEnvelope( intent, role, autonomy );
  const std::string effectiveIntent =
      autonomy.kind == AutonomyDecisionKind::Downgrade
          ? labIntentForCapability( autonomy.downgradeTo )
          : intent;

  Json::Value result = objectWithSuggestedActions();
  result["intent"] = effectiveIntent;
  result["role"] = role;
  result["autonomy"] = autonomyDecisionDoc( autonomy );
  Json::Value signals( Json::arrayValue );
  for ( const std::string &signal : classification.matchedSignals )
    signals.append( signal );
  result["classification_signals"] = std::move( signals );
  appendAnchorDoc( result, anchor );

  if ( effectiveIntent == kIntentLabTroubleshoot )
    buildTroubleshootAnswer( result, observation, role );
  else if ( effectiveIntent == kIntentLabHint )
    buildHintAnswer( result, role, anchor );
  else if ( effectiveIntent == kIntentLabConcept )
    buildConceptAnswer( result, message );
  else // teacher requesting execution/grading in chat: point at the teacher surface.
    result["answer_zh"] = "请通过 harness:lab_reference 获取参考方案或成绩引用。";

  Json::Value envelope;
  envelope["success"] = true;
  envelope["result"] = std::move( result );
  return envelope;
}

Json::Value labReference( const Json::Value &input )
{
  // R1-agent-P2-12: role is model-supplied; a non-string value reads as
  // absent (student) instead of throwing out of the tool.
  const Json::Value roleValue = input.get( "role", Json::Value() );
  const std::string role =
    normalizeLabRole( roleValue.isString() ? roleValue.asString() : std::string() );
  const std::string kind = input.get( "kind", "" ).isString() ? input.get( "kind", "" ).asString() : "";
  const std::string labId = input.get( "lab_id", "" ).isString() ? input.get( "lab_id", "" ).asString() : "";
  // Two locks: the session role AND the host-injected credential. Either
  // failing (including "teacher" without a token) is a typed refusal — a
  // bare role claim never opens the reference surface.
  if ( !labRoleMayUseTeacherSurfaces( role ) || !teacherCredentialValid( input ) )
    return teachingRefusalEnvelope( kIntentLabExecute, role );

  Json::Value result = objectWithSuggestedActions();
  result["role"] = role;
  result["kind"] = kind;
  result["lab_id"] = labId;

  if ( kind == "reference_solution" )
  {
    LabSpecCatalog &catalog = LabSpecCatalog::instance();
    const Json::Value spec = catalog.lab( labId );
    if ( catalog.status() != "ok" || spec.isNull() )
    {
      Json::Value reference( Json::objectValue );
      reference["status"] = "unavailable";
      reference["reason_zh"] = "实验步骤数据（data/labs）当前不可用，无法生成参考方案。";
      result["reference"] = std::move( reference );
    }
    else
    {
      // Teachers get the full steps INCLUDING parameter values: this is the
      // reference solution the student must not receive.
      Json::Value reference( Json::objectValue );
      reference["status"] = "ok";
      reference["title_zh"] = spec.get( "title_zh", spec.get( "title", "" ) ).asString();
      reference["objective"] = spec.get( "objective", "" ).asString();
      reference["steps"] = spec["steps"];
      if ( spec.isMember( "thinking_questions" ) )
        reference["thinking_questions"] = spec["thinking_questions"];
      result["reference"] = std::move( reference );
    }
  }
  else if ( kind == "grade_citation" )
  {
    // D4 seam: the teaching grader (LabGradeResult) is not merged on this
    // branch. Degrade with a typed unavailable — never fabricate a score.
    Json::Value grade( Json::objectValue );
    grade["status"] = "unavailable";
    grade["seam"] = "LabGradeResult (D4 zcode/lab-auto-grading)";
    grade["reason_zh"] = "自动评分器尚未接入，无法引用成绩。";
    result["grade"] = std::move( grade );
  }
  else
  {
    const HarnessError error = HarnessError::make(
      error_codes::kInvalidParameter, "kind must be reference_solution or grade_citation" );
    return errorEnvelope( error );
  }

  Json::Value envelope;
  envelope["success"] = true;
  envelope["result"] = std::move( result );
  return envelope;
}

} // namespace sicnu::agent::harness
