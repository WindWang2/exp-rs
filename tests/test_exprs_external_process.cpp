// tests/test_exprs_external_process.cpp — safe external process contract
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "exprs/external_process.h"
#include "support/exprs_test_env.h"

#include <filesystem>
#include <fstream>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <sstream>

#ifdef _WIN32
#include <cstdlib> // _exit
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace exprs;

namespace {
bool writeFile( const std::string &path, const std::string &content )
{
    std::ofstream output( path, std::ios::trunc | std::ios::binary );
    output << content;
    return static_cast<bool>( output );
}
} // namespace

TEST_CASE( "external process runs argv tools and captures output", "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/bin/echo", "hello", "world" };
    request.timeoutSeconds = 30;
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.started );
    REQUIRE( result.exitedCleanly() );
    REQUIRE( result.exitCode == 0 );
    REQUIRE( result.stdOut.find( "hello world" ) != std::string::npos );
    REQUIRE_FALSE( result.truncatedStdout );
}

TEST_CASE( "external process reports failing exit codes", "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", "exit 3" }; // argv-only: sh itself is fine
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.started );
    REQUIRE_FALSE( result.exitedCleanly() );
    REQUIRE( result.exitCode == 3 );
}

TEST_CASE( "external process enforces the timeout kill ladder", "[sdk][external]" )
{
    ExternalProcessRequest request;
    // sleep in a subshell child so the process-group kill is observable.
    request.argv = { "/bin/sh", "-c", "sleep 30 & wait" };
    request.timeoutSeconds = 1;
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.timedOut );
    REQUIRE_FALSE( result.exitedCleanly() );
    REQUIRE( result.durationMs < 30000 );
}

TEST_CASE( "exited child with a pipe-holding descendant is not a timeout (issue #1041)",
           "[sdk][external]" )
{
    // The shell exits immediately; the backgrounded sleep inherits the
    // stdout/stderr write ends and keeps the pipes open past the exit. The
    // pre-fix loop broke only on pipe EOF, spun to the deadline and reported
    // timedOut for a child that had completed successfully.
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", "echo tail-output; sleep 5 & exit 0" };
    request.timeoutSeconds = 1;
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.started );
    REQUIRE_FALSE( result.timedOut );
    REQUIRE_FALSE( result.cancelled );
    REQUIRE( result.exitCode == 0 );
    // Bounded post-exit drain: the tail is collected, and the descendant
    // cannot stall run() past the grace window.
    REQUIRE( result.stdOut.find( "tail-output" ) != std::string::npos );
    REQUIRE( result.durationMs < 10000 );
}

TEST_CASE( "external process supervises a running child after it closes both streams",
           "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", "echo $$; exec 1>&- 2>&-; exec sleep 3" };
    request.timeoutSeconds = 1;
    bool cancel = false;
    std::chrono::steady_clock::time_point cancelAt = std::chrono::steady_clock::time_point::max();
    SECTION( "deadline" ) {}
    SECTION( "cancellation after initial output" )
    {
        cancel = true;
        request.timeoutSeconds = 5;
        request.onOutput = [&]( std::size_t bytes, std::size_t ) {
            if ( bytes && cancelAt == std::chrono::steady_clock::time_point::max() )
                cancelAt = std::chrono::steady_clock::now() + std::chrono::milliseconds( 100 );
        };
        request.isCancelled = [&] { return std::chrono::steady_clock::now() >= cancelAt; };
    }
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.started );
    CHECK( result.timedOut == !cancel );
    CHECK( result.cancelled == cancel );
    CHECK_FALSE( result.exitedCleanly() );
    pid_t childPid = 0;
    std::istringstream pidOutput( result.stdOut );
    REQUIRE( pidOutput >> childPid );
    REQUIRE( childPid > 0 );
    int status = 0;
    const auto waited = ::waitpid( childPid, &status, WNOHANG );
    const int waitError = errno;
    CHECK( waited == -1 );
    CHECK( waitError == ECHILD );
}

TEST_CASE( "external process honours cooperative cancellation", "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/bin/sleep", "30" };
    request.timeoutSeconds = 60;
    request.isCancelled = []() { return true; };
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.cancelled );
    REQUIRE_FALSE( result.exitedCleanly() );
}

TEST_CASE( "external process finishes group shutdown before returning", "[sdk][external]" )
{
    enum class Reaping { Wait, IgnoreSignal, NoChildWait };
    const auto reaping = GENERATE( Reaping::Wait, Reaping::IgnoreSignal, Reaping::NoChildWait );
    struct RestoreSigchld
    {
        struct sigaction saved{};
        ~RestoreSigchld() { ::sigaction( SIGCHLD, &saved, nullptr ); }
    } restore;
    struct sigaction action{};
    ::sigemptyset( &action.sa_mask );
    action.sa_handler = reaping == Reaping::IgnoreSignal ? SIG_IGN : SIG_DFL;
    action.sa_flags = reaping == Reaping::NoChildWait ? SA_NOCLDWAIT : 0;
    REQUIRE( ::sigaction( SIGCHLD, &action, &restore.saved ) == 0 );

    exprs_test::ScratchGuard scratch( "exprs_group_shutdown" );
    std::filesystem::create_directories( scratch.path );
    const auto fifo = scratch.path + "/workers";
    REQUIRE( ::mkfifo( fifo.c_str(), 0600 ) == 0 );
    const int reader = ::open( fifo.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC );
    REQUIRE( reader >= 0 );

    // Both jobs hold the FIFO while alive. The group leader exits on TERM;
    // a worker performing a finite shutdown needs more than the grace period.
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", R"(
        exec 3>"$1"
        ( trap 'sleep 5; exit 0' TERM
          echo ready
          exec 1>&- 2>&-
          sleep 5
          : ) &
        exec 1>&- 2>&-
        wait
    )", "job", fifo };
    bool cancel = false;
    bool ready = false;
    SECTION( "timeout" ) { request.timeoutSeconds = 1; }
    SECTION( "cancel after worker startup" )
    {
        cancel = true;
        request.timeoutSeconds = 10;
        request.onOutput = [&]( std::size_t bytes, std::size_t ) { ready = bytes > 0; };
        request.isCancelled = [&] { return ready; };
    }

    const auto result = ExternalProcess::run( request );
    struct pollfd watch { reader, POLLIN, 0 };
    const int events = ::poll( &watch, 1, 1000 );
    ::close( reader );
    REQUIRE( result.started );
    CHECK( result.timedOut == !cancel );
    CHECK( result.cancelled == cancel );
    if ( reaping == Reaping::Wait )
        CHECK( result.exitSignal == SIGTERM );
    else
        CHECK( result.exitCode == -1 );
    REQUIRE( result.stdOut == "ready\n" );
    CHECK( events == 1 );
    CHECK( ( watch.revents & POLLHUP ) != 0 );
}

TEST_CASE( "external process bounds stdout capture", "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", "yes abcd | head -c 100000" };
    request.stdoutLimitBytes = 1024;
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.exitedCleanly() );
    REQUIRE( result.truncatedStdout );
    REQUIRE( result.stdOut.size() <= 1024 );
}

TEST_CASE( "external process uses a minimal environment baseline", "[sdk][external]" )
{
    // The secret must be present in the PARENT environment: a child can only
    // leak what it inherits, and without this setenv the assertion below
    // would pass even if the child inherited the whole host environment.
    const char *savedSecret = ::getenv( "EXPRS_SECRET" );
    const std::string savedValue = savedSecret ? savedSecret : "";
#ifdef _WIN32
    REQUIRE( ::_putenv_s( "EXPRS_SECRET", "leak-me" ) == 0 );
#else
    REQUIRE( ::setenv( "EXPRS_SECRET", "leak-me", 1 ) == 0 );
#endif
    struct RestoreSecret
    {
        ~RestoreSecret()
        {
#ifdef _WIN32
            if ( savedValue.empty() )
                ::_putenv( "EXPRS_SECRET=" );
            else
                ::_putenv_s( "EXPRS_SECRET", savedValue.c_str() );
#else
            if ( savedValue.empty() )
                ::unsetenv( "EXPRS_SECRET" );
            else
                ::setenv( "EXPRS_SECRET", savedValue.c_str(), 1 );
#endif
        }
        const std::string &savedValue;
    } restoreSecret{ savedValue };

    // Default lane: the minimal baseline denies the secret. The trailing
    // printenv keeps the shell exit status 0 (a lone printenv of an unset
    // variable exits 1).
    ExternalProcessRequest request;
    request.argv = { "/bin/sh", "-c", "printenv EXPRS_SECRET; printenv PATH" };
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.exitedCleanly() );
    INFO( "child stdout: " << result.stdOut );
    REQUIRE( result.stdOut.find( "leak-me" ) == std::string::npos );
    // PATH survives the baseline (the child must still resolve tools); the
    // output carries the variable's VALUE, so a non-empty answer pins the lane.
    REQUIRE( result.stdOut.find_first_not_of( " \t\r\n" ) != std::string::npos );

    // Opt-in control lane: inheritEnvironment=true DOES expose the secret —
    // the contract is "default deny, explicit allow", and both edges are
    // pinned so a future change cannot silently flip either side.
    ExternalProcessRequest inherit = request;
    inherit.inheritEnvironment = true;
    const auto leaked = ExternalProcess::run( inherit );
    REQUIRE( leaked.exitedCleanly() );
    REQUIRE( leaked.stdOut.find( "leak-me" ) != std::string::npos );
}

TEST_CASE( "external process validates argv", "[sdk][external]" )
{
    std::string error;
    REQUIRE_FALSE( ExternalProcess::validateArgv( {}, error ) );
    REQUIRE_FALSE( ExternalProcess::validateArgv( { "/nonexistent/binary-xyz" }, error ) );
    REQUIRE( ExternalProcess::validateArgv( { "/bin/echo" }, error ) );
}

TEST_CASE( "PATH walk: pure helper resolves entries, empty entry is the "
           "current directory, entries beyond MAX_PATH are not truncated",
           "[sdk][external][path_lookup]" )
{
    std::vector<std::string> probes;
    const auto probe = [ & ]( const std::string &candidate ) {
        probes.push_back( candidate );
        return candidate.rfind( "/hit/program" ) != std::string::npos
               || candidate == "./program";
    };

    // First matching entry wins; later entries are still spelled correctly.
    probes.clear();
    REQUIRE( programInSearchPath( "program", "/a:/hit:/c", ':', probe ) );
    REQUIRE( probes.size() == 2 );
    REQUIRE( probes[0] == "/a/program" );
    REQUIRE( probes[1] == "/hit/program" );

    // An EMPTY entry is the current directory (POSIX exec convention):
    // ":/x" and "x:" and "::" all probe "./program", never "/program".
    for ( const std::string &searchPath : { std::string( ":/x" ), std::string( "x:" ),
                                            std::string( ":" ) } )
    {
        probes.clear();
        REQUIRE( programInSearchPath( "program", searchPath, ':', probe ) );
        INFO( "searchPath: " << searchPath );
        REQUIRE( std::find( probes.begin(), probes.end(), "./program" ) != probes.end() );
        REQUIRE( std::find( probes.begin(), probes.end(), "/program" ) == probes.end() );
    }

    // A single empty search path still probes the current directory.
    probes.clear();
    REQUIRE( programInSearchPath( "program", "", ':', probe ) );
    REQUIRE( probes == std::vector<std::string>{ "./program" } );

    // An entry far beyond MAX_PATH passes through untruncated: the mock
    // oracle pins the pure string contract that a filesystem probe on any
    // one platform could silently violate (static evidence for the Windows
    // SearchPathW ladder, which retries beyond its MAX_PATH stack buffer).
    const std::string huge( 5000, 'd' );
    probes.clear();
    REQUIRE( programInSearchPath( "program", huge + ":/hit", ':', probe ) );
    REQUIRE( probes.size() == 2 );
    REQUIRE( probes[0] == huge + "/program" );
    REQUIRE( probes[0].size() == 5000 + 8 );
    REQUIRE( probes[1] == "/hit/program" );

    // No entry matches -> false.
    REQUIRE_FALSE( programInSearchPath( "miss", "/a:/b", ':',
                                        []( const std::string & ) { return false; } ) );
}

#if !defined( _WIN32 )
TEST_CASE( "PATH walk: an empty PATH entry resolves a program in the "
           "current working directory",
           "[sdk][external][path_lookup]" )
{
    // The old inline walk spliced an empty entry into "/program" and probed
    // the filesystem ROOT, so a bare program name sitting in the CWD with
    // PATH=":<anything>" was misreported as "not found in PATH".
    const std::filesystem::path program = "sicnu-path-lookup-prog";
    {
        std::ofstream out( program, std::ios::trunc | std::ios::binary );
        REQUIRE( static_cast<bool>( out ) );
        out << "#!/bin/sh\nexit 0\n";
    }
    REQUIRE( ::chmod( program.c_str(), 0755 ) == 0 );

    const char *savedPath = ::getenv( "PATH" );
    const std::string savedValue = savedPath ? savedPath : "";
    REQUIRE( ::setenv( "PATH", ":/definitely/not/here", 1 ) == 0 );
    std::string error;
    const bool found = ExternalProcess::validateArgv( { program.string() }, error );
    if ( savedPath )
        REQUIRE( ::setenv( "PATH", savedValue.c_str(), 1 ) == 0 );
    else
        ::unsetenv( "PATH" );
    std::filesystem::remove( program );

    INFO( "validateArgv error: " << error );
    REQUIRE( found );
}
#endif

TEST_CASE( "external process reports exec failures", "[sdk][external]" )
{
    ExternalProcessRequest request;
    request.argv = { "/nonexistent/binary-xyz" };
    const auto result = ExternalProcess::run( request );
    REQUIRE_FALSE( result.exitedCleanly() );
    REQUIRE_FALSE( result.error.empty() );
}

TEST_CASE( "workspace effect policy contains resolved execution effects (issue #757)",
           "[sdk][external][policy]" )
{
    // Env var is process-global: save/restore around the whole test.
    const char *saved = ::getenv( "SICNU_MCP_WORKSPACE" );
    const std::string savedValue = saved ? saved : "";
    auto setWorkspace = []( const char *value ) {
#ifdef _WIN32
        // MSVC has no POSIX setenv/unsetenv; _putenv with an empty value
        // removes the variable (documented CRT behavior).
        if ( value )
            ::_putenv_s( "SICNU_MCP_WORKSPACE", value );
        else
            ::_putenv( "SICNU_MCP_WORKSPACE=" );
#else
        if ( value )
            ::setenv( "SICNU_MCP_WORKSPACE", value, 1 );
        else
            ::unsetenv( "SICNU_MCP_WORKSPACE" );
#endif
    };
    struct Restore
    {
        ~Restore()
        {
            if ( !savedValue.empty() )
                ::setenv( "SICNU_MCP_WORKSPACE", savedValue.c_str(), 1 );
            else
                ::unsetenv( "SICNU_MCP_WORKSPACE" );
        }
        const char *saved;
        const std::string &savedValue;
    } restore{ saved, savedValue };

    namespace fs = std::filesystem;
    const std::string root = "/tmp/exprs_test_ws_root";
    const std::string outside = "/tmp/exprs_test_ws_outside";
    fs::remove_all( root );
    fs::remove_all( outside );
    fs::create_directories( root + "/inside" );
    fs::create_directories( outside );
    setWorkspace( root.c_str() );

    auto runEcho = []( const std::string &cwd, std::vector<std::string> extraArgs = {},
                       std::vector<std::string> allowedRoots = {} ) {
        ExternalProcessRequest request;
        request.argv = { "/bin/echo", "-n", "ok" };
        for ( const std::string &argument : extraArgs )
            request.argv.push_back( argument );
        request.workingDirectory = cwd;
        request.additionalAllowedRoots = allowedRoots;
        return ExternalProcess::run( request );
    };

    SECTION( "no workspace policy: escapes are none of the policy's business" )
    {
        setWorkspace( nullptr );
        const auto result = runEcho( outside );
        REQUIRE( result.exitedCleanly() );
        REQUIRE_FALSE( result.refusedByPolicy );
    }
    SECTION( "working directory inside the root runs" )
    {
        const auto result = runEcho( root + "/inside" );
        REQUIRE( result.exitedCleanly() );
        REQUIRE_FALSE( result.refusedByPolicy );
    }
    SECTION( "manifest-constant working directory outside the root is refused before spawn" )
    {
        const auto result = runEcho( outside );
        REQUIRE_FALSE( result.started );
        REQUIRE( result.refusedByPolicy );
        REQUIRE( result.error.find( "workspace_escape" ) != std::string::npos );
    }
    SECTION( "argv path outside the root is refused" )
    {
        const auto result = runEcho( root, { "--output", outside + "/x.txt" } );
        REQUIRE_FALSE( result.started );
        REQUIRE( result.refusedByPolicy );
    }
    SECTION( "argv path inside the root passes" )
    {
        const auto result = runEcho( root, { "--output", root + "/inside/x.txt" } );
        REQUIRE( result.exitedCleanly() );
    }
    SECTION( "additional allowed root (plugin dir) passes" )
    {
        const auto result =
            runEcho( root, { "--payload", outside + "/payload.bin" }, { outside } );
        REQUIRE( result.exitedCleanly() );
    }
    SECTION( "env value pointing outside the root is refused" )
    {
        ExternalProcessRequest request;
        request.argv = { "/bin/echo", "-n", "ok" };
        request.workingDirectory = root;
        request.environment["HOME"] = outside;
        const auto result = ExternalProcess::run( request );
        REQUIRE_FALSE( result.started );
        REQUIRE( result.refusedByPolicy );
        REQUIRE( result.error.find( "environment" ) != std::string::npos );
    }
    SECTION( "relative .. argument escaping the contained cwd is refused" )
    {
        const auto result = runEcho( root + "/inside", { "../../../etc/passwd" } );
        REQUIRE_FALSE( result.started );
        REQUIRE( result.refusedByPolicy );
    }
    SECTION( "relative .. argv[0] is a path fragment and is refused (#1380)" )
    {
        // argv[0] names a program; while it is an absolute system install or
        // a bare PATH name it stays exempt (the external-tool surface). A
        // relative program containing ".." is a location and gets the same
        // containment check as any other argument.
        ExternalProcessRequest request;
        request.argv = { "../../../outside/evil-tool", "-n", "ok" };
        request.workingDirectory = root + "/inside";
        const auto result = ExternalProcess::run( request );
        REQUIRE_FALSE( result.started );
        REQUIRE( result.refusedByPolicy );
        REQUIRE( result.error.find( "program path" ) != std::string::npos );
    }
    SECTION( "absolute system argv[0] stays the exempt program surface (#1380)" )
    {
        const auto result = runEcho( root );
        REQUIRE( result.exitedCleanly() );
        REQUIRE_FALSE( result.refusedByPolicy );
    }

    fs::remove_all( root );
    fs::remove_all( outside );
}

#if !defined( _WIN32 )
TEST_CASE( "a relative argv[0] resolves against the request working directory (#1460)",
           "[sdk][external]" )
{
    // run()'s gate used to be the advisory validateArgv(), which probes a
    // relative program against the HOST cwd, while the actual spawn chdir()s
    // into the request working directory before exec — a tool shipped inside
    // the workspace was refused "not executable" although it would run.
    namespace fs = std::filesystem;
    const std::string root = "/tmp/exprs_test_anchored_prog";
    std::error_code ec;
    fs::remove_all( root, ec );
    fs::create_directories( root + "/bin", ec );
    REQUIRE( writeFile( root + "/bin/tool.sh", "#!/bin/sh\necho anchored-ok\n" ) );
    REQUIRE( ::chmod( ( root + "/bin/tool.sh" ).c_str(), 0755 ) == 0 );

    ExternalProcessRequest request;
    request.argv = { "bin/tool.sh" };
    request.workingDirectory = root;
    request.timeoutSeconds = 30;
    const auto result = ExternalProcess::run( request );
    REQUIRE( result.started );
    REQUIRE( result.exitedCleanly() );
    REQUIRE( result.stdOut.find( "anchored-ok" ) != std::string::npos );

    // Fail-closed complement: a relative program missing UNDER the working
    // directory is refused before any spawn.
    ExternalProcessRequest missing = request;
    missing.argv = { "bin/definitely-not-here.sh" };
    const auto refused = ExternalProcess::run( missing );
    REQUIRE_FALSE( refused.started );
    REQUIRE( refused.error.find( "not executable" ) != std::string::npos );

    fs::remove_all( root, ec );
}
#endif

TEST_CASE( "EN-22-F08: non-positive timeout budgets fold onto the 3600 s default",
           "[exprs][external-process][EN-22-F08]" )
{
    // The request contract documents (<=0 = 3600); run() used to map ==0 to
    // INT_MAX, so a manifest-declared "timeout_seconds": 0 ran unbounded.
    REQUIRE( exprs::ExternalProcessRequest::effectiveTimeoutSeconds( 0 ) == 3600 );
    REQUIRE( exprs::ExternalProcessRequest::effectiveTimeoutSeconds( -5 ) == 3600 );
    REQUIRE( exprs::ExternalProcessRequest::effectiveTimeoutSeconds( 7 ) == 7 );
    REQUIRE( exprs::ExternalProcessRequest::effectiveTimeoutSeconds( 3600 ) == 3600 );
}
