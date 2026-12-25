/***************************************************************************
  tests/test_buildci_swarm_w6b_47.cpp — Cluster W6b-47 regression cases.

  Lab-pack sensor-truth prose must describe the rasters that
  gen_lab_fixtures.py really writes, and --check must compare the complete
  on-disk pack set rather than only the files selected for regeneration.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

namespace
{

QString readGenerator()
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/gen_lab_packs.py" ) ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

} // namespace

TEST_CASE( "lab pack sensor truth matches generated SAR and hyperspectral fixtures [F-O-scripts-03-07]",
           "[buildci][w6b_47][scripts]" )
{
  const QString script = readGenerator();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "before/after pair plus 2-band " ) ) );
  CHECK( script.contains( QStringLiteral( "before/after stack; DEM in metres; change_groundtruth codes 0=no 1=change" ) ) );
  CHECK( script.contains( QStringLiteral( "hyperspectral scene 256x256 with 10 bands in the VNIR range" ) ) ); // #2460
  CHECK_FALSE( script.contains( QStringLiteral( "before/after pair plus 6-scene " ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "hyperspectral scene 256x256 with N bands" ) ) );
}

TEST_CASE( "lab pack check rejects stale on-disk pack manifests [F-O-scripts-03-08]",
           "[buildci][w6b_47][scripts]" )
{
  const QString script = readGenerator();
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "expected_paths = set()" ) ) );
  CHECK( script.contains( QStringLiteral( "expected_paths.add(out)" ) ) );
  CHECK( script.contains( QStringLiteral( "disk_paths = {" ) ) );
  CHECK( script.contains( QStringLiteral( "for name in os.listdir(PACKS_DIR)" ) ) );
  CHECK( script.contains( QStringLiteral( "if name.endswith(\".pack.json\")" ) ) );
  CHECK( script.contains( QStringLiteral( "stale = sorted(disk_paths - expected_paths)" ) ) );
  CHECK( script.contains( QStringLiteral( "print(f\"STALE {path}\")" ) ) );
  CHECK( script.contains( QStringLiteral( "if drifted or stale:" ) ) );
  CHECK( script.contains( QStringLiteral( "sys.exit(1)" ) ) );

  const int diskPos = script.indexOf( QStringLiteral( "disk_paths = {" ) );
  const int stalePos = script.indexOf( QStringLiteral( "stale = sorted(disk_paths - expected_paths)" ) );
  const int reportPos = script.indexOf( QStringLiteral( "print(f\"STALE {path}\")" ) );
  const int exitPos = script.indexOf( QStringLiteral( "if drifted or stale:" ) );
  REQUIRE( diskPos >= 0 );
  CHECK( stalePos > diskPos );
  CHECK( reportPos > stalePos );
  CHECK( exitPos > reportPos );
}
