/***************************************************************************
  tests/test_buildci_swarm_w6b_54.cpp — Cluster W6b-54 regression case.

  A manifest filename alone is not evidence that the sample foundry output is
  intact.  The Windows lab runner must use the generator's manifest verify
  mode before skipping generation and must regenerate when verification
  reports drift or missing files.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "windows lab runner verifies sample manifest before skipping generation [F-O-scripts-05-05]",
           "[buildci][w6b_54][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/windows/run_lab.cmd" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "if not exist \"data\\samples\\manifest.json\" goto :generate_samples" ) ) );
  CHECK( script.contains( QStringLiteral( "data\\samples manifest found - verifying completeness." ) ) );
  CHECK( script.contains( QStringLiteral( "\"%GEN%\" --verify \"--out=data\\samples\"" ) ) );
  CHECK( script.contains( QStringLiteral( "data\\samples verified - skipping generation." ) ) );
  CHECK( script.contains( QStringLiteral( "sample verification reported drift/missing files ^(exit %RC%^) - regenerating." ) ) );
  CHECK( script.contains( QStringLiteral( ":generate_samples" ) ) );
  CHECK( script.contains( QStringLiteral( "\"%GEN%\" --out=data\\samples" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "data\\samples present - skipping." ) ) );

  const int manifestPos = script.indexOf( QStringLiteral( "if not exist \"data\\samples\\manifest.json\" goto :generate_samples" ) );
  const int verifyPos = script.indexOf( QStringLiteral( "\"%GEN%\" --verify \"--out=data\\samples\"" ), manifestPos );
  const int skipPos = script.indexOf( QStringLiteral( "data\\samples verified - skipping generation." ), verifyPos );
  const int driftPos = script.indexOf( QStringLiteral( "sample verification reported drift/missing files" ), skipPos );
  const int generatePos = script.indexOf( QStringLiteral( ":generate_samples" ), driftPos );
  const int pipelinePos = script.indexOf( QStringLiteral( ":pipeline" ), generatePos );
  REQUIRE( manifestPos >= 0 );
  CHECK( verifyPos > manifestPos );
  CHECK( skipPos > verifyPos );
  CHECK( driftPos > skipPos );
  CHECK( generatePos > driftPos );
  CHECK( pipelinePos > generatePos );
}
