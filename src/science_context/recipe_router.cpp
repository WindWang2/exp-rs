// src/science_context/recipe_router.cpp
#include "science_context/recipe_router.h"

#include "recipes/recipe_registry.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <utility>

namespace sicnu::science_context {

namespace {

std::string lower( std::string s )
{
    for ( char &c : s )
        c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    return s;
}

std::uint64_t fnv1a64( const std::string &s )
{
    std::uint64_t h = 14695981039346656037ull;
    for ( unsigned char c : s )
    {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string hex16( std::uint64_t v )
{
    static const char *kHex = "0123456789abcdef";
    std::string out( 16, '0' );
    for ( int i = 15; i >= 0; --i )
    {
        out[static_cast<std::size_t>( i )] = kHex[v & 0xf];
        v >>= 4;
    }
    return out;
}

} // namespace

RecipeRouter::RecipeRouter( RecipeRouter &&other ) noexcept
{
    const std::lock_guard<std::mutex> otherLock( other.mMutex );
    mRecipes = std::move( other.mRecipes );
    mRevision = other.mRevision;
    mSource = std::move( other.mSource );
}

RecipeRouter &RecipeRouter::operator=( RecipeRouter &&other ) noexcept
{
    if ( this == &other )
        return *this;
    // Distinct mutexes (self-assignment guarded above): no lock-order cycle.
    std::lock_guard<std::mutex> lock( mMutex );
    const std::lock_guard<std::mutex> otherLock( other.mMutex );
    mRecipes = std::move( other.mRecipes );
    mRevision = other.mRevision;
    mSource = std::move( other.mSource );
    return *this;
}

void RecipeRouter::setRecipesLocked( std::vector<RecipeDocument> recipes )
{
    mRecipes = std::move( recipes );
    std::sort( mRecipes.begin(), mRecipes.end(),
               []( const RecipeDocument &a, const RecipeDocument &b ) {
                   return a.recipeId < b.recipeId;
               } );
    mSource.mode = RecipeSourceMode::InlineInput;
    mSource.authority = "manual_seed";
    mSource.registryStatus.clear();
    mSource.registryProblems = 0;
    // Manual seeding is not registry authority: leave revision at zero rather
    // than letting a stale (or locally invented) revision masquerade as one.
    // loadFromRegistry re-tags this block and assigns the registry digest below.
    mSource.revision = 0;
    mRevision = 0;
}

void RecipeRouter::setRecipes( std::vector<RecipeDocument> recipes )
{
    const std::lock_guard<std::mutex> lock( mMutex );
    setRecipesLocked( std::move( recipes ) );
}

void RecipeRouter::clear()
{
    const std::lock_guard<std::mutex> lock( mMutex );
    mRecipes.clear();
    mSource.mode = RecipeSourceMode::None;
    mSource.authority.clear();
    mSource.registryStatus.clear();
    mSource.registryProblems = 0;
    mSource.revision = 0;
    mRevision = 0;
}

void RecipeRouter::setRegistryRevision( std::uint64_t revision )
{
    const std::lock_guard<std::mutex> lock( mMutex );
    mRevision = revision;
}

std::uint64_t RecipeRouter::registryRevision() const
{
    const std::lock_guard<std::mutex> lock( mMutex );
    return mRevision;
}

RecipeSourceInfo RecipeRouter::sourceInfo() const
{
    const std::lock_guard<std::mutex> lock( mMutex );
    return mSource;
}

bool RecipeRouter::loadFromRegistry( sicnu::recipes::ScientificRecipeRegistry &registry )
{
    // Registry interaction happens OUTSIDE the router lock because it does
    // file I/O. ScientificRecipeRegistry itself is currently not internally synchronized;
    // callers (the broker) must serialize registry access.
    // The N+3 registry reads below are therefore a consistent snapshot only
    // under that external serialization contract.
    registry.reload();
    const std::string status = registry.status();
    const int problems = static_cast<int>( registry.loadProblems().size() );
    const bool loaded = registry.loaded() && !registry.recipeIds().empty();

    std::vector<RecipeDocument> docs;
    if ( loaded )
    {
        for ( const auto &id : registry.recipeIds() )
            docs.push_back( fromRecipeJson( registry.recipe( id ) ) );
    }

    const std::lock_guard<std::mutex> lock( mMutex );
    mSource.registryStatus = status;
    mSource.registryProblems = problems;
    if ( !loaded )
    {
        // Fail closed: unavailable authority must not leave stale docs or a
        // stale live_authority label behind.
        mRecipes.clear();
        mSource.mode = RecipeSourceMode::None;
        mSource.authority.clear();
        mSource.revision = 0;
        mRevision = 0;
        return false;
    }

    setRecipesLocked( std::move( docs ) );
    mSource.mode = RecipeSourceMode::LiveAuthority; // setRecipesLocked re-tagged it
    mSource.authority = "recipes.scientific_recipe_registry";
    // setRecipesLocked also clears registry provenance for manual seeds; restore
    // the sync-time status captured above for the live-authority projection.
    mSource.registryStatus = status;
    mSource.registryProblems = problems;
    // Digest-derived: covers ids, intents and modalities of the synced set.
    mSource.revision = std::stoull( packDigestLocked(), nullptr, 16 );
    mRevision = mSource.revision;
    return true;
}

std::string RecipeRouter::packDigestLocked() const
{
    std::ostringstream oss;
    for ( const auto &r : mRecipes )
        oss << r.recipeId << '|' << r.intent << '|' << r.modality << ';';
    return hex16( fnv1a64( oss.str() ) );
}

std::string RecipeRouter::packDigest() const
{
    const std::lock_guard<std::mutex> lock( mMutex );
    return packDigestLocked();
}

std::pair<std::uint64_t, std::string> RecipeRouter::revisionAndDigest() const
{
    const std::lock_guard<std::mutex> lock( mMutex );
    return { mRevision, packDigestLocked() };
}

RecipeDocument RecipeRouter::fromRecipeJson( const Json::Value &doc )
{
    RecipeDocument d;
    if ( !doc.isObject() )
        return d;
    if ( doc.isMember( "recipe_id" ) && doc["recipe_id"].isString() )
        d.recipeId = doc["recipe_id"].asString();
    if ( doc.isMember( "title" ) && doc["title"].isString() )
        d.title = doc["title"].asString();
    const Json::Value &goal = doc["goal_pattern"];
    if ( goal.isObject() )
    {
        if ( goal.isMember( "intent" ) && goal["intent"].isString() )
            d.intent = goal["intent"].asString();
        if ( goal.isMember( "modality" ) && goal["modality"].isString() )
            d.modality = goal["modality"].asString();
        if ( goal.isMember( "keywords_en" ) && goal["keywords_en"].isArray() )
        {
            for ( const auto &k : goal["keywords_en"] )
            {
                if ( k.isString() )
                    d.keywords.push_back( k.asString() );
            }
        }
        if ( goal.isMember( "keywords_zh" ) && goal["keywords_zh"].isArray() )
        {
            for ( const auto &k : goal["keywords_zh"] )
            {
                if ( k.isString() )
                    d.keywords.push_back( k.asString() );
            }
        }
    }
    const Json::Value &stages = doc["stages"];
    if ( stages.isArray() )
    {
        d.stageCount = static_cast<int>( stages.size() );
        for ( const auto &st : stages )
        {
            if ( !st.isObject() )
                continue;
            const std::string kind =
                st.isMember( "kind" ) && st["kind"].isString() ? st["kind"].asString() : "";
            if ( kind == "human_only" || kind == "reflection" )
                d.hasHumanOnly = true;
            if ( st.isMember( "verifier_hooks" ) && st["verifier_hooks"].isArray() &&
                 !st["verifier_hooks"].empty() )
                d.hasVerifierHooks = true;
        }
    }
    if ( doc.isMember( "verifier_hooks" ) && doc["verifier_hooks"].isArray() &&
         !doc["verifier_hooks"].empty() )
        d.hasVerifierHooks = true;
    d.requiredAssetHints = doc.get( "required_assets", Json::arrayValue );
    return d;
}

RecipeRouterResult RecipeRouter::search( const RecipeQuery &query ) const
{
    const std::lock_guard<std::mutex> lock( mMutex );
    RecipeRouterResult result;
    result.registryRevision = mRevision;

    const std::string modality = lower( query.modality );
    const std::string observedModality =
        query.observedState.isObject() &&
        query.observedState.isMember( "modality" ) &&
        query.observedState["modality"].isString()
            ? lower( query.observedState["modality"].asString() )
            : "";
    const std::string text = lower( query.text );
    const std::string intent = query.intent;

    struct Scored
    {
        RecipeEntry entry;
        double score = 0.0;
    };
    std::vector<Scored> scored;

    for ( const auto &doc : mRecipes )
    {
        // Modality filter over the CLOSED asset vocabulary. Legacy recipe
        // documents may carry workflow themes ("temporal"/"terrain"/
        // "cartography"/"general"); those are not modalities and used to
        // match NOTHING (strict equality) — treat them as unconstrained.
        const auto normalizeDocModality = []( const std::string &value ) {
            const std::string v = lower( value );
            if ( v == "optical" || v == "sar" || v == "hyperspectral" || v == "dem" )
                return v;
            return std::string();
        };
        const std::string docMod = normalizeDocModality( doc.modality );
        if ( !docMod.empty() )
        {
            if ( !modality.empty() && modality != docMod )
                continue;
            if ( modality.empty() && !observedModality.empty()
                 && observedModality != "unknown" && observedModality != docMod )
            {
                // cross-FAMILY mismatch only: an unknown/thermal asset is not
                // excluded (its family is not known to be incompatible)
                if ( ( observedModality == "sar"
                       && ( docMod == "optical" || docMod == "hyperspectral" ) )
                     || ( ( observedModality == "optical"
                            || observedModality == "hyperspectral" )
                          && docMod == "sar" ) )
                    continue;
            }
        }

        double score = 0.0;
        std::vector<std::string> matched;
        if ( !intent.empty() && doc.intent == intent )
        {
            score += 4.0;
            matched.push_back( "intent" );
        }
        if ( !modality.empty() && lower( doc.modality ) == modality )
        {
            score += 2.0;
            matched.push_back( "modality" );
        }
        if ( !text.empty() )
        {
            for ( const auto &kw : doc.keywords )
            {
                if ( kw.empty() )
                    continue; // std::string::find("") is 0, not npos: a fake hit
                if ( text.find( lower( kw ) ) != std::string::npos )
                {
                    score += 1.0;
                    matched.push_back( "kw:" + kw );
                }
            }
            if ( !doc.title.empty() &&
                 text.find( lower( doc.title ) ) != std::string::npos )
            {
                score += 0.5;
                matched.push_back( "title" );
            }
        }

        // Require some match whenever the query carries ANY signal. The old
        // rule only required it for a non-empty intent, so a free-text query
        // returned every zero-score recipe and planner_projection picked
        // front() as the goal's "planned recipe".
        if ( score <= 0.0 && ( !intent.empty() || !text.empty() ) )
            continue;
        if ( score <= 0.0 && intent.empty() && text.empty() )
            score = 0.1; // browse-all fallback, still deterministic

        RecipeEntry e;
        e.recipeId = doc.recipeId;
        e.title = doc.title;
        e.intent = doc.intent;
        e.modality = doc.modality;
        e.score = score;
        e.stageCount = doc.stageCount;
        e.hasHumanOnly = doc.hasHumanOnly;
        e.hasVerifierHooks = doc.hasVerifierHooks;
        e.matched = matched;
        scored.push_back( { std::move( e ), score } );
    }

    std::sort( scored.begin(), scored.end(), []( const Scored &a, const Scored &b ) {
        if ( a.score != b.score )
            return a.score > b.score;
        return a.entry.recipeId < b.entry.recipeId;
    } );

    int limit = query.limit;
    if ( limit <= 0 )
        limit = 5;
    if ( limit > 32 )
        limit = 32;
    result.totalMatched = static_cast<int>( scored.size() );
    result.truncated = scored.size() > static_cast<std::size_t>( limit );
    for ( int i = 0; i < static_cast<int>( scored.size() ) && i < limit; ++i )
        result.hits.push_back( scored[static_cast<std::size_t>( i )].entry );
    return result;
}

} // namespace sicnu::science_context
