/***************************************************************************
  tests/test_buildci_swarm_w6b_29.cpp — Cluster W6b-29 regression case.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "bundle runner verifies sample manifest before skipping generation [F-O-tools-packaging-01-03]",
           "[buildci][w6b_29][packaging]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "packaging/bundle/RUN.cmd" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  CHECK( script.contains( QStringLiteral( "if not exist \"data\\samples\\manifest.json\" goto :generate_samples" ) ) );
  CHECK( script.contains( QStringLiteral( "bin\\sicnu_generate_samples.exe --verify \"--out=data\\samples\"" ) ) );
  CHECK( script.contains( QStringLiteral( "if \"%RC%\"==\"0\" goto :samples_verified" ) ) );
  CHECK( script.contains( QStringLiteral( "sample verification reported drift/missing files" ) ) );
  CHECK( script.contains( QStringLiteral( ":generate_samples" ) ) );
  CHECK( script.contains( QStringLiteral( "bin\\sicnu_generate_samples.exe --out=data\\samples" ) ) );
  CHECK_FALSE( script.contains( QStringLiteral( "data\\samples already present - skipping generation" ) ) );

  const int manifestPos = script.indexOf( QStringLiteral( "if not exist \"data\\samples\\manifest.json\" goto :generate_samples" ) );
  const int verifyPos = script.indexOf( QStringLiteral( "bin\\sicnu_generate_samples.exe --verify \"--out=data\\samples\"" ), manifestPos );
  const int driftPos = script.indexOf( QStringLiteral( "sample verification reported drift/missing files" ), verifyPos );
  const int generatePos = script.indexOf( QStringLiteral( ":generate_samples" ), driftPos );
  const int pipelinePos = script.indexOf( QStringLiteral( ":pipeline" ), generatePos );
  REQUIRE( manifestPos >= 0 );
  CHECK( verifyPos > manifestPos );
  CHECK( driftPos > verifyPos );
  CHECK( generatePos > driftPos );
  CHECK( pipelinePos > generatePos );
}
