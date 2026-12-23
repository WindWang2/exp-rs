// tests/test_buildci_ocr_p1_2795.cpp — behavioral regression for #2795:
// the verification ladder's CTest resume identity must cover the registered
// test executables and the test sources, not only the registration text.
// Scenario (a fake build tree + a stub ctest on PATH):
//   run 1  — lane executes, state records the identity
//   run 2  — unchanged tree: --resume reuses the pass (resumed = 1)
//   run 3  — the test SOURCE is edited and the binary is rebuilt (touched):
//            --resume must NOT reuse — the lane re-executes (resumed = 0)
// Before the fix, run 3 reused the stale pass and could still print
// OVERALL: PASSED. POSIX-only: the stub is a shell script (recorded as
// Windows-not-applicable — the identity math itself is platform-free).
#ifndef _WIN32

#include <catch2/catch_test_macros.hpp>

#include <QTemporaryDir>

#include <cstdlib>
#include <chrono>
#include <iostream>

#include <sys/wait.h> // WEXITSTATUS (POSIX-only file: shell stub scenario)
#include <filesystem>
#include <fstream>
#include <string>

namespace
{

namespace fs = std::filesystem;

void writeFile( const fs::path &path, const std::string &content )
{
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
}

/// Builds the fake CMake tree: a configured marker, a Catch2 discovery
/// include naming one registered executable, that executable, and a tiny
/// fake source tree the identity hashes.
fs::path makeBuildTree( const fs::path &root )
{
    const fs::path build = root / "build";
    const fs::path src = root / "fake-repo";
    fs::create_directories( build / "tests" );
    fs::create_directories( src / "tests" );
    fs::create_directories( root / "bin" );

    writeFile( build / "CMakeCache.txt", "CMAKE_FAKE_MARKER=1\n" );
    writeFile( build / "CTestTestfile.cmake",
               "# CMake generated Testfile for \n"
               "# Source directory: " + src.string() + "\n"
               "# Build directory: " + build.string() + "\n"
               "subdirs(\"tests\")\n" );
    writeFile( build / "tests" / "test_dummy-abc123_include.cmake",
               "catch_discover_tests_impl(\n"
               "  TEST_EXECUTABLE [==[" + ( build / "test_dummy" ).string() + "]==]\n"
               ")\n" );
    writeFile( build / "test_dummy", "fake-elf-bytes\n" );
    writeFile( src / "tests" / "test_dummy.cpp", "int main() { return 0; }\n" );

    // Stub ctest: answers the capability probe without --no-tests support,
    // then reports a successful run for every invocation.
    const fs::path stub = root / "bin" / "ctest";
    writeFile( stub,
               "#!/bin/sh\n"
               "if [ \"$1\" = \"--help\" ]; then echo \"ctest usage\"; exit 0; fi\n"
               "echo \"100% tests passed, 0 tests failed out of 12\"\n"
               "exit 0\n" );
    fs::permissions( stub, fs::perms::owner_exec | fs::perms::owner_read
                               | fs::perms::owner_write );
    return build;
}

/// Runs one ladder invocation; returns the JSON results file's text.
std::string runLadder( const fs::path &root, const fs::path &build, bool resume,
                       std::string *stderrOut = nullptr, int expectedRc = 0 )
{
    const std::string results = ( root / "results.json" ).string();
    const std::string errFile = root / "ladder_stderr.txt";
    const std::string stdoutFile = root / "ladder_stdout.txt";
    std::string cmd = "PATH=" + ( root / "bin" ).string() + ":$PATH";
    // ctest's env governance pins PYTHONHOME/PYTHONPATH to the BUILD tree's
    // configured interpreter; the ladder subprocess must run with the host
    // python it resolves on PATH, so the pins are stripped for it.
    cmd += " env -u PYTHONHOME -u PYTHONPATH";
    cmd += " QT_QPA_PLATFORM=offscreen python3";
    cmd += " " + ( fs::path( CMAKE_SOURCE_DIR ) / "scripts" / "verification_ladder.py" ).string();
    cmd += " --build-dir " + build.string();
    cmd += " --lanes L8";
    if ( resume )
        cmd += " --resume";
    cmd += " --json " + results;
    const int rc = WEXITSTATUS( std::system(
        ( cmd + " >\"" + stdoutFile + "\" 2>\"" + errFile + "\"" ).c_str() ) );
    // Surface the ladder's own diagnosis when it fails (reviewed: an opaque
    // exit code here cost a debug cycle once already).
    if ( rc != 0 )
    {
        std::ifstream out( stdoutFile, std::ios::binary );
        const std::string outText( ( std::istreambuf_iterator<char>( out ) ),
                                   std::istreambuf_iterator<char>() );
        INFO( "ladder rc=" << rc << " stderr=[" << ( stderrOut ? *stderrOut : std::string() )
                          << "] stdout_tail=[" << outText.substr( outText.size() > 800 ? outText.size() - 800 : 0 )
                          << "]" );
    }
    {
        std::ifstream err( errFile, std::ios::binary );
        const std::string errText( ( std::istreambuf_iterator<char>( err ) ),
                                   std::istreambuf_iterator<char>() );
        if ( stderrOut )
            *stderrOut = errText;
        if ( rc != 0 )
        {
            std::ifstream out( stdoutFile, std::ios::binary );
            const std::string outText( ( std::istreambuf_iterator<char>( out ) ),
                                       std::istreambuf_iterator<char>() );
            std::cerr << "[ladder-diag] rc=" << rc << " stderr=["
                      << errText << "] stdout_tail=["
                      << outText.substr( outText.size() > 1200 ? outText.size() - 1200 : 0 )
                      << "]\n";
        }
    }
    // A resume-only invocation legitimately exits 1: the ladder's honesty
    // guard reports OVERALL: ATTENTION when nothing actually executed
    // ("no new evidence is not a pass"). The resume verdict itself is read
    // from the results JSON by the caller.
    REQUIRE( rc == expectedRc );
    std::ifstream in( results, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
}

int jsonInt( const std::string &json, const std::string &key )
{
    const size_t pos = json.find( "\"" + key + "\"" );
    if ( pos == std::string::npos )
        return -1;
    const size_t colon = json.find( ':', pos );
    return std::atoi( json.c_str() + colon + 1 );
}

} // namespace

TEST_CASE( "ladder resume refuses stale identity after edit + rebuild (#2795)",
           "[buildci][ocr_p1_2795]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const fs::path root( tmp.path().toStdString() );
    const fs::path build = makeBuildTree( root );

    // Run 1: the lane executes (nothing recorded yet).
    std::string run1 = runLadder( root, build, /*resume=*/false );
    REQUIRE( jsonInt( run1, "planned_items" ) == 1 );
    REQUIRE( jsonInt( run1, "executed_items" ) == 1 );
    REQUIRE( jsonInt( run1, "resumed_items" ) == 0 );

    // Run 2: identical tree — the recorded pass is legitimately reusable.
    // Resume-only run: exit 1 (the ladder's "no new evidence" honesty note),
    // verdict asserted via the JSON counters below.
    std::string run2 = runLadder( root, build, /*resume=*/true,
                                  /*stderrOut=*/nullptr, /*expectedRc=*/1 );
    REQUIRE( jsonInt( run2, "resumed_items" ) == 1 );
    REQUIRE( jsonInt( run2, "executed_items" ) == 0 );

    // Run 3: edit the test source AND rebuild the binary (touch = new mtime,
    // same as a real recompile at an unchanged HEAD). The stale pass must be
    // refused: the lane re-executes instead of resuming.
    const auto tomorrow = fs::last_write_time( build / "test_dummy" )
                          + std::chrono::hours( 24 );
    fs::last_write_time( build / "test_dummy", tomorrow );
    writeFile( root / "fake-repo" / "tests" / "test_dummy.cpp",
               "int main() { return 42; } // edited test body\n" );

    std::string run3 = runLadder( root, build, /*resume=*/true );
    REQUIRE( jsonInt( run3, "resumed_items" ) == 0 );
    REQUIRE( jsonInt( run3, "executed_items" ) == 1 );

    // Run 4: after the rebuild-and-edit, the fresh pass is once again
    // resumable — identity covers the new state deterministically.
    std::string run4 = runLadder( root, build, /*resume=*/true,
                                  /*stderrOut=*/nullptr, /*expectedRc=*/1 );
    REQUIRE( jsonInt( run4, "resumed_items" ) == 1 );
    REQUIRE( jsonInt( run4, "executed_items" ) == 0 );
}

#endif // !_WIN32 — Windows not applicable: the scenario drives a POSIX
       // shell stub ctest (#2800 sibling note). The identity math it
       // protects is platform-free Python exercised by the same script.
