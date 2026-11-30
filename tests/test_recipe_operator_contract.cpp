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
 * What it checks, per step:
 *   1. the operator id exists in the live registry
 *   2. every parameter NAME the step passes exists in the operator schema
 *   3. every LITERAL string value for an enum-typed param is in the vocabulary
 *
 * What it deliberately does NOT check:
 *   - `$`-templated values ("$params.speckle", "$outputs.x"). Those are
 *     substituted at instantiation time from the caller's bindings; the recipe
 *     is deferring the choice on purpose, and rejecting them here would flag
 *     every parameterised recipe. Validating the CALLER's value is a separate
 *     gate (instantiate + execute), not this one.
 *
 * Baseline ratchet: the violations above are real and tracked, but fixing them
 * correctly needs semantic decisions (see below), not a blind rename. So the
 * gate asserts the count does not EXCEED the documented baseline. Each fix
 * lowers the number; nothing can raise it. That keeps the build green today
 * while making the whole class impossible to grow.
 *
 * Why not just rename the values:
 *   - band_role="ndvi" is not a typo. The recipe's step 1 computes an NDVI
 *     series via rs:temporal_index_series, but steps 2..n still point at the
 *     raw $collection and ask for band_role "ndvi" — which the operator's enum
 *     (blue/green/red/red_edge/nir/swir1/swir2) rejects. Renaming to "nir"
 *     would silently turn "NDVI phenology" into "NIR phenology": a science
 *     change dressed up as a fix. The operators only accept collection+band_role
 *     and cannot consume a derived index raster, so the real fix is an operator
 *     change (accept a precomputed series), tracked separately.
 *   - cleanup="majority" and method="lee_sigma" likewise name real filters that
 *     the current vocabularies simply do not offer; substituting "open" or
 *     "refined_lee" changes the output.
 ***************************************************************************/
#include "agent/harness/recipe_catalog.h"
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

/// Collects every literal (non-templated) string parameter of a step.
std::vector<std::pair<std::string, std::string>> literalParams( const Json::Value &step )
{
    std::vector<std::pair<std::string, std::string>> out;
    const Json::Value &params = step.get( "params", Json::Value() );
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
        for ( const auto &step : recipe.get( "steps", Json::Value( Json::arrayValue ) ) )
        {
            const std::string stepId = step.get( "id", "?" ).asString();
            const std::string operatorId = step.get( "operator_id", "" ).asString();
            if ( operatorId.empty() )
                continue;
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

            for ( const auto &[param, value] : literalParams( step ) )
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

    // Baseline ratchet. See the file header for why these are tracked rather
    // than renamed: each needs a semantic decision, and a blind rename would
    // silently change the science.
    //
    // Lower this number as fixes land. Raising it requires an explicit,
    // reviewed decision.
    const std::size_t kBaseline = 18;
    CHECK( violations.size() <= kBaseline );

    // The composition of the baseline is pinned too, so a fix that swaps one
    // kind of violation for another cannot silently stay under the cap.
    // All 18 remaining are out_of_vocabulary (the band_role/method families
    // that need a semantic decision); unknown_param and unknown_operator are
    // both at zero — the one unknown_param (flood-mapping passing "filter"
    // where rs:sar_speckle declares "method") is fixed in this change.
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
    CHECK( outOfVocabulary <= 18 );
    CHECK( unknownParam == 0 );
    CHECK( unknownOperator == 0 );
}
