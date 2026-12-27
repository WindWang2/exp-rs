// tests/test_exprs_plugin_system.cpp — discovery, registry, policy, package
#include <catch2/catch_test_macros.hpp>
#ifdef _WIN32
#include "exprs/msvc_posix_shim.h"
static void portableSetenv(const char *key, const char *value)
{
    _putenv((std::string(key) + "=" + value).c_str());
}
#define setenv(k, v, o) portableSetenv(k, v)
#endif
#include <catch2/catch_approx.hpp>

#include "exprs/external_process.h"
#include "exprs/plugin_discovery.h"
#include "exprs/plugin_host_runtime.h"
#include "exprs/plugin_index.h"
#include "exprs/plugin_interface.h"
#include "exprs/plugin_loader.h"
#include "exprs/plugin_package.h"
#include "exprs/plugin_permissions.h"
#include "exprs/plugin_registry.h"
#include "exprs/plugin_validator.h"
#include "exprs/version.h"
#include "operators/framework/rs_operator.h"  // complete type: this TU creates/destroys RSOperator instances (arch-debt-layer2 fwd-decl in plugin_interface.h)
#include "platform/portable.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <string>
#include <system_error>
#include <thread>

#include <sys/stat.h>
#ifdef _WIN32
#include <cstdlib> // _exit
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

using namespace exprs;

namespace {
/// Creates a manifest-only plugin directory (external tool operator).
std::string makePluginDir( const std::string &root, const std::string &id,
                           const std::string &operatorId, const std::string &argv0 = "/bin/echo" )
{
    const std::string dir = root + "/" + id;
    ::mkdir( root.c_str(), 0755 );
    ::mkdir( dir.c_str(), 0755 );
    std::ofstream output( dir + "/plugin.json", std::ios::trunc );
    output << R"({
        "manifest_version": 1,
        "id": ")" << id << R"(",
        "name": "Test Plugin",
        "version": "1.0.0",
        "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
        "abi_version": 1,
        "entrypoint_kind": "manifest",
        "capabilities": ["operator", "external_tools"],
        "permissions": ["external_process", "filesystem_read"],
        "operators": [{
            "id": ")" << operatorId << R"(",
            "display_name": "Echo",
            "group": "test",
            "inputs": [{ "name": "text", "type": "string", "required": true }],
            "external": { "argv": [")" << argv0 << R"(", "-n", "ECHO:", "${text}"], "timeout_seconds": 30 }
        }]
    })";
    return dir;
}

namespace {
/// Process-unique scratch roots: ctest's PRE_TEST discovery runs each case
/// in its own process (often two processes of this binary in parallel under
/// ctest -j2), and a shared fixed /tmp name lets one case's `rm -rf` race
/// another's mid-test (hardening 15/20 cases went red intermittently).
std::string scratchRoot( const char *leaf )
{
    return std::string( "/tmp/" ) + leaf + "." + std::to_string( ::getpid() );
}
} // namespace

namespace {
/// RAII cleanup for one pid-unique scratch root (issue #1362): the OLD
/// pattern removed the tree AFTER the last REQUIRE, so any failed assertion
/// aborted the case and leaked /tmp/<leaf>.<pid> forever. The guard removes
/// stale residue at construction and the whole tree at destruction — Catch2
/// aborts a failing case by unwinding, so the destructor runs on every
/// outcome. remove_all(std::error_code) never throws: the guard cannot
/// swallow or mask the original failure.
struct ScratchGuard
{
    const std::string path;
    explicit ScratchGuard( const char *leaf )
        : path( scratchRoot( leaf ) )
    {
        std::error_code ec;
        std::filesystem::remove_all( path, ec );
    }
    ~ScratchGuard()
    {
        std::error_code ec;
        std::filesystem::remove_all( path, ec );
    }
    ScratchGuard( const ScratchGuard & ) = delete;
    ScratchGuard &operator=( const ScratchGuard & ) = delete;
};
} // namespace

namespace {
/// Redirects the user plugin root (and the enable/disable index) away from
/// the real user profile for the whole binary, and removes the pid-unique
/// subtree at PROCESS EXIT — static destructors run after Catch2 finishes,
/// so even a REQUIRE-aborted case leaves no exprs_test_userroot.<pid>.
const struct UserRootRedirect
{
    UserRootRedirect()
    {
        // Nested under a pid-unique scratch so the product's ../-relative
        // index location (userRoot/../plugins.index.json) also lands inside
        // this process's private subtree — the flat /tmp root made the index
        // path shared across every parallel process of this binary.
        ::setenv( "SICNU_PLUGIN_USER_ROOT",
                  ( scratch + "/plugins" ).c_str(), 1 );
        std::error_code ec;
        std::filesystem::remove_all( scratch, ec );
    }
    ~UserRootRedirect()
    {
        std::error_code ec;
        std::filesystem::remove_all( scratch, ec );
    }
    const std::string scratch{ scratchRoot( "exprs_test_userroot" ) };
} kUserRootRedirected;
} // namespace

struct RegistryGuard
{
    ~RegistryGuard()
    {
        PluginRegistry::instance().unloadAll();
        PluginRegistry::instance().setContributionSink( nullptr );
    }
};
} // namespace

TEST_CASE( "discovery scans roots and caches manifests", "[plugin][discovery]" )
{
    ScratchGuard scratch( "exprs_test_discovery" );
    const std::string &root = scratch.path;
    makePluginDir( root, "org.test.alpha", "alpha:echo" );

    PluginDiscoveryOptions options;
    options.roots = { root };
    PluginDiagnosticLog log;
    const auto records = PluginDiscovery::scan( options, log );
    REQUIRE( records.size() == 1 );
    REQUIRE( records[0].manifest.id == "org.test.alpha" );
    REQUIRE( records[0].state == PluginState::Discovered );

    // Second scan uses the manifest index cache and still finds the plugin.
    const auto cached = PluginDiscovery::scan( options, log );
    REQUIRE( cached.size() == 1 );
    REQUIRE( cached[0].manifest.operators.size() == 1 );

    // Broken manifests produce Broken records, not silent drops.
    ::mkdir( ( root + "/org.test.broken" ).c_str(), 0755 );
    std::ofstream bad( root + "/org.test.broken/plugin.json", std::ios::trunc );
    bad << "{ not json";
    bad.close();
    const auto withBroken = PluginDiscovery::scan( options, log );
    REQUIRE( withBroken.size() == 2 );
    bool sawBroken = false;
    for ( const auto &record : withBroken )
        sawBroken = sawBroken || record.state == PluginState::Broken;
    REQUIRE( sawBroken );
}

TEST_CASE( "duplicate plugin ids: first root wins", "[plugin][discovery]" )
{
    ScratchGuard guardA( "exprs_test_dup_a" );
    ScratchGuard guardB( "exprs_test_dup_b" );
    const std::string &rootA = guardA.path;
    const std::string &rootB = guardB.path;
    makePluginDir( rootA, "org.test.same", "same:echo" );
    makePluginDir( rootB, "org.test.same", "same:echo2" );

    PluginDiscoveryOptions options;
    options.roots = { rootA, rootB };
    PluginDiagnosticLog log;
    const auto records = PluginDiscovery::scan( options, log );
    REQUIRE( records.size() == 2 );
    REQUIRE( records[0].state == PluginState::Discovered );
    REQUIRE( records[1].state == PluginState::Broken );
}

TEST_CASE( "registry lifecycle: validate, policy, disable", "[plugin][registry]" )
{
    ScratchGuard scratch( "exprs_test_registry" );
    RegistryGuard guard;
    const std::string &root = scratch.path;
    makePluginDir( root, "org.test.life", "life:echo" );

    PluginRegistryOptions options;
    options.roots = { root };
    auto &registry = PluginRegistry::instance();
    registry.setContributionSink( nullptr );
    registry.configure( options );

    auto record = registry.record( "org.test.life" );
    REQUIRE( record != nullptr );
    REQUIRE( record->state == PluginState::Validated ); // manifest kind: nothing to load natively
    REQUIRE( registry.isEnabled( "org.test.life" ) );

    // Manifest-kind plugins report "loaded" without a binary.
    REQUIRE( registry.load( "org.test.life" ) );
    REQUIRE( registry.isLoaded( "org.test.life" ) );
    REQUIRE( registry.unload( "org.test.life" ) );

    // Disable persists and blocks the validated state.
    REQUIRE( registry.setEnabled( "org.test.life", false ) );
    REQUIRE_FALSE( registry.isEnabled( "org.test.life" ) );
    REQUIRE( registry.record( "org.test.life" )->state == PluginState::Disabled );
    REQUIRE_FALSE( registry.load( "org.test.life" ) );
    registry.setEnabled( "org.test.life", true );
    REQUIRE( registry.isEnabled( "org.test.life" ) );
}

TEST_CASE( "registry policy blocks plugin ids", "[plugin][registry]" )
{
    ScratchGuard scratch( "exprs_test_policy" );
    RegistryGuard guard;
    const std::string &root = scratch.path;
    makePluginDir( root, "org.test.blocked", "blocked:echo" );

    PluginRegistryOptions options;
    options.roots = { root };
    options.policy.blockedPluginIds = { "org.test.blocked" };
    auto &registry = PluginRegistry::instance();
    registry.configure( options );

    auto record = registry.record( "org.test.blocked" );
    REQUIRE( record != nullptr );
    REQUIRE( record->state == PluginState::Blocked );
    REQUIRE( record->diagnostics.hasErrorsFor( "org.test.blocked" ) );
    REQUIRE_FALSE( registry.load( "org.test.blocked" ) );
}

TEST_CASE( "plugin packages install and uninstall with traversal protection", "[plugin][package]" )
{
    ScratchGuard scratch( "exprs_test_pkg_src" );
    const std::string &pkgRoot = scratch.path;
    const std::string source = pkgRoot + "/org.test.package";
    makePluginDir( pkgRoot, "org.test.package", "package:echo" );

    // A symlink escape attempt must be refused.
    ::symlink( "/etc", ( source + "/etc_link" ).c_str() );

    PluginDiagnosticLog log;
    std::string installed;
    SECTION( "symlink escape refused" )
    {
        REQUIRE_FALSE( PluginPackage::install( source, installed, log ) );
        REQUIRE( log.hasErrors() );
    }
    SECTION( "clean package installs into the user root" )
    {
        ::unlink( ( source + "/etc_link" ).c_str() );
        REQUIRE( PluginPackage::install( source, installed, log ) );
        REQUIRE_FALSE( installed.empty() );
        REQUIRE( PluginPackage::installedIds().size() >= 1 );
        // uninstall removes it again
        REQUIRE( PluginPackage::uninstall( "org.test.package", log ) );
    }
}

TEST_CASE( "staged install verifies declared checksums with rollback", "[plugin][package]" )
{
    ScratchGuard scratch( "exprs_test_pkg_ck" );
    const std::string &pkgRoot = scratch.path;
    ::mkdir( pkgRoot.c_str(), 0755 );

    // Payload with one payload file and matching checksums (computed with
    // the SAME sha256 the SDK uses — round-trips through install()).
    const std::string source = pkgRoot + "/org.test.ck";
    const std::string body = "payload-for-checksum-verification\n";
    {
        ::mkdir( source.c_str(), 0755 );
        std::ofstream payload( source + "/payload.txt", std::ios::trunc );
        payload << body;
    }
    // Compute the digest via the installed SDK path: install a package
    // WITHOUT checksums first, hash the staged copy, then rebuild the
    // source manifest with the declared digest.
    PluginDiagnosticLog log;
    std::string installed;
    {
        std::ofstream manifest( source + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.ck",
            "name": "CK",
            "version": "1.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": []
        })";
    }
    REQUIRE( PluginPackage::install( source, installed, log ) );
    REQUIRE_FALSE( installed.empty() );

    // A CORRECT checksum (known-answer from an independent sha256 tool)
    // upgrades cleanly through the staged path.
    {
        std::ofstream manifest( source + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.ck",
            "name": "CK",
            "version": "2.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": [],
            "package": {
                "checksums": { "payload.txt": "31492367e97f4ab8dd5f118e03a606f4ae02c586a46a46810e247e5fe9958dd6" },
                "sbom": { "format": "spdx", "path": "sbom.spdx" }
            }
        })";
    }
    log = PluginDiagnosticLog();
    REQUIRE( PluginPackage::install( source, installed, log ) );
    {
        exprs::PluginDiagnostic parseError;
        exprs::PluginManifest upgraded;
        REQUIRE( exprs::loadManifestFromFile( installed + "/plugin.json", upgraded, parseError ) );
        REQUIRE( upgraded.version == "2.0.0" );
        REQUIRE( upgraded.package["sbom"]["format"].asString() == "spdx" );
    }

    // A WRONG checksum refuses the downgrade and keeps the v2.0.0 install.
    {
        std::ofstream manifest( source + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.ck",
            "name": "CK",
            "version": "3.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": [],
            "package": { "checksums": { "payload.txt": "deadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeef" } }
        })";
    }
    log = PluginDiagnosticLog();
    REQUIRE_FALSE( PluginPackage::install( source, installed, log ) );
    REQUIRE( log.hasErrors() );
    // Previous install (v2.0.0) survived the failed upgrade.
    exprs::PluginDiagnostic parseError;
    exprs::PluginManifest survivor;
    REQUIRE( exprs::loadManifestFromFile( installed + "/plugin.json", survivor, parseError ) );
    REQUIRE( survivor.version == "2.0.0" );

    // A WRONG-TYPED sbom (string, not object) is informational metadata: it
    // must not abort the install transaction (issue #1038 — Json::Value::get
    // on a non-object aborted/UB'd mid-install).
    {
        std::ofstream manifest( source + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.ck",
            "name": "CK",
            "version": "4.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": [],
            "package": { "sbom": "cyclonedx" }
        })";
    }
    log = PluginDiagnosticLog();
    REQUIRE( PluginPackage::install( source, installed, log ) );
    REQUIRE( std::filesystem::exists( installed + "/plugin.json" ) );

    // No staging leftovers. The transaction stages into <id>.<pid>, never a
    // bare <id> directory, so check the real shape (and then any prefixed
    // residue) instead of a path that cannot exist even when cleanup broke.
    const std::string stagingRoot = exprs::PluginDiscovery::userPluginRoot() + "/.staging";
    REQUIRE( !std::filesystem::exists(
        stagingRoot + "/org.test.ck."
            + std::to_string( static_cast<long>( sicnu::portable::pid() ) ) ) );
    if ( std::filesystem::exists( stagingRoot ) )
    {
        for ( const auto &entry : std::filesystem::directory_iterator( stagingRoot ) )
            REQUIRE( entry.path().filename().string().find( "org.test.ck." ) != 0 );
    }
}

TEST_CASE( "staged-install sha256 matches reference vectors at block boundaries",
           "[plugin][package]" )
{
    // Padded to 55/56/63/64 bytes: every len%64 class of the hand-rolled
    // implementation (padding wrap, two-complement block, exact block).
    const std::vector<std::pair<std::string, std::string>> vectors = {
        { "a", "ca978112ca1bbdcafac231b39a23dc4da786eff8147c4e72b9807785afee48bb" },
        { "ab", "fb8e20fc2e4c3f248c60c39bd652f3c1347298bb977b8b4d5903b85055620603" },
        { std::string( 55, 'x' ), "d5e285683cd4efc02d021a5c62014694958901005d6f71e89e0989fac77e4072" },
        { std::string( 56, 'x' ), "04c26261370ee7541549d16dee320c723e3fd14671e66a099afe0a377c16888e" },
        { std::string( 63, 'x' ), "75220b47218278e656f2013bb8f0c455a25eaf01e86c64924e9d48d89776d6f2" },
        { std::string( 64, 'x' ), "7ce100971f64e7001e8fe5a51973ecdfe1ced42befe7ee8d5fd6219506b5393c" },
    };
    for ( const auto &[ body, digest ] : vectors )
    {
        ScratchGuard scratch( "exprs_test_pkg_vec" );
        const std::string &pkgRoot = scratch.path;
        ::mkdir( pkgRoot.c_str(), 0755 );
        const std::string source = pkgRoot + "/org.test.vec";
        ::mkdir( source.c_str(), 0755 );
        {
            std::ofstream payload( source + "/payload.txt", std::ios::trunc );
            payload << body;
            std::ofstream manifest( source + "/plugin.json", std::ios::trunc );
            manifest << R"({
                "manifest_version": 1,
                "id": "org.test.vec",
                "name": "VEC",
                "version": "1.0.0",
                "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
                "abi_version": 1,
                "entrypoint_kind": "manifest",
                "operators": [],
                "package": { "checksums": { "payload.txt": ")" << digest << R"(" } }
            })";
        }
        PluginDiagnosticLog log;
        std::string installed;
        INFO( "vector length " << body.size() );
        REQUIRE( PluginPackage::install( source, installed, log ) );
        REQUIRE( PluginPackage::uninstall( "org.test.vec", log ) );
    }
}

// -- plugin-platform 9.0: packaging 3.0 ---------------------------------------

TEST_CASE( "version ranges match semver boundaries exactly", "[plugin][package][p12]" )
{
    // Exact / bare.
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "2.0.0", "2.0.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "2.0.1", "2.0.0" ) );
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "9.9.9", "" ) ); // bare id: any

    // Caret: same major (0.x pins the minor, 0.0.x pins the patch — npm).
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "2.3.9", "^2.0.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "3.0.0", "^2.0.0" ) );
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "0.2.9", "^0.2.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "0.3.0", "^0.2.0" ) );
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "0.0.3", "^0.0.3" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "0.0.4", "^0.0.3" ) );

    // Tilde: same minor.
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "2.3.9", "~2.3.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "2.4.0", "~2.3.0" ) );

    // >= and junk (fail closed).
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "3.0.0", ">=2.0.0" ) );
    REQUIRE( exprs::PluginPackage::versionSatisfiesRange( "2.0.0", ">=2.0.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "1.9.9", ">=2.0.0" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "2.0.0", "^banana" ) );
    REQUIRE_FALSE( exprs::PluginPackage::versionSatisfiesRange( "banana", "^2.0.0" ) );
}

TEST_CASE( "interrupted-install staging leftovers are swept before a new install",
           "[plugin][package][p12]" )
{
    namespace fs = std::filesystem;
    ScratchGuard scratch( "exprs_test_pkg_stale" );
    const std::string &pkgRoot = scratch.path;
    const std::string source = pkgRoot + "/org.test.stale";
    makePluginDir( pkgRoot, "org.test.stale", "stale:echo" );

    // Simulate a crashed install's staging directory of a DEAD process
    // (pid+1: the install path only unconditionally removes the CURRENT
    // pid's directory, so this leftover can only disappear through the
    // 24 h sweep — the behavior under test).
    const std::string stagingDir =
        exprs::PluginDiscovery::userPluginRoot() + "/.staging/org.test.stale."
        + std::to_string( static_cast<long>( sicnu::portable::pid() ) + 1 );
    std::error_code ec;
    fs::create_directories( fs::path( stagingDir ) / "junk", ec );
    {
        std::ofstream marker( stagingDir + "/junk/partial.bin", std::ios::trunc );
        marker << "half-written";
    }
    const auto stale = fs::file_time_type::clock::now() - std::chrono::hours( 48 );
    fs::last_write_time( fs::path( stagingDir ), stale, ec );

    PluginDiagnosticLog log;
    std::string installed;
    REQUIRE( exprs::PluginPackage::install( source, installed, log ) );
    // The sweep must have REMOVED the dead process's leftover.
    REQUIRE_FALSE( fs::exists( fs::path( stagingDir ) ) );
    // The new install holds the real payload, not the crashed staging copy.
    exprs::PluginDiagnostic parseError;
    exprs::PluginManifest installedManifest;
    REQUIRE( exprs::loadManifestFromFile( installed + "/plugin.json", installedManifest, parseError ) );
    REQUIRE( installedManifest.id == "org.test.stale" );
    REQUIRE( exprs::PluginPackage::uninstall( "org.test.stale", log ) );
}

TEST_CASE( "crashed swap parks restore the missing install and live parks are kept",
           "[plugin][package][p13]" )
{
    namespace fs = std::filesystem;
    const std::string userRoot = exprs::PluginDiscovery::userPluginRoot();
    const std::string staging = userRoot + "/.staging";
    // A dead pid that cannot collide with a live process on any platform
    // (exceeds every legal pid_max): the park is unambiguously crash residue.
    const std::string deadPid = std::to_string( std::numeric_limits<int>::max() );
    const std::string livePid = std::to_string( static_cast<long>( sicnu::portable::pid() ) );

    // A parked backup holds the REAL manifest (the plugin's own id), only
    // the directory name carries the ~old.<pid> suffix.
    const auto plantPark = [&staging]( const std::string &parkName,
                                       const std::string &pluginId ) {
        const std::string dir = staging + "/" + parkName;
        std::error_code ec;
        std::filesystem::create_directories( dir, ec );
        std::ofstream manifest( dir + "/plugin.json", std::ios::trunc );
        manifest << "{\"manifest_version\":1,\"id\":\"" << pluginId
                 << "\",\"version\":\"1.0.0\"}";
    };

    // Crash BETWEEN the two swap renames: the install dir is gone and the
    // parked backup holds the only copy — reconcile must RESTORE it (and
    // drop the unverified staging dir of the same aborted transaction).
    const std::string lostId = "org.test.parklost";
    const std::string parked = staging + "/" + lostId + "~old." + deadPid;
    const std::string staleStaging = staging + "/" + lostId + "." + deadPid;
    std::error_code ec;
    fs::remove_all( userRoot + "/" + lostId, ec );
    fs::remove_all( parked, ec );
    fs::remove_all( staleStaging, ec );
    plantPark( lostId + "~old." + deadPid, lostId );
    fs::create_directories( staleStaging, ec );
    {
        std::ofstream partial( staleStaging + "/new.bin", std::ios::trunc );
        partial << "unverified";
    }
    exprs::PluginPackage::reconcileStaging( userRoot );
    REQUIRE( fs::exists( userRoot + "/" + lostId + "/plugin.json" ) );
    REQUIRE_FALSE( fs::exists( parked ) );
    REQUIRE_FALSE( fs::exists( staleStaging ) );

    // Crash AFTER the swap committed: the install exists and the park is
    // pure residue — reconcile removes the park, target untouched.
    const std::string keptId = "org.test.parkkept";
    const std::string keptPark = staging + "/" + keptId + "~old." + deadPid;
    fs::remove_all( userRoot + "/" + keptId, ec );
    fs::remove_all( keptPark, ec );
    makePluginDir( userRoot, keptId, "parkkept:echo" );
    plantPark( keptId + "~old." + deadPid, keptId );
    exprs::PluginPackage::reconcileStaging( userRoot );
    REQUIRE( fs::exists( userRoot + "/" + keptId + "/plugin.json" ) );
    REQUIRE_FALSE( fs::exists( keptPark ) );

    // A LIVE owner's park is an in-flight transaction — hands off even
    // when the target looks missing right now.
    const std::string liveId = "org.test.parklive";
    const std::string livePark = staging + "/" + liveId + "~old." + livePid;
    fs::remove_all( userRoot + "/" + liveId, ec );
    fs::remove_all( livePark, ec );
    plantPark( liveId + "~old." + livePid, liveId );
    exprs::PluginPackage::reconcileStaging( userRoot );
    REQUIRE( fs::exists( livePark ) );
    REQUIRE_FALSE( fs::exists( userRoot + "/" + liveId ) );

    // A planted park whose digit tail overflows long must not throw out of
    // reconcile: the saturating parse lands on the dead-owner path, so a
    // missing target is still restored (the tail is grammar-valid).
    const std::string hugeId = "org.test.parkhuge";
    const std::string hugePark =
        staging + "/" + hugeId + "~old.999999999999999999999999999999";
    fs::remove_all( userRoot + "/" + hugeId, ec );
    fs::remove_all( hugePark, ec );
    plantPark( hugeId + "~old.999999999999999999999999999999", hugeId );
    exprs::PluginPackage::reconcileStaging( userRoot );
    REQUIRE( fs::exists( userRoot + "/" + hugeId + "/plugin.json" ) );
    REQUIRE_FALSE( fs::exists( hugePark ) );

    fs::remove_all( userRoot + "/" + lostId, ec );
    fs::remove_all( userRoot + "/" + keptId, ec );
    fs::remove_all( userRoot + "/" + hugeId, ec );
    fs::remove_all( livePark, ec );
}

TEST_CASE( "dependency constraints are probed at install time, warnings not blocks",
           "[plugin][package][p12]" )
{
    namespace fs = std::filesystem;
    ScratchGuard scratch( "exprs_test_pkg_dep" );
    const std::string &pkgRoot = scratch.path;
    makePluginDir( pkgRoot, "org.test.depbase", "dep:echo" );

    PluginDiagnosticLog log;
    std::string installed;
    // Base plugin (the constraint target) is installed first.
    REQUIRE( exprs::PluginPackage::install( pkgRoot + "/org.test.depbase", installed, log ) );

    // A dependent package whose constraint matches the installed version.
    const std::string dependent = pkgRoot + "/org.test.depped";
    {
        ::mkdir( dependent.c_str(), 0755 );
        std::ofstream manifest( dependent + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.depped",
            "name": "Dependent",
            "version": "1.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": [],
            "dependencies": ["org.test.depbase@^1.0.0"]
        })";
    }
    log = PluginDiagnosticLog();
    REQUIRE( exprs::PluginPackage::install( dependent, installed, log ) );
    bool sawSatisfiedInfo = false;
    for ( const auto &item : log.items() )
    {
        if ( item.severity == exprs::PluginDiagnosticSeverity::Info
             && item.message.find( "dependency satisfied: org.test.depbase@^1.0.0" )
                    != std::string::npos )
            sawSatisfiedInfo = true;
    }
    REQUIRE( sawSatisfiedInfo );

    // An unsatisfiable constraint installs but records a typed warning.
    {
        std::ofstream manifest( dependent + "/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.depped",
            "name": "Dependent",
            "version": "1.0.1",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "operators": [],
            "dependencies": ["org.test.depbase@^9.0.0"]
        })";
    }
    log = PluginDiagnosticLog();
    REQUIRE( exprs::PluginPackage::install( dependent, installed, log ) );
    bool sawTypedWarning = false;
    for ( const auto &item : log.items() )
    {
        if ( item.code == exprs::PluginDiagnosticCode::DependencyUnresolved
             && item.severity == exprs::PluginDiagnosticSeverity::Warning
             && item.message.find( "org.test.depbase@^9.0.0" ) != std::string::npos )
            sawTypedWarning = true;
    }
    REQUIRE( sawTypedWarning );

    REQUIRE( exprs::PluginPackage::uninstall( "org.test.depped", log ) );
    REQUIRE( exprs::PluginPackage::uninstall( "org.test.depbase", log ) );
}

// -- plugin-platform 9.0: offline plugin index ---------------------------------

TEST_CASE( "offline index scans, filters compatibility and honors pins",
           "[plugin][index][p12]" )
{
    namespace fs = std::filesystem;
    ScratchGuard scratch( "exprs_test_index" );
    const std::string &root = scratch.path;
    std::error_code ec;
    fs::create_directories( fs::path( root ) / "good", ec );
    fs::create_directories( fs::path( root ) / "badapi", ec );
    fs::create_directories( fs::path( root ) / "badplatform", ec );

    auto writeManifest = []( const std::string &dir, const std::string &api,
                             const std::string &platformsJson ) {
        std::ofstream out( dir + "/plugin.json", std::ios::trunc );
        out << R"({
            "manifest_version": 1,
            "id": "org.test.index.)" << dir << R"(",
            "name": "Index Fixture",
            "version": "1.2.3",
            "api_version": ")" << api << R"(",
            "abi_version": 1,
            "entrypoint_kind": "manifest",
            "platforms": )" << platformsJson << R"(,
            "operators": []
        })";
    };
    // (ids must differ; build per-directory manifests explicitly)
    {
        std::ofstream out( root + "/good/plugin.json", std::ios::trunc );
        out << R"({
            "manifest_version": 1, "id": "org.test.index.good",
            "name": "Good", "version": "1.2.3",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(", "abi_version": 1,
            "entrypoint_kind": "manifest", "operators": []
        })";
    }
    {
        std::ofstream out( root + "/badapi/plugin.json", std::ios::trunc );
        out << R"({
            "manifest_version": 1, "id": "org.test.index.badapi",
            "name": "BadApi", "version": "1.0.0",
            "api_version": "9.9", "abi_version": 1,
            "entrypoint_kind": "manifest", "operators": []
        })";
    }
    {
        std::ofstream out( root + "/badplatform/plugin.json", std::ios::trunc );
        out << R"({
            "manifest_version": 1, "id": "org.test.index.badplatform",
            "name": "BadPlatform", "version": "1.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(", "abi_version": 1,
            "entrypoint_kind": "manifest", "platforms": ["atarist"],
            "operators": []
        })";
    }

    const Json::Value index = exprs::PluginIndex::build( { root }, "2026-09-12T00:00:00Z" );
    REQUIRE( index["host"]["platform"].isString() );
    REQUIRE( index["generatedAt"].asString() == "2026-09-12T00:00:00Z" );
    const Json::Value &plugins = index["plugins"];
    REQUIRE( plugins.size() == 3 );
    // Sorted by id, deterministic output.
    REQUIRE( plugins[0]["id"].asString() < plugins[1]["id"].asString() );
    REQUIRE( plugins[1]["id"].asString() < plugins[2]["id"].asString() );
    for ( const Json::Value &plugin : plugins )
    {
        if ( plugin["id"].asString() == "org.test.index.good" )
        {
            REQUIRE( plugin["compatible"].asBool() );
            REQUIRE( plugin["reason"].asString().empty() );
        }
        else if ( plugin["id"].asString() == "org.test.index.badapi" )
        {
            REQUIRE_FALSE( plugin["compatible"].asBool() );
            REQUIRE( plugin["reason"].asString().find( "api_version" ) != std::string::npos );
        }
        else
        {
            REQUIRE_FALSE( plugin["compatible"].asBool() );
            REQUIRE( plugin["reason"].asString().find( "platform" ) != std::string::npos );
        }
    }

    // Pins are a pure annotation: pinned matches / upgrade / downgrade.
    std::map<std::string, std::string> pins;
    pins["org.test.index.good"] = "1.2.3";   // exact
    pins["org.test.index.badapi"] = "2.0.0"; // newer than available -> upgrade
    const Json::Value annotated = exprs::PluginIndex::applyPins( index, pins );
    for ( const Json::Value &plugin : annotated["plugins"] )
    {
        const std::string id = plugin["id"].asString();
        if ( id == "org.test.index.good" )
            REQUIRE( plugin["pin"].asString() == "pinned" );
        else if ( id == "org.test.index.badapi" )
            REQUIRE( plugin["pin"].asString() == "upgrade" );
        else
            REQUIRE( plugin["pin"].asString() == "unpinned" );
    }
}

TEST_CASE( "registry load drops the lock so a peer record() is not stalled (issue #928)",
           "[plugin][registry][lockdrop]" )
{
    ScratchGuard scratch( "exprs_test_lockdrop_sys" );
    RegistryGuard guard;
    const std::string &root = scratch.path;
    ::mkdir( root.c_str(), 0755 );
    ::mkdir( ( root + "/org.test.slow-sys" ).c_str(), 0755 );
    makePluginDir( root, "org.test.peer-sys", "peer:echo" );
    {
        std::ofstream lib( root + "/org.test.slow-sys/libslow.so", std::ios::binary );
        lib << "dummy";
        std::ofstream manifest( root + "/org.test.slow-sys/plugin.json", std::ios::trunc );
        manifest << R"({
            "manifest_version": 1,
            "id": "org.test.slow-sys",
            "name": "Slow",
            "version": "1.0.0",
            "api_version": ")" << EXP_RS_PLUGIN_API_VERSION << R"(",
            "abi_version": 1,
            "runtime": "host-process",
            "entrypoint": "libslow.so",
            "entrypoint_kind": "native",
            "capabilities": ["operator"],
            "operators": [{ "id": "test:slow-sys", "display_name": "Slow", "group": "test" }]
        })";
    }

    class EmptySink : public PluginContributionSink
    {
    public:
        bool registerOperatorFactory(
            const std::string &, const std::string &,
            std::function<std::unique_ptr<sicnu::operators::RSOperator>()> ) override
        {
            return true;
        }
        bool registerDataProvider( const std::string &, const std::string &,
                                   std::shared_ptr<IPluginDataProviderV1> ) override
        {
            return true;
        }
        bool registerModelRuntime( const std::string &, const std::string &,
                                   PluginModelRuntimeFactoryV1 ) override
        {
            return true;
        }
        bool registerAgentTool( const std::string &, const std::string &,
                                std::shared_ptr<IPluginAgentToolV1> ) override
        {
            return true;
        }
    };
    class SlowRuntime : public HostProcessRuntime
    {
    public:
        std::atomic<bool> entered{ false };
        bool loadPlugin( const PluginRecord &, HostServicesV1 &, PluginContributionSink &,
                         PluginDiagnosticLog & ) override
        {
            entered.store( true );
            std::this_thread::sleep_for( std::chrono::milliseconds( 400 ) );
            return true;
        }
        bool unloadPlugin( const std::string &, PluginDiagnosticLog & ) override { return true; }
        Json::Value diagnosticsSnapshot() const override { return Json::Value(); }
    };

    EmptySink sink;
    SlowRuntime runtime;
    PluginRegistryOptions options;
    options.roots = { root };
    options.policy.allowThirdPartyNative = true;
    auto &registry = PluginRegistry::instance();
    registry.setContributionSink( &sink );
    registry.setHostProcessRuntime( &runtime );
    registry.configure( options );

    std::thread loader( [ &registry ] { (void)registry.load( "org.test.slow-sys" ); } );
    const auto waitStart = std::chrono::steady_clock::now();
    while ( !runtime.entered.load()
            && std::chrono::steady_clock::now() - waitStart < std::chrono::seconds( 2 ) )
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
    const bool entered = runtime.entered.load();

    // Capture every outcome BEFORE loader.join(): a REQUIRE between the
    // spawn and the join would unwind past a joinable thread — ~thread()
    // on a joinable thread is std::terminate, killing the process and
    // skipping every cleanup guard (issue #1362's RAII contract).
    const auto t0 = std::chrono::steady_clock::now();
    const bool peerFound = registry.record( "org.test.peer-sys" ) != nullptr;
    registry.refresh();
    const auto elapsed = std::chrono::steady_clock::now() - t0;

    loader.join();
    registry.setHostProcessRuntime( nullptr );

    REQUIRE( entered );
    REQUIRE( peerFound );
    REQUIRE( elapsed < std::chrono::milliseconds( 150 ) );
}

// ---------------------------------------------------------------------------
// Hardening 15/20: cross-process install-lock coverage + index temp hygiene
// ---------------------------------------------------------------------------

namespace {

/// Holds the plugin-id install lock exactly the way a second process would:
/// through a separate open file description. flock(2) conflicts across
/// descriptions even within one process, so this deterministically emulates
/// the concurrent CLI/GUI process. Windows mirrors the lock's own
/// CreateFileW(exclusive-share) acquisition.
struct ExternalInstallLockHolder
{
    bool held = false;
#ifdef _WIN32
    void *handle = nullptr;
#else
    int fd = -1;
#endif
    explicit ExternalInstallLockHolder( const std::string &lockPath )
    {
        // Ensure the lock directory exists: this holder emulates another
        // process that already acquired the lock, so the file must be
        // creatable even before the first real install ran.
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::path( lockPath ).parent_path(), ec );
#ifdef _WIN32
        const int wideLen = MultiByteToWideChar( CP_UTF8, 0, lockPath.c_str(), -1, nullptr, 0 );
        if ( wideLen <= 0 )
            return;
        std::wstring wide( static_cast<std::size_t>( wideLen ), L'\0' );
        MultiByteToWideChar( CP_UTF8, 0, lockPath.c_str(), -1, wide.data(), wideLen );
        handle = ::CreateFileW( wide.c_str(), GENERIC_READ | GENERIC_WRITE, 0 /* exclusive */,
                                nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr );
        held = handle != INVALID_HANDLE_VALUE;
#else
        fd = ::open( lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0666 );
        if ( fd >= 0 )
            held = ::flock( fd, LOCK_EX | LOCK_NB ) == 0;
#endif
    }
    ~ExternalInstallLockHolder()
    {
#ifdef _WIN32
        if ( handle && handle != INVALID_HANDLE_VALUE )
            ::CloseHandle( handle );
#else
        if ( fd >= 0 )
        {
            ::flock( fd, LOCK_UN );
            ::close( fd );
        }
#endif
    }
};

bool logMentionsInstallLock( const PluginDiagnosticLog &log )
{
    for ( const PluginDiagnostic &item : log.items() )
        if ( item.message.find( "install lock" ) != std::string::npos )
            return true;
    return false;
}

} // namespace

TEST_CASE( "uninstall holds the cross-process install lock (hardening 15/20)",
           "[plugin][package][p15]" )
{
    ScratchGuard scratch( "exprs_test_pkgsrc_p15u" );
    const std::string &sourceRoot = scratch.path;
    const std::string source =
        makePluginDir( sourceRoot, "org.test.locky-uninstall", "locky-uninstall:echo" );
    PluginDiagnosticLog log;
    std::string installedDir;
    REQUIRE( PluginPackage::install( source, installedDir, log ) );
    REQUIRE( std::filesystem::is_directory( installedDir ) );

    const std::string lockPath = PluginDiscovery::userPluginRoot()
                                 + "/.locks/org.test.locky-uninstall.install.lock";
    {
        ExternalInstallLockHolder holder( lockPath );
        REQUIRE( holder.held );
        // A concurrent install/upgrade in another process holds the same
        // lock; the uninstall must refuse TYPED instead of deleting the
        // freshly committed install behind the installer's back (both used
        // to report success with nothing left on disk).
        PluginDiagnosticLog uninstallLog;
        CHECK_FALSE( PluginPackage::uninstall( "org.test.locky-uninstall", uninstallLog ) );
        CHECK( std::filesystem::is_directory( installedDir ) );
        CHECK( logMentionsInstallLock( uninstallLog ) );
    }
    // Once the holder is gone the uninstall proceeds normally.
    PluginDiagnosticLog finalLog;
    CHECK( PluginPackage::uninstall( "org.test.locky-uninstall", finalLog ) );
    CHECK_FALSE( std::filesystem::is_directory( installedDir ) );
}

TEST_CASE( "install fails typed and bounded while the lock is held elsewhere (hardening 15/20)",
           "[plugin][package][p15]" )
{
    ScratchGuard scratch( "exprs_test_pkgsrc_p15i" );
    const std::string &sourceRoot = scratch.path;
    const std::string source =
        makePluginDir( sourceRoot, "org.test.locky-install", "locky-install:echo" );

    const std::string lockPath = PluginDiscovery::userPluginRoot()
                                 + "/.locks/org.test.locky-install.install.lock";
    {
        ExternalInstallLockHolder holder( lockPath );
        REQUIRE( holder.held );
        // POSIX used to flock(LOCK_EX) forever here — one stuck holder hung
        // every other process's install. The acquire is now bounded and the
        // failure is the same typed diagnostic Windows already produced.
        const auto started = std::chrono::steady_clock::now();
        PluginDiagnosticLog log;
        std::string notInstalledDir;
        CHECK_FALSE( PluginPackage::install( source, notInstalledDir, log ) );
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - started )
                                   .count();
        CHECK( elapsedMs < 30000 );
        CHECK( logMentionsInstallLock( log ) );
    }
    PluginDiagnosticLog log2;
    std::string reinstalledDir;
    CHECK( PluginPackage::install( source, reinstalledDir, log2 ) );
    PluginDiagnosticLog cleanup;
    (void)PluginPackage::uninstall( "org.test.locky-install", cleanup );
}

TEST_CASE( "user index save survives a stale fixed-name temp (hardening 15/20)",
           "[plugin][registry][p15]" )
{
    ScratchGuard scratch( "exprs_test_p15_index_root" );
    RegistryGuard guard;
    const std::string &root = scratch.path;
    makePluginDir( root, "org.test.p15.index", "p15-index:echo" );

    PluginRegistryOptions options;
    options.roots = { root };
    auto &registry = PluginRegistry::instance();
    registry.setContributionSink( nullptr );
    registry.configure( options );
    REQUIRE( registry.record( "org.test.p15.index" ) != nullptr );

    // The old implementation wrote the index through the FIXED path
    // "<index>.tmp": two processes shared it and could rename a torn
    // document over the real index (silently resetting the disable set).
    // A process-unique temp ignores whatever occupies the legacy name —
    // here: a directory, which made ofstream fail and the save silently
    // vanish.
    const std::string indexPath = PluginDiscovery::userPluginRoot() + "/../plugins.index.json";
    // The scratch is pid-unique and created fresh per process, so the planted
    // paths cannot carry residue from a prior run — clear them with plain
    // filesystem calls (a stale index or .tmp dir must not pre-exist).
    std::error_code clearEc;
    std::filesystem::create_directories( PluginDiscovery::userPluginRoot(), clearEc );
    std::filesystem::remove_all( indexPath, clearEc );
    std::filesystem::remove_all( indexPath + ".tmp", clearEc );
    REQUIRE( ::mkdir( ( indexPath + ".tmp" ).c_str(), 0755 ) == 0 );

    REQUIRE( registry.setEnabled( "org.test.p15.index", false ) );
    CHECK_FALSE( registry.isEnabled( "org.test.p15.index" ) );

    // The index must be ON DISK with the disable set persisted.
    std::ifstream input( indexPath );
    REQUIRE( input.is_open() );
    std::stringstream buffer;
    buffer << input.rdbuf();
    CHECK( buffer.str().find( "org.test.p15.index" ) != std::string::npos );
}
