/***************************************************************************
  tests/test_buildci_swarm_w6b_52.cpp — Cluster W6b-52 regression case.

  H6 is a zero-drift comparison between pipeline reference spectra and the
  spectral library.  It must never pass vacuously: both reference-key families
  must be present, each candidate must have the library entry count, and the
  report must expose how many comparisons ran.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "hyperspectral H6 fails when zero reference comparisons run [F-O-scripts-06-07]",
           "[buildci][w6b_52][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/verify_lab_outputs.py" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "expected_refs = [list(t) for t in truth]" ) ) );
  CHECK( script.contains( QStringLiteral( "compared = 0" ) ) );
  CHECK( script.contains( QStringLiteral( "seen_keys = set()" ) ) );
  CHECK( script.contains( QStringLiteral( "length_failures = []" ) ) );
  CHECK( script.contains( QStringLiteral( "compared += 1" ) ) );
  CHECK( script.contains( QStringLiteral( "if not isinstance(candidate, list) or len(candidate) != len(truth):" ) ) );
  CHECK( script.contains( QStringLiteral( "refs_ok &= candidate == expected_refs" ) ) );
  CHECK( script.contains( QStringLiteral( "missing_keys = sorted({\"refs\", \"endmembers\"} - seen_keys)" ) ) );
  CHECK( script.contains( QStringLiteral( "if compared == 0 or missing_keys:" ) ) );
  CHECK( script.contains( QStringLiteral( "refs_ok = False" ) ) );
  CHECK( script.contains( QStringLiteral( "pipeline refs == library spectra; compared={compared} " ) ) );
  CHECK( script.contains( QStringLiteral( "library_entries={len(truth)} missing_keys={missing_keys} " ) ) );

  const int comparedPos = script.indexOf( QStringLiteral( "compared = 0" ) );
  const int incrementPos = script.indexOf( QStringLiteral( "compared += 1" ), comparedPos );
  const int missingPos = script.indexOf( QStringLiteral( "missing_keys = sorted" ), incrementPos );
  const int failPos = script.indexOf( QStringLiteral( "if compared == 0 or missing_keys:" ), missingPos );
  const int checkPos = script.indexOf( QStringLiteral( "H6_zero_drift_refs" ), failPos );
  REQUIRE( comparedPos >= 0 );
  CHECK( incrementPos > comparedPos );
  CHECK( missingPos > incrementPos );
  CHECK( failPos > missingPos );
  CHECK( checkPos > failPos );
}
