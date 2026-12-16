/***************************************************************************
  tests/test_buildci_swarm_w6b_34.cpp — Cluster W6b-34 regression case.

  --skip-samples must not leave data/samples/ byte-empty: the bundle manifest
  contract requires that prefix to contain at least one payload file.  A
  marker keeps the omission explicit instead of making final verify fail.
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QString>

TEST_CASE( "posix offline bundle skip-samples leaves a manifest-visible marker [F-O-scripts-01-09]",
           "[buildci][w6b_34][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/build_offline_bundle.sh" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int sampleStage = script.indexOf( QStringLiteral( "echo \"== generating sample data" ) );
  const int manifestStage = script.indexOf( QStringLiteral( "echo \"== writing manifest ==\"" ) );
  REQUIRE( sampleStage >= 0 );
  REQUIRE( manifestStage > sampleStage );
  const QString stage = script.mid( sampleStage, manifestStage - sampleStage );

  CHECK( stage.contains( QStringLiteral( "elif [ \"$samples_reusable\" -eq 0 ]; then" ) ) );
  CHECK( stage.contains( QStringLiteral( "cat > \"$bundle/data/samples/.skip-samples\"" ) ) );
  CHECK( stage.contains( QStringLiteral( "Sample data was intentionally omitted by build_offline_bundle.sh --skip-samples." ) ) );
  CHECK( stage.contains( QStringLiteral( "before grading." ) ) );

  const int required = script.indexOf( QStringLiteral( "required = [" ), manifestStage );
  REQUIRE( required > manifestStage );
  CHECK( script.mid( required, 180 ).contains( QStringLiteral( "\"data/samples/\"" ) ) );
}

TEST_CASE( "windows offline bundle skip-samples leaves a manifest-visible marker [F-O-scripts-01-09]",
           "[buildci][w6b_34][scripts]" )
{
  QFile file( QDir( QString::fromUtf8( CMAKE_SOURCE_DIR ) ).filePath( QStringLiteral( "scripts/build_offline_bundle.cmd" ) ) );
  REQUIRE( file.open( QIODevice::ReadOnly ) );
  const QString script = QString::fromUtf8( file.readAll() );
  REQUIRE_FALSE( script.isEmpty() );

  const int sampleStage = script.indexOf( QStringLiteral( "echo == generating sample data" ) );
  const int dataStage = script.indexOf( QStringLiteral( "echo == copying data tree" ) );
  REQUIRE( sampleStage >= 0 );
  REQUIRE( dataStage > sampleStage );
  const QString stage = script.mid( sampleStage, dataStage - sampleStage );

  CHECK( stage.contains( QStringLiteral( "if not \"%SKIP_SAMPLES%\"==\"1\"" ) ) );
  CHECK( stage.contains( QStringLiteral( "else" ) ) );
  CHECK( stage.contains( QStringLiteral( ".skip-samples" ) ) );
  CHECK( stage.contains( QStringLiteral( "Sample data was intentionally omitted by build_offline_bundle.cmd --skip-samples." ) ) );
  CHECK( stage.contains( QStringLiteral( "before grading." ) ) );
}
