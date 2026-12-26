/***************************************************************************
  tests/test_scripts_swarm_w4_69.cpp — Cluster W4-69 regression case.

  export_lab_map_mcp.py must treat an empty compose content array as "no
  layout" and must turn a closed MCP stdin pipe into the script's typed exit
  path rather than leaking IndexError or BrokenPipeError tracebacks.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

TEST_CASE( "export lab map MCP: empty content and broken pipe are typed failures [R1-scripts-P3-28]",
           "[scripts][w4_69]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  QFile mapspec( dir.filePath( QStringLiteral( "mapspec.json" ) ) );
  REQUIRE( mapspec.open( QIODevice::WriteOnly | QIODevice::Text ) );
  mapspec.write( "{}\n" );
  mapspec.close();

  QFile driver( dir.filePath( QStringLiteral( "check_export.py" ) ) );
  REQUIRE( driver.open( QIODevice::WriteOnly | QIODevice::Text ) );
  driver.write( R"py(import contextlib
import io
import sys

sys.path.insert(0, sys.argv[1])
import export_lab_map_mcp as mod

mapspec = sys.argv[2]
outdir = sys.argv[3]

class BrokenStdin:
    def write(self, _text):
        raise BrokenPipeError(32, "broken pipe")
    def flush(self):
        pass

class FakeProc:
    def __init__(self, *args, **kwargs):
        self.stdin = BrokenStdin()
        self.stdout = iter(())
    def terminate(self):
        pass

class EmptyClient:
    def __init__(self, proc):
        pass
    def call(self, method, params=None, timeout=120):
        if method == "initialize":
            return {}
        if params and params.get("name") == "cartography:compose":
            return {"content": []}
        return {}

def run_scenario(label, client_cls):
    old_popen = mod.subprocess.Popen
    old_client = mod.McpClient
    old_argv = sys.argv[:]
    stderr = io.StringIO()
    mod.subprocess.Popen = FakeProc
    mod.McpClient = client_cls
    sys.argv = ["export_lab_map_mcp.py", "--binary", "fake",
                "--mapspec", mapspec, "--directory", outdir]
    try:
        with contextlib.redirect_stderr(stderr):
            try:
                mod.main()
                kind = "returned"
                detail = ""
            except SystemExit as exc:
                kind = "SystemExit"
                detail = str(exc.code)
            except Exception as exc:
                kind = type(exc).__name__
                detail = str(exc)
    finally:
        mod.subprocess.Popen = old_popen
        mod.McpClient = old_client
        sys.argv = old_argv
    text = detail + "\n" + stderr.getvalue()
    print(f"{label}_system_exit={kind == 'SystemExit'}")
    print(f"{label}_broken_pipe_type={kind == 'BrokenPipeError'}")
    print(f"{label}_index_error={kind == 'IndexError'}")
    print(f"{label}_closed_stdin={'MCP server closed stdin' in text}")
    print(f"{label}_no_layout={'compose returned no layout id' in text}")

run_scenario("broken", mod.McpClient)
run_scenario("empty", EmptyClient)
)py" );
  driver.close();

  QProcess process;
  process.setWorkingDirectory( QString::fromUtf8( CMAKE_SOURCE_DIR ) );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ),
                 { dir.filePath( QStringLiteral( "check_export.py" ) ),
                   QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts" ) ),
                   mapspec.fileName(), dir.filePath( QStringLiteral( "out" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString stdoutText = QString::fromUtf8( process.readAllStandardOutput() );
  const QString stderrText = QString::fromUtf8( process.readAllStandardError() );
  INFO( "stdout: " << stdoutText.toStdString() );
  INFO( "stderr: " << stderrText.toStdString() );

  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( stdoutText.contains( QStringLiteral( "broken_system_exit=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "broken_closed_stdin=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "broken_broken_pipe_type=False" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "empty_system_exit=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "empty_no_layout=True" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "empty_index_error=False" ) ) );
  // TE-17-F10: pin all 10 emitted discriminators so the scenarios cannot pass
  // via the wrong failure kind (raw BrokenPipeError / IndexError / layout path).
  CHECK( stdoutText.contains( QStringLiteral( "broken_index_error=False" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "broken_no_layout=False" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "empty_broken_pipe_type=False" ) ) );
  CHECK( stdoutText.contains( QStringLiteral( "empty_closed_stdin=False" ) ) );
}
