// src/science_context/agent_adapter.cpp
#include "science_context/agent_adapter.h"
#include "science_context/capability_router.h"
#include "science_context/recipe_router.h"

#include "science_context/observed_state.h"
#include "recipes/recipe_registry.h"
#include "scientific_state/asset_state_json.h"

#include <algorithm>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace sicnu::science_context::agent_adapter {

using ::sicnu::science_context::CapabilityQuery;
using ::sicnu::science_context::routeCapabilities;
using ::sicnu::science_context::RecipeQuery;
using ::sicnu::science_context::AssetResolveRequest;
using ::sicnu::science_context::AssetResolveResult;
using ::sicnu::science_context::AssetStateProvider;
using ::sicnu::science_context::contentSourceToString;
using ::sicnu::science_context::evidenceBucketToString;
using ::sicnu::science_context::observedStateFromPassport;
using ::sicnu::science_context::bundleToJson;
using ::sicnu::science_context::planningContextToCompileRequest;
using ::sicnu::science_context::kBundleSchemaId;
using ::sicnu::science_context::SynthesizeRequest;

namespace {

std::mutex gBrokerMutex;
ScienceContextBroker *gTestBroker = nullptr;

/// Process-default broker. Wired to the real recipe authority on first use:
/// the registry (only store) reloads from the default pack directory and the
/// router becomes a bounded projection of it. Capability facts stay
/// builtin/degraded until the embedding layer installs a CapabilityFactsLookup.
ScienceContextBroker &defaultBroker()
{
    static ScienceContextBroker broker = [] {
        ScienceContextBroker b;
        static sicnu::recipes::ScientificRecipeRegistry registry;
        b.setRecipeRegistry( &registry );
        b.refreshRecipes();
        return b;
    }();
    return broker;
}

Json::Value recipeSourceInfoToJson( const RecipeSourceInfo &info )
{
    Json::Value o( Json::objectValue );
    switch ( info.mode )
    {
        case RecipeSourceMode::LiveAuthority:
            o["source"] = "live_authority";
            break;
        case RecipeSourceMode::InlineInput:
            o["source"] = "inline_input";
            break;
        case RecipeSourceMode::None:
            o["source"] = "unavailable";
            break;
    }
    o["authority"] = info.authority;
    o["revision"] = Json::UInt64( info.revision );
    o["registry_status"] = info.registryStatus;
    o["registry_problems"] = info.registryProblems;
    return o;
}

Json::Value requireObject( const Json::Value &args )
{
    if ( !args.isObject() )
        throw std::runtime_error( "arguments must be a JSON object" );
    return args;
}

std::string safeString( const Json::Value &v, const std::string &key, const std::string &fallback = {} )
{
    if ( v.isObject() && v.isMember( key ) && v[key].isString() )
        return v[key].asString();
    return fallback;
}

bool safeBool( const Json::Value &v, const std::string &key, bool fallback = false )
{
    if ( v.isObject() && v.isMember( key ) && v[key].isBool() )
        return v[key].asBool();
    return fallback;
}

int safeInt( const Json::Value &v, const std::string &key, int fallback = 0 )
{
    if ( v.isObject() && v.isMember( key ) && v[key].isInt() )
        return v[key].asInt();
    return fallback;
}

sicnu::state::RemoteSensingAssetState passportFromArgs( const Json::Value &args )
{
    sicnu::state::RemoteSensingAssetState state;
    if ( args.isMember( "passport" ) )
    {
        sicnu::state::AssetStateError err;
        if ( !sicnu::state::assetStateFromJson( args["passport"], state, err ) )
            throw std::runtime_error( "passport_invalid:" + err.message );
        return state;
    }
    if ( args.isMember( "passport_json" ) && args["passport_json"].isString() )
    {
        sicnu::state::AssetStateError err;
        if ( !sicnu::state::assetStateFromJson( args["passport_json"].asString(), state, err ) )
            throw std::runtime_error( "passport_invalid:" + err.message );
        return state;
    }
    throw std::runtime_error( "passport_or_passport_json_required" );
}

} // namespace

ScienceContextBroker &sharedBroker()
{
    std::lock_guard<std::mutex> lock( gBrokerMutex );
    if ( gTestBroker )
        return *gTestBroker;
    return defaultBroker();
}

void setSharedBrokerForTest( ScienceContextBroker *broker )
{
    std::lock_guard<std::mutex> lock( gBrokerMutex );
    gTestBroker = broker;
}

ScopedSharedBrokerOverride::ScopedSharedBrokerOverride( ScienceContextBroker *broker )
{
    std::lock_guard<std::mutex> lock( gBrokerMutex );
    mPrevious = gTestBroker;
    gTestBroker = broker;
}

ScopedSharedBrokerOverride::~ScopedSharedBrokerOverride()
{
    std::lock_guard<std::mutex> lock( gBrokerMutex );
    gTestBroker = mPrevious;
}

Json::Value scientificContext( const Json::Value &argsIn )
{
    const Json::Value args = requireObject( argsIn );
    SynthesizeRequest req;
    req.goal = safeString( args, "goal" );
    req.intent = safeString( args, "intent" );
    if ( args.isMember( "asset_keys" ) && args["asset_keys"].isArray() )
    {
        for ( const auto &k : args["asset_keys"] )
        {
            if ( k.isString() )
                req.assetKeys.push_back( k.asString() );
        }
    }
    if ( args.isMember( "asset_id" ) && args["asset_id"].isString() &&
         !args["asset_id"].asString().empty() )
        req.assetKeys.push_back( args["asset_id"].asString() );
    if ( args.isMember( "passport" ) || args.isMember( "passport_json" ) )
        req.passports.push_back( passportFromArgs( args ) );
    if ( args.isMember( "passports" ) && args["passports"].isArray() )
    {
        for ( const auto &p : args["passports"] )
        {
            sicnu::state::RemoteSensingAssetState state;
            sicnu::state::AssetStateError err;
            if ( !sicnu::state::assetStateFromJson( p, state, err ) )
                throw std::runtime_error( "passport_invalid:" + err.message );
            req.passports.push_back( state );
        }
    }
    req.constraints.autonomyLevel = safeString( args, "autonomy_level", "L2" );
    req.constraints.offline = safeBool( args, "offline", false );
    if ( args.isMember( "max_bytes" ) && args["max_bytes"].isInt() )
        req.budget.maxBytes = std::max( 0, args["max_bytes"].asInt() );
    if ( args.isMember( "max_recipes" ) && args["max_recipes"].isInt() )
        req.budget.maxRecipes = std::max( 0, args["max_recipes"].asInt() );
    req.useCache = safeBool( args, "use_cache", true );

    auto result = sharedBroker().synthesize( req );
    Json::Value out = bundleToJson( result.bundle );
    out["cache_hit"] = result.cacheHit;
    out["planning_context"] = planningContextToCompileRequest( result.planning );
    out["counts"] = Json::objectValue;
    out["counts"]["assets"] = static_cast<int>( result.bundle.assets.size() );
    out["counts"]["capabilities"] = static_cast<int>( result.bundle.capabilities.size() );
    out["counts"]["recipes"] = static_cast<int>( result.bundle.recipes.size() );
    out["counts"]["open_questions"] = static_cast<int>( result.bundle.openQuestions.size() );
    out["truncated"] = result.bundle.truncation.truncated;
    return out;
}

Json::Value scientificCapabilities( const Json::Value &argsIn )
{
    const Json::Value args = requireObject( argsIn );
    CapabilityQuery q;
    q.goal = safeString( args, "goal" );
    q.intent = safeString( args, "intent" );
    // Route through the same capability authority the broker uses — without
    // this the tool would silently run on the builtin fallback table. The
    // snapshot is held for the whole call: routing must not dereference
    // broker storage after the lock, and an authority reinstall mid-call must
    // not swap the projection underneath it (#1505 review P1).
    const std::shared_ptr<const CapabilityFactsLookup> factsSnapshot =
        sharedBroker().capabilityFacts();
    q.facts = factsSnapshot.get();
    if ( args.isMember( "passport" ) || args.isMember( "passport_json" ) )
    {
        auto state = passportFromArgs( args );
        q.observedState = observedStateFromPassport( state );
    }
    else if ( args.isMember( "observed_state" ) )
        q.observedState = args["observed_state"];
    q.constraints.autonomyLevel = safeString( args, "autonomy_level", "L2" );
    const int requestedLimit = safeInt( args, "limit", 8 );
    // Route once without the presentation cap so truncation is measured, not
    // hard-coded. Positive limits are applied below; non-positive limits keep
    // routeCapabilities' existing uncapped semantics.
    // Router treats non-positive as "default cap", not "uncapped": ask for
    // one more than the presentation limit so truncation stays measurable,
    // otherwise requests above the router default silently capped early.
    q.limit = requestedLimit > 0 ? requestedLimit + 1 : 0;
    auto routed = routeCapabilities( q );
    bool capabilitiesTruncated = false;
    if ( requestedLimit > 0 && static_cast<int>( routed.entries.size() ) > requestedLimit )
    {
        routed.entries.resize( static_cast<std::size_t>( requestedLimit ) );
        capabilitiesTruncated = true;
    }
    Json::Value out( Json::objectValue );
    out["intent"] = routed.intent;
    out["intent_status"] = routed.intentStatus;
    Json::Value entries( Json::arrayValue );
    for ( const auto &e : routed.entries )
    {
        Json::Value o( Json::objectValue );
        o["capability_id"] = e.capabilityId;
        o["intent"] = e.intent;
        o["status"] = e.status;
        o["score"] = e.score;
        Json::Value reasons( Json::arrayValue );
        for ( const auto &r : e.reasons )
            reasons.append( r );
        o["reasons"] = reasons;
        Json::Value prep( Json::arrayValue );
        for ( const auto &p : e.prepActions )
            prep.append( p );
        o["prep_actions"] = prep;
        o["structural_only"] = e.structuralOnly;
        entries.append( o );
    }
    out["capabilities"] = entries;
    Json::Value qs( Json::arrayValue );
    for ( const auto &qtext : routed.openQuestions )
        qs.append( qtext );
    out["open_questions"] = qs;
    out["truncated"] = capabilitiesTruncated;
    out["counts"] = Json::objectValue;
    out["counts"]["capabilities"] = static_cast<int>( routed.entries.size() );
    Json::Value sources( Json::objectValue );
    Json::Value capsSource( Json::objectValue );
    capsSource["source"] = routed.factsFromAuthority ? "live_authority" : "builtin_fallback";
    capsSource["authority"] = routed.factsAuthority;
    capsSource["revision"] = Json::UInt64( routed.factsRevision );
    capsSource["degraded"] = !routed.factsFromAuthority || routed.presenceUnknown;
    sources["capabilities"] = capsSource;
    out["sources"] = sources;
    return out;
}

Json::Value dataAssetPassport( const Json::Value &argsIn )
{
    const Json::Value args = requireObject( argsIn );
    std::string assetKey = safeString( args, "asset_id" );
    if ( assetKey.empty() )
        assetKey = safeString( args, "asset_key" );
    AssetResolveResult resolved;
    bool inlinePassport = false;
    if ( args.isMember( "passport" ) || args.isMember( "passport_json" ) )
    {
        auto state = passportFromArgs( args );
        resolved.ok = true;
        resolved.state = state;
        resolved.summary = AssetStateProvider::summarize( state );
        inlinePassport = true;
    }
    else
    {
        if ( assetKey.empty() )
            throw std::runtime_error( "asset_id_required" );
        AssetResolveRequest req;
        req.assetKey = assetKey;
        resolved = sharedBroker().assets().resolve( req );
        if ( !resolved.ok )
            throw std::runtime_error( resolved.error +
                                      ( resolved.errorDetail.empty()
                                            ? std::string()
                                            : ":" + resolved.errorDetail ) );
    }

    Json::Value out( Json::objectValue );
    out["asset_id"] = resolved.summary.assetId;
    out["revision"] = resolved.summary.revision;
    out["display_name"] = resolved.summary.displayName;
    out["modality"] = resolved.summary.modality;
    out["radiometric_unit"] = resolved.summary.radiometricUnit;
    out["crs_authid"] = resolved.summary.crsAuthid;
    Json::Value roles( Json::arrayValue );
    for ( const auto &r : resolved.summary.bandRoles )
        roles.append( r );
    out["band_roles"] = roles;
    out["evidence"] = evidenceBucketToString( resolved.summary.evidence );
    out["path_hint"] = resolved.summary.pathHint;
    // Provenance follows the actual resolution path, never a fixed label.
    if ( inlinePassport )
        out["source"] = contentSourceToString( ::sicnu::science_context::ContentSource::InlineInput );
    else if ( sharedBroker().assets().hasResolver() )
        out["source"] = contentSourceToString( ::sicnu::science_context::ContentSource::LiveAuthority );
    else
        out["source"] = contentSourceToString( ::sicnu::science_context::ContentSource::Unavailable );
    out["observed_state"] = observedStateFromPassport( resolved.state );
    if ( safeBool( args, "include_full", false ) )
        out["passport"] = sicnu::state::assetStateToJson( resolved.state );
    out["truncated"] = false;
    return out;
}

Json::Value recipeSearch( const Json::Value &argsIn )
{
    const Json::Value args = requireObject( argsIn );
    RecipeQuery q;
    q.intent = safeString( args, "intent" );
    q.modality = safeString( args, "modality" );
    q.text = safeString( args, "text" );
    if ( q.text.empty() )
        q.text = safeString( args, "goal" );
    q.limit = safeInt( args, "limit", 5 );
    if ( args.isMember( "observed_state" ) )
        q.observedState = args["observed_state"];
    else if ( args.isMember( "passport" ) || args.isMember( "passport_json" ) )
        q.observedState = observedStateFromPassport( passportFromArgs( args ) );

    auto hits = sharedBroker().recipes().search( q );
    Json::Value out( Json::objectValue );
    Json::Value arr( Json::arrayValue );
    for ( const auto &h : hits.hits )
    {
        Json::Value o( Json::objectValue );
        o["recipe_id"] = h.recipeId;
        o["title"] = h.title;
        o["intent"] = h.intent;
        o["modality"] = h.modality;
        o["score"] = h.score;
        o["stage_count"] = h.stageCount;
        o["has_human_only"] = h.hasHumanOnly;
        o["has_verifier_hooks"] = h.hasVerifierHooks;
        Json::Value matched( Json::arrayValue );
        for ( const auto &m : h.matched )
            matched.append( m );
        o["matched"] = matched;
        arr.append( o );
    }
    out["hits"] = arr;
    out["total"] = hits.totalMatches;
    out["registry_revision"] = Json::UInt64( hits.registryRevision );
    out["truncated"] = static_cast<int>( hits.hits.size() ) < hits.totalMatches;
    out["counts"] = Json::objectValue;
    out["counts"]["hits"] = static_cast<int>( hits.hits.size() );
    out["sources"] = Json::objectValue;
    out["sources"]["recipes"] = recipeSourceInfoToJson( sharedBroker().recipes().sourceInfo() );
    // Never auto-execute.
    out["auto_execute"] = false;
    return out;
}

} // namespace sicnu::science_context::agent_adapter
