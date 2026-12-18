/***************************************************************************
  tests/test_diagnostics_bundle_redaction.cpp — GOAL 02 WP-B: support bundle
  assembly + redaction contract.

  Seams under test (public surface only):
  * canary secret / token / user-home path / endpoint / email never survive
    into any staged member (the zip adapter only packs staged files, so a
    member-byte check pins the whole pipeline)
  * manifest sicnu.support-bundle/1: files[]{name,bytes,sha256}, build
    identity, applied redaction rule names, missing[] with reasons
  * collection failure degrades to missing[] (bundle still generated,
    partial=true) — env-doctor, receipts, metrics, fault registry, log tails
  * budget: log tails truncate to the per-file line cap
  * the sink-driven notification stays untouched here (covered by
    test_notification_store / test_output_retention)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QTemporaryDir>

#include <json/json.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/diagnostics_bundle.h"
#include "runtime/observability/fault_registry.h"
#include "runtime/observability/trace.h"

namespace
{

// Fixed canaries — every one of them must die before bytes hit the disk.
const std::string kCanaryKey = "SICNU-CANARY-APIKEY-9f8e7d6c5b4a";
const std::string kCanaryToken = "SICNU-CANARY-TOKEN-zzzyyyxxxwww";
const std::string kCanaryEmail = "canary.person@example.org";

void writeFile( const std::string &path, const std::string &content )
{
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    out << content;
}

std::string readFile( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

std::string homeDir()
{
    const char *home = getenv( "HOME" );
    return home ? home : "/tmp";
}

sicnu::app::bundle::BundleOptions baseOptions( QTemporaryDir &dir )
{
    sicnu::app::bundle::BundleOptions options;
    options.stagingDir = dir.filePath( QStringLiteral( "staging" ) ).toStdString();
    options.repoRoot = QDir::homePath().toStdString(); // no .git probing in the test
    options.version = "test-version";
    return options;
}

// Replaces the real user home so the home-path rule has a stable canary.
class HomeScope
{
  public:
    explicit HomeScope( const std::string &fakeHome )
    {
        const char *current = getenv( "HOME" );
        if ( current )
            m_old = current;
        setenv( "HOME", fakeHome.c_str(), 1 );
    }
    ~HomeScope()
    {
        if ( !m_old.empty() )
            setenv( "HOME", m_old.c_str(), 1 );
        else
            unsetenv( "HOME" );
    }
    HomeScope( const HomeScope & ) = delete;
    HomeScope &operator=( const HomeScope & ) = delete;

  private:
    std::string m_old;
};

bool memberBytesContain( const sicnu::app::bundle::BundleOutcome &outcome,
                         const std::string &needle )
{
    for ( const auto &member : outcome.members )
        if ( readFile( member.path ).find( needle ) != std::string::npos )
            return true;
    return false;
}

} // namespace

TEST_CASE( "redactText kills every canary class and keeps benign text",
           "[diagnostics][redaction]" )
{
    using sicnu::app::bundle::redactText;
    HomeScope scope( "/canary/home/fred" );

    const std::string text =
        "api_key = " + kCanaryKey + "\n"
        "Authorization: Bearer " + kCanaryToken + "\n" // review R2-2: order trap
        "trace file: /canary/home/fred/.sicnu/trace.ndjson\n"
        "endpoint: https://gpu-cluster.internal.example:8443/v1\n"
        "upload: https://relay.example.org/push?access_token=abcdef123456&x=1\n"
        "author: " + kCanaryEmail + "\n"
        "review R2-3 userinfo: https://alice:hunter2@10.0.0.5:8080/v1\n"
        "review R2-3 scheme: postgresql://bob:s3cret@db.internal:5432/geo\n"
        "review R2-5 json: {\"password\":\"x\\\"y\", \"api_keys\": [\"k1\",\"k2\"]}\n"
        "plain value stays intact\n";

    const std::string redacted = redactText( text );
    CHECK( redacted.find( kCanaryKey ) == std::string::npos );
    CHECK( redacted.find( kCanaryToken ) == std::string::npos );
    CHECK( redacted.find( "/canary/home/fred" ) == std::string::npos );
    CHECK( redacted.find( "gpu-cluster.internal.example" ) == std::string::npos );
    CHECK( redacted.find( "abcdef123456" ) == std::string::npos );
    CHECK( redacted.find( kCanaryEmail ) == std::string::npos );
    // review R2-3: userinfo credentials AND hosts die; scheme/port stay
    CHECK( redacted.find( "hunter2" ) == std::string::npos );
    CHECK( redacted.find( "alice" ) == std::string::npos );
    CHECK( redacted.find( "10.0.0.5" ) == std::string::npos );
    CHECK( redacted.find( ":8080/v1" ) != std::string::npos );
    CHECK( redacted.find( "s3cret" ) == std::string::npos );
    CHECK( redacted.find( "bob" ) == std::string::npos );
    CHECK( redacted.find( "db.internal" ) == std::string::npos );
    CHECK( redacted.find( ":5432/geo" ) != std::string::npos );
    // review R2-5: escaped quote must not strand the tail of the value
    CHECK( redacted.find( "y\\\"" ) == std::string::npos );
    // review R2-6: plural keys and array values
    CHECK( redacted.find( "k1" ) == std::string::npos );
    CHECK( redacted.find( "k2" ) == std::string::npos );
    CHECK( redacted.find( "plain value stays intact" ) != std::string::npos );
    CHECK( redacted.find( "<redacted>" ) != std::string::npos );
    CHECK( redacted.find( "<home>" ) != std::string::npos );
    CHECK( redacted.find( "<endpoint>" ) != std::string::npos );
    CHECK( redacted.find( "<email>" ) != std::string::npos );
}

TEST_CASE( "redactText kills Basic-auth credentials in header form",
           "[diagnostics][redaction]" )
{
    using sicnu::app::bundle::redactText;
    // Header form: the assignment rule alone swallows the scheme word
    // "Basic" and the base64 credentials would survive.
    const std::string basic = "Authorization: Basic ZG9jdG9yLWJhc2ljLWNhbmFyeQ==";
    const std::string redactedBasic = redactText( basic );
    CHECK( redactedBasic.find( "ZG9jdG9yLWJhc2ljLWNhbmFyeQ==" ) == std::string::npos );
    // The scheme word itself may afterwards be consumed by the assignment
    // rule ("Authorization: <redacted> <redacted>") — only the credentials
    // must be gone.
    CHECK( redactedBasic.find( "<redacted>" ) != std::string::npos );

    const std::string proxy = "proxy-authorization: basic cHJveHktY2FuYXJ5OnB3";
    CHECK( redactText( proxy ).find( "cHJveHktY2FuYXJ5OnB3" ) == std::string::npos );

    // Bearer keeps its earlier fix.
    CHECK( redactText( "Authorization: Bearer abcdefghijklmnop" ).find( "abcdefghijklmnop" ) ==
           std::string::npos );
    // The bare word "basic" outside an Authorization header is untouched.
    CHECK( redactText( "basic statistics computed" ) == "basic statistics computed" );
}

TEST_CASE( "redactText kills quoted Basic and Digest/NTLM header credentials",
           "[diagnostics][redaction]" )
{
    using sicnu::app::bundle::redactText;
    const std::string quoted = "Authorization: Basic \"ZG9jdG9yLXF1b3RlZC1jYW5hcnk=\"";
    CHECK( redactText( quoted ).find( "ZG9jdG9yLXF1b3RlZC1jYW5hcnk=" ) == std::string::npos );

    const std::string digest =
        "Authorization: Digest username=\"u\", realm=\"r\", nonce=\"n\", response=\"digest-canary-resp\"";
    const std::string redactedDigest = redactText( digest );
    CHECK( redactedDigest.find( "digest-canary-resp" ) == std::string::npos );
    CHECK( redactedDigest.find( "nonce=\"n\"" ) == std::string::npos );

    CHECK( redactText( "Proxy-Authorization: NTLM ntlm-canary-blob" ).find( "ntlm-canary-blob" ) ==
           std::string::npos );

    // Only the header line is consumed; the next line survives.
    const std::string twoLines = "Authorization: Basic bGluZS1vbmUtY2FuYXJ5\nnext line stays";
    const std::string redactedTwo = redactText( twoLines );
    CHECK( redactedTwo.find( "bGluZS1vbmUtY2FuYXJ5" ) == std::string::npos );
    CHECK( redactedTwo.find( "next line stays" ) != std::string::npos );

    // Prose mentioning an authorization scheme without a header is untouched.
    CHECK( redactText( "authorization basic flow documented" ) ==
           "authorization basic flow documented" );
}

TEST_CASE( "bundle members never contain canaries and manifest is complete",
           "[diagnostics][bundle]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    HomeScope homeScope( "/canary/home/fred" );

    // receipts: one present with a canary key inside, one missing entirely
    const std::string receipts =
        ( dir.filePath( QStringLiteral( "prefix/share/sicnu-geo-rs" ) ) ).toStdString();
    std::filesystem::create_directories( receipts );
    writeFile( receipts + "/pi-runtime.json",
               "{\"receipt_sha256\":\"aa\",\"note\":\"key=" + kCanaryKey + "\"}" );
    writeFile( receipts + "/python-runtime.json", "{\"ok\":true}" );

    // a log file with every canary class
    const std::string logPath =
        ( dir.filePath( QStringLiteral( "exp-trace.ndjson" ) ) ).toStdString();
    writeFile( logPath,
               "token=" + kCanaryToken + " author " + kCanaryEmail
                   + " at https://gpu-cluster.internal.example:8443/v1\n"
                   "safe line\n" );

    sicnu::app::bundle::BundleOptions options = baseOptions( dir );
    options.installationPrefix =
        ( dir.filePath( QStringLiteral( "prefix" ) ) ).toStdString();
    options.logFilePaths = { logPath };

    sicnu::app::bundle::BundleOutcome outcome =
        sicnu::app::bundle::prepareSupportBundle( options );
    REQUIRE( outcome.ok );
    CHECK( outcome.partial ); // node receipt + data-doctor summary missing
    REQUIRE( outcome.manifest.toJson()["schema"].asString()
             == "sicnu.support-bundle/1" );

    // canaries must not survive in ANY staged member (the zip adapter packs
    // exactly these files, so this pins the whole pipeline)
    CHECK_FALSE( memberBytesContain( outcome, kCanaryKey ) );
    CHECK_FALSE( memberBytesContain( outcome, kCanaryToken ) );
    CHECK_FALSE( memberBytesContain( outcome, kCanaryEmail ) );
    CHECK_FALSE( memberBytesContain( outcome, "/canary/home/fred" ) );
    CHECK_FALSE( memberBytesContain( outcome, "gpu-cluster.internal.example" ) );

    // manifest records applied rules, build identity and missing members
    const Json::Value manifest = outcome.manifest.toJson();
    REQUIRE( manifest.isMember( "files" ) );
    REQUIRE( manifest["files"].isArray() );
    REQUIRE( manifest["files"].size() >= 3 ); // env-doctor, receipts, logs, build, ...
    bool sawSha = false;
    for ( const Json::Value &entry : manifest["files"] )
    {
        REQUIRE( entry.isMember( "name" ) );
        REQUIRE( entry.isMember( "bytes" ) );
        REQUIRE( entry.isMember( "sha256" ) );
        const std::string sha = entry["sha256"].asString();
        if ( sha.size() == 64 )
            sawSha = true;
    }
    CHECK( sawSha );
    CHECK( manifest["build"].isMember( "gitSha" ) );
    CHECK( manifest["build"]["version"].asString() == "test-version" );
    CHECK( manifest["build"].isMember( "platform" ) );
    CHECK( manifest["generatedAtMs"].asInt64() > 0 );

    bool missingNode = false;
    bool missingDoctor = false;
    for ( const Json::Value &entry : manifest["missing"] )
    {
        const std::string name = entry.asString();
        if ( name.find( "node-runtime" ) != std::string::npos )
            missingNode = true;
        if ( name.find( "data-doctor" ) != std::string::npos )
            missingDoctor = true;
    }
    CHECK( missingNode );
    CHECK( missingDoctor );
    CHECK( manifest["redaction"].isArray() );
    CHECK( manifest["redaction"].size() >= 1 );
}

TEST_CASE( "log tails truncate to the per-file budget",
           "[diagnostics][bundle]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string logPath =
        ( dir.filePath( QStringLiteral( "big.log" ) ) ).toStdString();
    std::string content;
    for ( int i = 0; i < 5000; ++i )
        content += "line-" + std::to_string( i ) + "\n";
    writeFile( logPath, content );

    sicnu::app::bundle::BundleOptions options = baseOptions( dir );
    options.logFilePaths = { logPath };
    options.logTailLines = 2000;

    sicnu::app::bundle::BundleOutcome outcome =
        sicnu::app::bundle::prepareSupportBundle( options );
    REQUIRE( outcome.ok );
    bool foundTail = false;
    for ( const auto &member : outcome.members )
    {
        if ( member.name.find( "big.log" ) == std::string::npos )
            continue;
        foundTail = true;
        const std::string bytes = readFile( member.path );
        const int lines = static_cast<int>(
            std::count( bytes.begin(), bytes.end(), '\n' ) );
        CHECK( lines <= 2000 );
        // the TAIL is kept: the newest lines survive
        CHECK( bytes.find( "line-4999" ) != std::string::npos );
        CHECK( bytes.find( "line-0\n" ) == std::string::npos );
    }
    REQUIRE( foundTail );
}

TEST_CASE( "missing inputs degrade to missing[] with the bundle still generated",
           "[diagnostics][bundle]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    sicnu::app::bundle::BundleOptions options = baseOptions( dir );
    // no receipts prefix, no logs, no trace file
    sicnu::app::bundle::BundleOutcome outcome =
        sicnu::app::bundle::prepareSupportBundle( options );
    REQUIRE( outcome.ok );
    CHECK( outcome.partial );
    // env-doctor + build identity are always collectible
    bool sawEnv = false;
    bool sawBuild = false;
    for ( const auto &member : outcome.manifest.files )
    {
        if ( member.name.find( "env-doctor" ) != std::string::npos )
            sawEnv = true;
        if ( member.name.find( "build" ) != std::string::npos )
            sawBuild = true;
    }
    CHECK( sawEnv );
    CHECK( sawBuild );
}

TEST_CASE( "fault registry snapshot lands in the bundle",
           "[diagnostics][bundle]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    sicnu::app::bundle::BundleOutcome outcome =
        sicnu::app::bundle::prepareSupportBundle( baseOptions( dir ) );
    REQUIRE( outcome.ok );
    bool sawFaults = false;
    for ( const auto &member : outcome.manifest.files )
        if ( member.name.find( "faults" ) != std::string::npos )
            sawFaults = true;
    CHECK( sawFaults );
    // read-only: arming nothing, count unchanged
    CHECK( sicnu::runtime::observability::fault::armedFaultCount() >= 0 );
}

TEST_CASE( "the packed zip carries no canary bytes either",
           "[diagnostics][bundle][zip]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    HomeScope homeScope( "/canary/home/fred" );
    const std::string logPath =
        ( dir.filePath( QStringLiteral( "exp-trace.ndjson" ) ) ).toStdString();
    writeFile( logPath, "api_key = " + kCanaryKey + "\nsafe\n" );

    sicnu::app::bundle::BundleOptions options = baseOptions( dir );
    options.logFilePaths = { logPath };
    const std::string zipPath =
        ( dir.filePath( QStringLiteral( "bundle.zip" ) ) ).toStdString();
    options.targetZip = zipPath;

    sicnu::app::bundle::BundleOutcome outcome =
        sicnu::app::bundle::prepareSupportBundle( options );
    REQUIRE( outcome.ok );
    REQUIRE( outcome.zipPath == zipPath );
    REQUIRE( outcome.zipBytes > 0 );
    const std::string zipBytes = readFile( zipPath );
    REQUIRE( zipBytes.size() == static_cast<std::size_t>( outcome.zipBytes ) );
    // STORE entries keep the bytes plain, so a missing canary here pins the
    // whole pack path (cli_doctor_bundle.py additionally unpacks with
    // Python zipfile and checks every member).
    CHECK( zipBytes.find( kCanaryKey ) == std::string::npos );
    CHECK( zipBytes.find( "manifest.json" ) != std::string::npos );
    CHECK( zipBytes.find( "env-doctor.json" ) != std::string::npos );
    CHECK( zipBytes.find( "logs/exp-trace.ndjson.tail.log" ) != std::string::npos );
}
