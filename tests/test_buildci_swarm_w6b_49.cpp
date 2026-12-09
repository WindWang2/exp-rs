/***************************************************************************
  tests/test_buildci_swarm_w6b_49.cpp — Cluster W6b-49 regression cases.

  Classroom batch discovery must not silently discard JSON/CSV experiment
  artifacts, and the timeout path must stay bounded even when an escaped
  grandchild inherits the worker's pipes.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{

QString readDriver()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/run_classroom_batch.py" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

} // namespace

TEST_CASE( "classroom batch data extensions are opt-in skips with JSON accounting [F-O-scripts-06-05]",
           "[buildci][w6b_49][scripts]" )
{
  const QString script = readDriver();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def parse_skip_extensions(value):" ) ) );
  CHECK( script.contains( QStringLiteral( "extensions.add(ext if ext.startswith(\".\") else \".\" + ext)" ) ) );
  CHECK( script.contains( QStringLiteral( "def discover_submissions(submissions_dir, out_prefix, pattern, skip_extensions=None):" ) ) );
  CHECK( script.contains( QStringLiteral( "if os.path.splitext(name)[1].lower() in skip_extensions:" ) ) );
  CHECK( script.contains( QStringLiteral( "skipped_files.append(name)" ) ) );
  CHECK( script.contains( QStringLiteral( "return found, skipped_files" ) ) );
  CHECK( script.contains( QStringLiteral( "parser.add_argument(\"--skip-extensions\", default=\"\"," ) ) );
  CHECK( script.contains( QStringLiteral( "\"(for example .csv,.json; default: none)\"" ) ) );
  CHECK( script.contains( QStringLiteral( "submissions, skipped_files = discover_submissions(" ) ) );
  CHECK( script.contains( QStringLiteral( "parse_skip_extensions(args.skip_extensions))" ) ) );
  CHECK( script.contains( QStringLiteral( "\"skipped_files\": list(skipped_files)," ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "if os.path.splitext(name)[1].lower() in (\".csv\", \".json\"):" ) ) );
}

TEST_CASE( "classroom batch timeout drain is bounded and closes inherited pipes [F-O-scripts-06-06]",
           "[buildci][w6b_49][scripts]" )
{
  const QString script = readDriver();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "out, err = proc.communicate(timeout=10)" ) ) );
  CHECK( script.contains( QStringLiteral( "except subprocess.TimeoutExpired:" ) ) );
  CHECK( script.contains( QStringLiteral( "for stream in (proc.stdout, proc.stderr):" ) ) );
  CHECK( script.contains( QStringLiteral( "stream.close()" ) ) );
  CHECK( script.contains( QStringLiteral( "out, err = b\"\", b\"\"" ) ) );
  CHECK( script.contains( QStringLiteral( "proc.wait(timeout=1)" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "out, err = proc.communicate()\n" ) ) );

  const int killPos = script.indexOf( QStringLiteral( "kill_process_group(proc)" ) );
  const int drainPos = script.indexOf( QStringLiteral( "proc.communicate(timeout=10)" ), killPos );
  const int closePos = script.indexOf( QStringLiteral( "stream.close()" ), drainPos );
  const int waitPos = script.indexOf( QStringLiteral( "proc.wait(timeout=1)" ), closePos );
  const int rowPos = script.indexOf( QStringLiteral( "row[\"status\"] = \"timeout\"" ), waitPos );
  REQUIRE( killPos >= 0 );
  CHECK( drainPos > killPos );
  CHECK( closePos > drainPos );
  CHECK( waitPos > closePos );
  CHECK( rowPos > waitPos );
}
