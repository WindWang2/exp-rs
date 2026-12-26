/***************************************************************************
 * test_recipe_operator_contract.cpp — recipe → operator schema gate
 *
 * Every step of every harness recipe names an operator and a parameter bag.
 * Until now nothing checked that bag against the operator's live schema, so a
 * value outside the operator's enum vocabulary shipped silently and only
 * failed at RUN time — with a typed InvalidEnumValue the user sees as "the
 * recipe is broken", and no test anywhere pointing at the recipe.
 *
 * That is exactly how the 2026-11-28 review found 36 literal out-of-vocabulary
 * sites across 20 recipes (rs:threshold_raster cleanup="majority" ×18,
 * rs:sar_speckle method="lee_sigma" ×3, band_role="ndvi"/"nbr"/"evi"/… ×13,
 * plus rs:feature_normalize method="standardize" and
 * rs:contrast_stretch method="percentile").
 *
 * This gate binds recipes to the LIVE registry — not to the capability
 * sidecars. The sidecars are a projection and can themselves drift (the review
 * noted one such case); the operator's own schema() is the authority the
 * runtime actually enforces via getEnum().
 *
 * What it checks, per step (and per preset override of that step):
 *   1. the operator id exists in the live registry
 *   2. every parameter NAME the step passes exists in the operator schema
 *   3. every LITERAL string value for an enum-typed param is in the vocabulary
 *
 * The same three checks apply to `params_when_skipped` (executed when the
 * step's when_param is absent) and to every preset `step_params` override.
 * A preset that names a step id the recipe does not declare is a violation.
 *
 * What it deliberately does NOT check:
 *   - `$`-templated values ("$params.speckle", "$outputs.x"). Those are
 *     substituted at instantiation time from the caller's bindings; the recipe
 *     is deferring the choice on purpose, and rejecting them here would flag
 *     every parameterised recipe. Validating the CALLER's value is a separate
 *     gate (instantiate + execute), not this one.
 *
 * Derived temporal input (#2236): recipes that compute an index series feed
 * that declared output into downstream operators via `input`. Temporal input
 * parsing accepts the stacked raster only when every band carries acquisition
 * metadata; physical-band QA and scale/offset are not re-applied. The gate now
 * requires zero violations rather than carrying a baseline.
 *
 * The two non-temporal baseline entries now use the verified equivalent
 * vocabulary: feature_normalize "zscore" is the implemented (v-mean)/std
 * definition of standardize; contrast_stretch "percent_clip" with
 * clipPercent=2 is the requested 2%-per-tail percentile stretch.
 ***************************************************************************/
#include "agent/harness/recipe_catalog.h"
#include "agent/harness/harness_error.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/algorithms/temporal/temporal_collection.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <gdal_priv.h>
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_registry.h"

#include <catch2/catch_test_macros.hpp>

#include <iostream>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace
{

struct Violation
{
    std::string recipe;
    std::string step;
    std::string operatorId;
    std::string param;
    std::string value;
    std::string kind; // unknown_operator | unknown_param | out_of_vocabulary
};

bool isTemplated( const std::string &value )
{
    return !value.empty() && value[0] == '$';
}

/// Step-level keys that are NOT operator parameters. `verification` in
/// particular sits beside `params` and declares what the harness should check
/// about the step's OUTPUT — treating it as a parameter would flag every
/// recipe that declares one.
const std::set<std::string> &stepLevelKeys()
{
    static const std::set<std::string> keys = {
        "id", "operator_id", "params", "verification", "when_slot", "when_param",
        "params_when_skipped", "depends_on", "notes", "description", "title",
    };
    return keys;
}

/// Collects every literal (non-templated) string in an operator parameter bag.
std::vector<std::pair<std::string, std::string>> literalParamsFrom( const Json::Value &params )
{
    std::vector<std::pair<std::string, std::string>> out;
    if ( !params.isObject() )
        return out;
    for ( const auto &key : params.getMemberNames() )
    {
        if ( stepLevelKeys().count( key ) )
            continue;
        const Json::Value &v = params[key];
        if ( v.isString() && !isTemplated( v.asString() ) )
            out.emplace_back( key, v.asString() );
    }
    return out;
}

/// Collects every literal (non-templated) string parameter of a step.
std::vector<std::pair<std::string, std::string>> literalParams( const Json::Value &step )
{
    return literalParamsFrom( step.get( "params", Json::Value() ) );
}

} // namespace

TEST_CASE( "recipe steps name live operators with in-vocabulary literal params",
           "[harness][recipes][contract]" )
{
    using sicnu::operators::RSOperatorRegistry;

    sicnu::agent::harness::RecipeCatalog &catalog =
        sicnu::agent::harness::RecipeCatalog::instance();
    catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
    const int loaded = catalog.reload();
    REQUIRE( loaded > 0 );
    // TE-16-F03: a corrupt / oversize / wrong-version / bad-id shipped recipe
    // is written into loadProblems() while reload() continues with the rest —
    // checking only loaded > 0 silently accepted partial catalogs.
    CHECK( catalog.loadProblems().empty() );

    // Live schemas, keyed by operator id. Created once; the registry is a
    // process-wide singleton and schema() is pure.
    std::map<std::string, Json::Value> schemas;
    for ( const auto &name : RSOperatorRegistry::instance().operatorNames() )
    {
        auto instance = RSOperatorRegistry::instance().create( name );
        if ( instance )
            schemas[name] = instance->schema();
    }
    REQUIRE_FALSE( schemas.empty() );

    const Json::Value summaries = catalog.listRecipes();
    REQUIRE( summaries.isArray() );
    REQUIRE_FALSE( summaries.empty() );

    std::vector<Violation> violations;
    int stepsChecked = 0;
    for ( const auto &summary : summaries )
    {
        const std::string recipeId = summary.get( "recipe_id", "" ).asString();
        const Json::Value recipe = catalog.recipe( recipeId );
        if ( !recipe.isObject() )
        {
            // A recipe that will not load is a different (louder) failure; the
            // catalog already refuses it. Not this gate's business.
            continue;
        }
        std::map<std::string, std::string> stepOperators;
        for ( const auto &step : recipe.get( "steps", Json::Value( Json::arrayValue ) ) )
        {
            const std::string stepId = step.get( "id", "?" ).asString();
            const std::string operatorId = step.get( "operator_id", "" ).asString();
            if ( operatorId.empty() )
                continue;
            stepOperators[stepId] = operatorId;
            ++stepsChecked;

            const auto schemaIt = schemas.find( operatorId );
            if ( schemaIt == schemas.end() )
            {
                violations.push_back( { recipeId, stepId, operatorId, "", "",
                                        "unknown_operator" } );
                continue;
            }
            const Json::Value properties =
                schemaIt->second.get( "properties", Json::Value() );

            auto checkLiterals = [&]( const std::vector<std::pair<std::string, std::string>> &literals ) {
                for ( const auto &[param, value] : literals )
                {
                    if ( !properties.isMember( param ) )
                    {
                        violations.push_back( { recipeId, stepId, operatorId, param, value,
                                                "unknown_param" } );
                        continue;
                    }
                    const Json::Value &spec = properties[param];
                    // Only enum-typed params carry a vocabulary to violate.
                    if ( !spec.isObject() || !spec.isMember( "enum" ) )
                        continue;
                    bool allowed = false;
                    for ( const auto &candidate : spec["enum"] )
                    {
                        if ( candidate.asString() == value )
                        {
                            allowed = true;
                            break;
                        }
                    }
                    if ( !allowed )
                        violations.push_back( { recipeId, stepId, operatorId, param, value,
                                                "out_of_vocabulary" } );
                }
            };
            checkLiterals( literalParams( step ) );
            // params_when_skipped is the bag used when the step's when_param
            // is absent. It is still executed, so it has the same vocabulary.
            if ( step.isMember( "params_when_skipped" ) )
                checkLiterals( literalParamsFrom( step["params_when_skipped"] ) );
        }

        // Preset step_params override the step bag at instantiation. A value
        // that is illegal for the step's operator fails the same way.
        const Json::Value &presets = recipe.get( "presets", Json::Value() );
        if ( !presets.isObject() )
            continue;
        for ( const auto &presetName : presets.getMemberNames() )
        {
            const Json::Value &preset = presets[presetName];
            if ( !preset.isObject() || !preset.isMember( "step_params" ) )
                continue;
            const Json::Value &stepParams = preset["step_params"];
            if ( !stepParams.isObject() )
                continue;
            for ( const auto &stepId : stepParams.getMemberNames() )
            {
                const auto opIt = stepOperators.find( stepId );
                if ( opIt == stepOperators.end() )
                {
                    violations.push_back( { recipeId, stepId, "", presetName, "",
                                            "unknown_step" } );
                    continue;
                }
                const std::string &operatorId = opIt->second;
                const auto schemaIt = schemas.find( operatorId );
                if ( schemaIt == schemas.end() )
                    continue; // already reported on the step itself
                const Json::Value properties =
                    schemaIt->second.get( "properties", Json::Value() );
                const std::string where = stepId + "@" + presetName;
                for ( const auto &[param, value] : literalParamsFrom( stepParams[stepId] ) )
                {
                    if ( !properties.isMember( param ) )
                    {
                        violations.push_back( { recipeId, where, operatorId, param, value,
                                                "unknown_param" } );
                        continue;
                    }
                    const Json::Value &spec = properties[param];
                    if ( !spec.isObject() || !spec.isMember( "enum" ) )
                        continue;
                    bool allowed = false;
                    for ( const auto &candidate : spec["enum"] )
                    {
                        if ( candidate.asString() == value )
                        {
                            allowed = true;
                            break;
                        }
                    }
                    if ( !allowed )
                        violations.push_back( { recipeId, where, operatorId, param, value,
                                                "out_of_vocabulary" } );
                }
            }
        }
    }

    // Sanity: the gate must actually be looking at something. A vacuous gate
    // (zero steps) would pass no matter what the recipes say.
    CHECK( stepsChecked > 50 );

    // Report every violation with enough context to fix it. Printed (not just
    // INFO) so a developer running the gate sees the whole list without
    // needing a failing assertion to surface it.
    for ( const auto &v : violations )
    {
        std::cout << "VIOLATION [" << v.kind << "] recipe=" << v.recipe
                  << " step=" << v.step << " op=" << v.operatorId
                  << " param=" << v.param << " value=" << v.value << "\n";
        INFO( "recipe " << v.recipe << " step " << v.step << " (" << v.operatorId
                        << ") param " << v.param << " = " << v.value << " ["
                        << v.kind << "]" );
    }

    // #2236: derived temporal stacks eliminate the former band_role baseline.
    // No remaining literal may drift from the live operator schema.
    CHECK( violations.empty() );
    std::size_t outOfVocabulary = 0;
    std::size_t unknownParam = 0;
    std::size_t unknownOperator = 0;
    for ( const auto &v : violations )
    {
        if ( v.kind == "out_of_vocabulary" )
            ++outOfVocabulary;
        else if ( v.kind == "unknown_param" )
            ++unknownParam;
        else
            ++unknownOperator;
    }
    CHECK( outOfVocabulary == 0 );
    CHECK( unknownParam == 0 );
    CHECK( unknownOperator == 0 );
}


TEST_CASE( "temporal recipes declare and chain their derived index outputs",
           "[harness][recipes][contract][2236]" )
{
    using sicnu::agent::harness::RecipeCatalog;
    RecipeCatalog &catalog = RecipeCatalog::instance();
    catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
    REQUIRE( catalog.reload() > 0 );
    const char *ids[] = {
        "harness.temporal_ndvi_phenology", "harness.temporal_ndvi_phenology_whittaker",
        "harness.temporal_double_cropping", "harness.temporal_evi_season",
        "harness.temporal_forest_disturbance", "harness.temporal_urban_growth",
        "harness.temporal_vegetation_anomaly", "harness.temporal_water_seasonal"
    };
    for ( const char *id : ids )
    {
        INFO( id );
        const Json::Value recipe = catalog.recipe( id );
        std::map<std::string, std::string> producers;
        std::map<std::string, size_t> stepOrder;
        const Json::Value &steps = recipe["steps"];
        for ( size_t i = 0; i < steps.size(); ++i )
            stepOrder[steps[static_cast<Json::ArrayIndex>( i )]["id"].asString()] = i;
        for ( const auto &output : recipe["outputs"] )
            producers[output["name"].asString()] = output["from_step"].asString();
        for ( const auto &step : steps )
        {
            const Json::Value &params = step["params"];
            if ( !params.isMember( "input" ) )
                continue;
            const std::string ref = params["input"].asString();
            REQUIRE( ref.rfind( "$outputs.", 0 ) == 0 );
            const std::string name = ref.substr( 9 );
            REQUIRE( producers.count( name ) == 1 );
            // Every derived input must come from an EARLIER step, not merely
            // from one of two hard-coded producer names. This also covers
            // downstream screens (e.g. anomaly -> threshold_raster).
            REQUIRE( stepOrder.count( producers.at( name ) ) == 1 );
            CHECK( stepOrder.at( producers.at( name ) ) <
                   stepOrder.at( step["id"].asString() ) );
            CHECK_FALSE( params.isMember( "collection" ) );
            CHECK_FALSE( params.isMember( "band_role" ) );
        }
    }
}

TEST_CASE( "instantiated NDVI phenology recipe executes as a real derived chain",
           "[harness][recipes][contract][2236]" )
{
    static int argc = 1;
    static char arg0[] = "test_recipe_operator_contract";
    static char *argv[] = { arg0, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( argc, argv );
    // This test creates GeoTIFF fixtures directly; the Catch2 binary does not
    // link a GDAL-initialising main, so register drivers before GDALCreate.
    GDALAllRegister();
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    sicnu::temporal::TemporalCollection collection;
    for ( int i = 0; i < 4; ++i )
    {
        const QString path = tmp.filePath( QString( "scene%1.tif" ).arg( i ) );
        GDALDatasetH ds = GDALCreate( GDALGetDriverByName( "GTiff" ),
                                      path.toUtf8().constData(), 1, 1, 2,
                                      GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        const float red = 0.2f + 0.1f * i;
        const float nir = 0.6f + 0.1f * i;
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 1, 1,
                      const_cast<float *>( &red ), 1, 1, GDT_Float32, 0, 0 );
        GDALRasterIO( GDALGetRasterBand( ds, 2 ), GF_Write, 0, 0, 1, 1,
                      const_cast<float *>( &nir ), 1, 1, GDT_Float32, 0, 0 );
        GDALSetMetadataItem( GDALGetRasterBand( ds, 1 ), "SICNU_BAND_ROLE", "red", nullptr );
        GDALSetMetadataItem( GDALGetRasterBand( ds, 2 ), "SICNU_BAND_ROLE", "nir", nullptr );
        GDALSetMetadataItem( ds, "SICNU_ACQUISITION_DATE",
                             QString( "2025-04-%1" ).arg( i + 1, 2, 10, QChar( '0' ) ).toUtf8().constData(), nullptr );
        GDALClose( ds );
        sicnu::temporal::TemporalSceneRef scene;
        scene.path = path;
        scene.time = sicnu::temporal::parseAcquisitionTime(
            QString( "2025-04-%1" ).arg( i + 1, 2, 10, QChar( '0' ) ) );
        scene.originalIndex = i;
        collection.scenes().append( scene );
    }
    const QString descriptor = tmp.filePath( "collection.json" );
    REQUIRE( collection.save( descriptor ) );

    sicnu::agent::harness::RecipeCatalog &catalog =
        sicnu::agent::harness::RecipeCatalog::instance();
    catalog.setDirectory( std::string( CMAKE_SOURCE_DIR ) + "/data/agent/recipes" );
    REQUIRE( catalog.reload() > 0 );
    Json::Value bindings( Json::objectValue );
    bindings["slots"]["collection"] = descriptor.toStdString();
    bindings["output_dir"] = tmp.path().toStdString();
    sicnu::agent::harness::HarnessError harnessError;
    const Json::Value plan = catalog.instantiateRecipe(
        "harness.temporal_ndvi_phenology", bindings, harnessError );
    REQUIRE( plan.isObject() );
    REQUIRE( plan["steps"].size() == 4 );
    std::map<std::string, std::string> stepOutputs;
    const std::map<std::string, std::string> expectedProducers = {
        { "smooth", "series" }, { "phenology", "smooth" }, { "summary", "smooth" }
    };
    for ( const auto &step : plan["steps"] )
    {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create(
            step["operator_id"].asString() );
        REQUIRE( op != nullptr );
        sicnu::operators::RSOperatorContext context;
        const Json::Value result = op->run( step["params"], context );
        const std::string output = result["output"].asString();
        REQUIRE( QFile::exists( QString::fromStdString( output ) ) );
        const auto expected = expectedProducers.find( step["id"].asString() );
        if ( expected != expectedProducers.end() )
        {
            REQUIRE( stepOutputs.count( expected->second ) == 1 );
            CHECK( step["params"]["input"].asString() == stepOutputs.at( expected->second ) );
        }
        stepOutputs[step["id"].asString()] = output;
    }
    REQUIRE( stepOutputs.size() == 4 );
}
