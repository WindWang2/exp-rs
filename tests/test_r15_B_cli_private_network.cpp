// tests/test_r15_B_cli_private_network.cpp — R15-B #1505 T11: the production
// CLI remote entry points block private-network origins by default.
//
// Before the fix `data cache <url>` and `data cache prefetch` installed the
// range cache with RangeCacheConfig{} (blockPrivateNetworks=false) and
// `data identity <url>` probed with RemoteValidatorOptions{} (same default),
// so a user- or catalog-supplied URL naming loopback / RFC 1918 /
// link-local / metadata hosts was fetched. The fixture listens on
// 127.0.0.1: a refusal is proven by the fixture receiving ZERO requests.
// `--allow-private-network` is the explicit, per-invocation opt-in.
// `data cache prefetch` is driven over a one-item local STAC tree whose
// asset href is the loopback fixture.
#include <csignal>
#include <chrono>
#include <poll.h>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "support/http_range_server.h"
#include "support/offline_probe.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#ifndef SICNU_TEST_CLI
#error "SICNU_TEST_CLI must point at sicnu_geo_rs_cli"
#endif

namespace
{
struct RunResult
{
  int exitCode = -1;
  std::string output;
};

std::vector<std::string> splitWords( const std::string &text )
{
  std::istringstream in( text );
  std::vector<std::string> words;
  std::string word;
  while ( in >> word )
    words.push_back( word );
  return words;
}

/// Run the CLI without a shell. The old popen(string) seam concatenated the
/// fixture URL/spec path into shell syntax; even test input must not turn
/// metacharacters into shell execution. This harness uses no user-supplied
/// quoting, so simple whitespace tokenization is sufficient and every
/// metacharacter is passed to exec as literal argv text.
RunResult runCli( const std::string &args )
{
  // TE-11-F11: RAII for descriptors and spawn actions; bounded poll() read so
  // a hung CLI (or a child that inherited stdout and never exits) cannot hang
  // the suite forever. Any REQUIRE failure closes fds via guards and, after
  // spawn, any timeout kills and reaps the child.
  int pipeFds[2] = { -1, -1 };
  struct FdsGuard
  {
    int *fds;
    ~FdsGuard()
    {
      if ( fds[0] >= 0 ) ::close( fds[0] );
      if ( fds[1] >= 0 ) ::close( fds[1] );
    }
  } fdsGuard{ pipeFds };

  if ( ::pipe( pipeFds ) != 0 )
    FAIL( "pipe() failed for CLI runner" );

  posix_spawn_file_actions_t actions;
  if ( posix_spawn_file_actions_init( &actions ) != 0 )
    FAIL( "posix_spawn_file_actions_init failed" );
  struct ActionsGuard { posix_spawn_file_actions_t *a; ~ActionsGuard() { posix_spawn_file_actions_destroy( a ); } }
  actionsGuard{ &actions };

  if ( posix_spawn_file_actions_adddup2( &actions, pipeFds[1], STDOUT_FILENO ) != 0
       || posix_spawn_file_actions_addopen( &actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0 ) != 0
       || posix_spawn_file_actions_addclose( &actions, pipeFds[0] ) != 0
       || posix_spawn_file_actions_addclose( &actions, pipeFds[1] ) != 0 )
    FAIL( "posix_spawn file actions setup failed" );

  std::vector<std::string> words = splitWords( std::string( SICNU_TEST_CLI ) + " " + args );
  if ( words.size() < 2 )
    FAIL( "CLI command words unexpectedly short" );
  std::vector<char *> argv;
  argv.reserve( words.size() + 1 );
  for ( std::string &word : words )
    argv.push_back( word.data() );
  argv.push_back( nullptr );

  pid_t pid = -1;
  const int spawnError = posix_spawnp( &pid, argv[0], &actions, nullptr, argv.data(), environ );
  if ( spawnError != 0 )
    FAIL( "posix_spawnp failed for CLI" );
  if ( ::close( pipeFds[1] ) == 0 )
    pipeFds[1] = -1;

  char buffer[4096];
  RunResult result;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( 30 );
  bool timedOut = false;
  for ( ;; )
  {
    const auto now = std::chrono::steady_clock::now();
    const auto remainingMs =
      std::chrono::duration_cast<std::chrono::milliseconds>( deadline - now ).count();
    if ( remainingMs <= 0 )
    {
      timedOut = true;
      break;
    }
    struct pollfd pfd{};
    pfd.fd = pipeFds[0];
    pfd.events = POLLIN;
    const int pr = ::poll( &pfd, 1, static_cast<int>( remainingMs > 2000 ? 2000 : remainingMs ) );
    if ( pr < 0 )
    {
      if ( errno == EINTR )
        continue;
      break;
    }
    if ( pr == 0 )
      continue;
    if ( pfd.revents & ( POLLIN | POLLHUP | POLLERR ) )
    {
      const ssize_t n = ::read( pipeFds[0], buffer, sizeof( buffer ) );
      if ( n > 0 )
        result.output.append( buffer, static_cast<size_t>( n ) );
      else if ( n == 0 )
        break; // EOF — writer closed
    }
  }
  if ( pipeFds[0] >= 0 && ::close( pipeFds[0] ) == 0 )
    pipeFds[0] = -1;

  if ( timedOut )
    ::kill( pid, SIGKILL );
  int status = 0;
  pid_t waited = -1;
  do
  {
    waited = ::waitpid( pid, &status, 0 );
  } while ( waited < 0 && errno == EINTR );
  if ( timedOut )
    FAIL( "CLI timed out after 30 s (killed and reaped)" );
  if ( waited != pid )
    FAIL( "waitpid failed for CLI child" );
  result.exitCode = WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
  return result;
}

Json::Value parseEnvelope( const std::string &text )
{
  Json::Value root;
  Json::Reader reader;
  reader.parse( text, root, false );
  return root;
}
} // namespace

namespace
{
/// A one-item STAC tree (item bbox 0..32 in EPSG:4326) whose only asset is
/// \a href, plus a prefetch intent over it. Returns the spec path.
std::string writePrefetchFixture( const std::string &href )
{
  std::string base = std::string( std::getenv( "TMPDIR" ) ? std::getenv( "TMPDIR" ) : "/tmp" ) +
                     "/r15b_t11_prefetch_XXXXXX";
  std::vector<char> templ( base.begin(), base.end() );
  templ.push_back( '\0' );
  REQUIRE( ::mkdtemp( templ.data() ) != nullptr );
  const std::string dir( templ.data() );
  std::ofstream( dir + "/item.json", std::ios::binary )
    << R"({"type":"Feature","stac_version":"1.0.0","id":"t11","bbox":[0,0,32,32],)"
    << R"("geometry":{"type":"Polygon","coordinates":[[[0,0],[32,0],[32,32],[0,32],[0,0]]]},)"
    << R"("properties":{"datetime":"2024-05-01T00:00:00Z"},)"
    << R"("assets":{"image":{"href":")" << href << R"(","type":"image/tiff","roles":["data"]}}})";
  const std::string spec = dir + "/spec.json";
  std::ofstream( spec, std::ios::binary )
    << R"({"catalog":")" << dir << R"(","grid":{"crs":"EPSG:4326","scaleX":1.0,"scaleY":1.0,"extent":[0,0,32,32]},)"
    << R"("chunkShape":{"time":1,"y":16,"x":16,"band":1}})";
  return spec;
}
} // namespace

SICNU_OFFLINE_GUARD()

TEST_CASE( "1505-T11: data cache <url> refuses a loopback origin by default",
           "[r15b][post1505][cli][ssrf]" )
{
  sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x22 ) );
  server.setEtag( "\"r15b-t11-cache\"" );
  const auto result = runCli( "data cache --json " + server.url() + " --bytes 2048" );
  INFO( result.output );
  CHECK( result.exitCode != 0 );
  CHECK_FALSE( parseEnvelope( result.output ).get( "ok", true ).asBool() );
  CHECK( server.requestCount() == 0 );
}

TEST_CASE( "1505-T11: data identity <url> refuses a loopback origin by default",
           "[r15b][post1505][cli][ssrf]" )
{
  sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 4096, 0x11 ) );
  server.setEtag( "\"r15b-t11-identity\"" );
  const auto result = runCli( "data identity --json " + server.url() );
  INFO( result.output );
  CHECK( result.exitCode != 0 );
  CHECK_FALSE( parseEnvelope( result.output ).get( "ok", true ).asBool() );
  CHECK( server.requestCount() == 0 );
}

TEST_CASE( "1505-T11: data cache prefetch never fetches a loopback asset by default",
           "[r15b][post1505][cli][ssrf]" )
{
  sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x44 ) );
  server.setEtag( "\"r15b-t11-prefetch\"" );
  const std::string spec = writePrefetchFixture( server.url() );
  const auto guarded = runCli( "data cache prefetch " + spec + " --json" );
  INFO( guarded.output );
  CHECK( server.requestCount() == 0 );
  // Positive control (proves the case is not vacuous): the same spec with
  // the explicit opt-in does reach the fixture.
  const auto optIn = runCli( "data cache prefetch " + spec + " --allow-private-network --json" );
  INFO( optIn.output );
  CHECK( server.requestCount() > 0 );
  std::error_code ec;
  std::filesystem::remove_all( std::filesystem::path( spec ).parent_path(), ec );
}

TEST_CASE( "1505-T11: --allow-private-network is the explicit opt-in",
           "[r15b][post1505][cli][ssrf]" )
{
  sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x22 ) );
  server.setEtag( "\"r15b-t11-optin\"" );
  const auto result =
    runCli( "data cache --json " + server.url() + " --bytes 2048 --allow-private-network" );
  INFO( result.output );
  REQUIRE( result.exitCode == 0 );
  const Json::Value envelope = parseEnvelope( result.output );
  REQUIRE( envelope.get( "ok", false ).asBool() );
  CHECK( envelope["data"].get( "bytes_read", Json::Value( 0 ) ).asUInt64() == 2048 );
  CHECK_FALSE( envelope["data"]["config"].get( "block_private_networks", true ).asBool() );
  CHECK( server.requestCount() > 0 );
}

// ---------------------------------------------------------------------------
// R4-03 (round 5): remote paths OUTSIDE the range cache — plain GDAL
// /vsicurl/ and CPLHTTPFetch reads behind data inspect / doctor / probe /
// window / mirror materialize, and the library-default identity / locality
// / doctor probes. The CLI entry engages a process-wide private-network
// policy (default on; --allow-private-network anywhere on the command line
// opts out for that run). Each case proves the loopback fixture is NEVER
// contacted; the positive control proves the oracle is not vacuous.
// ---------------------------------------------------------------------------
namespace
{
int requestsFor( const std::string &argsWithUrlPlaceholder, const std::string &suffix = "" )
{
  sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x47 ) );
  server.setEtag( "\"r15b-r403\"" );
  std::string args = argsWithUrlPlaceholder;
  const std::string marker = "@URL@";
  const std::size_t at = args.find( marker );
  REQUIRE( at != std::string::npos );
  args.replace( at, marker.size(), server.url() );
  const auto result = runCli( args + suffix );
  INFO( args << suffix << " -> exit " << result.exitCode << ": " << result.output.substr( 0, 400 ) );
  return server.requestCount();
}
} // namespace

TEST_CASE( "R4-03: data inspect/doctor/probe never contact a loopback origin by default",
           "[r15b][r403][cli][ssrf]" )
{
  CHECK( requestsFor( "data inspect --json @URL@" ) == 0 );
  CHECK( requestsFor( "data inspect --json /vsicurl/@URL@" ) == 0 );
  CHECK( requestsFor( "data doctor --json @URL@" ) == 0 );
  CHECK( requestsFor( "data probe --json @URL@" ) == 0 );
}

TEST_CASE( "R4-03: data cube window / mirror materialize never contact a loopback asset by default",
           "[r15b][r403][cli][ssrf]" )
{
  for ( const std::string verb : { std::string( "cube window" ), std::string( "mirror materialize" ) } )
  {
    for ( const bool optIn : { false, true } )
    {
      sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x48 ) );
      const std::string spec = writePrefetchFixture( server.url() );
      const std::string out = std::filesystem::path( spec ).parent_path().string() +
                              ( verb == "cube window" ? "/out.tif" : "/mirror" );
      const auto result = runCli( "data " + verb + " " + spec + " -o " + out + " --json" +
                                  ( optIn ? " --allow-private-network" : "" ) );
      INFO( verb << ( optIn ? " (opt-in)" : "" ) << " -> exit " << result.exitCode << ": "
                 << result.output.substr( 0, 400 ) );
      if ( optIn )
        CHECK( server.requestCount() > 0 ); // positive control: the case is not vacuous
      else
        CHECK( server.requestCount() == 0 );
      std::error_code ec;
      std::filesystem::remove_all( std::filesystem::path( spec ).parent_path(), ec );
    }
  }
  // F-S-cli-02-02 (#1936): cube plan is the read-only sibling of cube window
  // and runs the same planner path; its identity probes must obey the default
  // egress policy too (FabricPlanOptions.blockPrivateNetworks used to stay at
  // its false default there while every other remote entry blocked).
  {
    sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x49 ) );
    const std::string spec = writePrefetchFixture( server.url() );
    const auto result = runCli( "data cube plan " + spec + " --json" );
    INFO( "cube plan -> exit " << result.exitCode << ": " << result.output.substr( 0, 400 ) );
    CHECK( server.requestCount() == 0 );
    std::error_code ec;
    std::filesystem::remove_all( std::filesystem::path( spec ).parent_path(), ec );
  }
}

TEST_CASE( "R4-03: --allow-private-network anywhere opts the whole run out (positive control)",
           "[r15b][r403][cli][ssrf]" )
{
  CHECK( requestsFor( "data inspect --json @URL@", " --allow-private-network" ) > 0 );
  CHECK( requestsFor( "--allow-private-network data probe --json @URL@" ) > 0 );
}
