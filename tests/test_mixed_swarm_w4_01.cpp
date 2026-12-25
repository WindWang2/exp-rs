/***************************************************************************
  tests/test_mixed_swarm_w4_01.cpp — Cluster W4-01 regression cases.

  Pins the planning/red-driver utility contracts repaired in the issue sweep:
  location-independent scripts, atomic enrichment conflict handling, bounded
  sidecar text patching, honest RED driver output, checked GDAL handles, C++
  comment/literal stripping, timeout containment, and tolerant issue dumping.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <string>
#include "support/host_python_process.h"

static QString readRepoText( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    // X-TE-01-F01: fail closed — an unreadable repo file used to yield an
    // empty string, which passes every negative-assertion pin
    // (REQUIRE(!contains)) and fails every positive one in confusing ways.
    FAIL( "readRepoText cannot open repo file: " + relativePath.toStdString() );
    return {};
  }
  return QString::fromUtf8( file.readAll() );
}

TEST_CASE( "apply_enrichment: conflicts abort before any sidecar write [R1-scripts-P3-03]", "[mixed][w4_01][scripts]" )
{
  const QString script = readRepoText( QStringLiteral( ".planning/processing-meta-r4/apply_enrichment.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "Path(__file__).resolve().parents[2]" ) ) );
  CHECK( script.contains( QStringLiteral( "with open(path, encoding=\"utf-8\") as source:" ) ) );
  CHECK( script.contains( QStringLiteral( "with open(fp, \"w\", encoding=\"utf-8\") as target:" ) ) );
  const qsizetype conflictPos = script.indexOf( QStringLiteral( "if conflicts:" ) );
  const qsizetype writePos = script.indexOf( QStringLiteral( "for fp, doc in pending.items():" ) );
  REQUIRE( conflictPos >= 0 );
  REQUIRE( writePos >= 0 );
  CHECK( writePos > conflictPos );
  CHECK_FALSE( script.contains( QStringLiteral( "/home/kevin/project/exp-rs-processing-meta-r4" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "sys.exit(f\"refusing to overwrite non-empty authored key" ) ) );
}

TEST_CASE( "gen_matrix: census counts derive from scanned registrations [R1-scripts-P3-04]", "[mixed][w4_01][scripts]" )
{
  const QString script = readRepoText( QStringLiteral( ".planning/processing-meta-r4/gen_matrix.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "total_rows = len(rows)" ) ) );
  CHECK( script.contains( QStringLiteral( "{total_rows} 注册" ) ) );
  CHECK( script.contains( QStringLiteral( "{total_rows-len(sparse_missing)}/{total_rows}" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "def sh(" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "subprocess" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "/home/kevin/project/exp-rs-processing-meta-r4" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "157" ) ) );
}

TEST_CASE( "fix_sidecar_arrays: row patch positions stay valid inside the parameters span [R1-scripts-P3-05]", "[mixed][w4_01][scripts]" )
{
  const QString script = readRepoText( QStringLiteral( ".planning/r10-algorithms/research/fix_sidecar_arrays.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "patches = []" ) ) );
  CHECK( script.contains( QStringLiteral( "while open_idx > span[0]" ) ) );
  CHECK( script.contains( QStringLiteral( "row opening brace not found" ) ) );
  CHECK( script.contains( QStringLiteral( "key=lambda patch: patch[0], reverse=True" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "while not lines[open_idx].strip().startswith(\"{\"):" ) ) );
}

TEST_CASE( "red_driver: RED-CONFIRMED matches the red evidence condition [R1-scripts-P3-01]", "[mixed][w4_01][red-driver]" )
{
  const QString source = readRepoText( QStringLiteral( ".planning/zcode-r20-05/red-drivers/red_driver.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );

  CHECK( source.contains( QStringLiteral( "failures == 0 ? \"RED-CONFIRMED" ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "failures > 0 ? \"RED-CONFIRMED" ) ) );
}

TEST_CASE( "sv2_driver: GDAL creation and check rows are validated before use [R1-scripts-P3-02]", "[mixed][w4_01][red-driver]" )
{
  const QString source = readRepoText( QStringLiteral( ".planning/zcode-r20-05/red-drivers/sv2_driver.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );

  CHECK( source.contains( QStringLiteral( "if ( driver == nullptr )" ) ) );
  CHECK( source.contains( QStringLiteral( "if ( ds == nullptr )" ) ) );
  CHECK( source.contains( QStringLiteral( "report.checks.empty()" ) ) );
}

TEST_CASE( "check_braces: comments and character literals do not affect balance [R1-scripts-P3-07]", "[mixed][w4_01][scripts]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  QDir root( dir.path() );
  REQUIRE( root.mkpath( QStringLiteral( "tests" ) ) );
  QFile fixture( root.filePath( QStringLiteral( "tests/test_r24_a_comments.cpp" ) ) );
  REQUIRE( fixture.open( QIODevice::WriteOnly ) );
  fixture.write( R"cpp(int main()
{
  /* { ( */
  const char brace = '{';
  const char paren = '(';
  const char *text = "{(";
  return 0;
}
)cpp" );
  fixture.close();

  QProcess process;
  process.setWorkingDirectory( dir.path() );
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.start( QStringLiteral( "python3" ), { QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( ".planning/zcode-r24-A-science/check_braces.py" ) ) } );
  REQUIRE( process.waitForFinished( 60000 ) );
  const QString output = QString::fromUtf8( process.readAllStandardOutput() );
  INFO( "stderr: " << process.readAllStandardError().toStdString() );
  CHECK( process.exitStatus() == QProcess::NormalExit );
  CHECK( process.exitCode() == 0 );
  CHECK( output.contains( QStringLiteral( "braces 0 parens 0" ) ) );
}

TEST_CASE( "run_tests: harness paths are local and timeouts become failures [R1-scripts-P3-06]", "[mixed][w4_01][scripts]" )
{
  const QString script = readRepoText( QStringLiteral( ".planning/zcode-r24-C-harness-workbench/run_tests.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "Path(__file__).resolve().parents[2]" ) ) );
  CHECK( script.contains( QStringLiteral( "R24C_ROOT" ) ) );
  CHECK( script.contains( QStringLiteral( "except subprocess.TimeoutExpired:" ) ) );
  CHECK( script.contains( QStringLiteral( "return 124, f\"timeout after {TIMEOUT_S} s\"" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "C:\\Users\\wangj.KEVIN" ) ) );
}

TEST_CASE( "dump_odd_issues: paths follow the script and missing fields stay empty [R1-_longtail-P3-54]", "[mixed][w4_01][scripts]" )
{
  const QString script = readRepoText( QStringLiteral( ".scratch/dump_odd_issues.py" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "SCRATCH = Path(__file__).resolve().parent" ) ) );
  CHECK( script.contains( QStringLiteral( "INPUT = SCRATCH / 'issue_snapshot_t0.json'" ) ) );
  CHECK( script.contains( QStringLiteral( "OUTPUT = SCRATCH / 'odd_issues_full.md'" ) ) );
  CHECK( script.contains( QStringLiteral( "i.get('url', '')" ) ) );
  CHECK( script.contains( QStringLiteral( "i.get('body') or ''" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "open('.scratch/" ) ) );
}
