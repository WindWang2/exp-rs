/***************************************************************************
 * test_contract_projection_9.cpp
 *
 * Contract Platform 9.0 (M2) — the mechanical guard for the
 * "implementation accepts X but schema omits X" drift class (#872/#879/#880
 * and every future recurrence).
 *
 * Guards:
 *   1. scanner unit tests on synthetic sources (clean / drifted / alias /
 *      helper / unresolved constructs) — the scanner itself is trustworthy;
 *   2. mutation test: deleting a parameter declaration from a *copy* of a
 *      real operator source must be caught (old code fails, new passes);
 *   3. live tree: for every registered operator, implementation-read keys ⊆
 *      schema-declared keys (modulo an explicit, reasoned allow-list);
 *   4. live tree: no dead schema parameters (declared but never read),
 *      same allow-list discipline;
 *   5. every operator scan is complete (schema() and run() found, zero
 *      unresolved constructs) — no silent skips;
 *   6. canonical descriptor projection: round-trip, required ⊆ properties,
 *      determinism grade present; registry listSchemas == per-operator
 *      schema() (mechanical single-source check).
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "contracts/contract_descriptor.h"
#include "contracts/operator_param_scanner.h"

#include <operators/framework/rs_operator.h>
#include <operators/framework/rs_operator_registry.h>
#include <operators/rs/rs_operators_init.h>

#include <json/json.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using sicnu::contracts::OperatorParamScanner;
using sicnu::contracts::OperatorScanResult;

namespace {

const char *kSourceDir = CMAKE_SOURCE_DIR;

std::string readFile( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return {};
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

/// Explicit, reasoned allow-list. Every entry is a *documented* exception
/// naming the construct that defeats the scanner or the track that owns the
/// fix. Entries whose condition no longer holds are flagged by the rot
/// guards below, so the lists cannot rot silently.
struct AllowEntry
{
    const char *op;    // operator id, or "*" for any
    const char *key;   // param key, or reason tag for unresolved
    const char *reason;
};

const std::vector<AllowEntry> kAllowedUndeclaredReads = {
    // environmentError() reads the environment manager's status document, not
    // operator arguments. The bounded scanner follows its Json::Value helper.
    { "python:environment", "cancelled", "environment-manager status" },
    { "python:environment", "error_message", "environment-manager status" },
    { "python:environment", "timed_out", "environment-manager status" },
    { "python:run_script", "cancelled", "environment-manager status" },
    { "python:run_script", "error_message", "environment-manager status" },
    { "python:run_script", "timed_out", "environment-manager status" },
    // rs:obia_classify consumes a nested feature-selection sub-object; the
    // shared helper takes that sub-object as its Json::Value parameter, so
    // the scanner attributes its keys to the params root (over-approximation
    // direction — the schema omits them, the *sub-object* carries them).
    { "rs:obia_classify", "area", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "aspectRatio", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "compactness", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "glcmContrast", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "glcmCorrelation", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "glcmEnergy", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "glcmHomogeneity", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "max", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "mean", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "min", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "perimeter", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "rectangularity", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "shapeIndex", "sub-object helper (feature selection)" },
    { "rs:obia_classify", "stddev", "sub-object helper (feature selection)" },
    // File is owned by the open scientific-algorithms-9 PR (#883) — recorded
    // in REVIEW_LOG.md; the schema catch-up must land there.
    { "rs:sar_terrain_flatten", "look_azimuth",
      "legacy alias accepted by run(); schema catch-up owned by #883" },
    // #1187: rs:sar_pair_network consumes a per-scene orbit sub-object (the
    // scenes array items); the shared parser takes each item as its
    // Json::Value parameter, so the scanner attributes the item keys to the
    // params root (same over-approximation class as rs:obia_classify).
    { "rs:sar_pair_network", "acquisitionUtc", "per-scene sub-object (network scenes array)" },
    { "rs:sar_pair_network", "acquisitionUtcSec", "per-scene sub-object (network scenes array)" },
    { "rs:sar_pair_network", "azimuthStartUtc", "per-scene sub-object (network scenes array)" },
    { "rs:sar_pair_network", "azimuthStartUtcSec", "per-scene sub-object (network scenes array)" },
    { "rs:sar_pair_network", "orbitStates", "per-scene sub-object (network scenes array)" },
    { "rs:sar_pair_network", "wavelengthUm", "per-scene sub-object (network scenes array)" },
    // #1187: rs:quality_mosaic consumes per-input sub-objects (the inputs
    // array items) through shared readers — same class as above.
    { "rs:quality_mosaic", "path", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "cloudFraction", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "cloudMask", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "priority", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "quality", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "timeDays", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "timeScaleDays", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "viewAngleDeg", "per-input sub-object (mosaic inputs array)" },
    { "rs:quality_mosaic", "viewScaleDeg", "per-input sub-object (mosaic inputs array)" },
    // cartography MapSpec helper bodies: subscripts are on MapSpec / result
    // sub-objects (out["output"], spec["pages"], page["children"], ...), not on
    // the top-level params root. Shared helpers in composition.cpp /
    // cartography_tools.cpp are followed by the scanner into sub-objects.
    { "cartography:compose", "applicability", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "applies_to", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "children", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "condition_context", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "contrast", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "font", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "id", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "map_frames", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "output", "result-document subscript (out[\"output\"]/root[\"output\"]), not params" },
    { "cartography:compose", "page", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "pages", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "raster", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "rect_mm", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "source_component", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "style", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "text", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "uncertainty", "cartography MapSpec sub-object helper field" },
    { "cartography:compose", "vector", "cartography MapSpec sub-object helper field" },
    { "cartography:export", "output", "result-document subscript (out[\"output\"]/root[\"output\"]), not params" },
    { "cartography:preflight", "applicability", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "applies_to", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "children", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "condition_context", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "contrast", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "font", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "id", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "map_frames", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "output", "result-document subscript (out[\"output\"]/root[\"output\"]), not params" },
    { "cartography:preflight", "page", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "raster", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "rect_mm", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "source_component", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "style", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "text", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "uncertainty", "cartography MapSpec sub-object helper field" },
    { "cartography:preflight", "vector", "cartography MapSpec sub-object helper field" },
    { "cartography:produce", "output", "result-document subscript (out[\"output\"]/root[\"output\"]), not params" },
    { "cartography:repair", "applicability", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "applies_to", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "children", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "condition_context", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "contrast", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "font", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "id", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "map_frames", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "output", "result-document subscript (out[\"output\"]/root[\"output\"]), not params" },
    { "cartography:repair", "page", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "pages", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "raster", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "rect_mm", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "source_component", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "style", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "text", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "uncertainty", "cartography MapSpec sub-object helper field" },
    { "cartography:repair", "vector", "cartography MapSpec sub-object helper field" },
};

const std::vector<AllowEntry> kAllowedDeadParams = {
    // Temporal family: schema params are consumed by the src/processing
    // temporal runners (outside the operators scan root).
    { "rs:temporal_anomaly", "*", "collection params consumed by processing runner" },
    { "rs:temporal_breakpoints", "*", "collection params consumed by processing runner" },
    // #1187: the 12.0 collection-based temporal operators added since share
    // the same runner consumption (scenes/collection/duplicate_policy).
    { "rs:temporal_extract_regions", "*", "collection params consumed by processing runner" },
    { "rs:temporal_harmonic_breaks", "*", "collection params consumed by processing runner" },
    { "rs:temporal_model_select", "*", "collection params consumed by processing runner" },
    { "rs:temporal_phenology_multi", "*", "collection params consumed by processing runner" },
    { "rs:temporal_region_features", "*", "collection params consumed by processing runner" },
    { "rs:temporal_regularize", "*", "collection params consumed by processing runner" },
    { "rs:temporal_seasonal_breaks", "*", "collection params consumed by processing runner" },
    { "rs:temporal_composite", "*", "collection params consumed by processing runner" },
    { "rs:temporal_decompose", "*", "collection params consumed by processing runner" },
    { "rs:temporal_extract_series", "*", "collection params consumed by processing runner" },
    { "rs:temporal_gap_fill", "*", "collection params consumed by processing runner" },
    { "rs:temporal_harmonic_fit", "*", "collection params consumed by processing runner" },
    { "rs:temporal_index_series", "*", "collection params consumed by processing runner" },
    { "rs:temporal_monitor", "*", "collection params consumed by processing runner" },
    { "rs:temporal_phenology", "*", "collection params consumed by processing runner" },
    { "rs:temporal_sen_trend", "*", "collection params consumed by processing runner" },
    { "rs:temporal_smooth", "*", "collection params consumed by processing runner" },
    { "rs:temporal_summary", "*", "collection params consumed by processing runner" },
    { "rs:temporal_trend", "*", "collection params consumed by processing runner" },
    // Atmospheric family: run() delegates into src/processing algorithm
    // helpers (outside the scan root).
    { "rs:atmospheric_correction", "*", "delegates into processing helpers" },
    { "rs:atmospheric_dos1", "*", "delegates into processing helpers" },
    { "rs:atmospheric_dos2", "*", "delegates into processing helpers" },
    { "rs:atmospheric_quac", "*", "delegates into processing helpers" },
    { "rs:dn_to_radiance", "*", "delegates into processing helpers" },
    // Spectral-index facade and aliases: run() delegates through
    // spectral_index_detail::runSpectralIndexCore (namespace-qualified,
    // uniquely resolved) — reads land in the shared core, not the alias TUs.
    { "rs:spectral_index", "*", "delegates to spectral_index_detail core" },
    { "rs:ndvi", "*", "delegates to spectral_index_detail core" },
    { "rs:evi", "*", "delegates to spectral_index_detail core" },
    { "rs:ndwi", "*", "delegates to spectral_index_detail core" },
    { "rs:mndwi", "*", "delegates to spectral_index_detail core" },
    { "rs:ndbi", "*", "delegates to spectral_index_detail core" },
    { "rs:savi", "*", "delegates to spectral_index_detail core" },
    // OBIA family: schema declares optional classifier knobs; the reads run
    // through the shared obia helpers.
    { "rs:obia_classify", "*", "classifier knobs read via obia helpers" },
    { "rs:obia_hierarchy", "*", "classifier knobs read via obia helpers" },
    // #1187: BRDF kernel geometry/weights are declared as scalars but read
    // through the per-band resolveWeights helper (literal keys at every
    // call site) and the sun/view angle readers.
    { "rs:brdf_normalization", "f_vol", "per-band kernel weights read via resolveWeights" },
    { "rs:brdf_normalization", "f_geo", "per-band kernel weights read via resolveWeights" },
    { "rs:brdf_normalization", "sun_zenith", "angle pair read via the angle reader helper" },
    { "rs:brdf_normalization", "sun_azimuth", "angle pair read via the angle reader helper" },
    { "rs:brdf_normalization", "view_zenith", "angle pair read via the angle reader helper" },
    { "rs:brdf_normalization", "view_azimuth", "angle pair read via the angle reader helper" },
    // #1187: rs:change reads inputA/inputB through the dynamic bands-key
    // composition of the shared model-task runner.
    { "rs:change", "inputA", "dynamic input/bands key composition (model-task runner)" },
    { "rs:change", "inputB", "dynamic input/bands key composition (model-task runner)" },
    // Fabric 10.0 adapters: run() parses the whole query through the shared
    // intent parser sicnu::geo::fabricIntentFromJson (src/geospatial/fabric —
    // outside the operators scan root), so every non-direct schema param is
    // read there, not in the operator TU. The adapters read only their own
    // execution knobs directly (bandIndex/chunkWindow/mirrorDirectory/
    // maxBytes/output via the params:: helpers).
    { "io:catalog_search", "*", "query params read via fabricIntentFromJson (geospatial fabric)" },
    { "io:cube_plan", "*", "query params read via fabricIntentFromJson (geospatial fabric)" },
    { "io:cube_window", "*", "query params read via fabricIntentFromJson (geospatial fabric)" },
    { "io:cache_prefetch", "*", "query params read via fabricIntentFromJson (geospatial fabric)" },
    // cartography:export reads layout/format/directory through the
    // requireString(key) lambda (params[key] dynamic subscript at
    // cartography_operators.cpp:395), which the literal-key scanner cannot bind.
    { "cartography:export", "directory", "requireString(key) lambda capture" },
    { "cartography:export", "format", "requireString(key) lambda capture" },
    { "cartography:export", "layout", "requireString(key) lambda capture" },
};

const std::vector<AllowEntry> kAllowedUnresolved = {
    // OpenCV filter operators use the template-method idiom: schema is
    // assembled from operatorSchemaProperties() overrides and run() lives
    // on the OpenCvFilterOperator base.
    { "opencv:canny", "*", "template-method idiom (base-class schema/run)" },
    { "opencv:gaussian_blur", "*", "template-method idiom (base-class schema/run)" },
    { "opencv:laplacian", "*", "template-method idiom (base-class schema/run)" },
    { "opencv:mean_blur", "*", "template-method idiom (base-class schema/run)" },
    { "opencv:median_blur", "*", "template-method idiom (base-class schema/run)" },
    { "opencv:sobel", "*", "template-method idiom (base-class schema/run)" },
    // OTB operators wrap OTB applications; parameter surfaces come from the
    // OTB application descriptors, not from hand-written schema() bodies.
    { "otb:bundle_to_perfect_sensor", "*", "OTB application wrapper" },
    { "otb:compute_images_statistics", "*", "OTB application wrapper" },
    { "otb:meanshift_segmentation", "*", "OTB application wrapper" },
    { "otb:svm_classification", "*", "OTB application wrapper" },
    // Raster-spatial family is macro-generated (SICNU_DECLARE_SPATIAL_OP):
    // run() is defined by the header macro and delegates to
    // runRasterSpatialOp.
    { "rs:sieve", "*", "macro-generated class (header macro)" },
    { "rs:proximity", "*", "macro-generated class (header macro)" },
    { "rs:morphology", "*", "macro-generated class (header macro)" },
    { "rs:fill_holes", "*", "macro-generated class (header macro)" },
    { "rs:connected_components", "*", "macro-generated class (header macro)" },
    { "rs:local_extrema", "*", "macro-generated class (header macro)" },
    { "rs:focal_stats", "*", "macro-generated class (header macro)" },
    // Fusion aliases inherit the shared RsFusionMethodOperator schema/run.
    { "rs:fusion_ihs", "*", "inherited RsFusionMethodOperator bodies" },
    { "rs:fusion_brovey", "*", "inherited RsFusionMethodOperator bodies" },
    { "rs:fusion_pca", "*", "inherited RsFusionMethodOperator bodies" },
    { "rs:fusion_gram_schmidt", "*", "inherited RsFusionMethodOperator bodies" },
    { "rs:fusion_linear", "*", "inherited RsFusionMethodOperator bodies" },
    // Genuine dynamic key access — the scanner refuses to guess.
    { "rs:obia_classify", "*", "dynamic key access on params" },
    { "rs:obia_hierarchy", "*", "dynamic key access on params" },
    { "rs:spectral_resample", "*", "dynamic key access on array" },
    // #1187: dynamic input/bands key composition (inputA/bandsA ↔
    // inputB/bandsB pairs) in the shared model-task runner.
    { "rs:change", "*", "dynamic input/bands key composition (model-task runner)" },
    // #1187: per-band kernel weights read via resolveWeights(params, key)
    // with literal keys at every call site.
    { "rs:brdf_normalization", "*", "per-band resolveWeights helper (literal keys at call sites)" },
    // #1187: generic Json→Qt converter traverses value[key] — an object
    // walk, not a params key.
    { "rs:stack_register", "*", "generic Json→Qt converter object traversal (value[key])" },
    // cartography run bodies use requireString(key) with variable params[key]
    // subscript (cartography_operators.cpp:396) — dynamic key the scanner marks
    // unresolved rather than silently dropping.
    { "cartography:compose", "*", "requireString(key) dynamic params[key] subscript" },
    { "cartography:export", "*", "requireString(key) dynamic params[key] subscript" },
    { "cartography:preflight", "*", "requireString(key) dynamic params[key] subscript" },
    { "cartography:repair", "*", "requireString(key) dynamic params[key] subscript" },
    // rs:atmospheric_dos1/2 classes live in rs_atmospheric_aliases.h with
    // schema()/run() defined out-of-line in rs_atmospheric_aliases.cpp, while
    // registration is in rs_operators_init.cpp — scanner cannot bind bodies.
    { "rs:atmospheric_dos1", "*", "out-of-line schema/run in rs_atmospheric_aliases.cpp" },
    { "rs:atmospheric_dos2", "*", "out-of-line schema/run in rs_atmospheric_aliases.cpp" },
};

bool allowed( const std::vector<AllowEntry> &list, const std::string &op,
              const std::string &key )
{
    return std::any_of( list.begin(), list.end(), [&]( const AllowEntry &e ) {
        const bool keyOk = ( key == e.key || std::string( "*" ) == e.key );
        const bool opOk = ( op == e.op || std::string( "*" ) == e.op );
        return keyOk && opOk;
    } );
}

/// Rot guard state: every allow-list entry must match at least one live
/// finding in the same run, otherwise the exception no longer has a
/// condition and must be removed (checked by checkRot).
using Matched = std::set<std::pair<std::string, std::string>>;
void note( Matched &m, const std::string &op, const std::string &key )
{
    m.insert( { op, key } );
}
bool entryMatched( const Matched &m, const AllowEntry &e )
{
    return std::any_of(
        m.begin(), m.end(), [&]( const std::pair<std::string, std::string>
                                     &finding ) {
            const bool keyOk =
                ( finding.second == e.key || std::string( "*" ) == e.key );
            const bool opOk =
                ( finding.first == e.op || std::string( "*" ) == e.op );
            return keyOk && opOk;
        } );
}
void checkRot( const std::vector<AllowEntry> &list, const Matched &m,
               const char *listName )
{
    for ( const auto &e : list )
    {
        INFO( "stale allow-list entry in " << listName << ": " << e.op << "/"
              << e.key );
        CHECK( entryMatched( m, e ) );
    }
}

} // namespace

TEST_CASE( "Scanner: clean operator passes", "[contracts9][scanner]" )
{
    const std::string src = R"testsrc(
#include "rs_operator.h"
namespace sicnu::operators {
class FakeOp : public RSOperator {
public:
    std::string name() const override;
    Json::Value schema() const override;
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override;
};
std::string FakeOp::name() const { return "fake:op"; }
Json::Value FakeOp::schema() const
{
    using namespace sicnu::operators::schema;
    Json::Value params;
    params["input"] = makeRasterParam( "input", "in" );
    params["threshold"] = makeNumberParam( "threshold", "t", 0.5 );
    Json::Value root = makeRootSchema( "Fake", "d", params, Json::Value() );
    root["required"] = makeRequired( { "input" } );
    return root;
}
Json::Value FakeOp::run( const Json::Value &params, RSOperatorContext & )
{
    const double t = params::getDouble( params, "threshold", 0.5 );
    const std::string in = params::requireString( params, "input" );
    Json::Value out;
    out["used"] = in;
    out["t"] = t;
    return out;
}
REGISTER_RS_OPERATOR( FakeOp, "fake:op" )
} // namespace sicnu::operators
)testsrc";
    OperatorParamScanner scanner( "/nonexistent" );
    const auto results = scanner.scanSource( src, "synthetic.cpp" );
    REQUIRE( results.size() == 1 );
    const auto &r = results[0];
    REQUIRE( r.schemaFound );
    REQUIRE( r.runFound );
    REQUIRE( r.unresolved.empty() );
    REQUIRE( r.declaredParams == std::set<std::string>{ "input", "threshold" } );
    REQUIRE( r.readParams == std::set<std::string>{ "input", "threshold" } );
    REQUIRE( r.undeclaredReads().empty() );
    REQUIRE( r.deadSchemaParams().empty() );
}

TEST_CASE( "Scanner: direct-index reads and isMember are attributed",
           "[contracts9][scanner]" )
{
    const std::string src = R"testsrc(
namespace sicnu::operators {
class FakeOp2 : public RSOperator {
public:
    std::string name() const override;
    Json::Value schema() const override;
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override;
};
Json::Value FakeOp2::schema() const
{
    using namespace sicnu::operators::schema;
    Json::Value props;
    props["mode"] = makeEnumParam( "mode", "m", { "a", "b" }, "a" );
    Json::Value root = makeRootSchema( "F2", "d", props, Json::Value() );
    return root;
}
Json::Value FakeOp2::run( const Json::Value &params, RSOperatorContext & )
{
    Json::Value out;
    if ( params.isMember( "hidden" ) )
        out["h"] = params["hidden"];
    out["mode"] = params["mode"];
    return out;
}
REGISTER_RS_OPERATOR( FakeOp2, "fake:op2" )
} // namespace sicnu::operators
)testsrc";
    OperatorParamScanner scanner( "/nonexistent" );
    const auto results = scanner.scanSource( src, "synthetic2.cpp" );
    REQUIRE( results.size() == 1 );
    const auto &r = results[0];
    REQUIRE( r.readParams == std::set<std::string>{ "hidden", "mode" } );
    // The drift class: implementation reads "hidden", schema omits it.
    REQUIRE( r.undeclaredReads() == std::set<std::string>{ "hidden" } );
}

TEST_CASE( "Scanner: schema-side comment strings never leak as declarations",
           "[contracts9][scanner]" )
{
    const std::string src = R"testsrc(
namespace sicnu::operators {
class FakeOp3 : public RSOperator {
public:
    std::string name() const override;
    Json::Value schema() const override;
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override;
};
Json::Value FakeOp3::schema() const
{
    using namespace sicnu::operators::schema;
    Json::Value params;
    // params["ghost"] = makeStringParam("ghost", "commented out");
    params["real"] = makeStringParam( "real", "r" );
    Json::Value root = makeRootSchema( "F3", "d", params, Json::Value() );
    return root;
}
Json::Value FakeOp3::run( const Json::Value &params, RSOperatorContext & )
{
    return params["real"];
}
REGISTER_RS_OPERATOR( FakeOp3, "fake:op3" )
} // namespace sicnu::operators
)testsrc";
    OperatorParamScanner scanner( "/nonexistent" );
    const auto results = scanner.scanSource( src, "synthetic3.cpp" );
    REQUIRE( results.size() == 1 );
    REQUIRE( results[0].declaredParams == std::set<std::string>{ "real" } );
    REQUIRE( results[0].unresolved.empty() );
}

TEST_CASE( "Scanner: unresolvable constructs fail loudly, never silently",
           "[contracts9][scanner]" )
{
    const std::string missingRun = R"testsrc(
namespace sicnu::operators {
class GhostOp : public RSOperator {
public:
    std::string name() const override;
    Json::Value schema() const override;
};
Json::Value GhostOp::schema() const
{
    using namespace sicnu::operators::schema;
    Json::Value params;
    params["a"] = makeStringParam( "a", "a" );
    Json::Value root = makeRootSchema( "G", "d", params, Json::Value() );
    return root;
}
// run() inherited — nothing to scan in this file
REGISTER_RS_OPERATOR( GhostOp, "ghost:op" )
} // namespace sicnu::operators
)testsrc";
    OperatorParamScanner scanner( "/nonexistent" );
    auto results = scanner.scanSource( missingRun, "ghost.cpp" );
    REQUIRE( results.size() == 1 );
    REQUIRE_FALSE( results[0].runFound );
    REQUIRE_FALSE( results[0].unresolved.empty() );

    const std::string dynamicKey = R"testsrc(
namespace sicnu::operators {
class DynOp : public RSOperator {
public:
    std::string name() const override;
    Json::Value schema() const override;
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override;
};
Json::Value DynOp::schema() const
{
    using namespace sicnu::operators::schema;
    Json::Value params;
    params["a"] = makeStringParam( "a", "a" );
    Json::Value root = makeRootSchema( "D", "d", params, Json::Value() );
    return root;
}
Json::Value DynOp::run( const Json::Value &params, RSOperatorContext & )
{
    const std::string k = std::string( "a" );
    return params[k];
}
REGISTER_RS_OPERATOR( DynOp, "dyn:op" )
} // namespace sicnu::operators
)testsrc";
    results = scanner.scanSource( dynamicKey, "dyn.cpp" );
    REQUIRE( results.size() == 1 );
    REQUIRE( results[0].unresolved.size() == 1 );
    REQUIRE( results[0].unresolved[0].find( "dynamic key access" ) !=
             std::string::npos );
}

TEST_CASE( "Mutation: deleting a schema declaration is caught on a copy of a "
           "real operator source",
           "[contracts9][mutation]" )
{
    const std::string impl = readFile(
        std::string( kSourceDir ) +
        "/src/operators/io/io_operators.cpp" );
    REQUIRE_FALSE( impl.empty() );

    // The registration lives in io_operators_init.cpp; the synthetic buffer
    // pairs it with the implementation bodies, which is exactly the
    // scanner's cross-file lookup reduced to one buffer.
    const std::string registration =
        "REGISTER_RS_OPERATOR( IoInspectOperator, \"io:inspect\" )\n";
    const std::string original = registration + impl;

    OperatorParamScanner scanner( "/nonexistent" );
    const auto base = scanner.scanSource( original, "io_operators.cpp" );
    const auto inspectIt =
        std::find_if( base.begin(), base.end(), []( const auto &r ) {
            return r.operatorId == "io:inspect";
        } );
    REQUIRE( inspectIt != base.end() );
    REQUIRE( inspectIt->schemaFound );
    REQUIRE( inspectIt->undeclaredReads().empty() );

    // Mutate: remove the includeStatistics declaration from schema(). Match
    // the assignment key rather than a verbatim three-line needle: continuation
    // indentation and argument wrapping are clang-format details, not the
    // semantic declaration this mutation needs to remove.
    const std::string declKey = "params[\"includeStatistics\"]";
    const auto declPos = original.find( declKey );
    REQUIRE( declPos != std::string::npos );
    const auto declEnd = original.find( ';', declPos );
    REQUIRE( declEnd != std::string::npos );
    std::string mutated = original;
    mutated.erase( declPos, declEnd - declPos + 1 );
    REQUIRE( mutated != original );
    const auto after = scanner.scanSource( mutated, "io_operators.cpp" );
    const auto mutatedIt =
        std::find_if( after.begin(), after.end(), []( const auto &r ) {
            return r.operatorId == "io:inspect";
        } );
    REQUIRE( mutatedIt != after.end() );
    // Old (mutated) code must FAIL this projection; the live tree passes.
    REQUIRE( mutatedIt->undeclaredReads() ==
             std::set<std::string>{ "includeStatistics" } );
}

TEST_CASE( "Live tree: implementation reads ⊆ schema declarations for every "
           "registered operator (allow-listed)",
           "[contracts9][live][drift]" )
{
    OperatorParamScanner scanner( kSourceDir );
    const auto results = scanner.scanAll();
    REQUIRE( results.size() >= 100 ); // 141 registrations at the 9.0 baseline

    Matched matched;
    for ( const auto &r : results )
    {
        INFO( "operator: " << r.operatorId << " (" << r.file << ")" );
        // Without the schema body the comparison direction is meaningless —
        // the completeness test owns that failure.
        if ( !r.schemaFound )
            continue;
        for ( const auto &key : r.undeclaredReads() )
        {
            INFO( "undeclared read: '" << key << "'" );
            note( matched, r.operatorId, key );
            CHECK( allowed( kAllowedUndeclaredReads, r.operatorId, key ) );
        }
    }
    checkRot( kAllowedUndeclaredReads, matched, "undeclared" );
}

TEST_CASE( "Live tree: no dead schema parameters (allow-listed)",
           "[contracts9][live][drift]" )
{
    OperatorParamScanner scanner( kSourceDir );
    const auto results = scanner.scanAll();
    Matched matched;
    for ( const auto &r : results )
    {
        INFO( "operator: " << r.operatorId << " (" << r.file << ")" );
        // Without the run body the read set is unreliable — skip the dead
        // direction; the completeness test owns the missing body.
        if ( !r.runFound )
            continue;
        for ( const auto &key : r.deadSchemaParams() )
        {
            INFO( "dead schema param: '" << key << "'" );
            note( matched, r.operatorId, key );
            CHECK( allowed( kAllowedDeadParams, r.operatorId, key ) );
        }
    }
    checkRot( kAllowedDeadParams, matched, "dead" );
}

TEST_CASE( "Live tree: every operator scan is complete (no silent skips)",
           "[contracts9][live][completeness]" )
{
    OperatorParamScanner scanner( kSourceDir );
    const auto results = scanner.scanAll();
    Matched matched;
    for ( const auto &r : results )
    {
        INFO( "operator: " << r.operatorId << " (" << r.file << ")" );
        // A missing schema()/run() body is an unresolved finding of its own
        // (the scanner reports it); both routes must be explicitly
        // allow-listed.
        if ( !r.schemaFound )
        {
            note( matched, r.operatorId, "*" );
            CHECK( allowed( kAllowedUnresolved, r.operatorId, "*" ) );
            continue;
        }
        if ( !r.runFound )
        {
            note( matched, r.operatorId, "*" );
            CHECK( allowed( kAllowedUnresolved, r.operatorId, "*" ) );
            continue;
        }
        if ( !r.unresolved.empty() )
            note( matched, r.operatorId, "*" );
        CHECK( ( r.unresolved.empty() ||
                 allowed( kAllowedUnresolved, r.operatorId, "*" ) ) );
    }
    checkRot( kAllowedUnresolved, matched, "unresolved" );
}

TEST_CASE( "Canonical descriptor: projection, round-trip and single source",
           "[contracts9][descriptor]" )
{
    sicnu::operators::rs::initBuiltinRsOperators();
    const auto names =
        sicnu::operators::RSOperatorRegistry::instance().operatorNames();
    REQUIRE( names.size() >= 100 );

    // listSchemas must agree with per-operator schema() — one source.
    const Json::Value listed =
        sicnu::operators::RSOperatorRegistry::instance().listSchemas();
    REQUIRE( listed.isArray() );
    REQUIRE( listed.size() == names.size() );

    int graded = 0;
    std::vector<std::string> projectionFailures;
    for ( const auto &name : names )
    {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create(
            name );
        REQUIRE( op != nullptr );
        const Json::Value schema = op->schema();

        sicnu::contracts::ContractDescriptor d;
        std::string error;
        INFO( "operator: " << name );
        if ( !sicnu::contracts::ContractDescriptor::fromOperatorSchema(
                 name, schema, d, error ) )
        {
            projectionFailures.push_back( name + ": " + error );
            continue;
        }

        // Round-trip through the canonical form.
        Json::Reader reader;
        Json::Value canonicalJson;
        Json::StreamWriterBuilder wb;
        wb["indentation"] = "";
        const std::string canonicalStr = Json::writeString( wb, d.toJson() );
        REQUIRE( reader.parse( canonicalStr, canonicalJson ) );
        sicnu::contracts::ContractDescriptor back;
        std::string backError;
        REQUIRE( sicnu::contracts::ContractDescriptor::fromCanonicalJson(
            canonicalJson, back, backError ) );
        CHECK( back.paramNames() == d.paramNames() );
        CHECK( back.requiredParams == d.requiredParams );
        CHECK( back.title == d.title );
        CHECK( back.id == d.id );

        // ADR 0124 determinism grades: adoption is partial on master (16
        // stamp sites). Enforceable contract today: a stamped grade must be
        // one of the two legal values; coverage is tracked monotonically.
        if ( d.determinismGrade == "bit-exact" ||
             d.determinismGrade == "tolerance" )
            ++graded;
        else
            CHECK( d.determinismGrade.empty() );

        // Every param must have a type (help projections consume it).
        for ( const auto &p : d.params )
            CHECK_FALSE( p.type.empty() );
    }
    for ( const auto &f : projectionFailures )
        WARN( "projection failure: " << f ); // INFO dies with the loop body
    CHECK( projectionFailures.empty() );
    // ADR 0124 determinism grades: adoption is partial on master (only some
    // operators stamp the grade). The enforceable contract today: a stamped
    // grade must be one of the two legal values. Coverage is re-checked to
    // stay monotone — lowering it without an ADR update fails here.
    INFO( "graded operators: " << graded << " of " << names.size() );
    CHECK( graded >= 8 );
}

TEST_CASE( "Canonical output metadata survives serialization and replay", "[contracts9][output-metadata]" )
{
    Json::Value schema( Json::objectValue );
    schema["properties"] = Json::Value( Json::objectValue );
    auto &bands = schema["outputs"]["bands"];
    bands["type"] = "integer";
    bands["description"] = "Output band count";
    bands["default"] = 2;
    bands["minimum"] = 1;
    bands["maximum"] = 3;
    bands["enum"] = Json::Value( Json::arrayValue );
    for ( int value : { 1, 2, 3 } ) bands["enum"].append( value );
    auto &metadata = schema["outputs"]["metadata"];
    metadata["type"] = "object";
    metadata["default"]["source"] = "known";
    metadata["default"]["valid"] = true;

    sicnu::contracts::ContractDescriptor original;
    std::string error;
    REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema( "rs:test_outputs", schema, original, error ) );
    REQUIRE( original.outputs.size() == 2 );
    Json::StreamWriterBuilder writer;
    Json::Reader reader;
    Json::Value wire;
    REQUIRE( reader.parse( Json::writeString( writer, original.toJson() ), wire ) );
    sicnu::contracts::ContractDescriptor replay;
    REQUIRE( sicnu::contracts::ContractDescriptor::fromCanonicalJson( wire, replay, error ) );
    REQUIRE( replay.outputs.size() == 2 );
    const auto &actual = replay.outputs.front();
    CHECK( actual.name == "bands" );
    CHECK( actual.type == "integer" );
    CHECK( actual.description == "Output band count" );
    CHECK( actual.hasDefault );
    CHECK( actual.defaultValue == "2" );
    CHECK( actual.hasRange );
    CHECK( actual.minimum == 1 );
    CHECK( actual.maximum == 3 );
    CHECK( actual.enumValues == std::vector<std::string>{ "1", "2", "3" } );
    CHECK( replay.outputs.back().hasDefault );
    Json::Value defaultObject;
    REQUIRE( reader.parse( replay.outputs.back().defaultValue, defaultObject ) );
    CHECK( defaultObject == schema["outputs"]["metadata"]["default"] );
    CHECK( replay.toJson() == original.toJson() );
}
