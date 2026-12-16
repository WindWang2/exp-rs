/***************************************************************************
 * determinism_census.cpp — Determinism & Contract Census (Platform 11.0)
 *
 * Implementation notes:
 *   - The scan is a bounded text scan over src/** (same discipline as the
 *     contract-9 scanners): files are pre-filtered by a cheap substring
 *     before any regex runs, and regexes are anchored to the exact
 *     registration shapes used by this tree.
 *   - Class bodies are located with a `class <Name>` prefix search and
 *     matched with the shared literal/comment-aware brace scanner.
 *     Inheritance chains are resolved by name through the same scan, depth
 *     bounded, with every unresolved chain recorded as a note — never
 *     silently guessed.
 ***************************************************************************/
#include "determinism_census.h"
#include "scientific_contract.h"
#include "text_scan.h"
#include "agent/harness/jsonio.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace sicnu::contracts {

namespace {

std::string readFile( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return {};
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

bool readJsonFile( const std::string &path, Json::Value &out )
{
    const std::string text = readFile( path );
    if ( text.empty() )
        return false;
    std::string errs;
    // #2282: census JSON is a repo file, but a wrong type or a depth bomb
    // must not abort the CLI. parseBounded never throws.
    return sicnu::jsonio::parseBounded( text, out, &errs, 64, 4 * 1024 * 1024 );
}

/// text_scan discipline (text_scan.h): a regex match whose START sits inside
/// a comment or string literal is quoted documentation, never a real
/// construct. Every census pattern must reject such a match before it can
/// record a fact into the byte-gated snapshot — the same literal/comment
/// filter the contract-9 scanners apply through findMatches/findMatchesWithPos.
bool matchIsQuoted( const std::string &src, size_t pos )
{
    return insideLiteralOrComment( src, pos );
}

/// Relative-to-src path of every *.h/*.cpp under sourceRoot/src whose text
/// contains ANY of @p needles. Sorted for deterministic iteration.
std::vector<std::string> filesContainingAny(
    const std::string &sourceRoot, const std::vector<std::string> &needles )
{
    std::vector<std::string> out;
    std::error_code ec;
    const std::filesystem::path root
      = std::filesystem::path( sourceRoot ) / "src";
    if ( !std::filesystem::exists( root, ec ) )
        return out;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec );
    std::filesystem::recursive_directory_iterator end;
    while ( !ec && it != end )
    {
        std::error_code fileEc;
        const std::filesystem::path &p = it->path();
        const std::string ext = p.extension().string();
        if ( it->is_regular_file( fileEc )
             && ( ext == ".h" || ext == ".hpp" || ext == ".cpp" ) )
        {
            const std::string text = readFile( p.string() );
            for ( const std::string &needle : needles )
                if ( text.find( needle ) != std::string::npos )
                {
                    out.push_back( p.string() );
                    break;
                }
        }
        it.increment( ec );
    }
    std::sort( out.begin(), out.end() );
    return out;
}

struct RegistrationSite
{
    std::string operatorId;
    std::string className;
    std::string file; // relative to src/
};

/// Registration sites across the two shapes this tree uses:
///   REGISTER_RS_OPERATOR( ClassName, "prefix:id" )
///   add( "prefix:id", [] { return std::make_unique<ClassName>(); } );
/// Only first-party family prefixes count — documentation comments quote the
/// macro with placeholder ids ("my:operator"), which must never enter the
/// census.
std::vector<RegistrationSite> scanRegistrationSites( const std::string &sourceRoot )
{
    std::vector<RegistrationSite> sites;
    static const std::regex macroRe(
        R"re(REGISTER_RS_OPERATOR\s*\(\s*(\w+)\s*,\s*"([^"]+)"\s*\))re" );
    static const std::regex addRe(
        R"re(add\(\s*"([^"]+)"\s*,\s*\[\s*\]\s*\{\s*return\s+std::make_unique<\s*(\w+)\s*>\s*\(\s*\))re" );
    static const std::set<std::string> kFirstPartyFamilies = { "rs", "gdal", "io",
                                                               "otb", "opencv",
                                                               "cartography", "python" };
    const auto firstPartyId = [ & ]( const std::string &id ) {
        const auto colon = id.find( ':' );
        return colon != std::string::npos
               && kFirstPartyFamilies.count( id.substr( 0, colon ) ) > 0;
    };

    // The macro-use text ("REGISTER_RS_OPERATOR") appears only at use sites;
    // the lambda `add(` sites carry "registerOperator" inside the wrapper.
    const std::vector<std::string> needles = { "REGISTER_RS_OPERATOR", "registerOperator" };
    for ( const std::string &path : filesContainingAny( sourceRoot, needles ) )
    {
        const std::string text = readFile( path );
        if ( text.empty() )
            continue;
        std::smatch m;
        for ( auto it = std::sregex_iterator( text.begin(), text.end(), macroRe );
              it != std::sregex_iterator(); ++it )
        {
            if ( !firstPartyId( ( *it )[2].str() ) )
                continue;
            if ( matchIsQuoted( text, static_cast<size_t>( it->position() ) ) )
                continue;
            RegistrationSite s;
            s.className = ( *it )[1].str();
            s.operatorId = ( *it )[2].str();
            s.file = std::filesystem::proximate( path, std::filesystem::path( sourceRoot ) / "src" ).generic_string();
            sites.push_back( std::move( s ) );
        }
        for ( auto it = std::sregex_iterator( text.begin(), text.end(), addRe );
              it != std::sregex_iterator(); ++it )
        {
            if ( !firstPartyId( ( *it )[1].str() ) )
                continue;
            if ( matchIsQuoted( text, static_cast<size_t>( it->position() ) ) )
                continue;
            RegistrationSite s;
            s.operatorId = ( *it )[1].str();
            s.className = ( *it )[2].str();
            s.file = std::filesystem::proximate( path, std::filesystem::path( sourceRoot ) / "src" ).generic_string();
            sites.push_back( std::move( s ) );
        }
    }
    std::sort( sites.begin(), sites.end(),
               []( const RegistrationSite &a, const RegistrationSite &b ) {
                   if ( a.operatorId != b.operatorId )
                       return a.operatorId < b.operatorId;
                   return a.file < b.file;
               } );
    // De-duplicate exact (id, class) pairs from the macro+lambda double
    // registration convention (#707): the pair is one operator, not two.
    sites.erase( std::unique( sites.begin(), sites.end(),
                              []( const RegistrationSite &a, const RegistrationSite &b ) {
                                  return a.operatorId == b.operatorId
                                         && a.className == b.className;
                              } ),
                 sites.end() );
    return sites;
}

/// A class declaration slice: the text from `class <Name>` up to the next
/// line-start `};`, plus the declared base-class name list.
struct ClassSlice
{
    std::string file;
    std::string body;
    std::vector<std::string> bases;
    bool isHeader = false;
};

/// Locate class declaration slices for @p classNames across src/**. A class
/// may have several textual candidates (a comment can quote a declaration —
/// even this file's own documentation once did); ALL candidates are kept and
/// the resolver prefers one whose body actually carries an override, then
/// header files, then the first seen. Only files whose text mentions at
/// least one wanted name are read.
std::map<std::string, std::vector<ClassSlice>> scanClassSlices(
    const std::string &sourceRoot, const std::set<std::string> &classNames )
{
    std::map<std::string, std::vector<ClassSlice>> slices;
    if ( classNames.empty() )
        return slices;

    std::error_code ec;
    const std::filesystem::path root = std::filesystem::path( sourceRoot ) / "src";
    if ( !std::filesystem::exists( root, ec ) )
        return slices;

    // Match each `class` token independently, then parse the declarator. A
    // single greedy declaration regex is not safe here: a documented sentence
    // such as "The base class handles:" can otherwise consume hundreds of
    // bytes through the next real `{`, causing sregex_iterator to skip the
    // actual class declaration inside that false match.
    static const std::regex classTokenRe( R"re(\bclass\s+)re" );

    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec );
    std::filesystem::recursive_directory_iterator end;
    while ( !ec && it != end )
    {
        std::error_code fileEc;
        const std::filesystem::path &p = it->path();
        const std::string ext = p.extension().string();
        if ( !it->is_regular_file( fileEc )
             || ( ext != ".h" && ext != ".hpp" && ext != ".cpp" ) )
        {
            it.increment( ec );
            continue;
        }
        const std::string text = readFile( p.string() );
        bool mentions = false;
        for ( const std::string &name : classNames )
            if ( text.find( name ) != std::string::npos )
            {
                mentions = true;
                break;
            }
        if ( !mentions )
        {
            it.increment( ec );
            continue;
        }
        const std::string rel = std::filesystem::proximate(
            p, std::filesystem::path( sourceRoot ) / "src" ).generic_string();
        for ( auto mit = std::sregex_iterator( text.begin(), text.end(), classTokenRe );
              mit != std::sregex_iterator(); ++mit )
        {
            const size_t classPos = static_cast<size_t>( mit->position() );
            if ( matchIsQuoted( text, classPos ) )
                continue;

            auto skipWs = [ &text ]( size_t cursor ) {
                while ( cursor < text.size()
                        && std::isspace( static_cast<unsigned char>( text[cursor] ) ) )
                    ++cursor;
                return cursor;
            };
            auto isIdentStart = []( char c ) {
                return std::isalpha( static_cast<unsigned char>( c ) ) || c == '_';
            };
            auto isIdent = []( char c ) {
                return std::isalnum( static_cast<unsigned char>( c ) ) || c == '_';
            };

            size_t cursor = classPos + static_cast<size_t>( mit->length() );
            std::vector<std::string> declaratorTokens;
            for ( ;; )
            {
                cursor = skipWs( cursor );
                if ( cursor >= text.size() || !isIdentStart( text[cursor] ) )
                    break;
                const size_t begin = cursor;
                while ( cursor < text.size() && isIdent( text[cursor] ) )
                    ++cursor;
                declaratorTokens.push_back( text.substr( begin, cursor - begin ) );
                const size_t afterWs = skipWs( cursor );
                if ( afterWs < text.size() && isIdentStart( text[afterWs] ) )
                {
                    cursor = afterWs;
                    continue;
                }
                cursor = afterWs;
                break;
            }
            if ( declaratorTokens.empty() )
                continue;

            std::string name = declaratorTokens.back();
            if ( name == "final" && declaratorTokens.size() >= 2 )
                name = declaratorTokens[declaratorTokens.size() - 2];
            if ( !classNames.count( name ) )
                continue;

            cursor = skipWs( cursor );
            std::string basesText;
            size_t bodyStart = std::string::npos;
            if ( cursor < text.size() && text[cursor] == ':' )
            {
                const size_t basesBegin = cursor + 1;
                size_t scan = basesBegin;
                while ( scan < text.size() && text[scan] != '{' && text[scan] != ';' )
                    ++scan;
                if ( scan >= text.size() || text[scan] != '{' )
                    continue;
                basesText = text.substr( basesBegin, scan - basesBegin );
                bodyStart = scan;
            }
            else if ( cursor < text.size() && text[cursor] == '{' )
            {
                bodyStart = cursor;
            }
            if ( bodyStart == std::string::npos )
                continue;

            ClassSlice slice;
            slice.file = rel;
            slice.isHeader = ( ext != ".cpp" );
            const Span body = matchBrace( text, bodyStart );
            // An empty but balanced class has equal begin/end positions.
            if ( body.begin != bodyStart + 1 )
                continue;
            slice.body = text.substr( body.begin, body.end - body.begin );
            // Each comma-separated base clause is a possibly-qualified name
            // ("public sicnu::operators::RSOperator") — the BASE is its last
            // identifier token; access specifiers are dropped.
            static const std::regex baseTokenRe( R"re(\b(\w+)\b)re" );
            std::stringstream basesStream( basesText );
            std::string clause;
            while ( std::getline( basesStream, clause, ',' ) )
            {
                std::string base;
                for ( auto bit = std::sregex_iterator( clause.begin(), clause.end(),
                                                       baseTokenRe );
                      bit != std::sregex_iterator(); ++bit )
                {
                    const std::string tok = ( *bit )[1].str();
                    if ( tok == "public" || tok == "private" || tok == "protected"
                         || tok == "virtual" )
                        continue;
                    base = tok; // keep the LAST identifier (namespace-qualified)
                }
                if ( !base.empty() )
                    slice.bases.push_back( std::move( base ) );
            }
            slices[name].push_back( std::move( slice ) );
        }
        it.increment( ec );
    }
    return slices;
}

struct OverrideFacts
{
    bool gradeOverride = false;
    std::string gradeLiteral;
    bool runtimeOverride = false;
    std::string runtimeLiteral;
    bool found = false;
};

OverrideFacts factsInBody( const std::string &body )
{
    OverrideFacts f;
    static const std::regex gradeRe(
        R"re(determinismGrade\(\)\s*const\s*override\s*\{[^}]*return\s+"([^"]+)")re" );
    static const std::regex runtimeRe(
        R"re(RSOperatorDeterminism\s+determinism\(\)\s*const\s*override\s*\{[^}]*RSOperatorDeterminism::(\w+))re" );
    // Iterate every match and keep the first one in real code: a declaration
    // quoted in a comment must never shadow (or stand in for) the real
    // override body.
    for ( auto it = std::sregex_iterator( body.begin(), body.end(), gradeRe );
          it != std::sregex_iterator(); ++it )
    {
        if ( matchIsQuoted( body, static_cast<size_t>( it->position() ) ) )
            continue;
        f.gradeOverride = true;
        f.gradeLiteral = ( *it )[1].str();
        break;
    }
    for ( auto it = std::sregex_iterator( body.begin(), body.end(), runtimeRe );
          it != std::sregex_iterator(); ++it )
    {
        if ( matchIsQuoted( body, static_cast<size_t>( it->position() ) ) )
            continue;
        f.runtimeOverride = true;
        f.runtimeLiteral = ( *it )[1].str();
        break;
    }
    f.found = f.gradeOverride || f.runtimeOverride;
    return f;
}

/// Pick the best candidate slice for a class: one whose body actually
/// carries an override beats a header candidate beats the first seen.
/// (Comments can quote declarations; the quoted text must not shadow the
/// real declaration.)
const ClassSlice *bestSlice( const std::vector<ClassSlice> &candidates )
{
    const ClassSlice *best = nullptr;
    for ( const ClassSlice &c : candidates )
    {
        if ( factsInBody( c.body ).found )
            return &c;
        if ( !best || ( !best->isHeader && c.isHeader ) )
            best = &c;
    }
    return best;
}

/// Resolve the effective override for @p className through its (bounded)
/// inheritance chain.
DeterminismOverrideInfo resolveOverrides( const std::string &className,
                                          const std::vector<ClassSlice> &candidates,
                                          const std::map<std::string, std::vector<ClassSlice>> &all,
                                          std::string &note )
{
    DeterminismOverrideInfo info;
    info.operatorClass = className;
    info.classFound = true;

    std::string current = className;
    for ( int depth = 0; depth <= 4; ++depth )
    {
        const auto it = all.find( current );
        if ( it == all.end() )
        {
            if ( depth > 0 )
                note += "ancestor '" + current + "' not in scan; ";
            break;
        }
        const ClassSlice *slice = bestSlice( it->second );
        if ( !slice )
        {
            if ( depth > 0 )
                note += "ancestor '" + current + "' has no usable slice; ";
            break;
        }
        if ( depth == 0 )
            info.file = slice->file;
        const OverrideFacts f = factsInBody( slice->body );
        if ( f.gradeOverride && !info.gradeOverride )
        {
            info.gradeOverride = true;
            info.gradeLiteral = f.gradeLiteral;
            info.baseDepth = depth;
        }
        if ( f.runtimeOverride && !info.runtimeOverride )
        {
            info.runtimeOverride = true;
            info.runtimeLiteral = f.runtimeLiteral;
        }
        if ( info.gradeOverride && info.runtimeOverride )
            break;
        if ( slice->bases.empty() )
            break;
        current = slice->bases.front();
    }
    if ( !info.gradeOverride && !info.runtimeOverride )
        note += "no explicit override up the scanned chain (framework default applies)";
    return info;
}

/// Direct schema stamps: some operators stamp a literal into their schema
/// WITHOUT overriding determinismGrade() — `stampDeterminismGrade( root,
/// "bit-exact" )` inside `<CLASS>::schema()`. Each stamp is attributed to
/// the nearest PRECEDING `CLASS::schema() const` definition in the same
/// file, so the census records the class-level fact behind the published
/// stamp instead of misreading it as a framework default.
std::map<std::string, std::string> scanDirectSchemaStamps( const std::string &sourceRoot )
{
    std::map<std::string, std::string> stamps;
    static const std::regex schemaFnRe( R"re((\w+)::schema\(\)\s*const)re" );
    static const std::regex stampRe(
        R"re(stampDeterminismGrade\s*\(\s*[^,)]+\s*,\s*"([^"]+)")re" );
    for ( const std::string &path : filesContainingAny( sourceRoot, { "stampDeterminismGrade" } ) )
    {
        const std::string text = readFile( path );
        if ( text.empty() )
            continue;
        std::vector<std::pair<size_t, std::string>> schemaFns;
        for ( auto it = std::sregex_iterator( text.begin(), text.end(), schemaFnRe );
              it != std::sregex_iterator(); ++it )
        {
            if ( matchIsQuoted( text, static_cast<size_t>( it->position() ) ) )
                continue;
            schemaFns.emplace_back( static_cast<size_t>( ( *it ).position() ),
                                    ( *it )[1].str() );
        }
        for ( auto it = std::sregex_iterator( text.begin(), text.end(), stampRe );
              it != std::sregex_iterator(); ++it )
        {
            if ( matchIsQuoted( text, static_cast<size_t>( it->position() ) ) )
                continue;
            const size_t pos = static_cast<size_t>( ( *it ).position() );
            const std::string *owner = nullptr;
            for ( const auto &[fnPos, fnClass] : schemaFns )
            {
                if ( fnPos > pos )
                    break;
                owner = &fnClass;
            }
            if ( owner )
                stamps.emplace( *owner, ( *it )[1].str() );
        }
    }
    return stamps;
}

/// Macro-generated operator classes (SICNU_DECLARE_SPATIAL_OP /
/// SICNU_DECLARE_WINDOW_OP): there is no literal `class <Name>` anywhere, so
/// the facts come from the macro BODY, attributed per registered class.
std::map<std::string, ClassSlice> scanMacroClassBodies( const std::string &sourceRoot )
{
    std::map<std::string, ClassSlice> bodies;
    static const std::regex useRe(
        R"re(SICNU_DECLARE_(SPATIAL|WINDOW)_OP\s*\(\s*(\w+)\s*,)re" );
    static const std::regex defRe(
        R"re(#define\s+(SICNU_DECLARE_(?:SPATIAL|WINDOW)_OP)\s*\([^\n]*\\\r?\n((?:[^\n]*\\\r?\n)*[^\n]*\n))re" );
    std::map<std::string, std::string> macroBodies;
    std::vector<std::string> files;
    std::error_code ec;
    const std::filesystem::path root = std::filesystem::path( sourceRoot ) / "src";
    if ( !std::filesystem::exists( root, ec ) )
        return bodies;
    std::filesystem::recursive_directory_iterator it(
        root, std::filesystem::directory_options::skip_permission_denied, ec );
    std::filesystem::recursive_directory_iterator end;
    while ( !ec && it != end )
    {
        std::error_code fileEc;
        const std::filesystem::path &p = it->path();
        const std::string ext = p.extension().string();
        if ( it->is_regular_file( fileEc )
             && ( ext == ".h" || ext == ".hpp" || ext == ".cpp" ) )
            files.push_back( p.string() );
        it.increment( ec );
    }
    std::sort( files.begin(), files.end() );
    for ( const std::string &path : files )
    {
        const std::string text = readFile( path );
        if ( text.empty() )
            continue;
        for ( auto dit = std::sregex_iterator( text.begin(), text.end(), defRe );
              dit != std::sregex_iterator(); ++dit )
        {
            if ( matchIsQuoted( text, static_cast<size_t>( dit->position() ) ) )
                continue;
            macroBodies.emplace( ( *dit )[1].str(), ( *dit )[2].str() );
        }
        for ( auto uit = std::sregex_iterator( text.begin(), text.end(), useRe );
              uit != std::sregex_iterator(); ++uit )
        {
            if ( matchIsQuoted( text, static_cast<size_t>( uit->position() ) ) )
                continue;
            const std::string macro = "SICNU_DECLARE_" + ( *uit )[1].str() + "_OP";
            const auto body = macroBodies.find( macro );
            if ( body == macroBodies.end() )
                continue;
            ClassSlice slice;
            slice.file = std::filesystem::proximate(
                path, std::filesystem::path( sourceRoot ) / "src" ).generic_string();
            slice.body = body->second;
            slice.isHeader = true;
            bodies.emplace( ( *uit )[2].str(), std::move( slice ) );
        }
    }
    return bodies;
}

std::string slugForSidecar( const std::string &operatorId )
{
    std::string slug = operatorId;
    std::replace( slug.begin(), slug.end(), ':', '-' );
    std::replace( slug.begin(), slug.end(), '_', '-' );
    return slug;
}

std::string prefixOf( const std::string &id )
{
    const auto colon = id.find( ':' );
    return colon == std::string::npos ? "" : id.substr( 0, colon + 1 );
}

} // namespace

std::string normalizeDeterminismGrade( std::string grade )
{
    std::replace( grade.begin(), grade.end(), '-', '_' );
    return grade;
}

std::map<std::string, DeterminismOverrideInfo> scanDeterminismOverrides(
    const std::string &sourceRoot )
{
    const std::vector<RegistrationSite> sites = scanRegistrationSites( sourceRoot );

    std::set<std::string> classNames;
    for ( const RegistrationSite &s : sites )
        classNames.insert( s.className );
    // The framework bases participate in every chain resolution.
    classNames.insert( "RSOperator" );
    auto slices = scanClassSlices( sourceRoot, classNames );
    // Inheritance chains whose bases are not themselves registered operator
    // classes (e.g. a family base declared in a header): iteratively pull
    // the missing ancestors into the scan, bounded.
    for ( int round = 0; round < 3; ++round )
    {
        std::set<std::string> missing;
        for ( const auto &entry : slices )
        {
            if ( !classNames.count( entry.first ) )
                continue;
            const ClassSlice *best = bestSlice( entry.second );
            if ( !best )
                continue;
            for ( const std::string &base : best->bases )
                if ( !slices.count( base ) )
                    missing.insert( base );
        }
        if ( missing.empty() )
            break;
        classNames.insert( missing.begin(), missing.end() );
        auto extra = scanClassSlices( sourceRoot, missing );
        for ( const auto &found : extra )
        {
            for ( const ClassSlice &slice : found.second )
                slices[found.first].push_back( slice );
        }
    }
    const auto macroBodies = scanMacroClassBodies( sourceRoot );

    std::map<std::string, DeterminismOverrideInfo> result;
    for ( const RegistrationSite &s : sites )
    {
        if ( result.count( s.operatorId ) )
            continue; // first (sorted) registration wins; extras are noise
        DeterminismOverrideInfo info;
        info.operatorId = s.operatorId;
        info.file = s.file;
        const auto cls = slices.find( s.className );
        const auto macro = macroBodies.find( s.className );
        if ( cls != slices.end() )
        {
            std::string note;
            info = resolveOverrides( s.className, cls->second, slices, note );
            info.operatorId = s.operatorId;
            if ( !note.empty() )
                info.note = note;
        }
        else if ( macro != macroBodies.end() )
        {
            // Macro-generated class: the facts are the macro body's.
            info.operatorClass = s.className;
            info.classFound = true;
            info.file = macro->second.file;
            const OverrideFacts f = factsInBody( macro->second.body );
            info.gradeOverride = f.gradeOverride;
            info.gradeLiteral = f.gradeLiteral;
            info.runtimeOverride = f.runtimeOverride;
            info.runtimeLiteral = f.runtimeLiteral;
            if ( !info.gradeOverride && !info.runtimeOverride )
                info.note = "class generated by " + macro->first
                            + " (no override in the macro body)";
        }
        else
        {
            info.operatorClass = s.className;
            info.note = "class declaration not located in src scan";
        }
        result.emplace( s.operatorId, std::move( info ) );
    }
    return result;
}

std::map<std::string, ContractExemption> loadContractExemptions(
    const std::string &sourceRoot, std::string &error )
{
    std::map<std::string, ContractExemption> out;
    const std::filesystem::path path = std::filesystem::path( sourceRoot )
                                       / "data" / "contracts" / "contract_exemptions.json";
    Json::Value doc;
    if ( !readJsonFile( path.string(), doc ) )
    {
        if ( std::filesystem::exists( path ) )
            error = "contract_exemptions.json exists but cannot be parsed";
        return out; // absent = no exemptions; malformed = loud error
    }
    if ( !doc.isObject() || !doc.isMember( "schema" ) || !doc["schema"].isString()
         || doc["schema"].asString() != "exp.contract_exemptions.v1" )
    {
        error = "contract_exemptions.json: schema must be exp.contract_exemptions.v1";
        return out;
    }
    if ( !doc.isMember( "exemptions" ) || !doc["exemptions"].isArray() )
    {
        error = "contract_exemptions.json: exemptions array is required";
        return out;
    }
    for ( const Json::Value &entry : doc["exemptions"] )
    {
        if ( !entry.isObject() || !entry.isMember( "operatorId" )
             || !entry["operatorId"].isString() || !entry.isMember( "reason" )
             || !entry["reason"].isString() || !entry.isMember( "evidence" )
             || !entry["evidence"].isString() )
        {
            error = "contract_exemptions.json: operatorId/reason/evidence must be strings";
            return out;
        }
        ContractExemption e;
        e.operatorId = entry["operatorId"].asString();
        e.reason = entry["reason"].asString();
        e.evidence = entry["evidence"].asString();
        if ( e.operatorId.empty() || e.reason.empty() || e.evidence.empty() )
        {
            error = "contract_exemptions.json: operatorId/reason/evidence are required";
            return out;
        }
        if ( !out.emplace( e.operatorId, e ).second )
        {
            error = "contract_exemptions.json: duplicate operatorId " + e.operatorId;
            out.clear(); // a rejected file contributes no partial exemption set
            return out;
        }
    }
    return out;
}

DeterminismCensus buildDeterminismCensus( const std::string &sourceRoot )
{
    DeterminismCensus census;
    const auto overrides = scanDeterminismOverrides( sourceRoot );
    const auto directStamps = scanDirectSchemaStamps( sourceRoot );
    std::string exemptionError;
    const auto exemptions = loadContractExemptions( sourceRoot, exemptionError );
    if ( !exemptionError.empty() )
        census.notes.push_back( exemptionError );

    for ( const auto &[id, info] : overrides )
    {
        DeterminismCensusEntry e;
        e.operatorId = id;
        e.prefix = prefixOf( id );
        e.source = info;
        // The published grade fact is the class override when present;
        // otherwise a DIRECT schema stamp (`stampDeterminismGrade( root,
        // "..." )` inside the class's schema()) explains the published
        // value. Neither present → the schema publishes nothing (unproven).
        if ( info.gradeOverride )
            e.schemaGrade = info.gradeLiteral;
        else if ( info.classFound )
        {
            const auto stampIt = directStamps.find( info.operatorClass );
            e.schemaGrade = stampIt == directStamps.end() ? std::string()
                                                          : stampIt->second;
        }
        else
            e.schemaGrade.clear();
        // Runtime grade: the scanned literal, or the framework default
        // (RSOperator::determinism() == BitExact, rs_operator.h L170).
        if ( info.runtimeOverride )
        {
            if ( info.runtimeLiteral == "Tolerance" )
                e.runtimeGrade = "tolerance";
            else if ( info.runtimeLiteral == "BitExact" )
                e.runtimeGrade = "bit_exact";
            else
            {
                // A scanned literal outside the closed runtime vocabulary is
                // unknown evidence, never bit-exact proof.
                e.runtimeGrade.clear();
                if ( !e.source.note.empty() )
                    e.source.note += " ";
                e.source.note += "unknown runtime determinism literal '" +
                                 info.runtimeLiteral + "'";
            }
        }
        else
            e.runtimeGrade = "bit_exact"; // framework default

        // Knowledge layer: capability sidecar claim (absent file = "").
        Json::Value sidecar;
        const std::string sidecarPath = ( std::filesystem::path( sourceRoot )
                                          / "data" / "processing" / "algorithm_meta"
                                          / "capability"
                                          / ( slugForSidecar( id ) + ".json" ) )
                                          .string();
        if ( readJsonFile( sidecarPath, sidecar ) )
        {
            if ( sidecar.isObject() && sidecar["capability"].isObject() )
            {
                const Json::Value &det = sidecar["capability"]["determinism"];
                if ( det.isObject() && det["grade"].isString() )
                    e.sidecarGrade = det["grade"].asString();
                if ( det.isObject() && det["stochastic"].isBool() )
                    e.sidecarStochastic = det["stochastic"].asBool() ? "true" : "false";
            }
        }

        // Contract membership or exemption.
        if ( const ScientificContract *c = findScientificContract( id ) )
        {
            e.hasScientificContract = true;
            e.seedPolicy = c->seedPolicy;
        }
        if ( const auto it = exemptions.find( id ); it != exemptions.end() )
        {
            e.exempted = true;
            e.exemptionReason = it->second.reason;
        }
        census.entries.push_back( std::move( e ) );
    }
    std::sort( census.entries.begin(), census.entries.end(),
               []( const DeterminismCensusEntry &a, const DeterminismCensusEntry &b ) {
                   return a.operatorId < b.operatorId;
               } );
    return census;
}

Json::Value determinismCensusToJson( const DeterminismCensus &census )
{
    Json::Value doc;
    doc["schema"] = "exp.determinism_census.v1";
    doc["entryCount"] = static_cast<Json::ArrayIndex>( census.entries.size() );
    for ( const std::string &note : census.notes )
        doc["notes"].append( note );
    for ( const DeterminismCensusEntry &e : census.entries )
    {
        Json::Value row;
        row["operatorId"] = e.operatorId;
        row["prefix"] = e.prefix;
        row["schemaGrade"] = e.schemaGrade;
        row["runtimeGrade"] = e.runtimeGrade;
        row["sidecarGrade"] = e.sidecarGrade;
        row["sidecarStochastic"] = e.sidecarStochastic;
        row["hasScientificContract"] = e.hasScientificContract;
        row["seedPolicy"] = e.seedPolicy;
        row["exempted"] = e.exempted;
        if ( e.exempted )
            row["exemptionReason"] = e.exemptionReason;
        row["source"]["class"] = e.source.operatorClass;
        row["source"]["file"] = e.source.file;
        row["source"]["classFound"] = e.source.classFound;
        row["source"]["gradeOverride"] = e.source.gradeOverride;
        if ( e.source.gradeOverride )
            row["source"]["gradeLiteral"] = e.source.gradeLiteral;
        row["source"]["runtimeOverride"] = e.source.runtimeOverride;
        if ( e.source.runtimeOverride )
            row["source"]["runtimeLiteral"] = e.source.runtimeLiteral;
        row["source"]["baseDepth"] = e.source.baseDepth;
        if ( !e.source.note.empty() )
            row["source"]["note"] = e.source.note;
        doc["entries"].append( std::move( row ) );
    }
    return doc;
}

} // namespace sicnu::contracts
