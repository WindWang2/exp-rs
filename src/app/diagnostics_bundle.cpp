// diagnostics_bundle.cpp — see diagnostics_bundle.h. Members: env-doctor,
// data-doctor summary, Pi/Python/Node receipts, agent.run.metrics from the
// live trace sink, fault-registry snapshot, redacted log tails and the
// build identity. Every textual member passes redactText before it is
// written; the manifest is written last and lists the members it covers.
#include "platform/jsonio.h"
#include <system_error>
#include "geospatial/util/atomic_fs.h"
#include "app/diagnostics_bundle.h"

#include "app/notification_store.h"  // notificationNowMs (review R2-1)
#include "geospatial/doctor/env_doctor.h"
#include "processing/framework/output_export.h"
#include "runtime/observability/fault_registry.h"
#include "runtime/observability/trace.h"

#include <json/json.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <cstdlib>

#include "platform/portable.h"  // portable::pid() — getpid()/_getpid() shim (Windows-safe)

namespace sicnu::app::bundle
{
namespace
{

namespace trace = sicnu::runtime::observability::trace;
namespace fault = sicnu::runtime::observability::fault;

const std::regex &secretAssignmentPattern()
{
    // three flat groups: keyword (plural-tolerant — review R2-6), separator,
    // value (JSON-escape-aware quoted form — review R2-5) → "$1$2<redacted>"
    static const std::regex pattern(
        R"rx((api[_-]?keys?|tokens?|secrets?|passwords?|passwds?|pwds?|authorizations?|credentials?|keys?)(["']?\s*[:=]\s*)("(?:[^"\\]|\\.)*"|\S+))rx",
        std::regex::icase );
    return pattern;
}

const std::regex &bearerPattern()
{
    static const std::regex pattern(
        R"((\bbearer\s+)([A-Za-z0-9._~+/=-]{8,}))", std::regex::icase );
    return pattern;
}

const std::regex &basicAuthPattern()
{
    // "Authorization: <scheme> <credentials>" (also Proxy-Authorization) in
    // header form, for Basic / Digest / Negotiate / NTLM: without this rule
    // the secret-assignment rule consumes only the literal scheme word
    // (e.g. "Basic") as the value and the credentials survive — including
    // quoted credentials and Digest's comma-separated parameters, which run
    // to the end of the header line. The quoted JSON form
    // ("Authorization": "Basic ...") is already swallowed whole by the
    // assignment rule's quoted-value branch; there the scheme word is
    // preceded by a quote, not by "authorization:", so this rule leaves it
    // to the assignment rule.
    static const std::regex pattern(
        R"rx((\b(?:proxy-)?authorization\s*:\s*)((?:basic|digest|negotiate|ntlm)\b[^\r\n]*))rx",
        std::regex::icase );
    return pattern;
}

const std::regex &querySecretPattern()
{
    static const std::regex pattern(
        R"(([?&](?:access_)?(?:key|token|sig|signature))=([^&\s"]+))",
        std::regex::icase );
    return pattern;
}

const std::regex &endpointPattern()
{
    // scheme + optional userinfo credentials (dropped entirely — review
    // R2-3) + host + optional port; covers the connection-string schemes
    // that actually appear in logs.
    static const std::regex pattern(
        R"rx(((?:https?|tcp|wss?|postgresql|mysql|redis|ssh|ftp)://)(?:([^/@\s:]+):([^/@\s]+)@)?([^/\s:"']+)((:\d+)?))rx" );
    return pattern;
}

const std::regex &emailPattern()
{
    static const std::regex pattern(
        R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})" );
    return pattern;
}

std::string literalReplace( std::string text, const std::string &needle,
                            const std::string &replacement )
{
    if ( needle.empty() )
        return text;
    std::string::size_type position = 0;
    while ( ( position = text.find( needle, position ) ) != std::string::npos )
    {
        text.replace( position, needle.size(), replacement );
        position += replacement.size();
    }
    return text;
}

std::string homePath()
{
    // X-EN-04-F09: portable::envUtf8 — a narrow getenv returns ANSI bytes on
    // Windows, mangling non-ASCII profile roots before any path use.
    const std::string home = sicnu::portable::envUtf8( "HOME" );
    if ( !home.empty() )
        return home;
    return sicnu::portable::envUtf8( "USERPROFILE" );
}

std::string jsonToCompactText( const Json::Value &json )
{
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString( builder, json );
}

bool writeMember( const std::filesystem::path &stagingDir, const std::string &name,
                  const std::string &bytes, BundleManifest &manifest,
                  std::vector<BundleOutcome::Member> &members )
{
    const std::filesystem::path target = stagingDir / std::filesystem::path( name );
    std::error_code error;
    std::filesystem::create_directories( target.parent_path(), error );
    std::ofstream out( target, std::ios::binary | std::ios::trunc );
    if ( !out )
        return false;
    out << bytes;
    out.close();
    if ( !out )
        return false;
    BundleMember member;
    member.name = name;
    member.bytes = static_cast<long long>( bytes.size() );
    member.sha256 = sicnu::outputs::sha256HexFile( sicnu::portable::pathToUtf8( target ) );
    manifest.files.push_back( member );
    members.push_back( { name, sicnu::portable::pathToUtf8( target ) } );
    return true;
}

std::string readTextFile( const std::string &path )
{
    // UI3-01-F08: ifstream(std::string) opens through the Windows ANSI code
    // page. Bundle paths arrive as UTF-8 (user profile, chosen zip staging).
    std::ifstream in( sicnu::portable::nativeFilePathFromUtf8( path ), std::ios::binary );
    if ( !in )
        return {};
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

/// Window size for readTextFileTail: generous enough to cover the newest
/// metrics/tail lines of a very chatty trace, small enough that a multi-GB
/// trace log cannot balloon the bundle builder's RSS.
constexpr long long kTraceTailReadBytes = 16LL * 1024 * 1024;

/// Reads at most @p maxBytes from the END of @p path (UI3-01-F10): trace
/// logs can grow to multi-GB sizes and the bundle only ever consumes the
/// newest lines. When the file is larger than the window the partial first
/// line is dropped so line-oriented consumers never see a torn record.
std::string readTextFileTail( const std::string &path, long long maxBytes )
{
    std::ifstream in( sicnu::portable::nativeFilePathFromUtf8( path ), std::ios::binary );
    if ( !in )
        return {};
    in.seekg( 0, std::ios::end );
    const std::streamoff endPos = in.tellg();
    if ( endPos <= 0 )
        return {};
    const long long fileSize = static_cast<long long>( endPos );
    const long long window = std::min<long long>( maxBytes, fileSize );
    if ( window <= 0 )
        return {};
    in.seekg( static_cast<std::streamoff>( fileSize - window ), std::ios::beg );
    std::string text( static_cast<std::size_t>( window ), '\0' );
    in.read( text.data(), window );
    text.resize( static_cast<std::size_t>( in.gcount() ) );
    if ( text.empty() )
        return {};
    if ( window < fileSize )
    {
        // Drop the (almost certainly partial) first line of the window.
        const std::string::size_type firstNewline = text.find( '\n' );
        if ( firstNewline == std::string::npos )
            return {}; // window smaller than one line: nothing complete
        text.erase( 0, firstNewline + 1 );
    }
    return text;
}

/// Keeps the last @p tailLines lines (the newest survive, GOAL default 4).
std::string tailLines( const std::string &text, long long tailLinesLimit )
{
    if ( tailLinesLimit <= 0 )
        return {};
    std::vector<std::string> lines;
    std::string::size_type start = 0;
    while ( start <= text.size() )
    {
        const std::string::size_type end = text.find( '\n', start );
        if ( end == std::string::npos )
        {
            if ( start < text.size() )
                lines.push_back( text.substr( start ) );
            break;
        }
        lines.push_back( text.substr( start, end - start ) );
        start = end + 1;
    }
    const long long keep =
        std::min<long long>( tailLinesLimit, static_cast<long long>( lines.size() ) );
    std::string tail;
    for ( long long i = static_cast<long long>( lines.size() ) - keep;
          i < static_cast<long long>( lines.size() ); ++i )
    {
        tail += lines[static_cast<std::size_t>( i )];
        tail += '\n';
    }
    return tail;
}

Json::Value metricsFromTraceSink( long long limit )
{
    const std::shared_ptr<trace::ITraceSink> sink = trace::Trace::sink();
    if ( !sink )
        return Json::Value(); // null → missing[]
    Json::Value records( Json::arrayValue );
    auto appendEvent = [&records]( const trace::TraceEvent &event ) {
        Json::Value record;
        record["tsMs"] = static_cast<Json::Int64>( event.tsMs );
        record["run"] = event.run;
        record["event"] = event.event;
        record["status"] = event.status;
        Json::Value detail;
        const std::string document = std::string( "{ \"detail\": " ) + event.detail + " }";
        std::string error;
        // Bounded parse (X-IO-01-F04): trace detail strings can carry
        // externally-derived content; deep nesting must degrade to the raw
        // string fallback, never terminate the support-bundle export.
        if ( sicnu::jsonio::parseBounded( document, detail, &error ) )
            record["detail"] = detail["detail"];
        else
            record["detail"] = event.detail;
        records.append( record );
    };
    if ( auto ring = std::dynamic_pointer_cast<trace::RingTraceSink>( sink ) )
    {
        std::vector<trace::TraceEvent> events = ring->snapshot();
        std::vector<trace::TraceEvent> matched;
        for ( const trace::TraceEvent &event : events )
            if ( event.event == "agent.run.metrics" )
                matched.push_back( event );
        const long long keep = std::min<long long>( limit, static_cast<long long>( matched.size() ) );
        for ( long long i = static_cast<long long>( matched.size() ) - keep;
              i < static_cast<long long>( matched.size() ); ++i )
            appendEvent( matched[static_cast<std::size_t>( i )] );
        return records;
    }
    if ( auto file = std::dynamic_pointer_cast<trace::FileTraceSink>( sink ) )
    {
        const std::string activePath = file->activeFilePath();
        if ( activePath.empty() )
            return records;
        const std::string text = readTextFileTail( activePath, kTraceTailReadBytes );
        std::vector<std::string> matchedLines;
        std::string::size_type start = 0;
        while ( start <= text.size() )
        {
            const std::string::size_type end = text.find( '\n', start );
            const std::string line =
                ( end == std::string::npos ) ? text.substr( start )
                                             : text.substr( start, end - start );
            if ( line.find( "agent.run.metrics" ) != std::string::npos )
                matchedLines.push_back( line );
            if ( end == std::string::npos )
                break;
            start = end + 1;
        }
        const long long keep =
            std::min<long long>( limit, static_cast<long long>( matchedLines.size() ) );
        for ( long long i = static_cast<long long>( matchedLines.size() ) - keep;
              i < static_cast<long long>( matchedLines.size() ); ++i )
        {
            Json::Value line;
            std::string error;
            if ( sicnu::jsonio::parseBounded( matchedLines[static_cast<std::size_t>( i )], line, &error ) )
                records.append( line );
        }
        return records;
    }
    return Json::Value(); // unknown sink type → honest missing[]
}

std::string platformString()
{
#if defined( _WIN32 )
    return "windows";
#elif defined( __APPLE__ )
    return "macos";
#elif defined( __linux__ )
    return "linux";
#else
    return "unknown";
#endif
}

std::string readGitSha( const std::string &repoRoot )
{
    if ( repoRoot.empty() )
        return {};
    const std::filesystem::path head = sicnu::portable::pathFromUtf8( repoRoot ) / ".git" / "HEAD";
    const std::string headText = readTextFile( sicnu::portable::pathToUtf8( head ) );
    const std::string prefix = "ref: ";
    if ( headText.rfind( "gitdir:", 0 ) == 0 )
        return {}; // worktree pointer: resolving it leaks the main-repo path
    if ( headText.rfind( prefix, 0 ) != 0 )
    {
        std::string trimmed = headText;
        trimmed.erase( trimmed.find_last_not_of( " \n\r\t" ) + 1 );
        return trimmed;
    }
    std::string ref = headText.substr( prefix.size() );
    ref.erase( ref.find_last_not_of( " \n\r\t" ) + 1 );
    return readTextFile( sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( repoRoot ) / ".git" / ref ) );
}

// ---------------------------------------------------------------------------
// Minimal STORE-method zip writer (no compression dependency). Entries are
// byte-identical to the staged files, so the redaction contract above is
// directly observable in the archive bytes; any standard unzip tool and
// Python zipfile read it.
// ---------------------------------------------------------------------------

void putU16( std::string &out, unsigned value )
{
    out.push_back( static_cast<char>( value & 0xFF ) );
    out.push_back( static_cast<char>( ( value >> 8 ) & 0xFF ) );
}

void putU32( std::string &out, unsigned long value )
{
    for ( int i = 0; i < 4; ++i )
        out.push_back( static_cast<char>( ( value >> ( 8 * i ) ) & 0xFF ) );
}

uint32_t crc32Of( const std::string &bytes )
{
    // magic static → thread-safe lazy init (review R2-20)
    static const uint32_t *const table = [] {
        static uint32_t values[256];
        for ( uint32_t i = 0; i < 256; ++i )
        {
            uint32_t value = i;
            for ( int bit = 0; bit < 8; ++bit )
                value = ( value & 1 ) ? 0xEDB88320u ^ ( value >> 1 ) : value >> 1;
            values[i] = value;
        }
        return values;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for ( const char c : bytes )
        crc = table[( crc ^ static_cast<unsigned char>( c ) ) & 0xFF] ^ ( crc >> 8 );
    return crc ^ 0xFFFFFFFFu;
}

std::string packZip( const std::vector<std::pair<std::string, std::string>> &entries )
{
    std::string zip;
    std::string central;
    uint32_t entryCount = 0;
    for ( const auto &entry : entries )
    {
        const std::string &name = entry.first;
        const std::string &bytes = entry.second;
        const uint32_t crc = crc32Of( bytes );
        const uint32_t size = static_cast<uint32_t>( bytes.size() );
        const uint32_t offset = static_cast<uint32_t>( zip.size() );

        putU32( zip, 0x04034b50u ); // local file header signature
        putU16( zip, 20 );          // version needed
        putU16( zip, 0 );           // flags
        putU16( zip, 0 );           // method: STORE
        putU16( zip, 0 );           // mod time
        putU16( zip, 0x0021u );     // mod date (1980-01-01, deterministic)
        putU32( zip, crc );
        putU32( zip, size ); // compressed
        putU32( zip, size ); // uncompressed
        putU16( zip, static_cast<unsigned>( name.size() ) );
        putU16( zip, 0 ); // extra len
        zip.append( name );
        zip.append( bytes );

        putU32( central, 0x02014b50u ); // central directory signature
        putU16( central, 20 );          // version made by
        putU16( central, 20 );          // version needed
        putU16( central, 0 );           // flags
        putU16( central, 0 );           // method
        putU16( central, 0 );           // time
        putU16( central, 0x0021u );     // date
        putU32( central, crc );
        putU32( central, size );
        putU32( central, size );
        putU16( central, static_cast<unsigned>( name.size() ) );
        putU16( central, 0 ); // extra len
        putU16( central, 0 ); // comment len
        putU16( central, 0 ); // disk start
        putU16( central, 0 ); // internal attrs
        putU32( central, 0 ); // external attrs
        putU32( central, offset );
        central.append( name );
        ++entryCount;
    }
    const uint32_t centralOffset = static_cast<uint32_t>( zip.size() );
    zip.append( central );
    putU32( zip, 0x06054b50u ); // EOCD
    putU16( zip, 0 );
    putU16( zip, 0 );
    putU16( zip, entryCount );
    putU16( zip, entryCount );
    putU32( zip, static_cast<unsigned long>( central.size() ) );
    putU32( zip, centralOffset );
    putU16( zip, 0 );
    return zip;
}

bool writeAtomically( const std::filesystem::path &target, const std::string &bytes )
{
    // Canonical atomic publish (X-EN-04-F11): the previous implementation
    // removed the target BEFORE renaming the staging file — a rename
    // failure (or crash) in that window destroyed the old diagnostics
    // bundle permanently. atomic_fs renames with atomic-replace semantics
    // on both platforms: either the old file or the new file, never none.
    try
    {
        sicnu::geo::atomic_fs::writeFileAtomic(
            sicnu::portable::pathToUtf8( target ), [&bytes]( const std::string &staged ) {
                std::ofstream out( sicnu::portable::nativeFilePathFromUtf8( staged ),
                                   std::ios::binary | std::ios::trunc );
                if ( !out )
                    throw std::system_error( std::make_error_code( std::errc::io_error ),
                                             "cannot open staged diagnostics bundle" );
                out << bytes;
                out.close();
                if ( !out )
                    throw std::system_error( std::make_error_code( std::errc::io_error ),
                                             "short write to staged diagnostics bundle" );
            } );
    }
    catch ( const std::exception & )
    {
        return false;
    }
    return true;
}

} // namespace

std::vector<std::string> activeRedactionRules()
{
    return { "bearer-token", "basic-auth", "secret-assignment", "query-secret",
             "endpoint-host", "home-path", "email" };
}

std::vector<std::string> defaultTraceLogPaths()
{
    const char *flag = getenv( "SICNU_TRACE" );
    if ( !flag || !( flag[0] == '1' || flag[0] == 't' || flag[0] == 'T' ) )
        return {};
    std::filesystem::path dir;
    const std::string configuredDir = sicnu::portable::envUtf8( "SICNU_TRACE_DIR" );
    if ( !configuredDir.empty() )
        dir = sicnu::portable::pathFromUtf8( configuredDir );
    else
    {
        std::error_code ec;
        dir = std::filesystem::temp_directory_path( ec ) / "sicnu-trace";
        if ( ec )
            return {};
    }
    std::vector<std::string> paths;
    for ( const char *suffix : { "", ".1", ".2" } )
    {
        const std::filesystem::path candidate =
            dir / ( "exp-trace.ndjson" + std::string( suffix ) );
        std::error_code ec;
        if ( std::filesystem::exists( candidate, ec ) && !ec )
            paths.push_back( sicnu::portable::pathToUtf8( candidate ) );
    }
    return paths;
}

std::string redactText( const std::string &input )
{
    std::string text = input;
    // bearer runs BEFORE secret-assignment (review R2-2): otherwise the
    // assignment rule eats the literal word "Bearer" as the value of
    // "Authorization:" and the token itself survives.
    text = std::regex_replace( text, bearerPattern(), "$1<redacted>" );
    text = std::regex_replace( text, basicAuthPattern(), "$1<redacted>" );
    text = std::regex_replace( text, secretAssignmentPattern(), "$1$2<redacted>" );
    text = std::regex_replace( text, querySecretPattern(), "$1=<redacted>" );
    // userinfo credentials are dropped entirely, host → <endpoint>, port
    // kept (review R2-3)
    text = std::regex_replace( text, endpointPattern(), "$1<endpoint>$5" );
    const std::string home = homePath();
    if ( !home.empty() )
    {
        text = literalReplace( text, home, "<home>" );
        std::string escaped;
        for ( const char c : home )
        {
            if ( c == '\\' )
                escaped += "\\\\";
            else
                escaped += c;
        }
        if ( escaped != home )
            text = literalReplace( text, escaped, "<home>" ); // JSON-escaped form (R2-17)
    }
    text = std::regex_replace( text, emailPattern(), "<email>" );
    return text;
}

Json::Value BundleManifest::toJson() const
{
    Json::Value json;
    json["schema"] = "sicnu.support-bundle/1";
    json["generatedAtMs"] = static_cast<Json::Int64>( generatedAtMs );
    json["build"]["gitSha"] = gitSha.empty() ? "unknown" : gitSha;
    json["build"]["version"] = version.empty() ? "unknown" : version;
    json["build"]["platform"] = platform.empty() ? "unknown" : platform;
    json["redaction"] = Json::Value( Json::arrayValue );
    for ( const std::string &rule : redaction )
        json["redaction"].append( rule );
    json["missing"] = Json::Value( Json::arrayValue );
    for ( const std::string &entry : missing )
        json["missing"].append( entry );
    json["files"] = Json::Value( Json::arrayValue );
    for ( const BundleMember &member : files )
    {
        Json::Value entry;
        entry["name"] = member.name;
        entry["bytes"] = static_cast<Json::Int64>( member.bytes );
        entry["sha256"] = member.sha256;
        json["files"].append( entry );
    }
    return json;
}

BundleOutcome prepareSupportBundle( const BundleOptions &options )
{
    BundleOutcome outcome;
    BundleManifest &manifest = outcome.manifest;
    manifest.redaction = activeRedactionRules();
    manifest.version = options.version;
    manifest.gitSha = options.gitSha.empty() ? readGitSha( options.repoRoot )
                                             : options.gitSha;
    manifest.platform = platformString();
    manifest.generatedAtMs = sicnu::app::notificationNowMs();

    const std::filesystem::path stagingDir =
        sicnu::portable::pathFromUtf8( options.stagingDir );
    std::error_code fsError;
    std::filesystem::create_directories( stagingDir, fsError );
    if ( fsError )
    {
        outcome.stagingFailure = true;
        outcome.error = "cannot create staging directory: " + fsError.message();
        return outcome; // ok stays false
    }

    const auto startedAt = std::chrono::steady_clock::now();
    long long stagedBytes = 0;
    const auto outOfBudget = [&]() {
        if ( std::chrono::duration_cast<std::chrono::milliseconds>(
                 std::chrono::steady_clock::now() - startedAt )
                 .count()
             > options.collectBudgetMs )
        {
            manifest.missing.push_back( "collection (wall-clock budget exceeded)" );
            return true;
        }
        if ( stagedBytes > options.maxBundleBytes )
        {
            manifest.missing.push_back( "collection (size budget exceeded)" );
            return true;
        }
        return false;
    };
    const auto addMember = [&]( const std::string &name, const std::string &rawBytes,
                                bool redact ) {
        if ( outOfBudget() )
        {
            manifest.missing.push_back( name + " (budget)" );
            return;
        }
        const std::string bytes = redact ? redactText( rawBytes ) : rawBytes;
        stagedBytes += static_cast<long long>( bytes.size() );
        if ( !writeMember( stagingDir, name, bytes, manifest, outcome.members ) )
            manifest.missing.push_back( name + " (write failed)" );
    };

    // env-doctor — always collectible (pure in-memory probe).
    {
        const sicnu::geo::envcheck::EnvDoctorReport report =
            sicnu::geo::envcheck::runEnvironmentDoctor( {} );
        addMember( "env-doctor.json", jsonToCompactText( report.toJson() ), true );
    }

    // Crash record (session-resilience track, GOAL 02 WP-B) — the record the
    // signal handler wrote for the previous crash, plus its archived
    // sibling (crash-record-last.json, renamed once the recovery dialog has
    // consumed the active record). Both live under the user-level session
    // directory = QStandardPaths::AppDataLocation/<org>/<app>/session; the
    // same path rules are derived here because this Qt-free core cannot
    // call QStandardPaths: XDG_DATA_HOME|~/.local/share on Linux,
    // %APPDATA% on Windows, ~/Library/Application Support on macOS, then
    // /SICNU/SICNU GEO RS/session (org= SICNU, app= SICNU GEO RS).
    {
        std::filesystem::path appData;
#if defined( _WIN32 )
        const std::string appdataEnv = sicnu::portable::envUtf8( "APPDATA" );
        if ( !appdataEnv.empty() )
            appData = sicnu::portable::pathFromUtf8( appdataEnv );
#elif defined( __APPLE__ )
        const std::string homeEnv = sicnu::portable::envUtf8( "HOME" );
        if ( !homeEnv.empty() )
            appData = sicnu::portable::pathFromUtf8( homeEnv ) / "Library"
                      / "Application Support";
#else
        const std::string xdg = sicnu::portable::envUtf8( "XDG_DATA_HOME" );
        if ( !xdg.empty() )
            appData = sicnu::portable::pathFromUtf8( xdg );
        else
        {
            const std::string homeEnv = sicnu::portable::envUtf8( "HOME" );
            if ( !homeEnv.empty() )
                appData = sicnu::portable::pathFromUtf8( homeEnv ) / ".local" / "share";
        }
#endif
        const std::string sessionDir = appData.empty()
            ? std::string()
            : sicnu::portable::pathToUtf8( appData / "SICNU" / "SICNU GEO RS" / "session" );
        bool crashRecordStaged = false;
        if ( !sessionDir.empty() )
        {
            for ( const char *recordName :
                  { "crash-record.json", "crash-record-last.json" } )
            {
                const std::filesystem::path recordPath =
                    sicnu::portable::pathFromUtf8( sessionDir ) / recordName;
                const std::string bytes = readTextFile( sicnu::portable::pathToUtf8( recordPath ) );
                if ( bytes.empty() )
                    continue;
                addMember( recordName, bytes, true );
                crashRecordStaged = true;
            }
        }
        if ( !crashRecordStaged )
            manifest.missing.push_back(
                "crash-record.json (no crash recorded)" );
    }

    // fault registry — read-only snapshot, always collectible.
    {
        Json::Value faults( Json::arrayValue );
        for ( const fault::ArmedFaultSnapshot &snapshot : fault::armedFaults() )
        {
            Json::Value entry;
            entry["name"] = snapshot.name;
            entry["mode"] = static_cast<int>( snapshot.mode );
            entry["remaining"] = snapshot.remaining;
            entry["calls"] = static_cast<Json::UInt64>( snapshot.calls );
            entry["payload"] = snapshot.payload;
            faults.append( entry );
        }
        Json::Value document;
        document["schema"] = "sicnu.fault-snapshot/1";
        document["generatedAtMs"] =
            static_cast<Json::Int64>( manifest.generatedAtMs );
        document["faults"] = faults;
        addMember( "faults.json", jsonToCompactText( document ), true );
    }

    // build identity.
    {
        Json::Value build;
        build["schema"] = "sicnu.build-identity/1";
        build["gitSha"] = manifest.gitSha.empty() ? "unknown" : manifest.gitSha;
        build["version"] = manifest.version.empty() ? "unknown" : manifest.version;
        build["platform"] = manifest.platform;
        addMember( "build.json", jsonToCompactText( build ), false );
    }

    // Data Doctor summary — provider-dependent, honest missing[] otherwise.
    if ( options.doctorReportProvider )
    {
        const Json::Value report = options.doctorReportProvider();
        if ( report.isNull() )
            manifest.missing.push_back(
                "data-doctor-summary.json (no report available)" );
        else
            addMember( "data-doctor-summary.json", jsonToCompactText( report ), true );
    }
    else
    {
        manifest.missing.push_back( "data-doctor-summary.json (no provider)" );
    }

    // receipts — everything staged under <prefix>/share/sicnu-geo-rs.
    static const char *kReceipts[] = { "pi-runtime.json", "pi-product.json",
                                       "python-runtime.json",
                                       "node-runtime.json" };
    for ( const char *receipt : kReceipts )
    {
        const std::filesystem::path path =
            sicnu::portable::pathFromUtf8( options.installationPrefix ) / "share"
            / "sicnu-geo-rs" / receipt;
        const std::string text = readTextFile( sicnu::portable::pathToUtf8( path ) );
        if ( text.empty() )
            manifest.missing.push_back(
                std::string( "receipts/" ) + receipt + " (file not found)" );
        else
            addMember( std::string( "receipts/" ) + receipt, text, true );
    }

    // metrics — from the live trace sink; absent sink → missing[].
    {
        const Json::Value records = metricsFromTraceSink( options.metricsLimit );
        if ( records.isNull() || records.empty() )
            manifest.missing.push_back(
                "metrics/agent-run-metrics.json (trace sink unavailable)" );
        else
        {
            Json::Value document;
            document["schema"] = "sicnu.agent-metrics/1";
            document["records"] = records;
            addMember( "metrics/agent-run-metrics.json",
                       jsonToCompactText( document ), true );
        }
    }

    // log tails — provided paths only, tail + redact.
    if ( options.logFilePaths.empty() )
        manifest.missing.push_back( "logs (no sources configured)" );
    for ( const std::string &logPath : options.logFilePaths )
    {
        const std::string text = readTextFileTail( logPath, kTraceTailReadBytes );
        if ( text.empty() )
        {
            manifest.missing.push_back( logPath + " (unreadable)" );
            continue;
        }
        std::filesystem::path source = sicnu::portable::pathFromUtf8( logPath );
        const std::string name = "logs/" + sicnu::portable::pathToUtf8( source.filename() ) + ".tail.log";
        addMember( name, tailLines( text, options.logTailLines ), true );
    }

    // manifest last — lists everything above; the missing[] entries can
    // echo user-provided paths, so they pass the same redaction.
    for ( std::string &entry : manifest.missing )
        entry = redactText( entry );
    outcome.partial = !manifest.missing.empty();
    const std::string manifestText = jsonToCompactText( manifest.toJson() );
    if ( !writeMember( stagingDir, "manifest.json", manifestText, manifest,
                       outcome.members ) )
    {
        outcome.error = "cannot write manifest.json";
        return outcome;
    }

    // optional zip pack (adapters pass targetZip; staged files remain for
    // tests and inspection)
    if ( !options.targetZip.empty() )
    {
        std::vector<std::pair<std::string, std::string>> entries;
        for ( const BundleOutcome::Member &member : outcome.members )
            entries.emplace_back( member.name, readTextFile( member.path ) );
        const std::string zip = packZip( entries );
        const std::filesystem::path zipTarget = sicnu::portable::pathFromUtf8( options.targetZip );
        std::error_code parentError;
        std::filesystem::create_directories( zipTarget.parent_path(), parentError );
        if ( !writeAtomically( zipTarget, zip ) )
        {
            outcome.error = "cannot write " + options.targetZip;
            return outcome;
        }
        outcome.zipPath = options.targetZip;
        outcome.zipBytes = static_cast<long long>( zip.size() );
    }
    outcome.ok = true;
    return outcome;
}

} // namespace sicnu::app::bundle
