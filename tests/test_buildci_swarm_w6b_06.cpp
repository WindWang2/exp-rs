/***************************************************************************
  tests/test_buildci_swarm_w6b_06.cpp — Cluster W6b-06 regression cases.

  Build/tooling contracts that can be pinned without executing the sample
  foundry: CLI help truthfulness, defensive GDAL error handling, portable
  verification scripts, and Python/C++ snapshot-diff parity.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QProcess>
#include "support/host_python_process.h"
#include <QString>
#include <QTemporaryDir>

namespace
{
QString readRepoFile( const QString &relativePath )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( relativePath ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QString();
  return QString::fromUtf8( file.readAll() );
}

/// Execute the Python reference implementation on a fixture pair and return
/// its exact stdout bytes. The pair is written into a per-call temporary
/// directory so parallel ctest lanes cannot interleave.
QByteArray runSnapshotDiffRef( const QByteArray &recorded, const QByteArray &live )
{
  QTemporaryDir tmp;
  if ( !tmp.isValid() )
    return QByteArray();
  for ( const char *name : { "recorded.json", "live.json" } )
  {
    QFile f( tmp.filePath( QString::fromLatin1( name ) ) );
    if ( !f.open( QIODevice::WriteOnly ) )
      return QByteArray();
    const QByteArray &payload =
        QLatin1String( name ) == QLatin1String( "recorded.json" ) ? recorded : live;
    if ( f.write( payload ) != payload.size() )
      return QByteArray();
    f.close();
  }

  QProcess process;
  process.setProcessEnvironment( sicnu::test::hostPythonEnvironment() );
  process.setWorkingDirectory( QStringLiteral( CMAKE_SOURCE_DIR ) );
  process.start( QStringLiteral( "python3" ),
                 { QStringLiteral( "tools/verification12/snapshot_diff_ref.py" ),
                   tmp.filePath( QStringLiteral( "recorded.json" ) ),
                   tmp.filePath( QStringLiteral( "live.json" ) ) } );
  if ( !process.waitForFinished( 60000 ) )
    return QByteArray();
  // TE-03-F07: stdout bytes alone are not enough — snapshot_diff_ref.py exits
  // 0 on a computed report and 2 on usage error; a non-zero exit (even after
  // printing plausible text) must fail the contract check.
  if ( process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 )
    return QByteArray();
  return process.readAllStandardOutput();
}
} // namespace

TEST_CASE( "sample generator help states explicit truth product selection [F-O-tools-packaging-02-02]",
           "[buildci][w6b_06][tools]" )
{
  const QString source = readRepoFile( QStringLiteral( "tools/generate_sample_data.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );

  CHECK( source.contains( QStringLiteral( "Truth layers are" ) ) );
  CHECK( source.contains( QStringLiteral( "independent catalog ids and must be listed explicitly." ) ) );
  CHECK_FALSE( source.contains( QStringLiteral( "Truth companions" ) ) );
}

TEST_CASE( "training shapefile import EPSG failure before layer creation [F-O-tools-packaging-02-03]",
           "[buildci][w6b_06][tools]" )
{
  const QString source = readRepoFile( QStringLiteral( "tools/sample_foundry.cpp" ) );
  REQUIRE_FALSE( source.isEmpty() );

  const int createPos = source.indexOf( QStringLiteral( "OGRLayer *layer = ds->CreateLayer( \"training_samples\"" ) );
  const int importPos = source.indexOf( QStringLiteral( "if ( srs.importFromEPSG( 32648 ) != OGRERR_NONE )" ) );
  REQUIRE( createPos >= 0 );
  CHECK( importPos >= 0 );
  CHECK( importPos < createPos );
  CHECK( source.contains( QStringLiteral( "cannot import EPSG:32648 (PROJ database unavailable?)" ) ) );
}

TEST_CASE( "configure_v12 derives worktree root and checks every failure [F-O-tools-packaging-02-04]",
           "[buildci][w6b_06][tools]" )
{
  const QString script = readRepoFile( QStringLiteral( "tools/verification12/configure_v12.cmd" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "%~dp0..\\.." ) ) );
  CHECK( script.contains( QStringLiteral( "pushd" ) ) );
  CHECK( script.contains( QStringLiteral( "exit /b 1" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "C:\\Users\\wangj" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "exp-rs-worktrees" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "cd /d C:\\" ) ) );
}

TEST_CASE( "build_v12 derives worktree root and checks every failure [F-O-tools-packaging-02-04]",
           "[buildci][w6b_06][tools]" )
{
  const QString script = readRepoFile( QStringLiteral( "tools/verification12/build_v12.cmd" ) );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "%~dp0..\\.." ) ) );
  CHECK( script.contains( QStringLiteral( "pushd" ) ) );
  CHECK( script.contains( QStringLiteral( "if not exist \"%VCVARS%\"" ) ) );
  CHECK( script.contains( QStringLiteral( "call \"%VCVARS%\" ||" ) ) );
  CHECK( script.contains( QStringLiteral( "exit /b 1" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "C:\\Users\\wangj" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "exp-rs-worktrees" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "cd /d C:\\" ) ) );
}

TEST_CASE( "snapshot diff reference output pinned to the shared contract [F-O-tools-packaging-02-05]",
           "[buildci][w6b_06][tools]" )
{
  // The expected bytes below are computed from the specification in
  // src/contracts/snapshot_diff.h (the same bytes the C++ implementation is
  // specified to produce): every non-identity payload member is compared,
  // lines sort by change class then kind then id, scalar payloads render as
  // canonical JSON (quotes included). Pre-fix the reference compared only
  // the `origin` member, so the `cost` change in this fixture produced no
  // line and the output silently disagreed with the C++ report.
  const QByteArray recorded =
      R"json({"schema":"exp.contract.graph.v1","nodes":[{"kind":"capability_entry","id":"op/a","origin":"registry","cost":"low"},{"kind":"capability_entry","id":"op/b","origin":"registry","cost":"high"},{"kind":"capability_entry","id":"op/gone","origin":"registry"}],"edges":[{"kind":"requires","from":"op/a","to":"op/b","origin":"declared"}]})json";
  const QByteArray live =
      R"json({"schema":"exp.contract.graph.v1","nodes":[{"kind":"capability_entry","id":"op/a","origin":"registry","cost":"medium"},{"kind":"capability_entry","id":"op/b","origin":"registry","cost":"high"},{"kind":"capability_entry","id":"op/new","origin":"registry"}],"edges":[{"kind":"requires","from":"op/a","to":"op/b","origin":"declared"}]})json";

  const QByteArray expected =
      "snapshot schema: exp.contract.graph.v1\n"
      "differences: 3 (+1 -1 ~1)\n"
      "  + capability_entry op/new\n"
      "  - capability_entry op/gone\n"
      "  ~ capability_entry op/a cost: `\"low\"` -> `\"medium\"`\n";

  const QByteArray actual = runSnapshotDiffRef( recorded, live );
  INFO( "stdout: " << actual.toStdString() );
  CHECK( actual == expected );

  // The empty-report branch is part of the byte contract too.
  const QByteArray census =
      R"json({"schema":"exp.determinism_census.v1","entries":[{"operatorId":"op/x","origin":"census","mode":"sequential"}]})json";
  const QByteArray expectedEmpty =
      "snapshot schema: exp.determinism_census.v1\n"
      "no element differences\n";
  CHECK( runSnapshotDiffRef( census, census ) == expectedEmpty );

  // Anchor: the drifted comparison that only looked at `origin` is gone, and
  // the schema-mismatch prose matches the C++ report verbatim.
  const QString pySource = readRepoFile( QStringLiteral( "tools/verification12/snapshot_diff_ref.py" ) );
  REQUIRE_FALSE( pySource.isEmpty() );
  CHECK_FALSE( pySource.contains( QStringLiteral( "\"field\": \"origin\"" ) ) );
  CHECK( pySource.contains( QStringLiteral( "_payload_fields" ) ) );
  CHECK( pySource.contains( QStringLiteral( "the recorded and live documents do not" ) ) );
  CHECK_FALSE( pySource.contains( QStringLiteral( "SCHEMA MISMATCH — regenerate and review." ) ) );
}
