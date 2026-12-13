#include "preflight/capability_mirror.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace sicnu::preflight {
namespace {

constexpr int kMaxMergeDepth = 4; // authority parity (capability_knowledge bound)
constexpr std::size_t kMaxEntries = 2048;
/// Cap for one mirror document on disk. Real mirror files are KB-scale
/// capability sidecars; a file past this bound is planted or corrupt and is
/// refused by name instead of being buffered whole (R20-03 D6 — the
/// checkpoint kernel's read-cap discipline).
constexpr std::uintmax_t kMaxMirrorDocumentBytes = 4 * 1024 * 1024;

Json::Value parseText( const std::string &text, std::string &errors )
{
    Json::CharReaderBuilder builder;
    builder["collectComments"] = false;
    builder["stackLimit"] = 1000;
    Json::Value parsed;
    std::stringstream stream( text );
    // The reader can THROW (e.g. a nesting bomb trips the stack limit as a
    // Json::Exception); mirror files are content, and the refusal must stay
    // typed — an escaping exception would take the whole projection down
    // instead of failing it closed (same discipline as grader_json) (#1450).
    try
    {
        Json::parseFromStream( builder, stream, &parsed, &errors );
    }
    catch ( const Json::Exception &exception )
    {
        parsed = Json::Value();
        errors = std::string( "unparseable mirror document: " ) + exception.what();
    }
    return parsed;
}

std::string lowered( std::string text )
{
    std::transform( text.begin(), text.end(), text.begin(),
                    []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
    return text;
}

bool stringInArray( const Json::Value &array, const std::string &value )
{
    if ( !array.isArray() )
        return false;
    const std::string needle = lowered( value );
    for ( const auto &item : array )
        if ( item.isString() && lowered( item.asString() ) == needle )
            return true;
    return false;
}

} // namespace

Json::Value makeVariantParams( const std::string &key, const std::string &value )
{
    Json::Value params( Json::objectValue );
    params[key] = value;
    return params;
}

const CapabilityMirrorProjection::Entry *CapabilityMirrorProjection::findEntry(
    const std::string &id ) const
{
    for ( const auto &entry : entries_ )
        if ( entry.value.isObject() && entry.value["id"].isString() &&
             entry.value["id"].asString() == id )
            return &entry;
    return nullptr;
}

namespace {

/// Fail-closed validation of the policy shapes the preflight rules consume.
/// Anything malformed skips the entry (counted) so a half-declared policy can
/// never silently narrow a check.
std::string policyProblem( const Json::Value &entry )
{
    auto roleCounts = []( const Json::Value &node ) {
        // Authority parity: band-role minimums are ints >= 1; a 0 or
        // non-int count would silently narrow the check downstream.
        if ( !node.isObject() )
            return false;
        for ( const auto &key : node.getMemberNames() )
            if ( !node[key].isInt() || node[key].asInt() < 1 )
                return false;
        return true;
    };
    auto arrayOfStrings = []( const Json::Value &node ) {
        if ( !node.isArray() )
            return false;
        for ( const auto &item : node )
            if ( !item.isString() )
                return false;
        return true;
    };

    const Json::Value &roles = entry["band_roles"];
    if ( !roles.isNull() && !roleCounts( roles ) )
        return "band_roles must map roles to int counts >= 1";
    const Json::Value &radiometric = entry["radiometric"];
    if ( !radiometric.isNull() )
    {
        if ( !radiometric.isObject() )
            return "radiometric must be an object";
        if ( radiometric.isMember( "acceptable" ) && !arrayOfStrings( radiometric["acceptable"] ) )
            return "radiometric.acceptable must be an array of strings";
        if ( radiometric.isMember( "warn" ) && !arrayOfStrings( radiometric["warn"] ) )
            return "radiometric.warn must be an array of strings";
    }
    const Json::Value &modality = entry["modality"];
    if ( !modality.isNull() && !arrayOfStrings( modality ) )
        return "modality must be an array of strings";
    const Json::Value &temporal = entry["temporal"];
    if ( !temporal.isNull() )
    {
        if ( !temporal.isObject() )
            return "temporal must be an object";
        if ( temporal.isMember( "min_scenes" ) && !temporal["min_scenes"].isInt() )
            return "temporal.min_scenes must be an int";
        if ( temporal.isMember( "max_gap_days" ) && !temporal["max_gap_days"].isInt() )
            return "temporal.max_gap_days must be an int";
        if ( temporal.isMember( "requires_acquisition_time" ) &&
             !temporal["requires_acquisition_time"].isBool() )
            return "temporal.requires_acquisition_time must be a bool";
    }
    const Json::Value &model = entry["model_compatibility"];
    if ( !model.isNull() )
    {
        if ( !model.isObject() )
            return "model_compatibility must be an object";
        if ( model.isMember( "families" ) && !arrayOfStrings( model["families"] ) )
            return "model_compatibility.families must be an array of strings";
        if ( model.isMember( "input_band_roles" ) && !roleCounts( model["input_band_roles"] ) )
            return "model_compatibility.input_band_roles must map roles to int counts >= 1";
    }
    const Json::Value &when = entry["when"];
    if ( !when.isNull() )
    {
        if ( !when.isObject() || !when["param"].isString() || !arrayOfStrings( when["values"] ) )
            return "when must be { param: string, values: [string...] }";
    }
    return "";
}

/// Variant payloads carry the real requirements on many real entries; they
/// pass through the same validation as top-level keys (minus their own
/// overrides being objects).
std::string variantProblem( const Json::Value &variant )
{
    if ( !variant.isObject() )
        return "variant must be an object";
    for ( const auto &key : variant.getMemberNames() )
    {
        if ( key == "when" )
            continue;
        if ( !variant[key].isObject() && !variant[key].isArray() && !variant[key].isString() &&
             !variant[key].isInt() && !variant[key].isBool() )
            return "variant override " + key + " has an unsupported type";
    }
    std::string problem = policyProblem( variant );
    return problem;
}

} // namespace

void CapabilityMirrorProjection::addDocument( const Json::Value &documentArray,
                                              const std::string &origin )
{
    configured_ = true;
    if ( !documentArray.isArray() )
    {
        problems_.push_back( origin + ": document is not a top-level array" );
        return;
    }
    std::set<std::string> seen;
    for ( const auto &entry : documentArray )
    {
        if ( !entry.isObject() || !entry["id"].isString() )
        {
            problems_.push_back( origin + ": entry without a string id" );
            continue;
        }
        std::string policyProblemText = policyProblem( entry );
        const Json::Value &variants = entry["variants"];
        if ( policyProblemText.empty() && variants.isArray() )
        {
            for ( const auto &variant : variants )
            {
                policyProblemText = variantProblem( variant );
                if ( !policyProblemText.empty() )
                {
                    policyProblemText = "variant: " + policyProblemText;
                    break;
                }
            }
        }
        if ( !policyProblemText.empty() )
        {
            problems_.push_back( origin + ": entry " + entry["id"].asString() + ": " +
                                 policyProblemText );
            continue;
        }
        const std::string id = entry["id"].asString();
        if ( !seen.insert( id ).second || findEntry( id ) != nullptr )
        {
            problems_.push_back( origin + ": duplicate entry id " + id );
            continue;
        }
        if ( entries_.size() >= kMaxEntries )
        {
            problems_.push_back( origin + ": entry cap exceeded" );
            return;
        }
        entries_.push_back( Entry{ entry, origin } );
    }
    // Merge-depth and cycle validation over ALL loaded entries, run after
    // every document. The merge walks at most kMaxMergeDepth extends hops; a
    // deeper chain would be silently truncated at query time and the policies
    // beyond the cut (band_roles at the chain root) would vanish. The header
    // promises depth is never silently skipped, so this walk must resolve
    // parents across documents — an insert-time walk only sees already-
    // loaded entries and let a child-first chain load "clean". An unknown
    // parent stays the merge's own bounded stop (it may resolve later);
    // a resolved chain that fills the depth budget and still names an
    // ancestor is a real cut, and a cycle is refused outright. Messages
    // dedupe so revalidation after each document never double-records.
    for ( const auto &entry : entries_ )
    {
        int depth = 0;
        const Entry *cursor = &entry;
        std::set<std::string> visited;
        visited.insert( entry.value["id"].asString() );
        std::string problem;
        while ( cursor->value["extends"].isString() && depth < kMaxMergeDepth )
        {
            const Entry *parent = findEntry( cursor->value["extends"].asString() );
            if ( parent == nullptr )
                break; // unknown parent: bounded stop, may resolve later
            if ( !visited.insert( parent->value["id"].asString() ).second )
            {
                problem = "cyclic extends chain";
                break;
            }
            cursor = parent;
            ++depth;
        }
        if ( problem.empty() && depth == kMaxMergeDepth &&
             cursor->value["extends"].isString() &&
             findEntry( cursor->value["extends"].asString() ) != nullptr )
            problem = "extends chain deeper than the merge bound";
        if ( !problem.empty() )
        {
            const std::string text = entry.origin + ": entry " +
                                     entry.value["id"].asString() + ": " + problem;
            if ( std::find( problems_.begin(), problems_.end(), text ) == problems_.end() )
                problems_.push_back( text );
        }
    }
}

int CapabilityMirrorProjection::loadDirectory( const std::string &directory )
{
    configured_ = true;
    std::error_code ec;
    if ( !std::filesystem::is_directory( directory, ec ) )
    {
        problems_.push_back( directory + ": mirror directory missing or unreadable" );
        return 0;
    }
    std::vector<std::filesystem::path> files;
    // #1463 parity (F-S-preflight-01-05): never the range-for form. A failed
    // directory_iterator constructor yields the end iterator — zero files,
    // no error — and the range-for increment is the THROWING operator++, so
    // a mid-listing failure escaped as an exception instead of a typed
    // problem. Iterate explicitly with error codes both ways.
    std::filesystem::directory_iterator it( directory, ec );
    if ( ec )
    {
        problems_.push_back( directory + ": mirror directory cannot be listed: " + ec.message() );
        return 0;
    }
    const std::filesystem::directory_iterator end;
    while ( it != end )
    {
        const std::filesystem::path path = it->path();
        std::error_code fileEc;
        if ( it->is_regular_file( fileEc ) && path.extension() == ".json" )
            files.push_back( path );
        it.increment( ec );
        if ( ec )
        {
            problems_.push_back( directory + ": mirror directory listing failed partway: " +
                                 ec.message() );
            break;
        }
    }
    std::sort( files.begin(), files.end() ); // deterministic load order
    int loaded = 0;
    for ( const auto &file : files )
    {
        std::ifstream in( file, std::ios::binary );
        if ( !in )
        {
            problems_.push_back( file.filename().string() + ": unreadable" );
            continue;
        }
        // Bounded read (D6): size first, then cap+1 bytes — a planted huge
        // file must never be slurped whole just to be refused by the parser
        // a millisecond later, and a KB-scale sidecar must not pay a 4 MiB
        // allocation (R1-P3-3).
        std::error_code sizeEc;
        const auto diskSize = std::filesystem::file_size( file, sizeEc );
        if ( !sizeEc && diskSize > kMaxMirrorDocumentBytes )
        {
            problems_.push_back( file.filename().string() + ": exceeds the " +
                                 std::to_string( kMaxMirrorDocumentBytes ) +
                                 "-byte mirror document cap" );
            continue;
        }
        const std::size_t readBudget =
            static_cast<std::size_t>( sizeEc ? kMaxMirrorDocumentBytes
                                             : std::min<std::uintmax_t>(
                                                   diskSize, kMaxMirrorDocumentBytes ) )
            + 1;
        std::string buffer( readBudget, '\0' );
        in.read( buffer.data(), static_cast<std::streamsize>( buffer.size() ) );
        buffer.resize( static_cast<std::size_t>( in.gcount() ) );
        if ( buffer.size() > kMaxMirrorDocumentBytes )
        {
            problems_.push_back( file.filename().string() + ": exceeds the " +
                                 std::to_string( kMaxMirrorDocumentBytes ) +
                                 "-byte mirror document cap" );
            continue;
        }
        std::string parseErrors;
        const Json::Value parsed = parseText( buffer, parseErrors );
        if ( parsed.isNull() && !parseErrors.empty() )
        {
            problems_.push_back( file.filename().string() + ": " + parseErrors );
            continue;
        }
        addDocument( parsed, file.filename().string() );
        ++loaded;
    }
    return loaded;
}

bool CapabilityMirrorProjection::configured() const
{
    return configured_;
}

bool CapabilityMirrorProjection::healthy() const
{
    return configured_ && problems_.empty();
}

const std::vector<std::string> &CapabilityMirrorProjection::problems() const
{
    return problems_;
}

bool CapabilityMirrorProjection::inheritanceResolved( const Entry &entry ) const
{
    std::set<std::string> visited;
    visited.insert( entry.value["id"].asString() );
    const Entry *cursor = &entry;
    int depth = 0;
    while ( cursor->value["extends"].isString() && depth < kMaxMergeDepth )
    {
        const Entry *parent = findEntry( cursor->value["extends"].asString() );
        if ( parent == nullptr )
            return false; // dangling parent: inherited policies never merged
        if ( !visited.insert( parent->value["id"].asString() ).second )
            return false; // cycle: addDocument already records it as a problem
        cursor = parent;
        ++depth;
    }
    if ( depth == kMaxMergeDepth && cursor->value["extends"].isString() )
        return false; // chain cut at the merge bound
    // mergeEntry consults the TERMINAL ancestor's family default; a missing
    // default silently contributes nothing, so an absent policy key would be
    // read by the rules as "undeclared → pass".
    const std::string family =
        cursor->value["family"].isString() ? cursor->value["family"].asString() : std::string();
    return family.empty() || findEntry( "family:" + family ) != nullptr;
}

Json::Value CapabilityMirrorProjection::mergeEntry( const Entry &entry ) const
{
    // Merge chain, parent-first, mirroring the Qt authority's walk
    // (capability_knowledge.cpp): extends ancestors to the root, the family
    // default of the TERMINAL ancestor (where extends is absent), then the
    // entry itself; later sources overwrite top-level keys (child wins).
    std::vector<const Entry *> chain;
    std::set<std::string> visited;
    visited.insert( entry.value["id"].asString() );

    std::vector<const Entry *> ancestors;
    const Entry *cursor = &entry;
    int depth = 0;
    while ( cursor->value["extends"].isString() && depth < kMaxMergeDepth )
    {
        const Entry *parent = findEntry( cursor->value["extends"].asString() );
        if ( parent == nullptr || !visited.insert( parent->value["id"].asString() ).second )
            break; // unknown parent or cycle: bounded, fail-closed stop
        ancestors.push_back( parent );
        cursor = parent;
        ++depth;
    }
    // Family fallback at the terminal level: the terminal ancestor's family
    // default (never the requested entry's own family, which the authority
    // ignores when extends is declared).
    const std::string terminalFamily =
        cursor->value["family"].isString() ? cursor->value["family"].asString() : std::string();
    if ( !terminalFamily.empty() )
    {
        const Entry *familyDefault = findEntry( "family:" + terminalFamily );
        if ( familyDefault != nullptr && familyDefault != &entry &&
             visited.insert( familyDefault->value["id"].asString() ).second )
            ancestors.push_back( familyDefault );
    }
    std::reverse( ancestors.begin(), ancestors.end() );
    for ( const Entry *ancestor : ancestors )
        chain.push_back( ancestor );
    chain.push_back( &entry );

    // Ancestors and family defaults never contribute identity or taxonomy:
    // "id" and "kind" come from the entry itself only (authority parity).
    Json::Value merged( Json::objectValue );
    for ( const Entry *source : chain )
    {
        const bool isSelf = source == &entry;
        for ( const auto &key : source->value.getMemberNames() )
        {
            bool skip = key == "extends" || key == "when";  // never copied from anyone
            if ( !isSelf && ( key == "id" || key == "kind" ) )
                skip = true;
            if ( !skip )
                merged[key] = source->value[key];
        }
    }
    return merged;
}

CapabilityEntryResult CapabilityMirrorProjection::entryForOperator(
    const std::string &operatorId, const Json::Value &variantParams ) const
{
    CapabilityEntryResult result;
    if ( !configured_ )
    {
        result.status = FactStatus::Unknown;
        result.detail = "capability mirror not configured";
        return result;
    }
    if ( !healthy() )
    {
        result.status = FactStatus::Unavailable;
        result.detail = "capability mirror failed to load: " +
                        ( problems_.empty() ? std::string( "unknown problem" ) : problems_.front() );
        return result;
    }
    const Entry *entry = findEntry( operatorId );
    if ( entry == nullptr )
    {
        result.status = FactStatus::Unknown;
        result.detail = "operator not declared in the capability mirror";
        return result;
    }
    if ( entry->value["kind"].isString() && entry->value["kind"].asString() == "family_default" )
    {
        // Authority parity: family defaults are merge sources, not operators.
        result.status = FactStatus::Unknown;
        result.detail = "family defaults are not operators";
        return result;
    }

    Json::Value merged = mergeEntry( *entry );
    const Json::Value &variants = entry->value["variants"];
    bool matchedVariant = false;
    if ( variants.isArray() && variantParams.isObject() )
    {
        for ( const auto &variant : variants )
        {
            if ( !variant.isObject() )
                continue;
            const Json::Value &when = variant["when"];
            if ( !when.isObject() )
                continue;
            // Schema: when = { param: <name>, values: [<accepted values>] }.
            const Json::Value &paramName = when["param"];
            const Json::Value &values = when["values"];
            const Json::Value &given =
                paramName.isString() ? variantParams[paramName.asString()] : Json::Value();
            const bool matches = values.isArray() && given.isString() &&
                                 stringInArray( values, given.asString() );
            if ( !matches )
                continue;
            for ( const auto &key : variant.getMemberNames() )
            {
                if ( key != "when" )
                    merged[key] = variant[key];
            }
            matchedVariant = true;
            break; // first matching variant only
        }
    }
    // An operator whose policies were not consulted must say so: rules read
    // absent policy keys as "undeclared -> pass". Two shapes qualify — a
    // variant-parameterized entry with no matching variant (policies live
    // only in variants), and an incomplete inheritance chain (dangling
    // extends / missing family default), where the inherited policies were
    // never merged at all. Neither poisons the projection globally: the entry
    // still answers, and the policy gates degrade to a typed unknown.
    result.variantPoliciesDropped =
        !inheritanceResolved( *entry )
        || ( variants.isArray() && !variants.empty() && !matchedVariant );
    result.status = FactStatus::Available;
    result.entry = std::move( merged );
    return result;
}

std::vector<std::string> CapabilityMirrorProjection::entryIds() const
{
    std::vector<std::string> ids;
    ids.reserve( entries_.size() );
    for ( const auto &entry : entries_ )
        if ( entry.value["id"].isString() )
            ids.push_back( entry.value["id"].asString() );
    std::sort( ids.begin(), ids.end() );
    return ids;
}

} // namespace sicnu::preflight
