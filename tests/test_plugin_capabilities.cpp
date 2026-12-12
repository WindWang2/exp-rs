// tests/test_plugin_capabilities.cpp — structured capability declarations &
// resource quotas (isolation runtime 5.0).
#include <catch2/catch_test_macros.hpp>

#include "exprs/plugin_capabilities.h"
#include "exprs/plugin_diagnostics.h"
#include "exprs/plugin_quotas.h"
#include "exprs/path_policy.h"

#include <json/json.h>

#include <cstdlib>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using namespace exprs;

namespace {
/// Root anchors for path-expansion fixtures: absolute on the RUNNING
/// platform (the expansion logic rejects paths that are not anchored, so
/// drive-letter strings would fail closed on POSIX).
std::string anchorPath( const char *leaf )
{
    return ( std::filesystem::temp_directory_path() / leaf ).generic_string();
}

void writeEnvironment( const char *name, const char *value )
{
#ifdef _WIN32
    if ( value )
        ::_putenv_s( name, value );
    else
    {
        // MSVC documents FOO= through _putenv as the removal form.
        const std::string removal = std::string( name ) + "=";
        ::_putenv( removal.c_str() );
    }
#else
    if ( value )
        ::setenv( name, value, 1 );
    else
        ::unsetenv( name );
#endif
}

/// Restores one process environment variable even when a REQUIRE aborts the
/// test body. fromEnvironment() is process-global input; leaking a dirty
/// value would poison every following case in this binary.
class ScopedEnvVar
{
public:
    explicit ScopedEnvVar( const char *name )
        : mName( name )
    {
        if ( const char *current = std::getenv( name ) )
        {
            mHadValue = true;
            mOldValue = current;
        }
    }
    ~ScopedEnvVar()
    {
        writeEnvironment( mName.c_str(), mHadValue ? mOldValue.c_str() : nullptr );
    }

    ScopedEnvVar( const ScopedEnvVar & ) = delete;
    ScopedEnvVar &operator=( const ScopedEnvVar & ) = delete;

    void set( const char *value ) { writeEnvironment( mName.c_str(), value ); }

private:
    std::string mName;
    bool mHadValue = false;
    std::string mOldValue;
};

PluginQuota quotaWithEnvironment( const char *name, const char *value )
{
    ScopedEnvVar guard( name );
    guard.set( value );
    return PluginQuota::fromEnvironment();
}

bool hasParentTraversalComponent( const std::string &path )
{
    for ( const std::filesystem::path &component : std::filesystem::path( path ) )
        if ( component == ".." )
            return true;
    return false;
}
} // namespace

TEST_CASE( "empty capabilities parse to deny-all defaults", "[plugin][capabilities]" )
{
    const auto result = parsePluginAccess( Json::Value( Json::objectValue ),
                                           anchorPath( "cap-p/my-plugin" ),
                                           anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
    REQUIRE( result.ok() );
    REQUIRE( result.capabilities.fsReadRoots.empty() );
    REQUIRE( result.capabilities.fsWriteRoots.empty() );
    REQUIRE_FALSE( result.capabilities.network );
    REQUIRE_FALSE( result.capabilities.externalProcess );
    REQUIRE_FALSE( result.capabilities.destructive );
}

TEST_CASE( "path placeholders expand to canonical roots", "[plugin][capabilities]" )
{
    Json::Value fs( Json::objectValue );
    fs["read"] = Json::Value( Json::arrayValue );
    fs["read"].append( "${workspace}/inputs" );
    fs["read"].append( "${plugin}/data" );
    fs["write"] = Json::Value( Json::arrayValue );
    fs["write"].append( "${temp}/out" );
    Json::Value access( Json::objectValue );
    access["filesystem"] = fs;
    const std::string pluginRoot = anchorPath( "cap-p/my-plugin" );
    const std::string workspaceRoot = anchorPath( "cap-ws" );
    const std::string tempRoot = anchorPath( "cap-t" );
    const auto result = parsePluginAccess( access, pluginRoot, workspaceRoot, tempRoot );
    REQUIRE( result.ok() );

    const std::vector<std::string> expectedReadRoots{
        PathPolicy::canonical( workspaceRoot + "/inputs" ),
        PathPolicy::canonical( pluginRoot + "/data" ),
    };
    const std::vector<std::string> expectedWriteRoots{
        PathPolicy::canonical( tempRoot + "/out" ),
    };
    REQUIRE( expectedReadRoots.size() == 2 );
    REQUIRE( expectedWriteRoots.size() == 1 );
    for ( const std::string &root : expectedReadRoots )
        REQUIRE_FALSE( root.empty() );
    for ( const std::string &root : expectedWriteRoots )
        REQUIRE_FALSE( root.empty() );

    // Exact placement, not a substring either/or: swapping ${workspace} and
    // ${plugin} must change the ordered root list and fail this assertion.
    REQUIRE( result.capabilities.fsReadRoots == expectedReadRoots );
    REQUIRE( result.capabilities.fsWriteRoots == expectedWriteRoots );
    for ( const std::string &root : result.capabilities.fsReadRoots )
    {
        REQUIRE( PathPolicy::isAbsolute( root ) );
        REQUIRE_FALSE( hasParentTraversalComponent( root ) );
    }
    for ( const std::string &root : result.capabilities.fsWriteRoots )
    {
        REQUIRE( PathPolicy::isAbsolute( root ) );
        REQUIRE_FALSE( hasParentTraversalComponent( root ) );
    }
}

TEST_CASE( "${workspace} without a configured workspace fails closed", "[plugin][capabilities]" )
{
    Json::Value fs( Json::objectValue );
    fs["read"] = Json::Value( Json::arrayValue );
    fs["read"].append( "${workspace}/inputs" );
    Json::Value access( Json::objectValue );
    access["filesystem"] = fs;
    const auto result = parsePluginAccess( access, anchorPath( "cap-p/my-plugin" ), "", anchorPath( "cap-t" ) );
    REQUIRE_FALSE( result.ok() );
    // Fail closed: no grant may materialize from an unresolvable root.
    REQUIRE( result.capabilities.fsReadRoots.empty() );
    REQUIRE( result.errors.size() == 1 );
    REQUIRE( result.errors[0].find( "workspace" ) != std::string::npos );
}

TEST_CASE( "capability flags parse with typed errors", "[plugin][capabilities]" )
{
    Json::Value caps( Json::objectValue );
    caps["network"] = true;
    caps["externalProcess"] = true;
    caps["gpu"] = "cuda";
    caps["workspace"] = [] {
        Json::Value v( Json::objectValue );
        v["mutate"] = true;
        return v;
    }();
    caps["project"] = [] {
        Json::Value v( Json::objectValue );
        v["mutate"] = false;
        return v;
    }();
    caps["modelProvider"] = [] {
        Json::Value v( Json::objectValue );
        Json::Value frameworks( Json::arrayValue );
        frameworks.append( "onnx" );
        v["frameworks"] = frameworks;
        return v;
    }();
    caps["ui"] = true;
    caps["destructive"] = false;

    const auto result = parsePluginAccess( caps, anchorPath( "cap-p" ), anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
    REQUIRE( result.ok() );
    REQUIRE( result.capabilities.network );
    REQUIRE( result.capabilities.externalProcess );
    REQUIRE( result.capabilities.gpuHint == "cuda" );
    REQUIRE( result.capabilities.workspaceMutation );
    REQUIRE_FALSE( result.capabilities.projectMutation );
    REQUIRE( result.capabilities.modelFrameworks == std::vector<std::string>{ "onnx" } );
    REQUIRE( result.capabilities.uiContribution );
    REQUIRE_FALSE( result.capabilities.destructive );
}

TEST_CASE( "wrong-typed capabilities are validation errors", "[plugin][capabilities]" )
{
    Json::Value caps( Json::objectValue );
    caps["network"] = "yes";
    caps["gpu"] = 3;
    const auto result = parsePluginAccess( caps, anchorPath( "cap-p" ), anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
    REQUIRE_FALSE( result.ok() );
    REQUIRE( result.errors.size() == 2 );
}

TEST_CASE( "worker write gate is fail-closed on access parse errors", "[plugin][capabilities]" )
{
    // The worker-side decision used to be `ok() && !writeRoots.empty()` —
    // a manifest whose declared write root cannot expand in the worker's
    // context (e.g. ${workspace} with no workspace configured) parsed with
    // errors and silently turned the workDir gate OFF.
    const auto gateOffOldFormula = []( const PluginCapabilityParseResult &r ) {
        return r.ok() && !r.capabilities.fsWriteRoots.empty();
    };

    // Access-less manifest: no declarations, no errors -> gate stays off
    // (unchanged: no capability claims means no gate, same as today).
    const auto none = parsePluginAccess( Json::Value( Json::nullValue ),
                                         anchorPath( "cap-p" ), anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
    REQUIRE( none.ok() );
    REQUIRE( none.capabilities.fsWriteRoots.empty() );
    REQUIRE_FALSE( writeRootGateActive( none ) );

    // Declared write roots that resolve -> gate on (unchanged).
    {
        Json::Value fs( Json::objectValue );
        fs["write"] = Json::Value( Json::arrayValue );
        fs["write"].append( "${temp}/out" );
        Json::Value access( Json::objectValue );
        access["filesystem"] = fs;
        const auto r = parsePluginAccess( access, anchorPath( "cap-p" ),
                                          anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
        REQUIRE( r.ok() );
        REQUIRE( r.capabilities.fsWriteRoots.size() == 1 );
        REQUIRE( writeRootGateActive( r ) );
    }

    // Declared write root that cannot expand (workspace unset): the old
    // formula dropped the gate entirely; now it stays ON so every non-temp
    // workDir is refused.
    {
        Json::Value fs( Json::objectValue );
        fs["write"] = Json::Value( Json::arrayValue );
        fs["write"].append( "${workspace}/out" );
        Json::Value access( Json::objectValue );
        access["filesystem"] = fs;
        const auto r = parsePluginAccess( access, anchorPath( "cap-p" ), "", anchorPath( "cap-t" ) );
        REQUIRE_FALSE( r.ok() );
        REQUIRE_FALSE( r.errors.empty() );
        REQUIRE_FALSE( gateOffOldFormula( r ) ); // the pre-fix behavior: gate OFF
        REQUIRE( writeRootGateActive( r ) );
    }

    // A parse error unrelated to write roots is still fail-closed.
    {
        Json::Value access( Json::objectValue );
        access["network"] = "yes"; // wrong-typed leaf
        const auto r = parsePluginAccess( access, anchorPath( "cap-p" ),
                                          anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
        REQUIRE_FALSE( r.ok() );
        REQUIRE( r.capabilities.fsWriteRoots.empty() );
        REQUIRE_FALSE( gateOffOldFormula( r ) ); // pre-fix: gate OFF
        REQUIRE( writeRootGateActive( r ) );
    }

    // Read-only declarations parse clean with no write roots -> gate off
    // (unchanged).
    {
        Json::Value fs( Json::objectValue );
        fs["read"] = Json::Value( Json::arrayValue );
        fs["read"].append( "${workspace}/inputs" );
        Json::Value access( Json::objectValue );
        access["filesystem"] = fs;
        const auto r = parsePluginAccess( access, anchorPath( "cap-p" ),
                                          anchorPath( "cap-ws" ), anchorPath( "cap-t" ) );
        REQUIRE( r.ok() );
        REQUIRE( r.capabilities.fsWriteRoots.empty() );
        REQUIRE_FALSE( writeRootGateActive( r ) );
    }
}

TEST_CASE( "quota manifest parsing warns on junk and keeps ceilings for clamping", "[plugin][quotas]" )
{
    PluginQuota ceilings = PluginQuota::fromEnvironment();
    ceilings.maxRequestConcurrency = 2;
    ceilings.maxResponseBytes = 1024L * 1024L;

    Json::Value quotas( Json::objectValue );
    quotas["maxRequestConcurrency"] = 32;       // above ceiling -> clamped
    quotas["maxResponseBytes"] = Json::Value( Json::Int64( 1024 ) * 1024 * 1024 ); // above ceiling -> clamped
    quotas["requestDeadlineMs"] = 60000;        // legal, below default ceiling
    quotas["workerMemoryBytes"] = static_cast<Json::Int64>( 512LL * 1024LL * 1024LL );
    quotas["workerCpuRatePercent"] = 50;
    quotas["maxChildProcesses"] = 2;
    quotas["gpuHint"] = "cuda";

    PluginQuota quota;
    std::vector<std::string> warnings;
    quota.parseManifest( quotas, warnings );
    REQUIRE( warnings.empty() );
    quota.clampTo( ceilings );

    REQUIRE( quota.maxRequestConcurrency == 2 );
    REQUIRE( quota.maxResponseBytes == 1024L * 1024L );
    REQUIRE( quota.requestDeadlineMs == 60000 );
    REQUIRE( quota.workerMemoryBytes == 512LL * 1024LL * 1024LL );
    REQUIRE( quota.workerCpuRatePercent == 50 );
    REQUIRE( quota.maxChildProcesses == 2 );
    REQUIRE( quota.gpuHint == "cuda" );
}

TEST_CASE( "quota junk values produce warnings, not refusals", "[plugin][quotas]" )
{
    Json::Value quotas( Json::objectValue );
    quotas["maxRequestConcurrency"] = "many";
    quotas["gpuHint"] = 5;

    PluginQuota quota;
    std::vector<std::string> warnings;
    quota.parseManifest( quotas, warnings );
    REQUIRE( warnings.size() == 2 );
    // Defaults survived.
    REQUIRE( quota.maxRequestConcurrency == 4 );
}

TEST_CASE( "quota environment defaults parse", "[plugin][quotas]" )
{
    // Valid overrides must be observed first; otherwise an implementation
    // that ignored the environment entirely would pass every junk fallback
    // assertion below vacuously.
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CONCURRENCY", "7" ).maxRequestConcurrency == 7 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_DEADLINE_MS", "5000" ).requestDeadlineMs == 5000 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_RESPONSE_BYTES", "2048" ).maxResponseBytes == 2048 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_REQUEST_BYTES", "2048" ).maxRequestBytes == 2048 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_MEMORY_BYTES", "4096" ).workerMemoryBytes == 4096 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CPU_PERCENT", "37" ).workerCpuRatePercent == 37 );
    REQUIRE( quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CHILD_PROCESSES", "3" ).maxChildProcesses == 3 );

    // Dirty values are loud fallbacks to the compiled-in safe defaults. The
    // zero row is included only for variables whose contract disallows zero;
    // memory/cpu/child-process quotas deliberately use zero as a legal
    // "uncapped/platform default" value.
    const PluginQuota defaults;
    for ( const char *dirty : { "abc", "-1", "0", "65" } )
    {
        const PluginQuota quota = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CONCURRENCY", dirty );
        REQUIRE( quota.maxRequestConcurrency == defaults.maxRequestConcurrency );
    }
    for ( const char *dirty : { "abc", "-1", "0", "86400001" } )
    {
        const PluginQuota quota = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_DEADLINE_MS", dirty );
        REQUIRE( quota.requestDeadlineMs == defaults.requestDeadlineMs );
    }
    for ( const char *dirty : { "abc", "-1", "0", "68719476737" } ) // 64 GiB + 1
    {
        const PluginQuota response = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_RESPONSE_BYTES", dirty );
        REQUIRE( response.maxResponseBytes == defaults.maxResponseBytes );
        const PluginQuota request = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_REQUEST_BYTES", dirty );
        REQUIRE( request.maxRequestBytes == defaults.maxRequestBytes );
    }
    for ( const char *dirty : { "abc", "-1", "4611686018427387905" } ) // (1 << 62) + 1
    {
        const PluginQuota quota = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_MEMORY_BYTES", dirty );
        REQUIRE( quota.workerMemoryBytes == defaults.workerMemoryBytes );
    }
    for ( const char *dirty : { "abc", "-1", "101" } )
    {
        const PluginQuota quota = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CPU_PERCENT", dirty );
        REQUIRE( quota.workerCpuRatePercent == defaults.workerCpuRatePercent );
    }
    for ( const char *dirty : { "abc", "-1", "257" } )
    {
        const PluginQuota quota = quotaWithEnvironment( "SICNU_PLUGIN_QUOTA_CHILD_PROCESSES", dirty );
        REQUIRE( quota.maxChildProcesses == defaults.maxChildProcesses );
    }

    // Even after the dirty sweep, the live environment is restored and a
    // fresh parse remains inside the documented envelope.
    const PluginQuota quota = PluginQuota::fromEnvironment();
    REQUIRE( quota.maxRequestConcurrency >= 1 );
    REQUIRE( quota.maxRequestConcurrency <= 64 );
    REQUIRE( quota.requestDeadlineMs >= 1000 );
    REQUIRE( quota.maxResponseBytes >= 1024 );
    REQUIRE( quota.maxResponseBytes <= 1024L * 1024L * 1024L );
    REQUIRE( quota.maxRequestBytes >= 1024 );
    REQUIRE( quota.maxRequestBytes <= 1024L * 1024L * 1024L );
    REQUIRE( quota.workerMemoryBytes >= 0 );
    REQUIRE( quota.workerCpuRatePercent >= 0 );
    REQUIRE( quota.workerCpuRatePercent <= 100 );
    REQUIRE( quota.maxChildProcesses >= 0 );
    REQUIRE( quota.maxChildProcesses <= 256 );
}

TEST_CASE( "protocol 1.2 request-bytes quota parses, clamps and round-trips",
           "[plugin][quotas][p12]" )
{
    PluginQuota ceilings = PluginQuota::fromEnvironment();
    ceilings.maxRequestBytes = 4L * 1024L * 1024L;

    Json::Value quotas( Json::objectValue );
    quotas["maxRequestBytes"] = Json::Value( Json::Int64( 64 ) * 1024 * 1024 ); // above ceiling
    PluginQuota quota;
    std::vector<std::string> warnings;
    quota.parseManifest( quotas, warnings );
    REQUIRE( warnings.empty() );
    quota.clampTo( ceilings );
    REQUIRE( quota.maxRequestBytes == 4L * 1024L * 1024L );

    // A manifest may lower below the ceiling.
    Json::Value lower( Json::objectValue );
    lower["maxRequestBytes"] = Json::Value( Json::Int64( 8192 ) );
    PluginQuota lowered;
    std::vector<std::string> noWarnings;
    lowered.parseManifest( lower, noWarnings );
    lowered.clampTo( ceilings );
    REQUIRE( lowered.maxRequestBytes == 8192 );

    // The toJson projection carries the field (round-trip contract).
    const Json::Value json = quota.toJson();
    REQUIRE( json["maxRequestBytes"].asInt64() == 4L * 1024L * 1024L );

    // Out-of-range values warn and keep the default.
    Json::Value junk( Json::objectValue );
    junk["maxRequestBytes"] = 512; // below the 1024 floor
    PluginQuota refused;
    std::vector<std::string> warned;
    refused.parseManifest( junk, warned );
    REQUIRE( warned.size() == 1 );
    REQUIRE( refused.maxRequestBytes == 32L * 1024L * 1024L );
}

TEST_CASE( "capability enforcement matrix is present and honest", "[plugin][capabilities][p12]" )
{
    const auto matrix = exprs::pluginCapabilityEnforcementMatrix();
    REQUIRE( !matrix.empty() );

    // Stable contract names must be present exactly once per (capability,
    // runtimeScope) pair.
    std::map<std::string, int> seen;
    for ( const auto &entry : matrix )
        ++seen[ std::string( entry.capability ) + "@" + entry.runtimeScope ];
    for ( const auto &[ key, count ] : seen )
    {
        (void)key;
        REQUIRE( count == 1 );
    }

    // Honesty anchors: the refused-by-contract row for network must exist,
    // and the read-roots row must NOT claim enforcement (declaration +
    // validation only — reads of native code are not interceptable).
    bool networkRefused = false;
    bool inProcessFsHonest = false;
    for ( const auto &entry : matrix )
    {
        if ( std::string( entry.capability ) == "network"
             && entry.level == exprs::CapabilityEnforcementLevel::RefusedByContract )
            networkRefused = true;
        if ( std::string( entry.capability ) == "filesystem.readRoots"
             && entry.level == exprs::CapabilityEnforcementLevel::AuditOnly )
            inProcessFsHonest = true;
    }
    REQUIRE( networkRefused );
    REQUIRE( inProcessFsHonest );

    // JSON projection mirrors the table.
    const Json::Value json = exprs::pluginCapabilityEnforcementMatrixJson();
    REQUIRE( json.isArray() );
    REQUIRE( json.size() == matrix.size() );
}

TEST_CASE( "model framework gate honours explicit declarations only",
           "[plugin][capabilities][p12]" )
{
    Json::Value access( Json::objectValue );
    Json::Value modelProvider( Json::objectValue );
    Json::Value frameworks( Json::arrayValue );
    frameworks.append( "onnx" );
    modelProvider["frameworks"] = frameworks;
    access["modelProvider"] = modelProvider;

    REQUIRE( exprs::modelFrameworkAllowed( access, "onnx" ) );
    REQUIRE_FALSE( exprs::modelFrameworkAllowed( access, "cuda-trt" ) );

    // Declared modelProvider WITHOUT a frameworks list stays unbounded.
    Json::Value bare( Json::objectValue );
    bare["modelProvider"] = Json::Value( Json::objectValue );
    REQUIRE( exprs::modelFrameworkAllowed( bare, "anything" ) );

    // An access object WITHOUT modelProvider never gates (compat).
    Json::Value other( Json::objectValue );
    other["network"] = true;
    REQUIRE( exprs::modelFrameworkAllowed( other, "anything" ) );

    // No access object at all: pre-9.0 behavior (allow).
    REQUIRE( exprs::modelFrameworkAllowed( Json::Value(), "anything" ) );

    // accessBool is tri-state: declared true/false/absent.
    Json::Value withUi( Json::objectValue );
    withUi["ui"] = false;
    REQUIRE( exprs::accessBool( withUi, "ui" ) == 0 );
    withUi["ui"] = true;
    REQUIRE( exprs::accessBool( withUi, "ui" ) == 1 );
    REQUIRE( exprs::accessBool( Json::Value( Json::objectValue ), "ui" ) == -1 );
    REQUIRE( exprs::manifestDeclaresAccess( Json::Value( Json::objectValue ) ) );
    REQUIRE_FALSE( exprs::manifestDeclaresAccess( Json::Value() ) );
}

TEST_CASE( "pathIsWithinRoot contains and rejects exactly", "[plugin][capabilities]" )
{
    namespace fs = std::filesystem;
    const std::string root = ( fs::temp_directory_path() / "cap-within" ).generic_string();
    std::string resolved;

    // Direct containment (including the root itself and nested paths).
    REQUIRE( pathIsWithinRoot( root, root, resolved ) );
    REQUIRE( pathIsWithinRoot( root + "/nested/output", root, resolved ) );
    // Traversal that stays inside is fine; escaping is not.
    REQUIRE( pathIsWithinRoot( root + "/a/../b", root, resolved ) );
    REQUIRE_FALSE( pathIsWithinRoot( root + "/../escape", root, resolved ) );
    REQUIRE_FALSE( pathIsWithinRoot( "/tmp", root, resolved ) );
    // Sibling prefixes must not match ("cap-within-2" shares a prefix).
    REQUIRE_FALSE( pathIsWithinRoot( root + "-2/output", root, resolved ) );
    // Empty inputs contain nothing (fail closed).
    REQUIRE_FALSE( pathIsWithinRoot( "", root, resolved ) );
    REQUIRE_FALSE( pathIsWithinRoot( root, "", resolved ) );
}

TEST_CASE( "secret redaction strips secret-like values recursively",
           "[plugin][diagnostics][p12]" )
{
    using exprs::isSecretLikeKey;
    using exprs::redactSecrets;

    // Key vocabulary, case-insensitive (substring match by design).
    REQUIRE( isSecretLikeKey( "password" ) );
    REQUIRE( isSecretLikeKey( "PASSWORD" ) );
    REQUIRE( isSecretLikeKey( "client_secret" ) );
    REQUIRE( isSecretLikeKey( "remote_identity_token" ) );
    REQUIRE( isSecretLikeKey( "api-key" ) );
    REQUIRE( isSecretLikeKey( "ApiKey" ) ); // lowercased substring "apikey"
    REQUIRE( isSecretLikeKey( "authorization" ) );
    REQUIRE( isSecretLikeKey( "Bearer_Token" ) );
    REQUIRE( isSecretLikeKey( "session_cookie" ) );
    // Substring semantics: a key CONTAINING the vocabulary matches.
    REQUIRE( isSecretLikeKey( "tokenize_datasets" ) );
    REQUIRE_FALSE( isSecretLikeKey( "entrypoint" ) );
    REQUIRE_FALSE( isSecretLikeKey( "signature" ) ); // deliberately not in the vocabulary

    Json::Value manifest( Json::objectValue );
    manifest["id"] = "org.test.redact";
    manifest["access"] = Json::Value( Json::objectValue );
    Json::Value auth( Json::objectValue );
    auth["password"] = "hunter2";
    auth["remote_identity_token"] = "sk-live-123";
    auth["endpoint"] = "https://example.test";
    manifest["access"]["auth"] = auth;
    Json::Value array( Json::arrayValue );
    Json::Value item( Json::objectValue );
    item["private_key"] = "-----BEGIN KEY-----";
    item["label"] = "safe";
    item["credential_version"] = 3; // non-string scalar under a secret-like key
    array.append( item );
    manifest["items"] = array;

    const Json::Value redacted = redactSecrets( manifest );
    // Original untouched.
    REQUIRE( manifest["access"]["auth"]["password"].asString() == "hunter2" );
    // Secrets replaced, non-secrets preserved, structure intact.
    REQUIRE( redacted["access"]["auth"]["password"].asString() == "[redacted]" );
    REQUIRE( redacted["access"]["auth"]["remote_identity_token"].asString() == "[redacted]" );
    REQUIRE( redacted["access"]["auth"]["endpoint"].asString() == "https://example.test" );
    REQUIRE( redacted["items"][0]["private_key"].asString() == "[redacted]" );
    REQUIRE( redacted["items"][0]["label"].asString() == "safe" );
    // Non-string scalars under secret keys are redacted too.
    REQUIRE( redacted["items"][0]["credential_version"].asString() == "[redacted]" );
    REQUIRE( redacted["id"].asString() == "org.test.redact" );
}
