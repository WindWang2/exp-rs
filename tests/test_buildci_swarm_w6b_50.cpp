/***************************************************************************
  tests/test_buildci_swarm_w6b_50.cpp — Cluster W6b-50 regression case.

  A missing checkpoint harvest is not a successful lab run: the sidecars that
  verify_lab_outputs.py grades must be written atomically, and every miss must
  make the runner exit nonzero while naming the downstream assertion it dooms.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "lab pipeline runner fails missing checkpoint harvests atomically [F-O-scripts-06-08]",
           "[buildci][w6b_50][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/run_lab_pipelines.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "def atomic_json_dump(path, payload):" ) ) );
  CHECK( script.contains( QStringLiteral( "tempfile.mkstemp(prefix=\".harvest_\", suffix=\".tmp\", dir=directory)" ) ) );
  CHECK( script.contains( QStringLiteral( "os.replace(tmp, path)" ) ) );
  CHECK( script.contains( QStringLiteral( "os.remove(tmp)" ) ) );
  CHECK( script.contains( QStringLiteral( "atomic_json_dump(out, hit[2])" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "json.dump(hit[2], open(out, \"w\"), indent=1)" ) ) );

  CHECK( script.contains( QStringLiteral( "harvest_missed = []" ) ) );
  CHECK( script.contains( QStringLiteral( "harvest_missed.append((name, out, \"H2_ppi_endmembers\"))" ) ) );
  CHECK( script.contains( QStringLiteral( "harvest_missed.append((name, out, \"K3_otsu_threshold_sanity\"))" ) ) );
  CHECK( script.contains( QStringLiteral( "downstream H2_ppi_endmembers will fail" ) ) );
  CHECK( script.contains( QStringLiteral( "downstream K3_otsu_threshold_sanity will fail" ) ) );
  CHECK( script.contains( QStringLiteral( "if failed or harvest_missed:" ) ) );
  CHECK( script.contains( QStringLiteral( "MISSING checkpoint harvests:" ) ) );

  const int failureBranchPos = script.indexOf( QStringLiteral( "if failed or harvest_missed:" ) );
  const int returnPos = script.indexOf( QStringLiteral( "return 1" ), failureBranchPos );
  const int successPos = script.indexOf( QStringLiteral( "All four pipelines succeeded." ) );
  REQUIRE( failureBranchPos >= 0 );
  CHECK( returnPos > failureBranchPos );
  CHECK( successPos > returnPos );
}
