// tests/test_workflow_execution_plane.cpp — Workflow Engine v2 minimal closed-loop slice
//
// Verifies:
// - StepDef optional resourceEstimateMb / verificationPolicy parsing (forward compat)
// - WorkflowRuntime::runStep via ExecutionPlane/TaskCenter (async) with commit/verify scaffolding
// - Cancel via ExecutionPlane (Fake slow operator)
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>

#include <atomic>
#include <chrono>
#include <thread>

#include "jobs/job_engine.h"
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_schema.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/execution_plane.h"
#include "processing/framework/task_center.h"
#include "workflow/workflow_definition.h"
#include "workflow/workflow_runtime.h"
#include "workflow/workflow_types.h"
#include "support/bounded_wait.h"

using namespace sicnu::workflow;
using namespace sicnu::operators;
using namespace sicnu::operators::schema;
using namespace sicnu::processing;

namespace {

QCoreApplication *ensureApp()
{
  static QCoreApplication *app = [] {
    int argc = 1;
    static char a0[] = "test_workflow_execution_plane";
    char *argv[] = {a0, nullptr};
    return new QCoreApplication(argc, argv);
  }();
  return app;
}

void wireFallback()
{
  sicnu::jobs::JobEngine::instance().setFallbackExecutor(
    [](const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx) -> Json::Value {
      const auto adapter = AtomicAlgorithmRegistry::instance().findAdapter(req.algorithmId);
      if (!adapter)
        throw std::runtime_error("Unknown algorithm: " + req.algorithmId);
      ProgressCallback prog = [&ctx](int p, const std::string &m) { ctx.reportProgress(p / 100.0, m); };
      return adapter->execute(req.params, prog, [&ctx]() { return ctx.isCancelled(); });
    });
}

// Set by FastAddOperator::run — publication is race-free because both the
// plane path (joins the task before returning) and the sync path (inline)
// establish happens-before with the caller of runStep.
std::thread::id g_fastAddThreadId;
// Fast operator for ExecutionPlane success path
class FastAddOperator : public RSOperator
{
public:
  std::string name() const override { return "test:fast_add_plane"; }
  std::string displayName() const override { return "FastAddPlane"; }
  std::string group() const override { return "test"; }
  std::string description() const override { return "fast add via plane"; }
  Json::Value schema() const override
  {
    Json::Value params(Json::objectValue);
    params["a"] = makeNumberParam("a", "a", 0.0);
    params["b"] = makeNumberParam("b", "b", 0.0);
    Json::Value outputs(Json::objectValue);
    outputs["result"] = makeNumberParam("result", "sum");
    Json::Value root = makeRootSchema(displayName(), description(), params, outputs);
    root["required"] = makeRequired({"a", "b"});
    return root;
  }
  Json::Value run(const Json::Value &params, RSOperatorContext &ctx) override
  {
    (void)ctx;
    if (!params.isMember("a") || !params.isMember("b"))
      throw RSOperatorError(ErrorCode::MissingRequiredParameter, "need a b");
    g_fastAddThreadId = std::this_thread::get_id();
    Json::Value r(Json::objectValue);
    r["result"] = params["a"].asDouble() + params["b"].asDouble();
    return r;
  }
};

// Slow operator that polls cancellation. The entry flag lets the cancel test
// request cancellation from a deterministic mid-run point instead of racing
// admission with a fixed sleep (#1392).
std::atomic<bool> g_planeEntered{false};
class SlowPlaneOperator : public RSOperator
{
public:
  std::string name() const override { return "test:slow_plane"; }
  std::string displayName() const override { return "SlowPlane"; }
  std::string group() const override { return "test"; }
  std::string description() const override { return "slow cancel aware"; }
  Json::Value schema() const override { return Json::Value(Json::objectValue); }
  Json::Value run(const Json::Value &, RSOperatorContext &ctx) override
  {
    g_planeEntered.store(true);
    for (int i = 0; i < 1000000; ++i)
    {
      ctx.throwIfCancelled();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    Json::Value r(Json::objectValue);
    r["result"] = "finished";
    return r;
  }
};

// Operator that counts executions and always fails (#614 regression):
// runStep must NOT re-run it synchronously after the plane task failed.
std::atomic<int> g_failCount{0};
class CountingFailOperator : public RSOperator
{
public:
  std::string name() const override { return "test:fail_count_plane"; }
  std::string displayName() const override { return "CountFailPlane"; }
  std::string group() const override { return "test"; }
  std::string description() const override { return "count executions, always fail"; }
  Json::Value schema() const override { return Json::Value(Json::objectValue); }
  Json::Value run(const Json::Value &, RSOperatorContext &) override
  {
    g_failCount.fetch_add(1);
    throw RSOperatorError(ErrorCode::ComputationError, "counting boom");
  }
};

void ensureOps()
{
  ensureApp();
  auto &reg = RSOperatorRegistry::instance();
  if (!reg.hasOperator("test:fast_add_plane"))
    reg.registerOperator("test:fast_add_plane", [](){ return std::make_unique<FastAddOperator>(); });
  if (!reg.hasOperator("test:slow_plane"))
    reg.registerOperator("test:slow_plane", [](){ return std::make_unique<SlowPlaneOperator>(); });
  if (!reg.hasOperator("test:fail_count_plane"))
    reg.registerOperator("test:fail_count_plane", [](){ return std::make_unique<CountingFailOperator>(); });
  // Refresh Atomic registry so ExecutionPlane can find them via JobEngine fallback
  AtomicAlgorithmRegistry::instance().reset();
  // Ensure fallback is wired (like production)
  wireFallback();
}

} // namespace

TEST_CASE("StepDef optional resourceEstimateMb and verificationPolicy parsing", "[workflow][execution_plane]")
{
  ensureOps();
  Json::Value defJson(Json::objectValue);
  defJson["id"] = "wf:test";
  defJson["title"] = "Test";
  Json::Value steps(Json::arrayValue);
  Json::Value s(Json::objectValue);
  s["id"] = "step1";
  s["title"] = "Step1";
  s["kind"] = static_cast<int>(StepKind::Operator);
  s["operatorId"] = "test:fast_add_plane";
  s["resourceEstimateMb"] = 123;
  s["verificationPolicy"] = "raster";
  Json::Value params(Json::objectValue);
  params["a"] = 1;
  params["b"] = 2;
  s["params"] = params;
  steps.append(s);
  // step without optional fields
  Json::Value s2(Json::objectValue);
  s2["id"] = "step2";
  s2["title"] = "Step2";
  s2["kind"] = static_cast<int>(StepKind::Operator);
  s2["operatorId"] = "test:fast_add_plane";
  steps.append(s2);
  defJson["steps"] = steps;

  WorkflowDefinition def;
  std::string err;
  REQUIRE(workflowDefinitionFromJson(defJson, def, err));
  REQUIRE(def.steps.size() == 2);
  REQUIRE(def.steps[0].resourceEstimateMb == 123);
  REQUIRE(def.steps[0].verificationPolicy == "raster");
  REQUIRE(def.steps[1].resourceEstimateMb == 0);
  REQUIRE(def.steps[1].verificationPolicy.empty());

  // Round-trip ToJson preserves optional fields
  Json::Value out = workflowDefinitionToJson(def);
  REQUIRE(out["steps"][0].isMember("resourceEstimateMb"));
  REQUIRE(out["steps"][0]["resourceEstimateMb"].asUInt() == 123);
  REQUIRE(out["steps"][0]["verificationPolicy"].asString() == "raster");
  REQUIRE_FALSE(out["steps"][1].isMember("resourceEstimateMb"));
  REQUIRE_FALSE(out["steps"][1].isMember("verificationPolicy"));

  // Forward compat: missing fields default to 0/empty
  Json::Value defJson2(Json::objectValue);
  defJson2["id"] = "wf:compat";
  Json::Value steps2(Json::arrayValue);
  Json::Value s3(Json::objectValue);
  s3["id"] = "s1";
  s3["operatorId"] = "test:fast_add_plane";
  steps2.append(s3);
  defJson2["steps"] = steps2;
  WorkflowDefinition def2;
  REQUIRE(workflowDefinitionFromJson(defJson2, def2, err));
  REQUIRE(def2.steps[0].resourceEstimateMb == 0);
  REQUIRE(def2.steps[0].verificationPolicy.empty());
}

TEST_CASE("WorkflowRuntime via ExecutionPlane submits and completes", "[workflow][execution_plane]")
{
  ensureOps();
  WorkflowRuntime rt(false);
  // Ensure fallback wired after any reset in ensureOps
  wireFallback();

  WorkflowDefinition d;
  d.id = "wf:plane_success";
  d.title = "PlaneSuccess";
  d.host = HostKind::TaskPanel;
  StepDef step;
  step.id = "run";
  step.title = "Run";
  step.kind = StepKind::Operator;
  step.operatorId = "test:fast_add_plane";
  step.resourceEstimateMb = 16; // explicit tiled-like estimate
  step.verificationPolicy = "skip"; // no file output, skip verifier
  d.steps = {step};
  rt.registerDefinition(d);
  const std::string sid = rt.open("wf:plane_success");
  REQUIRE_FALSE(sid.empty());

  Json::Value p;
  p["a"] = 2;
  p["b"] = 3;
  rt.setParams(sid, "run", p);

  // runStep should go via ExecutionPlane by default
  REQUIRE(rt.useExecutionPlane());
  Json::Value result = rt.runStep(sid, "run");
  REQUIRE(result.isMember("result"));
  REQUIRE(result["result"].asDouble() == 5.0);

  auto snap = rt.state(sid);
  REQUIRE(snap.completedStepIds.size() == 1);
  REQUIRE(snap.artifacts.count("result") == 1);
  // Artifact should be the stringified result. The old assertion accepted
  // any string CONTAINING "5" ("15", "0.5000", "garbage5") — a wrong value
  // serialized anywhere near a 5 stayed green. Parse the artifact back and
  // compare numerically instead: exact about the contract (the stringified
  // result), robust to jsoncpp's formatting of a whole-valued double.
  Json::Value artifactParsed;
  {
    Json::Reader artifactReader;
    REQUIRE(artifactReader.parse(snap.artifacts.at("result"), artifactParsed));
  }
  REQUIRE(artifactParsed.isNumeric());
  REQUIRE(artifactParsed.asDouble() == 5.0);
}

TEST_CASE("WorkflowRuntime via ExecutionPlane is cancellable (Fake slow operator)", "[workflow][execution_plane][cancel]")
{
  ensureOps();
  wireFallback();
  WorkflowRuntime rt(false);
  rt.setUseExecutionPlane(true);

  WorkflowDefinition d;
  d.id = "wf:plane_cancel";
  d.title = "PlaneCancel";
  d.host = HostKind::TaskPanel;
  StepDef step;
  step.id = "slow";
  step.title = "Slow";
  step.kind = StepKind::Operator;
  step.operatorId = "test:slow_plane";
  step.resourceEstimateMb = 8;
  step.verificationPolicy = "skip";
  d.steps = {step};
  rt.registerDefinition(d);
  const std::string sid = rt.open("wf:plane_cancel");
  REQUIRE_FALSE(sid.empty());

  std::string runError;
  bool threw = false;
  g_planeEntered.store(false);

  std::thread runner([&]() {
    try {
      rt.runStep(sid, "slow");
    } catch (const std::exception &e) {
      threw = true;
      runError = e.what();
    }
  });

  // Wait for the operator to enter its run loop, then cancel mid-run: no
  // admission race, no fixed sleep (#1392).
  REQUIRE(sicnu_test::waitUntil([&] { return g_planeEntered.load(); }, 5000,
                                [] { return "SlowPlaneOperator never entered its run loop"; }));
  rt.requestCancel(sid);
  runner.join();

  REQUIRE(threw);
  // Should contain cancel hint (TaskCenter/Operator cancelled)
  bool hasCancel = runError.find("cancel") != std::string::npos
                   || runError.find("Cancel") != std::string::npos
                   || runError.find("canceled") != std::string::npos;
  INFO("runError=" << runError);
  REQUIRE(hasCancel);

  // Session should not be marked completed after cancel
  auto snap = rt.state(sid);
  REQUIRE(snap.completedStepIds.empty());

  // Fallback path still works when plane disabled
  WorkflowRuntime rt2(false);
  rt2.setUseExecutionPlane(false);
  rt2.registerDefinition(d);
  const std::string sid2 = rt2.open("wf:plane_cancel");
  REQUIRE_FALSE(sid2.empty());
  std::string err2;
  bool threw2 = false;
  g_planeEntered.store(false);
  std::thread r2([&]() {
    try { rt2.runStep(sid2, "slow"); } catch (const std::exception &e) { threw2 = true; err2 = e.what(); }
  });
  // Same deterministic mid-run cancel for the synchronous fallback path: wait
  // until the operator is inside its loop before requesting cancellation.
  REQUIRE(sicnu_test::waitUntil([&] { return g_planeEntered.load(); }, 5000,
                                [] { return "SlowPlaneOperator (fallback) never entered its run loop"; }));
  rt2.requestCancel(sid2);
  r2.join();
  REQUIRE(threw2);
  REQUIRE((err2.find("cancel") != std::string::npos || err2.find("Cancel") != std::string::npos));
}

TEST_CASE("WorkflowRuntime fallback to sync when ExecutionPlane disabled", "[workflow][execution_plane][fallback]")
{
  ensureOps();
  WorkflowRuntime rt(false);
  rt.setUseExecutionPlane(false);
  WorkflowDefinition d;
  d.id = "wf:fallback";
  d.title = "Fallback";
  d.host = HostKind::TaskPanel;
  StepDef step;
  step.id = "run";
  step.title = "Run";
  step.kind = StepKind::Operator;
  step.operatorId = "test:fast_add_plane";
  d.steps = {step};
  rt.registerDefinition(d);
  const std::string sid = rt.open("wf:fallback");
  REQUIRE_FALSE(sid.empty());
  Json::Value p;
  p["a"] = 10;
  p["b"] = 20;
  rt.setParams(sid, "run", p);
  Json::Value r = rt.runStep(sid, "run");
  REQUIRE(r["result"].asDouble() == 30.0);
  // The numeric result cannot distinguish the two execution paths — a plane
  // dispatch computes the same sum. The contract of a DISABLED plane is the
  // synchronous inline path (WorkflowRuntime::runStepSync), which executes
  // the operator on the calling thread; a dispatched plane task would run it
  // on a JobEngine worker thread.
  REQUIRE(g_fastAddThreadId == std::this_thread::get_id());
}

TEST_CASE("Plane task failure never falls back to sync re-execution (#614)", "[workflow][execution_plane][fallback]")
{
  ensureOps();
  wireFallback();
  WorkflowRuntime rt(false);
  rt.setUseExecutionPlane(true);

  WorkflowDefinition d;
  d.id = "wf:plane_fail_no_fallback";
  d.title = "PlaneFailNoFallback";
  d.host = HostKind::TaskPanel;
  StepDef step;
  step.id = "boom";
  step.title = "Boom";
  step.kind = StepKind::Operator;
  step.operatorId = "test:fail_count_plane";
  step.resourceEstimateMb = 8;
  step.verificationPolicy = "skip";
  d.steps = {step};
  rt.registerDefinition(d);
  const std::string sid = rt.open("wf:plane_fail_no_fallback");
  REQUIRE_FALSE(sid.empty());

  g_failCount.store(0);
  bool threw = false;
  std::string msg;
  try {
    rt.runStep(sid, "boom");
  } catch (const std::exception &e) {
    threw = true;
    msg = e.what();
  }
  REQUIRE(threw);
  REQUIRE(msg.find("counting boom") != std::string::npos);
  // Exactly one execution: the dispatched plane task. The old code erased
  // the active-task evidence via ClearGuard before the fallback decision and
  // re-ran the operator synchronously (count == 2).
  REQUIRE(g_failCount.load() == 1);
}

TEST_CASE("workflowDefinitionFromJson rejects out-of-range enums (#614)", "[workflow][definition]")
{
  ensureOps();
  // Each out-of-range enum is pinned by its own document: with both invalid
  // in one document and an OR assertion, whichever field production validates
  // first short-circuits the other — the second gate was never executed.
  {
    Json::Value defJson(Json::objectValue);
    defJson["id"] = "wf:bad_enum_host";
    defJson["host"] = 99;
    Json::Value steps(Json::arrayValue);
    Json::Value s(Json::objectValue);
    s["id"] = "s1";
    s["operatorId"] = "test:fast_add_plane";
    steps.append(s);
    defJson["steps"] = steps;
    WorkflowDefinition def;
    std::string err;
    REQUIRE_FALSE(workflowDefinitionFromJson(defJson, def, err));
    REQUIRE(err.find("host") != std::string::npos);
  }
  {
    Json::Value defJson(Json::objectValue);
    defJson["id"] = "wf:bad_enum_kind";
    Json::Value steps(Json::arrayValue);
    Json::Value s(Json::objectValue);
    s["id"] = "s1";
    s["operatorId"] = "test:fast_add_plane";
    s["kind"] = 42;
    steps.append(s);
    defJson["steps"] = steps;
    WorkflowDefinition def;
    std::string err;
    REQUIRE_FALSE(workflowDefinitionFromJson(defJson, def, err));
    REQUIRE(err.find("kind") != std::string::npos);
  }
}

TEST_CASE("workflowDefinitionFromJson survives wrong-typed meta.ui (issue #1038)",
          "[workflow][definition]")
{
  // "meta":{"ui":{"x":"oops"}} and non-bool portAddToMap used to throw
  // Json::LogicError out of the checkpoint recovery sweep (isMember asserts
  // on non-objects, asDouble()/asBool() throw on wrong-typed leaves).
  Json::Value defJson(Json::objectValue);
  defJson["id"] = "wf:hostile_meta";
  Json::Value steps(Json::arrayValue);
  Json::Value s(Json::objectValue);
  s["id"] = "s1";
  s["operatorId"] = "test:fast_add_plane";
  Json::Value meta(Json::objectValue);
  Json::Value ui(Json::objectValue);
  ui["x"] = "oops";                 // string, not a number
  ui["y"] = Json::Value(Json::arrayValue);
  Json::Value portAddToMap(Json::objectValue);
  portAddToMap["out"] = Json::Value(Json::arrayValue); // not a bool
  ui["portAddToMap"] = portAddToMap;
  meta["ui"] = ui;
  s["meta"] = meta;
  steps.append(s);
  defJson["steps"] = steps;

  WorkflowDefinition def;
  std::string err;
  bool parsed = false;
  REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(defJson, def, err));
  REQUIRE(parsed);
  REQUIRE(def.steps.size() == 1);

  // Scalar meta (isMember on a non-object used to assert) and scalar ui.
  Json::Value scalarMeta(Json::objectValue);
  scalarMeta["id"] = "wf:scalar_meta";
  Json::Value s2(Json::objectValue);
  s2["id"] = "s2";
  s2["operatorId"] = "test:fast_add_plane";
  s2["meta"] = Json::Value(7);
  steps.clear();
  steps.append(s2);
  scalarMeta["steps"] = steps;
  WorkflowDefinition def2;
  REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(scalarMeta, def2, err));
  REQUIRE(parsed);
}

TEST_CASE("workflowDefinitionFromJson refuses wrong-typed gates/inputs (fail-closed)",
          "[workflow][definition]")
{
  // gates/inputs elements were probed with isMember() without an isObject()
  // guard: a non-object element threw Json::LogicError — a poison checkpoint
  // could abort the recovery sweep on every launch — and wrong-typed-but-
  // present fields (inputs:[{"fromStepId":5}]) were silently dropped, losing
  // the declared dependency. Same fail-closed rule as "steps: non-object
  // step entry": return false + an error naming the field and the step id.
  auto makeDoc = [] {
    Json::Value defJson(Json::objectValue);
    defJson["id"] = "wf:gate_input_types";
    Json::Value steps(Json::arrayValue);
    Json::Value s(Json::objectValue);
    s["id"] = "s1";
    s["operatorId"] = "test:fast_add_plane";
    steps.append(s);
    defJson["steps"] = steps;
    return defJson;
  };
  auto arrOf = [](const Json::Value &v) {
    Json::Value a(Json::arrayValue);
    a.append(v);
    return a;
  };
  auto inputConn = [](std::initializer_list<std::pair<const char *, Json::Value>> kv) {
    Json::Value o(Json::objectValue);
    for (const auto &p : kv)
      o[p.first] = p.second;
    return o;
  };

  const struct {
    const char *field;
    Json::Value value;
    const char *errNeedle;
  } badCases[] = {
    {"gates", arrOf(Json::Value(1)), "gates"},
    {"gates", arrOf(Json::Value("x")), "gates"},
    {"gates", arrOf(Json::Value(Json::nullValue)), "gates"},
    {"gates", Json::Value("x"), "gates"},
    {"gates", arrOf(inputConn({{"require", Json::Value(5)}})), "require"},
    {"gates", arrOf(inputConn({{"hint", Json::Value(true)}})), "hint"},
    {"inputs", arrOf(Json::Value("stepA")), "inputs"},
    {"inputs", Json::Value("stepA"), "inputs"},
    {"inputs", arrOf(inputConn({{"fromStepId", Json::Value(5)}})), "fromStepId"},
    {"inputs", arrOf(inputConn({{"fromStepId", Json::Value("a")},
                                {"toPort", Json::Value(7)}})), "toPort"},
  };
  for (const auto &c : badCases)
  {
    CAPTURE(c.field, c.errNeedle);
    Json::Value doc = makeDoc();
    doc["steps"][0][c.field] = c.value;
    WorkflowDefinition def;
    std::string err;
    bool parsed = true;
    REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(doc, def, err));
    INFO("input: " << doc.toStyledString());
    REQUIRE_FALSE(parsed);
    REQUIRE(err.find(c.errNeedle) != std::string::npos);
    REQUIRE(err.find("s1") != std::string::npos);
  }

  // Positive controls — absent, null and well-formed fields keep parsing.
  {
    Json::Value doc = makeDoc(); // gates/inputs absent entirely
    WorkflowDefinition def;
    std::string err;
    bool parsed = false;
    REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(doc, def, err));
    REQUIRE(parsed);
    REQUIRE(def.steps.size() == 1);
  }
  {
    Json::Value doc = makeDoc();
    doc["steps"][0]["gates"] = Json::Value(Json::nullValue);
    doc["steps"][0]["inputs"] = Json::Value(Json::nullValue);
    WorkflowDefinition def;
    std::string err;
    bool parsed = false;
    REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(doc, def, err));
    REQUIRE(parsed);
  }
  {
    Json::Value doc = makeDoc();
    doc["steps"][0]["gates"] = Json::Value(Json::arrayValue);
    doc["steps"][0]["inputs"] = Json::Value(Json::arrayValue);
    WorkflowDefinition def;
    std::string err;
    REQUIRE_NOTHROW(workflowDefinitionFromJson(doc, def, err));
  }
  {
    Json::Value doc = makeDoc();
    Json::Value inputs(Json::arrayValue);
    // Full connection AND a bare object with no fromStepId.
    inputs.append(inputConn({{"fromStepId", Json::Value("a")},
                             {"fromPort", Json::Value("o")},
                             {"toPort", Json::Value("i")}}));
    inputs.append(inputConn({{"toPort", Json::Value("i")}}));
    doc["steps"][0]["inputs"] = inputs;
    WorkflowDefinition def;
    std::string err;
    bool parsed = false;
    REQUIRE_NOTHROW(parsed = workflowDefinitionFromJson(doc, def, err));
    REQUIRE(parsed);
    REQUIRE(def.steps.size() == 1);
    REQUIRE(def.steps[0].inputs.size() == 2);
    REQUIRE(def.steps[0].inputs[0].fromStepId == "a");
    REQUIRE(def.steps[0].inputs[0].fromPort == "o");
    REQUIRE(def.steps[0].inputs[0].toPort == "i");
  }
}
