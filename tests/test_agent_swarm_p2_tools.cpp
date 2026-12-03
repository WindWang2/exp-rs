// test_agent_swarm_p2_tools.cpp — regression case for the classification
// diagnosis P2 finding (issue #2163, goal-01 R5):
//   F-S-agent-tools-01-01 — spatial:classification_diagnosis declares covs as
//                     number[][][] (per class, row-major dim×dim) but
//                     jsonToMatrix() read it as number[][]: every per-class
//                     matrix collapsed to zeros via toDouble(), so all
//                     Jeffries-Matusita distances were computed from a ZERO
//                     covariance.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "agent/tools/classification_tool.h"

#include "agent/cartography/cartography_operators.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_schema.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include <json/json.h>

#include <cmath>

TEST_CASE( "F-S-agent-tools-01-01: JM distances use the supplied per-class covariance",
           "[agent][swarm_p2][tools]" )
{
    // Two perfectly separable classes in 2 features; identity covariances.
    // Analytic JM for identity Σ and mean offset (10,10):
    //   D = (1/8)·ΔμᵀΣ⁻¹Δμ = 25,  JM = sqrt(2(1−e^{−25})) ≈ 1.41421.
    QJsonObject input;
    QJsonArray confusion;
    for ( int r = 0; r < 2; ++r )
    {
        QJsonArray row;
        row.append( r == 0 ? 20 : 0 );
        row.append( r == 1 ? 20 : 0 );
        confusion.append( row );
    }
    input.insert( QStringLiteral( "confusion_matrix" ), confusion );
    QJsonArray labels;
    labels.append( QStringLiteral( "water" ) );
    labels.append( QStringLiteral( "land" ) );
    input.insert( QStringLiteral( "class_labels" ), labels );

    QJsonArray means;
    QJsonArray m0;
    m0.append( 0.0 ); m0.append( 0.0 );
    QJsonArray m1;
    m1.append( 10.0 ); m1.append( 10.0 );
    means.append( m0 ); means.append( m1 );

    auto identityClassCov = [] {
        QJsonArray rows;
        QJsonArray r0; r0.append( 1.0 ); r0.append( 0.0 );
        QJsonArray r1; r1.append( 0.0 ); r1.append( 1.0 );
        rows.append( r0 ); rows.append( r1 );
        return rows;
    };
    QJsonArray covs;
    covs.append( identityClassCov() );
    covs.append( identityClassCov() );

    QJsonObject stats;
    stats.insert( QStringLiteral( "means" ), means );
    stats.insert( QStringLiteral( "covs" ), covs );
    input.insert( QStringLiteral( "class_stats" ), stats );

    rs::agent::ClassificationDiagnosisTool tool;
    const QJsonObject out = tool.execute( input );
    INFO( "out = " << QJsonDocument( out ).toJson( QJsonDocument::Compact ).toStdString() );

    const QJsonArray jm = out.value( QStringLiteral( "jm_matrix" ) ).toArray();
    REQUIRE( jm.size() == 2 );
    const QJsonValue offDiagonal = jm.at( 0 ).toArray().at( 1 );
    REQUIRE( offDiagonal.isDouble() );
    // Master behavior (red): the zeroed covariance makes the computation
    // fail — JSON has no NaN, so the pair serializes as null and the
    // isDouble() REQUIRE fails. Fixed: a finite near-maximal distance for
    // fully separated classes.
    CHECK( std::isfinite( offDiagonal.toDouble() ) );
    CHECK( offDiagonal.toDouble() > 1.4 );
}

TEST_CASE( "F-S-agent-cartography-01-01: produce serves a schema with a canonical determinism grade",
           "[agent][swarm_p2][tools]" )
{
    // The cartography operators live in the AGENT library and register through
    // initCartographyOperators(); the operators-only schema suite cannot see
    // them. Master behavior (red): produce returned "bit_exact", so the stamp
    // threw and the operator had no MCP schema at all.
    sicnu::agent::cartography::initCartographyOperators();
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "cartography:produce" );
    REQUIRE( op != nullptr );
    Json::Value root( Json::objectValue );
    CHECK_NOTHROW(
        sicnu::operators::schema::stampDeterminismGrade( root, op->determinismGrade() ) );
    CHECK( root["determinismGrade"].asString() == "tolerance" );
}
