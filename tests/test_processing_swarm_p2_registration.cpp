// test_processing_swarm_p2_registration.cpp — regression cases for the
// processing module's registration P2 findings (issue #2160, goal-01 R3):
//   F-S-processing-02-01 — ModelSelector::select has no upper bound on
//                     options.folds; the MCP surface forwards arbitrary k, so
//                     7×folds×n fit work hangs the tool call.
//   F-S-processing-02-02 — a CV fold whose training split is below the
//                     model's minimum point count is silently SKIPPED, so at
//                     n=7 Polynomial2 is selected from a single held-out
//                     point instead of being judged infeasible.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "agent/tools/geometric_tool.h"
#include "processing/algorithms/registration/model_selector.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cmath>
#include <utility>
#include <vector>

using namespace sicnu::registration;
using Pts = std::vector<std::pair<double, double>>;

namespace
{

/// A slightly curved grid: quadratic in x plus deterministic jitter, so a
/// Polynomial2 fit is genuinely attractive to the ladder.
Pts quadraticGrid( int side )
{
    Pts pts;
    for ( int j = 0; j < side; ++j )
    {
        for ( int i = 0; i < side; ++i )
        {
            const double x = 10.0 * i;
            const double y = 10.0 * j;
            pts.emplace_back( x, y );
        }
    }
    return pts;
}

const ModelCandidateEvidence *evidenceFor( const ModelSelectionReport &report,
                                          CandidateModel model )
{
    for ( const ModelCandidateEvidence &ev : report.evidence )
        if ( ev.model == model )
            return &ev;
    return nullptr;
}

QJsonArray gcpsFromPoints( const Pts &src, const Pts &dst )
{
    QJsonArray gcps;
    for ( std::size_t i = 0; i < src.size(); ++i )
    {
        QJsonObject gcp;
        gcp.insert( QStringLiteral( "source_x" ), src[i].first );
        gcp.insert( QStringLiteral( "source_y" ), src[i].second );
        gcp.insert( QStringLiteral( "target_x" ), dst[i].first );
        gcp.insert( QStringLiteral( "target_y" ), dst[i].second );
        gcps.append( gcp );
    }
    return gcps;
}

} // namespace

TEST_CASE( "F-S-processing-02-01: folds are bounded at the schema and the tool boundary",
           "[processing][swarm_p2][registration]" )
{
    // The schema advertises the contract; master offers only a minimum, so
    // absurd k values pass straight through to the O(folds·n) loop.
    rs::agent::GeometricTool tool;
    const QJsonObject schema = tool.parameterSchema();
    const QJsonObject foldsProp = schema.value( QStringLiteral( "properties" ) )
                                      .toObject()
                                      .value( QStringLiteral( "folds" ) )
                                      .toObject();
    INFO( "folds schema = "
          << QJsonDocument( foldsProp ).toJson( QJsonDocument::Compact ).toStdString() );
    REQUIRE( foldsProp.contains( QStringLiteral( "maximum" ) ) );

    // The tool boundary refuses k beyond the contract instead of hanging.
    Pts src;
    Pts dst;
    for ( int i = 0; i < 8; ++i )
    {
        const double x = static_cast<double>( i );
        src.emplace_back( x, x * 0.5 );
        dst.emplace_back( x + 3.0, x * 0.5 - 1.0 );
    }
    QJsonObject params;
    params.insert( QStringLiteral( "action" ), QStringLiteral( "select_model" ) );
    params.insert( QStringLiteral( "gcps" ), gcpsFromPoints( src, dst ) );
    params.insert( QStringLiteral( "folds" ), 100000 );
    const QJsonObject result = tool.execute( params );
    INFO( "result = "
          << QJsonDocument( result ).toJson( QJsonDocument::Compact ).toStdString() );
    CHECK( result.value( QStringLiteral( "success" ) ).toBool() == false );
}

TEST_CASE( "F-S-processing-02-02: a fold that cannot train its model rejects the candidate",
           "[processing][swarm_p2][registration]" )
{
    // Seven non-collinear points (two rows), four folds: three folds leave a
    // 5-point training split (Polynomial2 needs 6), one leaves 6 training /
    // 1 held-out point.
    Pts sevenSrc = { { 0.0, 0.0 },  { 10.0, 0.0 }, { 20.0, 0.0 }, { 30.0, 0.0 },
                     { 0.0, 10.0 }, { 10.0, 10.0 }, { 20.0, 10.0 } };
    Pts sevenDst;
    for ( const auto &p : sevenSrc )
    {
        const double x = p.first;
        const double y = p.second;
        // Mild quadratic bend plus a tiny deterministic offset.
        sevenDst.emplace_back( x + 2.0 + 0.01 * x * x, y - 1.0 + 0.005 * y * y );
    }

    ModelSelectionOptions options;
    options.folds = 4;
    const ModelSelectionReport report = ModelSelector::select( sevenSrc, sevenDst, options );

    const ModelCandidateEvidence *poly2 = evidenceFor( report, CandidateModel::Polynomial2 );
    REQUIRE( poly2 != nullptr );
    INFO( "polynomial2 feasible=" << poly2->feasible << " reason="
          << poly2->rejectedReason.toStdString() << " cvRmse=" << poly2->cvRmse );

    // Master behavior (red): the three 5-point folds are skipped and the
    // candidate stays feasible on one held-out point. Fixed behavior: a fold
    // that cannot train the candidate makes the CV estimate unrepresentative
    // — the candidate is rejected as too_few_matches.
    CHECK_FALSE( poly2->feasible );
    CHECK( poly2->rejectedReason == QStringLiteral( "too_few_matches" ) );
    CHECK( report.selected != CandidateModel::Polynomial2 );
}

TEST_CASE( "F-S-processing-03-03: malformed stack observations are rejected, never zero-shifted",
           "[processing][swarm_p2][registration]" )
{
    // Master behavior (red): an observation without tx/ty becomes a
    // full-confidence 0/0 shift and enters the adjustment. Fixed: the tool
    // refuses the entry, reports it, and solves from valid observations only.
    rs::agent::GeometricTool tool;
    QJsonArray sceneIds;
    sceneIds.append( QStringLiteral( "a" ) );
    sceneIds.append( QStringLiteral( "b" ) );
    QJsonArray observations;
    QJsonObject malformed;
    malformed.insert( QStringLiteral( "from_id" ), QStringLiteral( "a" ) );
    malformed.insert( QStringLiteral( "to_id" ), QStringLiteral( "b" ) );
    observations.append( malformed );
    QJsonObject valid;
    valid.insert( QStringLiteral( "from_id" ), QStringLiteral( "a" ) );
    valid.insert( QStringLiteral( "to_id" ), QStringLiteral( "b" ) );
    valid.insert( QStringLiteral( "tx" ), 5.0 );
    valid.insert( QStringLiteral( "ty" ), -2.0 );
    valid.insert( QStringLiteral( "confidence" ), 0.9 );
    observations.append( valid );

    const QJsonObject result = tool.stackRegister( sceneIds, observations, QStringLiteral( "a" ) );
    INFO( "result = " << QJsonDocument( result ).toJson( QJsonDocument::Compact ).toStdString() );
    const QJsonArray rejected =
        result.value( QStringLiteral( "data" ) ).toObject().value( QStringLiteral( "rejected_observations" ) ).toArray();
    REQUIRE( rejected.size() == 1 );
    CHECK( rejected.at( 0 ).toObject().value( QStringLiteral( "reason" ) ).toString()
           == QStringLiteral( "tx_not_numeric" ) );
}

TEST_CASE( "F-S-processing-03-03b: an omitted confidence keeps the documented 1.0 default",
           "[processing][swarm_p2][registration]" )
{
    // confidence is OPTIONAL (contract default 1.0); only tx/ty are
    // mandatory. Guard the exact regression the first fix shipped: an
    // Undefined QJsonValue converted to 0.0 and zero-weighted every edge.
    rs::agent::GeometricTool tool;
    QJsonArray sceneIds;
    sceneIds.append( QStringLiteral( "A" ) );
    sceneIds.append( QStringLiteral( "B" ) );
    QJsonArray observations;
    QJsonObject edge;
    edge.insert( QStringLiteral( "from_id" ), QStringLiteral( "A" ) );
    edge.insert( QStringLiteral( "to_id" ), QStringLiteral( "B" ) );
    edge.insert( QStringLiteral( "tx" ), 7.0 );
    edge.insert( QStringLiteral( "ty" ), -3.0 );
    observations.append( edge );

    const QJsonObject result =
        tool.stackRegister( sceneIds, observations, QStringLiteral( "A" ) );
    INFO( "result = " << QJsonDocument( result ).toJson( QJsonDocument::Compact ).toStdString() );
    CHECK( result.value( QStringLiteral( "success" ) ).toBool() );
    const QJsonArray rejected = result.value( QStringLiteral( "data" ) )
                                    .toObject()
                                    .value( QStringLiteral( "rejected_observations" ) )
                                    .toArray();
    CHECK( rejected.isEmpty() );
}
