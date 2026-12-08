/***************************************************************************
  tests/test_scripts_swarm_w4_71.cpp — Cluster W4-71 regression case.

  gen_lab_fixtures.py's documented lab choices must match argparse, and the
  SAR demo stack may declare zero as NoData only on band 2; band 1 zero DN is
  a valid measurement and must remain data.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "lab fixtures: usage choices match and band one keeps zero data [R1-scripts-P3-26]",
           "[scripts][w4_71]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath(
                QStringLiteral( "scripts/gen_lab_fixtures.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString text = QString::fromUtf8( file.readAll() );

  CHECK( text.contains( QStringLiteral( "#   lab: temporal | sar | hyperspectral | landcover" ) ) );
  CHECK( text.contains( QStringLiteral( "choices=[\"temporal\", \"sar\", \"hyperspectral\", \"landcover\"]" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "all-temporal-themes" ) ) );
  CHECK( text.contains( QStringLiteral( "ds.GetRasterBand(2).SetNoDataValue(0.0)" ) ) );
  CHECK_FALSE( text.contains( QStringLiteral( "ds.GetRasterBand(1).SetNoDataValue(0.0)" ) ) );
}
