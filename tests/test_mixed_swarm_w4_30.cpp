// test_mixed_swarm_w4_30.cpp — regression coverage for the W4-30 mixed
// issue-sweep cluster. Cases name the finding whose contract they pin; the
// file deliberately leaves CMake registration untouched while the sweep is isolated.
#include <catch2/catch_test_macros.hpp>

#include "experiment/bridge/lab_report.h"
#include "experiment/bridge/lab_report_writers.h"
#include "experiment/capsule/capsule_diff.h"
#include "experiment/capsule/capsule_document.h"
#include "experiment/capsule/capsule_portability.h"
#include "experiment/capsule/capsule_readiness.h"
#include "experiment/debugger/equivalence.h"
#include "experiment/debugger/run_snapshot.h"
#include "experiment_studio/studio_export.h"
#include "explain/explanation_builder.h"
#include "explain/explanation_validator.h"
#include "explain/guidance_store.h"
#include "explain/state_vocabulary.h"
#include "faultlab/fault_expectations.h"
#include "faultlab/fault_types.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include <json/json.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace sicnu::experiment;
using namespace sicnu::experiment::capsule;
using namespace sicnu::experiment::debugger;
using namespace sicnu::experiment_studio;
using namespace sicnu::explain;
using namespace sicnu::faultlab;

namespace
{

QJsonObject minimalLabReportDocument()
{
    QJsonObject document;
    document.insert( QStringLiteral( "schema" ), QString::fromUtf8( kLabReportSchemaId ) );
    QJsonObject header;
    header.insert( QStringLiteral( "reportId" ), QStringLiteral( "report-1" ) );
    header.insert( QStringLiteral( "labId" ), QStringLiteral( "lab-1" ) );
    header.insert( QStringLiteral( "labName" ), QStringLiteral( "Lab" ) );
    header.insert( QStringLiteral( "objective" ), QStringLiteral( "objective" ) );
    header.insert( QStringLiteral( "student" ), QStringLiteral( "student" ) );
    header.insert( QStringLiteral( "session" ), QStringLiteral( "session" ) );
    header.insert( QStringLiteral( "generatedAtUtc" ), QStringLiteral( "2026-12-06T00:00:00.000Z" ) );
    header.insert( QStringLiteral( "softwareRevision" ), QStringLiteral( "rev" ) );
    header.insert( QStringLiteral( "gitSha" ), QStringLiteral( "sha" ) );
    document.insert( QStringLiteral( "header" ), header );
    document.insert( QStringLiteral( "runs" ), QJsonArray{} );
    document.insert( QStringLiteral( "steps" ), QJsonArray{} );
    document.insert( QStringLiteral( "statistics" ), QJsonArray{} );
    document.insert( QStringLiteral( "thumbnails" ), QJsonArray{} );
    document.insert( QStringLiteral( "grade" ),
                     QJsonObject{ { QStringLiteral( "status" ), QStringLiteral( "unavailable" ) },
                                  { QStringLiteral( "reason" ), QStringLiteral( "not graded" ) } } );

    QJsonObject lineage;
    lineage.insert( QStringLiteral( "startKind" ), QStringLiteral( "run" ) );
    lineage.insert( QStringLiteral( "startId" ), QStringLiteral( "run-1" ) );
    lineage.insert( QStringLiteral( "existence" ), QStringLiteral( "checked" ) );
    lineage.insert( QStringLiteral( "nodes" ),
                    QJsonArray{ QJsonObject{ { QStringLiteral( "kind" ), QStringLiteral( "dataset" ) },
                                             { QStringLiteral( "id" ), QStringLiteral( "dataset-1" ) },
                                             { QStringLiteral( "depth" ), 1 },
                                             { QStringLiteral( "dangling" ), false } } } );
    lineage.insert( QStringLiteral( "edges" ), QJsonArray{} );
    document.insert( QStringLiteral( "lineage" ), lineage );

    QJsonObject environment;
    environment.insert( QStringLiteral( "fields" ),
                        QJsonObject{ { QStringLiteral( "platform" ), QStringLiteral( "test" ) } } );
    environment.insert( QStringLiteral( "envVariables" ),
                        QJsonObject{ { QStringLiteral( "TZ" ), QStringLiteral( "UTC" ) } } );
    document.insert( QStringLiteral( "environment" ), environment );

    QJsonObject replay;
    replay.insert( QStringLiteral( "level" ), QStringLiteral( "exact" ) );
    replay.insert( QStringLiteral( "blockers" ), QJsonArray{} );
    replay.insert( QStringLiteral( "checks" ), QJsonArray{} );
    replay.insert( QStringLiteral( "notes" ), QJsonArray{ QStringLiteral( "replay note evidence" ) } );
    document.insert( QStringLiteral( "replay" ), replay );
    return document;
}

class CountingKnowledge final : public IOperatorKnowledge
{
  public:
    mutable int lookups = 0;
    OperatorFacts facts;

    CountingKnowledge()
    {
        facts.id = "rs:test";
        facts.displayName = "Test";
        facts.description = "test";
    }

    std::optional<OperatorFacts> findOperator( const std::string & ) const override
    {
        ++lookups;
        return facts;
    }
};

class EmptyGuidance final : public IAuthoredGuidance
{
  public:
    std::optional<StepGuidance> guidanceFor( const std::string &, const std::string & ) const override
    {
        return std::nullopt;
    }
};

Json::Value validFaultScenario()
{
    Json::Value doc( Json::objectValue );
    doc["schema_version"] = kFaultScenarioSchemaId;
    doc["scenario_id"] = "fs_w4_30";
    doc["title"] = "W4-30";
    Json::Value fault( Json::objectValue );
    fault["family"] = "band_role_swap";
    fault["seed"] = 1u;
    doc["fault"] = fault;
    Json::Value fixture( Json::objectValue );
    fixture["fixture_id"] = "two_band_index_pair";
    fixture["seed"] = 1u;
    doc["base_fixture"] = fixture;
    Json::Value expected( Json::objectValue );
    Json::Value observables( Json::arrayValue );
    Json::Value changed( Json::objectValue );
    changed["id"] = "band_roles";
    changed["relation"] = "changed";
    observables.append( changed );
    expected["observables"] = observables;
    Json::Value diagnosis( Json::objectValue );
    diagnosis["signature"] = "all_negative_index";
    expected["diagnosis"] = diagnosis;
    doc["expected"] = expected;
    Json::Value objective( Json::objectValue );
    objective["id"] = "LO-03";
    objective["statement"] = "learn";
    doc["learning_objective"] = objective;
    return doc;
}

} // namespace

TEST_CASE( "lab report renderers carry lineage nodes, replay notes and env vars [F-S-experiment-02-03]",
           "[swarm_w4_30][lab_report]" )
{
    const QJsonObject document = minimalLabReportDocument();
    const auto markdown = labReportMarkdown( document );
    REQUIRE( markdown.has_value() );
    CHECK( markdown->contains( QStringLiteral( "lineage nodes" ) ) );
    CHECK( markdown->contains( QStringLiteral( "dataset:dataset-1" ) ) );
    CHECK( markdown->contains( QStringLiteral( "replay note evidence" ) ) );
    CHECK( markdown->contains( QStringLiteral( "environment variables" ) ) );
    CHECK( markdown->contains( QStringLiteral( "TZ" ) ) );

    const auto html = labReportHtml( document );
    REQUIRE( html.has_value() );
    CHECK( html->contains( QStringLiteral( "lineage nodes" ) ) );
    CHECK( html->contains( QStringLiteral( "dataset:dataset-1" ) ) );
    CHECK( html->contains( QStringLiteral( "replay note evidence" ) ) );
    CHECK( html->contains( QStringLiteral( "environment variables" ) ) );
}

TEST_CASE( "portable refs clean dot segments before workspace matching [F-S-experiment-03-09]",
           "[swarm_w4_30][capsule]" )
{
    CHECK( toPortableRef( QStringLiteral( "/ws/../etc/passwd" ), QStringLiteral( "/ws" ) )
           == QLatin1String( "external:passwd" ) );
    CHECK( toPortableRef( QStringLiteral( "/ws/out/../out/a.tif" ), QStringLiteral( "/ws" ) )
           == QLatin1String( "workspace:out/a.tif" ) );
}

TEST_CASE( "missing capsule software pin is Unknown rather than Mismatched [F-S-experiment-03-04]",
           "[swarm_w4_30][capsule]" )
{
    const CapsuleDocument doc = CapsuleDocument::fromRoot( QJsonObject{} );
    CapsuleReadinessHooks hooks;
    hooks.currentSoftwareRevision = [] { return QStringLiteral( "local-rev" ); };
    const ReplayReadinessReport report = CapsuleReadiness::assess( doc, nullptr, CapsuleHooks{}, hooks );
    bool sawUnknownPin = false;
    for ( const ReplayCheck &check : report.checks )
    {
        if ( check.dependency == QLatin1String( "software_revision" ) )
        {
            sawUnknownPin = check.status == ReplayCheckStatus::Unknown
                            && check.detail.contains( QStringLiteral( "pins no software revision" ) );
        }
    }
    CHECK( sawUnknownPin );
}

TEST_CASE( "parameter tolerance evidence uses deterministic key order [F-S-experiment-03-05]",
           "[swarm_w4_30][debugger]" )
{
    EquivalenceProfile::Rule rule;
    rule.kind = EquivalenceProfile::RuleKind::ParamTolerance;
    rule.ruleId = QStringLiteral( "tol" );
    rule.op = QStringLiteral( "op" );
    rule.keys = { QStringLiteral( "x" ) };
    rule.tolerance = 0.2;
    EquivalenceProfile profile;
    profile.rules.append( rule );
    const QJsonObject left{ { QStringLiteral( "z" ), 1.0 }, { QStringLiteral( "x" ), 1.0 },
                            { QStringLiteral( "a" ), 1.0 } };
    const QJsonObject right{ { QStringLiteral( "z" ), 2.0 }, { QStringLiteral( "x" ), 1.1 },
                             { QStringLiteral( "a" ), 2.0 } };
    QStringList differing;
    QString accepted = QStringLiteral( "sentinel" );
    CHECK_FALSE( profile.paramsEquivalent( QStringLiteral( "op" ), left, right, &differing, &accepted ) );
    CHECK( differing == QStringList{ QStringLiteral( "a" ), QStringLiteral( "z" ) } );
}

TEST_CASE( "empty invariant lists are incomplete, never green [F-S-experiment-03-06]",
           "[swarm_w4_30][debugger]" )
{
    RunSnapshot snapshot;
    snapshot.setRunId( QStringLiteral( "student" ) );
    const auto report = analyzeAgainstInvariants( snapshot, {} );
    REQUIRE( report.has_value() );
    CHECK( report->verdict == QStringLiteral( "incomplete" ) );
    CHECK( report->evidenceGaps.contains( QStringLiteral( "no invariants declared" ) ) );
}

TEST_CASE( "bridge-only step evidence makes step-count invariants unevaluable [F-S-experiment-03-07]",
           "[swarm_w4_30][debugger]" )
{
    RunSnapshot snapshot;
    snapshot.setStepEvidence( StepEvidenceMode::StepsEvidence );
    Invariant invariant;
    invariant.kind = Invariant::Kind::StepCountAtLeast;
    invariant.invariantId = QStringLiteral( "count" );
    invariant.stepCount = 1;
    const QVector<InvariantCheckResult> checks = evaluateInvariants( { invariant }, snapshot );
    REQUIRE( checks.size() == 1 );
    CHECK_FALSE( checks.first().evaluable );
    CHECK( checks.first().detail.contains( QStringLiteral( "cannot be evaluated" ) ) );
}

TEST_CASE( "snapshot digest excludes run id and malformed sizes fail closed [F-S-experiment-04-01][F-S-experiment-04-02]",
           "[swarm_w4_30][debugger]" )
{
    RunSnapshot first;
    first.setRunId( QStringLiteral( "run-a" ) );
    RunSnapshot second = first;
    second.setRunId( QStringLiteral( "run-b" ) );
    CHECK( first.snapshotDigest() == second.snapshotDigest() );

    QJsonObject stepJson;
    stepJson.insert( QLatin1String( "step_id" ), QStringLiteral( "s1" ) );
    stepJson.insert( QLatin1String( "output_size_bytes" ), 1e300 );
    CHECK_FALSE( StepSnapshot::fromJson( stepJson ).has_value() );

    QJsonObject artifactJson;
    artifactJson.insert( QLatin1String( "artifact_id" ), QStringLiteral( "a1" ) );
    artifactJson.insert( QLatin1String( "size_bytes" ), 1e300 );
    CHECK_FALSE( ArtifactSnapshot::fromJson( artifactJson ).has_value() );
}

TEST_CASE( "studio export reads issues and refuses wrong-typed echo objects [F-S-experiment-studio-01-03]",
           "[swarm_w4_30][studio]" )
{
    StudioExportBundle bundle;
    bundle.studyId = QStringLiteral( "study" );
    bundle.studyReport = QJsonObject{ { QStringLiteral( "marker" ), 1.0 } };
    bundle.issues = { QStringLiteral( "export stopped early" ) };
    QJsonObject json = bundle.toJson();
    const auto parsed = StudioExportBundle::fromJson( json );
    REQUIRE( parsed.has_value() );
    CHECK( parsed->issues == bundle.issues );

    json.insert( QStringLiteral( "study_report" ), QJsonArray{} );
    const auto refused = StudioExportBundle::fromJson( json );
    REQUIRE_FALSE( refused.has_value() );
    REQUIRE( !refused.diagnostics().isEmpty() );
    CHECK( refused.diagnostics().first().code == QStringLiteral( "experiment_studio.export_field_type" ) );
}

TEST_CASE( "explanation builder rejects ids that cannot form evidence targets [F-S-explain-01-04]",
           "[swarm_w4_30][explain]" )
{
    CountingKnowledge knowledge;
    EmptyGuidance guidance;
    const StepExplanationBuilder builder( knowledge, guidance );
    ExplanationRequest request = makeOperatorRequest( WorkflowKindAgentPlan, "wf bad", "step-1",
                                                       "Step", "rs:test" );
    const BuildOutcome outcome = builder.build( request );
    REQUIRE( outcome.failed() );
    CHECK( outcome.failureCode == "invalid_request" );
}

TEST_CASE( "port resolution text keeps sub-micro values locale-independently [F-S-explain-01-03]",
           "[swarm_w4_30][explain]" )
{
    CountingKnowledge knowledge;
    EmptyGuidance guidance;
    const StepExplanationBuilder builder( knowledge, guidance );
    ExplanationRequest request = makeOperatorRequest( WorkflowKindAgentPlan, "wf-1", "step-1",
                                                       "Step", "rs:test" );
    PortFactView output;
    output.portName = "out";
    output.stateToken = "DN";
    output.resolutionX = 0.0000001;
    output.resolutionY = 0.0000001;
    request.outputPorts = { output };
    const BuildOutcome outcome = builder.build( request );
    REQUIRE( !outcome.failed() );
    bool sawTinyResolution = false;
    for ( const StateTransition &transition : outcome.explanation.stateChanges )
    {
        if ( transition.aspect == AspectResolution )
            sawTinyResolution = transition.after.find( "0" ) != 0
                                && transition.after.find( "1e-07" ) != std::string::npos;
    }
    CHECK( sawTinyResolution );
}

TEST_CASE( "guidance validation resolves an operator once [R1-_longtail-P3-34]",
           "[swarm_w4_30][explain]" )
{
    CountingKnowledge knowledge;
    const ExplanationValidator validator( knowledge );
    StepGuidance guidance;
    guidance.operatorId = "rs:test";
    guidance.purpose = "purpose";
    validator.validateGuidance( guidance );
    CHECK( knowledge.lookups == 1 );
}

TEST_CASE( "guidance directory-missing problems reach both output channels [R1-_longtail-P3-33]",
           "[swarm_w4_30][explain]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string missing = dir.filePath( QStringLiteral( "missing" ) ).toStdString();
    std::vector<GuidanceLoadProblem> problems;
    const auto store = GuidanceStore::loadFromDirectory( missing, problems );
    REQUIRE( store );
    REQUIRE( problems.size() == 1 );
    CHECK( problems.front().code == "directory_missing" );
    REQUIRE( store->loadProblems().size() == 1 );
    CHECK( store->loadProblems().front().code == problems.front().code );
}

TEST_CASE( "truth_is is not defined for numeric observables [R1-_longtail-P3-40]",
           "[swarm_w4_30][faultlab]" )
{
    Observable number;
    number.id = "metric";
    number.kind = ObservableKind::Number;
    number.number = 0.0;
    ObservableSet clean{ { number.id, number } };
    ObservableSet faulted{ { number.id, number } };
    ObservableExpectation expectation;
    expectation.id = number.id;
    expectation.relation = ExpectationRelation::TruthIs;
    expectation.value = 0.0;
    const auto results = checkExpectations( clean, faulted, { expectation } );
    REQUIRE( results.size() == 1 );
    CHECK_FALSE( results.front().passed );
    CHECK( results.front().note.find( "not defined for number" ) != std::string::npos );
}

TEST_CASE( "in_range requires both explicit bounds [F-S-faultlab-01-02]",
           "[swarm_w4_30][faultlab]" )
{
    Json::Value doc = validFaultScenario();
    Json::Value inRange( Json::objectValue );
    inRange["id"] = "index_mean";
    inRange["relation"] = "in_range";
    inRange["range_lo"] = 0.0;
    doc["expected"]["observables"] = Json::arrayValue;
    doc["expected"]["observables"].append( inRange );
    const auto result = loadFaultScenario( doc );
    REQUIRE_FALSE( result.ok );
    REQUIRE( !result.diagnostics.empty() );
    CHECK( result.diagnostics.front().message.find( "both range_lo and range_hi" ) != std::string::npos );
}

TEST_CASE( "scenario loading rejects unknown fixture ids at load time [F-S-faultlab-01-04]",
           "[swarm_w4_30][faultlab]" )
{
    Json::Value doc = validFaultScenario();
    doc["base_fixture"]["fixture_id"] = "made_up_fixture";
    const auto result = loadFaultScenario( doc );
    REQUIRE_FALSE( result.ok );
    REQUIRE( !result.diagnostics.empty() );
    CHECK( result.diagnostics.front().code == "faultlab.fixture_unknown" );
}
