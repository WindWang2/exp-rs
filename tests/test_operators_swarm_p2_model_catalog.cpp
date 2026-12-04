// test_operators_swarm_p2_model_catalog.cpp — regression cases for the model
// catalog contract P2 findings (issue #2159, goal-01 R4):
//   F-S-operators-framework-02-01 — a declared non-positive or mistyped
//                     preprocess.scale is silently rewritten to 1.0.
//   F-S-operators-framework-02-03 — an eo.wavelengths_nm entry that is not a
//                     [min,max] pair is skipped; the wavelength preflight gate
//                     silently loses the band.
//   F-S-operators-framework-02-04 — mistyped eo.calibration.enforced/state and
//                     eo.grid are swallowed by toBool(false)/toObject().
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/model_catalog.h"

#include <string>

using Catch::Matchers::ContainsSubstring;

namespace
{

bool anyIssueContains( const std::vector<std::string> &issues, const std::string &needle )
{
    for ( const std::string &issue : issues )
        if ( issue.find( needle ) != std::string::npos )
            return true;
    return false;
}

} // namespace

TEST_CASE( "F-S-operators-framework-02-01: malformed preprocess.scale is a finding",
           "[operators][swarm_p2][model_catalog]" )
{
    auto &catalog = sicnu::operators::ModelCatalog::instance();

    const auto bad = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"preprocess\": { \"scale\": -2.0 } }",
        "probe.json" );
    INFO( "issues: " << [ &bad ] {
        std::string joined;
        for ( const auto &i : bad ) joined += i + " | ";
        return joined;
    }() );
    CHECK( anyIssueContains( bad, "preprocess.scale must be a positive number" ) );

    const auto badType = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"preprocess\": { \"scale\": \"big\" } }",
        "probe.json" );
    CHECK( anyIssueContains( badType, "preprocess.scale must be a positive number" ) );

    const auto good = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"preprocess\": { \"scale\": 0.5 } }",
        "probe-good.json" );
    // Explicit null keeps the documented "absent" semantics (review P3).
    const auto nullScale = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"preprocess\": { \"scale\": null } }",
        "probe-null.json" );
    CHECK_FALSE( anyIssueContains( nullScale, "preprocess.scale must be a positive number" ) );
    INFO( "good issues: " << [ &good ] {
        std::string joined;
        for ( const auto &i : good ) joined += i + " | ";
        return joined;
    }() );
    CHECK_FALSE( anyIssueContains( good, "preprocess.scale must be a positive number" ) );
}

TEST_CASE( "F-S-operators-framework-02-03: malformed wavelength windows are findings",
           "[operators][swarm_p2][model_catalog]" )
{
    auto &catalog = sicnu::operators::ModelCatalog::instance();
    const auto issues = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"eo\": { \"wavelengths_nm\": { \"B1\": [400] } } }",
        "probe.json" );
    INFO( "issues: " << [ &issues ] {
        std::string joined;
        for ( const auto &i : issues ) joined += i + " | ";
        return joined;
    }() );
    // Master behavior (red): [400] is silently dropped (validateEo never saw
    // it). Fixed: the declared-but-unusable band rides the invalid path.
    CHECK( anyIssueContains( issues, "eo.wavelengths_nm.B1 must be a [min,max] number pair" ) );

    const auto good = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"eo\": { \"wavelengths_nm\": { \"B1\": [400, 500] } } }",
        "probe.json" );
    CHECK_FALSE( anyIssueContains( good, "must be a [min,max] number pair" ) );
}

TEST_CASE( "F-S-operators-framework-02-04: mistyped calibration/grid declarations are findings",
           "[operators][swarm_p2][model_catalog]" )
{
    auto &catalog = sicnu::operators::ModelCatalog::instance();
    const auto issues = catalog.validateManifestJson(
        "{ \"manifest_version\": 2, \"name\": \"p\", \"id\": \"p\", \"version\": \"1\","
        "  \"task\": \"classification\","
        "  \"output\": { \"type\": \"mask\", \"format\": \"tif\" },"
        "  \"runtime\": { \"backend\": \"onnx\" },"
        "  \"eo\": { \"calibration\": { \"enforced\": \"yes\", \"state\": 5 },"
        "          \"grid\": \"utm\" } }",
        "probe.json" );
    INFO( "issues: " << [ &issues ] {
        std::string joined;
        for ( const auto &i : issues ) joined += i + " | ";
        return joined;
    }() );
    CHECK( anyIssueContains( issues, "eo.calibration.enforced" ) );
    CHECK( anyIssueContains( issues, "eo.calibration.state" ) );
    CHECK( anyIssueContains( issues, "eo.grid" ) );
}
