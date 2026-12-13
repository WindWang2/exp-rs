/***************************************************************************
  tests/test_buildci_swarm_w6b_31.cpp — Cluster W6b-31 regression case.

  A null complexity exponent is valid observatory data ("not enough data").
  Hotspot selection must type-check the exponent instead of comparing None
  with the 1.5 threshold and aborting the entire report.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "perf observatory hotspots tolerate a null complexity exponent [F-O-scripts-02-06]",
           "[buildci][w6b_31][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/bench/perf_observatory_report.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int helper = script.indexOf( QStringLiteral( "def superlinear_exponent(rec):" ) );
  const int hotspots = script.indexOf( QStringLiteral( "hotspots = [n for n, r in records.items()" ) );
  REQUIRE( helper >= 0 );
  REQUIRE( hotspots > helper );

  CHECK( script.contains( QStringLiteral( "exponent = (rec.get(\"complexity\") or {}).get(\"exponent\")" ) ) );
  CHECK( script.contains( QStringLiteral( "isinstance(exponent, (int, float))" ) ) );
  CHECK( script.contains( QStringLiteral( "not isinstance(exponent, bool)" ) ) );
  CHECK( script.contains( QStringLiteral( "and exponent > 1.5" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( ".get(\"exponent\", 0) > 1.5" ) ) );
}
