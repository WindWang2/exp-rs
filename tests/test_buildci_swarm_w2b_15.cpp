/***************************************************************************
  tests/test_buildci_swarm_w2b_15.cpp — Cluster W2b-15 regression case.

  The bundle sample generator must strip quoted --out spellings, canonicalize
  the output directory before comparing it with the bundle default, and never
  claim verification when the verify pass was skipped.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "sample bundle normalizes quoted out paths before verify [F-O-tools-packaging-01-02]", "[buildci][w2b_15][packaging]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "packaging/bundle/GENERATE_SAMPLES.cmd" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "set \"GEN_OUT=%%~A\"" ) ) );
  CHECK( script.contains( QStringLiteral( "set \"GEN_OUT=%%~L\"" ) ) );
  CHECK( script.contains( QStringLiteral( "for %%I in (\"%GEN_OUT%\") do set \"GEN_OUT_ABS=%%~fI\"" ) ) );
  CHECK( script.contains( QStringLiteral( "\"%GEN_OUT_ABS%\"==\"%BUNDLE%\\data\\samples\"" ) ) );
  CHECK( script.contains( QStringLiteral( "bin\\sicnu_generate_samples.exe --verify \"--out=%GEN_OUT_ABS%\"" ) ) );
  CHECK( script.contains( QStringLiteral( "set \"VERIFY_STATUS=verified\"" ) ) );
  CHECK( script.contains( QStringLiteral( "verify status: %VERIFY_STATUS%" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "echo Done. Sample data is in place and verified." ) ) );
}
